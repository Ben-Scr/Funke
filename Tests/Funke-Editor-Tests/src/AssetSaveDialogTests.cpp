#include <doctest/doctest.h>

#include "Gui/AssetSaveDialog.hpp"
#ifdef FNK_PLATFORM_WINDOWS
#include "Assets/AssetRegistry.hpp"
#include "Core/EngineModules.hpp"
#include "Inspector/MaterialShaderFields.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/ScriptFieldDescriptors.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#endif

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace Funke;
namespace fs = std::filesystem;

namespace {
	struct ScopedTempDir {
		fs::path Root;
		ScopedTempDir() {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = fs::temp_directory_path() / ("FunkeAssetSaveDialog_" + std::to_string(suffix));
			fs::create_directories(Root / "Assets" / "Characters");
		}
		~ScopedTempDir() {
			std::error_code ec;
			fs::remove_all(Root, ec);
		}
		void Touch(const fs::path& path) const { std::ofstream(path, std::ios::binary) << "{}"; }
	};
}

TEST_CASE("AssetSaveDialog::UniquePath numbers taken names") {
	ScopedTempDir dir;
	const fs::path folder = dir.Root / "Assets" / "Characters";
	CHECK(AssetSaveDialog::UniquePath(folder, "Player", ".anim") == folder / "Player.anim");
	dir.Touch(folder / "Player.anim");
	dir.Touch(folder / "Player 1.anim.meta");
	CHECK(AssetSaveDialog::UniquePath(folder, "Player", ".anim") == folder / "Player 2.anim");
}

TEST_CASE("AssetSaveDialog::WithExtension appends a missing extension without replacing existing files") {
	ScopedTempDir dir;
	const fs::path folder = dir.Root / "Assets" / "Characters";
	CHECK(AssetSaveDialog::WithExtension(folder / "Walk", ".anim") == folder / "Walk.anim");
	CHECK(AssetSaveDialog::WithExtension(folder / "Walk.v2", ".anim") == folder / "Walk.v2.anim");

	// Typed with the extension: the dialog already asked about overwriting.
	dir.Touch(folder / "Walk.anim");
	CHECK(AssetSaveDialog::WithExtension(folder / "Walk.anim", ".anim") == folder / "Walk.anim");
	CHECK(AssetSaveDialog::WithExtension(folder / "Walk.ANIM", ".anim") == folder / "Walk.ANIM");

	// Typed without it: the prompt never covered Walk.anim.
	CHECK(AssetSaveDialog::WithExtension(folder / "Walk", ".anim") == folder / "Walk 1.anim");
}

TEST_CASE("AssetSaveDialog::IsInside accepts only paths below the folder") {
	ScopedTempDir dir;
	const fs::path assets = dir.Root / "Assets";
	CHECK(AssetSaveDialog::IsInside(assets / "New.anim", assets));
	CHECK(AssetSaveDialog::IsInside(assets / "Characters" / "New.anim", assets));
	CHECK(AssetSaveDialog::IsInside(assets / "NotYetCreated" / "New.anim", assets));

	CHECK_FALSE(AssetSaveDialog::IsInside(assets, assets));
	CHECK_FALSE(AssetSaveDialog::IsInside(dir.Root / "New.anim", assets));
	CHECK_FALSE(AssetSaveDialog::IsInside(assets / ".." / "New.anim", assets));
	CHECK_FALSE(AssetSaveDialog::IsInside(assets / "Characters" / ".." / ".." / "New.anim", assets));
	// Shares the prefix "Assets" but is a sibling folder.
	CHECK_FALSE(AssetSaveDialog::IsInside(dir.Root / "AssetsBackup" / "New.anim", assets));
}

#ifdef FNK_PLATFORM_WINDOWS
namespace {
	struct InspectorAssetHost final : ScriptLanguageHost {
		std::string Health = "40", Items;
		uint64_t Id = 0;
		ScriptType GetScriptType() const override { return ScriptType::Unknown; }
		std::optional<EngineModule> GetModule() const override { return EngineModule::Bolt; }
		bool OwnsTypeName(std::string_view type) const override { return type == "test:InspectorAsset"; }
		bool HasDataAssetClass(const std::string& type) override { return OwnsTypeName(type); }
		bool CreateDataAsset(const std::string&, uint64_t guid) override { Id = guid; return true; }
		bool HasDataAsset(uint64_t guid) override { return guid == Id && guid != 0; }
		std::string GetDataAssetFields(uint64_t) override {
			return R"([{"name":"hp","value":")" + Health + R"("},{"name":"items","value":")" + Items + R"("}])";
		}
		void SetDataAssetField(uint64_t, const char* name, const char* value) override {
			(std::string_view(name) == "hp" ? Health : Items) = value;
		}
	};
}

TEST_CASE("Inspector asset edits report locked files, restore values and allow retries") {
	ScopedTempDir dir;
	InspectorAssetHost host;
	ScriptHosts::Register(host);
	struct Cleanup {
		InspectorAssetHost& Host;
		~Cleanup() {
			DataAssetManager::Unload(Host.Id);
			ScriptHosts::Unregister(Host);
			ProjectManager::SetCurrentProject(nullptr);
		}
	} cleanup{ host };
	auto project = std::make_unique<FunkeProject>();
	project->Name = "Inspector";
	project->RootDirectory = Path::ToUtf8(dir.Root);
	project->AssetsDirectory = Path::ToUtf8(dir.Root / "Assets");
	ProjectManager::SetCurrentProject(std::move(project));

	const auto data = dir.Root / "Assets/Item.dataasset";
	const auto material = dir.Root / "Assets/Custom.material";
	const auto id = DataAssetManager::Create(Path::ToUtf8(data), "test:InspectorAsset");
	REQUIRE(id != 0);
	REQUIRE(DataAssetManager::Load(id));
	REQUIRE(MaterialLibrary::SaveToFile(Path::ToUtf8(material), Material{}));
	const auto mat = AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(material));
	REQUIRE(mat != 0);
	bool failed = false;
	Entity target = Entity::Null;
	auto hp = BuildDataAssetFieldDescriptor({ "hp", "Health", "int", {}, {}, {}, "40" }, id, failed);
	auto list = BuildDataAssetFieldDescriptor({ "items", "Items", "list", "int" }, id, failed);
	auto shader = MaterialShaderFields::MakeShaderRef(mat, failed);
	auto parameter = MaterialShaderFields::MakeField(mat, failed, ShaderProperty{ "height" });
	auto texture = MaterialShaderFields::MakeField(mat, failed, ShaderProperty{ "tex", ShaderPropertyType::Texture });

	auto tryEdit = [&](const fs::path& path, PropertyDescriptor& field, const PropertyValue& next) {
		const auto previous = field.Get(target);
		{
			std::ifstream lock(path);
			REQUIRE(lock.good());
			failed = false;
			field.Set(target, next);
			CHECK(failed);
			CHECK(field.Get(target) == previous);
			if (field.Name == "hp") CHECK(host.Health == previous.ToString());
			if (field.Name == "items") CHECK(host.Items.empty());
		}
		field.Set(target, next);
		CHECK_FALSE(failed);
		CHECK(field.Get(target) == next);
	};
	auto number = hp.Get(target);
	number.IntValue = 99;
	tryEdit(data, hp, number);
	number.IntValue = 101;
	tryEdit(data, hp, number);
	auto items = list.Get(target);
	items.ListValue.push_back(number);
	tryEdit(data, list, items);
	auto ref = shader.Get(target);
	ref.UIntValue = 424242;
	tryEdit(material, shader, ref);
	auto height = parameter.Get(target);
	height.FloatValue = 4.5;
	tryEdit(material, parameter, height);
	auto image = texture.Get(target);
	image.UIntValue = 424242;
	tryEdit(material, texture, image);
	MaterialLibrary::Invalidate(mat);
}
#endif

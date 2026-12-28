#include <doctest/doctest.h>

#include "Assets/AssetRegistry.hpp"
#include "Core/EngineModules.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Serialization/Path.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializerShared.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <unordered_set>

using namespace Funke;

// Locks the on-disk .dataasset schema that DataAssetManager::Create writes.
// The file is written before GUID registration, so this is independent of a
// loaded project or the scripting host.
TEST_CASE("DataAssetManager::Create writes a versioned, typed .dataasset stub") {
	namespace fs = std::filesystem;
	const fs::path dir = fs::temp_directory_path() / "FunkeDataAssetTest";
	fs::create_directories(dir);
	const std::string path = (dir / "Sword.dataasset").string();
	fs::remove(path);

	// guid may be 0 here (the temp dir isn't a tracked project), but the stub
	// file is written regardless — that's the part under test.
	DataAssetManager::Create(path, "ItemData");

	REQUIRE(File::Exists(path));

	// Read back format-agnostically: this is a non-editor process, so Create
	// writes the binary container; ReadRootFromFile auto-detects it.
	Json::Value root;
	REQUIRE(SceneSerializerStorage::ReadRootFromFile(path, root));
	REQUIRE(root.IsObject());

	const Json::Value* type = root.FindMember("type");
	REQUIRE(type != nullptr);
	CHECK(type->AsStringOr() == "ItemData");

	const Json::Value* version = root.FindMember("version");
	REQUIRE(version != nullptr);
	CHECK(version->AsIntOr(0) == 1);

	const Json::Value* fields = root.FindMember("fields");
	REQUIRE(fields != nullptr);
	CHECK(fields->IsObject());

	fs::remove(path);
}

// The Load/Save/Unload/GetTypeName surface fans out to the managed scripting
// host, which the test harness doesn't boot. These cases stay on the paths that
// return *before* any host call — the guid==0 guard, an unresolvable GUID, and
// the empty loaded-set — so they verify the contract the engine relies on when
// no asset is live (and that none of them crash without a host).
TEST_CASE("DataAssetManager state queries are host-independent and safe") {
	const uint64_t unknown = 0xDA7A55E7ull; // not registered in any project

	CHECK_FALSE(DataAssetManager::Load(0));        // guid 0 rejected up front
	CHECK_FALSE(DataAssetManager::Load(unknown));  // no file resolves -> false
	CHECK(DataAssetManager::GetTypeName(unknown).empty());
	CHECK_FALSE(DataAssetManager::Save(unknown));  // unresolvable path -> false

	CHECK_NOTHROW(DataAssetManager::Unload(unknown)); // not loaded -> no-op
	CHECK_NOTHROW(DataAssetManager::DropAll());
	CHECK(DataAssetManager::GetTypeName(unknown).empty());
}

// Create writes the stub (covered above) and then mints a GUID via the asset
// registry. A GUID is only minted for a project-tracked path, so this needs a
// current project — without one Create still writes the file but returns 0.
TEST_CASE("DataAssetManager::Create registers a stable GUID for a project-tracked file") {
	namespace fs = std::filesystem;
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path projectRoot = fs::temp_directory_path() / ("FunkeDataAssetCreate_" + std::to_string(suffix));
	const fs::path assets = projectRoot / "Assets";

	struct Cleanup {
		fs::path Root;
		~Cleanup() {
			ProjectManager::SetCurrentProject(std::unique_ptr<FunkeProject>());
			std::error_code ec;
			fs::remove_all(Root, ec);
		}
	} cleanup{ projectRoot };

	fs::create_directories(assets);

	auto project = std::make_unique<FunkeProject>();
	project->Name = "DataAsset Create Test";
	project->RootDirectory = projectRoot.string();
	project->AssetsDirectory = assets.string();
	ProjectManager::SetCurrentProject(std::move(project));

	const std::string path = (assets / "Goblin.dataasset").string();
	const uint64_t guid = DataAssetManager::Create(path, "EnemyData");

	REQUIRE(File::Exists(path));
	CHECK(guid != 0);                                          // tracked file -> real GUID
	CHECK(AssetRegistry::GetOrCreateAssetUUID(path) == guid);  // stable on re-query

	Json::Value root;
	REQUIRE(SceneSerializerStorage::ReadRootFromFile(path, root));
	const Json::Value* type = root.FindMember("type");
	REQUIRE(type != nullptr);
	CHECK(type->AsStringOr() == "EnemyData");
}

namespace {
	struct ReloadAssetHost final : ScriptLanguageHost {
		std::unordered_set<uint64_t> Instances;
		uint64_t Fail = 0;
		bool CheckReferences = false;
		int Replays = 0;
		std::string Armor = "7";
		std::string Fields = R"([{"name":"hp","value":"40"}])";

		ScriptType GetScriptType() const override { return ScriptType::Unknown; }
		std::optional<EngineModule> GetModule() const override { return EngineModule::Bolt; }
		bool OwnsTypeName(std::string_view type) const override { return type == "test:ReloadAsset"; }
		bool HasDataAssetClass(const std::string& type) override { return OwnsTypeName(type); }
		bool CreateDataAsset(const std::string&, uint64_t guid) override {
			return guid != Fail && Instances.insert(guid).second;
		}
		bool HasDataAsset(uint64_t guid) override { return Instances.contains(guid); }
		void DestroyDataAsset(uint64_t guid) override { Instances.erase(guid); }
		std::string GetDataAssetFields(uint64_t) override { return Fields; }
		void SetDataAssetField(uint64_t guid, const char* name, const char* value) override {
			if (std::string_view(name) == "armor") Armor = value;
			CHECK(Instances.contains(guid));
			if (CheckReferences) CHECK(Instances.contains(std::stoull(value)));
			++Replays;
		}
	};
}

TEST_CASE("Data asset reload publishes only live instances and protects files when field reads fail") {
	namespace fs = std::filesystem;
	const auto directory = fs::temp_directory_path() / ("FunkeAssetReload_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	ReloadAssetHost host;
	ScriptHosts::Register(host);
	struct Cleanup {
		ReloadAssetHost& Host;
		fs::path Directory;
		~Cleanup() {
			DataAssetManager::DropAll();
			ScriptHosts::Unregister(Host);
			ProjectManager::SetCurrentProject(nullptr);
			std::error_code ec;
			fs::remove_all(Directory, ec);
		}
	} cleanup{ host, directory };
	fs::create_directories(directory / "Assets");
	auto project = std::make_unique<FunkeProject>();
	project->Name = "Reload";
	project->RootDirectory = Path::ToUtf8(directory);
	project->AssetsDirectory = Path::ToUtf8(directory / "Assets");
	ProjectManager::SetCurrentProject(std::move(project));
	const auto path = Path::ToUtf8(directory / "Assets/Item.dataasset");
	const auto other = Path::ToUtf8(directory / "Assets/Other.dataasset");
	const uint64_t a = DataAssetManager::Create(path, "test:ReloadAsset");
	const uint64_t b = DataAssetManager::Create(other, "test:ReloadAsset");
	REQUIRE(a != 0);
	REQUIRE(b != 0);
	SUBCASE("Reload and undo restore constructor defaults on the same instance") {
		host.Fields = R"([{"name":"armor","value":"7"}])";
		const auto original = File::ReadAllText(path);
		REQUIRE(DataAssetManager::Load(a));
		host.Fail = a;
		DataAssetManager::SetField(a, "armor", "5");
		host.Fields = R"([{"name":"armor","value":"5"}])";
		REQUIRE(DataAssetManager::Save(a));
		REQUIRE(File::WriteAllText(path, original));
		CHECK(DataAssetManager::ReloadChangedFromDisk() == 1);
		CHECK(host.Armor == "7");
		CHECK(host.Instances.contains(a));
		REQUIRE(File::WriteAllText(path, R"({"type":"test:ReloadAsset","fields":{"armor":"9"}})"));
		CHECK(DataAssetManager::ReloadChangedFromDisk() == 1);
		CHECK(host.Armor == "9");
		REQUIRE(File::WriteAllText(path, R"({"type":"test:ReloadAsset","fields":{"hp":"40"}})"));
		CHECK(DataAssetManager::ReloadChangedFromDisk() == 1);
		CHECK(host.Armor == "7");
	}
	SUBCASE("Invalid disk fields cannot replace the live values or be overwritten by a save") {
		host.Fields = R"([{"name":"armor","value":"7"}])";
		for (const auto* invalid : { R"([{"armor":"6"}])", R"({"armor":"6","hp":25})", "null" }) {
			const auto text = std::string(R"({"type":"test:ReloadAsset","fields":)") + invalid + "}";
			REQUIRE(File::WriteAllText(path, text));
			CHECK_FALSE(DataAssetManager::Load(a));
			CHECK_FALSE(host.Instances.contains(a));
			CHECK_FALSE(DataAssetManager::Save(a));
			CHECK(File::ReadAllText(path) == text);

			REQUIRE(File::WriteAllText(path, R"({"type":"test:ReloadAsset","fields":{"armor":"5"}})"));
			REQUIRE(DataAssetManager::Load(a));
			const int replays = host.Replays;
			REQUIRE(File::WriteAllText(path, text));
			CHECK_FALSE(DataAssetManager::Save(a));
			CHECK(DataAssetManager::ReloadChangedFromDisk() == 0);
			CHECK(host.Replays == replays);
			CHECK(host.Armor == "5");
			CHECK(host.Instances.contains(a));
			CHECK_FALSE(DataAssetManager::Save(a));
			CHECK(File::ReadAllText(path) == text);

			REQUIRE(File::WriteAllText(path, R"({"type":"test:ReloadAsset","fields":{}})"));
			CHECK(DataAssetManager::ReloadChangedFromDisk() == 1);
			CHECK(host.Armor == "7");
			CHECK(DataAssetManager::Save(a));
			DataAssetManager::Unload(a);
		}
	}
	SUBCASE("Assembly reload failures and invalid field data preserve the file") {
		auto reference = [](uint64_t id) {
			return R"({"type":"test:ReloadAsset","version":1,"fields":{"other":")" + std::to_string(id) + R"("}})";
		};
		REQUIRE(File::WriteAllText(path, reference(b)));
		REQUIRE(File::WriteAllText(other, reference(a)));
		REQUIRE(DataAssetManager::Load(a));
		REQUIRE(DataAssetManager::Load(b));
		host.Instances.clear();
		host.Replays = 0;
		host.Fail = a;
		DataAssetManager::ReloadAll();
		CHECK(host.Replays == 1);
		CHECK(DataAssetManager::GetLoadedCount() == 1);
		CHECK(DataAssetManager::GetTypeName(a).empty());
		CHECK_FALSE(DataAssetManager::Load(a));
		CHECK_FALSE(DataAssetManager::Save(a));
		CHECK(File::ReadAllText(path) == reference(b));

		host.Fail = 0;
		REQUIRE(DataAssetManager::Load(a));
		host.Instances.clear();
		host.Replays = 0;
		host.CheckReferences = true;
		DataAssetManager::ReloadAll();
		CHECK(host.Replays == 2);
		CHECK(DataAssetManager::GetLoadedCount() == 2);
		for (const char* invalid : { "", "null", "{}", "[1]", R"([{"name":"hp"}])", R"([{"name":"hp","value":"9"},{}])" }) {
			host.Fields = invalid;
			CHECK_FALSE(DataAssetManager::Save(a));
			CHECK(File::ReadAllText(path) == reference(b));
		}
		host.Fields = "[]";
		REQUIRE(DataAssetManager::Save(a));
		Json::Value root;
		REQUIRE(SceneSerializerStorage::ReadRootFromFile(path, root));
		REQUIRE(root.FindMember("fields"));
		CHECK(root.FindMember("fields")->GetObject().empty());
	}
}

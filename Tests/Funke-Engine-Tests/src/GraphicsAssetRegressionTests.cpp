#include <doctest/doctest.h>
#include "Components/Graphics/MeshRenderer2DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"

#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Animation/JsonAssetCache.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Jobs/JobSystem.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/IdleCacheSweep.hpp"
#include <unordered_map>
#include "Graphics/MeshAsset.hpp"
#include "Graphics/GltfImporter.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Graphics/SceneTextureReferences.hpp"
#include "Graphics/TextureLoadKey.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Directory.hpp"
#include "Serialization/File.hpp"
#include "Serialization/StagedFile.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <thread>
#include <unordered_map>
#include <unordered_set>

using namespace Funke;

namespace {
	struct GraphicsAssetProject {
		std::filesystem::path Root;
		std::unique_ptr<FunkeProject> Previous;

		GraphicsAssetProject() {
			MeshLibrary::Clear();
			MaterialLibrary::Clear();
			if (const auto* project = ProjectManager::GetCurrentProject()) Previous = std::make_unique<FunkeProject>(*project);
			// The registry expands Windows short paths and resolves the macOS /var symlink.
			Root = Path::CanonicalIdentity(std::filesystem::temp_directory_path()) / ("FunkeGraphicsAssets_" +
				std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "Assets");
			auto project = std::make_unique<FunkeProject>();
			project->Name = "Graphics assets";
			project->RootDirectory = Path::ToUtf8(Root);
			project->AssetsDirectory = Path::ToUtf8(Root / "Assets");
			project->ProjectFilePath = Path::ToUtf8(Root / "project.json");
			ProjectManager::SetCurrentProject(std::move(project));
		}

		~GraphicsAssetProject() {
			MeshLibrary::Clear();
			MaterialLibrary::Clear();
			ProjectManager::SetCurrentProject(std::move(Previous));
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}

		std::string PathTo(const char* name) const { return Path::ToUtf8(Root / "Assets" / name); }

		static bool WriteAsset(const std::filesystem::path& path, uint64_t id) {
			return File::WriteAllText(Path::ToUtf8(path), "{}")
				&& File::WriteAllText(Path::ToUtf8(path) + ".meta", "{\"AssetGUID\":\"" + std::to_string(id) + "\"}");
		}

		bool WriteBuffer(float height) const {
			const float vertices[] = { 0, 0, 0, 1, 0, 0, 0, height, 0 };
			std::vector<uint8_t> bytes(sizeof(vertices));
			std::memcpy(bytes.data(), vertices, sizeof(vertices));
			return File::WriteAllBytes(PathTo("shared.bin"), bytes);
		}

		uint64_t WriteMesh(const char* name) const {
			const char* json = R"({"asset":{"version":"2.0"},"nodes":[{"mesh":0}],
				"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
				"buffers":[{"byteLength":36,"uri":"shared.bin"}],
				"bufferViews":[{"buffer":0,"byteLength":36}],
				"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}]})";
			if (!File::WriteAllText(PathTo(name), json)) return 0;
			return AssetRegistry::GetOrCreateAssetUUID(PathTo(name));
		}
	};

	std::unordered_set<uint64_t> MaterialTextures(const Scene& scene) {
		std::unordered_set<uint64_t> references;
		MaterialLibrary::CollectTextureReferences(scene, [&](uint64_t guid) { references.insert(guid); });
		return references;
	}
}

TEST_CASE("Asset GUID allocation retries null, runtime mesh ranges, and existing IDs") {
	const std::array<uint64_t, 6> candidates = {
		0, k_RuntimeMeshGuidBase, 0xF1D0752DF4013C13ULL, 0xF1D0FFFFFFFFFFFFULL, 123, 456
	};
	size_t next = 0;
	const auto guid = GenerateAssetGuid([&] {
		REQUIRE(next < candidates.size());
		return candidates[next++];
	}, [](uint64_t id) { return id == 123; });
	CHECK(guid == 456);
	CHECK(next == candidates.size());
}

TEST_CASE("Asset registry only exposes WGSL as assignable shaders") {
	GraphicsAssetProject fixture;
	const char* names[] = { "valid.wgsl", "upper.WGSL", "old.vs", "old.fs", "old.vert", "old.frag", "old.glsl", "old.hlsl", "old.shader" };
	uint64_t id = 0x7138000000000300ull;
	for (const char* name : names) {
		CAPTURE(name);
		const std::string path = fixture.PathTo(name);
		REQUIRE(GraphicsAssetProject::WriteAsset(Path::FromUtf8(path), ++id));
		AssetRegistry::MarkDirty();
		const bool isWgsl = id <= 0x7138000000000302ull;
		CHECK(AssetRegistry::GetKind(id) == (isWgsl ? AssetKind::Shader : AssetKind::Other));
		const auto shaders = AssetRegistry::GetAssetsByKind(AssetKind::Shader);
		bool selectable = false;
		for (const auto& shader : shaders) selectable |= shader.Id == id;
		CHECK(selectable == isWgsl);
		CHECK(File::ReadAllText(path) == "{}");
		CHECK(AssetRegistry::GetOrCreateAssetUUID(path) == id);
	}
}

TEST_CASE("Asset registry clean lookups retain project switching root edits and deletion") {
	GraphicsAssetProject fixture;
	constexpr uint64_t originalId = 0x7138000000000001ull;
	constexpr uint64_t replacementId = originalId + 1;
	const auto original = fixture.Root / "Assets" / "original.prefab";
	const auto replacementRoot = fixture.Root / "ReplacementAssets";
	std::filesystem::create_directories(replacementRoot);
	REQUIRE(GraphicsAssetProject::WriteAsset(original, originalId));
	REQUIRE(GraphicsAssetProject::WriteAsset(replacementRoot / "replacement.prefab", replacementId));
	AssetRegistry::Sync();
	REQUIRE_FALSE(AssetRegistry::IsDirty());
	CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Prefab);
	CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Prefab);

	SUBCASE("Editing the active project's assets root is detected without a dirty notification") {
		ProjectManager::GetCurrentProject()->AssetsDirectory = Path::ToUtf8(replacementRoot);
		CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
		CHECK(AssetRegistry::GetKind(replacementId) == AssetKind::Prefab);
	}
	SUBCASE("Switching projects invalidates the previous root") {
		auto replacement = std::make_unique<FunkeProject>(*ProjectManager::GetCurrentProject());
		replacement->AssetsDirectory = Path::ToUtf8(replacementRoot);
		ProjectManager::SetCurrentProject(std::move(replacement));
		CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
		CHECK(AssetRegistry::GetKind(replacementId) == AssetKind::Prefab);
	}
	SUBCASE("Deletion is reflected after a dirty notification") {
		REQUIRE(std::filesystem::remove(original));
		AssetRegistry::MarkDirty();
		CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
		CHECK(AssetRegistry::ResolvePath(originalId).empty());
	}
}

TEST_CASE("Asset registry relative roots follow the current working directory") {
	GraphicsAssetProject fixture;
	struct RestoreDirectory {
		std::filesystem::path Previous = std::filesystem::current_path();
		~RestoreDirectory() {
			std::error_code ec;
			std::filesystem::current_path(Previous, ec);
		}
	} restore;
	constexpr uint64_t originalId = 0x7138000000000011ull;
	constexpr uint64_t replacementId = originalId + 1;
	const auto replacementParent = fixture.Root / "Replacement";
	std::filesystem::create_directories(replacementParent / "Assets");
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "original.prefab", originalId));
	REQUIRE(GraphicsAssetProject::WriteAsset(replacementParent / "Assets" / "replacement.prefab", replacementId));
	ProjectManager::GetCurrentProject()->AssetsDirectory = "Assets";
	std::filesystem::current_path(fixture.Root);
	AssetRegistry::Sync();
	REQUIRE(AssetRegistry::GetKind(originalId) == AssetKind::Prefab);
	REQUIRE_FALSE(AssetRegistry::IsDirty());
	std::filesystem::current_path(replacementParent);
	CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
	CHECK(AssetRegistry::GetKind(replacementId) == AssetKind::Prefab);
}

TEST_CASE("Asset registry root aliases refresh on dirty notifications and explicit sync") {
	GraphicsAssetProject fixture;
	constexpr uint64_t originalId = 0x7138000000000021ull;
	constexpr uint64_t replacementId = originalId + 1;
	const auto assets = fixture.Root / "Assets";
	const auto originalRoot = fixture.Root / "OriginalAssets";
	const auto replacementRoot = fixture.Root / "ReplacementAssets";
	std::filesystem::create_directories(replacementRoot);
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "original.prefab", originalId));
	REQUIRE(GraphicsAssetProject::WriteAsset(replacementRoot / "replacement.prefab", replacementId));
	AssetRegistry::Sync();
	REQUIRE(AssetRegistry::GetKind(originalId) == AssetKind::Prefab);
	REQUIRE_FALSE(AssetRegistry::IsDirty());
	std::filesystem::rename(assets, originalRoot);
	std::error_code ec;
	std::filesystem::create_directory_symlink(replacementRoot, assets, ec);
	if (ec) {
		WARN_MESSAGE(false, "Directory symlinks are unavailable: ", ec.message());
		return;
	}
	SUBCASE("Dirty notification") { AssetRegistry::MarkDirty(); }
	SUBCASE("Explicit sync without a dirty notification") { AssetRegistry::Sync(); }
	CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
	CHECK(AssetRegistry::GetKind(replacementId) == AssetKind::Prefab);
	REQUIRE_FALSE(AssetRegistry::IsDirty());
	REQUIRE(std::filesystem::remove(assets));
	std::filesystem::create_directory_symlink(originalRoot, assets);
	CHECK(AssetRegistry::GetKind(replacementId) == AssetKind::Unknown);
	CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Prefab);
}

TEST_CASE("Asset registry warm scans retain unchanged snapshots and refresh changed metadata") {
	GraphicsAssetProject fixture;
	constexpr uint64_t originalId = 0x7138000000000031ull;
	constexpr uint64_t replacementId = originalId + 1;
	const auto originalDirectory = fixture.Root / "Assets" / "Nested" / "Contents";
	std::filesystem::create_directories(originalDirectory);
	const auto original = originalDirectory / "original.prefab";
	const auto originalMeta = Path::FromUtf8(Path::ToUtf8(original) + ".meta");
	REQUIRE(GraphicsAssetProject::WriteAsset(original, originalId));
	AssetRegistry::Sync();
	REQUIRE(AssetRegistry::ResolvePath(originalId) == Path::ToUtf8(std::filesystem::canonical(original)));
	const auto snapshot = fixture.Root / ".funke" / "asset-registry.cache";
	REQUIRE(std::filesystem::exists(snapshot));

	SUBCASE("An unchanged scan leaves the snapshot timestamp intact") {
		const auto stamp = std::filesystem::last_write_time(snapshot) - std::chrono::hours(1);
		std::filesystem::last_write_time(snapshot, stamp);
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(std::filesystem::last_write_time(snapshot) == stamp);
		CHECK(AssetRegistry::ResolvePath(originalId) == Path::ToUtf8(std::filesystem::canonical(original)));
	}
	SUBCASE("A directory move retains the identity and refreshes its canonical path") {
		const auto movedDirectory = fixture.Root / "Assets" / "Moved";
		std::filesystem::rename(originalDirectory, movedDirectory);
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::ResolvePath(originalId) ==
			Path::ToUtf8(std::filesystem::canonical(movedDirectory / "original.prefab")));
	}
	SUBCASE("A metadata identity change is not hidden by the warm fingerprint") {
		const auto stamp = std::filesystem::last_write_time(originalMeta);
		REQUIRE(GraphicsAssetProject::WriteAsset(original, replacementId));
		std::filesystem::last_write_time(originalMeta, stamp + std::chrono::seconds(2));
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
		CHECK(AssetRegistry::GetKind(replacementId) == AssetKind::Prefab);
	}
	SUBCASE("A deleted metadata file receives a new identity") {
		REQUIRE(std::filesystem::remove(originalMeta));
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		const uint64_t replacement = AssetRegistry::GetOrCreateAssetUUID(Path::ToUtf8(original));
		CHECK(replacement != 0);
		CHECK(replacement != originalId);
		CHECK(AssetRegistry::GetKind(originalId) == AssetKind::Unknown);
	}
}

TEST_CASE("Asset registry scanned file symlinks retain canonical containment") {
	GraphicsAssetProject fixture;
	constexpr uint64_t externalId = 0x7138000000000041ull;
	const auto external = fixture.Root / "external.prefab";
	REQUIRE(GraphicsAssetProject::WriteAsset(external, externalId));
	const auto link = fixture.Root / "Assets" / "linked.prefab";
	std::error_code ec;
	std::filesystem::create_symlink(external, link, ec);
	if (ec) {
		WARN_MESSAGE(false, "File symlinks are unavailable: ", ec.message());
		return;
	}
	AssetRegistry::Sync();
	CHECK(AssetRegistry::ResolvePath(externalId).empty());
	CHECK_FALSE(std::filesystem::exists(Path::FromUtf8(Path::ToUtf8(link) + ".meta")));
}

TEST_CASE("Built-in asset scanning keeps canonical path GUIDs and explicit overrides") {
	GraphicsAssetProject fixture;
	const auto builtInRoot = fixture.Root / "BuiltIns";
	const std::string uniqueName = Path::ToUtf8(fixture.Root.filename());
	const auto directory = builtInRoot / uniqueName;
	std::filesystem::create_directories(directory);
	const auto automatic = directory / "automatic.png";
	const auto explicitAsset = directory / "explicit.png";
	REQUIRE(File::WriteAllText(Path::ToUtf8(automatic), "image"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(automatic) + ".meta", "{}"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(explicitAsset), "image"));
	const std::string automaticPath = Path::ToUtf8(std::filesystem::canonical(automatic));
	const std::string explicitPath = Path::ToUtf8(std::filesystem::canonical(explicitAsset));
	const uint64_t automaticId = AssetRegistry::ComputeBuiltInPathGuid(uniqueName + "/automatic.png");
	const uint64_t explicitId = static_cast<uint64_t>(Funke::UUID());
	AssetRegistry::RegisterBuiltInAsset(explicitPath, explicitId, AssetKind::Texture);
	AssetRegistry::RegisterBuiltInDirectory(Path::ToUtf8(builtInRoot / "."));
	CHECK(AssetRegistry::GetOrCreateAssetUUID(automaticPath) == automaticId);
	CHECK(AssetRegistry::ResolvePath(automaticId) == automaticPath);
	CHECK(AssetRegistry::GetOrCreateAssetUUID(explicitPath) == explicitId);
	const size_t count = AssetRegistry::GetBuiltInCount();
	AssetRegistry::RegisterBuiltInDirectory(Path::ToUtf8(builtInRoot));
	CHECK(AssetRegistry::GetBuiltInCount() == count);
	CHECK_FALSE(AssetRegistry::IsBuiltIn(AssetRegistry::ComputeBuiltInPathGuid(uniqueName + "/automatic.png.meta")));
}

TEST_CASE("Texture UUID cache distinguishes every filter and wrap combination") {
	std::unordered_map<TextureLoadKey, int, TextureLoadKeyHash> cache;
	const std::array filters{ Filter::Point, Filter::Bilinear, Filter::Trilinear, Filter::Anisotropic, Filter::Default };
	const std::array wraps{ Wrap::Repeat, Wrap::Clamp, Wrap::Mirror, Wrap::Border };
	int next = 0;
	for (Filter filter : filters) {
		for (Wrap u : wraps) {
			for (Wrap v : wraps) {
				CHECK(cache.emplace(TextureLoadKey{ 0xFFEEDDCCBBAA9988ull, filter, u, v }, next++).second);
			}
		}
	}
	CHECK(cache.size() == 80);
	CHECK(cache.at({ 0xFFEEDDCCBBAA9988ull, Filter::Point, Wrap::Clamp, Wrap::Clamp }) !=
		cache.at({ 0xFFEEDDCCBBAA9988ull, Filter::Bilinear, Wrap::Clamp, Wrap::Clamp }));
	CHECK(cache.emplace(TextureLoadKey{ 0xFFEEDDCCBBAA9989ull, Filter::Point, Wrap::Clamp, Wrap::Clamp }, next).second);
}

TEST_CASE("Material texture ownership follows live scene references instead of library history") {
	constexpr uint64_t materialId = 0xABFF123450000001ull;
	constexpr uint64_t unusedMaterialId = materialId + 1;
	struct Cleanup {
		~Cleanup() { MaterialLibrary::Invalidate(materialId); MaterialLibrary::Invalidate(unusedMaterialId); }
	} cleanup;
	Material material;
	material.BaseColorTexture = 1001;
	material.Properties["normal"].Type = ShaderPropertyType::Texture;
	material.Properties["normal"].Texture = 1002;
	MaterialLibrary::Set(materialId, material);
	Material unused;
	unused.BaseColorTexture = 2001;
	MaterialLibrary::Set(unusedMaterialId, unused);
	auto scene = Scene::CreateDetachedScene("Material references");
	Entity mesh = scene->CreateEmptyEntity();
	mesh.AddComponent<MeshRendererComponent>().Material = materialId;
	mesh.AddComponent<DisabledTag>();
	std::vector<uint64_t> referenced;
	MaterialLibrary::CollectMaterialReferences(*scene, [&](uint64_t id) { referenced.push_back(id); }, true);
	CHECK(referenced.empty());
	MaterialLibrary::CollectMaterialReferences(*scene, [&](uint64_t id) { referenced.push_back(id); });
	CHECK(referenced == std::vector<uint64_t>{ materialId });
	CHECK(MaterialTextures(*scene) == std::unordered_set<uint64_t>{ 1001, 1002 });
	scene->DestroyEntity(mesh);
	CHECK(MaterialTextures(*scene).empty());
	REQUIRE(MaterialLibrary::Get(materialId) != nullptr);

	SUBCASE("custom sprite and UI materials retain their textures") {
		scene->CreateEmptyEntity().AddComponent<SpriteRendererComponent>().Material = materialId;
		scene->CreateEmptyEntity().AddComponent<ImageComponent>().Material = unusedMaterialId;
		CHECK(MaterialTextures(*scene) == std::unordered_set<uint64_t>{ 1001, 1002, 2001 });
	}
	SUBCASE("far mesh overrides keep their texture references until the level is removed") {
		auto& renderer = scene->CreateEmptyEntity().AddComponent<MeshRendererComponent>();
		renderer.FarMesh = 88;
		renderer.MaterialOverrides.Set(88, "name:Leaves", materialId);
		CHECK(MaterialTextures(*scene) == std::unordered_set<uint64_t>{ 1001, 1002 });
		renderer.FarMesh = 0;
		CHECK(MaterialTextures(*scene).empty());
	}
	SUBCASE("skinned meshes skyboxes and postprocess materials retain their textures") {
		scene->CreateEmptyEntity().AddComponent<SkinnedMeshRendererComponent>().Material = materialId;
		scene->CreateEmptyEntity().AddComponent<Camera3DComponent>().SkyboxMaterial = unusedMaterialId;
		scene->CreateEmptyEntity().AddComponent<PostProcessing2DComponent>().CustomEffects[0] = materialId;
		CHECK(MaterialTextures(*scene) == std::unordered_set<uint64_t>{ 1001, 1002, 2001 });
	}
}

TEST_CASE("Indirect texture ownership retains live 3D particles and releases removed emitters") {
	auto scene = Scene::CreateDetachedScene("Particle textures");
	Entity emitter = scene->CreateEmptyEntity();
	emitter.AddComponent<ParticleSystem3DComponent>().Texture = 3001;
	emitter.AddComponent<DisabledTag>();
	auto references = [&]() {
		std::unordered_set<uint64_t> ids;
		CollectIndirectSceneTextureReferences(*scene, [&](uint64_t guid) { ids.insert(guid); });
		return ids;
	};
	CHECK(references() == std::unordered_set<uint64_t>{ 3001 });
	emitter.GetComponent<ParticleSystem3DComponent>().Texture = 3002;
	CHECK(references() == std::unordered_set<uint64_t>{ 3002 });
	scene->DestroyEntity(emitter);
	CHECK(references().empty());
}

TEST_CASE("Material hot reload is independent of other file readers and saves") {
	GraphicsAssetProject project;
	const std::string path = project.PathTo("surface.material");
	REQUIRE(MaterialLibrary::SaveToFile(path, Material{}));
	const uint64_t guid = AssetRegistry::GetOrCreateAssetUUID(path);
	REQUIRE(guid != 0);
	const Material* live = MaterialLibrary::Get(guid);
	REQUIRE(live != nullptr);
	Material replacement = *live;
	replacement.Roughness = 0.123f;
	replacement.BaseColorTexture = 717;
	replacement.Properties["strength"].Value.x = 4.0f;
	const auto oldTime = FileStamp::Read(path).WriteTime;
	REQUIRE(File::WriteAllText(path, Json::Stringify(MaterialToJson(replacement))));
	std::filesystem::last_write_time(Path::FromUtf8(path), oldTime + std::chrono::seconds(2));
	SUBCASE("A preview reads the changed file before the cache reloads") {
		Material preview;
		REQUIRE(MaterialLibrary::LoadFromFile(path, preview));
		CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));
	}
	SUBCASE("A path-based writer records its own save") {
		REQUIRE(MaterialLibrary::SaveToFile(path, replacement));
		std::filesystem::last_write_time(Path::FromUtf8(path), oldTime + std::chrono::seconds(2));
	}
	std::vector<uint64_t> changed;
	CHECK(MaterialLibrary::ReloadChangedFromDisk(&changed) == 1);
	CHECK(changed == std::vector<uint64_t>{ guid });
	CHECK(MaterialLibrary::Get(guid) == live);
	CHECK(*live == replacement);
	CHECK(MaterialLibrary::ReloadChangedFromDisk() == 0);
	replacement.Roughness = 0.75f;
	REQUIRE(MaterialLibrary::Save(guid, replacement));
	CHECK(*live == replacement);
	CHECK(MaterialLibrary::ReloadChangedFromDisk() == 0);
}

TEST_CASE("Material hot reload keeps the last usable material during partial saves") {
	GraphicsAssetProject project;
	const std::string path = project.PathTo("surface.material");
	Material original;
	original.Roughness = 0.25f;
	REQUIRE(MaterialLibrary::SaveToFile(path, original));
	const uint64_t guid = AssetRegistry::GetOrCreateAssetUUID(path);
	const Material* live = MaterialLibrary::Get(guid);
	REQUIRE(live != nullptr);
	REQUIRE(File::WriteAllText(path, "{\"roughness\":"));
	CHECK(MaterialLibrary::ReloadChangedFromDisk() == 0);
	CHECK(MaterialLibrary::Get(guid) == live);
	CHECK(*live == original);
	Material replacement = original;
	replacement.Roughness = 0.875f;
	REQUIRE(File::WriteAllText(path, Json::Stringify(MaterialToJson(replacement))));
	CHECK(MaterialLibrary::ReloadChangedFromDisk() == 1);
	CHECK(MaterialLibrary::Get(guid) == live);
	CHECK(*live == replacement);
}

TEST_CASE("Material hot reload retries a transient failure without another watcher event") {
	GraphicsAssetProject project;
	const std::string path = project.PathTo("surface.material");
	REQUIRE(MaterialLibrary::SaveToFile(path, Material{}));
	const uint64_t guid = AssetRegistry::GetOrCreateAssetUUID(path);
	const Material* live = MaterialLibrary::Get(guid);
	REQUIRE(live != nullptr);
	Material replacement;
	replacement.Roughness = 0.875f;
	const std::string contents = Json::Stringify(MaterialToJson(replacement));
	REQUIRE(File::WriteAllText(path, std::string(contents.size(), 'x')));
	CHECK(MaterialLibrary::ReloadChangedFromDisk() == 0);
	const FileStamp failedStamp = FileStamp::Read(path);
	REQUIRE(File::WriteAllText(path, contents));
	std::filesystem::last_write_time(Path::FromUtf8(path), failedStamp.WriteTime);
	REQUIRE(FileStamp::Read(path) == failedStamp);
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (std::chrono::steady_clock::now() < deadline) {
		const Material* current = MaterialLibrary::Get(guid);
		if (!current || current->Roughness == replacement.Roughness) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	CHECK(MaterialLibrary::Get(guid) == live);
	CHECK(*live == replacement);
}

TEST_CASE("glTF prefab keeps local hierarchy, shared geometry and inactive cameras and lights") {
	GraphicsAssetProject project;
	REQUIRE(project.WriteBuffer(2));
	REQUIRE(project.WriteMesh("scene.gltf") != 0);
	const auto source = project.PathTo("scene.gltf");
	const auto output = project.PathTo("scene.prefab");
	auto document = File::ReadAllText(source);
	const std::string original = R"("nodes":[{"mesh":0}])";
	document.replace(document.find(original), original.size(), R"(
		"scenes":[{"nodes":[0]}],
		"nodes":[{"translation":[2,0,0],"children":[1,2],"camera":0},
			{"translation":[0,3,0],"mesh":0,"camera":1},
			{"mesh":0,"extensions":{"KHR_lights_punctual":{"light":0}}},{"mesh":0}],
		"cameras":[{"type":"perspective","perspective":{"yfov":1,"znear":0.1}},
			{"type":"orthographic","orthographic":{"ymag":4,"xmag":5,"znear":0.2,"zfar":80}}],
		"extensionsRequired":["KHR_lights_punctual"],
		"extensions":{"KHR_lights_punctual":{"lights":[{"type":"spot","range":32}]}})");
	REQUIRE(File::WriteAllText(source, document));
	std::string error;
	REQUIRE_MESSAGE(ImportGltfPrefab(source, output, error, [&](const std::vector<std::string>& paths) {
		CHECK(paths.size() == 2);
		for (const auto& path : paths) CHECK_FALSE(File::Exists(path));
		return true;
	}), error);
	CHECK_FALSE(ImportGltfPrefab(source, output, error));
	auto scene = Scene::CreateDetachedScene("import");
	REQUIRE(SceneSerializer::LoadEntityFromFile(*scene, output) != entt::null);
	auto& registry = scene->GetRegistry();
	CHECK(Camera3DComponent::FindMain(*scene) == entt::null);
	CHECK(registry.view<Camera3DComponent>().size() == 2);
	REQUIRE(registry.view<SpotLightComponent>().size() == 1);
	for (auto e : registry.view<SpotLightComponent>()) {
		CHECK(registry.all_of<DisabledTag>(e));
		CHECK(registry.get<SpotLightComponent>(e).Range == 32);
	}
	const auto mesh = AssetRegistry::GetOrCreateAssetUUID(project.PathTo("scene.mesh-0.gltf"));
	REQUIRE(mesh != 0);
	REQUIRE(MeshLibrary::Get(mesh) != nullptr);
	CHECK(registry.view<MeshRendererComponent>().size() == 2);
	bool local = false;
	for (auto e : registry.view<MeshRendererComponent>()) {
		CHECK(registry.get<MeshRendererComponent>(e).CustomMesh == mesh);
		const auto& t = registry.get<Transform3DComponent>(e);
		if (t.Position.y == 3 && t.Position.x == 0) local = true;
	}
	CHECK(local);
	CHECK(File::ReadAllText(source) == document);
	document.replace(document.find("KHR_lights_punctual", document.find("extensionsRequired")), 19, "Unknown");
	REQUIRE(File::WriteAllText(source, document));
	CHECK_FALSE(ImportGltfPrefab(source, project.PathTo("unsupported.prefab"), error));
	CHECK(error.find("Unsupported required extension") != std::string::npos);
}

TEST_CASE("glTF prefab preserves embedded GLB geometry and rolls back a late collision") {
	GraphicsAssetProject project;
	REQUIRE(project.WriteBuffer(2));
	REQUIRE(project.WriteMesh("scene.gltf") != 0);
	auto document = File::ReadAllText(project.PathTo("scene.gltf"));
	const std::string uri = R"(,"uri":"shared.bin")";
	document.erase(document.find(uri), uri.size());
	while (document.size() % 4) document.push_back(' ');
	const auto binary = File::ReadAllBytes(project.PathTo("shared.bin"));
	std::vector<uint8_t> glb;
	auto word = [&](uint32_t n) {
		for (unsigned s = 0; s < 32; s += 8) glb.push_back(static_cast<uint8_t>(n >> s));
	};
	word(0x46546C67); word(2); word(static_cast<uint32_t>(28 + document.size() + binary.size()));
	word(static_cast<uint32_t>(document.size())); word(0x4E4F534A);
	glb.insert(glb.end(), document.begin(), document.end());
	word(static_cast<uint32_t>(binary.size())); word(0x004E4942);
	glb.insert(glb.end(), binary.begin(), binary.end());
	const auto input = project.PathTo("source.glb");
	REQUIRE(File::WriteAllBytes(input, glb));
	std::string error;
	REQUIRE_MESSAGE(ImportGltfPrefab(input, project.PathTo("scene.prefab"), error), error);
	MeshAsset mesh;
	REQUIRE(MeshLibrary::LoadAssetFromFile(project.PathTo("scene.mesh-0.glb"), mesh));
	REQUIRE(mesh.Data.Vertices.size() == 3);
	CHECK(mesh.Data.Vertices[2].Position[1] == 2);
	const auto* loaded = MeshLibrary::Get(AssetRegistry::GetOrCreateAssetUUID(project.PathTo("scene.mesh-0.glb")));
	REQUIRE(loaded);
	CHECK(loaded->BoundsMax.y == 2);
	const auto conflict = project.PathTo("existing.prefab");
	REQUIRE(File::WriteAllText(conflict, "preserve"));
	CHECK_FALSE(ImportGltfPrefab(input, conflict, error));
	CHECK(File::ReadAllText(conflict) == "preserve");
	CHECK_FALSE(File::Exists(project.PathTo("existing.mesh-0.glb")));
	CHECK_FALSE(File::Exists(project.PathTo("existing.mesh-0.glb.meta")));
}

TEST_CASE("glTF hot reload keeps usable geometry until all exported files are ready") {
	GraphicsAssetProject project;
	REQUIRE(project.WriteBuffer(2.0f));
	const uint64_t guid = project.WriteMesh("model.gltf");
	const MeshAsset* live = MeshLibrary::Get(guid);
	REQUIRE(live != nullptr);
	const uint32_t revision = live->Revision;
	const std::string modelPath = project.PathTo("model.gltf");
	const std::string model = File::ReadAllText(modelPath);
	SUBCASE("The model JSON is temporarily truncated") {
		REQUIRE(File::WriteAllText(modelPath, "{"));
	}
	SUBCASE("The external buffer is only partially written") {
		REQUIRE(File::WriteAllBytes(project.PathTo("shared.bin"), std::vector<uint8_t>{ 0 }));
	}
	SUBCASE("An atomic replacement temporarily removes the model") {
		REQUIRE(std::filesystem::remove(Path::FromUtf8(modelPath)));
	}
	CHECK(MeshLibrary::ReloadChangedFromDisk() == 0);
	CHECK(MeshLibrary::Get(guid) == live);
	CHECK(live->Revision == revision);
	CHECK(live->BoundsMax.y == doctest::Approx(2.0f));
	REQUIRE(File::WriteAllText(modelPath, model));
	REQUIRE(project.WriteBuffer(7.0f));
	CHECK(MeshLibrary::ReloadChangedFromDisk() == 1);
	CHECK(MeshLibrary::Get(guid) == live);
	CHECK(live->Revision != revision);
	CHECK(live->BoundsMax.y == doctest::Approx(7.0f));
	CHECK(MeshLibrary::ReloadChangedFromDisk() == 0);
}

TEST_CASE("glTF hot reload refreshes every mesh sharing an externally changed buffer") {
	GraphicsAssetProject project;
	REQUIRE(project.WriteBuffer(2.0f));
	const uint64_t a = project.WriteMesh("a.gltf");
	const uint64_t b = project.WriteMesh("b.gltf");
	REQUIRE(a != 0);
	REQUIRE(b != 0);
	REQUIRE(MeshLibrary::Get(a) != nullptr);
	REQUIRE(MeshLibrary::Get(b) != nullptr);
	const uint32_t revisionA = MeshLibrary::Get(a)->Revision;
	const uint32_t revisionB = MeshLibrary::Get(b)->Revision;
	const FileStamp modelStamp = FileStamp::Read(project.PathTo("a.gltf"));
	const auto oldTime = std::filesystem::last_write_time(Path::FromUtf8(project.PathTo("shared.bin")));
	REQUIRE(project.WriteBuffer(7.0f));
	std::filesystem::last_write_time(Path::FromUtf8(project.PathTo("shared.bin")), oldTime + std::chrono::seconds(2));
	CHECK(FileStamp::Read(project.PathTo("a.gltf")) == modelStamp);
	CHECK(MeshLibrary::ReloadChangedFromDisk() == 2);
	REQUIRE(MeshLibrary::Get(a) != nullptr);
	REQUIRE(MeshLibrary::Get(b) != nullptr);
	CHECK(MeshLibrary::Get(a)->Revision != revisionA);
	CHECK(MeshLibrary::Get(b)->Revision != revisionB);
	CHECK(MeshLibrary::Get(a)->BoundsMax.y == doctest::Approx(7.0f));
	CHECK(MeshLibrary::Get(b)->BoundsMax.y == doctest::Approx(7.0f));
	CHECK(MeshLibrary::ReloadChangedFromDisk() == 0);
}

TEST_CASE("glTF hot reload notices a missing external buffer becoming available") {
	GraphicsAssetProject project;
	const uint64_t guid = project.WriteMesh("missing.gltf");
	REQUIRE(guid != 0);
	CHECK(MeshLibrary::Get(guid) == nullptr);
	REQUIRE(project.WriteBuffer(3.0f));
	CHECK(MeshLibrary::ReloadChangedFromDisk() == 1);
	REQUIRE(MeshLibrary::Get(guid) != nullptr);
	CHECK(MeshLibrary::Get(guid)->BoundsMax.y == doctest::Approx(3.0f));
}

TEST_CASE("Mesh cache releases idle file assets without evicting frame consumers or runtime ownership") {
	GraphicsAssetProject project;
	REQUIRE(project.WriteBuffer(2.0f));
	const uint64_t active = project.WriteMesh("active.gltf");
	const uint64_t idle = project.WriteMesh("idle.gltf");
	CAPTURE(active);
	CAPTURE(idle);
	const MeshAsset* activeAsset = MeshLibrary::Get(active);
	const MeshAsset* idleAsset = MeshLibrary::Get(idle);
	REQUIRE(activeAsset != nullptr);
	REQUIRE(idleAsset != nullptr);
	const uint32_t activeRevision = activeAsset->Revision;
	const uint32_t idleRevision = idleAsset->Revision;
	const uint64_t runtime = MeshLibrary::CreateRuntime();
	struct Cleanup {
		uint64_t Guid;
		~Cleanup() { MeshLibrary::DestroyRuntime(Guid); }
	} cleanup{ runtime };

	const auto immediate = std::chrono::milliseconds(0);
	CHECK(MeshLibrary::PurgeUnused(immediate) == 0);
	CHECK(activeAsset->Revision == activeRevision);
	CHECK(idleAsset->Revision == idleRevision);
	CHECK(MeshLibrary::Get(active)->Revision == activeRevision);
	CHECK(MeshLibrary::PurgeUnused(immediate) == 1);
	CHECK(MeshLibrary::Get(active)->Revision == activeRevision);
	REQUIRE(MeshLibrary::Get(idle) != nullptr);
	CHECK(MeshLibrary::Get(idle)->Revision != idleRevision);
	CHECK(MeshLibrary::IsLiveRuntime(runtime));

	CHECK(MeshLibrary::PurgeUnused() == 0);
	CHECK(MeshLibrary::PurgeUnused() == 0);
	CHECK(MeshLibrary::PurgeUnused(immediate) == 2);
	CHECK(MeshLibrary::IsLiveRuntime(runtime));
}

TEST_CASE("Mesh cache retries failed assets after idle eviction") {
	GraphicsAssetProject project;
	const uint64_t guid = project.WriteMesh("initially-missing.gltf");
	CHECK(MeshLibrary::Get(guid) == nullptr);
	CHECK(MeshLibrary::PurgeUnused(std::chrono::milliseconds(0)) == 0);
	CHECK(MeshLibrary::PurgeUnused(std::chrono::milliseconds(0)) == 1);
	REQUIRE(project.WriteBuffer(4.0f));
	REQUIRE(MeshLibrary::Get(guid) != nullptr);
	CHECK(MeshLibrary::Get(guid)->BoundsMax.y == doctest::Approx(4.0f));
}

TEST_CASE("Asset registry cold reads preserve GUIDs and repair duplicate sidecars before the warm scan") {
	GraphicsAssetProject fixture;
	const bool ownPool = !JobSystem::IsInitialized();
	if (ownPool) JobSystem::Initialize(JobSystemSpec{ 3 });
	struct Cleanup {
		bool OwnPool;
		~Cleanup() { if (OwnPool) JobSystem::Shutdown(); }
	} cleanup{ ownPool };

	constexpr uint64_t base = 0x7138000000000a00ull;
	const auto assets = fixture.Root / "Assets";
	bool nested = false;
	SUBCASE("flat directory") {}
	SUBCASE("two subtrees and a file at the root") {
		nested = true;
		std::filesystem::create_directories(assets / "A" / "Nested");
		std::filesystem::create_directories(assets / "Z");
	}
	const auto path = [&](int i) {
		auto folder = assets;
		if (nested && i != 48) folder /= (i < 48 ? "A/Nested" : "Z");
		return folder / (std::to_string(i) + ".prefab");
	};
	for (int i = 0; i < 96; ++i) REQUIRE(GraphicsAssetProject::WriteAsset(path(i), base + i));
	REQUIRE(GraphicsAssetProject::WriteAsset(path(96), base));
	REQUIRE(File::WriteAllText(Path::ToUtf8(path(97)), "{}"));
	if (nested) REQUIRE(GraphicsAssetProject::WriteAsset(path(48), base));

	// The first claimant in the platform's traversal order owns the original GUID.
	std::filesystem::path owner;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(assets)) {
		if (entry.path() == path(0) || entry.path() == path(96) || (nested && entry.path() == path(48))) {
			owner = entry.path();
			break;
		}
	}
	REQUIRE_FALSE(owner.empty());
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	std::vector<uint64_t> ids;
	std::unordered_set<uint64_t> unique;
	for (int i = 0; i < 98; ++i) {
		const auto id = AssetRegistry::GetOrCreateAssetUUID(Path::ToUtf8(path(i)));
		REQUIRE(id != 0);
		CHECK(unique.insert(id).second);
		if (i > 0 && i < 96 && !(nested && i == 48)) CHECK(id == base + i);
		ids.push_back(id);
	}
	CHECK(AssetRegistry::ResolvePath(base) == Path::ToUtf8(Path::CanonicalIdentity(owner)));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	for (int i = 0; i < 98; ++i)
		CHECK(AssetRegistry::ResolvePath(ids[i]) == Path::ToUtf8(Path::CanonicalIdentity(path(i))));
}

TEST_CASE("Asset registry rechecks a flat directory when the file count stays constant") {
	GraphicsAssetProject fixture;
	const bool ownPool = !JobSystem::IsInitialized();
	if (ownPool) JobSystem::Initialize(JobSystemSpec{ 3 });
	struct Cleanup {
		bool OwnPool;
		~Cleanup() { if (OwnPool) JobSystem::Shutdown(); }
	} cleanup{ ownPool };

	constexpr uint64_t base = 0x7138000000000c00ull;
	const auto folder = fixture.Root / "Assets" / "Flat";
	std::filesystem::create_directories(folder);
	for (int i = 0; i < 80; ++i)
		REQUIRE(GraphicsAssetProject::WriteAsset(folder / (std::to_string(i) + ".prefab"), base + i));
	const auto original = folder / "7.prefab";
	const auto renamed = folder / "nested" / "renamed.PNG";
	const auto sidecar = Path::ToUtf8(original) + ".meta";
	// The GUID is beyond the small-file buffer.
	REQUIRE(File::WriteAllText(sidecar, std::string(5000, ' ') + "{\"AssetGUID\":\"" + std::to_string(base + 7) + "\"}"));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::PeekKind(base + 7) == AssetKind::Prefab);
	REQUIRE(AssetRegistry::ResolvePath(base + 200).empty());
	CHECK(AssetRegistry::ResolvePath(base + 7) == Path::ToUtf8(Path::CanonicalIdentity(original)));

	std::filesystem::create_directories(renamed.parent_path());
	std::filesystem::rename(original, renamed);
	const auto movedMeta = Path::ToUtf8(renamed) + ".meta";
	std::filesystem::rename(Path::FromUtf8(sidecar), Path::FromUtf8(movedMeta));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::PeekKind(base + 7) == AssetKind::Texture);
	CHECK(AssetRegistry::ResolvePath(base + 7) == Path::ToUtf8(Path::CanonicalIdentity(renamed)));

	REQUIRE(File::WriteAllText(movedMeta, "{\"AssetGUID\":\"" + std::to_string(base + 200) + "\"}"));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::PeekKind(base + 7) == AssetKind::Unknown);
	CHECK(AssetRegistry::PeekKind(base + 200) == AssetKind::Texture);
	CHECK(AssetRegistry::ResolvePath(base + 200) == Path::ToUtf8(Path::CanonicalIdentity(renamed)));

	// Loading a trusted snapshot can change the maps' iteration order.
	// A later miss must leave the unchanged snapshot alone.
	const auto snapshot = fixture.Root / ".funke" / "asset-registry.cache";
	REQUIRE(std::filesystem::is_regular_file(snapshot));
	const auto bytes = File::ReadAllText(Path::ToUtf8(snapshot));
	std::filesystem::last_write_time(snapshot, std::filesystem::last_write_time(snapshot) - std::chrono::seconds(10));
	const auto stamp = std::filesystem::last_write_time(snapshot);
	AssetRegistry::SetAssetsImmutable(true);
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	const auto scans = AssetRegistry::GetRebuildCount();
	CHECK(AssetRegistry::ResolvePath(base + 201).empty());
	CHECK(AssetRegistry::GetRebuildCount() == scans + 1);
	CHECK(File::ReadAllText(Path::ToUtf8(snapshot)) == bytes);
	CHECK(std::filesystem::last_write_time(snapshot) == stamp);
}

TEST_CASE("Asset registry frame aliases follow project changes and explicit sync") {
	GraphicsAssetProject fixture;
	constexpr uint64_t id = 0x7138000000000b00ull;
	const auto other = fixture.Root / "Other";
	std::filesystem::create_directories(other);
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "first.prefab", id));
	REQUIRE(GraphicsAssetProject::WriteAsset(other / "second.prefab", id));
	struct StopFrames {
		~StopFrames() { AssetRegistry::NotifyFramesStopped(); }
	} stopFrames;
	AssetRegistry::NotifyFrame();
	auto& root = ProjectManager::GetCurrentProject()->AssetsDirectory;
	root = Path::ToUtf8(fixture.Root / "." / "Assets");
	CHECK(AssetRegistry::ResolvePath(id).ends_with("first.prefab"));
	CHECK(AssetRegistry::GetKind(id) == AssetKind::Prefab);
	root = Path::ToUtf8(fixture.Root / "." / "Other");
	CHECK(AssetRegistry::ResolvePath(id).ends_with("second.prefab"));
	AssetRegistry::NotifyFrame();
	CHECK(AssetRegistry::ResolvePath(id).ends_with("second.prefab"));
	root = Path::ToUtf8(fixture.Root / "." / "Assets");
	AssetRegistry::Sync();
	CHECK(AssetRegistry::ResolvePath(id).ends_with("first.prefab"));
}

TEST_CASE("Animation cache reloads external edits independently of inspector reads and failed parses") {
	GraphicsAssetProject fixture;
	auto exercise = [&]<class Library, class Asset>(const char* name, Asset before, Asset after, auto value) {
		Library::Clear();
		const auto path = fixture.PathTo(name);
		REQUIRE(Library::SaveToFile(path, before));
		const auto id = AssetRegistry::GetOrCreateAssetUUID(path);
		REQUIRE(id != 0);
		const auto first = Library::Get(id);
		REQUIRE(first);
		const auto original = File::ReadAllText(path);
		REQUIRE(Library::SaveToFile(path, after));
		Asset inspected;
		REQUIRE(Library::LoadFromFile(path, inspected));
		CHECK(value(inspected) == value(after));
		CHECK(Library::ReloadChangedFromDisk() == 1);
		CHECK(Library::ReloadChangedFromDisk() == 0);
		const auto second = Library::Get(id);
		REQUIRE(second);
		CHECK(value(*second) == value(after));
		CHECK(value(*first) == value(before));

		const auto revision = AnimationClipLibrary::GetRevision();
		REQUIRE(File::WriteAllText(path, "{"));
		CHECK(Library::ReloadChangedFromDisk() == 0);
		CHECK(Library::ReloadChangedFromDisk() == 0);
		CHECK(Library::Get(id) == second);
		CHECK(AnimationClipLibrary::GetRevision() == revision);
		REQUIRE(File::WriteAllText(path, original));
		CHECK(Library::ReloadChangedFromDisk() == 1);
		REQUIRE(Library::Get(id));
		CHECK(value(*Library::Get(id)) == value(before));
		REQUIRE(Library::Save(id, after));
		CHECK(Library::ReloadChangedFromDisk() == 0);
		CHECK(value(*Library::Get(id)) == value(after));
		Library::Clear();
	};

	AnimationClip longer;
	longer.Length = 222.0f;
	exercise.operator()<AnimationClipLibrary>("walk.anim", AnimationClip{}, longer, [](const auto& clip) { return clip.Length; });
	AnimatorController controller;
	controller.States.resize(1);
	controller.States.front().Name = "Run";
	exercise.operator()<AnimatorControllerLibrary>("hero.animctrl", AnimatorController{}, controller,
		[](const auto& c) { return c.States.size(); });
}

TEST_CASE("Animation cache throttles retries only for the unchanged broken version") {
	GraphicsAssetProject fixture;
	const auto path = fixture.PathTo("bad.anim");
	REQUIRE(File::WriteAllText(path, "{"));
	const auto id = AssetRegistry::GetOrCreateAssetUUID(path);
	REQUIRE(id != 0);
	static int attempts;
	attempts = 0;
	JsonAssetCache<int> cache([](const std::string&, int& out) {
		out = ++attempts;
		return attempts > 1;
	});
	CHECK_FALSE(cache.Get(id));
	CHECK(cache.ReloadChangedFromDisk() == 0);
	CHECK_FALSE(cache.Get(id));
	CHECK(attempts == 1);
	REQUIRE(File::WriteAllText(path, "{}"));
	CHECK(cache.ReloadChangedFromDisk() == 1);
	REQUIRE(cache.Get(id));
	CHECK(*cache.Get(id) == 2);
}

TEST_CASE("Default profiles preserve existing settings in a Unicode directory") {
	GraphicsAssetProject fixture;
	const auto folder = fixture.Root / std::filesystem::path(u8"試験");
	const auto file = Path::ToUtf8(folder / "Windows.build");
	FunkeBuildProfile original;
	original.Name = "Edited";
	original.IsolatedPrefs = true;
	REQUIRE(original.Save(file));
	const auto bytes = File::ReadAllBytes(file);
	REQUIRE_FALSE(bytes.empty());
	CHECK(FunkeBuildProfile::WriteDefaultProfiles(Path::ToUtf8(folder)) == 2);
	CHECK(FunkeBuildProfile::WriteDefaultProfiles(Path::ToUtf8(folder)) == 0);
	CHECK(File::ReadAllBytes(file) == bytes);
	CHECK(FunkeBuildProfile::Load(file).IsolatedPrefs);
	CHECK(File::Exists(Path::ToUtf8(folder / "macOS.build")));
	CHECK(File::Exists(Path::ToUtf8(folder / "Linux.build")));
}

TEST_CASE("Immediate imports reconcile moved folders and reused paths") {
	GraphicsAssetProject fixture;
	const auto oldDir = fixture.PathTo("old");
	const auto newDir = fixture.PathTo("new");
	const auto a = Path::ToUtf8(Path::FromUtf8(oldDir) / "a.png");
	const auto b = Path::ToUtf8(Path::FromUtf8(newDir) / "a.png");
	std::filesystem::create_directories(Path::FromUtf8(oldDir));
	REQUIRE(fixture.WriteAsset(Path::FromUtf8(a), 101));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	SUBCASE("Folder rename and copy are different") {
		REQUIRE(Directory::Rename(oldDir, "new"));
		CHECK(AssetRegistry::ImportAssetPathIncremental(b) == 101);
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::ResolvePath(101) == b);
		std::filesystem::create_directories(Path::FromUtf8(oldDir));
		REQUIRE(fixture.WriteAsset(Path::FromUtf8(a), 101));
		const auto copy = AssetRegistry::ImportAssetPathIncremental(a);
		CHECK(copy != 0);
		CHECK(copy != 101);
	}
	SUBCASE("An external rename beats the watcher") {
		std::filesystem::rename(Path::FromUtf8(oldDir), Path::FromUtf8(newDir));
		AssetRegistry::MarkDirty();
		CHECK(AssetRegistry::ImportAssetPathIncremental(b) == 101);
	}
	SUBCASE("Folder deletion releases children") {
		REQUIRE(Directory::Delete(oldDir));
		std::filesystem::create_directories(Path::FromUtf8(oldDir));
		REQUIRE(File::WriteAllText(a, "another"));
		const auto id = AssetRegistry::ImportAssetPathIncremental(a);
		CHECK(id != 0);
		CHECK(id != 101);
		CHECK(File::Exists(a + ".meta"));
	}
#ifdef FNK_PLATFORM_WINDOWS
	SUBCASE("Case-only folder rename") {
		REQUIRE(Directory::Rename(oldDir, "OLD"));
		const auto changed = Path::ToUtf8(Path::FromUtf8(fixture.PathTo("OLD")) / "a.png");
		CHECK(AssetRegistry::ImportAssetPathIncremental(changed) == 101);
	}
	SUBCASE("Delete using another spelling") {
		REQUIRE(Directory::Delete(fixture.PathTo("old/A.PNG")));
		REQUIRE(File::WriteAllText(a, "another"));
		CHECK(AssetRegistry::GetGUID(a) != 101);
		CHECK(File::Exists(a + ".meta"));
	}
#endif
	SUBCASE("A replacement brings its own identity to a move before watcher delivery") {
		const auto saved = a + ".saved.png";
		std::filesystem::rename(Path::FromUtf8(a), Path::FromUtf8(saved));
		std::filesystem::rename(Path::FromUtf8(a + ".meta"), Path::FromUtf8(saved + ".meta"));
		const auto dest = fixture.PathTo("replacement.png");
		uint64_t expected = 202;
		SUBCASE("With metadata") { REQUIRE(fixture.WriteAsset(Path::FromUtf8(a), expected)); }
		SUBCASE("Without metadata") { REQUIRE(File::WriteAllText(a, "new")); expected = 0; }
		REQUIRE(Directory::Move(a, dest));
		const auto actual = AssetRegistry::GetGUID(dest);
		REQUIRE(actual != 0);
		CHECK(actual != 101);
		if (expected) CHECK(actual == expected);
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::ResolvePath(101) == saved);
		CHECK(AssetRegistry::ResolvePath(actual) == dest);
	}
	SUBCASE("An unindexed source takes a stale destination") {
		std::filesystem::rename(Path::FromUtf8(a), Path::FromUtf8(a + ".old"));
		std::filesystem::rename(Path::FromUtf8(a + ".meta"), Path::FromUtf8(a + ".old.meta"));
		const auto fresh = fixture.PathTo("fresh.png");
		REQUIRE(fixture.WriteAsset(Path::FromUtf8(fresh), 123));
		REQUIRE(Directory::Move(fresh, a));
		CHECK(AssetRegistry::GetGUID(a) == 123);
		CHECK(AssetRegistry::ResolvePath(101) == a + ".old");
		CHECK(AssetRegistry::ResolvePath(123) == a);
	}
	SUBCASE("Moving out of Assets removes the mapping") {
		REQUIRE(Directory::Move(a, Path::ToUtf8(fixture.Root / "outside.png")));
		CHECK(AssetRegistry::ResolvePath(101).empty());
	}
	SUBCASE("Do not edit import settings before repairing the identity") {
		const auto sidecar = Path::FromUtf8(a + ".meta");
		const auto stamp = FileStamp::Read(a + ".meta");
		const auto broken = R"({"AssetGUID":"bad"})";
		REQUIRE(File::WriteAllText(a + ".meta", broken));
		// Reproduce a same-size edit within one filesystem clock tick.
		std::filesystem::last_write_time(sidecar, stamp.WriteTime);
		REQUIRE(FileStamp::Read(a + ".meta") == stamp);
		TextureMeta meta;
		meta.HasImportBlock = true;
		CHECK_FALSE(AssetRegistry::WriteTextureMeta(a, meta));
		CHECK(File::ReadAllText(a + ".meta") == broken);
		CHECK_FALSE(File::Exists(a + ".meta.corrupt"));
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::GetGUID(a) != 0);
		CHECK(File::ReadAllText(a + ".meta.corrupt") == broken);
		CHECK(AssetRegistry::WriteTextureMeta(a, meta));
	}
}

TEST_CASE("Asset moves preserve occupied targets and their identities") {
	GraphicsAssetProject fixture;
	const auto a = fixture.PathTo("a.png");
	const auto b = fixture.PathTo("b.png");
	REQUIRE(fixture.WriteAsset(Path::FromUtf8(a), 101));
	REQUIRE(fixture.WriteAsset(Path::FromUtf8(b), 102));
	REQUIRE(File::WriteAllText(b, "target"));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	const auto metaA = File::ReadAllText(a + ".meta");
	const auto metaB = File::ReadAllText(b + ".meta");
	CHECK_FALSE(Directory::Move(a, b));
	CHECK_FALSE(Directory::Rename(a, "b.png"));
#ifdef FNK_PLATFORM_WINDOWS
	const auto lock = CreateFileW(Path::FromUtf8(b + ".meta").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	REQUIRE(lock != INVALID_HANDLE_VALUE);
	CHECK_FALSE(Directory::Move(a, b));
	CloseHandle(lock);
#endif
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(File::ReadAllText(a) == "{}");
	CHECK(File::ReadAllText(b) == "target");
	CHECK(File::ReadAllText(a + ".meta") == metaA);
	CHECK(File::ReadAllText(b + ".meta") == metaB);
	CHECK(AssetRegistry::ResolvePath(101) == a);
	CHECK(AssetRegistry::ResolvePath(102) == b);
	REQUIRE(std::filesystem::remove(Path::FromUtf8(b)));
	CHECK_FALSE(Directory::Move(a, b));
	CHECK(File::ReadAllText(b + ".meta") == metaB);
	REQUIRE(Directory::Rename(a, "A.png"));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	const auto renamed = fixture.PathTo("A.png");
	CHECK(AssetRegistry::GetGUID(renamed) == 101);
	const auto moved = fixture.PathTo("moved.png");
	REQUIRE(Directory::Move(renamed, moved));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::ResolvePath(101) == moved);
	CHECK(File::ReadAllText(moved) == "{}");
}

TEST_CASE("Asset deletion requires the sidecar to be removable") {
	GraphicsAssetProject fixture;
	const auto a = fixture.PathTo("delete.png");
	const auto meta = Path::FromUtf8(a + ".meta");
	REQUIRE(File::WriteAllText(a, "image"));
	REQUIRE(std::filesystem::create_directory(meta));
	CHECK_FALSE(Directory::Delete(a));
	CHECK(File::ReadAllText(a) == "image");
	REQUIRE(std::filesystem::remove(meta));
	REQUIRE(fixture.WriteAsset(Path::FromUtf8(a), 105));
	REQUIRE(AssetRegistry::ImportAssetPathIncremental(a) == 105);
#ifdef FNK_PLATFORM_WINDOWS
	const auto lock = CreateFileW(meta.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	REQUIRE(lock != INVALID_HANDLE_VALUE);
	CHECK_FALSE(Directory::Delete(a));
	CloseHandle(lock);
	const auto assetLock = CreateFileW(Path::FromUtf8(a).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	REQUIRE(assetLock != INVALID_HANDLE_VALUE);
	CHECK_FALSE(Directory::Delete(a));
	CloseHandle(assetLock);
	CHECK(File::Exists(a));
	CHECK(File::Exists(a + ".meta"));
	CHECK(AssetRegistry::ResolvePath(105) == a);
#endif
	REQUIRE(Directory::Delete(a));
	CHECK_FALSE(File::Exists(a + ".meta"));
	REQUIRE(File::WriteAllText(a, "new"));
	const auto fresh = AssetRegistry::ImportAssetPathIncremental(a);
	CHECK(fresh != 0);
	CHECK(fresh != 105);
	REQUIRE(std::filesystem::remove(meta));
	CHECK(Directory::Delete(a));
}

TEST_CASE("Malformed sidecars never claim a numeric prefix") {
	GraphicsAssetProject fixture;
	const auto a = fixture.PathTo("a.png");
	const auto b = fixture.PathTo("b.png");
	const auto text = R"({"AssetGUID":"123456789012345bad","import":{"custom":true}})";
	REQUIRE(File::WriteAllText(a, "image"));
	REQUIRE(File::WriteAllText(a + ".meta", text));
	REQUIRE(fixture.WriteAsset(Path::FromUtf8(b), 123456789012345ULL));
	SUBCASE("a different backup already exists") {
		REQUIRE(File::WriteAllText(a + ".meta.corrupt", "earlier backup"));
		CHECK(AssetRegistry::ImportAssetPathIncremental(a) == 0);
		CHECK(File::ReadAllText(a + ".meta") == text);
		CHECK(File::ReadAllText(a + ".meta.corrupt") == "earlier backup");
		return;
	}
	SUBCASE("invalid first") { REQUIRE(AssetRegistry::ImportAssetPathIncremental(a) != 0); }
	SUBCASE("valid first") { REQUIRE(AssetRegistry::ImportAssetPathIncremental(b) == 123456789012345ULL); }
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::ResolvePath(123456789012345ULL) == b);
	CHECK(File::ReadAllText(a + ".meta.corrupt") == text);
	CHECK(File::ReadAllText(a + ".meta").find("custom") != std::string::npos);
	for (const auto* invalid : { "-1", "18446744073709551616", " 12", "12x", "+12" }) {
		const auto path = fixture.PathTo((std::string("invalid") + invalid + ".png").c_str());
		REQUIRE(File::WriteAllText(path, "image"));
		const auto legacy = std::string("{\"uuid\":\"") + invalid + "\"}";
		REQUIRE(File::WriteAllText(path + ".meta", legacy));
		const auto id = AssetRegistry::ImportAssetPathIncremental(path);
		CHECK(id != 0);
		CHECK(id != 12);
		CHECK(id != UINT64_MAX);
		CHECK(File::ReadAllText(path + ".meta.corrupt") == legacy);
	}
}

TEST_CASE("Malformed animation and text references never bind the numeric prefix") {
	GraphicsAssetProject fixture;
	Json::Value data;
	REQUIRE(Json::TryParse(R"({"shader":"123oops","baseColorTexture":"-1","normalTexture":12.5,"emissiveTexture":"18446744073709551615"})", data));
	const auto material = MaterialFromJson(data);
	CHECK(material.Shader == 0);
	CHECK(material.BaseColorTexture == 0);
	CHECK(material.NormalTexture == 0);
	CHECK(material.EmissiveTexture == UINT64_MAX);
	auto path = fixture.PathTo("broken.animctrl");
	REQUIRE(File::WriteAllText(path, R"({"states":[{"name":"Idle","clip":"123bad","blendTree":{"motions":[{"clip":"456oops"}]}},{"name":"Run","clip":"123"}]})"));
	AnimatorController controller;
	REQUIRE(AnimatorControllerLibrary::LoadFromFile(path, controller));
	REQUIRE(controller.States.size() == 2);
	CHECK(controller.States[0].Clip == 0);
	REQUIRE(controller.States[0].BlendTree.Motions.size() == 1);
	CHECK(controller.States[0].BlendTree.Motions[0].Clip == 0);
	CHECK(controller.States[1].Clip == 123);
	REQUIRE(AnimatorControllerLibrary::SaveToFile(path, controller));
	AnimatorController restored;
	REQUIRE(AnimatorControllerLibrary::LoadFromFile(path, restored));
	REQUIRE(restored.States.size() == 2);
	CHECK(restored.States[0].Clip == 0);
	CHECK(restored.States[1].Clip == 123);
	auto scene = Scene::CreateDetachedScene("Text");
	Json::Value src;
	REQUIRE(Json::TryParse(R"({"uuid":"223344","name":"Probe","TextRenderer":{"fontAsset":"1234bad"}})", src));
	const auto entity = SceneSerializer::DeserializeEntityFromValue(*scene, src);
	REQUIRE(entity != entt::null);
	CHECK(static_cast<uint64_t>(scene->GetComponent<TextRendererComponent>(entity).FontAssetId) == 0);
	for (const auto* font : { "1234", "1234bad", "18446744073709551616" }) {
		Json::Value input = Json::Value::MakeObject();
		input.AddMember("fontAsset", Json::Value(font));
		REQUIRE(SceneSerializer::DeserializeComponent(*scene, entity, "TextRenderer", input));
		auto copy = Scene::CreateDetachedScene("Round trip");
		const auto loaded = SceneSerializer::DeserializeEntityFromValue(*copy, SceneSerializer::SerializeEntityFull(*scene, entity));
		REQUIRE(loaded != entt::null);
		const auto expected = std::string_view(font) == "1234" ? 1234ULL : 0ULL;
		CHECK(static_cast<uint64_t>(copy->GetComponent<TextRendererComponent>(loaded).FontAssetId) == expected);
	}
#if FUNKE_WITH_2D
	Json::Value mesh;
	REQUIRE(Json::TryParse(R"({"uuid":"223345","MeshRenderer2D":{"texture":"123bad"}})", mesh));
	const auto meshEntity = SceneSerializer::DeserializeEntityFromValue(*scene, mesh);
	REQUIRE(meshEntity != entt::null);
	REQUIRE(scene->HasComponent<MeshRenderer2DComponent>(meshEntity));
	CHECK(scene->GetComponent<MeshRenderer2DComponent>(meshEntity).Texture == 0);
#endif
}

TEST_CASE("Asset registry retries blocked metadata after a failed scan and direct lookup") {
	GraphicsAssetProject fixture;
	const auto source = fixture.PathTo("a.prefab");
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	REQUIRE(File::WriteAllText(source, "{}"));

	const auto blocker = Path::FromUtf8(source + ".meta");
	REQUIRE(std::filesystem::create_directory(blocker));
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	for (const auto& record : AssetRegistry::GetAssetsByKind(AssetKind::Prefab))
		CHECK(record.Path != source);
	CHECK(AssetRegistry::GetOrCreateAssetUUID(source) == 0);
	CHECK(AssetRegistry::ImportAssetPathIncremental(source) == 0);
	REQUIRE(std::filesystem::remove(blocker));
	const auto id = AssetRegistry::GetOrCreateAssetUUID(source);
	REQUIRE(id != 0);
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::GetOrCreateAssetUUID(source) == id);
}

TEST_CASE("Asset registry publishes only persisted identities across scans, collisions and moves") {
	GraphicsAssetProject fixture;
	const auto source = fixture.PathTo("a.prefab");
	const auto target = fixture.PathTo("b.prefab");
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	REQUIRE(File::WriteAllText(source, "{}"));

	const auto id = AssetRegistry::GetOrCreateAssetUUID(source);
	REQUIRE(id != 0);
	const auto metadata = File::ReadAllText(source + ".meta");
	REQUIRE_FALSE(metadata.empty());
	SUBCASE("A failed collision repair cannot displace the existing owner") {
		REQUIRE(File::WriteAllText(target, "{}"));
		REQUIRE(File::WriteAllText(target + ".meta", metadata));
		FileTesting::FailNextClose();
		CHECK(AssetRegistry::GetOrCreateAssetUUID(target) == 0);
		CHECK(AssetRegistry::ResolvePath(id) == source);
		CHECK(File::ReadAllText(target + ".meta") == metadata);
		const auto second = AssetRegistry::GetOrCreateAssetUUID(target);
		REQUIRE(second != 0);
		CHECK(second != id);
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::ResolvePath(second) == target);
		CHECK(AssetRegistry::ResolvePath(id) == source);
	}
	SUBCASE("A failed move retains its original mapping and can be retried") {
		const auto blocker = Path::FromUtf8(target + ".meta");
		REQUIRE(std::filesystem::create_directory(blocker));
		CHECK(AssetRegistry::MoveAssetPathIncremental(source, target) == 0);
		CHECK_FALSE(Directory::Rename(source, "b.prefab"));
		CHECK_FALSE(Directory::Move(source, target));
		CHECK(File::Exists(source));
		CHECK_FALSE(File::Exists(target));
		CHECK(File::ReadAllText(source + ".meta") == metadata);
		CHECK(AssetRegistry::ResolvePath(id) == source);
		REQUIRE(std::filesystem::remove(blocker));
		REQUIRE(Directory::Move(source, target));
		AssetRegistry::MarkDirty();
		AssetRegistry::Sync();
		CHECK(AssetRegistry::ResolvePath(id) == target);
	}
	SUBCASE("A failed rewrite can reuse an already persisted identity") {
		AssetRegistry::ForgetAssetPathIncremental(source);
		FileTesting::FailNextClose();
		CHECK(AssetRegistry::ImportAssetPathIncremental(source) == id);
		CHECK(File::ReadAllText(source + ".meta") == metadata);
	}
}

TEST_CASE("Asset registry recovers a moved prefab and a missing manifest entry in the same scene read") {
	GraphicsAssetProject fixture;
	constexpr uint64_t moved = 0x7138000000000c00ull;
	const auto assets = fixture.Root / "Assets";
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "moved.prefab", moved));
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "added.prefab", moved + 1));
	const std::string relative = "Nested Folder/\xc3\xa4.prefab";
	const auto existing = assets / Path::FromUtf8(relative);
	std::filesystem::create_directories(existing.parent_path());
	REQUIRE(GraphicsAssetProject::WriteAsset(existing, moved + 3));
	std::filesystem::create_directories(fixture.Root / ".funke");
	const auto snapshot = Path::ToUtf8(fixture.Root / ".funke" / "asset-registry.cache");
	REQUIRE(File::WriteAllText(snapshot,
		"FNKAR1\n" + std::to_string(moved) + "\t4\t0\t0\told.prefab\n"
		+ std::to_string(moved + 3) + "\t4\t0\t0\t" + relative + "\n"));
	AssetRegistry::SetAssetsImmutable(true);
	AssetRegistry::MarkDirty();
	AssetRegistry::Sync();
	CHECK(AssetRegistry::PeekKind(moved) == AssetKind::Prefab);
	CHECK(AssetRegistry::PeekKind(moved + 1) == AssetKind::Unknown);
	const auto scans = AssetRegistry::GetRebuildCount();
	SceneSerializer::PrefabReadScope reads;
	CHECK(AssetRegistry::ResolvePath(moved + 3) == Path::ToUtf8(Path::CanonicalIdentity(existing)));
	CHECK(AssetRegistry::GetRebuildCount() == scans);
	CHECK(AssetRegistry::ResolvePath(moved).ends_with("moved.prefab"));
	CHECK(AssetRegistry::ResolvePath(moved + 1).ends_with("added.prefab"));
	CHECK(AssetRegistry::ResolvePath(moved + 2).empty());
	CHECK(AssetRegistry::GetRebuildCount() == scans + 1);
	CHECK(File::ReadAllText(snapshot).find("\t" + relative + "\n") != std::string::npos);
}

TEST_CASE("Asset registry retains independent missing GUIDs until a real change") {
	GraphicsAssetProject fixture;
	constexpr uint64_t first = 0x7138000000000911ull;
	constexpr uint64_t second = first + 1;
	AssetRegistry::Sync();
	CHECK(AssetRegistry::ResolvePath(first).empty());
	CHECK(AssetRegistry::GetKind(second) == AssetKind::Unknown);
	const auto scans = AssetRegistry::GetRebuildCount();
	for (int i = 0; i < 5; ++i) {
		CHECK(AssetRegistry::GetKind(first) == AssetKind::Unknown);
		CHECK(AssetRegistry::ResolvePath(second).empty());
	}
	CHECK(AssetRegistry::GetRebuildCount() == scans);
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "restored.prefab", first));
	AssetRegistry::MarkDirty();
	CHECK(AssetRegistry::GetKind(first) == AssetKind::Prefab);
}

TEST_CASE("Asset FindAll binding preserves sorted GUID strings across size and copy calls") {
	GraphicsAssetProject fixture;
	const auto assets = fixture.Root / "Assets";
	constexpr uint64_t base = 0xD123000000000000ull;
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "B.material", base));
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "A.material", base + 1));
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "A.txt", base + 2));
	AssetRegistry::Sync();
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	const auto find = bindings.Asset_FindAllBuffer;
	const int kind = static_cast<int>(AssetKind::Material);
	const auto id = [](uint64_t value) { return "\"" + std::to_string(value) + "\""; };
	const auto expected = "[" + id(base + 1) + "," + id(base) + "]";
	const auto length = find(nullptr, kind, nullptr, 0);
	REQUIRE(length == static_cast<int>(expected.size()));
	std::vector<char> bytes(length + 1);
	CHECK(find("", kind, bytes.data(), length + 1) == length);
	CHECK(std::string(bytes.data()) == expected);
	CHECK(find("", kind, nullptr, 0) == length);
	CHECK(find("A", kind, bytes.data(), length + 1) < length);
	CHECK(std::string(bytes.data()) == "[" + id(base + 1) + "]");
	CHECK(find("A", kind, nullptr, 0) > 2);
	CHECK(find("A", static_cast<int>(AssetKind::Other), bytes.data(), length + 1) > 2);
	CHECK(std::string(bytes.data()) == "[" + id(base + 2) + "]");

	CHECK(find("", kind, nullptr, 0) == length);
	REQUIRE(GraphicsAssetProject::WriteAsset(assets / "C.material", base + 3));
	REQUIRE(AssetRegistry::ImportAssetPathIncremental(fixture.PathTo("C.material")) == base + 3);
	const auto grown = find("", kind, bytes.data(), length + 1);
	CHECK(grown > length);
	CHECK(bytes.back() == '\0');
	bytes.resize(grown + 1);
	CHECK(find("", kind, bytes.data(), grown + 1) == grown);
	CHECK(std::string(bytes.data()) == expected.substr(0, expected.size() - 1) + "," + id(base + 3) + "]");
	CHECK(find("", kind, nullptr, 0) == grown);
	REQUIRE(std::filesystem::remove(assets / "C.material"));
	AssetRegistry::MarkDirty();
	CHECK(find("", kind, bytes.data(), grown + 1) == length);
	CHECK(std::string(bytes.data()) == expected);
}

TEST_CASE("Asset FindAll checks dense groups without trusting deleted files") {
	GraphicsAssetProject fixture;
	const auto assets = fixture.Root / "Assets";
	constexpr uint64_t base = 0xD124000000000000ull;
	for (int i = 0; i < 32; ++i)
		REQUIRE(GraphicsAssetProject::WriteAsset(assets / (std::to_string(i) + ".material"), base + i));
	AssetRegistry::Sync();
	REQUIRE(std::filesystem::remove(assets / "4.material"));
	struct StopFrames { ~StopFrames() { AssetRegistry::NotifyFramesStopped(); } } stop;
	AssetRegistry::NotifyFrame();
	const auto records = AssetRegistry::FindAllForLoad(AssetKind::Material, "");
	REQUIRE(records.size() == 32);
	CHECK(AssetRegistry::Exists(base));
	CHECK_FALSE(AssetRegistry::Exists(base + 4));
	CHECK(AssetRegistry::FindAll(AssetKind::Material).size() == 31);
}

TEST_CASE("Asset registry shares one recovery scan across nested prefab reads and retries after changes") {
	GraphicsAssetProject fixture;
	constexpr uint64_t base = 0x7138000000000400ull;
	AssetRegistry::Sync();
	const auto scans = AssetRegistry::GetRebuildCount();
	{
		SceneSerializer::PrefabReadScope reads;
		for (uint64_t i = 0; i < 100; ++i) {
			SceneSerializer::PrefabReadScope nested;
			CHECK(AssetRegistry::ResolvePath(base + i).empty());
			CHECK(AssetRegistry::GetKind(base + 100 + i) == AssetKind::Unknown);
		}
		CHECK(AssetRegistry::GetRebuildCount() == scans + 1);
		REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "new.prefab", base + 1));
		AssetRegistry::MarkDirty();
		CHECK(AssetRegistry::GetKind(base + 1) == AssetKind::Prefab);
		REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "later.prefab", base + 2));
		CHECK_FALSE(AssetRegistry::ResolvePath(base + 2).empty());
		CHECK(AssetRegistry::GetKind(base + 3) == AssetKind::Unknown);
	}
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "late.prefab", base + 3));
	CHECK(AssetRegistry::GetKind(base + 3) == AssetKind::Prefab);
}

TEST_CASE("Asset registry uses a dirty lookup's own scan for missing IDs") {
	GraphicsAssetProject fixture;
	constexpr uint64_t id = 0x7138000000000e00ull;
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "present.prefab", id));
	AssetRegistry::MarkDirty();
	const auto scans = AssetRegistry::GetRebuildCount();
	{
		SceneSerializer::PrefabReadScope reads;
		SUBCASE("Path lookup") { CHECK(AssetRegistry::ResolvePath(id + 1).empty()); }
		SUBCASE("Kind lookup") { CHECK(AssetRegistry::GetKind(id + 1) == AssetKind::Unknown); }
		CHECK(AssetRegistry::GetKind(id) == AssetKind::Prefab);
		CHECK(AssetRegistry::ResolvePath(id + 2).empty());
		CHECK(AssetRegistry::GetRebuildCount() == scans + 1);
	}
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "late.prefab", id + 2));
	CHECK(AssetRegistry::ResolvePath(id + 2).ends_with("late.prefab"));
	CHECK(AssetRegistry::GetRebuildCount() == scans + 2);
}

TEST_CASE("Asset registry still recovers an ID missing from the first trusted manifest lookup") {
	GraphicsAssetProject fixture;
	constexpr uint64_t id = 0x7138000000000e10ull;
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "new.prefab", id));
	std::filesystem::create_directories(fixture.Root / ".funke");
	REQUIRE(File::WriteAllText(Path::ToUtf8(fixture.Root / ".funke" / "asset-registry.cache"),
		"FNKAR1\n" + std::to_string(id + 1) + "\t4\t0\t0\told.prefab\n"));
	AssetRegistry::SetAssetsImmutable(true);
	AssetRegistry::MarkDirty();
	const auto scans = AssetRegistry::GetRebuildCount();
	CHECK(AssetRegistry::ResolvePath(id).ends_with("new.prefab"));
	CHECK(AssetRegistry::GetRebuildCount() == scans + 2);
}

TEST_CASE("Asset catalog sorts UTF-8 filenames before paths and matches separated sidecars") {
	GraphicsAssetProject fixture;
	const auto root = fixture.Root / "Assets";
	constexpr uint64_t id = 0x7138000000000e20ull;
	for (const auto* folder : { "A", "B" }) std::filesystem::create_directories(root / folder);
	// In filename order the second file comes between a.hpp and a.hpp.meta.
	REQUIRE(GraphicsAssetProject::WriteAsset(root / "B" / "a.hpp", id));
	REQUIRE(GraphicsAssetProject::WriteAsset(root / "B" / "a.hpp.b.hpp", id + 1));
	REQUIRE(GraphicsAssetProject::WriteAsset(root / "A" / "a.hpp", id + 2));
	REQUIRE(GraphicsAssetProject::WriteAsset(root / "A" / "z.hpp", id + 3));
	REQUIRE(GraphicsAssetProject::WriteAsset(root / "B" / Path::FromUtf8("\xc3\xa4.hpp"), id + 4));
	for (int pass = 0; pass < 2; ++pass) {
		AssetRegistry::MarkDirty();
		std::vector<uint64_t> found;
		for (const auto& record : AssetRegistry::GetAssetsByKind(AssetKind::Script))
			if (record.Id >= id && record.Id <= id + 4) found.push_back(record.Id);
		CHECK(found == std::vector<uint64_t>{ id + 2, id, id + 1, id + 3, id + 4 });
	}
}

TEST_CASE("Asset registry incremental edits preserve indexes and refresh changed metadata") {
	GraphicsAssetProject fixture;
	constexpr uint64_t original = 0x7138000000000921ull;
	constexpr uint64_t replacement = original + 1;
	const auto path = fixture.Root / "Assets" / "texture.png";
	REQUIRE(GraphicsAssetProject::WriteAsset(path, original));
	AssetRegistry::Sync();
	const auto metaPath = Path::FromUtf8(Path::ToUtf8(path) + ".meta");
	const auto originalStamp = std::filesystem::last_write_time(metaPath);
	const auto scans = AssetRegistry::GetRebuildCount();
	uint64_t changedId = 0;
	CHECK_FALSE(AssetRegistry::RefreshAssetPathIncremental(Path::ToUtf8(path), false, changedId));
	CHECK(changedId == original);
	CHECK_FALSE(AssetRegistry::RefreshAssetPathIncremental(fixture.PathTo("missing.png"), false, changedId));
	CHECK(changedId == 0);
	CHECK_FALSE(File::Exists(fixture.PathTo("missing.png.meta")));
	CHECK(AssetRegistry::GetKind(original) == AssetKind::Texture);
	CHECK(AssetRegistry::GetRebuildCount() == scans);
	TextureMeta settings;
	settings.HasImportBlock = true;
	settings.Import.FilterMode = Filter::Point;
	REQUIRE(AssetRegistry::WriteTextureMeta(Path::ToUtf8(path), settings));
	CHECK(AssetRegistry::ReadTextureMeta(Path::ToUtf8(path)).Import.FilterMode == Filter::Point);
	settings.Import.FilterMode = Filter::Bilinear;
	REQUIRE(AssetRegistry::WriteTextureMeta(Path::ToUtf8(path), settings));
	CHECK(AssetRegistry::ReadTextureMeta(Path::ToUtf8(path)).Import.FilterMode == Filter::Bilinear);
	REQUIRE(GraphicsAssetProject::WriteAsset(path, replacement));
	std::filesystem::last_write_time(metaPath, originalStamp);
	CHECK(AssetRegistry::RefreshAssetPathIncremental(Path::ToUtf8(path), true, changedId));
	CHECK(changedId == replacement);
	CHECK(AssetRegistry::GetKind(replacement) == AssetKind::Texture);
	CHECK(AssetRegistry::GetRebuildCount() == scans);
	CHECK(AssetRegistry::GetKind(original) == AssetKind::Unknown);
	CHECK(AssetRegistry::ResolvePath(original).empty());
	CHECK(AssetRegistry::GetKind(replacement) == AssetKind::Texture);
}

TEST_CASE("Immutable texture loads reuse prefetched imports until metadata is invalidated") {
	GraphicsAssetProject fixture;
	constexpr uint64_t id = 0x7138000000000e71ull;
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "sprite.png", id));
	AssetRegistry::SetAssetsImmutable(true);
	const auto path = AssetRegistry::ResolvePath(id);
	REQUIRE_FALSE(path.empty());
	TextureMeta settings;
	settings.HasImportBlock = true;
	settings.Import.FilterMode = Filter::Point;
	REQUIRE(AssetRegistry::WriteTextureMeta(path, settings));
	REQUIRE(AssetRegistry::ReadTextureMeta(path).Import.FilterMode == Filter::Point);

	// Simulate an out-of-band edit between prefetch and the main-thread load.
	const auto resetImport = [&] {
		REQUIRE(File::WriteAllText(path + ".meta", "{\"AssetGUID\":\"" + std::to_string(id) + "\"}"));
	};
	resetImport();
	CHECK(AssetRegistry::ReadTextureMetaForLoad(id, path).HasImportBlock);
	AssetRegistry::MarkDirty();
	CHECK(AssetRegistry::ResolvePath(id) == path);
	CHECK_FALSE(AssetRegistry::ReadTextureMetaForLoad(id, path).HasImportBlock);

	REQUIRE(AssetRegistry::WriteTextureMeta(path, settings));
	CHECK(AssetRegistry::ReadTextureMetaForLoad(id, path).HasImportBlock);
	resetImport();
	AssetRegistry::SetAssetsImmutable(false);
	CHECK_FALSE(AssetRegistry::ReadTextureMetaForLoad(id, path).HasImportBlock);
}

TEST_CASE("Listed texture metadata follows fresh sidecars and explicit invalidation") {
	GraphicsAssetProject fixture;
	const auto path = fixture.PathTo("listed.png");
	const auto sidecar = Path::FromUtf8(AssetRegistry::GetMetaPath(path));
	REQUIRE(File::WriteAllText(path, "pixels"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(sidecar), R"({"import":{"filter":0}})"));
	const auto original = AssetRegistry::ReadTextureMeta(path).Import.FilterMode;
	const auto timestamp = std::filesystem::last_write_time(sidecar);
	auto read = [&] {
		return AssetRegistry::ReadListedTextureMeta(path, std::filesystem::directory_entry(sidecar)).Import.FilterMode;
	};
	CHECK(read() == original);
	REQUIRE(File::WriteAllText(Path::ToUtf8(sidecar), R"({"import":{"filter":1}} )"));
	std::filesystem::last_write_time(sidecar, timestamp);
	CHECK(read() != original);
	REQUIRE(File::WriteAllText(Path::ToUtf8(sidecar), R"({"import":{"filter":0}} )"));
	std::filesystem::last_write_time(sidecar, timestamp);
	AssetRegistry::MarkDirty();
	CHECK(read() == original);
	const auto other = fixture.PathTo("other.png");
	REQUIRE(File::WriteAllText(other + ".meta", R"({"import":{"filter":1}})"));
	CHECK(AssetRegistry::ReadListedTextureMeta(other, std::filesystem::directory_entry(sidecar)).Import.FilterMode != original);
	std::filesystem::remove(sidecar);
	CHECK_FALSE(AssetRegistry::ReadListedTextureMeta(path, {}).HasImportBlock);
}

TEST_CASE("Asset registry explicit invalidation refreshes metadata with an unchanged fingerprint") {
	GraphicsAssetProject fixture;
	const std::string path = fixture.PathTo("same-stamp.png");
	const std::string metaPath = path + ".meta";
	REQUIRE(File::WriteAllText(path, "pixels"));
	REQUIRE(File::WriteAllText(metaPath, R"({"import":{"filter":0}})"));
	const auto before = AssetRegistry::ReadTextureMeta(path).Import.FilterMode;
	const auto timestamp = std::filesystem::last_write_time(Path::FromUtf8(metaPath));
	REQUIRE(File::WriteAllText(metaPath, R"({"import":{"filter":1}})"));
	std::filesystem::last_write_time(Path::FromUtf8(metaPath), timestamp);
	AssetRegistry::MarkDirty();
	CHECK(AssetRegistry::ReadTextureMeta(path).Import.FilterMode != before);
}

TEST_CASE("Idle cache sweeps skip fresh frames and honor touches, inserts and forced expiry") {
	using namespace std::chrono_literals;
	using Sweep = Funke::IdleCacheSweep;
	const Sweep::Clock::time_point start{};
	Sweep sweep;
	std::unordered_map<int, Sweep::Clock::time_point> cache{{1, start}, {2, start}};
	int visits = 0;
	auto timestamp = [&](auto used) { ++visits; return used; };
	CHECK(sweep.Purge(cache, start, 2s, timestamp) == 0);
	cache[1] = start + 1s;
	cache[3] = start + 1s;
	CHECK(sweep.Purge(cache, start + 1999ms, 2s, timestamp) == 0);
	CHECK(visits == 2);
	CHECK(sweep.Purge(cache, start + 2s, 2s, timestamp) == 1);
	CHECK_FALSE(cache.contains(2));
	CHECK(sweep.Purge(cache, start + 2s, 0ms, timestamp) == 2);
	cache[4] = start + 3s;
	CHECK(sweep.Purge(cache, start + 4s, 2s, timestamp) == 0);
	CHECK(sweep.Purge(cache, start + 5s, 2s, timestamp) == 1);
}

TEST_CASE("Sprite lookups preserve first matches and rebuild after a metadata edit") {
	GraphicsAssetProject fixture;
	constexpr uint64_t id = 0x7138000000000935ull;
	REQUIRE(GraphicsAssetProject::WriteAsset(fixture.Root / "Assets" / "sheet.png", id));
	AssetRegistry::Sync();
	TextureMeta meta;
	meta.Border = { 1, 2, 3, 4 };
	meta.Sprites = {
		{ "tile", 8, 0, 16, 16, 0.25f, 0.75f, { 2, 3, 4, 5 } },
		{ "tile", 0, 0, 8, 8 },
		{ "a_long_sprite_name_for_reload", 24, 0, 8, 8 }
	};
	REQUIRE(AssetRegistry::WriteTextureMeta(fixture.PathTo("sheet.png"), meta));
	NotifySpriteSliceEpochBumped();
	CHECK(ResolveSpriteBorder(id, "") == meta.Border);
	CHECK(ResolveSpriteBorder(id, "tile") == meta.Sprites[0].Border);
	CHECK(ResolveSpriteUVRect(id, "tile", 32, 16).U0 == doctest::Approx(8.5f / 32));
	const auto geometry = ResolveSpriteSliceGeometry(id, "tile", 32, 16);
	CHECK(geometry.WidthPx == 16);
	CHECK(geometry.PivotX == 0.25f);
	CHECK(geometry.PivotY == 0.75f);

	meta.Sprites.erase(meta.Sprites.begin());
	meta.Sprites.back().Border.Left = 3;
	REQUIRE(AssetRegistry::WriteTextureMeta(fixture.PathTo("sheet.png"), meta));
	NotifySpriteSliceEpochBumped();
	CHECK(ResolveSpriteBorder(id, "tile").IsZero());
	CHECK(ResolveSpriteBorder(id, "a_long_sprite_name_for_reload").Left == 3);
	CHECK(ResolveSpriteSliceGeometry(id, "tile", 32, 16).WidthPx == 8);
	CHECK(ResolveSpriteUVRect(id, "tile", 32, 16).U0 == doctest::Approx(0.5f / 32));
}

TEST_CASE("Preloading meshes in parallel matches loading them one by one") {
	GraphicsAssetProject project;
	constexpr int k_Meshes = 24;
	std::vector<uint64_t> guids;
	std::vector<std::string> paths;
	for (int i = 0; i < k_Meshes; ++i) {
		// A grid whose corners share vertices, larger for every file.
		const int size = 2 + i;
		std::string obj;
		for (int y = 0; y <= size; ++y) for (int x = 0; x <= size; ++x) {
			obj += "v " + std::to_string(x * 0.25f) + " " + std::to_string(i) + " " + std::to_string(y * -0.5f) + "\n";
			obj += "vt " + std::to_string(float(x) / size) + " " + std::to_string(float(y) / size) + "\n";
		}
		for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
			const int a = y * (size + 1) + x + 1, b = a + 1, c = b + size + 1, d = a + size + 1;
			obj += "f";
			for (const int corner : { a, b, c, d }) obj += " " + std::to_string(corner) + "/" + std::to_string(corner);
			obj += "\n";
		}
		paths.push_back(project.PathTo(("grid" + std::to_string(i) + ".obj").c_str()));
		REQUIRE(File::WriteAllText(paths.back(), obj));
		guids.push_back(AssetRegistry::GetOrCreateAssetUUID(paths.back()));
	}
	const std::string broken = project.PathTo("broken.obj");
	REQUIRE(File::WriteAllText(broken, "v 0 zero 0\n"));
	const uint64_t brokenGuid = AssetRegistry::GetOrCreateAssetUUID(broken);

	std::vector<uint64_t> request = guids;
	request.insert(request.end(), { guids.front(), 0, brokenGuid, 0x1234567 });
	MeshLibrary::Preload(request);
	CHECK(MeshLibrary::FindLoaded(brokenGuid) == nullptr);
	for (int i = 0; i < k_Meshes; ++i) {
		const MeshAsset* loaded = MeshLibrary::FindLoaded(guids[i]);
		REQUIRE(loaded);
		MeshAsset alone;
		REQUIRE(MeshLibrary::LoadAssetFromFile(paths[i], alone));
		const int size = 2 + i;
		CHECK(loaded->Data.Vertices.size() == static_cast<size_t>((size + 1) * (size + 1)));
		REQUIRE(loaded->Data.Vertices.size() == alone.Data.Vertices.size());
		CHECK(std::memcmp(loaded->Data.Vertices.data(), alone.Data.Vertices.data(), sizeof(MeshVertex) * alone.Data.Vertices.size()) == 0);
		CHECK(loaded->Data.Indices == alone.Data.Indices);
		CHECK(loaded->BoundsMax.y == doctest::Approx(static_cast<float>(i)));
		CHECK(MeshLibrary::Get(guids[i]) == loaded);
	}
	const auto revision = MeshLibrary::Get(guids[0])->Revision;
	MeshLibrary::Preload(guids);
	CHECK(MeshLibrary::Get(guids[0])->Revision == revision);
	for (const uint64_t guid : guids) MeshLibrary::Invalidate(guid);
	MeshLibrary::Invalidate(brokenGuid);
}

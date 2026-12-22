#include <doctest/doctest.h>

#include "Assets/AssetRegistry.hpp"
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
#include "Serialization/File.hpp"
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
			Root = std::filesystem::temp_directory_path() / ("FunkeGraphicsAssets_" +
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
	CHECK(MaterialLibrary::ReloadChangedFromDisk() == 1);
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
	CHECK_FALSE(AssetRegistry::RefreshAssetPathIncremental(Path::ToUtf8(path), false));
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
	CHECK(AssetRegistry::RefreshAssetPathIncremental(Path::ToUtf8(path), true));
	CHECK(AssetRegistry::GetKind(replacement) == AssetKind::Texture);
	CHECK(AssetRegistry::GetRebuildCount() == scans);
	CHECK(AssetRegistry::GetKind(original) == AssetKind::Unknown);
	CHECK(AssetRegistry::ResolvePath(original).empty());
	CHECK(AssetRegistry::GetKind(replacement) == AssetKind::Texture);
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

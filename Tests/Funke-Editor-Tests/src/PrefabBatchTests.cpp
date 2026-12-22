#include <doctest/doctest.h>
#include "Assets/AssetRegistry.hpp"
#include "Bridge/EditorSceneEdit.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Core/Application.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Undo/UndoStack.hpp"
#include <chrono>
#include <filesystem>

using namespace Funke;

namespace {
	constexpr uint64_t k_PrefabGuid = 793001;

	// A temporary project holding Assets/Crate.prefab: a "Crate" root with Transform2D and one "Lid" child.
	struct PrefabProject {
		std::filesystem::path Root;
		std::unique_ptr<FunkeProject> Previous;
		PrefabProject() {
			if (auto* previous = ProjectManager::GetCurrentProject()) Previous = std::make_unique<FunkeProject>(*previous);
			Root = std::filesystem::temp_directory_path() / ("FunkePrefabBatchTest_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "Assets");
			auto project = std::make_unique<FunkeProject>(); project->Name = "PrefabBatch";
			project->RootDirectory = Path::ToUtf8(Root); project->AssetsDirectory = Path::ToUtf8(Root / "Assets");
			ProjectManager::SetCurrentProject(std::move(project)); SceneSerializer::ClearCachedPrefabRoots(); PrefabTemplateCache::Get().InvalidateAll();

			auto source = Scene::CreateDetachedScene("Source");
			Entity crate = source->CreateEntity("Crate");
			Entity lid = source->CreateEntity("Lid");
			lid.SetParent(crate);
			const std::string path = Path::ToUtf8(Root / "Assets" / "Crate.prefab");
			Json::Value meta = Json::Value::MakeObject(); meta.AddMember("AssetGUID", std::to_string(k_PrefabGuid)); meta.AddMember("kind", "Prefab");
			REQUIRE(File::WriteAllText(path, Json::Stringify(SceneSerializer::SerializePrefabSource(*source, crate.GetHandle()))));
			REQUIRE(File::WriteAllText(path + ".meta", Json::Stringify(meta)));
			AssetRegistry::ImportAssetPathIncremental(path);
			SceneSerializer::ForgetCachedPrefabRoot(path); PrefabTemplateCache::Get().Invalidate(k_PrefabGuid);
		}
		~PrefabProject() {
			SceneSerializer::ClearCachedPrefabRoots(); ProjectManager::SetCurrentProject(std::move(Previous));
			std::error_code error;
			if (Root.parent_path() == std::filesystem::temp_directory_path() && Root.filename().string().starts_with("FunkePrefabBatchTest_")) std::filesystem::remove_all(Root, error);
		}
	};

	Json::Value Batch(const std::string& operations) {
		Json::Value request;
		std::string error;
		REQUIRE_MESSAGE(Json::TryParse("{\"operations\":[" + operations + "]}", request, &error), error);
		return request;
	}
	bool Ok(const Json::Value& result) { return result.FindMember("ok") && result.FindMember("ok")->AsBoolOr(false); }
	std::string Code(const Json::Value& result) { return result.FindMember("code") ? result.FindMember("code")->AsStringOr() : std::string(); }
	std::string Id(Scene& scene, EntityHandle handle) { return std::to_string(scene.GetEntityPersistentID(handle)); }
	EntityHandle Resolve(Scene& scene, const std::string& id) {
		EntityHandle handle = entt::null;
		scene.TryResolveEntityRef(std::stoull(id), handle);
		return handle;
	}
	EntityHandle FirstChild(Scene& scene, EntityHandle parent) {
		const auto& children = scene.GetComponent<HierarchyComponent>(parent).Children;
		return children.empty() ? entt::null : children.front();
	}
}

TEST_CASE("Agent batches instantiate a prefab by path, edit it in the same batch and undo it as one step") {
	Application app; RegisterBuiltInComponents(SceneManager::GetComponentRegistry()); PrefabProject project;
	auto scene = Scene::CreateDetachedScene("Instantiate");
	Entity holder = scene->CreateEntity("Holder");
	const std::string holderId = Id(*scene, holder.GetHandle());
	scene->ClearDirty();
	UndoStack history;
	const auto result = EditorSceneEdit::Apply(*scene, history, Batch(
		R"({"op":"prefab.instantiate","localId":"c","prefab":"Assets/Crate.prefab","name":"Crate A"},)"
		R"({"op":"entity.parent","entity":{"localId":"c"},"parent":{"id":")" + holderId + R"("}},)"
		R"({"op":"property.set","entity":{"localId":"c"},"component":"Transform2D","property":"Position","value":[4,5]})"));
	REQUIRE_MESSAGE(Ok(result), Json::Stringify(result));
	const std::string crateId = result.FindMember("created")->FindMember("c")->AsStringOr();
	for (int phase = 0; phase < 3; ++phase) {
		const EntityHandle crate = Resolve(*scene, crateId);
		if (phase == 1) {
			CHECK(crate == entt::null);
			REQUIRE_FALSE(history.Redo(*scene).empty());
			continue;
		}
		REQUIRE(crate != entt::null);
		CHECK(scene->GetEntityOrigin(crate) == EntityOrigin::Prefab);
		CHECK(static_cast<uint64_t>(scene->GetPrefabGUID(crate)) == k_PrefabGuid);
		CHECK(scene->GetComponent<NameComponent>(crate).Name == "Crate A");
		CHECK(Id(*scene, scene->GetEntity(crate).GetParent().GetHandle()) == holderId);
		CHECK(scene->GetComponent<Transform2DComponent>(crate).LocalPosition.x == doctest::Approx(4.0f));
		const EntityHandle lid = FirstChild(*scene, crate);
		REQUIRE(lid != entt::null);
		CHECK(scene->GetEntityOrigin(lid) == EntityOrigin::Prefab);
		if (phase == 0) REQUIRE_FALSE(history.Undo(*scene).empty());
	}
	CHECK_FALSE(history.CanRedo());
}

TEST_CASE("Agent batches reject unknown prefabs and non-instances before changing anything") {
	Application app; RegisterBuiltInComponents(SceneManager::GetComponentRegistry()); PrefabProject project;
	auto scene = Scene::CreateDetachedScene("Rejections");
	Entity plain = scene->CreateEntity("Plain");
	scene->ClearDirty();
	const auto revision = scene->GetRevision();
	UndoStack history;
	CHECK(Code(EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.instantiate","localId":"x","prefab":"Assets/Missing.prefab"})"))) == "prefab_not_found");
	CHECK(Code(EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.instantiate","localId":"x","prefab":"12345"})"))) == "prefab_not_found");
	for (const char* op : { "prefab.revert", "prefab.unpack" }) {
		const auto result = EditorSceneEdit::Apply(*scene, history, Batch(std::string(R"({"op":")") + op + R"(","entity":{"id":")" + Id(*scene, plain.GetHandle()) + R"("}})"));
		CHECK(Code(result) == "not_prefab_instance");
	}
	// An instance made in this batch has nothing to revert.
	CHECK(Code(EditorSceneEdit::Apply(*scene, history, Batch(
		R"({"op":"prefab.instantiate","localId":"c","prefab":")" + std::to_string(k_PrefabGuid) + R"("},)"
		R"({"op":"prefab.revert","entity":{"localId":"c"}})"))) == "unsupported_operation");
	CHECK(scene->GetEntityCount() == 1);
	CHECK(scene->GetRevision() == revision);
	CHECK_FALSE(scene->IsDirty());
	CHECK_FALSE(history.CanUndo());
}

TEST_CASE("Agent batches revert one override or the whole instance and undo restores the overrides") {
	Application app; RegisterBuiltInComponents(SceneManager::GetComponentRegistry()); PrefabProject project;
	auto scene = Scene::CreateDetachedScene("Revert");
	const EntityHandle crate = SceneSerializer::InstantiatePrefab(*scene, k_PrefabGuid);
	REQUIRE(crate != entt::null);
	const std::string crateId = Id(*scene, crate);
	scene->GetComponent<Transform2DComponent>(crate).SetPosition({ 7, 0 });
	scene->GetComponent<NameComponent>(crate).Name = "Renamed";
	Json::Value overrides = Json::Value::MakeObject();
	REQUIRE(SceneSerializer::ComputeInstanceOverrides(*scene, crate, overrides));
	std::string positionPath;
	for (const auto& [path, _] : overrides.GetMembers()) if (path.starts_with("Transform2D")) positionPath = path;
	REQUIRE_MESSAGE(!positionPath.empty(), Json::Stringify(overrides));
	UndoStack history;

	CHECK(Code(EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.revert","entity":{"id":")" + crateId + R"("},"path":"Transform2D.noSuchField"})"))) == "override_not_found");
	// Entities of a reverted instance are replaced, so later operations on them need a new batch.
	CHECK(Code(EditorSceneEdit::Apply(*scene, history, Batch(
		R"({"op":"prefab.revert","entity":{"id":")" + crateId + R"("}},)"
		R"({"op":"entity.rename","entity":{"id":")" + crateId + R"("},"name":"Again"})"))) == "unsupported_operation");
	CHECK(scene->GetComponent<NameComponent>(crate).Name == "Renamed");

	auto field = EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.revert","entity":{"id":")" + crateId + R"("},"path":")" + positionPath + R"("})"));
	REQUIRE_MESSAGE(Ok(field), Json::Stringify(field));
	EntityHandle current = Resolve(*scene, crateId);
	REQUIRE(current != entt::null);
	CHECK(scene->GetComponent<Transform2DComponent>(current).LocalPosition.x == doctest::Approx(0.0f));
	CHECK(scene->GetComponent<NameComponent>(current).Name == "Renamed");
	REQUIRE_FALSE(history.Undo(*scene).empty());
	current = Resolve(*scene, crateId);
	REQUIRE(current != entt::null);
	CHECK(scene->GetComponent<Transform2DComponent>(current).LocalPosition.x == doctest::Approx(7.0f));

	auto all = EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.revert","entity":{"id":")" + crateId + R"("}})"));
	REQUIRE_MESSAGE(Ok(all), Json::Stringify(all));
	current = Resolve(*scene, crateId);
	REQUIRE(current != entt::null);
	CHECK(scene->GetComponent<NameComponent>(current).Name == "Crate");
	CHECK(scene->GetComponent<Transform2DComponent>(current).LocalPosition.x == doctest::Approx(0.0f));
	CHECK(FirstChild(*scene, current) != entt::null);
	REQUIRE_FALSE(history.Undo(*scene).empty());
	current = Resolve(*scene, crateId);
	REQUIRE(current != entt::null);
	CHECK(scene->GetComponent<NameComponent>(current).Name == "Renamed");
	CHECK(scene->GetEntityOrigin(current) == EntityOrigin::Prefab);
}

TEST_CASE("Agent batches unpack a whole prefab instance from any of its entities, undoably") {
	Application app; RegisterBuiltInComponents(SceneManager::GetComponentRegistry()); PrefabProject project;
	auto scene = Scene::CreateDetachedScene("Unpack");
	const EntityHandle crate = SceneSerializer::InstantiatePrefab(*scene, k_PrefabGuid);
	REQUIRE(crate != entt::null);
	const std::string crateId = Id(*scene, crate);
	const std::string lidId = Id(*scene, FirstChild(*scene, crate));
	UndoStack history;
	const auto result = EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.unpack","entity":{"id":")" + lidId + R"("}})"));
	REQUIRE_MESSAGE(Ok(result), Json::Stringify(result));
	CHECK(scene->GetEntityOrigin(Resolve(*scene, crateId)) == EntityOrigin::Scene);
	CHECK(scene->GetEntityOrigin(Resolve(*scene, lidId)) == EntityOrigin::Scene);
	// Unpacked entities keep their IDs, so references to them survive a save and reload.
	CHECK(Id(*scene, Resolve(*scene, crateId)) == crateId);
	CHECK(Id(*scene, Resolve(*scene, lidId)) == lidId);
	CHECK(Code(EditorSceneEdit::Apply(*scene, history, Batch(R"({"op":"prefab.unpack","entity":{"id":")" + crateId + R"("}})"))) == "not_prefab_instance");
	REQUIRE_FALSE(history.Undo(*scene).empty());
	CHECK(scene->GetEntityOrigin(Resolve(*scene, crateId)) == EntityOrigin::Prefab);
	CHECK(scene->GetEntityOrigin(Resolve(*scene, lidId)) == EntityOrigin::Prefab);
	CHECK(static_cast<uint64_t>(scene->GetPrefabGUID(Resolve(*scene, lidId))) == k_PrefabGuid);
}

TEST_CASE("Unpacking from a child keeps a nested instance of another prefab intact") {
	Application app; RegisterBuiltInComponents(SceneManager::GetComponentRegistry()); PrefabProject project;
	auto scene = Scene::CreateDetachedScene("NestedUnpack");
	const auto crate = SceneSerializer::InstantiatePrefab(*scene, k_PrefabGuid);
	REQUIRE(crate != entt::null);
	const auto lid = FirstChild(*scene, crate);
	REQUIRE(lid != entt::null);
	Entity nested = scene->CreateEntity("Nested");
	nested.SetParent(scene->GetEntity(lid));
	scene->SetEntityMetaData(nested.GetHandle(), EntityOrigin::Prefab, AssetGUID(793002), AssetGUID(0), 321);
	const auto nestedId = scene->GetEntityPersistentID(nested.GetHandle());
	REQUIRE(EditorSceneEdit::UnpackPrefabInstance(*scene, lid));
	CHECK(scene->GetEntityOrigin(crate) == EntityOrigin::Scene);
	CHECK(scene->GetEntityOrigin(lid) == EntityOrigin::Scene);
	CHECK(scene->GetEntityOrigin(nested.GetHandle()) == EntityOrigin::Prefab);
	CHECK(static_cast<uint64_t>(scene->GetPrefabGUID(nested.GetHandle())) == 793002);
	CHECK(scene->GetEntityPersistentID(nested.GetHandle()) == nestedId);
	CHECK_FALSE(EditorSceneEdit::UnpackPrefabInstance(*scene, crate));
}

TEST_CASE("Agent prefab commands resolve prefabs and keep instances placed in Prefab Mode nested") {
	Application app; RegisterBuiltInComponents(SceneManager::GetComponentRegistry()); PrefabProject project;
	CHECK(EditorSceneEdit::ResolvePrefabGuid("Assets/Crate.prefab") == k_PrefabGuid);
	CHECK(EditorSceneEdit::ResolvePrefabGuid(std::to_string(k_PrefabGuid)) == k_PrefabGuid);
	CHECK(EditorSceneEdit::ResolvePrefabGuid("Assets/Missing.prefab") == 0);
	CHECK(EditorSceneEdit::ResolvePrefabGuid("") == 0);

	// What `prefab open` + apply do: a detached scene holding the outer prefab, a Crate instance placed under its root.
	auto editScene = Scene::CreateDetachedScene("##PrefabEdit");
	Entity shelf = editScene->CreateEntity("Shelf");
	UndoStack history;
	const auto placed = EditorSceneEdit::Apply(*editScene, history, Batch(
		R"({"op":"prefab.instantiate","localId":"c","prefab":"Assets/Crate.prefab"},)"
		R"({"op":"entity.parent","entity":{"localId":"c"},"parent":{"id":")" + Id(*editScene, shelf.GetHandle()) + R"("}})"));
	REQUIRE_MESSAGE(Ok(placed), Json::Stringify(placed));

	// What `prefab create` writes: the subtree as a new prefab, linked as its instance.
	const std::string shelfPath = Path::ToUtf8(project.Root / "Assets" / "Shelf.prefab");
	const uint64_t shelfGuid = SceneSerializer::SaveEntityAsPrefabInstance(*editScene, shelf.GetHandle(), shelfPath);
	REQUIRE(shelfGuid != 0);
	CHECK(EditorSceneEdit::ResolvePrefabGuid("Assets/Shelf.prefab") == shelfGuid);

	auto scene = Scene::CreateDetachedScene("Placed");
	const EntityHandle root = SceneSerializer::InstantiatePrefab(*scene, shelfGuid);
	REQUIRE(root != entt::null);
	const EntityHandle crate = FirstChild(*scene, root);
	REQUIRE(crate != entt::null);
	CHECK(scene->GetComponent<NameComponent>(crate).Name == "Crate");
	const auto* link = scene->GetRegistry().try_get<NestedPrefabLinkComponent>(crate);
	REQUIRE(link);
	CHECK(static_cast<uint64_t>(link->PrefabGUID) == k_PrefabGuid);
	const EntityHandle lid = FirstChild(*scene, crate);
	REQUIRE(lid != entt::null);
	CHECK(scene->GetComponent<NameComponent>(lid).Name == "Lid");
}

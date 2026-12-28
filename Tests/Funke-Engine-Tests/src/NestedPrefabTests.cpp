#include <doctest/doctest.h>

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#endif
#include "Components/Tags.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerStorage.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

using namespace Funke;
using Json::Value;

// A prefab may hold instances of other prefabs in its Entities array. Instantiating the owner expands them
// (overrides applied, entity refs kept inside each copy), saving it writes them back as instance entries.

namespace {
	constexpr uint64_t k_SparkGuid = 793001;
	constexpr uint64_t k_TorchGuid = 793002;
	constexpr uint64_t k_LoopAGuid = 793003;
	constexpr uint64_t k_LoopBGuid = 793004;
	constexpr uint64_t k_SavedTorchGuid = 793005;
	constexpr uint64_t k_SelfGuid = 793006;

	struct NestedPrefabProject {
		std::filesystem::path Root;
		std::unique_ptr<FunkeProject> Previous;

		NestedPrefabProject() {
			SceneSerializer::ClearCachedPrefabRoots();
			PrefabTemplateCache::Get().InvalidateAll();
			if (const auto* previous = ProjectManager::GetCurrentProject()) {
				Previous = std::make_unique<FunkeProject>(*previous);
			}
			Root = std::filesystem::temp_directory_path() / ("FunkeNestedPrefab_" +
				std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "Assets");
			auto project = std::make_unique<FunkeProject>();
			project->Name = "Nested prefabs";
			project->RootDirectory = Path::ToUtf8(Root);
			project->AssetsDirectory = Path::ToUtf8(Root / "Assets");
			ProjectManager::SetCurrentProject(std::move(project));
		}

		~NestedPrefabProject() {
			SceneSerializer::ClearCachedPrefabRoots();
			PrefabTemplateCache::Get().InvalidateAll();
			ProjectManager::SetCurrentProject(std::move(Previous));
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}

		std::string PathTo(const char* name) const {
			return Path::ToUtf8(Root / "Assets" / name);
		}

		bool Write(const char* name, uint64_t guid, const Value& root) const {
			Value meta = Value::MakeObject();
			meta.AddMember("AssetGUID", Value(std::to_string(guid)));
			meta.AddMember("kind", Value("Prefab"));
			const bool written = File::WriteAllText(PathTo(name), Json::Stringify(root)) &&
				File::WriteAllText(PathTo(name) + ".meta", Json::Stringify(meta));
			// Same-size rewrites can keep the file stamp; the editor drops the parse the same way.
			SceneSerializer::ForgetCachedPrefabRoot(PathTo(name));
			return written;
		}
	};

	void SetMember(Value& object, const char* key, Value value) {
		auto& members = object.GetObject();
		members.erase(std::remove_if(members.begin(), members.end(),
			[key](const auto& member) { return member.first == key; }), members.end());
		object.AddMember(key, std::move(value));
	}

	// Canonical entity JSON (what the editor writes) with fixed ids.
	Value CanonicalEntity(const char* name, float x, float y, uint64_t uuid, uint64_t parentUuid, bool particles = false,
		int childIndex = 0) {
		auto scene = Scene::CreateDetachedScene("Canonical");
		Entity entity = scene->CreateEntity(name);
		entity.GetComponent<Transform2DComponent>().SetPosition({ x, y });
		if (particles) entity.AddComponent<ParticleSystem2DComponent>();
		const Value source = SceneSerializer::SerializePrefabSource(*scene, entity.GetHandle());
		Value value = source.FindMember("Entities")->GetArray().front();
		SetMember(value, "uuid", Value(std::to_string(uuid)));
		auto& members = value.GetObject();
		members.erase(std::remove_if(members.begin(), members.end(),
			[](const auto& member) { return member.first == "parentUuid"; }), members.end());
		if (parentUuid != 0) {
			value.AddMember("parentUuid", Value(std::to_string(parentUuid)));
			value.AddMember("childIndex", Value(childIndex));
		}
		return value;
	}

	void AddEntityRefField(Value& entity, uint64_t target) {
		Value scripts = Value::MakeArray();
		Value script = Value::MakeObject();
		script.AddMember("className", Value("TestScript"));
		script.AddMember("type", Value("Managed"));
		scripts.Append(std::move(script));
		entity.AddMember("Scripts", std::move(scripts));
		Value field = Value::MakeObject();
		field.AddMember("name", Value("Target"));
		field.AddMember("type", Value("entity"));
		field.AddMember("value", Value(std::to_string(target)));
		Value fields = Value::MakeArray();
		fields.Append(std::move(field));
		Value byClass = Value::MakeObject();
		byClass.AddMember("TestScript", std::move(fields));
		entity.AddMember("ScriptFields", std::move(byClass));
	}

	Value PrefabRoot(std::vector<Value> entities) {
		Value list = Value::MakeArray();
		for (Value& entity : entities) list.Append(std::move(entity));
		Value root = Value::MakeObject();
		root.AddMember("version", Value(1));
		root.AddMember("Entities", std::move(list));
		return root;
	}

	Value NestedEntry(uint64_t uuid, uint64_t parentUuid, const char* name, uint64_t prefabGuid, int childIndex = 0) {
		Value entry = Value::MakeObject();
		entry.AddMember("uuid", Value(std::to_string(uuid)));
		entry.AddMember("parentUuid", Value(std::to_string(parentUuid)));
		entry.AddMember("childIndex", Value(childIndex));
		entry.AddMember("name", Value(name));
		entry.AddMember("Origin", Value("Prefab"));
		entry.AddMember("PrefabGUID", Value(std::to_string(prefabGuid)));
		return entry;
	}

	// Spark: root with a particle system, child Ember whose script field points back at the root.
	// Ids deliberately collide with the Torch's own ids.
	bool WriteSpark(const NestedPrefabProject& project, float emberX) {
		Value spark = CanonicalEntity("Spark", 0.0f, 0.0f, 1001, 0, true);
		Value ember = CanonicalEntity("Ember", emberX, 0.0f, 1002, 1001);
		AddEntityRefField(ember, 1001);
		return project.Write("spark.prefab", k_SparkGuid, PrefabRoot({ std::move(spark), std::move(ember) }));
	}

	// Torch: two Spark instances (one with overrides) and a Holder that references the first one.
	bool WriteTorch(const NestedPrefabProject& project) {
		Value torch = CanonicalEntity("Torch", 0.0f, 0.0f, 1001, 0);
		Value flame = NestedEntry(2002, 1001, "Flame", k_SparkGuid);
		Value overrides = Value::MakeObject();
		overrides.AddMember("Transform2D.posY", Value(0.5f));
		flame.AddMember("Overrides", std::move(overrides));
		Value emberOverrides = Value::MakeObject();
		emberOverrides.AddMember("Transform2D.posX", Value(3.0f));
		Value entityOverrides = Value::MakeObject();
		entityOverrides.AddMember("1002", std::move(emberOverrides));
		flame.AddMember("EntityOverrides", std::move(entityOverrides));
		Value secondFlame = NestedEntry(2003, 1001, "Flame2", k_SparkGuid, 1);
		Value holder = CanonicalEntity("Holder", 0.0f, 0.0f, 3001, 1001, false, 2);
		AddEntityRefField(holder, 2002);
		return project.Write("torch.prefab", k_TorchGuid,
			PrefabRoot({ std::move(torch), std::move(flame), std::move(secondFlame), std::move(holder) }));
	}

	EntityHandle FindChild(Scene& scene, EntityHandle parent, const std::string& name) {
		for (EntityHandle child : scene.GetEntity(parent).GetChildren()) {
			if (scene.GetEntity(child).GetName() == name) return child;
		}
		return entt::null;
	}

	std::string TargetField(Scene& scene, EntityHandle entity) {
		if (!scene.HasComponent<ScriptComponent>(entity)) return {};
		const auto& fields = scene.GetComponent<ScriptComponent>(entity).PendingFieldValues;
		const auto found = fields.find("TestScript.Target");
		return found != fields.end() ? found->second : std::string{};
	}

	float LocalX(Scene& scene, EntityHandle entity) { return scene.GetComponent<Transform2DComponent>(entity).LocalPosition.x; }
	float LocalY(Scene& scene, EntityHandle entity) { return scene.GetComponent<Transform2DComponent>(entity).LocalPosition.y; }

	const Value* FindEntry(const Value& prefabRoot, const std::string& uuid) {
		for (const Value& entity : prefabRoot.FindMember("Entities")->GetArray()) {
			const Value* id = entity.FindMember("uuid");
			if (id && id->AsStringOr() == uuid) return &entity;
		}
		return nullptr;
	}

	// Checks the expanded Torch shape; flameEmberX is the first Spark's Ember position.
	void CheckTorchInstance(Scene& scene, EntityHandle root, float flameEmberX, float secondEmberX) {
		REQUIRE(root != entt::null);
		CHECK(scene.GetEntity(root).GetName() == "Torch");
		CHECK(scene.GetEntity(root).GetChildren().size() == 3);
		const EntityHandle flame = FindChild(scene, root, "Flame");
		const EntityHandle secondFlame = FindChild(scene, root, "Flame2");
		const EntityHandle holder = FindChild(scene, root, "Holder");
		REQUIRE(flame != entt::null);
		REQUIRE(secondFlame != entt::null);
		REQUIRE(holder != entt::null);
		CHECK(scene.HasComponent<ParticleSystem2DComponent>(flame));
		CHECK(scene.HasComponent<ParticleSystem2DComponent>(secondFlame));
		CHECK(LocalY(scene, flame) == doctest::Approx(0.5f));
		CHECK(LocalY(scene, secondFlame) == doctest::Approx(0.0f));

		const EntityHandle ember = FindChild(scene, flame, "Ember");
		const EntityHandle secondEmber = FindChild(scene, secondFlame, "Ember");
		REQUIRE(ember != entt::null);
		REQUIRE(secondEmber != entt::null);
		CHECK(LocalX(scene, ember) == doctest::Approx(flameEmberX));
		CHECK(LocalX(scene, secondEmber) == doctest::Approx(secondEmberX));

		// Refs inside each copy stay in that copy; the owner's ref reaches the nested root.
		CHECK(TargetField(scene, ember) == std::to_string(scene.GetEntityPersistentID(flame)));
		CHECK(TargetField(scene, secondEmber) == std::to_string(scene.GetEntityPersistentID(secondFlame)));
		CHECK(TargetField(scene, holder) == std::to_string(scene.GetEntityPersistentID(flame)));

		// The expanded entities belong to the owner's instance and remember their nested prefab.
		for (EntityHandle entity : { flame, ember, secondFlame, secondEmber }) {
			CHECK(scene.GetEntityOrigin(entity) == EntityOrigin::Prefab);
			CHECK(static_cast<uint64_t>(scene.GetPrefabGUID(entity)) == static_cast<uint64_t>(scene.GetPrefabGUID(root)));
			CHECK_FALSE(SceneSerializer::IsPrefabInstanceRoot(scene, entity));
			CHECK(SceneSerializer::GetPrefabInstanceRoot(scene, entity) == root);
			REQUIRE(scene.GetRegistry().all_of<NestedPrefabLinkComponent>(entity));
			CHECK(static_cast<uint64_t>(scene.GetRegistry().get<NestedPrefabLinkComponent>(entity).PrefabGUID) == k_SparkGuid);
		}
		CHECK(scene.GetRegistry().get<NestedPrefabLinkComponent>(flame).InstanceId == 2002);
		CHECK(scene.GetRegistry().get<NestedPrefabLinkComponent>(ember).SourceEntityId == 1002);
	}
}

TEST_CASE("Nested prefab instances expand with overrides and per-copy entity refs")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));

	auto scene = Scene::CreateDetachedScene("Nested instantiate");
	const EntityHandle root = SceneSerializer::InstantiatePrefab(*scene, k_TorchGuid);
	CheckTorchInstance(*scene, root, 3.0f, 2.0f);
	CHECK_FALSE(SceneSerializer::HasPrefabInstanceOverrides(*scene, root));

	std::vector<uint64_t> dependencies;
	REQUIRE(SceneSerializer::GetPrefabDependencies(k_TorchGuid, dependencies));
	CHECK(dependencies == std::vector<uint64_t>{ k_SparkGuid });
}

TEST_CASE("Nested prefab instances save back as instance entries and round-trip")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));

	auto scene = Scene::CreateDetachedScene("Nested save");
	const EntityHandle root = SceneSerializer::InstantiatePrefab(*scene, k_TorchGuid);
	REQUIRE(root != entt::null);
	const EntityHandle ember = FindChild(*scene, FindChild(*scene, root, "Flame"), "Ember");
	REQUIRE(ember != entt::null);
	scene->GetComponent<Transform2DComponent>(ember).SetPosition({ 7.0f, 0.0f });

	const Value saved = SceneSerializer::SerializePrefabSource(*scene, root, k_SavedTorchGuid);
	REQUIRE(saved.FindMember("Entities"));
	CHECK(saved.FindMember("Entities")->GetArray().size() == 4);
	const Value* flameEntry = FindEntry(saved, "2002");
	REQUIRE(flameEntry);
	CHECK(flameEntry->FindMember("Origin")->AsStringOr() == "Prefab");
	CHECK(flameEntry->FindMember("PrefabGUID")->AsStringOr() == std::to_string(k_SparkGuid));
	CHECK(flameEntry->FindMember("parentUuid")->AsStringOr() == "1001");
	CHECK_FALSE(flameEntry->FindMember("ParticleSystem2D"));
	REQUIRE(flameEntry->FindMember("Overrides"));
	CHECK(flameEntry->FindMember("Overrides")->FindMember("Transform2D.posY"));
	const Value* emberOverrides = flameEntry->FindMember("EntityOverrides");
	REQUIRE(emberOverrides);
	REQUIRE(emberOverrides->FindMember("1002"));
	CHECK(emberOverrides->FindMember("1002")->FindMember("Transform2D.posX")->AsDoubleOr(0.0) == doctest::Approx(7.0));
	const Value* secondEntry = FindEntry(saved, "2003");
	REQUIRE(secondEntry);
	CHECK_FALSE(secondEntry->FindMember("EntityOverrides"));
	CHECK(secondEntry->FindMember("childIndex")->AsIntOr(-1) == 1);
	const Value* holder = FindEntry(saved, "3001");
	REQUIRE(holder);
	CHECK(Json::Stringify(*holder->FindMember("ScriptFields"), false).find("\"2002\"") != std::string::npos);

	REQUIRE(project.Write("saved.prefab", k_SavedTorchGuid, saved));
	auto reloaded = Scene::CreateDetachedScene("Nested reload");
	CheckTorchInstance(*reloaded, SceneSerializer::InstantiatePrefab(*reloaded, k_SavedTorchGuid), 7.0f, 2.0f);

	// The editor opens a prefab source as plain entities; saving that must give the same entries.
	Value torchFile;
	REQUIRE(Json::TryParse(File::ReadAllText(project.PathTo("torch.prefab")), torchFile, nullptr));
	auto editing = Scene::CreateDetachedScene("Nested edit");
	const EntityHandle editRoot = SceneSerializer::DeserializeEntityFromValue(*editing, torchFile);
	REQUIRE(editRoot != entt::null);
	const EntityHandle editFlame = FindChild(*editing, editRoot, "Flame");
	REQUIRE(editFlame != entt::null);
	CHECK(editing->HasComponent<ParticleSystem2DComponent>(editFlame));
	const Value resaved = SceneSerializer::SerializePrefabSource(*editing, editRoot, k_TorchGuid);
	CHECK(resaved.FindMember("Entities")->GetArray().size() == 4);
	const Value* resavedFlame = FindEntry(resaved, "2002");
	REQUIRE(resavedFlame);
	CHECK(resavedFlame->FindMember("PrefabGUID")->AsStringOr() == std::to_string(k_SparkGuid));
	REQUIRE(resavedFlame->FindMember("EntityOverrides"));
	CHECK(resavedFlame->FindMember("EntityOverrides")->FindMember("1002")->FindMember("Transform2D.posX")->AsDoubleOr(0.0)
		== doctest::Approx(3.0));
}

TEST_CASE("A prefab instance placed under a new prefab's root is saved as a nested entry")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));

	auto scene = Scene::CreateDetachedScene("Nested create");
	Entity lamp = scene->CreateEntity("Lamp");
	const EntityHandle spark = SceneSerializer::InstantiatePrefab(*scene, k_SparkGuid);
	REQUIRE(spark != entt::null);
	scene->GetEntity(spark).SetParent(lamp);
	scene->GetComponent<Transform2DComponent>(spark).SetPosition({ 0.0f, 1.5f });
	const EntityHandle ember = FindChild(*scene, spark, "Ember");
	REQUIRE(ember != entt::null);
	Entity label = scene->CreateEntity("Label");
	label.SetParent(scene->GetEntity(ember));

	const std::string path = project.PathTo("lamp.prefab");
	const uint64_t lampGuid = SceneSerializer::SaveEntityAsPrefabInstance(*scene, lamp.GetHandle(), path);
	REQUIRE(lampGuid != 0);
	Value saved;
	REQUIRE(SceneSerializerStorage::ReadRootFromFile(path, saved, nullptr));
	const auto& entities = saved.FindMember("Entities")->GetArray();
	REQUIRE(entities.size() == 3);
	const Value& entry = entities[1];
	CHECK(entry.FindMember("PrefabGUID")->AsStringOr() == std::to_string(k_SparkGuid));
	CHECK_FALSE(entry.FindMember("ParticleSystem2D"));
	CHECK(entry.FindMember("Overrides")->FindMember("Transform2D.posY"));
	CHECK(entities[2].FindMember("name")->AsStringOr() == "Label");

	// The live subtree became a Lamp instance whose Spark part is linked to its entry.
	CHECK(static_cast<uint64_t>(scene->GetPrefabGUID(spark)) == lampGuid);
	REQUIRE(scene->GetRegistry().all_of<NestedPrefabLinkComponent>(ember));
	CHECK(scene->GetRegistry().get<NestedPrefabLinkComponent>(ember).SourceEntityId == 1002);
	CHECK_FALSE(scene->GetRegistry().all_of<NestedPrefabLinkComponent>(label.GetHandle()));
	CHECK_FALSE(SceneSerializer::HasPrefabInstanceOverrides(*scene, lamp.GetHandle()));
	const Value resaved = SceneSerializer::SerializePrefabSource(*scene, lamp.GetHandle(), lampGuid);
	CHECK(Json::Stringify(resaved.FindMember("Entities")->GetArray()[1], false) == Json::Stringify(entry, false));

	auto reloaded = Scene::CreateDetachedScene("Nested create reload");
	const EntityHandle instance = SceneSerializer::InstantiatePrefab(*reloaded, lampGuid);
	REQUIRE(instance != entt::null);
	const EntityHandle reloadedSpark = FindChild(*reloaded, instance, "Spark");
	REQUIRE(reloadedSpark != entt::null);
	CHECK(reloaded->HasComponent<ParticleSystem2DComponent>(reloadedSpark));
	CHECK(LocalY(*reloaded, reloadedSpark) == doctest::Approx(1.5f));
	const EntityHandle reloadedEmber = FindChild(*reloaded, reloadedSpark, "Ember");
	REQUIRE(reloadedEmber != entt::null);
	CHECK(FindChild(*reloaded, reloadedEmber, "Label") != entt::null);
	CHECK(TargetField(*reloaded, reloadedEmber) == std::to_string(reloaded->GetEntityPersistentID(reloadedSpark)));
}

TEST_CASE("Scene save keeps nested prefab edits as overrides of the outer instance")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));

	auto scene = Scene::CreateDetachedScene("Nested scene");
	const EntityHandle root = SceneSerializer::InstantiatePrefab(*scene, k_TorchGuid);
	REQUIRE(root != entt::null);
	const EntityHandle secondEmber = FindChild(*scene, FindChild(*scene, root, "Flame2"), "Ember");
	REQUIRE(secondEmber != entt::null);
	scene->GetComponent<Transform2DComponent>(secondEmber).SetPosition({ 9.0f, 0.0f });
	CHECK(SceneSerializer::HasPrefabInstanceOverrides(*scene, root));

	const Value sceneJson = SceneSerializer::SerializeScene(*scene);
	CHECK(sceneJson.FindMember("entities")->GetArray().size() == 1);

	auto reloaded = Scene::CreateDetachedScene("Nested scene reload");
	REQUIRE(SceneSerializer::DeserializeScene(*reloaded, sceneJson, "nested prefab test"));
	EntityHandle reloadedRoot = entt::null;
	for (auto handle : reloaded->GetRegistry().view<PrefabInstanceComponent>()) {
		if (SceneSerializer::IsPrefabInstanceRoot(*reloaded, handle)) reloadedRoot = handle;
	}
	CheckTorchInstance(*reloaded, reloadedRoot, 3.0f, 9.0f);
}

TEST_CASE("Editing a nested prefab updates the instances of prefabs that contain it")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));
	Value previousSpark;
	REQUIRE(Json::TryParse(File::ReadAllText(project.PathTo("spark.prefab")), previousSpark, nullptr));

	auto scene = Scene::CreateDetachedScene("Nested refresh");
	const EntityHandle root = SceneSerializer::InstantiatePrefab(*scene, k_TorchGuid);
	REQUIRE(root != entt::null);
	// A scene-level change on a nested entity survives the refresh.
	scene->GetComponent<Transform2DComponent>(FindChild(*scene, root, "Flame")).SetPosition({ 4.0f, 0.5f });

	REQUIRE(WriteSpark(project, 5.0f));
	auto fresh = Scene::CreateDetachedScene("Nested fresh");
	CheckTorchInstance(*fresh, SceneSerializer::InstantiatePrefab(*fresh, k_TorchGuid), 3.0f, 5.0f);

	// Same baseline the editor builds: the owner expanded against the nested prefab's previous version.
	Value baseline;
	REQUIRE(SceneSerializer::ResolvePrefabSource(k_TorchGuid, baseline, k_SparkGuid, previousSpark));
	const EntityHandle refreshed = SceneSerializer::RefreshPrefabInstance(*scene, root, baseline);
	REQUIRE(refreshed != entt::null);
	CheckTorchInstance(*scene, refreshed, 3.0f, 5.0f);
	CHECK(LocalX(*scene, FindChild(*scene, refreshed, "Flame")) == doctest::Approx(4.0f));
}

TEST_CASE("Flags on a prefab instance entry apply to its root and enabling brings the whole instance back")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	auto checkToggles = [](Scene& scene, EntityHandle spark) {
		REQUIRE(spark != entt::null);
		const EntityHandle ember = FindChild(scene, spark, "Ember");
		REQUIRE(ember != entt::null);
		CHECK(scene.HasComponent<DisabledTag>(spark));
		CHECK(scene.HasComponent<DisabledTag>(ember));
		scene.GetEntity(spark).SetEnabled(true);
		CHECK_FALSE(scene.HasComponent<DisabledTag>(spark));
		CHECK_FALSE(scene.HasComponent<DisabledTag>(ember));
	};

	// Nested in another prefab.
	Value nested = NestedEntry(2002, 1001, "Flame", k_SparkGuid);
	nested.AddMember("disabled", Value(true));
	REQUIRE(project.Write("torch.prefab", k_TorchGuid,
		PrefabRoot({ CanonicalEntity("Torch", 0.0f, 0.0f, 1001, 0), std::move(nested) })));
	auto scene = Scene::CreateDetachedScene("Instance flags");
	const EntityHandle torch = SceneSerializer::InstantiatePrefab(*scene, k_TorchGuid);
	REQUIRE(torch != entt::null);
	CHECK_FALSE(scene->HasComponent<DisabledTag>(torch));
	checkToggles(*scene, FindChild(*scene, torch, "Flame"));

	// Placed in a scene; an explicit override wins over the flag.
	Value entities = Value::MakeArray();
	for (const bool overridden : { false, true }) {
		Value entry = Value::MakeObject();
		entry.AddMember("uuid", Value(overridden ? "9002" : "9001"));
		entry.AddMember("Origin", Value("Prefab"));
		entry.AddMember("PrefabGUID", Value(std::to_string(k_SparkGuid)));
		entry.AddMember("disabled", Value(true));
		entry.AddMember("static", Value(true));
		Value overrides = Value::MakeObject();
		if (overridden) overrides.AddMember("disabled", Value(false));
		entry.AddMember("Overrides", std::move(overrides));
		entities.Append(std::move(entry));
	}
	Value root = Value::MakeObject();
	root.AddMember("version", Value(1));
	root.AddMember("entities", std::move(entities));
	auto level = Scene::CreateDetachedScene("Placed instances");
	REQUIRE(SceneSerializer::DeserializeScene(*level, root));
	EntityHandle placed = entt::null, overridden = entt::null;
	REQUIRE(level->TryResolveEntityRef(9001, placed));
	REQUIRE(level->TryResolveEntityRef(9002, overridden));
	CHECK(level->HasComponent<StaticTag>(placed));
	checkToggles(*level, placed);
	CHECK_FALSE(level->HasComponent<DisabledTag>(overridden));
}

TEST_CASE("Circular prefab nesting is reported and stops instead of recursing")
{
	NestedPrefabProject project;
	REQUIRE(project.Write("loop_a.prefab", k_LoopAGuid, PrefabRoot({
		CanonicalEntity("LoopA", 0.0f, 0.0f, 1, 0), NestedEntry(2, 1, "B", k_LoopBGuid) })));
	REQUIRE(project.Write("loop_b.prefab", k_LoopBGuid, PrefabRoot({
		CanonicalEntity("LoopB", 0.0f, 0.0f, 1, 0), NestedEntry(2, 1, "A", k_LoopAGuid) })));
	REQUIRE(project.Write("self.prefab", k_SelfGuid, PrefabRoot({
		CanonicalEntity("Self", 0.0f, 0.0f, 1, 0), NestedEntry(2, 1, "Again", k_SelfGuid) })));

	std::vector<uint64_t> dependencies;
	CHECK_FALSE(SceneSerializer::GetPrefabDependencies(k_LoopAGuid, dependencies));

	auto scene = Scene::CreateDetachedScene("Nested loop");
	const EntityHandle loopA = SceneSerializer::InstantiatePrefab(*scene, k_LoopAGuid);
	REQUIRE(loopA != entt::null);
	const EntityHandle loopB = FindChild(*scene, loopA, "B");
	REQUIRE(loopB != entt::null);
	const EntityHandle placeholder = FindChild(*scene, loopB, "A");
	REQUIRE(placeholder != entt::null);
	CHECK(scene->GetEntity(placeholder).GetChildren().empty());
	CHECK(scene->GetRegistry().all_of<UnresolvedPrefabInstanceComponent>(placeholder));

	const EntityHandle self = SceneSerializer::InstantiatePrefab(*scene, k_SelfGuid);
	REQUIRE(self != entt::null);
	const EntityHandle again = FindChild(*scene, self, "Again");
	REQUIRE(again != entt::null);
	CHECK(scene->GetRegistry().all_of<UnresolvedPrefabInstanceComponent>(again));

	// Saving keeps the circular entry as written instead of dropping it.
	const Value saved = SceneSerializer::SerializePrefabSource(*scene, self, k_SelfGuid);
	const Value* entry = FindEntry(saved, "2");
	REQUIRE(entry);
	CHECK(entry->FindMember("PrefabGUID")->AsStringOr() == std::to_string(k_SelfGuid));
	CHECK(entry->FindMember("Origin")->AsStringOr() == "Prefab");
}

TEST_CASE("A prefab read scope notices saves and external refreshes made inside it")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));
	Value expected;
	REQUIRE(SceneSerializer::ResolvePrefabSource(k_TorchGuid, expected));

	SceneSerializer::PrefabReadScope reads;
	for (int i = 0; i < 4; ++i) {
		// From the third use on the expansion is shared; it must stay identical.
		Value source;
		REQUIRE(SceneSerializer::ResolvePrefabSource(k_TorchGuid, source));
		CHECK(source == expected);
	}
	auto scene = Scene::CreateDetachedScene("Read scope");
	CheckTorchInstance(*scene, SceneSerializer::InstantiatePrefab(*scene, k_TorchGuid), 3.0f, 2.0f);

	PrefabTemplateCache::Get().InvalidateAll();
	REQUIRE(WriteSpark(project, 5.0f));
	auto edited = Scene::CreateDetachedScene("Read scope edited");
	CheckTorchInstance(*edited, SceneSerializer::InstantiatePrefab(*edited, k_TorchGuid), 3.0f, 5.0f);
}

TEST_CASE("Nested prefab files edited on disk are picked up by the next instantiation")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));
	Value before;
	REQUIRE(SceneSerializer::ResolvePrefabSource(k_TorchGuid, before));

	// Written behind the engine's back: only the file stamp tells.
	std::string text = File::ReadAllText(project.PathTo("spark.prefab"));
	REQUIRE(File::WriteAllText(project.PathTo("spark.prefab"), text + "  \n"));
	const std::string name = "\"Flame\"";
	const auto at = text.find(name);
	if (at != std::string::npos) text.replace(at, name.size(), "\"Ember\"");
	REQUIRE(File::WriteAllText(project.PathTo("spark.prefab"), text + " \n\n\n"));
	Value after;
	REQUIRE(SceneSerializer::ResolvePrefabSource(k_TorchGuid, after));
	CHECK((after == before) == (at == std::string::npos));
}

TEST_CASE("Prefab dependencies list a prefab nested twice once and still reject cycles")
{
	NestedPrefabProject project;
	REQUIRE(WriteSpark(project, 2.0f));
	REQUIRE(WriteTorch(project));
	std::vector<uint64_t> dependencies;
	REQUIRE(SceneSerializer::GetPrefabDependencies(k_TorchGuid, dependencies));
	CHECK(dependencies == std::vector<uint64_t>{ k_SparkGuid });
}

namespace {
	// Templates are only captured while an application's component registry exists.
	struct PrefabBakeApplication final : Application {
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnablePackageHost = false;
			config.EnableScripting = false;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Prefab bake").WithoutDefaultCamera2D().SetAsStartupScene();
		}
	};
	struct PrefabBakeRun {
		PrefabBakeApplication App;
		PrefabBakeRun() { REQUIRE(App.BeginRun()); }
		~PrefabBakeRun() { App.FinishRunCycle(); }
	};
}

#if FUNKE_WITH_3D
TEST_CASE("Cached mesh prefabs own their renderer settings and start with fresh playback") {
	PrefabBakeRun run;
	NestedPrefabProject project;
	auto source = Scene::CreateDetachedScene("Mesh source");
	auto target = Scene::CreateDetachedScene("Mesh instances");
	auto rigid = source->CreateEmptyEntity();
	rigid.AddComponent<Transform3DComponent>();
	auto& mesh = rigid.AddComponent<MeshRendererComponent>();
	mesh.CustomMesh = 654;
	mesh.MaterialOverrides.Set(mesh.CustomMesh, "name:BrassMaterialOverride", 765);
	mesh.Color = Color(0.5f, 0.25f, 1.0f, 0.75f);
	mesh.CastShadows = false;
	mesh.FarMesh = 753;
	mesh.LodDistance = 70;
	REQUIRE(project.Write("mesh.prefab", k_SparkGuid, SceneSerializer::SerializePrefabSource(*source, rigid.GetHandle())));
	auto animated = source->CreateEmptyEntity();
	animated.AddComponent<Transform3DComponent>();
	auto& skin = animated.AddComponent<SkinnedMeshRendererComponent>();
	skin.Model = 123;
	skin.MaterialOverrides.Set(skin.Model, "index:0", 456);
	skin.Clip = "RunningAnimationLoop";
	skin.RootMotionBone = "ArmatureRootTransform";
	skin.Speed = 0.75f;
	skin.SetMorphWeight("ExpressionHappyLeft", 0.25f);
	skin.SetMorphWeight("Smile", 0.5f);
	REQUIRE(project.Write("skin.prefab", k_TorchGuid, SceneSerializer::SerializePrefabSource(*source, animated.GetHandle())));

	auto& cache = PrefabTemplateCache::Get();
	const auto first = SceneSerializer::InstantiatePrefab(*target, k_SparkGuid);
	const auto firstSkin = SceneSerializer::InstantiatePrefab(*target, k_TorchGuid);
	REQUIRE(target->HasComponent<MeshRendererComponent>(first));
	REQUIRE(target->HasComponent<SkinnedMeshRendererComponent>(firstSkin));
	REQUIRE(cache.Find(k_SparkGuid));
	CHECK(cache.Find(k_SparkGuid)->bakeable);
	REQUIRE(cache.Find(k_TorchGuid));
	CHECK(cache.Find(k_TorchGuid)->bakeable);
	target->GetComponent<MeshRendererComponent>(first).MaterialOverrides.Set(654, "name:BrassMaterialOverride", 987);
	auto& original = target->GetComponent<SkinnedMeshRendererComponent>(firstSkin);
	original.Time = 9;
	original.Awoken = true;
	original.DrivenBy = first;
	cache.CaptureFromLive(k_TorchGuid, *target, firstSkin, 0);
	original.Clip.clear();
	original.RootMotionBone.clear();
	original.SetMorphWeight("Smile", 1.0f);
	original.MaterialOverrides.Set(123, "index:0", 999);

	const auto second = SceneSerializer::InstantiatePrefab(*target, k_SparkGuid);
	const auto secondSkin = SceneSerializer::InstantiatePrefab(*target, k_TorchGuid);
	REQUIRE(target->HasComponent<MeshRendererComponent>(second));
	REQUIRE(target->HasComponent<SkinnedMeshRendererComponent>(secondSkin));
	const auto& copy = target->GetComponent<MeshRendererComponent>(second);
	CHECK(copy.MaterialOverrides == mesh.MaterialOverrides);
	CHECK(copy.Color.ToArray() == mesh.Color.ToArray());
	CHECK_FALSE(copy.CastShadows);
	CHECK(copy.FarMesh == mesh.FarMesh);
	CHECK(copy.LodDistance == mesh.LodDistance);
	const auto& skinned = target->GetComponent<SkinnedMeshRendererComponent>(secondSkin);
	CHECK(skinned.MaterialOverrides == skin.MaterialOverrides);
	CHECK(skinned.Clip == skin.Clip);
	CHECK(skinned.RootMotionBone == skin.RootMotionBone);
	CHECK(skinned.Speed == skin.Speed);
	CHECK(skinned.MorphWeights == skin.MorphWeights);
	CHECK(skinned.Time == 0);
	CHECK_FALSE(skinned.Awoken);
	CHECK(skinned.DrivenBy == entt::null);
}
#endif

TEST_CASE("A prefab with a behavior script is baked and every spawn gets the script with its own values")
{
	PrefabBakeRun run;
	NestedPrefabProject project;
	Value root = CanonicalEntity("Enemy", 1.0f, 2.0f, 1, 0);
	AddEntityRefField(root, 0);
	Value& field = root.GetObject().back().second.GetObject().front().second.GetArray().front();
	SetMember(field, "name", Value("Speed"));
	SetMember(field, "type", Value("float"));
	SetMember(field, "value", Value("4.5"));
	std::vector<Value> entities;
	entities.push_back(std::move(root));
	REQUIRE(project.Write("enemy.prefab", k_SparkGuid, PrefabRoot(std::move(entities))));

	auto scene = Scene::CreateDetachedScene("Scripted spawns");
	const EntityHandle first = SceneSerializer::InstantiatePrefab(*scene, k_SparkGuid);
	const auto baked = PrefabTemplateCache::Get().Find(k_SparkGuid);
	REQUIRE(baked);
	CHECK(baked->bakeable);
	CHECK(baked->hasBehaviorScripts);
	const EntityHandle second = SceneSerializer::InstantiatePrefab(*scene, k_SparkGuid);

	REQUIRE(first != second);
	for (const EntityHandle spawned : { first, second }) {
		REQUIRE(scene->HasComponent<ScriptComponent>(spawned));
		ScriptComponent& scripts = scene->GetComponent<ScriptComponent>(spawned);
		REQUIRE(scripts.Scripts.size() == 1);
		CHECK(scripts.Scripts.front().GetClassName() == "TestScript");
		CHECK_FALSE(scripts.Scripts.front().IsBound());
		REQUIRE(scripts.PendingFieldValues.contains("TestScript.Speed"));
		CHECK(scripts.PendingFieldValues.at("TestScript.Speed").starts_with("4.5"));
		scripts.PendingFieldValues["TestScript.Speed"] = "9";
	}
	const EntityHandle third = SceneSerializer::InstantiatePrefab(*scene, k_SparkGuid);
	CHECK(scene->GetComponent<ScriptComponent>(third).PendingFieldValues.at("TestScript.Speed").starts_with("4.5"));
}

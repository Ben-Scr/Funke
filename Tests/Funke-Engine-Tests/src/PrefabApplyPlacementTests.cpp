#include <doctest/doctest.h>

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Core/Application.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerStorage.hpp"

#include <chrono>
#include <filesystem>

using namespace Funke;

// Applying one instance to its prefab must not move or rename the prefab's other instances.
namespace {
	constexpr uint64_t k_TowerGuid = 794001;

	struct ApplyProject {
		std::filesystem::path Root;
		std::unique_ptr<FunkeProject> Previous;

		ApplyProject() {
			SceneSerializer::ClearCachedPrefabRoots();
			PrefabTemplateCache::Get().InvalidateAll();
			if (const auto* previous = ProjectManager::GetCurrentProject()) Previous = std::make_unique<FunkeProject>(*previous);
			Root = std::filesystem::temp_directory_path() / ("FunkePrefabApply_" +
				std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "Assets");
			auto project = std::make_unique<FunkeProject>();
			project->Name = "Prefab apply";
			project->RootDirectory = Path::ToUtf8(Root);
			project->AssetsDirectory = Path::ToUtf8(Root / "Assets");
			ProjectManager::SetCurrentProject(std::move(project));
		}

		~ApplyProject() {
			SceneSerializer::ClearCachedPrefabRoots();
			PrefabTemplateCache::Get().InvalidateAll();
			ProjectManager::SetCurrentProject(std::move(Previous));
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}

		std::string PathTo(const char* name) const { return Path::ToUtf8(Root / "Assets" / name); }

		bool Write(const char* name, uint64_t guid, const Json::Value& root) const {
			Json::Value meta = Json::Value::MakeObject();
			meta.AddMember("AssetGUID", Json::Value(std::to_string(guid)));
			meta.AddMember("kind", Json::Value("Prefab"));
			return File::WriteAllText(PathTo(name), Json::Stringify(root))
				&& File::WriteAllText(PathTo(name) + ".meta", Json::Stringify(meta));
		}

		Json::Value Read(const char* name) const { return ReadPath(PathTo(name)); }

		static Json::Value ReadPath(const std::string& path) {
			Json::Value root;
			std::string error;
			REQUIRE_MESSAGE(SceneSerializerStorage::ReadRootFromFile(path, root, &error), error);
			return root;
		}
	};

	// A "Tower" root with one "Top" child, both carrying the given transform component, written the way the
	// editor writes prefabs so instances start without overrides.
	Json::Value TowerSource(const char* transform, Json::Value rootTransform) {
		Json::Value root = Json::Value::MakeObject();
		root.AddMember("uuid", Json::Value("10001"));
		root.AddMember("name", Json::Value("Tower"));
		root.AddMember(transform, std::move(rootTransform));
		Json::Value top = Json::Value::MakeObject();
		top.AddMember("uuid", Json::Value("10002"));
		top.AddMember("parentUuid", Json::Value("10001"));
		top.AddMember("name", Json::Value("Top"));
		top.AddMember(transform, Json::Value::MakeObject());
		Json::Value entities = Json::Value::MakeArray();
		entities.Append(std::move(root));
		entities.Append(std::move(top));
		Json::Value file = Json::Value::MakeObject();
		file.AddMember("version", Json::Value(1));
		file.AddMember("type", Json::Value("Prefab"));
		file.AddMember("Entities", std::move(entities));
		auto scene = Scene::CreateDetachedScene("Tower source");
		const EntityHandle sourceRoot = SceneSerializer::DeserializeEntityFromValue(*scene, file);
		REQUIRE(sourceRoot != entt::null);
		return SceneSerializer::SerializePrefabSource(*scene, sourceRoot);
	}

	// What the editor's Apply All and `funke prefab apply` do: stage the apply source and save it.
	bool Apply(ApplyProject& project, Scene& scene, EntityHandle root, bool applyRootPlacement = false) {
		auto staged = Scene::CreateDetachedScene("##PrefabApply");
		const EntityHandle stagedRoot = SceneSerializer::DeserializeEntityFromValue(*staged,
			SceneSerializer::SerializePrefabSourceForApply(scene, root, applyRootPlacement));
		return stagedRoot != entt::null && SceneSerializer::SaveEntityToFile(*staged, stagedRoot, project.PathTo("Tower.prefab"));
	}

	EntityHandle Child(Scene& scene, EntityHandle parent) {
		const auto& children = scene.GetComponent<HierarchyComponent>(parent).Children;
		return children.empty() ? entt::null : children.front();
	}

	const Json::Value& RootOf(const Json::Value& file) {
		const Json::Value* entities = file.FindMember("Entities");
		REQUIRE(entities);
		REQUIRE_FALSE(entities->GetArray().empty());
		return entities->GetArray().front();
	}

	double Field(const Json::Value& entity, const char* component, const char* key, double fallback = 0.0) {
		const Json::Value* value = entity.FindMember(component);
		value = value ? value->FindMember(key) : nullptr;
		return value ? value->AsDoubleOr(fallback) : fallback;
	}
}

TEST_CASE("Applying a 2D prefab instance keeps the root name and placement of every instance") {
	Application application;
	RegisterBuiltInComponents(SceneManager::GetComponentRegistry());
	ApplyProject project;
	REQUIRE(project.Write("Tower.prefab", k_TowerGuid, TowerSource("Transform2D", Json::Value::MakeObject())));

	auto scene = Scene::CreateDetachedScene("Two towers");
	EntityHandle first = SceneSerializer::InstantiatePrefab(*scene, k_TowerGuid);
	EntityHandle second = SceneSerializer::InstantiatePrefab(*scene, k_TowerGuid);
	REQUIRE(first != entt::null);
	REQUIRE(second != entt::null);
	scene->GetComponent<NameComponent>(first).Name = "Tower A";
	scene->GetComponent<Transform2DComponent>(first).SetPosition({ -5.0f, 1.0f });
	scene->GetComponent<Transform2DComponent>(first).SetRotation(30.0f);
	scene->GetComponent<NameComponent>(second).Name = "Tower B";
	scene->GetComponent<Transform2DComponent>(second).SetPosition({ 7.0f, 2.0f });
	scene->GetComponent<Transform2DComponent>(second).SetScale({ 2.0f, 2.0f });
	scene->GetComponent<Transform2DComponent>(Child(*scene, second)).SetPosition({ 0.0f, 3.0f });

	// Only the root's name and placement count as instance-only.
	CHECK(SceneSerializer::IsPrefabRootPlacementOverride("name"));
	CHECK(SceneSerializer::IsPrefabRootPlacementOverride("Transform2D.posX"));
	CHECK(SceneSerializer::IsPrefabRootPlacementOverride("Transform2D.rotation"));
	CHECK(SceneSerializer::IsPrefabRootPlacementOverride("Transform3D.rotY"));
	CHECK(SceneSerializer::IsPrefabRootPlacementOverride("RectTransform2D.anchorMinX"));
	CHECK_FALSE(SceneSerializer::IsPrefabRootPlacementOverride("Transform2D.scaleX"));
	CHECK_FALSE(SceneSerializer::IsPrefabRootPlacementOverride("RectTransform2D.sizeX"));
	CHECK_FALSE(SceneSerializer::IsPrefabRootPlacementOverride("SpriteRenderer.r"));
	CHECK_FALSE(SceneSerializer::IsPrefabRootPlacementOverride("Transform2D"));
	// The first tower differs only in name and placement: nothing an Apply would write.
	CHECK(SceneSerializer::HasPrefabInstanceOverrides(*scene, first));
	CHECK_FALSE(SceneSerializer::HasPrefabInstanceOverrides(*scene, first, true));
	CHECK(SceneSerializer::HasPrefabInstanceOverrides(*scene, second, true));

	const Json::Value previous = project.Read("Tower.prefab");
	REQUIRE(Apply(project, *scene, second));
	const Json::Value writtenFile = project.Read("Tower.prefab");
	const Json::Value& written = RootOf(writtenFile);
	CHECK(written.FindMember("name")->AsStringOr() == "Tower");
	CHECK(Field(written, "Transform2D", "posX") == doctest::Approx(0.0));
	CHECK(Field(written, "Transform2D", "posY") == doctest::Approx(0.0));
	CHECK(Field(written, "Transform2D", "rotation") == doctest::Approx(0.0));
	CHECK(Field(written, "Transform2D", "scaleX", 1.0) == doctest::Approx(2.0)); // scale is part of the prefab

	// What propagation does for every loaded instance.
	first = SceneSerializer::RefreshPrefabInstance(*scene, first, previous);
	second = SceneSerializer::RefreshPrefabInstance(*scene, second, previous);
	REQUIRE(first != entt::null);
	REQUIRE(second != entt::null);
	CHECK(scene->GetComponent<NameComponent>(first).Name == "Tower A");
	CHECK(scene->GetComponent<Transform2DComponent>(first).LocalPosition.x == doctest::Approx(-5.0f));
	CHECK(scene->GetComponent<Transform2DComponent>(first).LocalPosition.y == doctest::Approx(1.0f));
	CHECK(scene->GetComponent<Transform2DComponent>(first).LocalRotation == doctest::Approx(30.0f));
	CHECK(scene->GetComponent<Transform2DComponent>(first).LocalScale.x == doctest::Approx(2.0f));
	CHECK(scene->GetComponent<Transform2DComponent>(Child(*scene, first)).LocalPosition.y == doctest::Approx(3.0f));
	CHECK(scene->GetComponent<NameComponent>(second).Name == "Tower B");
	CHECK(scene->GetComponent<Transform2DComponent>(second).LocalPosition.x == doctest::Approx(7.0f));
	CHECK(scene->GetComponent<Transform2DComponent>(Child(*scene, second)).LocalPosition.y == doctest::Approx(3.0f));

	// The applied instance keeps its name and position as overrides; the child change is now the prefab's.
	Json::Value overrides;
	REQUIRE(SceneSerializer::ComputeInstanceOverrides(*scene, second, overrides));
	CHECK(overrides.FindMember("name"));
	CHECK(overrides.FindMember("Transform2D.posX"));
	CHECK_FALSE(overrides.FindMember("Transform2D.scaleX"));
	CHECK_FALSE(SceneSerializer::HasPrefabInstanceOverrides(*scene, second, true));

	// An explicit apply of the root transform writes the placement, but never the name.
	REQUIRE(Apply(project, *scene, second, true));
	const Json::Value placedFile = project.Read("Tower.prefab");
	const Json::Value& placed = RootOf(placedFile);
	CHECK(placed.FindMember("name")->AsStringOr() == "Tower");
	CHECK(Field(placed, "Transform2D", "posX") == doctest::Approx(7.0));
}

TEST_CASE("Applying 3D and UI prefab instances keeps the root placement per instance") {
	Application application;
	RegisterBuiltInComponents(SceneManager::GetComponentRegistry());
	ApplyProject project;

	SUBCASE("Transform3D root") {
		REQUIRE(project.Write("Tower.prefab", k_TowerGuid, TowerSource("Transform3D", Json::Value::MakeObject())));
		auto scene = Scene::CreateDetachedScene("3D towers");
		EntityHandle first = SceneSerializer::InstantiatePrefab(*scene, k_TowerGuid);
		EntityHandle second = SceneSerializer::InstantiatePrefab(*scene, k_TowerGuid);
		REQUIRE(first != entt::null);
		REQUIRE(second != entt::null);
		scene->GetComponent<Transform3DComponent>(first).Position = { 1.0f, 2.0f, 3.0f };
		scene->GetComponent<Transform3DComponent>(first).Rotation = { 0.0f, 90.0f, 0.0f };
		scene->GetComponent<Transform3DComponent>(second).Position = { -4.0f, 0.0f, 8.0f };
		scene->GetComponent<Transform3DComponent>(second).Rotation = { 10.0f, 0.0f, 0.0f };
		scene->GetComponent<Transform3DComponent>(Child(*scene, second)).Position = { 0.0f, 5.0f, 0.0f };

		const Json::Value previous = project.Read("Tower.prefab");
		REQUIRE(Apply(project, *scene, second));
		const Json::Value writtenFile = project.Read("Tower.prefab");
		const Json::Value& written = RootOf(writtenFile);
		CHECK(Field(written, "Transform3D", "posX") == doctest::Approx(0.0));
		CHECK(Field(written, "Transform3D", "posZ") == doctest::Approx(0.0));
		CHECK(Field(written, "Transform3D", "rotX") == doctest::Approx(0.0));

		first = SceneSerializer::RefreshPrefabInstance(*scene, first, previous);
		REQUIRE(first != entt::null);
		const auto& transform = scene->GetComponent<Transform3DComponent>(first);
		CHECK(transform.Position.x == doctest::Approx(1.0f));
		CHECK(transform.Position.z == doctest::Approx(3.0f));
		CHECK(transform.Rotation.y == doctest::Approx(90.0f));
		CHECK(scene->GetComponent<Transform3DComponent>(Child(*scene, first)).Position.y == doctest::Approx(5.0f));
	}

	SUBCASE("RectTransform2D root") {
		Json::Value rect = Json::Value::MakeObject();
		rect.AddMember("sizeX", Json::Value(100));
		rect.AddMember("sizeY", Json::Value(40));
		REQUIRE(project.Write("Tower.prefab", k_TowerGuid, TowerSource("RectTransform2D", std::move(rect))));
		auto scene = Scene::CreateDetachedScene("UI towers");
		EntityHandle first = SceneSerializer::InstantiatePrefab(*scene, k_TowerGuid);
		EntityHandle second = SceneSerializer::InstantiatePrefab(*scene, k_TowerGuid);
		REQUIRE(first != entt::null);
		REQUIRE(second != entt::null);
		auto& firstRect = scene->GetComponent<RectTransform2DComponent>(first);
		firstRect.AnchoredPosition = { 12.0f, -30.0f };
		firstRect.AnchorMin = firstRect.AnchorMax = { 0.0f, 1.0f };
		auto& secondRect = scene->GetComponent<RectTransform2DComponent>(second);
		secondRect.AnchoredPosition = { 300.0f, 20.0f };
		secondRect.FillWidth = true;
		secondRect.SizeDelta = { 160.0f, 48.0f };

		const Json::Value previous = project.Read("Tower.prefab");
		REQUIRE(Apply(project, *scene, second));
		const Json::Value writtenFile = project.Read("Tower.prefab");
		const Json::Value& written = RootOf(writtenFile);
		CHECK(Field(written, "RectTransform2D", "posX") == doctest::Approx(0.0));
		CHECK_FALSE(written.FindMember("RectTransform2D")->FindMember("fillWidth"));
		CHECK(Field(written, "RectTransform2D", "sizeX") == doctest::Approx(160.0)); // size is part of the prefab

		first = SceneSerializer::RefreshPrefabInstance(*scene, first, previous);
		REQUIRE(first != entt::null);
		const auto& refreshed = scene->GetComponent<RectTransform2DComponent>(first);
		CHECK(refreshed.AnchoredPosition.x == doctest::Approx(12.0f));
		CHECK(refreshed.AnchorMin.y == doctest::Approx(1.0f));
		CHECK_FALSE(refreshed.FillWidth);
		CHECK(refreshed.SizeDelta.x == doctest::Approx(160.0f));
	}
}

TEST_CASE("Applying a prefab instance keeps nested instance placement and variant root names") {
	Application application;
	RegisterBuiltInComponents(SceneManager::GetComponentRegistry());
	ApplyProject project;
	REQUIRE(project.Write("Tower.prefab", k_TowerGuid, TowerSource("Transform2D", Json::Value::MakeObject())));

	SUBCASE("nested instance inside an outer prefab") {
		// A "Wall" prefab holding a Tower instance at (4, 0).
		auto editScene = Scene::CreateDetachedScene("##PrefabEdit");
		Entity wall = editScene->CreateEntity("Wall");
		const EntityHandle nested = SceneSerializer::InstantiatePrefab(*editScene, k_TowerGuid);
		REQUIRE(nested != entt::null);
		editScene->GetEntity(nested).SetParent(wall);
		editScene->GetComponent<Transform2DComponent>(nested).SetPosition({ 4.0f, 0.0f });
		const std::string wallPath = project.PathTo("Wall.prefab");
		const uint64_t wallGuid = SceneSerializer::SaveEntityAsPrefabInstance(*editScene, wall.GetHandle(), wallPath);
		REQUIRE(wallGuid != 0);

		auto scene = Scene::CreateDetachedScene("Two walls");
		EntityHandle first = SceneSerializer::InstantiatePrefab(*scene, wallGuid);
		EntityHandle second = SceneSerializer::InstantiatePrefab(*scene, wallGuid);
		REQUIRE(first != entt::null);
		REQUIRE(second != entt::null);
		scene->GetComponent<Transform2DComponent>(first).SetPosition({ -10.0f, 0.0f });
		scene->GetComponent<NameComponent>(second).Name = "Wall B";
		scene->GetComponent<Transform2DComponent>(second).SetPosition({ 10.0f, 5.0f });
		const EntityHandle secondTop = Child(*scene, Child(*scene, second));
		REQUIRE(secondTop != entt::null);
		scene->GetComponent<Transform2DComponent>(secondTop).SetPosition({ 0.0f, 2.0f });

		const Json::Value previous = ApplyProject::ReadPath(wallPath);
		// Apply from the nested child: the outer instance root is what gets applied.
		const EntityHandle root = SceneSerializer::GetPrefabInstanceRoot(*scene, secondTop);
		REQUIRE(root == second);
		auto staged = Scene::CreateDetachedScene("##PrefabApply");
		const EntityHandle stagedRoot = SceneSerializer::DeserializeEntityFromValue(*staged,
			SceneSerializer::SerializePrefabSourceForApply(*scene, root));
		REQUIRE(stagedRoot != entt::null);
		REQUIRE(SceneSerializer::SaveEntityToFile(*staged, stagedRoot, wallPath));

		first = SceneSerializer::RefreshPrefabInstance(*scene, first, previous);
		REQUIRE(first != entt::null);
		CHECK(scene->GetComponent<NameComponent>(first).Name == "Wall");
		CHECK(scene->GetComponent<Transform2DComponent>(first).LocalPosition.x == doctest::Approx(-10.0f));
		const EntityHandle firstTower = Child(*scene, first);
		REQUIRE(firstTower != entt::null);
		CHECK(scene->GetComponent<Transform2DComponent>(firstTower).LocalPosition.x == doctest::Approx(4.0f));
		CHECK(scene->GetComponent<Transform2DComponent>(Child(*scene, firstTower)).LocalPosition.y == doctest::Approx(2.0f));
	}

	SUBCASE("variant root keeps the variant's name and placement") {
		Json::Value overrides = Json::Value::MakeObject();
		overrides.AddMember("name", Json::Value("Tall Tower"));
		overrides.AddMember("Transform2D.posY", Json::Value(1.5));
		Json::Value variant = Json::Value::MakeObject();
		variant.AddMember("PrefabRef", Json::Value(std::to_string(k_TowerGuid)));
		variant.AddMember("Overrides", std::move(overrides));
		REQUIRE(project.Write("TallTower.prefab", 794002, variant));

		auto scene = Scene::CreateDetachedScene("Variant");
		const EntityHandle instance = SceneSerializer::InstantiatePrefab(*scene, 794002);
		REQUIRE(instance != entt::null);
		CHECK(scene->GetComponent<NameComponent>(instance).Name == "Tall Tower");
		scene->GetComponent<NameComponent>(instance).Name = "Mine";
		scene->GetComponent<Transform2DComponent>(instance).SetPosition({ 9.0f, 9.0f });
		const Json::Value source = SceneSerializer::SerializePrefabSourceForApply(*scene, instance);
		const Json::Value& root = RootOf(source);
		CHECK(root.FindMember("name")->AsStringOr() == "Tall Tower");
		CHECK(Field(root, "Transform2D", "posX") == doctest::Approx(0.0));
		CHECK(Field(root, "Transform2D", "posY") == doctest::Approx(1.5));
		CHECK(source.FindMember("Entity")->FindMember("name")->AsStringOr() == "Tall Tower");
	}
}

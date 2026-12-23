#include <doctest/doctest.h>
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#if FUNKE_WITH_PHYSICS3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#endif
#include "Core/Application.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Utils/Process.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

// A scene's scripts are created, filled from their saved fields and woken in three passes, so a serialized field
// that points at a script on another entity resolves whichever entity the scene visits first. Opt-in like the
// assembly swap test because it starts .NET and runs dotnet build:
//   $env:FUNKE_TEST_MANAGED_RELOAD = "1"   (or the path of a Funke-ScriptCore.dll)
//   scripts\dev\Test.ps1 -Suite Engine -Filter "*script references*"
namespace {
	using namespace Funke;
	namespace fs = std::filesystem;

	fs::path ResolveRefsScriptCore()
	{
		const char* requested = std::getenv("FUNKE_TEST_MANAGED_RELOAD");
		if (requested && std::string_view(requested) != "1") return Path::FromUtf8(requested);
		return Path::FromUtf8(Path::ExecutableDir()).parent_path() / "Funke-ScriptCore" / "Funke-ScriptCore.dll";
	}

	std::string RefsField(uint32_t handle, std::string_view name)
	{
		const char* json = ScriptEngine::GetCallbacks().GetScriptFields(static_cast<int32_t>(handle));
		Json::Value fields;
		REQUIRE(json);
		REQUIRE(Json::TryParse(json, fields));
		REQUIRE(fields.IsArray());
		for (const Json::Value& field : fields.GetArray()) {
			const Json::Value* fieldName = field.FindMember("name");
			const Json::Value* value = field.FindMember("value");
			if (fieldName && value && fieldName->AsStringOr() == name) return value->AsStringOr();
		}
		FAIL("field missing: " << name);
		return {};
	}

	uint32_t ScriptHandle(Scene& scene, EntityHandle entity, const std::string& className)
	{
		for (const ScriptInstance& instance : scene.GetComponent<ScriptComponent>(entity).Scripts)
			if (ScriptEngine::ManagedTypeNamesMatch(instance.GetClassName(), className)) return instance.GetGCHandle();
		return 0;
	}
}

namespace {
	// A headless application running .NET with the fixture's scripts loaded.
	struct ManagedRefsSession {
		struct RefsApplication : Application {
			ApplicationConfig GetConfiguration() const override {
				auto config = ApplicationConfig::Headless();
				config.EnablePhysics2D = config.EnableAudio = config.EnablePackageHost = false;
				config.EnableScripting = true;
				return config;
			}
			void ConfigureScenes() override {
				SceneManager::RegisterScene("Managed script references").WithoutDefaultCamera2D().SetAsStartupScene();
			}
		} App;
		fs::path Directory = fs::temp_directory_path()
			/ ("FunkeScriptRefs" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		bool Running = false;

		~ManagedRefsSession() {
			if (Running) {
				Application::SetIsPlaying(false);
				App.FinishRunCycle();
			}
			std::error_code error;
			fs::remove_all(Directory, error);
		}

		void Begin() {
			Running = App.BeginRun();
			REQUIRE(Running);
			const fs::path core = ResolveRefsScriptCore();
			INFO("Funke-ScriptCore: " << Path::ToUtf8(core));
			REQUIRE(fs::is_regular_file(core));
			if (!ScriptEngine::IsInitialized()) ScriptEngine::LoadCoreAssembly(Path::ToUtf8(core));
			REQUIRE(ScriptEngine::IsInitialized());

			const fs::path fixture = fs::path(__FILE__).parent_path().parent_path().parent_path() / "Fixtures/ManagedScriptRefs";
			fs::create_directories(Directory);
			for (const char* file : { "ScriptRefsProbe.csproj", "ScriptRefs.cs", "EngineCallbacks.cs" }) fs::copy_file(fixture / file, Directory / file);
			const auto result = Process::Run({ "dotnet", "build", Path::ToUtf8(Directory / "ScriptRefsProbe.csproj"), "-c", "Release",
				"--nologo", "-v", "q", "-p:FunkeScriptCore=" + Path::ToUtf8(core), "-o", Path::ToUtf8(Directory / "out") },
				Directory, std::chrono::minutes(3));
			INFO(result.Output);
			REQUIRE(result.Succeeded());
			REQUIRE(ScriptEngine::LoadUserAssembly(Path::ToUtf8(Directory / "out" / "ScriptRefsProbe.dll")));
			Application::SetIsPlaying(true);
		}
	};
}

TEST_CASE("Serialized script references resolve on scene load whichever entity comes first"
	* doctest::skip(std::getenv("FUNKE_TEST_MANAGED_RELOAD") == nullptr)) {
	ManagedRefsSession session;
	session.Begin();

	auto scene = SceneManager::GetActiveScene();
	REQUIRE(scene);

	auto addScript = [&](const char* className) {
		Entity entity = scene->CreateEntity();
		entity.GetOrAddComponent<Transform2DComponent>();
		REQUIRE(entity.AddComponent<ScriptComponent>().AddScript(className, ScriptType::Managed));
		return entity.GetHandle();
	};
	// Saved fields as a scene file stores them: "<target entity id>:<script class>".
	auto link = [&](EntityHandle holder, EntityHandle target, int id) {
		scene->GetComponent<ScriptComponent>(target).PendingFieldValues["RefTarget.Id"] = std::to_string(id);
		scene->GetComponent<ScriptComponent>(holder).PendingFieldValues["RefHolder.Target"] =
			std::to_string(scene->GetEntityPersistentID(target)) + ":RefTarget";
	};

	// Both orders, so one pair has the holder visited before its target however the scene iterates.
	const EntityHandle holderFirst = addScript("RefHolder");
	const EntityHandle targetAfter = addScript("RefTarget");
	const EntityHandle targetFirst = addScript("RefTarget");
	const EntityHandle holderAfter = addScript("RefHolder");
	link(holderFirst, targetAfter, 5);
	link(holderAfter, targetFirst, 6);

	// A second ScriptSystem on a running scene only wakes that scene's scripts (the scene-load path).
	ScriptSystem scripts;
	scripts.Awake(*scene);

	for (auto [holder, target, id] : { std::tuple{ holderFirst, targetAfter, 5 }, std::tuple{ holderAfter, targetFirst, 6 } }) {
		CAPTURE(id);
		const uint32_t holderHandle = ScriptHandle(*scene, holder, "RefHolder");
		REQUIRE(holderHandle != 0);
		REQUIRE(ScriptHandle(*scene, target, "RefTarget") != 0);
		// Listed for the Inspector and saved in the canonical identity form, so an editor save keeps the reference.
		CHECK(RefsField(holderHandle, "Target") == std::to_string(scene->GetEntityPersistentID(target)) + ":type:RefTarget");
		// Every field is applied before any OnAwake: the holder already sees the target's saved Id.
		CHECK(RefsField(holderHandle, "SawTargetInAwake") == "true");
		CHECK(RefsField(holderHandle, "TargetIdInAwake") == std::to_string(id));
	}
	scripts.OnDestroy(*scene);
}

// The incoming copy loads while the outgoing one still owns the same entity ids, so its C# scripts can only be
// created after the swap. They must still be created, filled and woken together, before the first OnStart.
TEST_CASE("Replacing a scene with the same entity ids wakes every script before any OnStart (script references)"
	* doctest::skip(std::getenv("FUNKE_TEST_MANAGED_RELOAD") == nullptr)) {
	ManagedRefsSession session;
	session.Begin();

	Json::Value content;
	for (const char* name : { "Order", "Order Copy" }) {
		SceneManager::RegisterScene(name).WithoutDefaultCamera2D().OnLoad([&content](Scene& scene) {
			if (content.IsObject()) REQUIRE(SceneSerializer::DeserializeScene(scene, content));
		});
	}
	REQUIRE(SceneManager::TryLoadScene("Order").Succeeded());

	constexpr int k_ProbeCount = 4;
	std::vector<uint64_t> ids;
	{
		Scene& scene = *SceneManager::GetActiveScene();
		std::vector<EntityHandle> probes;
		for (int i = 0; i < k_ProbeCount; ++i) {
			Entity entity = scene.CreateEntity();
			entity.GetOrAddComponent<Transform2DComponent>();
			REQUIRE(entity.AddComponent<ScriptComponent>().AddScript("OrderProbe", ScriptType::Managed));
			probes.push_back(entity.GetHandle());
			ids.push_back(scene.GetEntityPersistentID(entity.GetHandle()));
		}
		// A ring, so some probe always references one that is visited later.
		for (int i = 0; i < k_ProbeCount; ++i) {
			auto& fields = scene.GetComponent<ScriptComponent>(probes[i]).PendingFieldValues;
			fields["OrderProbe.Id"] = std::to_string(i + 1);
			fields["OrderProbe.Next"] = std::to_string(ids[(i + 1) % k_ProbeCount]) + ":OrderProbe";
		}
		content = SceneSerializer::SerializeScene(scene);
	}

	ScriptSystem scripts;
	auto checkOrder = [&](const std::string& step) {
		CAPTURE(step);
		Scene* scene = SceneManager::GetActiveScene();
		REQUIRE(scene);
		auto probe = [&](int i) {
			EntityHandle entity = entt::null;
			REQUIRE(scene->TryResolveEntityRef(ids[i], entity));
			const uint32_t handle = ScriptHandle(*scene, entity, "OrderProbe");
			REQUIRE(handle != 0);
			return handle;
		};
		for (int i = 0; i < k_ProbeCount; ++i) {
			CAPTURE(i);
			CHECK(RefsField(probe(i), "AwakeCalls") == "1");
			CHECK(RefsField(probe(i), "StartCalls") == "0");
			CHECK(RefsField(probe(i), "NextIdInAwake") == std::to_string((i + 1) % k_ProbeCount + 1));
		}
		scripts.Update(*scene);
		for (int i = 0; i < k_ProbeCount; ++i) {
			CAPTURE(i);
			CHECK(RefsField(probe(i), "AwakeCalls") == "1");
			CHECK(RefsField(probe(i), "StartCalls") == "1");
			CHECK(RefsField(probe(i), "AwakeInStart") == std::to_string(k_ProbeCount));
		}
	};

	REQUIRE(SceneManager::TryLoadScene("Managed script references").Succeeded());
	REQUIRE(SceneManager::TryLoadScene("Order").Succeeded());
	checkOrder("first load");
	REQUIRE(SceneManager::TryRestartScene("Order").Succeeded());
	checkOrder("restart");
	REQUIRE(SceneManager::TryLoadScene("Order Copy").Succeeded());
	checkOrder("copy with the same ids");
}

#if FUNKE_WITH_PHYSICS3D
namespace {
	Entity AddProbe(Scene& scene, const char* name, const char* className, const Vec3& position) {
		Entity entity = scene.CreateEmptyEntity();
		entity.AddComponent<NameComponent>(std::string(name));
		entity.AddComponent<Transform3DComponent>().Position = position;
		REQUIRE(entity.AddComponent<ScriptComponent>().AddScript(className, ScriptType::Managed));
		return entity;
	}

	void AddCrash(Scene& scene, const std::string& loadOnHit) {
		// The car's collider is a child, so its body is a compound; the barrel falls asleep before it is hit.
		Entity car = AddProbe(scene, "Car", "HitProbe", { -10.0f, 0.0f, 0.0f });
		auto& carBody = car.AddComponent<Rigidbody3DComponent>();
		carBody.Mass = 1000.0f;
		carBody.GravityScale = 0.0f;
		Entity hull = scene.CreateEmptyEntity();
		hull.AddComponent<Transform3DComponent>();
		hull.AddComponent<BoxCollider3DComponent>();
		hull.SetParent(car);
		car.GetComponent<ScriptComponent>().PendingFieldValues["HitProbe.Speed"] = "8";

		Entity barrel = AddProbe(scene, "Barrel", "HitProbe", Vec3(0.0f));
		auto& barrelBody = barrel.AddComponent<Rigidbody3DComponent>();
		barrelBody.Mass = 90.0f;
		barrelBody.GravityScale = 0.0f;
		barrel.AddComponent<BoxCollider3DComponent>();
		barrel.GetComponent<ScriptComponent>().PendingFieldValues["HitProbe.LoadOnHit"] = loadOnHit;
	}

	EntityHandle FindNamed(Scene& scene, std::string_view name) {
		for (auto [entity, component] : scene.GetRegistry().view<NameComponent>().each())
			if (component.Name == name) return entity;
		return entt::null;
	}

	// Runs frames until the condition holds. The frames follow the real clock, so the limit is a time.
	template <typename TCondition>
	bool RunUntil(Application& app, TCondition&& condition) {
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (!condition()) {
			if (std::chrono::steady_clock::now() > end || !app.RunFrame()) return false;
		}
		return true;
	}
}

TEST_CASE("3D scripts see world poses in OnStart, both sides of a hit and safe scene loads in a fixed step (script callbacks)"
	* doctest::skip(std::getenv("FUNKE_TEST_MANAGED_RELOAD") == nullptr)) {
	ManagedRefsSession session;
	session.Begin();

	SUBCASE("OnStart of a nested child that no transform update has seen yet") {
		Scene& scene = *SceneManager::GetActiveScene();
		Entity root = scene.CreateEmptyEntity();
		auto& rootTransform = root.AddComponent<Transform3DComponent>();
		rootTransform.Position = { 10.0f, 0.0f, 0.0f };
		rootTransform.Rotation = { 0.0f, 90.0f, 0.0f };
		Entity middle = scene.CreateEmptyEntity();
		middle.AddComponent<Transform3DComponent>().Position = { 0.0f, 2.0f, 0.0f };
		middle.SetParent(root);
		Entity leaf = AddProbe(scene, "Leaf", "WorldPoseProbe", { 0.0f, 0.0f, 3.0f });
		leaf.SetParent(middle);
		ScriptSystem scripts;
		scripts.Awake(scene);
		scripts.Update(scene);
		const uint32_t handle = ScriptHandle(scene, leaf.GetHandle(), "WorldPoseProbe");
		REQUIRE(handle != 0);
		CHECK(std::stof(RefsField(handle, "X")) == doctest::Approx(13.0f));
		CHECK(std::stof(RefsField(handle, "Y")) == doctest::Approx(2.0f));
		CHECK(std::stof(RefsField(handle, "Z")) == doctest::Approx(0.0f));
		CHECK(std::stof(RefsField(handle, "ForwardX")) == doctest::Approx(-1.0f));
		scripts.OnDestroy(scene);
	}

	SUBCASE("OnStart of a nested 2D child that no transform update has seen yet") {
		Scene& scene = *SceneManager::GetActiveScene();
		Entity root = scene.CreateEntity("Root 2D");
		root.GetOrAddComponent<Transform2DComponent>().SetPosition({ 10.0f, 0.0f });
		Entity leaf = scene.CreateEntity("Leaf 2D");
		leaf.SetParent(root);
		leaf.GetOrAddComponent<Transform2DComponent>().LocalPosition = { 3.0f, 2.0f };
		leaf.GetComponent<Transform2DComponent>().MarkDirty();
		REQUIRE(leaf.AddComponent<ScriptComponent>().AddScript("WorldPoseProbe2D", ScriptType::Managed));
		ScriptSystem scripts;
		scripts.Awake(scene);
		scripts.Update(scene);
		const uint32_t handle = ScriptHandle(scene, leaf.GetHandle(), "WorldPoseProbe2D");
		REQUIRE(handle != 0);
		CHECK(std::stof(RefsField(handle, "X")) == doctest::Approx(13.0f));
		CHECK(std::stof(RefsField(handle, "Y")) == doctest::Approx(2.0f));
		// The parent moved in between, so a read and a write that disagree about it would show up here.
		CHECK(std::stof(RefsField(handle, "MovedLocalX")) == doctest::Approx(4.0f));
		scripts.OnDestroy(scene);
	}

	SUBCASE("a sleeping body that is hit gets its own OnCollisionEnter3D") {
		SceneManager::RegisterScene("Crash").WithoutDefaultCamera2D().OnLoad([](Scene& scene) { AddCrash(scene, ""); });
		REQUIRE(SceneManager::TryLoadScene("Crash").Succeeded());
		Scene& scene = *SceneManager::GetActiveScene();
		const uint32_t car = ScriptHandle(scene, FindNamed(scene, "Car"), "HitProbe");
		const uint32_t barrel = ScriptHandle(scene, FindNamed(scene, "Barrel"), "HitProbe");
		REQUIRE(car != 0);
		REQUIRE(barrel != 0);
		REQUIRE(RunUntil(session.App, [&] { return RefsField(car, "Hits") != "0"; }));
		CHECK(RefsField(car, "Other") == "Barrel");
		CHECK(RefsField(barrel, "Hits") == "1");
		CHECK(RefsField(barrel, "Other") == "Car");
		// The step is over: the barrel already moves with the car, so comparing velocities here finds no impact.
		CHECK(std::stof(RefsField(barrel, "SpeedInCallback")) > 6.0f);
		// The event itself carries the speed from before the impact, seen from each side.
		CHECK(std::stof(RefsField(barrel, "ImpactX")) == doctest::Approx(8.0f).epsilon(0.02));
		CHECK(std::stof(RefsField(car, "ImpactX")) == doctest::Approx(-8.0f).epsilon(0.02));
		CHECK(std::stof(RefsField(barrel, "ImpactSpeed")) == doctest::Approx(8.0f).epsilon(0.02));
		CHECK(std::stof(RefsField(car, "ImpactSpeed")) == doctest::Approx(8.0f).epsilon(0.02));
	}

	SUBCASE("LoadScene from a fixed step and from a hit callback") {
		bool hit = false;
		SUBCASE("OnFixedUpdate") {}
		SUBCASE("OnCollisionEnter3D") { hit = true; }
		SceneManager::RegisterScene("Before").WithoutDefaultCamera2D().OnLoad([hit](Scene& scene) {
			if (hit) AddCrash(scene, "After");
			else AddProbe(scene, "Loader", "FixedStepLoader", Vec3(0.0f))
				.GetComponent<ScriptComponent>().PendingFieldValues["FixedStepLoader.Next"] = "After";
		});
		SceneManager::RegisterScene("After").WithoutDefaultCamera2D().OnLoad([](Scene& scene) {
			AddProbe(scene, "Report", "LoadReport", Vec3(0.0f));
		});
		REQUIRE(SceneManager::TryLoadScene("Before").Succeeded());
		REQUIRE(RunUntil(session.App, [] { return SceneManager::GetActiveScene()->GetName() == "After"; }));
		REQUIRE(session.App.RunFrame());
		CHECK(SceneManager::GetLoadedSceneCount() == 1);
		Scene& scene = *SceneManager::GetActiveScene();
		const uint32_t report = ScriptHandle(scene, FindNamed(scene, "Report"), "LoadReport");
		REQUIRE(report != 0);
		CHECK(RefsField(report, "Error") == "");
		CHECK(RefsField(report, "ActiveAfterCall") == "Before");
		CHECK(RefsField(report, "Awakes") == "1");
	}
}
#endif

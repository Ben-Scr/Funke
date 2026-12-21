#include <doctest/doctest.h>

#include "Components/General/NameComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/NativeScript.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"

#include <stdexcept>
#include <string>

using namespace Funke;

namespace NativeFaultTests {
	struct Counters {
		static inline int Starts = 0;
		static inline int Updates = 0;
		static inline int Spawned = 0;
		static inline bool Throw = true;
		static void Reset() { Starts = Updates = Spawned = 0; Throw = true; }
	};

	// Start has a side effect (spawns an entity); Update throws while Counters::Throw is set.
	class ThrowingUpdate final : public NativeScript {
	public:
		void Start() override {
			++Counters::Starts;
			if (Scene* scene = GetScene()) { scene->CreateEntity("Spawned by Start"); ++Counters::Spawned; }
		}
		void Update() override {
			++Counters::Updates;
			if (Counters::Throw) throw std::runtime_error("boom");
		}
	};

	class ThrowingStart final : public NativeScript {
	public:
		void Start() override {
			++Counters::Starts;
			throw std::runtime_error("bad start");
		}
		void Update() override { ++Counters::Updates; }
	};
}
REGISTER_SCRIPT(NativeFaultTests::ThrowingUpdate)
REGISTER_SCRIPT(NativeFaultTests::ThrowingStart)

namespace {
	struct FaultApplication final : Application {
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnablePackageHost = false;
			config.EnableScripting = false;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Native faults").WithoutDefaultCamera2D().SetAsStartupScene();
		}
	};

	// The test binary's REGISTER_SCRIPT classes; the engine DLL has its own registry.
	void LoadTestScripts() {
		ScriptSystem::GetNativeHost().LoadLinkedScripts(NativeScriptRegistry::Create,
			[](NativeScript* script) { delete script; },
			[](const char* name) { return NativeScriptRegistry::Has(name) ? 1 : 0; },
			NativeScriptRegistry::NameAt);
	}

	// A headless application with the test binary's scripts as the native script build.
	struct NativeFaultRun {
		FaultApplication App;
		NativeFaultRun() {
			REQUIRE(App.BeginRun());
			LoadTestScripts();
		}
		~NativeFaultRun() {
			ScriptSystem::GetNativeHost().UnloadDLL();
			App.FinishRunCycle();
		}
		Scene& GetScene() {
			Scene* scene = SceneManager::GetActiveScene();
			REQUIRE(scene);
			return *scene;
		}
	};

	ScriptInstance& Attachment(Entity entity) { return entity.GetComponent<ScriptComponent>().Scripts.front(); }
}

TEST_CASE("Native scripts that throw in Update run Start once and stay stopped until retried or rebuilt") {
	NativeFaultTests::Counters::Reset();
	NativeFaultRun run;
	Scene* scene = &run.GetScene();
	Entity entity = scene->CreateEntity("Player");
	entity.AddComponent<ScriptComponent>().AddScript("NativeFaultTests::ThrowingUpdate", ScriptType::Native);
	ScriptSystem scripts;
	REQUIRE(ScriptSystem::GetNativeHost().HasClass("NativeFaultTests::ThrowingUpdate"));

	for (int frame = 0; frame < 6; ++frame) scripts.Update(*scene);
	CHECK(NativeFaultTests::Counters::Starts == 1);
	CHECK(NativeFaultTests::Counters::Spawned == 1);
	CHECK(NativeFaultTests::Counters::Updates == 1);
	CHECK_FALSE(Attachment(entity).HasNativeInstance());
	const std::string* fault = ScriptSystem::GetNativeScriptFault(Attachment(entity));
	REQUIRE(fault != nullptr);
	CHECK(fault->find("Update") != std::string::npos);
	CHECK(fault->find("boom") != std::string::npos);

	// Retry runs Start again, once.
	CHECK(ScriptSystem::RetryNativeScript(entity, 0));
	CHECK_FALSE(ScriptSystem::RetryNativeScript(entity, 0));
	for (int frame = 0; frame < 4; ++frame) scripts.Update(*scene);
	CHECK(NativeFaultTests::Counters::Starts == 2);
	CHECK(NativeFaultTests::Counters::Updates == 2);
	REQUIRE(ScriptSystem::GetNativeScriptFault(Attachment(entity)) != nullptr);

	// A new script build lifts the stop on its own; with the cause fixed the script keeps running.
	NativeFaultTests::Counters::Throw = false;
	LoadTestScripts();
	CHECK(ScriptSystem::GetNativeScriptFault(Attachment(entity)) == nullptr);
	for (int frame = 0; frame < 4; ++frame) scripts.Update(*scene);
	CHECK(NativeFaultTests::Counters::Starts == 3);
	CHECK(NativeFaultTests::Counters::Updates == 6);
	CHECK(Attachment(entity).HasNativeInstance());
	CHECK(NativeFaultTests::Counters::Spawned == 3);
	scripts.OnDestroy(*scene);
}

TEST_CASE("Native scripts that throw in Start are not started again every frame") {
	NativeFaultTests::Counters::Reset();
	NativeFaultRun run;
	Scene* scene = &run.GetScene();
	Entity entity = scene->CreateEntity("Spawner");
	entity.AddComponent<ScriptComponent>().AddScript("NativeFaultTests::ThrowingStart", ScriptType::Native);
	ScriptSystem scripts;
	for (int frame = 0; frame < 6; ++frame) scripts.Update(*scene);
	CHECK(NativeFaultTests::Counters::Starts == 1);
	CHECK(NativeFaultTests::Counters::Updates == 0);
	const std::string* fault = ScriptSystem::GetNativeScriptFault(Attachment(entity));
	REQUIRE(fault != nullptr);
	CHECK(fault->find("Start") != std::string::npos);
	CHECK(fault->find("bad start") != std::string::npos);
	scripts.OnDestroy(*scene);
}

#include <doctest/doctest.h>

#include "Components/General/NameComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Log.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/NativeScript.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"

#include <stdexcept>
#include <string>
#include <vector>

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

namespace NativeReloadTests {
	struct Point { float X, Y; };
	static inline uint32_t StateVersion = 1;
	static inline bool ReadAll = true;
	static inline int Restores = 0;
	static inline int Count = 0;
	static inline std::string Text;

	class Counter final : public NativeScript {
	public:
		void Start() override { m_Count = 100; }
		void Update() override { Count = ++m_Count; Text = m_Name + std::to_string(m_Path.size() + size_t(m_Point.Y)); }
		uint32_t GetReloadStateVersion() const override { return StateVersion; }
		void CaptureReloadState(NativeReloadState& state) const override {
			state.Set("count", m_Count);
			state.Set("name", std::string("run"));
			state.Set("path", std::vector<Point>{ { 1, 2 }, { 3, 4 } });
			state.Set("point", Point{ 5, 6 });
		}
		void RestoreReloadState(NativeReloadState& state) override {
			++Restores;
			state.TryGet("count", m_Count);
			if (!ReadAll) return;
			state.TryGet("name", m_Name);
			state.TryGet("path", m_Path);
			state.TryGet("point", m_Point);
		}
	private:
		int m_Count = 0;
		std::string m_Name;
		std::vector<Point> m_Path;
		Point m_Point{};
	};

	// No reload methods: behaves as before.
	class Plain final : public NativeScript {
	public:
		void Update() override { Count = ++m_Count; }
	private:
		int m_Count = 0;
	};
}
REGISTER_SCRIPT(NativeReloadTests::Counter)
REGISTER_SCRIPT(NativeReloadTests::Plain)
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

TEST_CASE("Native scripts carry captured state across a rebuild and others start fresh") {
	using namespace NativeReloadTests;
	StateVersion = 1; ReadAll = true; Restores = 0; Count = 0;
	NativeFaultRun run;
	Scene* scene = &run.GetScene();
	std::vector<std::string> warnings;
	const auto listener = Log::OnLog.Add([&](const Log::Entry& entry) { if (entry.Message.find("reload") != std::string::npos) warnings.push_back(entry.Message); });
	struct Unsubscribe { EventId Id; ~Unsubscribe() { Log::OnLog.Remove(Id); } } unsubscribe{ listener };
	const auto swap = [] { return ScriptSystem::SwapNativeScripts([] { LoadTestScripts(); return true; }); };
	ScriptSystem scripts;

	Entity entity = scene->CreateEntity("Counter");
	entity.AddComponent<ScriptComponent>().AddScript("NativeReloadTests::Counter", ScriptType::Native);
	SUBCASE("state survives, also when loading fails") {
		for (int frame = 0; frame < 3; ++frame) scripts.Update(*scene);
		CHECK(Count == 103);
		REQUIRE(swap());
		CHECK_FALSE(Attachment(entity).HasNativeInstance());
		scripts.Update(*scene);
		CHECK(Count == 104);
		CHECK(Text == "run8");
		CHECK(Restores == 1);
		CHECK_FALSE(ScriptSystem::SwapNativeScripts([] { return false; }));
		scripts.Update(*scene);
		CHECK(Count == 105);
		CHECK(warnings.empty());
	}
	SUBCASE("another version drops the state with a warning") {
		scripts.Update(*scene);
		REQUIRE(ScriptSystem::SwapNativeScripts([] { LoadTestScripts(); StateVersion = 2; return true; }));
		scripts.Update(*scene);
		CHECK(Count == 101);
		CHECK(Restores == 0);
		REQUIRE(warnings.size() == 1);
		CHECK(warnings[0].find("version 1") != std::string::npos);
	}
	SUBCASE("unread values are named") {
		ReadAll = false;
		scripts.Update(*scene);
		REQUIRE(swap());
		scripts.Update(*scene);
		CHECK(Count == 102);
		REQUIRE(warnings.size() == 1);
		CHECK(warnings[0].find("name, path, point") != std::string::npos);
	}
	SUBCASE("a script without the methods starts fresh") {
		scene->DestroyEntity(entity);
		Entity plain = scene->CreateEntity("Plain");
		plain.AddComponent<ScriptComponent>().AddScript("NativeReloadTests::Plain", ScriptType::Native);
		for (int frame = 0; frame < 3; ++frame) scripts.Update(*scene);
		CHECK(Count == 3);
		REQUIRE(swap());
		scripts.Update(*scene);
		CHECK(Count == 1);
		CHECK(warnings.empty());
	}
	scripts.OnDestroy(*scene);
}

TEST_CASE("Native reload state rejects missing keys and changed types") {
	NativeReloadState state;
	CHECK(state.IsEmpty());
	state.Set("value", 7);
	state.Set("text", "abc");
	float wrong = 1.5f;
	int value = 0;
	std::string text;
	std::vector<int> list{ 1 };
	CHECK_FALSE(state.TryGet("value", wrong));
	CHECK(wrong == 1.5f);
	CHECK_FALSE(state.TryGet("other", value));
	CHECK_FALSE(state.TryGet("text", list));
	CHECK(list.size() == 1);
	CHECK(state.GetUnreadKeys() == "text, value");
	CHECK(state.TryGet("value", value));
	CHECK(value == 7);
	CHECK(state.TryGet("text", text));
	CHECK(text == "abc");
	CHECK(state.GetUnreadKeys().empty());
}

namespace NativeScheduleTests {
	static inline int Updates = 0, Steps = 0, Starts = 0;
	static inline std::string Order;

	class Idle final : public NativeScript {
	public:
		void Start() override { ++Starts; }
	};
	class Physics final : public NativeScript {
	public:
		void FixedUpdate() override { ++Steps; }
	};
	class HiddenBase : public NativeScript {
	private:
		void Update() override { ++Updates; }
	};
	class Hidden final : public HiddenBase {};

	struct Trace {
		char Name;
		~Trace() { Order += Name; }
	};
	class Routines final : public NativeScript {
	public:
		Coroutine Hold(char name) { Trace trace{ name }; for (;;) co_await WaitForNextFrame{}; }
		Coroutine Once(char name) { co_await WaitForNextFrame{}; Order += name; }
		Coroutine StopSelf() { co_await WaitForNextFrame{}; StopAllCoroutines(); Order += '!'; co_await WaitForNextFrame{}; Order += '?'; }
		Coroutine Spawn() { co_await WaitForNextFrame{}; RunCoroutine(Once('n')); Order += 's'; }
	};
}
REGISTER_SCRIPT(NativeScheduleTests::Idle)
REGISTER_SCRIPT(NativeScheduleTests::Physics)
REGISTER_SCRIPT(NativeScheduleTests::Hidden)
REGISTER_SCRIPT(NativeScheduleTests::Routines)

TEST_CASE("Native scripts get exactly the frame callbacks they override, private ones included")
{
	using namespace NativeScheduleTests;
	NativeFaultRun run;
	Scene& scene = run.GetScene();
	Updates = Steps = Starts = 0;
	scene.CreateEntity("Idle").AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Idle", ScriptType::Native);
	scene.CreateEntity("Physics").AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Physics", ScriptType::Native);
	scene.CreateEntity("Hidden").AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Hidden", ScriptType::Native);
	CHECK((NativeScriptFactory::CallbackMask<Idle>() & (ScriptCallback_Update | ScriptCallback_FixedUpdate)) == 0u);
	CHECK((NativeScriptFactory::CallbackMask<Physics>() & ScriptCallback_Update) == 0u);
	CHECK((NativeScriptFactory::CallbackMask<Hidden>() & ScriptCallback_Update) != 0u);

	ScriptSystem system;
	for (int i = 0; i < 3; ++i) {
		system.Update(scene);
		system.FixedUpdate(scene);
	}
	CHECK(Starts == 1);
	CHECK(Updates == 3);
	CHECK(Steps == 3);

	// Added after the lists were built.
	scene.CreateEntity("Late").AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Physics", ScriptType::Native);
	system.Update(scene);
	system.FixedUpdate(scene);
	CHECK(Steps == 5);
}

TEST_CASE("Script snapshots follow disable, re-enable and replacement in both frame walks")
{
	using namespace NativeScheduleTests;
	NativeFaultRun run;
	Scene& scene = run.GetScene();
	Updates = Steps = Starts = 0;
	Entity update = scene.CreateEntity("Moving");
	Entity fixed = scene.CreateEntity("Simulating");
	update.AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Hidden", ScriptType::Native);
	fixed.AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Physics", ScriptType::Native);

	ScriptSystem system;
	auto tick = [&] {
		system.Update(scene);
		system.FixedUpdate(scene);
	};
	tick();
	CHECK(Updates == 1);
	CHECK(Steps == 1);
	update.SetEnabled(false);
	fixed.SetEnabled(false);
	tick();
	CHECK(Updates == 1);
	CHECK(Steps == 1);
	update.SetEnabled(true);
	fixed.SetEnabled(true);
	tick();
	CHECK(Updates == 2);
	CHECK(Steps == 2);
	scene.DestroyEntity(update);
	scene.CreateEntity("Replacement").AddComponent<ScriptComponent>().AddScript("NativeScheduleTests::Physics", ScriptType::Native);
	tick();
	CHECK(Updates == 2);
	CHECK(Steps == 4);
}

TEST_CASE("Native coroutines run in start order and can stop themselves and start others while running")
{
	using namespace NativeScheduleTests;
	NativeFaultRun run;
	Order.clear();
	NativeScriptHost& host = ScriptSystem::GetNativeHost();
	Entity entity = run.GetScene().CreateEntity("Routines");
	auto* first = entity.AddComponent<Routines>();
	auto* other = run.GetScene().CreateEntity("Other").AddComponent<Routines>();
	REQUIRE(first);
	REQUIRE(other);

	first->RunCoroutine(first->Hold('a'));
	const uint64_t middle = first->RunCoroutine(first->Hold('b'));
	first->RunCoroutine(first->Hold('c'));
	other->RunCoroutine(other->Once('1'));
	other->RunCoroutine(other->Spawn());
	other->RunCoroutine(other->Once('2'));
	host.CancelCoroutines(other, middle);
	CHECK(Order.empty());
	first->StopCoroutine(middle);
	CHECK(Order == "b");
	host.PumpCoroutines(false, 0.1f);
	CHECK(Order == "b1s2");
	host.PumpCoroutines(false, 0.1f);
	CHECK(Order == "b1s2n");

	Order.clear();
	first->RunCoroutine(first->StopSelf());
	host.PumpCoroutines(false, 0.1f);
	CHECK(Order == "ac!");
	host.PumpCoroutines(false, 0.1f);
	CHECK(Order == "ac!");

	Order.clear();
	first->RunCoroutine(first->Hold('d'));
	entity.RemoveComponent<Routines>();
	CHECK(Order == "d");
}

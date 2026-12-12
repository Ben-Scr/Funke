#include <doctest/doctest.h>

#include "Bridge/EditorSceneEdit.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Undo/UndoStack.hpp"
#include "Utils/Process.hpp"

#include <cstdlib>
#include <string>

// EDT-037: C++ (native) scripts in agent batches. A snapshot restores the script entry and its authored field
// text; only a live instance with runtime state refuses the subtree.
using namespace Funke;

namespace {
	struct NativeFixture {
		struct HostApplication : Application {
			ApplicationConfig GetConfiguration() const override {
				auto config = ApplicationConfig::Headless();
				config.EnablePhysics2D = config.EnableAudio = config.EnableScripting = config.EnablePackageHost = false;
				config.JobSystemWorkerCount = 1;
				return config;
			}
			void ConfigureScenes() override {
				SceneManager::RegisterScene("Native transaction host").WithoutDefaultCamera2D().SetAsStartupScene();
			}
		} App;
		std::shared_ptr<Scene> Detached;
		UndoStack History;

		NativeFixture() {
			REQUIRE(App.BeginRun());
			Detached = Scene::CreateDetachedScene("Native transactions");
		}
		~NativeFixture() {
			Detached.reset();
			Application::SetIsPlaying(false);
			App.FinishRunCycle();
			Process::ResetCancellation();  // Shutdown cancels every later Process::Run in this test process
		}

		Json::Value Run(const std::string& operations, const std::function<void()>& beforeApply = {}) {
			Json::Value request;
			std::string error;
			REQUIRE_MESSAGE(Json::TryParse("{\"operations\":[" + operations + "]}", request, &error), error);
			return EditorSceneEdit::Apply(*Detached, History, request, beforeApply);
		}
		Entity Resolve(uint64_t id) {
			EntityHandle handle = entt::null;
			REQUIRE(Detached->TryResolveEntityRef(id, handle));
			return Detached->GetEntity(handle);
		}
	};

	std::string Code(const Json::Value& result) {
		const auto* code = result.FindMember("code");
		return code ? code->AsStringOr() : std::string();
	}
	bool Succeeded(const Json::Value& result) { return result.FindMember("ok")->AsBoolOr(false); }
	std::string Ref(uint64_t id) { return "{\"id\":\"" + std::to_string(id) + "\"}"; }
	std::string Rename(uint64_t id, const char* name) { return "{\"op\":\"entity.rename\",\"entity\":" + Ref(id) + ",\"name\":\"" + name + "\"}"; }
	std::string Add(uint64_t id, const std::string& className) { return "{\"op\":\"component.add\",\"entity\":" + Ref(id) + ",\"component\":\"script:" + className + "\"}"; }
	std::string Set(uint64_t id, const std::string& className, const char* field, const char* value) {
		return "{\"op\":\"property.set\",\"entity\":" + Ref(id) + ",\"component\":\"script:" + className + "\",\"property\":\"" + field + "\",\"value\":" + value + "}";
	}
	constexpr const char* k_Undo = R"({"op":"history.undo"})";
	constexpr const char* k_Redo = R"({"op":"history.redo"})";

	const ScriptInstance* FindScript(Entity entity, const std::string& className) {
		if (!entity.HasComponent<ScriptComponent>()) return nullptr;
		for (const auto& script : entity.GetComponent<ScriptComponent>().Scripts) if (script.GetClassName() == className) return &script;
		return nullptr;
	}
	std::string Pending(Entity entity, const std::string& key) {
		if (!entity.HasComponent<ScriptComponent>()) return {};
		const auto& pending = entity.GetComponent<ScriptComponent>().PendingFieldValues;
		const auto found = pending.find(key);
		return found == pending.end() ? std::string() : found->second;
	}
}

TEST_CASE_FIXTURE(NativeFixture, "A C++ script without a live instance no longer blocks its subtree and survives undo") {
	Entity entity = Detached->CreateEntity("Mover");
	const uint64_t id = Detached->GetEntityPersistentID(entity.GetHandle());
	auto& scripts = entity.AddComponent<ScriptComponent>();
	REQUIRE(scripts.AddScript("Game::Mover", ScriptType::Native));
	scripts.PendingFieldValues["Game::Mover.Speed"] = "3";

	const auto renamed = Run(Rename(id, "Renamed"));
	REQUIRE_MESSAGE(Succeeded(renamed), Json::Stringify(renamed));
	REQUIRE(Succeeded(Run(k_Undo)));
	const auto* script = FindScript(Resolve(id), "Game::Mover");
	REQUIRE(script);
	CHECK(script->GetType() == ScriptType::Native);
	CHECK(Pending(Resolve(id), "Game::Mover.Speed") == "3");
	REQUIRE(Succeeded(Run(k_Redo)));
	REQUIRE(FindScript(Resolve(id), "Game::Mover"));
	CHECK(FindScript(Resolve(id), "Game::Mover")->GetType() == ScriptType::Native);
}

TEST_CASE_FIXTURE(NativeFixture, "Adding a C++ script needs the class in the loaded native library") {
	Entity entity = Detached->CreateEntity("Probe");
	const uint64_t id = Detached->GetEntityPersistentID(entity.GetHandle());
	REQUIRE_FALSE(ScriptSystem::GetNativeHost().HasClass("Game::Missing"));
	const auto result = Run(Add(id, "Game::Missing"));
	CHECK(Code(result) == "unsupported_operation");
	CHECK_FALSE(entity.HasComponent<ScriptComponent>());
}

TEST_CASE_FIXTURE(NativeFixture, "A native library load or unload between validation and commit is a conflict") {
	Entity entity = Detached->CreateEntity("Probe");
	const uint64_t id = Detached->GetEntityPersistentID(entity.GetHandle());
	const auto result = Run(Rename(id, "Changed"), [] { ScriptSystem::GetNativeHost().UnloadDLL(); });
	CHECK(Code(result) == "revision_conflict");
	CHECK(Resolve(id).GetName() == "Probe");
}

// Needs a built script library (scripts/ci/native_scripting_test.py provides the convenience fixture's DLL).
TEST_CASE_FIXTURE(NativeFixture, "Agent batches add and edit C++ scripts and refuse live native instances" * doctest::skip(std::getenv("FUNKE_NATIVE_TEST_DLL") == nullptr)) {
	auto& host = ScriptSystem::GetNativeHost();
	REQUIRE(host.LoadDLL(std::getenv("FUNKE_NATIVE_TEST_DLL")));
	struct Unload { NativeScriptHost& Host; ~Unload() { Host.UnloadDLL(); } } unload{host};
	Entity entity = Detached->CreateEntity("Player");
	const uint64_t id = Detached->GetEntityPersistentID(entity.GetHandle());

	const auto added = Run(Add(id, "Gameplay") + "," + Set(id, "Gameplay", "Updates", "40"));
	REQUIRE_MESSAGE(Succeeded(added), Json::Stringify(added));
	REQUIRE(FindScript(Resolve(id), "Gameplay"));
	CHECK(FindScript(Resolve(id), "Gameplay")->GetType() == ScriptType::Native);
	CHECK(Pending(Resolve(id), "Gameplay.Updates") == "40");
	CHECK(Code(Run(Set(id, "Gameplay", "Missing", "1"))) == "property_not_found");

	REQUIRE(Succeeded(Run(k_Undo)));
	CHECK_FALSE(FindScript(Resolve(id), "Gameplay"));
	REQUIRE(Succeeded(Run(k_Redo)));
	CHECK(Pending(Resolve(id), "Gameplay.Updates") == "40");

	// A live instance holds runtime state no snapshot restores: the subtree is refused until it is gone.
	Entity live = Resolve(id);
	if (!live.HasComponent<Transform2DComponent>()) live.AddComponent<Transform2DComponent>();
	NativeScript* instance = host.CreateInstance("Gameplay", live.GetHandle(), Detached.get());
	REQUIRE(instance);
	for (auto& script : live.GetComponent<ScriptComponent>().Scripts) if (script.GetClassName() == "Gameplay") script.SetNativePtr(instance);
	CHECK(Code(Run(Rename(id, "Blocked"))) == "unsupported_operation");
	CHECK(Resolve(id).GetName() == "Player");
	host.DestroyInstance(instance);
	// The pointer left in the script entry is stale now; it must not count as live.
	const auto renamed = Run(Rename(id, "Free"));
	CHECK_MESSAGE(Succeeded(renamed), Json::Stringify(renamed));
}

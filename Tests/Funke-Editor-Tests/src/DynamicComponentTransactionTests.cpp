#include <doctest/doctest.h>

#include "Bridge/EditorSceneEdit.hpp"
#include "Core/Application.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/StructFieldBytes.hpp"
#include "Undo/UndoStack.hpp"
#include "Utils/Process.hpp"

#include <string>

// EDT-036: C# IComponent structs (dynamic components) in editor transactions. The registrations mirror what
// Funke_Component_RegisterDynamic does with the managed "schema:" and "layout:" descriptions; a hot reload is
// emulated the way ScriptEngine carries component bytes into the new registration.
using namespace Funke;

namespace {
	constexpr const char* k_Probe = "type:Game.Probe";
	constexpr const char* k_Fields = R"([{"name":"Speed","type":"float","offset":0,"size":4},{"name":"Count","type":"int","offset":4,"size":4}])";
	constexpr const char* k_Swapped = R"([{"name":"Count","type":"int","offset":0,"size":4},{"name":"Speed","type":"float","offset":4,"size":4}])";
	constexpr const char* k_Layout = "size=8;Speed:System.Single@0+4;Count:System.Int32@4+4;";
	constexpr const char* k_SwappedLayout = "size=8;Count:System.Int32@0+4;Speed:System.Single@4+4;";

	struct DynamicFixture {
		struct HostApplication : Application {
			ApplicationConfig GetConfiguration() const override {
				auto config = ApplicationConfig::Headless();
				config.EnablePhysics2D = config.EnableAudio = config.EnableScripting = config.EnablePackageHost = false;
				config.JobSystemWorkerCount = 1;
				return config;
			}
			void ConfigureScenes() override {
				SceneManager::RegisterScene("Dynamic transaction host").WithoutDefaultCamera2D().SetAsStartupScene();
			}
		} App;
		std::shared_ptr<Scene> Detached;
		UndoStack History;

		DynamicFixture() {
			REQUIRE(App.BeginRun());
			Register(k_Probe, k_Fields, k_Layout);
			Detached = Scene::CreateDetachedScene("Dynamic transactions");
		}
		~DynamicFixture() {
			Detached.reset();
			SceneManager::GetComponentRegistry().UnregisterManagedDynamic();
			Application::SetIsPlaying(false);
			App.FinishRunCycle();
			Process::ResetCancellation();  // Shutdown cancels every later Process::Run in this test process
		}

		static ComponentRegistry& Registry() { return SceneManager::GetComponentRegistry(); }

		static void Register(const char* name, const char* fields, std::string_view layout) {
			auto& registry = Registry();
			const uint32_t id = registry.RegisterDynamic(name, name, "Native Components (C#)", ComponentCategory::Component, 8, 4);
			REQUIRE(id != 0);
			registry.SetDynamicProperties(id, BuildDynamicFieldProperties(id, 8, fields));
			registry.SetDynamicRestoreContract(id, DynamicRestoreContract(8, layout));
		}

		// Like an assembly swap: the storage is recreated and the old bytes are copied into the new registration.
		// A failed registration keeps the bytes for the next successful one, like PendingDynamicComponentValues.
		void HotReload(const char* fields, const char* layout, bool registrationSucceeds = true) {
			if (const auto* info = Registry().FindBySerializedName(k_Probe)) {
				m_Carried.clear();
				for (auto handle : Detached->GetRegistry().view<EntityMetaDataComponent>()) {
					Entity entity = Detached->GetEntity(handle);
					if (info->has(entity)) m_Carried.emplace_back(handle, info->serialize(entity));
				}
			}
			Registry().UnregisterManagedDynamic();
			if (!registrationSucceeds) return;
			Register(k_Probe, fields, layout);
			const auto* info = Registry().FindBySerializedName(k_Probe);
			for (auto& [handle, bytes] : m_Carried) {
				Entity entity = Detached->GetEntity(handle);
				info->add(entity);
				info->deserialize(entity, bytes);
			}
			m_Carried.clear();
		}
		std::vector<std::pair<EntityHandle, Json::Value>> m_Carried;

		Json::Value Run(const std::string& operations, const std::function<void()>& beforeApply = {}) {
			Json::Value request;
			std::string error;
			REQUIRE_MESSAGE(Json::TryParse("{\"operations\":[" + operations + "]}", request, &error), error);
			return EditorSceneEdit::Apply(*Detached, History, request, beforeApply);
		}

		std::string Field(Entity entity, const char* name) {
			const auto* info = Registry().FindBySerializedName(k_Probe);
			REQUIRE(info);
			REQUIRE(info->has(entity));
			for (const auto& property : info->properties) if (property.Name == name) return property.Get(entity).ToString();
			FAIL("field missing: " << name);
			return {};
		}
	};

	std::string Code(const Json::Value& result) {
		const auto* code = result.FindMember("code");
		return code ? code->AsStringOr() : std::string();
	}
	bool Succeeded(const Json::Value& result) { return result.FindMember("ok")->AsBoolOr(false); }
	std::string Ref(Entity entity) { return "{\"id\":\"" + std::to_string(entity.GetScene()->GetEntityPersistentID(entity.GetHandle())) + "\"}"; }
	std::string Set(Entity entity, const char* field, const char* value) {
		return "{\"op\":\"property.set\",\"entity\":" + Ref(entity) + ",\"component\":\"" + k_Probe + "\",\"property\":\"" + field + "\",\"value\":" + value + "}";
	}
	std::string Add(Entity entity, const char* component) {
		return "{\"op\":\"component.add\",\"entity\":" + Ref(entity) + ",\"component\":\"" + component + "\"}";
	}
	std::string Remove(Entity entity) { return "{\"op\":\"component.remove\",\"entity\":" + Ref(entity) + ",\"component\":\"" + k_Probe + "\"}"; }
	constexpr const char* k_Undo = R"({"op":"history.undo"})";
	constexpr const char* k_Redo = R"({"op":"history.redo"})";

	bool Listed(Entity entity) {
		return entity.HasComponent<ScriptComponent>() && entity.GetComponent<ScriptComponent>().HasScript(k_Probe);
	}
}

TEST_CASE("DynamicRestoreContract fingerprints the full layout and refuses unknown or unrestorable layouts") {
	const auto contract = DynamicRestoreContract(8, k_Layout);
	CHECK(contract.Version != 0);
	CHECK(contract.Version == DynamicRestoreContract(8, k_Layout).Version);
	CHECK(contract.Version != DynamicRestoreContract(8, k_SwappedLayout).Version);
	std::string error;
	CHECK(contract.Validate(Json::Value::MakeObject(), error) == false);
	auto payload = Json::Value::MakeObject();
	payload.AddMember("data", Json::Value("0000000000000000"));
	CHECK(contract.Validate(payload, error));
	*payload.FindMember("data") = Json::Value("00000000");
	CHECK_FALSE(contract.Validate(payload, error));
	CHECK(error.find("8-byte layout") != std::string::npos);

	const auto unknown = DynamicRestoreContract(8, "");
	CHECK(unknown.Version == 0);
	CHECK(unknown.Unsupported.find("unknown") != std::string::npos);
	CHECK(DynamicRestoreContract(12, k_Layout).Version == 0);
	const auto handle = DynamicRestoreContract(8, "unrestorable:Handle");
	CHECK(handle.Version == 0);
	CHECK(handle.Unsupported.find("'Handle'") != std::string::npos);
}

TEST_CASE_FIXTURE(DynamicFixture, "C# components keep identity and values through apply, undo, redo, remove and re-add") {
	Entity entity = Detached->CreateEntity("Probe");
	const auto added = Run(Add(entity, k_Probe) + "," + Set(entity, "Speed", "2.5") + "," + Set(entity, "Count", "7"));
	REQUIRE_MESSAGE(Succeeded(added), Json::Stringify(added));
	CHECK(Listed(entity));
	CHECK(Field(entity, "Speed") == "2.5");
	CHECK(Field(entity, "Count") == "7");
	const uint64_t id = Detached->GetEntityPersistentID(entity.GetHandle());
	const auto resolve = [&] { EntityHandle handle = entt::null; REQUIRE(Detached->TryResolveEntityRef(id, handle)); return Detached->GetEntity(handle); };

	REQUIRE(Succeeded(Run(k_Undo)));
	CHECK_FALSE(Registry().FindBySerializedName(k_Probe)->has(resolve()));
	CHECK_FALSE(Listed(resolve()));
	REQUIRE(Succeeded(Run(k_Redo)));
	CHECK(Listed(resolve()));
	CHECK(Field(resolve(), "Speed") == "2.5");
	CHECK(Field(resolve(), "Count") == "7");

	const auto removed = Run(Remove(resolve()));
	REQUIRE_MESSAGE(Succeeded(removed), Json::Stringify(removed));
	CHECK_FALSE(Registry().FindBySerializedName(k_Probe)->has(resolve()));
	CHECK_FALSE(Listed(resolve()));
	REQUIRE(Succeeded(Run(k_Undo)));
	CHECK(Field(resolve(), "Speed") == "2.5");
	CHECK(Field(resolve(), "Count") == "7");
	REQUIRE(Succeeded(Run(k_Redo)));
	CHECK_FALSE(Listed(resolve()));

	// Re-adding starts from the struct's defaults; undo returns to the removed state.
	REQUIRE(Succeeded(Run(Add(resolve(), k_Probe))));
	CHECK(Field(resolve(), "Speed") == "0");
	REQUIRE(Succeeded(Run(k_Undo)));
	CHECK_FALSE(Listed(resolve()));
}

TEST_CASE_FIXTURE(DynamicFixture, "A layout change after recording is a schema conflict instead of a restore into the wrong layout") {
	Entity entity = Detached->CreateEntity("Probe");
	const uint64_t id = Detached->GetEntityPersistentID(entity.GetHandle());
	REQUIRE(Succeeded(Run(Add(entity, k_Probe) + "," + Set(entity, "Speed", "2.5"))));
	REQUIRE(Succeeded(Run(Set(entity, "Speed", "4"))));

	SUBCASE("Fields reordered and retyped") {
		HotReload(k_Swapped, k_SwappedLayout);
		const auto refused = Run(k_Undo);
		CHECK(Code(refused) == "schema_conflict");
		CHECK(Json::Stringify(refused).find("changed its field layout") != std::string::npos);
		CHECK_FALSE(History.NeedsRecovery());
	}
	SUBCASE("Registration failed") {
		HotReload(k_Fields, k_Layout, false);
		const auto refused = Run(k_Undo);
		CHECK(Code(refused) == "schema_conflict");
		CHECK(Json::Stringify(refused).find("no longer registered") != std::string::npos);
	}
	CHECK(History.CanUndo());
	CHECK_FALSE(History.CanRedo());

	// The recorded layout again: the refused step restores the recorded bytes.
	HotReload(k_Fields, k_Layout);
	CHECK(Field(entity, "Speed") == "4");
	REQUIRE(Succeeded(Run(k_Undo)));
	EntityHandle handle = entt::null;
	REQUIRE(Detached->TryResolveEntityRef(id, handle));
	CHECK(Field(Detached->GetEntity(handle), "Speed") == "2.5");
}

TEST_CASE_FIXTURE(DynamicFixture, "A hot reload between validation and commit aborts the batch before any change") {
	Entity entity = Detached->CreateEntity("Probe");
	const auto revision = Detached->GetRevision();
	const auto result = Run(Add(entity, k_Probe) + "," + Set(entity, "Speed", "2.5"), [&] { HotReload(k_Fields, k_Layout); });
	CHECK(Code(result) == "revision_conflict");
	CHECK_FALSE(Registry().FindBySerializedName(k_Probe)->has(entity));
	CHECK_FALSE(Listed(entity));
	CHECK(Detached->GetRevision() == revision);
	CHECK_FALSE(History.CanUndo());
}

TEST_CASE_FIXTURE(DynamicFixture, "C# components with unrestorable fields stay refused") {
	Register("type:Game.Handle", R"([])", "unrestorable:Handle");
	Entity plain = Detached->CreateEntity("Plain");
	const auto added = Run(Add(plain, "type:Game.Handle"));
	CHECK(Code(added) == "unsupported_operation");
	CHECK(Json::Stringify(added).find("pointer-sized handle") != std::string::npos);

	Entity holder = Detached->CreateEntity("Holder");
	const auto* info = Registry().FindBySerializedName("type:Game.Handle");
	REQUIRE(info);
	info->add(holder);
	holder.AddComponent<ScriptComponent>().AddScript("type:Game.Handle", ScriptType::Managed);
	const auto renamed = Run("{\"op\":\"entity.rename\",\"entity\":" + Ref(holder) + ",\"name\":\"Renamed\"}");
	CHECK(Code(renamed) == "unsupported_operation");
	CHECK(holder.GetName() == "Holder");
	CHECK_FALSE(History.CanUndo());
}

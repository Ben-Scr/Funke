#include <doctest/doctest.h>

#include "Bridge/EditorSceneEdit.hpp"
#include "Core/Application.hpp"
#include "Core/PackageHost.hpp"
#include "Packages/StaticPackages.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "TransactionReference.hpp"
#include "Undo/UndoStack.hpp"
#include "Utils/Process.hpp"

#include <string>

// EDT-035: the restore contract for package components, exercised with the reference package in
// Tests/Fixtures/TransactionReferencePackage, loaded and unloaded through PackageHost as a static package.
extern "C" int FunkePackage_OnLoad();
extern "C" void FunkePackage_OnUnload();

using namespace Funke;
using namespace Funke::TransactionReference;

namespace {
	struct PackageFixture {
		struct HostApplication : Application {
			ApplicationConfig GetConfiguration() const override {
				auto config = ApplicationConfig::Headless();
				config.EnablePhysics2D = config.EnableAudio = config.EnableScripting = config.EnablePackageHost = false;
				config.JobSystemWorkerCount = 1;
				return config;
			}
			void ConfigureScenes() override {
				SceneManager::RegisterScene("Restore contract host").WithoutDefaultCamera2D().SetAsStartupScene();
			}
		} App;

		PackageFixture() {
			static const bool registered = [] {
				StaticPackages::Register({ "Funke.TransactionReference", "1.0.0", nullptr, &FunkePackage_OnLoad, &FunkePackage_OnUnload });
				return true;
			}();
			(void)registered;
			Testing::ContractVersion = 1;
			Testing::FailRestores = 0;
			Testing::Restored = 0;
			Channels::Reset();
			for (const char* channel : { "alpha", "beta", "gamma" }) Channels::Create(channel);
			REQUIRE(App.BeginRun());
			PackageHost::LoadAll();
			REQUIRE(PackageHost::IsPackageLoaded("Funke.TransactionReference"));
		}
		~PackageFixture() {
			PackageHost::UnloadAll();
			Testing::ContractVersion = 1;
			Testing::FailRestores = 0;
			Application::SetIsPlaying(false);
			App.FinishRunCycle();
			Process::ResetCancellation();  // Shutdown cancels every later Process::Run in this test process
		}

		static void Reload(uint32_t contractVersion) {
			PackageHost::UnloadAll();
			Testing::ContractVersion = contractVersion;
			PackageHost::LoadAll();
		}
	};

	Json::Value Run(Scene& scene, UndoStack& history, const std::string& operations) {
		Json::Value request;
		std::string error;
		REQUIRE_MESSAGE(Json::TryParse("{\"operations\":[" + operations + "]}", request, &error), error);
		return EditorSceneEdit::Apply(scene, history, request);
	}

	std::string Code(const Json::Value& result) {
		const auto* code = result.FindMember("code");
		return code ? code->AsStringOr() : std::string();
	}

	bool Succeeded(const Json::Value& result) { return result.FindMember("ok")->AsBoolOr(false); }

	std::string Set(uint64_t id, const char* component, const char* property, const std::string& value) {
		return "{\"op\":\"property.set\",\"entity\":{\"id\":\"" + std::to_string(id) + "\"},\"component\":\"" + component
			+ "\",\"property\":\"" + property + "\",\"value\":" + value + "}";
	}

	constexpr const char* k_Undo = R"({"op":"history.undo"})";
	constexpr const char* k_Redo = R"({"op":"history.redo"})";

	Entity Resolve(Scene& scene, uint64_t id) {
		EntityHandle handle = entt::null;
		REQUIRE(scene.TryResolveEntityRef(id, handle));
		return scene.GetEntity(handle);
	}

	// The beacon as the scene holds it; the handle must name the restored channel (OnRestored ran).
	void RequireBeacon(Scene& scene, uint64_t id, float strength, const char* channel) {
		Entity entity = Resolve(scene, id);
		REQUIRE(entity.HasComponent<BeaconComponent>());
		const auto& beacon = entity.GetComponent<BeaconComponent>();
		CHECK(beacon.Strength == doctest::Approx(strength));
		CHECK(beacon.Channel == channel);
		CHECK(Channels::NameOf(beacon.ChannelHandle) == channel);
		CHECK(entity.GetName() == "Beacon");
	}

	// A beacon with Strength 3 on channel beta, recorded as one batch.
	uint64_t CreateBeacon(Scene& scene, UndoStack& history) {
		const uint64_t id = scene.GetEntityPersistentID(scene.CreateEntity("Beacon").GetHandle());
		const auto added = Run(scene, history, "{\"op\":\"component.add\",\"entity\":{\"id\":\"" + std::to_string(id)
			+ "\"},\"component\":\"ReferenceBeacon\"}," + Set(id, "ReferenceBeacon", "Strength", "3") + ","
			+ Set(id, "ReferenceBeacon", "Channel", "\"beta\""));
		REQUIRE_MESSAGE(Succeeded(added), Json::Stringify(added));
		RequireBeacon(scene, id, 3.0f, "beta");
		return id;
	}
}

TEST_CASE_FIXTURE(PackageFixture, "A package component with a restore contract keeps its identity through apply, undo and redo") {
	const auto* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("ReferenceBeacon");
	REQUIRE(info);
	CHECK(info->ownerId != 0);
	CHECK(info->restoreContract.Version == 1);

	auto scene = Scene::CreateDetachedScene("Restore contract");
	UndoStack history;
	const uint64_t id = CreateBeacon(*scene, history);

	REQUIRE(Succeeded(Run(*scene, history, k_Undo)));
	CHECK_FALSE(Resolve(*scene, id).HasComponent<BeaconComponent>());
	CHECK(Resolve(*scene, id).GetName() == "Beacon");
	const int restoredBefore = Testing::Restored;
	REQUIRE(Succeeded(Run(*scene, history, k_Redo)));
	RequireBeacon(*scene, id, 3.0f, "beta");
	CHECK(Testing::Restored > restoredBefore);

	const auto changed = Run(*scene, history, Set(id, "ReferenceBeacon", "Strength", "5") + "," + Set(id, "ReferenceBeacon", "Channel", "\"gamma\""));
	REQUIRE_MESSAGE(Succeeded(changed), Json::Stringify(changed));
	RequireBeacon(*scene, id, 5.0f, "gamma");
	REQUIRE(Succeeded(Run(*scene, history, k_Undo)));
	RequireBeacon(*scene, id, 3.0f, "beta");
	REQUIRE(Succeeded(Run(*scene, history, k_Redo)));
	RequireBeacon(*scene, id, 5.0f, "gamma");
}

TEST_CASE_FIXTURE(PackageFixture, "Package components without a restore contract stay refused before any change") {
	auto scene = Scene::CreateDetachedScene("Uncontracted");
	Entity plain = scene->CreateEntity("Plain");
	Entity holder = scene->CreateEntity("Holder");
	holder.AddComponent<UncontractedBeaconComponent>();
	Entity parent = scene->CreateEntity("Parent");
	holder.SetParent(parent);
	const auto plainId = scene->GetEntityPersistentID(plain.GetHandle());
	const auto parentId = scene->GetEntityPersistentID(parent.GetHandle());
	const auto revision = scene->GetRevision();
	UndoStack history;

	const auto added = Run(*scene, history, "{\"op\":\"component.add\",\"entity\":{\"id\":\"" + std::to_string(plainId) + "\"},\"component\":\"UncontractedBeacon\"}");
	CHECK(Code(added) == "unsupported_operation");
	CHECK(Json::Stringify(added).find("restore contract") != std::string::npos);
	const auto renamed = Run(*scene, history, "{\"op\":\"entity.rename\",\"entity\":{\"id\":\"" + std::to_string(parentId) + "\"},\"name\":\"Renamed\"}");
	CHECK(Code(renamed) == "unsupported_operation");
	CHECK(Json::Stringify(renamed).find("affected subtree") != std::string::npos);
	CHECK(scene->GetRevision() == revision);
	CHECK(parent.GetName() == "Parent");
	CHECK_FALSE(plain.HasComponent<UncontractedBeaconComponent>());
	CHECK_FALSE(history.CanUndo());
}

TEST_CASE_FIXTURE(PackageFixture, "Undo refuses an unloaded package and a changed restore contract without touching the scene") {
	auto scene = Scene::CreateDetachedScene("Package lifecycle");
	UndoStack history;
	const uint64_t id = CreateBeacon(*scene, history);
	REQUIRE(Succeeded(Run(*scene, history, Set(id, "ReferenceBeacon", "Strength", "5"))));

	SUBCASE("Unloaded package") {
		PackageHost::UnloadAll();
		const auto refused = Run(*scene, history, k_Undo);
		CHECK(Code(refused) == "package_unloaded");
		CHECK_FALSE(refused.FindMember("recoveryRequired")->AsBoolOr(true));
		CHECK(Json::Stringify(refused).find("Funke.TransactionReference 1.0.0") != std::string::npos);
		Testing::ContractVersion = 1;
		PackageHost::LoadAll();
	}
	SUBCASE("Changed contract version") {
		Reload(2);
		const auto refused = Run(*scene, history, k_Undo);
		CHECK(Code(refused) == "package_version_mismatch");
		CHECK(Json::Stringify(refused).find("contract 1") != std::string::npos);
		CHECK_FALSE(history.NeedsRecovery());
		Reload(1);
	}
	CHECK(Resolve(*scene, id).GetComponent<BeaconComponent>().Strength == doctest::Approx(5.0f));
	CHECK(history.CanUndo());
	CHECK_FALSE(history.CanRedo());

	// The same package contract again: the refused step applies.
	REQUIRE(Succeeded(Run(*scene, history, k_Undo)));
	RequireBeacon(*scene, id, 3.0f, "beta");
	REQUIRE(Succeeded(Run(*scene, history, k_Redo)));
	RequireBeacon(*scene, id, 5.0f, "beta");
}

TEST_CASE_FIXTURE(PackageFixture, "A throwing restore rolls back, and a failed rollback requires explicit recovery") {
	auto scene = Scene::CreateDetachedScene("Restore failure");
	UndoStack history;
	const uint64_t id = CreateBeacon(*scene, history);
	REQUIRE(Succeeded(Run(*scene, history, Set(id, "ReferenceBeacon", "Strength", "5"))));
	scene->ClearDirty();

	Testing::FailRestores = 1;
	const auto failed = Run(*scene, history, k_Undo);
	CHECK(Code(failed) == "restore_failed");
	CHECK_FALSE(failed.FindMember("recoveryRequired")->AsBoolOr(true));
	CHECK(Testing::FailRestores == 0);
	RequireBeacon(*scene, id, 5.0f, "beta");
	CHECK_FALSE(scene->IsDirty());
	CHECK(history.CanUndo());
	REQUIRE(Succeeded(Run(*scene, history, k_Undo)));
	RequireBeacon(*scene, id, 3.0f, "beta");

	// Both the redo and its rollback throw: the scene stays quarantined until history.recover succeeds.
	Testing::FailRestores = 2;
	const auto quarantined = Run(*scene, history, k_Redo);
	CHECK(Code(quarantined) == "recovery_required");
	CHECK(quarantined.FindMember("recoveryRequired")->AsBoolOr(false));
	CHECK(quarantined.FindMember("recovery"));
	CHECK(history.NeedsRecovery());
	CHECK(Code(Run(*scene, history, Set(id, "ReferenceBeacon", "Strength", "7"))) == "recovery_required");
	CHECK(Code(Run(*scene, history, R"({"op":"history.recover"})")) == "");
	CHECK_FALSE(history.NeedsRecovery());
	RequireBeacon(*scene, id, 3.0f, "beta");
	CHECK_FALSE(history.CanRedo());
	REQUIRE(Succeeded(Run(*scene, history, Set(id, "ReferenceBeacon", "Strength", "7"))));
	RequireBeacon(*scene, id, 7.0f, "beta");
}

TEST_CASE_FIXTURE(PackageFixture, "A snapshot naming a removed external resource is refused before the scene changes") {
	auto scene = Scene::CreateDetachedScene("External resource");
	UndoStack history;
	const uint64_t id = CreateBeacon(*scene, history);
	REQUIRE(Succeeded(Run(*scene, history, Set(id, "ReferenceBeacon", "Channel", "\"gamma\""))));

	Channels::Remove("beta");
	const auto refused = Run(*scene, history, k_Undo);
	CHECK(Code(refused) == "restore_rejected");
	CHECK(Json::Stringify(refused).find("channel 'beta' no longer exists") != std::string::npos);
	RequireBeacon(*scene, id, 3.0f, "gamma");

	// The current state could not be restored either, so a new batch on it is refused up front.
	Channels::Remove("gamma");
	const auto revision = scene->GetRevision();
	const auto preflight = Run(*scene, history, "{\"op\":\"entity.rename\",\"entity\":{\"id\":\"" + std::to_string(id) + "\"},\"name\":\"Renamed\"}");
	CHECK(Code(preflight) == "restore_rejected");
	CHECK(scene->GetRevision() == revision);
	CHECK(Resolve(*scene, id).GetName() == "Beacon");

	Channels::Create("beta");
	Channels::Create("gamma");
	REQUIRE(Succeeded(Run(*scene, history, k_Undo)));
	RequireBeacon(*scene, id, 3.0f, "beta");
}

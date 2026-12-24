#include <doctest/doctest.h>

#include "Core/EngineModules.hpp"
#include "DevTools/DevConsole.hpp"
#include "Scripting/ScriptLanguageHost.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	// A second language next to the built-in ones: records what the script core routes to it.
	class RecordingHost final : public ScriptLanguageHost {
	public:
		ScriptType GetScriptType() const override { return ScriptType::Unknown; }
		std::optional<EngineModule> GetModule() const override { return EngineModule::Bolt; }

		void BroadcastApplicationEvent(ScriptHostEvent event, Scene*, const ScriptHostEventData& data) override {
			Events.push_back(event);
			LastText = data.Text;
		}
		void EnsureEditorProject(const std::filesystem::path&) override { ++EditorProjects; }

		bool IsSystemAsset(const std::string& identity, bool global) override { return identity == "rec:System" && !global; }
		uint32_t CreateSystem(const std::string&, Scene*, bool) override { return k_Handle; }
		bool OwnsSystemHandle(uint32_t handle) const override { return handle == k_Handle; }
		void InvokeSystem(uint32_t, ScriptHostEvent event, Scene*, const ScriptHostEventData&) override { SystemEvents.push_back(event); }
		void ReleaseSystem(uint32_t) override { ++Released; }

		bool OwnsTypeName(std::string_view typeName) const override { return typeName.starts_with("rec:"); }
		bool HasDataAssetClass(const std::string& typeName) override { return typeName == "rec:Item"; }
		bool CreateDataAsset(const std::string&, uint64_t guid) override { Assets.push_back(guid); return true; }
		bool HasDataAsset(uint64_t guid) override { return std::find(Assets.begin(), Assets.end(), guid) != Assets.end(); }
		void DestroyDataAsset(uint64_t guid) override { std::erase(Assets, guid); }
		std::string GetDataAssetFields(uint64_t) override { return "[\"recorded\"]"; }
		std::string AppendDataAssetTypes(const std::string& types) override { return types + "+rec"; }
		int DrawEditorWindow(std::string_view typeName) override { LastText = std::string(typeName); return 7; }

		DevCommandResult ExecuteDevCommand(const std::string& name, const std::vector<std::string>&) override {
			if (name != "rec.ping") return { DevCommandResult::Status::NotFound, {} };
			return DevCommandResult::Ok("pong");
		}
		bool QueueChangedScripts(bool force) override { return force; }
		std::string RebuildErrors() override { return "rec: broken"; }

		static constexpr uint32_t k_Handle = ScriptHosts::k_HostSystemHandleBit | 0x00ABCDEFu;
		std::vector<ScriptHostEvent> Events, SystemEvents;
		std::vector<uint64_t> Assets;
		std::string LastText;
		int EditorProjects = 0;
		int Released = 0;
	};

	struct ScopedHost {
		RecordingHost Host;
		ScopedHost() { ScriptHosts::Register(Host); }
		~ScopedHost() { ScriptHosts::Unregister(Host); }
	};
}

TEST_CASE("ScriptHosts: C#, native C++ and Bolt register themselves and claim only their own script types") {
	ScriptLanguageHost* managed = ScriptHosts::Find(ScriptType::Managed);
	ScriptLanguageHost* native = ScriptHosts::Find(ScriptType::Native);
	// Funke-Module-Tests runs this file in builds without C# or Bolt too.
	REQUIRE((managed != nullptr) == EngineModules::IsCompiled(EngineModule::CSharp));
	REQUIRE(native);
	// Native C++ scripts need no script language module.
	CHECK_FALSE(native->GetModule().has_value());
	CHECK(native->AdoptsUnknownScripts());
	if (managed) {
		CHECK(managed->GetModule() == EngineModule::CSharp);
		// A script of unknown language is offered to C# first.
		CHECK(managed->AdoptsUnknownScripts());
		const auto hosts = ScriptHosts::All();
		CHECK(std::find(hosts.begin(), hosts.end(), managed) < std::find(hosts.begin(), hosts.end(), native));
	}
	CHECK(ScriptHosts::Find(ScriptType::Unknown) == nullptr);
	CHECK(RunsOnLanguageHost(ScriptType::Bolt));
	CHECK_FALSE(RunsOnLanguageHost(ScriptType::Managed));
	CHECK_FALSE(RunsOnLanguageHost(ScriptType::Native));
	CHECK_FALSE(RunsOnLanguageHost(ScriptType::Unknown));

	ScriptLanguageHost* bolt = ScriptHosts::Find(ScriptType::Bolt);
	REQUIRE((bolt != nullptr) == EngineModules::IsCompiled(EngineModule::Bolt));
	if (bolt) {
		CHECK(bolt->GetModule() == EngineModule::Bolt);
		CHECK(bolt->OwnsTypeName("bolt:Inventory"));
		CHECK_FALSE(bolt->OwnsTypeName("Inventory"));
		// Only handles the host created; the bit alone does not make a handle Bolt's.
		CHECK_FALSE(bolt->OwnsSystemHandle(ScriptHosts::k_HostSystemHandleBit | 0x00ABCDEFu));
		const auto all = ScriptHosts::All();
		CHECK(std::find(all.begin(), all.end(), bolt) != all.end());
	}
	CHECK(ScriptHosts::IsSystemHandle(ScriptHosts::k_HostSystemHandleBit | 5u));
	CHECK_FALSE(ScriptHosts::IsSystemHandle(5u));
}

TEST_CASE("ScriptHosts: calls reach every host or the one that owns the handle, asset or type name") {
	const size_t before = ScriptHosts::All().size();
	{
		ScopedHost scoped;
		RecordingHost& host = scoped.Host;
		CHECK(ScriptHosts::All().size() == before + 1);
		ScriptHosts::Register(host);
		CHECK(ScriptHosts::All().size() == before + 1);
		CHECK(ScriptHosts::Find(ScriptType::Unknown) == &host);

		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::WindowResize, nullptr, { 3, "resized" });
		REQUIRE(host.Events.size() == 1);
		CHECK(host.Events.front() == ScriptHostEvent::WindowResize);
		CHECK(host.LastText == "resized");

		// No host writes tooling files for a project that leaves its module out.
		const std::filesystem::path projectRoot = std::filesystem::temp_directory_path()
			/ ("FunkeScriptHosts_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		std::filesystem::create_directories(projectRoot);
		int asked = 0;
		ScriptHosts::EnsureEditorProjects(projectRoot, [&](EngineModule) { ++asked; return false; });
		CHECK(host.EditorProjects == 0);
		CHECK(asked >= 1);
		CHECK(std::filesystem::is_empty(projectRoot));
		ScriptHosts::EnsureEditorProjects(projectRoot, [](EngineModule) { return true; });
		CHECK(host.EditorProjects == 1);
		CHECK(std::filesystem::exists(projectRoot / "bolt.proj") == EngineModules::IsCompiled(EngineModule::Bolt));
		std::error_code cleanupError;
		std::filesystem::remove_all(projectRoot, cleanupError);

		CHECK(ScriptHosts::IsSystemAsset("rec:System", false));
		CHECK_FALSE(ScriptHosts::IsSystemAsset("rec:System", true));
		CHECK_FALSE(ScriptHosts::IsSystemAsset("rec:Other", false));
		const uint32_t handle = ScriptHosts::CreateSystem("rec:System", nullptr, false);
		CHECK(handle == RecordingHost::k_Handle);
		CHECK(ScriptHosts::CreateSystem("rec:Other", nullptr, false) == 0);
		ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Start);
		ScriptHosts::InvokeSystem(handle & ~ScriptHosts::k_HostSystemHandleBit, ScriptHostEvent::Update);
		CHECK(host.SystemEvents == std::vector<ScriptHostEvent>{ ScriptHostEvent::Start });
		ScriptHosts::ReleaseSystem(handle);
		CHECK(host.Released == 1);

		CHECK(ScriptHosts::OwnsTypeName("rec:Item"));
		CHECK_FALSE(ScriptHosts::OwnsTypeName("unowned:Item"));
		CHECK(ScriptHosts::HasDataAssetClass("rec:Item"));
		CHECK_FALSE(ScriptHosts::HasDataAssetClass("rec:Missing"));
		CHECK_FALSE(ScriptHosts::HasDataAsset(42));
		CHECK(ScriptHosts::CreateDataAsset("rec:Item", 42));
		CHECK_FALSE(ScriptHosts::CreateDataAsset("unowned:Item", 43));
		CHECK(ScriptHosts::HasDataAsset(42));
		CHECK(ScriptHosts::GetDataAssetFields(42) == "[\"recorded\"]");
		CHECK(ScriptHosts::GetDataAssetFields(43) == "[]");
		ScriptHosts::DestroyDataAsset(42);
		CHECK_FALSE(ScriptHosts::HasDataAsset(42));
		CHECK(ScriptHosts::AppendDataAssetTypes("[]").ends_with("+rec"));
		CHECK(ScriptHosts::DrawEditorWindow("rec:Window") == 7);
		CHECK(host.LastText == "rec:Window");
		CHECK(ScriptHosts::DrawEditorWindow("unowned:Window") == 0);

		CHECK(ScriptHosts::ExecuteDevCommand("rec.ping", {}).Output == "pong");
		CHECK(ScriptHosts::ExecuteDevCommand("rec.unknown-command", {}).Result == DevCommandResult::Status::NotFound);
		CHECK(ScriptHosts::QueueChangedScripts(true));
		CHECK(ScriptHosts::RebuildErrors().find("rec: broken") != std::string::npos);
	}
	CHECK(ScriptHosts::All().size() == before);
	CHECK(ScriptHosts::Find(ScriptType::Unknown) == nullptr);
	CHECK_FALSE(ScriptHosts::OwnsTypeName("rec:Item"));
	CHECK(ScriptHosts::ExecuteDevCommand("rec.ping", {}).Result == DevCommandResult::Status::NotFound);
}

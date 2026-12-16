#include "pch.hpp"
#include "Scripting/ScriptLanguageHost.hpp"

#include "DevTools/DevConsole.hpp"
#include "Core/Application.hpp"
#include "Scripting/ScriptInstance.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptSystemInternal.hpp"

#include <array>
#include <mutex>

namespace Funke {

	DevCommandResult ScriptLanguageHost::ExecuteDevCommand(const std::string&, const std::vector<std::string>&) {
		return { DevCommandResult::Status::NotFound, {} };
	}

	void ScriptLanguageHost::TeardownScene(Scene& scene) {
		ScriptSystem::DispatchSceneTeardown(*this, scene);
	}

	void ScriptLanguageHost::SetInstanceEnabled(Scene&, EntityHandle entity, ScriptComponent&, ScriptInstance& instance,
		bool enabled, bool createMissing) {
		if (enabled && !createMissing && Application::IsEditor() && !Application::GetIsPlaying()) return;
		Dispatch(instance, entity, enabled ? ScriptHostEvent::Enable : ScriptHostEvent::Disable, {});
	}

	std::function<void(Scene&, EntityHandle)> ScriptLanguageHost::PrepareRemoval(const ScriptInstance& instance) {
		// The instance is gone by then; the host identifies its script by class name.
		return [this, className = instance.GetClassName(), type = instance.GetType()](Scene& scene, EntityHandle entity) {
			ScriptSystemInternal::ScriptSceneScope sceneScope(scene);
			ScriptInstance removed(className, type);
			Dispatch(removed, entity, ScriptHostEvent::Destroy, {});
		};
	}

	void ScriptLanguageHost::CreateInstancesNow(Scene& scene, std::span<const EntityHandle> entities) {
		ScriptSystem::DispatchSubtreeEnable(*this, scene, entities);
	}

	namespace {
		constexpr size_t k_ScriptTypeCount = static_cast<size_t>(ScriptType::Bolt) + 1;

		struct Registry {
			std::vector<ScriptLanguageHost*> Hosts;
			// Per-instance dispatch looks its host up by script type every frame.
			std::array<ScriptLanguageHost*, k_ScriptTypeCount> ByType{};
		};

		Registry& Storage() {
			static Registry registry;
			return registry;
		}

		// Built-in hosts register on first use: project loading and scene deserialization reach them before ScriptEngine::Init.
		Registry& GetRegistry() {
			static std::once_flag builtIn;
			std::call_once(builtIn, [] { ScriptHosts::RegisterBuiltIn(); });
			return Storage();
		}

		ScriptLanguageHost* FindSystemOwner(uint32_t handle) {
			if (!ScriptHosts::IsSystemHandle(handle)) return nullptr;
			for (ScriptLanguageHost* host : GetRegistry().Hosts) {
				if (host->OwnsSystemHandle(handle)) return host;
			}
			return nullptr;
		}

		ScriptLanguageHost* FindTypeOwner(std::string_view typeName) {
			for (ScriptLanguageHost* host : GetRegistry().Hosts) {
				if (host->OwnsTypeName(typeName)) return host;
			}
			return nullptr;
		}

		ScriptLanguageHost* FindDataAssetOwner(uint64_t guid) {
			for (ScriptLanguageHost* host : GetRegistry().Hosts) {
				if (host->HasDataAsset(guid)) return host;
			}
			return nullptr;
		}
	}

	void ScriptHosts::Register(ScriptLanguageHost& host) {
		// Storage, not GetRegistry: RegisterBuiltIn calls this from inside the once-only initialization.
		Registry& registry = Storage();
		if (std::find(registry.Hosts.begin(), registry.Hosts.end(), &host) != registry.Hosts.end()) return;
		registry.Hosts.push_back(&host);
		const size_t type = static_cast<size_t>(host.GetScriptType());
		if (type < registry.ByType.size()) registry.ByType[type] = &host;
	}

	void ScriptHosts::Unregister(ScriptLanguageHost& host) {
		Registry& registry = GetRegistry();
		std::erase(registry.Hosts, &host);
		for (ScriptLanguageHost*& entry : registry.ByType) {
			if (entry != &host) continue;
			entry = nullptr;
			// Another host of the same script type takes over again.
			for (ScriptLanguageHost* other : registry.Hosts) {
				if (other->GetScriptType() == host.GetScriptType()) entry = other;
			}
		}
	}

	std::span<ScriptLanguageHost* const> ScriptHosts::All() {
		return GetRegistry().Hosts;
	}

	ScriptLanguageHost* ScriptHosts::Find(ScriptType type) {
		const size_t index = static_cast<size_t>(type);
		const Registry& registry = GetRegistry();
		return index < registry.ByType.size() ? registry.ByType[index] : nullptr;
	}

	void ScriptHosts::Shutdown() {
		for (ScriptLanguageHost* host : All()) host->Shutdown();
	}

	void ScriptHosts::EnsureEditorProjects(const std::filesystem::path& projectRoot, const std::function<bool(EngineModule)>& isEnabled) {
		for (ScriptLanguageHost* host : All()) {
			const std::optional<EngineModule> module = host->GetModule();
			if (!module || isEnabled(*module)) host->EnsureEditorProject(projectRoot);
		}
	}

	void ScriptHosts::Dispatch(ScriptInstance& instance, EntityHandle entity, Event event, const Contact& contact) {
		// Called per script instance per frame: resolve the registry once instead of on every call.
		static const Registry& registry = GetRegistry();
		const size_t type = static_cast<size_t>(instance.GetType());
		if (type < registry.ByType.size() && registry.ByType[type]) registry.ByType[type]->Dispatch(instance, entity, event, contact);
	}

	void ScriptHosts::BroadcastApplicationEvent(Event event, Scene* source, const EventData& data) {
		for (ScriptLanguageHost* host : All()) host->BroadcastApplicationEvent(event, source, data);
	}

	void ScriptHosts::PumpCoroutines(bool fixed, float deltaTime) {
		for (ScriptLanguageHost* host : All()) host->PumpCoroutines(fixed, deltaTime);
	}

	bool ScriptHosts::ResetRegisteredPlayState() {
		bool reset = true;
		for (ScriptLanguageHost* host : All()) reset = host->ResetRegisteredPlayState() && reset;
		return reset;
	}

	void ScriptHosts::RegisterNativeStructs() {
		for (ScriptLanguageHost* host : All()) host->RegisterNativeStructs();
	}

	void ScriptHosts::UpdateManagedComponents(const char* schema, ScriptManagedFieldAccess access, const std::filesystem::path& projectRoot) {
		for (ScriptLanguageHost* host : All()) host->UpdateManagedComponents(schema, access, projectRoot);
	}

	bool ScriptHosts::IsSystemAsset(const std::string& identity, bool global) {
		for (ScriptLanguageHost* host : All()) {
			if (host->IsSystemAsset(identity, global)) return true;
		}
		return false;
	}

	uint32_t ScriptHosts::CreateSystem(const std::string& identity, Scene* owner, bool global) {
		for (ScriptLanguageHost* host : All()) {
			if (host->IsSystemAsset(identity, global)) return host->CreateSystem(identity, owner, global);
		}
		return 0;
	}

	void ScriptHosts::InvokeSystem(uint32_t handle, Event event, Scene* source, const EventData& data) {
		if (ScriptLanguageHost* host = FindSystemOwner(handle)) host->InvokeSystem(handle, event, source, data);
	}

	void ScriptHosts::ReleaseSystem(uint32_t handle) {
		if (ScriptLanguageHost* host = FindSystemOwner(handle)) host->ReleaseSystem(handle);
	}

	void ScriptHosts::BroadcastSystems(Event event) {
		for (ScriptLanguageHost* host : All()) host->BroadcastSystems(event);
	}

	const char* ScriptHosts::SystemFields(uint32_t handle) {
		ScriptLanguageHost* host = FindSystemOwner(handle);
		return host ? host->SystemFields(handle) : "[]";
	}

	void ScriptHosts::SetSystemField(uint32_t handle, const char* name, const char* value) {
		if (ScriptLanguageHost* host = FindSystemOwner(handle)) host->SetSystemField(handle, name, value);
	}

	bool ScriptHosts::OwnsTypeName(std::string_view typeName) {
		return FindTypeOwner(typeName) != nullptr;
	}

	bool ScriptHosts::HasDataAssetClass(const std::string& typeName) {
		ScriptLanguageHost* host = FindTypeOwner(typeName);
		return host && host->HasDataAssetClass(typeName);
	}

	bool ScriptHosts::CreateDataAsset(const std::string& typeName, uint64_t guid) {
		ScriptLanguageHost* host = FindTypeOwner(typeName);
		return host && host->CreateDataAsset(typeName, guid);
	}

	bool ScriptHosts::HasDataAsset(uint64_t guid) {
		return FindDataAssetOwner(guid) != nullptr;
	}

	void ScriptHosts::DestroyDataAsset(uint64_t guid) {
		if (ScriptLanguageHost* host = FindDataAssetOwner(guid)) host->DestroyDataAsset(guid);
	}

	std::string ScriptHosts::GetDataAssetFields(uint64_t guid) {
		ScriptLanguageHost* host = FindDataAssetOwner(guid);
		return host ? host->GetDataAssetFields(guid) : std::string("[]");
	}

	void ScriptHosts::SetDataAssetField(uint64_t guid, const char* key, const char* value) {
		if (ScriptLanguageHost* host = FindDataAssetOwner(guid)) host->SetDataAssetField(guid, key, value);
	}

	std::string ScriptHosts::AppendDataAssetTypes(const std::string& types) {
		std::string result = types;
		for (ScriptLanguageHost* host : All()) result = host->AppendDataAssetTypes(result);
		return result;
	}

	std::string ScriptHosts::AppendEditorWindowTypes(const std::string& types) {
		std::string result = types;
		for (ScriptLanguageHost* host : All()) result = host->AppendEditorWindowTypes(result);
		return result;
	}

	int ScriptHosts::DrawEditorWindow(std::string_view typeName) {
		ScriptLanguageHost* host = FindTypeOwner(typeName);
		return host ? host->DrawEditorWindow(typeName) : 0;
	}

	void ScriptHosts::CloseEditorWindow(std::string_view typeName) {
		if (ScriptLanguageHost* host = FindTypeOwner(typeName)) host->CloseEditorWindow(typeName);
	}

	DevCommandResult ScriptHosts::ExecuteDevCommand(const std::string& name, const std::vector<std::string>& args) {
		for (ScriptLanguageHost* host : All()) {
			DevCommandResult result = host->ExecuteDevCommand(name, args);
			if (result.Result != DevCommandResult::Status::NotFound) return result;
		}
		return { DevCommandResult::Status::NotFound, {} };
	}

	void ScriptHosts::AppendDevCommands(std::vector<DevCommandInfo>& commands) {
		for (ScriptLanguageHost* host : All()) host->AppendDevCommands(commands);
	}

	bool ScriptHosts::QueueChangedScripts(bool force) {
		bool queued = false;
		for (ScriptLanguageHost* host : All()) queued = host->QueueChangedScripts(force) || queued;
		return queued;
	}

	bool ScriptHosts::ReloadQueuedScripts() {
		bool reloaded = false;
		for (ScriptLanguageHost* host : All()) reloaded = host->ReloadQueuedScripts() || reloaded;
		return reloaded;
	}

	std::string ScriptHosts::RebuildWarnings() {
		std::string warnings;
		for (ScriptLanguageHost* host : All()) {
			const std::string hostWarnings = host->RebuildWarnings();
			if (hostWarnings.empty()) continue;
			if (!warnings.empty() && warnings.back() != '\n') warnings += '\n';
			warnings += hostWarnings;
		}
		return warnings;
	}

	std::string ScriptHosts::RebuildErrors() {
		std::string errors;
		for (ScriptLanguageHost* host : All()) {
			const std::string hostErrors = host->RebuildErrors();
			if (hostErrors.empty()) continue;
			if (!errors.empty() && errors.back() != '\n') errors += '\n';
			errors += hostErrors;
		}
		return errors;
	}

}

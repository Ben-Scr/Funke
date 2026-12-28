#include "pch.hpp"
// The native C++ language host: loads the project's script library, rebuilds it when its sources change, and drives the
// NativeScript object behind each ScriptInstance, native systems, data assets and editor windows.
#include "Scripting/ScriptBuiltInHosts.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/ScriptContext.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/NativeScript.hpp"
#include "Scripting/NativeEditorWindow.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Log.hpp"
#include "Core/Platform.hpp"
#include "Scene/Scene.hpp"
#include "Components/Tags.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/NativeScriptSources.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/FileWatcher.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>

namespace Funke {
	using namespace ScriptSystemInternal;
	using ScriptProcessTasks::LaunchTask;
	using ScriptProcessTasks::TryTakeTaskResult;

	namespace {
		NativeScriptHost s_Host;

		std::filesystem::path NormalizeNativePath(std::filesystem::path path)
		{
			std::error_code ec;
			if (std::filesystem::exists(path)) {
				const std::filesystem::path canonicalPath = std::filesystem::weakly_canonical(path, ec);
				if (!ec) {
					return canonicalPath;
				}
			}

			return path.lexically_normal();
		}

		std::string GetNativeLibraryFilename(const std::string& targetName)
		{
			return Platform::SharedLibraryFileName(targetName);
		}

		std::filesystem::path ResolveProjectNativeDLLPath(const FunkeProject& project)
		{
			return NormalizeNativePath(Path::FromUtf8(project.GetNativeDllPath()));
		}

		std::filesystem::path ResolveStandaloneNativeDLLPath(const std::filesystem::path& executableDirectory)
		{
			return NormalizeNativePath(
				executableDirectory / ".." / "Funke-NativeScripts" / GetNativeLibraryFilename("Funke-NativeScripts"));
		}

		std::vector<std::string> GetNativeWatchPatterns()
		{
			return {
				".c",
				".cc",
				".cpp",
				".cxx",
				".h",
				".hh",
				".hpp",
				".hxx",
				".inl",
				".ipp",
				".cmake",
				"CMakeLists.txt"
			};
		}

		std::vector<std::string> BuildNativeWatchTargets(
			const std::filesystem::path& projectDirectory,
			const std::filesystem::path& sourceDirectory = {},
			const std::filesystem::path& assetsDirectory = {})
		{
			std::vector<std::string> targets;
			auto appendTarget = [&targets](const std::filesystem::path& path) {
				if (!path.empty()) {
					targets.push_back(Path::ToUtf8(path));
				}
			};

			appendTarget(sourceDirectory);
			appendTarget(assetsDirectory);
			appendTarget(projectDirectory / "Include");
			appendTarget(projectDirectory / "CMakeLists.txt");
			appendTarget(projectDirectory / "FunkeNativeScripts.cmake");

			if (targets.empty()) {
				appendTarget(projectDirectory);
			}

			return targets;
		}

		struct NativeScriptTeardownState {
			NativeScript* Instance = nullptr;
			bool WasEnabled = false;
		};

		NativeScriptTeardownState CaptureNativeTeardownState(const ScriptInstance& instance)
		{
			return { instance.GetNativePtr(), instance.HasEnabled() };
		}

		void InvokeNativeScriptTeardown(Scene& scene, const NativeScriptTeardownState& state, NativeScriptHost& nativeHost)
		{
			if (!state.Instance) {
				return;
			}

			ScriptSceneScope sceneScope(scene);
			if (nativeHost.IsLiveInstance(state.Instance)) {
				if (state.WasEnabled) {
					try { state.Instance->OnDisable(); }
					catch (...) { FNK_CORE_ERROR_TAG("ScriptSystem", "Native script failed during OnDisable"); }
				}
				nativeHost.DestroyInstance(state.Instance);
			}
		}

		void TeardownNativeScriptInstance(Scene& scene, ScriptInstance& instance, NativeScriptHost& nativeHost)
		{
			if (!instance.HasNativeInstance()) {
				return;
			}

			const NativeScriptTeardownState state = CaptureNativeTeardownState(instance);
			instance.Unbind();
			InvokeNativeScriptTeardown(scene, state, nativeHost);
		}

		template<typename Fn>
		bool TryInvokeNativeScript(const ScriptInstance& instance, const char* callbackName, Fn&& callback, std::string* outError = nullptr)
		{
			// Copy now: the callback may reallocate the entity's Scripts vector, leaving `instance` dangling.
			const std::string className = instance.GetClassName();
			std::string error;
			try {
				callback();
				return true;
			}
			catch (const std::exception& e) {
				error = std::string("failed during ") + callbackName + ": " + e.what();
			}
			catch (...) {
				error = std::string("failed during ") + callbackName + " with an unknown exception";
			}
			FNK_CORE_ERROR_TAG("ScriptSystem", "Native script '{}' {}. It stays stopped until the native scripts are rebuilt or it is retried.",
				className, error);
			if (outError) *outError = std::move(error);
			return false;
		}

		void FaultNativeScript(Scene& scene, ScriptInstance& live, std::string error) {
			live.SetFault(std::move(error), s_Host.GetLoadGeneration());
			TeardownNativeScriptInstance(scene, live, s_Host);
		}

		const char* NativeEventName(ScriptHostEvent event) {
			switch (event) {
				case ScriptHostEvent::Awake: return "OnAwake";
				case ScriptHostEvent::Enable: return "OnEnable";
				case ScriptHostEvent::Disable: return "OnDisable";
				case ScriptHostEvent::Start: return "Start";
				case ScriptHostEvent::Update: return "Update";
				case ScriptHostEvent::FixedUpdate: return "FixedUpdate";
				default: return "a callback";
			}
		}

		ScriptInstance* FindNativeScriptInstance(Scene& scene, EntityHandle entity, NativeScript* nativePtr)
		{
			if (nativePtr == nullptr || !scene.IsValid(entity) || !scene.HasComponent<ScriptComponent>(entity)) {
				return nullptr;
			}

			auto& scripts = scene.GetComponent<ScriptComponent>(entity).Scripts;
			auto it = std::find_if(scripts.begin(), scripts.end(),
				[nativePtr](const ScriptInstance& instance) { return instance.GetNativePtr() == nativePtr; });
			return it != scripts.end() ? &(*it) : nullptr;
		}

		void ApplyPendingFieldValues(const ScriptComponent& scripts, const ScriptInstance& instance) {
			const std::string prefix = instance.GetClassName() + ".";
			for (const auto& [key, value] : scripts.PendingFieldValues) {
				if (key.size() > prefix.size() && key.starts_with(prefix)) s_Host.SetFieldValue(instance.GetNativePtr(), key.substr(prefix.size()), value);
			}
		}

		void InvokeNativeEvent(NativeScript& script, ScriptHostEvent event, const ScriptHostContact& contact = {}) {
			using Event = ScriptHostEvent;
			switch (event) {
			case Event::Awake: script.OnAwake(); break;
			case Event::Enable: script.OnEnable(); break;
			case Event::Disable: script.OnDisable(); break;
			case Event::Start: script.Start(); break;
			case Event::Update: script.Update(); break;
			case Event::FixedUpdate: script.FixedUpdate(); break;
			case Event::ApplicationStart: script.OnApplicationStart(); break;
			case Event::ApplicationPaused: script.OnApplicationPaused(); break;
			case Event::ApplicationQuit: script.OnApplicationQuit(); break;
			case Event::FocusGained: script.OnApplicationFocus(true); break;
			case Event::FocusLost: script.OnApplicationFocus(false); break;
			case Event::CollisionEnter2D: script.OnCollisionEnter2D(contact); break;
			case Event::CollisionStay2D: script.OnCollisionStay2D(contact); break;
			case Event::CollisionExit2D: script.OnCollisionExit2D(contact); break;
			case Event::TriggerEnter2D: script.OnTriggerEnter2D(contact); break;
			case Event::TriggerStay2D: script.OnTriggerStay2D(contact); break;
			case Event::TriggerExit2D: script.OnTriggerExit2D(contact); break;
			case Event::CollisionEnter3D: script.OnCollisionEnter3D(contact); break;
			case Event::CollisionStay3D: script.OnCollisionStay3D(contact); break;
			case Event::CollisionExit3D: script.OnCollisionExit3D(contact); break;
			case Event::TriggerEnter3D: script.OnTriggerEnter3D(contact); break;
			case Event::TriggerStay3D: script.OnTriggerStay3D(contact); break;
			case Event::TriggerExit3D: script.OnTriggerExit3D(contact); break;
			default: break;
			}
		}

		struct NativeObject {
			std::string Name;
			Scene* Owner = nullptr;
			NativeScript* Instance = nullptr;
			std::unordered_map<std::string, std::string> Fields;
			bool Awake = false;
			bool Enabled = false;
			bool Started = false;
			std::shared_ptr<NativeReloadState> ReloadState;
		};

		std::unordered_map<uint32_t, NativeObject> s_NativeSystems;
		std::unordered_map<uint64_t, NativeObject> s_NativeAssets;
		std::unordered_map<std::string, NativeScript*> s_NativeWindows;

		void SendSystemEvent(NativeObject& object, ScriptHostEvent event) {
			if (!object.Instance) return;
			std::optional<ScriptSceneScope> scope;
			if (object.Owner) scope.emplace(*object.Owner);
			try { InvokeNativeEvent(*object.Instance, event); }
			catch (...) { FNK_CORE_ERROR_TAG("ScriptSystem", "Native system failed in event {}", int(event)); }
		}

		void RestoreObject(NativeObject& object) {
			auto& host = s_Host;
			object.Instance = host.CreateInstance(object.Name, entt::null, object.Owner);
			if (!object.Instance) return;
			for (const auto& [key, value] : object.Fields) host.SetFieldValue(object.Instance, key, value);
		}
	}

	NativeScriptHost& ScriptSystem::GetNativeHost() { return s_Host; }

	const std::string* ScriptSystem::GetNativeScriptFault(const ScriptInstance& instance) {
		return instance.IsFaultedAt(s_Host.GetLoadGeneration()) ? &instance.GetFaultMessage() : nullptr;
	}

	bool ScriptSystem::RetryNativeScript(Entity entity, size_t index) {
		if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>()) return false;
		auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
		if (index >= scripts.size() || !GetNativeScriptFault(scripts[index])) return false;
		scripts[index].ClearFault();
		FNK_CORE_INFO_TAG("ScriptSystem", "Retrying native script '{}'", scripts[index].GetClassName());
		return true;
	}

	NativeScript* LoadNativeDataAsset(uint64_t guid) {
		if (!DataAssetManager::Load(guid)) return nullptr;
		auto it = s_NativeAssets.find(guid);
		return it == s_NativeAssets.end() ? nullptr : it->second.Instance;
	}

	std::shared_ptr<NativeReloadState> ScriptSystemInternal::CaptureNativeReloadState(const NativeScript& script, const std::string& name) {
		auto state = std::make_shared<NativeReloadState>();
		try {
			script.CaptureReloadState(*state);
			state->Version = script.GetReloadStateVersion();
			if (!state->IsEmpty()) return state;
		}
		catch (const std::exception& e) {
			FNK_ERROR_TAG("ScriptSystem", "'{}' failed in CaptureReloadState and restarts without its state: {}", name, e.what());
		}
		catch (...) {
			FNK_ERROR_TAG("ScriptSystem", "'{}' failed in CaptureReloadState and restarts without its state", name);
		}
		return nullptr;
	}

	void ScriptSystemInternal::RestoreNativeReloadState(NativeScript& script, const std::string& name, NativeReloadState& state) {
		if (const uint32_t version = script.GetReloadStateVersion(); version != state.Version) {
			FNK_WARN_TAG("ScriptSystem", "'{}' starts fresh: its reload state has version {}, the new build expects {}", name, state.Version, version);
			return;
		}
		script.RestoreReloadState(state);
		if (const std::string unread = state.GetUnreadKeys(); !unread.empty())
			FNK_WARN_TAG("ScriptSystem", "'{}' did not restore these reload values (unread, or their type changed): {}", name, unread);
	}

	void ScriptSystemInternal::PrepareNativeObjectReload() {
		s_NativeWindows.clear();
		for (auto& [id, object] : s_NativeSystems)
			if (object.Instance && object.Started) object.ReloadState = CaptureNativeReloadState(*object.Instance, object.Name);
		std::vector<uint32_t> enabled;
		for (const auto& [id, object] : s_NativeSystems) if (object.Enabled) enabled.push_back(id);
		for (auto id : enabled) {
			if (auto it = s_NativeSystems.find(id); it != s_NativeSystems.end())
				SendSystemEvent(it->second, ScriptHostEvent::Disable);
		}
		for (auto& [id, object] : s_NativeSystems) object.Instance = nullptr;
		for (auto& [id, object] : s_NativeAssets) object.Instance = nullptr;
	}

	void ScriptSystemInternal::RestoreNativeObjects() {
		std::vector<uint64_t> failedAssets;
		for (auto& [id, object] : s_NativeAssets) {
			RestoreObject(object);
			if (!object.Instance) failedAssets.push_back(id);
		}
		// Unload removes the host entry too, so finish the iteration first.
		for (uint64_t id : failedAssets) DataAssetManager::Unload(id);
		std::vector<uint32_t> handles;
		for (auto& [id, object] : s_NativeSystems) {
			RestoreObject(object);
			handles.push_back(id);
		}
		for (auto event : { ScriptHostEvent::Awake, ScriptHostEvent::Enable, ScriptHostEvent::Start }) {
			for (auto id : handles) {
				auto it = s_NativeSystems.find(id);
				if (it == s_NativeSystems.end()) continue;
				auto& object = it->second;
				if (event == ScriptHostEvent::Awake ? object.Awake : event == ScriptHostEvent::Enable ? object.Enabled : object.Started)
					SendSystemEvent(object, event);
			}
		}
		for (auto id : handles) {
			auto it = s_NativeSystems.find(id);
			if (it == s_NativeSystems.end()) continue;
			const auto state = std::exchange(it->second.ReloadState, nullptr);
			if (!state || !it->second.Instance) continue;
			const std::string name = it->second.Name;
			std::optional<ScriptSceneScope> scope;
			if (it->second.Owner) scope.emplace(*it->second.Owner);
			try { RestoreNativeReloadState(*it->second.Instance, name, *state); }
			catch (...) { FNK_CORE_ERROR_TAG("ScriptSystem", "Native system '{}' failed in RestoreReloadState", name); }
		}
	}

	class NativeLanguageHost final : public ScriptLanguageHost {
		using Batch = std::vector<std::pair<EntityHandle, NativeScript*>>;
		std::vector<Batch> m_Created;

		static ScriptInstance* Invoke(Scene& scene, EntityHandle entity, ScriptInstance& instance, ScriptHostEvent event,
			const ScriptHostContact& contact = {}) {
			auto* native = instance.GetNativePtr();
			if (!native) return nullptr;
			std::string error;
			const bool ok = TryInvokeNativeScript(instance, NativeEventName(event), [&] { InvokeNativeEvent(*native, event, contact); }, &error);
			auto* live = FindNativeScriptInstance(scene, entity, native);
			if (!ok && live) {
				FaultNativeScript(scene, *live, std::move(error));
				return nullptr;
			}
			return live;
		}

		static ScriptInstance* Enable(Scene& scene, EntityHandle entity, ScriptInstance& instance) {
			if (instance.HasEnabled() || scene.HasComponent<DisabledTag>(entity)) return &instance;
			instance.MarkEnabled();
			return Invoke(scene, entity, instance, ScriptHostEvent::Enable);
		}

	public:
		ScriptType GetScriptType() const override { return ScriptType::Native; }
		// Native scripts need no script language module.
		std::optional<EngineModule> GetModule() const override { return std::nullopt; }
		bool AdoptsUnknownScripts() const override { return true; }

		void StartProject(ScriptSystem&) override { StartNativeProject(); }
		void TeardownScene(Scene& scene) override { TeardownNativeScripts(scene); }
		void Shutdown() override {
			m_Created.clear();
			s_NativeSystems.clear();
			s_NativeWindows.clear();
			s_NativeAssets.clear();
			ShutdownNative();
		}

		bool IsSystemAsset(const std::string& name, bool global) override {
			return name.starts_with(global ? "cpp:global:" : "cpp:scene:") && s_Host.HasClass(name);
		}

		uint32_t CreateSystem(const std::string& name, Scene* owner, bool global) override {
			if ((!global && !owner) || !IsSystemAsset(name, global)) return 0;
			NativeObject object;
			object.Name = name;
			object.Owner = owner;
			RestoreObject(object);
			if (!object.Instance) return 0;
			static uint32_t next = 0xc0000000u;
			while (s_NativeSystems.contains(next)) next = 0xc0000000u | (next + 1);
			const uint32_t id = next;
			next = 0xc0000000u | (next + 1);
			s_NativeSystems.emplace(id, std::move(object));
			return id;
		}

		bool OwnsSystemHandle(uint32_t handle) const override { return s_NativeSystems.contains(handle); }

		void InvokeSystem(uint32_t handle, ScriptHostEvent event, Scene*, const ScriptHostEventData&) override {
			auto it = s_NativeSystems.find(handle);
			if (it == s_NativeSystems.end()) return;
			auto& object = it->second;
			if (event == ScriptHostEvent::Awake) object.Awake = true;
			if (event == ScriptHostEvent::Enable || event == ScriptHostEvent::Disable) object.Enabled = event == ScriptHostEvent::Enable;
			if (event == ScriptHostEvent::Start) object.Started = true;
			// DestroyInstance owns OnDestroy, including when a system is released without a Destroy event.
			SendSystemEvent(object, event);
		}

		void ReleaseSystem(uint32_t handle) override {
			auto node = s_NativeSystems.extract(handle);
			if (node) s_Host.DestroyInstance(node.mapped().Instance);
		}

		void BroadcastSystems(ScriptHostEvent event) override {
			std::vector<uint32_t> handles;
			for (const auto& [id, object] : s_NativeSystems) if (object.Enabled) handles.push_back(id);
			for (auto id : handles) InvokeSystem(id, event, nullptr, {});
		}

		const char* SystemFields(uint32_t handle) override {
			static thread_local std::string json;
			auto& object = s_NativeSystems.at(handle);
			json = s_Host.FieldJson(object.Name, object.Instance);
			return json.c_str();
		}

		static void SetField(NativeObject& object, const char* name, const char* value) {
			if (name && value && s_Host.SetFieldValue(object.Instance, name, value))
				object.Fields[name] = value;
		}

		void SetSystemField(uint32_t handle, const char* name, const char* value) override {
			SetField(s_NativeSystems.at(handle), name, value);
		}

		bool OwnsTypeName(std::string_view type) const override { return type.starts_with("cpp:data:") || type.starts_with("cpp:window:"); }
		bool HasDataAssetClass(const std::string& name) override { return name.starts_with("cpp:data:") && s_Host.HasClass(name); }
		bool HasDataAsset(uint64_t guid) override { return s_NativeAssets.contains(guid); }

		bool CreateDataAsset(const std::string& name, uint64_t guid) override {
			if (!guid || !HasDataAssetClass(name)) return false;
			NativeObject object;
			object.Name = name;
			RestoreObject(object);
			if (!object.Instance) return false;
			DestroyDataAsset(guid);
			s_NativeAssets.emplace(guid, std::move(object));
			return true;
		}

		void DestroyDataAsset(uint64_t guid) override {
			auto node = s_NativeAssets.extract(guid);
			if (node) s_Host.DestroyInstance(node.mapped().Instance);
		}

		std::string GetDataAssetFields(uint64_t guid) override {
			auto& object = s_NativeAssets.at(guid);
			if (!object.Instance) return {};
			return s_Host.FieldJson(object.Name, object.Instance);
		}

		void SetDataAssetField(uint64_t guid, const char* name, const char* value) override {
			SetField(s_NativeAssets.at(guid), name, value);
		}

		static std::string AppendTypes(const std::string& types, std::string_view prefix) {
			Json::Value rows;
			if (!Json::TryParse(types, rows) || !rows.IsArray()) rows = Json::Value::MakeArray();
			for (const auto& name : s_Host.RegisteredClasses(prefix)) {
				auto row = Json::Value::MakeObject();
				row.AddMember("type", name);
				row.AddMember("menu", name.substr(prefix.size()));
				if (prefix == "cpp:window:") row.AddMember("title", name.substr(prefix.size()));
				rows.Append(std::move(row));
			}
			return Json::Stringify(rows);
		}

		std::string AppendDataAssetTypes(const std::string& types) override { return AppendTypes(types, "cpp:data:"); }
		std::string AppendEditorWindowTypes(const std::string& types) override { return AppendTypes(types, "cpp:window:"); }

		int DrawEditorWindow(std::string_view typeName) override {
			const auto* gui = ScriptEditorGui::GetBackend();
			if (!gui || !typeName.starts_with("cpp:window:")) return 0;
			const std::string name(typeName);
			auto& host = s_Host;
			auto it = s_NativeWindows.find(name);
			if (it == s_NativeWindows.end()) {
				auto* script = host.CreateInstance(name, entt::null, nullptr);
				if (!script) return 0;
				it = s_NativeWindows.emplace(name, script).first;
			}
			auto* window = dynamic_cast<NativeEditorWindow*>(it->second);
			if (!window) return 0;
			try { window->OnGUI(*gui); }
			catch (...) {
				FNK_CORE_ERROR_TAG("ScriptSystem", "Native editor window '{}' threw during OnGUI", name);
				return -1;
			}
			return 1;
		}

		void CloseEditorWindow(std::string_view typeName) override {
			auto node = s_NativeWindows.extract(std::string(typeName));
			if (node) s_Host.DestroyInstance(node.mapped());
		}

		void PumpCoroutines(bool fixed, float deltaTime) override {
			s_Host.PumpCoroutines(fixed, deltaTime);
		}

		void PollSourceChanges(ScriptSystem&) override { m_NativeWatcher.Poll(1.0f); }
		void FinishRebuilds(ScriptSystem&) override { FinishNativeRebuild(); }
		void RequestRebuild(ScriptSystem&) override { RebuildAndReload(); }
		bool HasPendingRebuild() const override { return m_NativeRebuildTask != nullptr; }
		std::optional<std::chrono::steady_clock::time_point> GetRunningRebuildStart() const override {
			if (!IsTaskRunning(m_NativeRebuildTask)) return std::nullopt;
			return m_NativeRebuildTask->StartedAt;
		}
		std::string RebuildErrors() override { return m_NativeRebuildError; }

		bool TryCreateInstance(Scene& scene, EntityHandle entity, ScriptInstance& instance) override {
			const ScriptType scriptType = instance.GetType();
			if (scriptType != ScriptType::Native && scriptType != ScriptType::Unknown) return false;
			if (IsTaskRunning(m_NativeRebuildTask) || !s_Host.IsLoaded()) return false;
			if (ScriptSystem::GetNativeScriptFault(instance)) return false;
			NativeScript* native = s_Host.CreateInstance(instance.GetClassName(), entity, &scene);
			if (native) {
				instance.SetNativePtr(native);
				instance.SetCallbackMask(native->GetCallbackMask());
			}
			return instance.HasAnyInstance();
		}

		void OnInstanceCreated(Scene& scene, EntityHandle entity, ScriptComponent& scripts, ScriptInstance*& instance) override {
			ApplyPendingFieldValues(scripts, *instance);
			instance = Invoke(scene, entity, *instance, ScriptHostEvent::Awake);
			if (instance) instance = Enable(scene, entity, *instance);
		}

		void Dispatch(ScriptInstance& ref, EntityHandle entity, ScriptHostEvent event, const ScriptHostContact& contact) override {
			auto* scene = ScriptContext::GetScene();
			if (!scene || !ref.HasNativeInstance() || !ref.HasEnabled() || IsTaskRunning(m_NativeRebuildTask)) return;
			ScriptInstance* instance = &ref;
			if (event == ScriptHostEvent::Update && !instance->HasStarted()) {
				instance->MarkStarted();
				instance = Invoke(*scene, entity, *instance, ScriptHostEvent::Start);
				if (!instance) return;
				if (const auto state = instance->TakeReloadState()) {
					auto* started = instance->GetNativePtr();
					const std::string name = instance->GetClassName();
					std::string error;
					const bool ok = TryInvokeNativeScript(*instance, "RestoreReloadState",
						[&] { ScriptSystemInternal::RestoreNativeReloadState(*started, name, *state); }, &error);
					instance = FindNativeScriptInstance(*scene, entity, started);
					if (!ok && instance) FaultNativeScript(*scene, *instance, std::move(error));
					if (!ok || !instance) return;
				}
				if (!instance->HasEnabled()) return;
			}
			if (event == ScriptHostEvent::Update && !(instance->GetCallbackMask() & ScriptCallback_Update)) return;
			if (event == ScriptHostEvent::FixedUpdate && !(instance->GetCallbackMask() & ScriptCallback_FixedUpdate)) return;
			// A successful frame callback needs no second lookup in the entity's script list.
			auto* native = instance->GetNativePtr();
			std::string error;
			if (!TryInvokeNativeScript(*instance, NativeEventName(event), [&] { InvokeNativeEvent(*native, event, contact); }, &error)) {
				if (auto* live = FindNativeScriptInstance(*scene, entity, native))
					FaultNativeScript(*scene, *live, std::move(error));
			}
		}

		void SetInstanceEnabled(Scene& scene, EntityHandle entity, ScriptComponent& scripts, ScriptInstance& instance,
			bool enabled, bool createMissing) override {
			if (createMissing && !instance.HasAnyInstance() && TryCreateInstance(scene, entity, instance)) {
				instance.Bind(entity);
				auto* live = &instance;
				OnInstanceCreated(scene, entity, scripts, live);
				return;
			}
			if (!instance.HasNativeInstance() || enabled == instance.HasEnabled()) return;
			if (enabled) Enable(scene, entity, instance);
			else {
				instance.MarkDisabled();
				Invoke(scene, entity, instance, ScriptHostEvent::Disable);
			}
		}

		void AwakeScene(Scene& scene, bool) override {
			if (!s_Host.IsLoaded() || (Application::IsEditor() && !Application::GetIsPlaying())) return;
			ScriptSceneScope scope(scene);
			CreateInstancesNow(scene, CollectScriptEntities(scene));
			AwakeCreatedInstances(scene);
		}

		void CreateInstancesNow(Scene& scene, std::span<const EntityHandle> entities) override {
			Batch created;
			for (auto entity : entities) {
				ForEachScriptOnEntitySafe(scene, entity, [&](ScriptComponent& scripts, ScriptInstance& instance, size_t) {
					if (!instance.HasAnyInstance() && instance.GetType() == ScriptType::Native && TryCreateInstance(scene, entity, instance)) {
						instance.Bind(entity);
						ApplyPendingFieldValues(scripts, instance);
						created.emplace_back(entity, instance.GetNativePtr());
					}
					return true;
				});
			}
			m_Created.push_back(std::move(created));
		}

		void AwakeCreatedInstances(Scene& scene) override {
			if (m_Created.empty()) return;
			Batch created = std::move(m_Created.back());
			m_Created.pop_back();
			for (auto [entity, native] : created) {
				if (auto* live = FindNativeScriptInstance(scene, entity, native)) Invoke(scene, entity, *live, ScriptHostEvent::Awake);
			}
			for (auto [entity, native] : created) {
				if (auto* live = FindNativeScriptInstance(scene, entity, native)) Enable(scene, entity, *live);
			}
		}

		std::function<void(Scene&, EntityHandle)> PrepareRemoval(const ScriptInstance& instance) override {
			const NativeScriptTeardownState state = CaptureNativeTeardownState(instance);
			return [state](Scene& scene, EntityHandle) { InvokeNativeScriptTeardown(scene, state, s_Host); };
		}

		static void TeardownNativeScripts(Scene& scene);

	private:
		void StartNativeProject();
		void FinishNativeRebuild();
		void ShutdownNative();
		void RebuildAndReload();

		FileWatcher m_NativeWatcher;
		std::string m_NativeProjectDirectory;
		std::string m_NativeSourceDirectory;
		std::string m_NativeDLLPath;
		std::string m_NativeTargetName;
		std::shared_ptr<ScriptSystemProcessTaskState> m_NativeRebuildTask;
		bool m_NativeRebuildQueued = false;
		std::string m_NativeRebuildError;
	};

	bool ScriptSystem::SwapNativeScripts(const std::function<bool()>& load)
	{
		ForEachLoadedScene([](Scene& loadedScene) {
			for (auto [entity, component] : loadedScene.GetRegistry().view<ScriptComponent>().each()) {
				(void)entity;
				for (ScriptInstance& instance : component.Scripts) {
					if (!instance.HasNativeInstance()) continue;
					// Before Start there is nothing to carry over, and restoring would undo what Start sets up.
					if (instance.HasStarted())
						instance.SetReloadState(ScriptSystemInternal::CaptureNativeReloadState(*instance.GetNativePtr(), instance.GetClassName()));
					if (Application::GetIsPlaying()) continue;
					const std::string prefix = instance.GetClassName() + ".";
					for (const auto& [name, value] : s_Host.GetFieldValues(instance.GetNativePtr())) {
						component.PendingFieldValues[prefix + name] = value;
					}
				}
			}
			NativeLanguageHost::TeardownNativeScripts(loadedScene);
		});
		return load();
	}

	void NativeLanguageHost::StartNativeProject()
	{
#ifdef FUNKE_LINKED_NATIVE_SCRIPTS
		extern void LinkNativeScriptObjects();
		LinkNativeScriptObjects();
		s_Host.LoadLinkedScripts();
		InitializeRegisteredGlobalSystems();
		return;
#endif
		auto exeDir = Path::FromUtf8(Path::ExecutableDir());
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (project)
		{
			const bool hasNativeScriptSources = project->HasNativeScriptSources();
			if (Application::IsEditor() && hasNativeScriptSources) {
				project->EnsureNativeScriptProjectFiles();
			}

			m_NativeProjectDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeScriptsDir)));
			m_NativeSourceDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeSourceDir)));
			const std::filesystem::path nativeDll = ResolveProjectNativeDLLPath(*project);
			m_NativeDLLPath = Path::ToUtf8(nativeDll);
			m_NativeTargetName = project->GetNativeScriptTargetName();
			if (std::filesystem::exists(nativeDll))
			{
				if (s_Host.LoadDLL(m_NativeDLLPath)) InitializeRegisteredGlobalSystems();
			}
			if (Application::IsEditor() && !m_NativeProjectDirectory.empty())
			{
				std::vector<std::string> nativeWatchTargets =
					BuildNativeWatchTargets(Path::FromUtf8(m_NativeProjectDirectory), Path::FromUtf8(m_NativeSourceDirectory),
						Path::FromUtf8(project->AssetsDirectory));
				m_NativeWatcher.Watch(
					nativeWatchTargets,
					GetNativeWatchPatterns(),
					[this]() { RebuildAndReload(); });

				if (hasNativeScriptSources && (!s_Host.IsLoaded() || BuildArtifactIsStale(nativeWatchTargets, GetNativeWatchPatterns(), Path::FromUtf8(m_NativeDLLPath)))) {
					RebuildAndReload();
				}
			}
		}
		else
		{
			auto nativeProjectDir = exeDir / ".." / ".." / ".." / "Funke-NativeScripts";
			auto nativeSourceDir = nativeProjectDir / "Source";
			const bool hasNativeScriptSources = NativeScriptSources::HasSourceFiles(nativeSourceDir);
			m_NativeProjectDirectory = Path::ToUtf8(NormalizeNativePath(nativeProjectDir));
			m_NativeSourceDirectory = Path::ToUtf8(NormalizeNativePath(nativeSourceDir));

			const std::filesystem::path nativeDll = ResolveStandaloneNativeDLLPath(exeDir);
			m_NativeDLLPath = Path::ToUtf8(nativeDll);
			m_NativeTargetName = "Funke-NativeScripts";
			if (std::filesystem::exists(nativeDll))
			{
				if (s_Host.LoadDLL(m_NativeDLLPath)) InitializeRegisteredGlobalSystems();
			}
			if (Application::IsEditor() && !m_NativeProjectDirectory.empty())
			{
				std::vector<std::string> nativeWatchTargets =
					BuildNativeWatchTargets(Path::FromUtf8(m_NativeProjectDirectory), Path::FromUtf8(m_NativeSourceDirectory));
				m_NativeWatcher.Watch(
					nativeWatchTargets,
					GetNativeWatchPatterns(),
					[this]() { RebuildAndReload(); });

				if (hasNativeScriptSources && (!s_Host.IsLoaded() || BuildArtifactIsStale(nativeWatchTargets, GetNativeWatchPatterns(), Path::FromUtf8(m_NativeDLLPath)))) {
					RebuildAndReload();
				}
			}
		}
	}

	void NativeLanguageHost::FinishNativeRebuild()
	{
		Process::Result result;
		if (TryTakeTaskResult(m_NativeRebuildTask, result))
		{
			m_NativeRebuildError.clear();
			if (result.Succeeded())
			{
				const std::filesystem::path exeDir = Path::FromUtf8(Path::ExecutableDir());
				if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
					m_NativeDLLPath = Path::ToUtf8(ResolveProjectNativeDLLPath(*project));
				}
				else {
					m_NativeDLLPath = Path::ToUtf8(ResolveStandaloneNativeDLLPath(exeDir));
				}

				if (!std::filesystem::exists(Path::FromUtf8(m_NativeDLLPath))) {
					FNK_ERROR_TAG("ScriptSystem", "Native scripts built, but DLL was not found at '{}'", m_NativeDLLPath);
					m_NativeRebuildError = "Native scripts built, but the library was not found at: " + m_NativeDLLPath;
				}
				else {
					// Swap only after the replacement DLL exists so failed rebuilds keep the previous host alive.
					if (!ScriptSystem::SwapNativeScripts([this] { return s_Host.LoadDLL(m_NativeDLLPath); })) {
						FNK_ERROR_TAG("ScriptSystem", "Native scripts built, but failed to load '{}'", m_NativeDLLPath);
						m_NativeRebuildError = "Native scripts built, but the library could not be loaded: " + m_NativeDLLPath;
						FNK_WARN_TAG("ScriptSystem", "Keeping the previous native script DLL loaded; instances will be recreated on the next update.");
					}
					else {
						PrefabTemplateCache::Get().InvalidateAll();
						FNK_INFO_TAG("ScriptSystem", "Native scripts rebuilt and reloaded");
					}
					InitializeRegisteredGlobalSystems();
				}
			}
			else
			{
				FNK_ERROR_TAG("ScriptSystem", "Native build failed (exit code {})", result.ExitCode);
				if (!result.Output.empty()) {
					FNK_ERROR_TAG("ScriptSystem", "{}", result.Output);
				}
				m_NativeRebuildError = result.Output.empty() ? "Native build failed; see the log" : result.Output;
			}
			CountCompletedRebuild();

			if (m_NativeRebuildQueued) {
				// See managed branch above — same teardown race rationale.
				if (!IsTeardownInProgress()) {
					m_NativeRebuildQueued = false;
					RebuildAndReload();
				}
			}
		}
	}

	void NativeLanguageHost::ShutdownNative()
	{
		m_NativeWatcher.Stop();
		AbandonTask(m_NativeRebuildTask, "Native script rebuild");
		m_NativeRebuildQueued = false;
		s_Host.UnloadDLL();
		m_NativeProjectDirectory.clear();
		m_NativeSourceDirectory.clear();
		m_NativeDLLPath.clear();
		m_NativeTargetName.clear();
		m_NativeRebuildError.clear();
	}

	void NativeLanguageHost::RebuildAndReload()
	{
		// See RebuildAndReloadScripts — same shutdown-window race.
		if (Application::IsShuttingDown()) {
			m_NativeRebuildQueued = false;
			return;
		}
		if (m_NativeRebuildTask) {
			m_NativeRebuildQueued = true;
			return;
		}
		if (m_NativeProjectDirectory.empty()) {
			m_NativeRebuildQueued = false;
			return;
		}

		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool hasNativeScriptSources = project
			? project->HasNativeScriptSources()
			: NativeScriptSources::HasSourceFiles(Path::FromUtf8(m_NativeSourceDirectory));

		if (!hasNativeScriptSources) {
			m_NativeRebuildError.clear();
			if (s_Host.IsLoaded()) {
				ForEachLoadedScene([](Scene& loadedScene) { TeardownNativeScripts(loadedScene); });
				s_Host.UnloadDLL();
				FNK_INFO_TAG("ScriptSystem", "Native script sources removed; unloaded native script DLL");
			}
			return;
		}

		if (project) {
			project->EnsureNativeScriptProjectFiles();
			m_NativeProjectDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeScriptsDir)));
			m_NativeSourceDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeSourceDir)));
			m_NativeTargetName = project->GetNativeScriptTargetName();
		}

		FNK_INFO_TAG("ScriptSystem", "Rebuilding native scripts...");
		m_NativeRebuildError.clear();
		const std::string nativeProjectDirectory = m_NativeProjectDirectory;
		const std::string buildConfig = FunkeProject::GetActiveBuildConfiguration();
		const std::string nativeTargetName = m_NativeTargetName;
		m_NativeRebuildTask = LaunchTask([nativeProjectDirectory, buildConfig, nativeTargetName]() {
			return ScriptSystem::BuildNativeScripts(nativeProjectDirectory, nativeTargetName, buildConfig);
		});
	}

	void NativeLanguageHost::TeardownNativeScripts(Scene& scene)
	{
		TeardownGuard guard;
		// Every unload tears the scenes down first, and their pools stay behind.
		s_Host.KeepLibraryFor(scene);

		std::vector<EntityHandle> entities;
		auto view = scene.GetRegistry().view<ScriptComponent>();
		entities.reserve(view.size()); // single-component view: size() is exact, not a hint
		for (auto entity : view) entities.push_back(entity);

		for (EntityHandle entity : entities) {
			if (!scene.GetRegistry().valid(entity)) continue;
			if (!scene.GetRegistry().all_of<ScriptComponent>(entity)) continue;

			std::vector<NativeScriptTeardownState> scripts;
			auto& scriptComp = scene.GetRegistry().get<ScriptComponent>(entity);
			scripts.reserve(scriptComp.Scripts.size());
			for (const ScriptInstance& instance : scriptComp.Scripts) {
				if (instance.HasNativeInstance()) {
					scripts.push_back(CaptureNativeTeardownState(instance));
				}
			}

			for (const NativeScriptTeardownState& script : scripts) {
				if (!script.Instance) continue;
				if (!scene.GetRegistry().valid(entity)) continue;
				if (scene.GetRegistry().all_of<ScriptComponent>(entity)) {
					auto& currentScripts = scene.GetRegistry().get<ScriptComponent>(entity).Scripts;
					if (auto it = std::find_if(currentScripts.begin(), currentScripts.end(),
						[ptr = script.Instance](const ScriptInstance& instance) { return instance.GetNativePtr() == ptr; });
						it != currentScripts.end()) {
						TeardownNativeScriptInstance(scene, *it, s_Host);
						continue;
					}
				}
			}
		}

	}

	ScriptLanguageHost& GetNativeScriptLanguageHost() {
		static NativeLanguageHost host;
		return host;
	}
} // namespace Funke

#include "pch.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scene/WorldOrigin.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/ScriptContext.hpp"
#include "DevTools/DevConsole.hpp"
#include "Scripting/InspectorEventDispatch.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptBindingGuard.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptInstance.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Core/EngineModules.hpp"
#if FUNKE_WITH_3D
#include "Graphics/MeshAsset.hpp"
#endif
#if FUNKE_WITH_2D
#include "Graphics/Mesh2D.hpp"
#endif
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/Log.hpp"
#include "Localization/GameLocalization.hpp"
#include "Serialization/Json.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"
#if FUNKE_WITH_RENDER
#include "Graphics/ComputeShader.hpp"
#include "Systems/UILayoutSystem.hpp"
#endif

#include <algorithm>
#include <bit>
#include "Scripting/ScriptPreferences.hpp"
#include "Core/Platform.hpp"
#include <cstring>
#include <filesystem>

namespace Funke {
	bool        ScriptEngine::s_Initialized = false;
	Scene*      ScriptEngine::s_CurrentScene = nullptr;
	bool        ScriptEngine::s_DeferredInstances = false;
	std::string ScriptEngine::s_CoreAssemblyPath;
	std::string ScriptEngine::s_UserAssemblyPath;
	bool        ScriptEngine::s_HasUserAssembly = false;
	std::vector<ScriptEngine::GlobalSystemInstance> ScriptEngine::s_GlobalSystems;

	std::unique_ptr<ScriptRuntimeHost> ScriptEngine::s_Host;
	ManagedCallbacks ScriptEngine::s_Callbacks{};
	ManagedCallbacks ScriptEngine::s_TrustedCallbacks{};

	void ScriptEngine::Init()
	{
		if (s_Initialized)
			return;

        static const auto callback = GameLocalization::RegisterChangeCallback([] { ScriptEngine::RaiseLanguageChanged(); });
        (void)callback;
        GameLocalization::SetSavedLanguageProvider([] { return ScriptEngine::GetSavedLanguage(); });
        Input::SetGamepadConnectionListener(&ScriptEngine::RaiseGamepadConnection);

		FNK_CORE_INFO_TAG("ScriptEngine", "ScriptEngine ready (deferred runtime init)");
	}

	void ScriptEngine::Shutdown()
	{
		FinishPrewarm();
		while (!PrepareResourceRelease(false, true)) {}
		// s_Initialized=false FIRST so reentrant calls from managed OnDestroy hooks bail instead of touching being-destroyed state.
		s_Initialized = false;
		ResetManagedRuntime();
		s_TrustedCallbacks = {};
		s_HasUserAssembly = false;
		GameLocalization::SetSavedLanguageProvider(nullptr);

		ShutdownGlobalSystems();
		ScriptHosts::UpdateManagedComponents(nullptr, nullptr, {});

		// A .NET runtime can only init once per process - never close host, only unload assemblies.
		if (s_Callbacks.UnloadUserAssembly)
			s_Callbacks.UnloadUserAssembly();

		s_Callbacks = {};
		FNK_CORE_INFO_TAG("ScriptEngine", "Script engine shut down (host stays alive)");
	}

	bool ScriptEngine::IsInitialized()
	{
		return s_Initialized;
	}

	std::string ScriptEngine::GetSavedLanguage()
	{
		if (!s_Initialized || !s_Callbacks.GetSavedLanguage) return ScriptPreferences::GetSavedLanguage();
		const int required = s_Callbacks.GetSavedLanguage(nullptr, 0);
		if (required <= 1) return ScriptPreferences::GetSavedLanguage();
		std::string language(static_cast<size_t>(required), '\0');
		s_Callbacks.GetSavedLanguage(language.data(), required);
		language.resize(std::strlen(language.c_str()));
		return language;
	}

	void ScriptEngine::RaiseLanguageChanged()
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::LanguageChanged);
		if (s_Initialized && s_Callbacks.RaiseLanguageChanged) s_Callbacks.RaiseLanguageChanged();
	}

	void ScriptEngine::RaiseWorldOriginShifted(const WorldOriginShift& shift)
	{
		if (s_Initialized && s_Callbacks.RaiseWorldOriginShifted)
			s_Callbacks.RaiseWorldOriginShifted(shift.OldOrigin.x, shift.OldOrigin.y, shift.OldOrigin.z, shift.NewOrigin.x, shift.NewOrigin.y, shift.NewOrigin.z);
	}

	bool ScriptEngine::TryGetManagedMemory(uint64_t& outHeapBytes, uint64_t& outCommittedBytes)
	{
		if (!s_Initialized || !s_Callbacks.QueryManagedMemory) return false;
		s_Callbacks.QueryManagedMemory(&outHeapBytes, &outCommittedBytes);
		return true;
	}

	bool ScriptEngine::HasUserAssembly()
	{
		return s_HasUserAssembly;
	}

	void ScriptEngine::SnapshotDynamicComponentsForScene(Scene& scene)
	{
		for (auto entity : scene.GetRegistry().view<ScriptComponent>()) {
			auto& scripts = scene.GetRegistry().get<ScriptComponent>(entity);
			for (const auto& instance : scripts.Scripts) {
				const auto* info = SceneManager::GetComponentRegistry().FindBySerializedName(instance.GetClassName());
				if (info && info->isDynamic && info->has && info->serialize && info->has(scene.GetEntity(entity)))
					scripts.PendingDynamicComponentValues[instance.GetClassName()] = Json::Stringify(info->serialize(scene.GetEntity(entity)));
			}
		}
	}

	std::size_t ScriptEngine::RestoreDynamicComponentsForScene(Scene& scene)
	{
		auto* app = Application::GetInstance();
		if (!app || !app->GetSceneManager()) {
			return 0;
		}

		ComponentRegistry& registry = SceneManager::GetComponentRegistry();
		std::size_t restoredCount = 0;

		auto& enttRegistry = scene.GetRegistry();
		auto view = enttRegistry.view<ScriptComponent>();
		for (EntityHandle entity : view) {
			if (!enttRegistry.valid(entity)) continue;

			auto& scriptComponent = enttRegistry.get<ScriptComponent>(entity);
			scriptComponent.MigrateManagedIdentities(ResolveManagedTypeName);
			Entity entityWrapper = scene.GetEntity(entity);
			for (const ScriptInstance& instance : scriptComponent.Scripts) {
				const std::string& className = instance.GetClassName();
				if (className.empty()) continue;

				const ComponentInfo* info = registry.FindBySerializedName(className);
				if (!info || !info->isDynamic || !info->add || !info->has) continue;

				if (!info->has(entityWrapper)) {
					info->add(entityWrapper);
					++restoredCount;
				}

				auto pendingIt = scriptComponent.PendingDynamicComponentValues.find(className);
				if (pendingIt == scriptComponent.PendingDynamicComponentValues.end()) {
					continue;
				}

				if (info->deserialize) {
					Json::Value pendingValue;
					std::string parseError;
					if (Json::TryParse(pendingIt->second, pendingValue, &parseError)
						&& pendingValue.IsObject()) {
						try {
							info->deserialize(entityWrapper, pendingValue);
						}
						catch (const std::exception& e) {
							FNK_CORE_ERROR_TAG("ScriptEngine",
								"Dynamic component '{}' pending deserialize threw on entity {}: {}",
								className, static_cast<uint32_t>(entity), e.what());
						}
						catch (...) {
							FNK_CORE_ERROR_TAG("ScriptEngine",
								"Dynamic component '{}' pending deserialize threw an unknown exception on entity {}",
								className, static_cast<uint32_t>(entity));
						}
					}
					else {
						FNK_CORE_WARN_TAG("ScriptEngine",
							"Dynamic component '{}' pending payload could not be parsed: {}",
							className, parseError);
					}
				}

				scriptComponent.PendingDynamicComponentValues.erase(pendingIt);
			}
		}

		return restoredCount;
	}

	void ScriptEngine::SetScene(Scene* scene)
	{
		s_CurrentScene = scene;
	}

	Scene* ScriptEngine::GetScene()
	{
		return s_CurrentScene;
	}

	void ScriptContext::SetScene(Scene* scene)
	{
		ScriptEngine::SetScene(scene);
	}

	Scene* ScriptContext::GetScene()
	{
		return ScriptEngine::GetScene();
	}

	bool ScriptEngine::TakeDeferredInstances()
	{
		return std::exchange(s_DeferredInstances, false);
	}

	void ScriptEngine::DestroyScriptInstance(uint32_t handle)
	{
		if (handle == 0 || !s_Callbacks.DestroyScriptInstance) return;
		s_Callbacks.DestroyScriptInstance(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeOnDestroy(uint32_t handle)
	{
		if (handle == 0 || !s_Callbacks.InvokeOnDestroy) return;
		s_Callbacks.InvokeOnDestroy(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeOnDisable(uint32_t handle)
	{
		if (handle == 0 || !s_Callbacks.InvokeOnDisable) return;
		s_Callbacks.InvokeOnDisable(static_cast<int32_t>(handle));
	}

	bool ScriptEngine::ManagedTypeNamesMatch(const std::string& left, const std::string& right)
	{
		if (left == right) return true;
		const std::string resolvedLeft = ResolveManagedTypeName(left);
		return !resolvedLeft.empty() && resolvedLeft == ResolveManagedTypeName(right);
	}

	std::string ScriptEngine::ResolveManagedTypeName(const std::string& className)
	{
		if (!s_Initialized || !s_Callbacks.GetClassFieldDefs) return {};
		const char* resolved = s_Callbacks.GetClassFieldDefs(("identity:" + className).c_str());
		return resolved && std::string_view(resolved).starts_with("type:") ? resolved : "";
	}

	bool ScriptEngine::ClassExists(const std::string& className)
	{
		if (!s_Initialized || !s_Callbacks.ClassExists) return false;
		return s_Callbacks.ClassExists(className.c_str()) != 0;
	}

	void ScriptEngine::RaiseApplicationStart()
	{
		ScriptHosts::Broadcast(ScriptHostEvent::ApplicationStart);
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::NotifyStarted);
		if (s_Initialized && s_Callbacks.RaiseApplicationStart) s_Callbacks.RaiseApplicationStart();
	}

	void ScriptEngine::RaiseApplicationPaused()
	{
		ScriptHosts::Broadcast(ScriptHostEvent::ApplicationPaused);
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::NotifyPaused);
		if (s_Initialized && s_Callbacks.RaiseApplicationPaused) s_Callbacks.RaiseApplicationPaused();
	}

	void ScriptEngine::RaiseApplicationQuit()
	{
		ScriptHosts::Broadcast(ScriptHostEvent::ApplicationQuit);
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::NotifyQuitting);
		if (s_Initialized && s_Callbacks.RaiseApplicationQuit) s_Callbacks.RaiseApplicationQuit();
        ScriptPreferences::SavePending();
	}

	void ScriptEngine::RaiseFocusChanged(bool focused)
	{
		ScriptHosts::Broadcast(focused ? ScriptHostEvent::FocusGained : ScriptHostEvent::FocusLost);
		ScriptHosts::BroadcastApplicationEvent(focused ? ScriptHostEvent::WindowFocusGained : ScriptHostEvent::WindowFocusLost);
		if (s_Initialized && s_Callbacks.RaiseFocusChanged) s_Callbacks.RaiseFocusChanged(focused ? 1 : 0);
	}

	void ScriptEngine::RaiseKeyDown(int key)
	{
		// Typing in the dev console must not drive the game; releases still pass so held keys never stick.
		if (DevConsole::IsOpen()) return;
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputKeyDown, nullptr, {uint32_t(key), {}});
		if (s_Initialized && s_Callbacks.RaiseKeyDown) s_Callbacks.RaiseKeyDown(key);
	}

	void ScriptEngine::RaiseKeyUp(int key)
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputKeyUp, nullptr, {uint32_t(key), {}});
		if (s_Initialized && s_Callbacks.RaiseKeyUp) s_Callbacks.RaiseKeyUp(key);
	}

	void ScriptEngine::RaiseEnterChar(uint32_t codepoint)
	{
		if (DevConsole::IsOpen()) return;
		if (codepoint <= 65535 && codepoint >= 32 && !(codepoint >= 127 && codepoint <= 159))
            ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputCharEntered, nullptr, {codepoint, {}});
		if (s_Initialized && s_Callbacks.RaiseEnterChar) s_Callbacks.RaiseEnterChar(codepoint);
	}

	void ScriptEngine::RaiseMouseDown(int button)
	{
		if (DevConsole::IsOpen()) return;
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputMouseDown, nullptr, {uint32_t(button), {}});
		if (s_Initialized && s_Callbacks.RaiseMouseDown) s_Callbacks.RaiseMouseDown(button);
	}

	void ScriptEngine::RaiseMouseUp(int button)
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputMouseUp, nullptr, {uint32_t(button), {}});
		if (s_Initialized && s_Callbacks.RaiseMouseUp) s_Callbacks.RaiseMouseUp(button);
	}

	void ScriptEngine::RaiseMouseScroll(float delta)
	{
		if (DevConsole::IsOpen()) return;
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputMouseScroll, nullptr, {std::bit_cast<uint32_t>(delta), {}});
		if (s_Initialized && s_Callbacks.RaiseMouseScroll) s_Callbacks.RaiseMouseScroll(delta);
	}

	void ScriptEngine::RaiseGamepadConnection(bool connected, uint32_t instanceId, int slot)
	{
		if (s_Initialized && s_Callbacks.RaiseGamepadConnection) s_Callbacks.RaiseGamepadConnection(connected ? 1 : 0, instanceId, slot);
	}

	void ScriptEngine::RaiseMouseMove(float x, float y)
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::InputMouseMove, nullptr, {std::bit_cast<uint32_t>(x) | (uint64_t(std::bit_cast<uint32_t>(y)) << 32), {}});
		if (s_Initialized && s_Callbacks.RaiseMouseMove) s_Callbacks.RaiseMouseMove(x, y);
	}

	void ScriptEngine::RaiseBeforeSceneLoaded(const std::string& sceneName)
	{
		if (!sceneName.empty()) ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::BeforeSceneLoaded, nullptr, {0, sceneName});
		if (s_Initialized && s_Callbacks.RaiseBeforeSceneLoaded) s_Callbacks.RaiseBeforeSceneLoaded(sceneName.c_str());
	}

	void ScriptEngine::RaiseSceneLoaded(const std::string& sceneName)
	{
		if (!sceneName.empty()) ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::SceneLoaded, nullptr, {0, sceneName});
		if (s_Initialized && s_Callbacks.RaiseSceneLoaded) s_Callbacks.RaiseSceneLoaded(sceneName.c_str());
	}

	void ScriptEngine::RaiseSceneLoadCompleted(uint64_t operationId, int status, const std::string& sceneName, uint64_t sceneGuid)
	{
		using Event = ScriptHostEvent;
        const auto event = status == 1 ? Event::SceneLoadSucceeded : status == -1 ? Event::SceneLoadCanceled : Event::SceneLoadFailed;
        ScriptHosts::BroadcastApplicationEvent(event, nullptr, {operationId, sceneName, sceneGuid});
		if (s_Initialized && s_Callbacks.SceneLoadCompleted)
			s_Callbacks.SceneLoadCompleted(operationId, status, sceneName.c_str(), sceneGuid);
	}

	void ScriptEngine::NotifyAssetLoadsCompleted(const uint64_t* operationIds, const uint64_t* assetIds, const int* statuses, int count) {
		if (s_Initialized && s_Callbacks.AssetLoadsCompleted && count > 0)
			s_Callbacks.AssetLoadsCompleted(operationIds, assetIds, statuses, count);
	}

	void ScriptEngine::DispatchAndroidMessage(const std::string& channel, const std::string& message) {
            ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::AndroidMessage, nullptr, {0, message, 0, channel});
            if (s_Initialized && s_Callbacks.PlatformEvent)
                s_Callbacks.PlatformEvent(3, channel.data(), static_cast<int>(channel.size()), message.data(), static_cast<int>(message.size()));
    }

	void ScriptEngine::PumpSceneLoadRequests()
	{
		std::string channel, message;
        for (int i = 0; i < 256 && Platform::PollJavaMessage(channel, message); ++i) {
            DispatchAndroidMessage(channel, message);
        }
        ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::PumpSceneLoads);
		if (s_Initialized && s_Callbacks.PumpSceneLoadRequests)
			s_Callbacks.PumpSceneLoadRequests();
	}

	void ScriptEngine::RaiseBeforeSceneUnloaded(const std::string& sceneName)
	{
		if (!sceneName.empty()) ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::BeforeSceneUnloaded, nullptr, {0, sceneName});
		if (s_Initialized && s_Callbacks.RaiseBeforeSceneUnloaded) s_Callbacks.RaiseBeforeSceneUnloaded(sceneName.c_str());
	}

	void ScriptEngine::RaiseSceneUnloaded(const std::string& sceneName)
	{
		if (!sceneName.empty()) ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::SceneUnloaded, nullptr, {0, sceneName});
		if (s_Initialized && s_Callbacks.RaiseSceneUnloaded) s_Callbacks.RaiseSceneUnloaded(sceneName.c_str());
	}

	void ScriptEngine::RaiseUiEventDispatch(Scene& scene)
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::UiDispatch, &scene);
		if (s_Initialized && s_Callbacks.RaiseUiEventDispatch) s_Callbacks.RaiseUiEventDispatch();
	}

	void ScriptEngine::RaiseWindowStateChange(WindowStateChange state)
	{
		using Event = ScriptHostEvent;
        if (s_Initialized && s_Callbacks.PlatformEvent) s_Callbacks.PlatformEvent(static_cast<int>(state), nullptr, 0, nullptr, 0);
		switch (state) {
		case WindowStateChange::Maximized: ScriptHosts::BroadcastApplicationEvent(Event::WindowMaximized); break;
		case WindowStateChange::Minimized: ScriptHosts::BroadcastApplicationEvent(Event::WindowMinimized); break;
		case WindowStateChange::Restored: ScriptHosts::BroadcastApplicationEvent(Event::WindowRestored); break;
		}
	}

	void ScriptEngine::RaiseWindowResize()
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::WindowResize);
		if (s_Initialized && s_Callbacks.RaiseWindowResize) s_Callbacks.RaiseWindowResize();
	}

	void ScriptEngine::OnPlayModeExited()
	{
		ScriptHosts::BroadcastApplicationEvent(ScriptHostEvent::NotifyPlayModeExited);
		if (s_Initialized && s_Callbacks.OnPlayModeExited) s_Callbacks.OnPlayModeExited();
        ScriptPreferences::SavePending();
		// Meshes scripts built during play would otherwise outlive the session that owns them.
#if FUNKE_WITH_RENDER
		ComputeShaders::DestroyAllRuntime();
#endif
#if FUNKE_WITH_3D
		MeshLibrary::DestroyAllRuntime();
#endif
#if FUNKE_WITH_2D
		Mesh2DLibrary::DestroyAll();
#endif
	}

	bool ScriptEngine::ResetRegisteredPlayState()
	{
		return ScriptHosts::ResetRegisteredPlayState() && ResetManagedPlayState();
	}

	void ScriptEngine::NotifyEntityDestroyed(uint64_t entityID)
	{
		if (!s_Initialized || entityID == 0 || !s_Callbacks.NotifyEntityDestroyed) return;
		s_Callbacks.NotifyEntityDestroyed(entityID);
	}

	void ScriptEngine::NotifyComponentRemoved(uint64_t entityID, uint32_t typeId)
	{
		if (!s_Initialized || entityID == 0 || !s_Callbacks.NotifyComponentRemoved) return;
		s_Callbacks.NotifyComponentRemoved(entityID, typeId);
	}

	void ScriptEngine::NotifyEntitiesDestroyed(const uint64_t* entityIDs, int count)
	{
		if (!s_Initialized || !entityIDs || count <= 0 || !s_Callbacks.NotifyEntityDestroyed) return;
		if (CanBatchEntityInvalidation() && s_Callbacks.NotifyEntitiesDestroyed
			&& s_Callbacks.NotifyEntitiesDestroyed == s_TrustedCallbacks.NotifyEntitiesDestroyed) {
			s_Callbacks.NotifyEntitiesDestroyed(entityIDs, count);
			return;
		}
		for (int i = 0; i < count; ++i) NotifyEntityDestroyed(entityIDs[i]);
	}

	void ScriptEngine::NotifyComponentsRemoved(const uint64_t* entityIDs, int count, uint32_t typeId)
	{
		if (!s_Initialized || !entityIDs || count <= 0 || !s_Callbacks.NotifyComponentRemoved) return;
		if (CanBatchComponentInvalidation() && s_Callbacks.NotifyComponentsRemoved
			&& s_Callbacks.NotifyComponentsRemoved == s_TrustedCallbacks.NotifyComponentsRemoved) {
			s_Callbacks.NotifyComponentsRemoved(entityIDs, count, typeId);
			return;
		}
		for (int i = 0; i < count; ++i) NotifyComponentRemoved(entityIDs[i], typeId);
	}

	bool ScriptEngine::CanBatchEntityInvalidation()
	{
		return !s_Initialized || !s_Callbacks.NotifyEntityDestroyed
			|| s_Callbacks.NotifyEntityDestroyed == s_TrustedCallbacks.NotifyEntityDestroyed;
	}

	bool ScriptEngine::CanBatchComponentInvalidation()
	{
		return !s_Initialized || !s_Callbacks.NotifyComponentRemoved
			|| s_Callbacks.NotifyComponentRemoved == s_TrustedCallbacks.NotifyComponentRemoved;
	}

	uint32_t ScriptEngine::CreateSceneSystemInstance(const std::string& className, const std::string& sceneName, Scene* owner)
	{
		if (ScriptHosts::IsSystemAsset(className, false)) return ScriptHosts::CreateSystem(className, owner, false);
		if (!s_Initialized || !s_Callbacks.CreateSceneSystemInstance) return 0;
		return static_cast<uint32_t>(s_Callbacks.CreateSceneSystemInstance(className.c_str(), sceneName.c_str()));
	}

	void ScriptEngine::DestroySceneSystemInstance(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::ReleaseSystem(handle);
		if (handle == 0 || !s_Callbacks.DestroySceneSystemInstance) return;
		s_Callbacks.DestroySceneSystemInstance(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemStart(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Start);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemStart) return;
		s_Callbacks.InvokeSceneSystemStart(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemUpdate(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Update);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemUpdate) return;
		s_Callbacks.InvokeSceneSystemUpdate(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemEnable(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Enable);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemEnable) return;
		s_Callbacks.InvokeSceneSystemEnable(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemDisable(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Disable);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemDisable) return;
		s_Callbacks.InvokeSceneSystemDisable(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemDestroy(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Destroy);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemDestroy) return;
		s_Callbacks.InvokeSceneSystemDestroy(static_cast<int32_t>(handle));
	}

	bool ScriptEngine::SceneSystemClassExists(const std::string& className)
	{
		if (ScriptHosts::IsSystemAsset(className, false)) return true;
		if (!s_Initialized || !s_Callbacks.SceneSystemClassExists) return false;
		return s_Callbacks.SceneSystemClassExists(className.c_str()) != 0;
	}

	void ScriptEngine::InitializeGlobalSystems(const std::vector<std::string>& classNames)
	{
		const bool managedReady = s_Initialized && s_HasUserAssembly && s_Callbacks.CreateGlobalSystemInstance;

		for (const std::string& className : classNames)
		{
			if (className.empty()) {
				continue;
			}

			const auto existing = std::find_if(s_GlobalSystems.begin(), s_GlobalSystems.end(),
				[&className](const GlobalSystemInstance& instance) { return ManagedTypeNamesMatch(instance.ClassName, className); });
			if (existing != s_GlobalSystems.end()) {
				continue;
			}

			if (ScriptHosts::IsSystemAsset(className, true)) {
				if (auto handle = ScriptHosts::CreateSystem(className, nullptr, true)) {
					s_GlobalSystems.push_back({className, handle, true});
					ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Enable);
					ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Start);
				}
				continue;
			}
			if (!managedReady) continue;
			if (!GlobalSystemClassExists(className)) {
				FNK_CORE_WARN_TAG("ScriptEngine", "GlobalSystem '{}' was registered but no matching class was found", className);
				continue;
			}

			uint32_t handle = static_cast<uint32_t>(s_Callbacks.CreateGlobalSystemInstance(className.c_str()));
			if (handle == 0) {
				FNK_CORE_ERROR_TAG("ScriptEngine", "Failed to create GlobalSystem '{}'", className);
				continue;
			}

			s_GlobalSystems.push_back({ className, handle, true });
			if (s_Callbacks.InvokeGlobalSystemEnable) {
				s_Callbacks.InvokeGlobalSystemEnable(static_cast<int32_t>(handle));
			}
			if (s_Callbacks.InvokeGlobalSystemInitialize) {
				s_Callbacks.InvokeGlobalSystemInitialize(static_cast<int32_t>(handle));
			}
		}
	}

    size_t ScriptEngine::GetEnabledGlobalSystemCount() {
        size_t count = 0;
        for (const auto& instance : s_GlobalSystems) if (instance.Handle != 0 && instance.Enabled) ++count;
        return count;
    }

	void ScriptEngine::UpdateGlobalSystems()
	{
		// Runs before the scene systems, so a UI write here must not be skipped by the layout gate.
#if FUNKE_WITH_RENDER
#endif
		for (const auto& instance : s_GlobalSystems)
		{
			if (instance.Handle != 0 && instance.Enabled) {
				if (ScriptHosts::IsSystemHandle(instance.Handle)) ScriptHosts::InvokeSystem(instance.Handle, ScriptHostEvent::Update);
				else if (s_Initialized && s_Callbacks.InvokeGlobalSystemUpdate) s_Callbacks.InvokeGlobalSystemUpdate(static_cast<int32_t>(instance.Handle));
			}
		}
	}

	void ScriptEngine::ShutdownGlobalSystems()
	{
		auto instances = std::exchange(s_GlobalSystems, {});
		for (const auto& instance : instances) {
			if (ScriptHosts::IsSystemHandle(instance.Handle)) {
				if (instance.Enabled) ScriptHosts::InvokeSystem(instance.Handle, ScriptHostEvent::Disable);
				ScriptHosts::ReleaseSystem(instance.Handle);
			} else if (instance.Handle && s_Callbacks.DestroyGlobalSystemInstance) {
				if (s_Callbacks.InvokeGlobalSystemDisable) s_Callbacks.InvokeGlobalSystemDisable(static_cast<int32_t>(instance.Handle));
				s_Callbacks.DestroyGlobalSystemInstance(static_cast<int32_t>(instance.Handle));
			}
		}
	}

	void ScriptEngine::SetGlobalSystemEnabled(const std::string& className, bool enabled)
	{
		auto it = std::find_if(s_GlobalSystems.begin(), s_GlobalSystems.end(),
			[&className](const GlobalSystemInstance& instance) { return ManagedTypeNamesMatch(instance.ClassName, className); });
		if (it == s_GlobalSystems.end() || it->Handle == 0) return;
		if (it->Enabled == enabled) return;

		it->Enabled = enabled;
		if (ScriptHosts::IsSystemHandle(it->Handle)) {
			return ScriptHosts::InvokeSystem(it->Handle, enabled ? ScriptHostEvent::Enable : ScriptHostEvent::Disable);
		}

		if (enabled) {
			if (s_Callbacks.InvokeGlobalSystemEnable) {
				s_Callbacks.InvokeGlobalSystemEnable(static_cast<int32_t>(it->Handle));
			}
		}
		else if (s_Callbacks.InvokeGlobalSystemDisable) {
			s_Callbacks.InvokeGlobalSystemDisable(static_cast<int32_t>(it->Handle));
		}
	}

	bool ScriptEngine::GlobalSystemClassExists(const std::string& className)
	{
		if (ScriptHosts::IsSystemAsset(className, true)) return true;
		if (!s_Initialized || !s_Callbacks.GlobalSystemClassExists) return false;
		return s_Callbacks.GlobalSystemClassExists(className.c_str()) != 0;
	}

	void ScriptEngine::InvokeAwake(uint32_t handle)
	{
		if (handle == 0 || !s_Callbacks.InvokeAwake) return;
		s_Callbacks.InvokeAwake(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemAwake(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Awake);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemAwake) return;
		s_Callbacks.InvokeSceneSystemAwake(static_cast<int32_t>(handle));
	}

	void ScriptEngine::InvokeSceneSystemFixedUpdate(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::InvokeSystem(handle, ScriptHostEvent::FixedUpdate);
		if (handle == 0 || !s_Callbacks.InvokeSceneSystemFixedUpdate) return;
		s_Callbacks.InvokeSceneSystemFixedUpdate(static_cast<int32_t>(handle));
	}

	void ScriptEngine::FixedUpdateGlobalSystems()
	{
		for (const auto& instance : s_GlobalSystems)
		{
			if (instance.Handle != 0 && instance.Enabled) {
				if (ScriptHosts::IsSystemHandle(instance.Handle)) ScriptHosts::InvokeSystem(instance.Handle, ScriptHostEvent::FixedUpdate);
				else if (s_Initialized && s_Callbacks.InvokeGlobalSystemFixedUpdate) s_Callbacks.InvokeGlobalSystemFixedUpdate(static_cast<int32_t>(instance.Handle));
			}
		}
	}

	const char* ScriptEngine::GetSceneSystemFields(uint32_t handle)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::SystemFields(handle);
		if (handle == 0 || !s_Callbacks.GetSceneSystemFields) return "[]";
		return s_Callbacks.GetSceneSystemFields(static_cast<int32_t>(handle));
	}

	void ScriptEngine::SetSceneSystemField(uint32_t handle, const char* fieldName, const char* value)
	{
		if (ScriptHosts::IsSystemHandle(handle)) return ScriptHosts::SetSystemField(handle, fieldName, value);
		if (handle == 0 || !s_Callbacks.SetSceneSystemField) return;
		s_Callbacks.SetSceneSystemField(static_cast<int32_t>(handle), fieldName, value);
	}

	int ScriptEngine::CreateDataAssetInstance(const std::string& typeName, uint64_t guid)
	{
		if (ScriptHosts::OwnsTypeName(typeName)) return ScriptHosts::CreateDataAsset(typeName, guid);
		if (!s_Initialized || !s_Callbacks.CreateDataAssetInstance) return 0;
		return s_Callbacks.CreateDataAssetInstance(typeName.c_str(), guid);
	}

	void ScriptEngine::DestroyDataAssetInstance(uint64_t guid)
	{
		if (ScriptHosts::HasDataAsset(guid)) return ScriptHosts::DestroyDataAsset(guid);
		if (!s_Callbacks.DestroyDataAssetInstance) return;
		s_Callbacks.DestroyDataAssetInstance(guid);
	}

	const char* ScriptEngine::GetDataAssetFields(uint64_t guid)
	{
		if (ScriptHosts::HasDataAsset(guid)) {
            static thread_local std::string fields;
            fields = ScriptHosts::GetDataAssetFields(guid);
            return fields.c_str();
        }
		if (guid == 0 || !s_Callbacks.GetDataAssetFields) return nullptr;
		return s_Callbacks.GetDataAssetFields(guid);
	}

	void ScriptEngine::SetDataAssetField(uint64_t guid, const char* fieldName, const char* value)
	{
		if (ScriptHosts::HasDataAsset(guid)) return ScriptHosts::SetDataAssetField(guid, fieldName, value);
		if (guid == 0 || !s_Callbacks.SetDataAssetField) return;
		s_Callbacks.SetDataAssetField(guid, fieldName, value);
	}

	bool ScriptEngine::DataAssetClassExists(const std::string& typeName)
	{
		if (ScriptHosts::OwnsTypeName(typeName)) return ScriptHosts::HasDataAssetClass(typeName);
		if (!s_Initialized || !s_Callbacks.DataAssetClassExists) return false;
		return s_Callbacks.DataAssetClassExists(typeName.c_str()) != 0;
	}

	int ScriptEngine::GetDataAssetTypes(char* outBuffer, int capacity)
	{
        std::string managed;
        if (s_Initialized && s_Callbacks.GetDataAssetTypes) {
            const int required = s_Callbacks.GetDataAssetTypes(nullptr, 0);
            if (required > 0) {
                managed.resize(required);
                s_Callbacks.GetDataAssetTypes(managed.data(), required);
                managed.resize(std::strlen(managed.c_str()));
            }
        }
        const auto types = ScriptHosts::AppendDataAssetTypes(managed);
        const int size = static_cast<int>(types.size());
        if (!outBuffer || capacity <= size) {
            if (outBuffer && capacity > 0) outBuffer[0] = 0;
            return size + 1;
        }
        std::memcpy(outBuffer, types.c_str(), size + 1);
        return size;
	}

	std::string ScriptEngine::GetEditorWindowTypes()
	{
		if (!s_Initialized || !s_Callbacks.GetEditorWindowTypes) return ScriptHosts::AppendEditorWindowTypes("[]");
		std::string buffer(4096, '\0');
		int needed = s_Callbacks.GetEditorWindowTypes(buffer.data(), static_cast<int>(buffer.size()));
		if (needed > static_cast<int>(buffer.size())) {
			buffer.assign(static_cast<size_t>(needed), '\0');
			needed = s_Callbacks.GetEditorWindowTypes(buffer.data(), static_cast<int>(buffer.size()));
		}
		buffer.resize(std::strlen(buffer.c_str()));
		return ScriptHosts::AppendEditorWindowTypes(buffer);
	}

	std::string ScriptEngine::GetPackageScriptTypes()
	{
		if (!s_Initialized || !s_Callbacks.GetPackageScriptTypes) return "[]";
		std::string buffer(4096, '\0');
		int needed = s_Callbacks.GetPackageScriptTypes(buffer.data(), static_cast<int>(buffer.size()));
		if (needed > static_cast<int>(buffer.size())) {
			buffer.assign(static_cast<size_t>(needed), '\0');
			needed = s_Callbacks.GetPackageScriptTypes(buffer.data(), static_cast<int>(buffer.size()));
		}
		buffer.resize(std::strlen(buffer.c_str()));
		return buffer.empty() ? "[]" : buffer;
	}

	int ScriptEngine::DrawEditorWindow(const char* typeName)
	{
		if (typeName && ScriptHosts::OwnsTypeName(typeName)) return ScriptHosts::DrawEditorWindow(typeName);
		if (!s_Initialized || !s_Callbacks.DrawEditorWindow || !typeName) return 0;
		return s_Callbacks.DrawEditorWindow(typeName);
	}

	void ScriptEngine::CloseEditorWindow(const char* typeName)
	{
		if (typeName && ScriptHosts::OwnsTypeName(typeName)) return ScriptHosts::CloseEditorWindow(typeName);
		if (s_Initialized && s_Callbacks.CloseEditorWindow && typeName) s_Callbacks.CloseEditorWindow(typeName);
	}

	std::string ScriptEngine::GetDevCommands()
	{
		if (!s_Initialized || !s_Callbacks.GetDevCommands) return "[]";
		std::string buffer(4096, '\0');
		int needed = s_Callbacks.GetDevCommands(buffer.data(), static_cast<int>(buffer.size()));
		if (needed > static_cast<int>(buffer.size())) {
			buffer.assign(static_cast<size_t>(needed), '\0');
			needed = s_Callbacks.GetDevCommands(buffer.data(), static_cast<int>(buffer.size()));
		}
		buffer.resize(std::strlen(buffer.c_str()));
		return buffer.empty() ? "[]" : buffer;
	}

	int ScriptEngine::ExecuteDevCommand(const std::string& command, std::string& outOutput)
	{
		outOutput.clear();
		if (!s_Initialized || !s_Callbacks.ExecuteDevCommand) return 0;
		std::string buffer(command == "test.script-errors" ? 256 * 1024 : 16 * 1024, '\0');
		const int status = s_Callbacks.ExecuteDevCommand(command.c_str(), buffer.data(), static_cast<int>(buffer.size()));
		buffer.resize(std::strlen(buffer.c_str()));
		outOutput = std::move(buffer);
		return status;
	}

	void ScriptEngine::PumpCoroutinesUpdate(float deltaTime)
	{
		ScriptHosts::PumpCoroutines(false, deltaTime);
		if (s_Initialized && s_Callbacks.PumpCoroutinesUpdate) s_Callbacks.PumpCoroutinesUpdate(deltaTime);
	}

	void ScriptEngine::PumpCoroutinesFixedUpdate()
	{
		ScriptHosts::PumpCoroutines(true, 0.0f);
		if (s_Initialized && s_Callbacks.PumpCoroutinesFixedUpdate) s_Callbacks.PumpCoroutinesFixedUpdate();
	}

#if !FUNKE_WITH_CSHARP
	// Without the C# host (ManagedScriptRuntime.cpp) no runtime starts and nothing holds script resources.
	void ScriptEngine::PrewarmRuntime(const std::filesystem::path&) {}
	bool ScriptEngine::IsPrewarmFinished() { return true; }
	void ScriptEngine::FinishPrewarm() {}
	void ScriptEngine::LoadCoreAssembly(const std::string&) { Init(); }
	bool ScriptEngine::LoadUserAssembly(const std::string&) { return false; }
	bool ScriptEngine::PrepareUserAssembly(const std::string&) { return false; }
	bool ScriptEngine::ReloadAssemblies() { return false; }
	void ScriptEngine::DiscardPreparedAssembly() {}
	const std::string& ScriptEngine::GetLastAssemblyError()
	{
		static const std::string error = "This engine build has no C# host.";
		return error;
	}
	bool ScriptEngine::PrepareResourceRelease(bool, bool) { return true; }
	void ScriptEngine::ResumeResourceScope(bool) {}
	bool ScriptEngine::CaptureReloadState() { return true; }
	void ScriptEngine::ClearReloadState() {}
	bool ScriptEngine::ResetManagedPlayState() { return true; }
	void ScriptEngine::ResetManagedRuntime() {}
	void* ScriptEngine::GetCoreEntryPoint(const std::filesystem::path&, std::string_view, std::string_view) { return nullptr; }
	void* ScriptEngine::GetUnmanagedEntryPoint(const std::filesystem::path&, std::string_view, std::string_view, std::string_view) { return nullptr; }
	uint32_t ScriptEngine::CreateScriptInstance(const std::string&, EntityHandle) { return 0; }
#endif

} // namespace Funke

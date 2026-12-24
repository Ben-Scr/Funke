#pragma once
#include "Core/Export.hpp"
#include "Collections/Vec2.hpp"
#include "Scene/EntityHandle.hpp"
#include "Scripting/ScriptRuntimeHost.hpp"
#include "Scripting/ScriptGlue.hpp"
#include <cstddef>
#include <string>
#include <cstdint>
#include <memory>
#include <vector>

namespace Funke {

	class Scene;
	struct WorldOriginShift;
	class ScriptInstance;

	// What the engine and the editor call on scripts of every language. Lifecycle, input and scene events, systems, data
	// assets and editor windows go to every host in ScriptHosts and to C# through s_Callbacks, which stays empty until a
	// runtime runs. Loading assemblies and creating C# instances live in ManagedScriptRuntime.cpp.
	class FUNKE_API ScriptEngine {
	public:
		static void Init();
		static void Shutdown();
		static bool IsInitialized();

		static void LoadCoreAssembly(const std::string& path);
		// Starts the .NET runtime and loads ScriptCore on another thread, so a later LoadCoreAssembly only has to
		// connect them. Runs no script code; Shutdown waits for it.
		static void PrewarmRuntime(const std::filesystem::path& core);
		static bool IsPrewarmFinished();
		static bool LoadUserAssembly(const std::string& path);
		static bool PrepareUserAssembly(const std::string& path = {});
		static bool PrepareResourceRelease(bool playOnly, bool waitForCompletion = false);
		static void ResumeResourceScope(bool playOnly);
		static const std::string& GetLastAssemblyError();
		static bool HasUserAssembly();
		// Live scenes must use ScriptSystem::ReloadManagedAssemblies() to retire handles before a successful swap.
		static bool ReloadAssemblies();
		static void SnapshotDynamicComponentsForScene(Scene& scene);
		static std::size_t RestoreDynamicComponentsForScene(Scene& scene);

		static void SetScene(Scene* scene);
		static Scene* GetScene();

		// ── Instance management ────────────────────────────────────────
		static uint32_t CreateScriptInstance(const std::string& className, EntityHandle entity);
		// True once after CreateScriptInstance put an instance off because the outgoing copy of the scene still owned it.
		static bool TakeDeferredInstances();
		static void DestroyScriptInstance(uint32_t handle);
		static void InvokeOnDestroy(uint32_t handle);
		static void InvokeOnDisable(uint32_t handle);
		static bool ClassExists(const std::string& className);
		static bool ManagedTypeNamesMatch(const std::string& left, const std::string& right);
		static std::string ResolveManagedTypeName(const std::string& className);

		static void RaiseApplicationStart();
		static void RaiseApplicationPaused();
		static void RaiseApplicationQuit();
		static void RaiseFocusChanged(bool focused);
		static void RaiseKeyDown(int key);
		static void RaiseKeyUp(int key);
		static void RaiseEnterChar(uint32_t codepoint);
		static void RaiseMouseDown(int button);
		static void RaiseMouseUp(int button);
		static void RaiseMouseScroll(float delta);
		static void RaiseMouseMove(float x, float y);
		static void RaiseGamepadConnection(bool connected, uint32_t instanceId, int slot);
		static void RaiseBeforeSceneLoaded(const std::string& sceneName);
		static void RaiseSceneLoaded(const std::string& sceneName);
		static void RaiseSceneLoadCompleted(uint64_t operationId, int status, const std::string& sceneName, uint64_t sceneGuid);
		static void PumpSceneLoadRequests();
        static void DispatchAndroidMessage(const std::string& channel, const std::string& message);
		static void NotifyAssetLoadsCompleted(const uint64_t* operationIds, const uint64_t* assetIds, const int* statuses, int count);
		static void RaiseBeforeSceneUnloaded(const std::string& sceneName);
		static void RaiseSceneUnloaded(const std::string& sceneName);
		static void RaiseUiEventDispatch(Scene& scene);
		// Fired by Application::DispatchEvent on WindowResizeEvent — the
		// managed `Funke.Window.Resized` event runs same-frame as the window's
		// framebuffer-size callback.
		static void RaiseWindowResize();
		enum class WindowStateChange { Maximized, Minimized, Restored };
		static void RaiseWindowStateChange(WindowStateChange state);

		// Strips static-event subscribers from the user assembly; safe to call from runtime (no-op when uninitialized).
		static void OnPlayModeExited();
		static bool ResetRegisteredPlayState();
		static bool CaptureReloadState();
		static void ClearReloadState();
		static void DiscardPreparedAssembly();

		// Native→managed: drop cached C# component wrappers for a destroyed entity (UUID). No-op when scripting is uninitialized.
		static void NotifyEntityDestroyed(uint64_t entityID);
		static void NotifyComponentRemoved(uint64_t entityID, uint32_t typeId);
		static void NotifyEntitiesDestroyed(const uint64_t* entityIDs, int count);
		static void NotifyComponentsRemoved(const uint64_t* entityIDs, int count, uint32_t typeId);
		static bool CanBatchEntityInvalidation();
		static bool CanBatchComponentInvalidation();

		// The player's language choice from the active scripting preference store.
		static std::string GetSavedLanguage();
		// Notifies scripting hosts that the active game language changed.
		static void RaiseLanguageChanged();
		// WorldOrigin.Shifted in C#, after everything moved.
		static void RaiseWorldOriginShifted(const WorldOriginShift& shift);
		// Bytes on the garbage-collected heap and committed for it. False while no C# host runs.
		static bool TryGetManagedMemory(uint64_t& outHeapBytes, uint64_t& outCommittedBytes);

		static uint32_t CreateSceneSystemInstance(const std::string& className, const std::string& sceneName, Scene* owner = nullptr);
		static void DestroySceneSystemInstance(uint32_t handle);
		static void InvokeSceneSystemStart(uint32_t handle);
		static void InvokeSceneSystemUpdate(uint32_t handle);
		static void InvokeSceneSystemEnable(uint32_t handle);
		static void InvokeSceneSystemDisable(uint32_t handle);
		static void InvokeSceneSystemDestroy(uint32_t handle);
		static bool SceneSystemClassExists(const std::string& className);

		static void InitializeGlobalSystems(const std::vector<std::string>& classNames);
		static void UpdateGlobalSystems();
        static size_t GetEnabledGlobalSystemCount();
		static void FixedUpdateGlobalSystems();
		static void ShutdownGlobalSystems();
		static void SetGlobalSystemEnabled(const std::string& className, bool enabled);
		static bool GlobalSystemClassExists(const std::string& className);

		// ── New lifecycle thunks (appended for binary compat) ──
		static void InvokeAwake(uint32_t handle);
		static void InvokeSceneSystemAwake(uint32_t handle);
		static void InvokeSceneSystemFixedUpdate(uint32_t handle);

		// Returns JSON array of [ShowInEditor] fields; pointer valid until the next field accessor call.
		static const char* GetSceneSystemFields(uint32_t handle);
		static void SetSceneSystemField(uint32_t handle, const char* fieldName, const char* value);

		// ── DataAsset ──
		// Standalone data-asset instances are keyed by asset GUID. Driven by DataAssetManager (load/save/reload) and the editor inspector.
		static int  CreateDataAssetInstance(const std::string& typeName, uint64_t guid);
		static void DestroyDataAssetInstance(uint64_t guid);
		static const char* GetDataAssetFields(uint64_t guid);
		static void SetDataAssetField(uint64_t guid, const char* fieldName, const char* value);
		static bool DataAssetClassExists(const std::string& typeName);
		static int  GetDataAssetTypes(char* outBuffer, int capacity);

		// C# EditorWindow classes (see ManagedCallbacks): JSON list, draw one by type name, close it.
		static std::string GetEditorWindowTypes();
		static int  DrawEditorWindow(const char* typeName);
		static void CloseEditorWindow(const char* typeName);

		// Scripts, components and systems in package assemblies (see ManagedCallbacks); "[]" before a game assembly loaded.
		static std::string GetPackageScriptTypes();

		// C# dev console commands (see ManagedCallbacks): JSON list; run one, 0 not found / 1 ok / 2 failed.
		static std::string GetDevCommands();
		static int  ExecuteDevCommand(const std::string& command, std::string& outOutput);

		static void PumpCoroutinesUpdate(float deltaTime);
		static void PumpCoroutinesFixedUpdate();

		static const ManagedCallbacks& GetCallbacks() { return s_Callbacks; }

		// Resolves an [UnmanagedCallersOnly] method of another assembly on the running runtime; null before LoadCoreAssembly.
		static void* GetCoreEntryPoint(const std::filesystem::path& core, std::string_view typeName, std::string_view methodName);
		static void* GetUnmanagedEntryPoint(const std::filesystem::path& assemblyPath, std::string_view assemblyName,
			std::string_view typeName, std::string_view methodName);

		struct GlobalSystemInstance {
			std::string ClassName;
			uint32_t Handle = 0;
			bool Enabled = true;
		};

	private:
		static bool s_Initialized;
		static Scene* s_CurrentScene;
		static bool s_DeferredInstances;
		static std::string s_CoreAssemblyPath;
		static std::string s_UserAssemblyPath;
		static bool s_HasUserAssembly;
		static std::vector<GlobalSystemInstance> s_GlobalSystems;

		static void FinishPrewarm();
		// Created on first LoadCoreAssembly; a runtime boots once per process and is never torn down.
		static std::unique_ptr<ScriptRuntimeHost> s_Host;
		static ManagedCallbacks s_Callbacks;
		// The table as ScriptCore delivered it; a test that replaces a callback in s_Callbacks turns batching off.
		static ManagedCallbacks s_TrustedCallbacks;

		static void ResetManagedRuntime();
		static bool ResetManagedPlayState();
	};

} // namespace Funke

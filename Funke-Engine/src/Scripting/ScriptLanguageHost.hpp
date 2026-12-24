#pragma once

#include "Core/EngineModules.hpp"
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"
#include "Scripting/ScriptType.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Funke {
	class Scene;
	class ScriptInstance;
	class ScriptSystem;
	struct ScriptComponent;
	struct DevCommandInfo;
	struct DevCommandResult;

	// What the script core tells a language host. Values are only ever compared, never serialized.
	enum class ScriptHostEvent {
		Update, FixedUpdate, Enable, Disable, Destroy,
		CollisionEnter2D, CollisionStay2D, CollisionExit2D, TriggerEnter2D, TriggerStay2D, TriggerExit2D,
		CollisionEnter3D, CollisionStay3D, CollisionExit3D, TriggerEnter3D, TriggerStay3D, TriggerExit3D,
		ApplicationStart, ApplicationPaused, ApplicationQuit, FocusGained, FocusLost, Inspect, ApplyField, Awake, Start, PumpUpdate, PumpFixed, ReleaseSystemState, CancelCoroutines,
		NotifyStarted, NotifyPaused, NotifyQuitting, NotifyPlayModeExited, WindowResize, WindowFocusGained, WindowFocusLost, WindowMaximized, WindowMinimized, WindowRestored, UiDispatch,
		InputKeyDown, InputKeyUp, InputCharEntered, InputMouseDown, InputMouseUp, InputMouseScroll, InputMouseMove,
		BeforeSceneLoaded, SceneLoaded, BeforeSceneUnloaded, SceneUnloaded,
		SceneLoadSucceeded, SceneLoadFailed, SceneLoadCanceled, PumpSceneLoads, LogMessage, LanguageChanged, AndroidMessage, EditorWindowOpen, EditorWindowDraw, EditorWindowClose, DevCommand, CaptureReloadState, ResetPlayState
	};

	struct ScriptHostEventData {
		uint64_t Argument = 0;
		std::string Text;
		uint64_t Extra = 0;
		std::string Channel;
	};

	struct ScriptHostContact {
		uint64_t Other = 0, A = 0, B = 0;
		float X = 0, Y = 0, Z = 0;
		float NormalX = 0, NormalY = 0, NormalZ = 0;
		// The entity receiving the callback, as scripts see it. Last, so positional initializers keep their meaning.
		uint64_t Self = 0;
		// 2D: the entities whose colliders touched, on Self's side and on Other's (a child collider of a compound
		// body, else Self/Other themselves).
		uint64_t SelfCollider = 0, OtherCollider = 0;
		// 3D: velocity of Other relative to Self when the contact began, before the impact.
		float RelativeVelocityX = 0, RelativeVelocityY = 0, RelativeVelocityZ = 0;
	};

	// Reads one field of a managed component for a host that mirrors C# components (schema from ScriptCore).
	using ScriptManagedFieldAccess = const char* (*)(uint64_t, const char*, const char*, const char*);

	// One script language. ScriptSystem only schedules: which script gets which event in which order; what a
	// language does with it lives in its host, so a build can leave a language out. Main thread unless a member
	// says otherwise.
	//
	// Two kinds of host exist. A dispatch-style host (Bolt) keeps its own state per script and only needs
	// Dispatch; the defaults below are written for it. A host with one backing object per ScriptInstance (C#,
	// native C++) also creates, wakes and tears those objects down and overrides the instance hooks.
	class FUNKE_API ScriptLanguageHost {
	public:
		virtual ~ScriptLanguageHost() = default;

		// The ScriptInstance type this host runs, and the project module that switches it on (none: always on).
		virtual ScriptType GetScriptType() const = 0;
		virtual std::optional<EngineModule> GetModule() const = 0;

		virtual void Shutdown() {}
		// Tooling files (project manifest, API declarations) for a project that enables the language.
		virtual void EnsureEditorProject(const std::filesystem::path& /*projectRoot*/) {}

		// Start-up ahead of the first scene; StartRuntime works without either. PrewarmRuntime begins slow runtime
		// work on another thread while the window and renderer start. PreloadProgram loads the built program while a
		// splash is on screen (false: not ready yet, ask again next frame); no script or system may run there.
		virtual void PrewarmRuntime() {}
		virtual bool PreloadProgram() { return true; }

		// Script system lifecycle. The first scene with scripts starts every runtime, then every project's
		// tooling (libraries, file watchers), then wakes its scripts; later scenes only wake theirs.
		virtual void StartRuntime(Scene& /*scene*/) {}
		virtual void StartProject(ScriptSystem& /*system*/) {}
		virtual void AwakeScene(Scene& /*scene*/, bool /*firstScene*/) {}
		// After the scene replaced one with the same entity ids: wakes the scripts AwakeScene had to put off.
		virtual void AwakeDeferredScripts(Scene& /*scene*/) {}
		// Default: OnDestroy for every instance of this host in the scene.
		virtual void TeardownScene(Scene& scene);

		// Rebuilds the host runs as background tasks (C#, native). Polled once per frame by one ScriptSystem.
		virtual void PollSourceChanges(ScriptSystem& /*system*/) {}
		virtual void FinishRebuilds(ScriptSystem& /*system*/) {}
		virtual void RequestRebuild(ScriptSystem& /*system*/) {}
		// Loads the language's built program again without compiling (a package brought a new assembly).
		virtual bool ReloadProgram() { return false; }
		virtual bool HasPendingRebuild() const { return false; }
		virtual std::optional<std::chrono::steady_clock::time_point> GetRunningRebuildStart() const { return std::nullopt; }

		// Hosts with a backing object per ScriptInstance. TryCreateInstance runs no user callbacks and returns
		// whether the instance now has its object; a script of unknown language is offered to the hosts in
		// registration order. OnInstanceCreated applies field values and wakes it; it nulls `instance` when user
		// code removed the script.
		virtual bool AdoptsUnknownScripts() const { return false; }
		virtual bool TryCreateInstance(Scene& /*scene*/, EntityHandle /*entity*/, ScriptInstance& /*instance*/) { return false; }
		virtual void OnInstanceCreated(Scene& /*scene*/, EntityHandle /*entity*/, ScriptComponent& /*scripts*/, ScriptInstance*& /*instance*/) {}
		// Default: Enable or Disable through Dispatch (not in the editor outside Play mode).
		virtual void SetInstanceEnabled(Scene& scene, EntityHandle entity, ScriptComponent& scripts, ScriptInstance& instance,
			bool enabled, bool createMissing);
		// Called before the instance leaves its entity; the returned function tears it down afterwards. Default: Destroy through Dispatch.
		virtual std::function<void(Scene&, EntityHandle)> PrepareRemoval(const ScriptInstance& instance);
		// A subtree instantiated during play: first every host creates its instances (default: Enable through
		// Dispatch), then every host wakes the ones it created.
		virtual void CreateInstancesNow(Scene& scene, std::span<const EntityHandle> entities);
		virtual void AwakeCreatedInstances(Scene& /*scene*/) {}

		// Entity scripts. Update, FixedUpdate and the collision events reach every host through Dispatch.
		virtual void Dispatch(ScriptInstance& /*instance*/, EntityHandle /*entity*/, ScriptHostEvent /*event*/,
			const ScriptHostContact& /*contact*/) {}
		virtual void BroadcastApplicationEvent(ScriptHostEvent /*event*/, Scene* /*source*/, const ScriptHostEventData& /*data*/) {}
		virtual void PumpCoroutines(bool /*fixed*/, float /*deltaTime*/) {}
		virtual bool ResetRegisteredPlayState() { return true; }
		// Native ECS structs declared in scripts; called whenever scenes or the component registry change.
		virtual void RegisterNativeStructs() {}
		virtual void UpdateManagedComponents(const char* /*schema*/, ScriptManagedFieldAccess /*access*/,
			const std::filesystem::path& /*projectRoot*/) {}

		// Scene and global systems. A handle with the host bit set belongs to a language host.
		virtual bool IsSystemAsset(const std::string& /*identity*/, bool /*global*/) { return false; }
		virtual uint32_t CreateSystem(const std::string& /*identity*/, Scene* /*owner*/, bool /*global*/) { return 0; }
		virtual bool OwnsSystemHandle(uint32_t /*handle*/) const { return false; }
		virtual void InvokeSystem(uint32_t /*handle*/, ScriptHostEvent /*event*/, Scene* /*source*/, const ScriptHostEventData& /*data*/) {}
		virtual void ReleaseSystem(uint32_t /*handle*/) {}
		virtual void BroadcastSystems(ScriptHostEvent /*event*/) {}
		virtual const char* SystemFields(uint32_t /*handle*/) { return "[]"; }
		virtual void SetSystemField(uint32_t /*handle*/, const char* /*name*/, const char* /*value*/) {}

		// Data assets and editor windows. A type name carries the host's prefix, e.g. "bolt:Name".
		virtual bool OwnsTypeName(std::string_view /*typeName*/) const { return false; }
		virtual bool HasDataAssetClass(const std::string& /*typeName*/) { return false; }
		virtual bool CreateDataAsset(const std::string& /*typeName*/, uint64_t /*guid*/) { return false; }
		virtual bool HasDataAsset(uint64_t /*guid*/) { return false; }
		virtual void DestroyDataAsset(uint64_t /*guid*/) {}
		virtual std::string GetDataAssetFields(uint64_t /*guid*/) { return "[]"; }
		virtual void SetDataAssetField(uint64_t /*guid*/, const char* /*key*/, const char* /*value*/) {}
		// Both take the JSON list collected so far and return it with this host's types added.
		virtual std::string AppendDataAssetTypes(const std::string& types) { return types; }
		virtual std::string AppendEditorWindowTypes(const std::string& types) { return types; }
		virtual int DrawEditorWindow(std::string_view /*typeName*/) { return 0; }
		virtual void CloseEditorWindow(std::string_view /*typeName*/) {}

		// Developer console. Status::NotFound when the command is not this host's.
		virtual DevCommandResult ExecuteDevCommand(const std::string& name, const std::vector<std::string>& args);
		virtual void AppendDevCommands(std::vector<DevCommandInfo>& /*commands*/) {}

		// Hot reload in the editor and Development players.
		virtual bool QueueChangedScripts(bool /*force*/) { return false; }
		virtual bool ReloadQueuedScripts() { return false; }
		virtual std::string RebuildErrors() { return {}; }
		// Compiler warnings of the last rebuild (analyzer FNK warnings included), one per line.
		virtual std::string RebuildWarnings() { return {}; }
	};

	// Every language host compiled into this build. The functions fan a call out to all hosts or route it
	// to the one that owns the handle, asset or type name; with no host they do nothing.
	namespace ScriptHosts {
		using Event = ScriptHostEvent;
		using EventData = ScriptHostEventData;
		using Contact = ScriptHostContact;

		// System handles of language hosts have this bit set; managed handles never do.
		inline constexpr uint32_t k_HostSystemHandleBit = 0x80000000u;
		inline bool IsSystemHandle(uint32_t handle) { return (handle & k_HostSystemHandleBit) != 0; }

		FUNKE_API void Register(ScriptLanguageHost& host);
		// For hosts that live shorter than the process (packages, tests).
		FUNKE_API void Unregister(ScriptLanguageHost& host);
		FUNKE_API std::span<ScriptLanguageHost* const> All();
		// Null for a language this build leaves out.
		FUNKE_API ScriptLanguageHost* Find(ScriptType type);

		FUNKE_API void Shutdown();
		FUNKE_API void EnsureEditorProjects(const std::filesystem::path& projectRoot, const std::function<bool(EngineModule)>& isEnabled);

		FUNKE_API void Dispatch(ScriptInstance& instance, EntityHandle entity, Event event, const Contact& contact = {});
		// Systems first, then every script instance of every loaded scene (defined by ScriptSystem, which owns the scenes' scripts).
		FUNKE_API void Broadcast(Event event);
		FUNKE_API void BroadcastApplicationEvent(Event event, Scene* source = nullptr, const EventData& data = {});
		FUNKE_API void PumpCoroutines(bool fixed, float deltaTime);
		FUNKE_API bool ResetRegisteredPlayState();
		FUNKE_API void RegisterNativeStructs();
		FUNKE_API void UpdateManagedComponents(const char* schema, ScriptManagedFieldAccess access, const std::filesystem::path& projectRoot);

		FUNKE_API bool IsSystemAsset(const std::string& identity, bool global);
		FUNKE_API uint32_t CreateSystem(const std::string& identity, Scene* owner, bool global);
		FUNKE_API void InvokeSystem(uint32_t handle, Event event, Scene* source = nullptr, const EventData& data = {});
		FUNKE_API void ReleaseSystem(uint32_t handle);
		FUNKE_API void BroadcastSystems(Event event);
		FUNKE_API const char* SystemFields(uint32_t handle);
		FUNKE_API void SetSystemField(uint32_t handle, const char* name, const char* value);

		FUNKE_API bool OwnsTypeName(std::string_view typeName);
		FUNKE_API bool HasDataAssetClass(const std::string& typeName);
		FUNKE_API bool CreateDataAsset(const std::string& typeName, uint64_t guid);
		FUNKE_API bool HasDataAsset(uint64_t guid);
		FUNKE_API void DestroyDataAsset(uint64_t guid);
		FUNKE_API std::string GetDataAssetFields(uint64_t guid);
		FUNKE_API void SetDataAssetField(uint64_t guid, const char* key, const char* value);
		FUNKE_API std::string AppendDataAssetTypes(const std::string& types);
		FUNKE_API std::string AppendEditorWindowTypes(const std::string& types);
		FUNKE_API int DrawEditorWindow(std::string_view typeName);
		FUNKE_API void CloseEditorWindow(std::string_view typeName);

		// Status::NotFound when no host knows the command.
		FUNKE_API DevCommandResult ExecuteDevCommand(const std::string& name, const std::vector<std::string>& args);
		FUNKE_API void AppendDevCommands(std::vector<DevCommandInfo>& commands);

		FUNKE_API bool QueueChangedScripts(bool force = false);
		FUNKE_API bool ReloadQueuedScripts();
		FUNKE_API std::string RebuildErrors();
		FUNKE_API std::string RebuildWarnings();

		// Defined in ScriptHostRegistration.cpp, the only file that names the built-in hosts.
		void RegisterBuiltIn();
	}
}

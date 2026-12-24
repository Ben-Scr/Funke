#include "pch.hpp"
// The C# half of ScriptEngine: boots .NET, exchanges the interop tables, and loads, checks and swaps the game assembly.
// Left out of a build without C#; ScriptEngine.cpp then answers these calls.
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/InspectorEventDispatch.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptBindingGuard.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptInstance.hpp"
#include "Scripting/ScriptLanguageComponents.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Core/Log.hpp"
#include "Localization/GameLocalization.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Path.hpp"

#include <filesystem>
#include <future>
#include <mutex>
#include <thread>

namespace Funke {
	namespace {
		int (*g_PrepareUserAssembly)(const char*, char*, int) = nullptr;
		int (*g_ResourceLifecycle)(int) = nullptr;
		int IsPlayingForResources() { return Application::GetIsPlaying() ? 1 : 0; }
		std::string g_PreparedAssemblyPath;
		// From a promise, not std::async: an early process exit must not wait for a thread that is already gone.
		std::future<void> g_Prewarm;
		std::string g_LastAssemblyError;

		bool IsOwnedByOtherLoadedScene(const Scene& scene, uint64_t entityID, const std::string& className)
		{
			bool owned = false;
			SceneManager::ForeachLoadedScene([&](const Scene& other) {
				EntityHandle handle = entt::null;
				if (owned || &other == &scene || !other.TryResolveEntityRef(entityID, handle)) return;
				const auto* scripts = other.GetRegistry().try_get<ScriptComponent>(handle);
				if (!scripts) return;
				for (const ScriptInstance& instance : scripts->Scripts) {
					if (instance.HasManagedInstance() && instance.GetClassName() == className) { owned = true; return; }
				}
			});
			return owned;
		}
	}

	void ScriptEngine::ResetManagedRuntime()
	{
		g_PrepareUserAssembly = nullptr;
		g_PreparedAssemblyPath.clear();
		g_LastAssemblyError.clear();
	}

	bool ScriptEngine::ResetManagedPlayState()
	{
		if (!s_HasUserAssembly) return true;
		if (!s_Initialized || !s_Host) return false;
		const auto reset = reinterpret_cast<int(*)()>(s_Host->GetUnmanagedEntryPoint(
			s_CoreAssemblyPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "ResetRegisteredPlayState"));
		return reset && reset() == 1;
	}

	void ScriptEngine::PrewarmRuntime(const std::filesystem::path& core)
	{
#if FNK_PLATFORM_HAS_THREADS && FNK_PLATFORM_DESKTOP
		if (s_Initialized || s_Host || g_Prewarm.valid()) return;
		std::promise<void> done;
		g_Prewarm = done.get_future();
		std::thread([core, done = std::move(done)]() mutable {
			std::error_code error;
			const auto path = std::filesystem::canonical(core, error);
			// LoadCoreAssembly reports a problem; its own GetCoreEntryPoint call then finds the runtime started.
			if (!error && ScriptLanguageComponents::CheckScriptCore(path).empty())
				(void)GetCoreEntryPoint(path, "Funke.Interop.ScriptHostBridge", "Initialize");
			done.set_value();
		}).detach();
#else
		(void)core;
#endif
	}

	bool ScriptEngine::IsPrewarmFinished()
	{
		return !g_Prewarm.valid() || g_Prewarm.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
	}

	void ScriptEngine::FinishPrewarm()
	{
		if (g_Prewarm.valid()) g_Prewarm.wait();
	}

	void ScriptEngine::LoadCoreAssembly(const std::string& path)
	{
        Init();
		if (!EngineModules::IsActive(EngineModule::CSharp)) return;
		FinishPrewarm();
		// Re-init is unsupported: Shutdown can't undo CoreCLR; re-populating s_Callbacks would leak prior GCHandles.
		if (s_Initialized)
		{
			FNK_CORE_WARN_TAG("ScriptEngine", "LoadCoreAssembly called after engine already initialized; ignoring (re-init is unsupported).");
			return;
		}

		s_TrustedCallbacks = {};
		s_CoreAssemblyPath = path;

		if (!std::filesystem::exists(path))
		{
			FNK_CORE_ERROR_TAG("ScriptEngine", "Assembly not found: {}", path);
			return;
		}
		if (const std::string mismatch = ScriptLanguageComponents::CheckScriptCore(Path::FromUtf8(path)); !mismatch.empty())
		{
			FNK_CORE_ERROR_TAG("ScriptEngine", "C# scripting is disabled: {} Install the C# scripting that belongs to this engine.", mismatch);
			return;
		}
		auto asmPath = std::filesystem::canonical(std::filesystem::path(path));
		FNK_CORE_INFO_TAG("ScriptEngine", "Assembly: {}", asmPath.string());

		// Trailing handshake args: an older 2-arg managed entry ignores them; a newer one rejects garbage from an older caller.
		using InitializeFn = int(*)(void* nativeBindings, void* managedCallbacks,
			int32_t nativeBindingsSize, int32_t managedCallbacksSize, int32_t layoutVersion);
		InitializeFn initFn = reinterpret_cast<InitializeFn>(GetCoreEntryPoint(asmPath, "Funke.Interop.ScriptHostBridge", "Initialize"));

		if (!initFn)
		{
			FNK_CORE_ERROR_TAG("ScriptEngine", "Failed to get ScriptHostBridge.Initialize");
			return;
		}

		NativeBindings nativeBindings{};
		ScriptBindings::PopulateNativeBindings(nativeBindings);

		ManagedCallbacks managedCallbacks{};
		int result = initFn(&nativeBindings, &managedCallbacks,
			static_cast<int32_t>(sizeof(NativeBindings)),
			static_cast<int32_t>(sizeof(ManagedCallbacks)),
			k_ScriptInteropLayoutVersion);

		// -2..-4 mirror InteropHandshake result codes in ScriptHostBridge.cs.
		if (result <= -2 && result >= -4)
		{
			const char* what = result == -2 ? "layout version"
				: result == -3 ? "NativeBindings size" : "ManagedCallbacks size";
			FNK_CORE_ERROR_TAG("ScriptEngine",
				"Funke-ScriptCore interop mismatch ({}): engine has NativeBindings={} bytes, ManagedCallbacks={} bytes, layout version {}. "
				"Rebuild Funke-Engine and Funke-ScriptCore together. Scripting is disabled.",
				what, sizeof(NativeBindings), sizeof(ManagedCallbacks), k_ScriptInteropLayoutVersion);
			return;
		}

		if (result != 0)
		{
			FNK_CORE_ERROR_TAG("ScriptEngine", "ScriptHostBridge.Initialize returned error: {}", result);
			return;
		}

		using ConfigureResourcesFn = int(*)(int(*)());
		auto configureResources = reinterpret_cast<ConfigureResourcesFn>(s_Host->GetUnmanagedEntryPoint(
			asmPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "ConfigureResourceLifecycle"));
		g_ResourceLifecycle = reinterpret_cast<decltype(g_ResourceLifecycle)>(s_Host->GetUnmanagedEntryPoint(
			asmPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "ResourceLifecycle"));
		if (!configureResources || !g_ResourceLifecycle || configureResources(&IsPlayingForResources) != 0) {
			FNK_CORE_ERROR_TAG("ScriptEngine", "Script resource lifecycle bridge unavailable. Rebuild ScriptCore and restart.");
			return;
		}

		using ConfigureLayoutsFn = int(*)(int(*)(const char*, char*, int));
		auto configureLayouts = reinterpret_cast<ConfigureLayoutsFn>(s_Host->GetUnmanagedEntryPoint(
			asmPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "ConfigureComponentLayouts"));
		g_PrepareUserAssembly = reinterpret_cast<decltype(g_PrepareUserAssembly)>(s_Host->GetUnmanagedEntryPoint(
			asmPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "PrepareUserAssembly"));
		if (!configureLayouts || !g_PrepareUserAssembly
			|| configureLayouts(FNK_GUARDED_BINDING(ScriptBindings::GetComponentLayoutBuffer)) != 0) {
			g_PrepareUserAssembly = nullptr;
			FNK_CORE_ERROR_TAG("ScriptEngine", "Native component layout validation unavailable or failed. "
				"Build Funke-Engine and Funke-ScriptCore together, then restart the editor. Scripting is disabled.");
			return;
		}

		s_Callbacks = managedCallbacks;
		s_TrustedCallbacks = managedCallbacks;
		s_Initialized = true;
		FNK_CORE_INFO_TAG("ScriptEngine", "Core assembly loaded: {}", path);
		GameLocalization::SetSavedLanguageProvider([] { return ScriptEngine::GetSavedLanguage(); });
	}

	void* ScriptEngine::GetCoreEntryPoint(const std::filesystem::path& core, std::string_view typeName, std::string_view methodName)
	{
		// The only place a .NET runtime starts. IsActive is false in a build without the C# host.
		if (!EngineModules::IsActive(EngineModule::CSharp)) return nullptr;
		static std::mutex runtimeMutex;
		std::scoped_lock lock(runtimeMutex);
		if (!s_Host) s_Host = ScriptRuntimeHosts::CreatePreferred();
		if (!s_Host || (!s_Host->IsInitialized() && !s_Host->Initialize(core))) return nullptr;
		return s_Host->GetUnmanagedEntryPoint(core, "Funke-ScriptCore", typeName, methodName);
	}

	void* ScriptEngine::GetUnmanagedEntryPoint(const std::filesystem::path& assemblyPath, std::string_view assemblyName,
		std::string_view typeName, std::string_view methodName)
	{
		if (!s_Initialized || !s_Host) return nullptr;
		return s_Host->GetUnmanagedEntryPoint(assemblyPath, assemblyName, typeName, methodName);
	}

	bool ScriptEngine::LoadUserAssembly(const std::string& path)
	{
		BumpScriptListGeneration();   // data components may have become scripts or the other way round
		if (!s_Initialized)
		{
			FNK_CORE_ERROR_TAG("ScriptEngine", "Cannot load user assembly: engine not initialized");
			return false;
		}

		const std::filesystem::path assemblyPath = Path::FromUtf8(path);
		std::error_code ec;
		std::string candidatePath = Path::ToUtf8(std::filesystem::absolute(assemblyPath, ec).lexically_normal());
		if (ec || candidatePath != g_PreparedAssemblyPath) {
			const auto canonical = std::filesystem::canonical(assemblyPath, ec);
			if (ec) {
				DiscardPreparedAssembly();
				FNK_CORE_ERROR_TAG("ScriptEngine", "Could not resolve user assembly '{}': {}", path, ec.message());
				return false;
			}
			candidatePath = Path::ToUtf8(canonical);
		}
		if (g_PreparedAssemblyPath != candidatePath && !PrepareUserAssembly(candidatePath)) return false;
		g_PreparedAssemblyPath.clear();
		FNK_CORE_INFO_TAG("ScriptEngine", "Loading user assembly: {}", candidatePath);

		if (s_Callbacks.LoadUserAssembly)
		{
			if (!PrepareResourceRelease(false)) { DiscardPreparedAssembly(); ClearReloadState(); return false; }
			struct ResumeScriptResources {
				~ResumeScriptResources() { ScriptEngine::ResumeResourceScope(false); }
			} resumeScriptResources;
			const auto loadedScenes = SceneManager::GetLoadedScenes();
			for (const auto& weakScene : loadedScenes) {
				if (auto scene = weakScene.lock()) {
					SnapshotDynamicComponentsForScene(*scene);
					scene->ResetManagedSceneSystemsForReload();
				}
			}
			ShutdownGlobalSystems();
			InspectorEvents::ResetMissingMethodLog();
			const int ok = s_Callbacks.LoadUserAssembly(candidatePath.c_str());
			FNK_CORE_INFO_TAG("ScriptEngine", "LoadUserAssembly callback returned: {}", ok);
			s_HasUserAssembly = (ok != 0);
			ResumeResourceScope(false);

			if (ok > 0) {
				s_UserAssemblyPath = candidatePath;
				const auto* project = ProjectManager::GetCurrentProject();
				const char* description = s_Callbacks.GetClassFieldDefs ? s_Callbacks.GetClassFieldDefs("bolt:components") : nullptr;
				const std::string schema = description ? description : "[]";
				auto access = schema == "[]" ? nullptr : reinterpret_cast<ScriptManagedFieldAccess>(GetUnmanagedEntryPoint(
					Path::FromUtf8(s_CoreAssemblyPath), "Funke-ScriptCore", "Funke.Interop.ScriptInstanceManager", "AccessBoltComponentField"));
				ScriptHosts::UpdateManagedComponents(schema.c_str(), access, project ? Path::FromUtf8(project->RootDirectory) : std::filesystem::path{});
				FNK_CORE_INFO_TAG("ScriptEngine", "User assembly loaded: {}", path);

				// Re-hydrate data-asset instances the assembly swap dropped (no-op on first load).
				DataAssetManager::ReloadAll();

			}
			else if (s_HasUserAssembly)
				FNK_CORE_ERROR_TAG("ScriptEngine", "Failed to load user assembly '{}'; keeping the previous working assembly.", path);
			else
				FNK_CORE_ERROR_TAG("ScriptEngine", "Failed to load user assembly: {}", path);

			if (ok != 0) {
				for (const auto& weakScene : loadedScenes) {
					if (auto scene = weakScene.lock(); scene && scene->IsLoaded()) {
						RestoreDynamicComponentsForScene(*scene);
						if (Application::GetIsPlaying()) {
							std::vector<EntityHandle> entities;
							for (auto entity : scene->GetRegistry().view<ScriptComponent>()) entities.push_back(entity);
							for (auto entity : entities) ScriptSystem::CreateScriptInstancesNow(*scene, entity);
						}
						scene->StartManagedSceneSystemsForPlayMode();
					}
				}
			}
			return ok > 0;
		}

		DiscardPreparedAssembly();
		ClearReloadState();
		FNK_CORE_ERROR_TAG("ScriptEngine", "Cannot load user assembly: callback unavailable");
		return false;
	}

	bool ScriptEngine::PrepareResourceRelease(bool playOnly, bool waitForCompletion)
	{
		if (!s_Initialized) return true;
		return g_ResourceLifecycle && g_ResourceLifecycle(waitForCompletion ? 5 : (playOnly ? 1 : 2)) == 1;
	}

	void ScriptEngine::ResumeResourceScope(bool playOnly)
	{
		if (g_ResourceLifecycle) g_ResourceLifecycle(playOnly ? 3 : 4);
	}

	bool ScriptEngine::PrepareUserAssembly(const std::string& path)
	{
		DiscardPreparedAssembly();
		g_LastAssemblyError.clear();
		const std::string& candidate = path.empty() ? s_UserAssemblyPath : path;
		if (!s_Initialized || !g_PrepareUserAssembly || candidate.empty()) {
			g_LastAssemblyError = "User assembly preflight is unavailable. Build Funke-Engine and Funke-ScriptCore together, then restart the editor.";
			return false;
		}
		std::error_code ec;
		const auto canonical = std::filesystem::canonical(Path::FromUtf8(candidate), ec);
		if (ec) {
			g_LastAssemblyError = "User assembly could not be resolved: " + candidate;
			return false;
		}
		const std::string fullPath = Path::ToUtf8(canonical);
		char error[16384]{};
		if (g_PrepareUserAssembly(fullPath.c_str(), error, sizeof(error)) != 1) {
			g_LastAssemblyError = error[0] ? error : "User assembly preflight failed; see the scripting log.";
			// Outside the editor the usual cause is a game compiled against an older engine copy, not hot reload.
			if (!Application::IsEditor() && g_LastAssemblyError.find("Funke-ScriptCore changed on disk") != std::string::npos) {
				g_LastAssemblyError = "the game's scripts were built against a different Funke-ScriptCore than this runtime ('"
					+ fullPath + "'). No script will run. Run 'funke package refresh --project <game>', then rebuild the "
					"game's scripts (dotnet build <Game>.csproj -c Release).";
			}
			FNK_ERROR_TAG("ScriptEngine", "C# reload refused: {}", g_LastAssemblyError);
			return false;
		}
		g_PreparedAssemblyPath = fullPath;
		return true;
	}

	const std::string& ScriptEngine::GetLastAssemblyError()
	{
		return g_LastAssemblyError;
	}

	bool ScriptEngine::ReloadAssemblies()
	{
		FNK_CORE_INFO_TAG("ScriptEngine", "Reloading assemblies...");

		if (s_UserAssemblyPath.empty())
			return false;
		return LoadUserAssembly(s_UserAssemblyPath);
	}

	uint32_t ScriptEngine::CreateScriptInstance(const std::string& className, EntityHandle entity)
	{
		if (!s_Initialized || !s_Callbacks.CreateScriptInstance)
		{
			FNK_CORE_ERROR_TAG("ScriptEngine", "Cannot create instance: engine not ready");
			return 0;
		}

		// Pass persistent UUID, not volatile RuntimeID: picker-written entity refs store UUIDs, so script.Entity comparisons must match.
		uint64_t entityID = static_cast<uint64_t>(static_cast<uint32_t>(entity));
		if (s_CurrentScene && s_CurrentScene->IsValid(entity)) {
			const uint64_t persistentId = s_CurrentScene->GetEntityPersistentID(entity);
			if (persistentId != 0) {
				entityID = persistentId;
			}
		}

		// A restart loads the fresh copy before releasing the old one, and managed instances are keyed by UUID:
		// defer quietly while the outgoing copy still owns the instance; ScriptSystem::AwakeDeferredScripts creates it after the swap.
		if (s_CurrentScene && !s_CurrentScene->IsLoaded() && IsOwnedByOtherLoadedScene(*s_CurrentScene, entityID, className)) {
			s_DeferredInstances = true;
			return 0;
		}

		return static_cast<uint32_t>(s_Callbacks.CreateScriptInstance(className.c_str(), entityID));
	}

	bool ScriptEngine::CaptureReloadState()
	{
		if (!Application::GetIsPlaying()) { ClearReloadState(); return true; }
		if (!s_HasUserAssembly) return true;
		using CaptureFn = int(*)();
		auto capture = reinterpret_cast<CaptureFn>(GetUnmanagedEntryPoint(
			s_CoreAssemblyPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "CaptureReloadState"));
		return capture && capture() == 1;
	}

	void ScriptEngine::ClearReloadState()
	{
		using ClearFn = void(*)();
		auto clear = reinterpret_cast<ClearFn>(GetUnmanagedEntryPoint(
			s_CoreAssemblyPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "ClearReloadState"));
		if (clear) clear();
	}

	void ScriptEngine::DiscardPreparedAssembly()
	{
		g_PreparedAssemblyPath.clear();
		using DiscardFn = void(*)();
		auto discard = reinterpret_cast<DiscardFn>(GetUnmanagedEntryPoint(
			s_CoreAssemblyPath, "Funke-ScriptCore", "Funke.Interop.ScriptHostBridge", "DiscardPreparedAssembly"));
		if (discard) discard();
	}
} // namespace Funke

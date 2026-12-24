#include "pch.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/WorldOrigin.hpp"
#include "Scene/SceneManagerInternal.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Profiling/Profiler.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/SceneExtensions.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Core/Application.hpp"
#include "Core/ApplicationConfig.hpp"
#include "Core/Exceptions.hpp"
#include "Events/SceneEvents.hpp"
#include "Graphics/TextureManager.hpp"
#include "Audio/AudioManager.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <exception>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>

namespace Funke {
	using SceneManagerDetail::ScopeExit;

	namespace {
		void PurgeAssetsAfterSceneUnload() {
			SceneSerializer::PurgeUnusedCachedPrefabRoots(true);
			// Baked templates hold raw texture/audio handles; the purges below can free them, and a stale handle renders white.
			PrefabTemplateCache::Get().InvalidateAll();

			Application* app = Application::GetInstance();
			if (!app) {
				return;
			}

			const ApplicationConfig config = app->GetConfiguration();
			if (config.EnableTextureManager) {
				try {
					TextureManager::PurgeUnreferenced();
				}
				catch (const std::exception& e) {
					FNK_CORE_ERROR_TAG("SceneManager", "Texture purge after scene unload failed: {}", e.what());
				}
				catch (...) {
					FNK_CORE_ERROR_TAG("SceneManager", "Texture purge after scene unload failed");
				}
			}
			if (config.EnableAudio) {
				try {
					AudioManager::PurgeUnreferenced();
				}
				catch (const std::exception& e) {
					FNK_CORE_ERROR_TAG("SceneManager", "Audio purge after scene unload failed: {}", e.what());
				}
				catch (...) {
					FNK_CORE_ERROR_TAG("SceneManager", "Audio purge after scene unload failed");
				}
			}
		}
	}

	bool SceneManager::ReleaseLoadedSceneInstance(const std::shared_ptr<Scene>& scene,
		bool emitNotifications,
		bool runDefinitionUnloadCallbacks) {
		SceneManager* manager = TryGet();
		if (!manager || !scene) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0) return false;
		const auto it = std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene);
		if (it == manager->m_LoadedScenes.end()) return false;
		manager->ReleaseScene(it, emitNotifications, runDefinitionUnloadCallbacks);
		return true;
	}

	bool SceneManager::BeginLoadedSceneRecovery(const std::shared_ptr<Scene>& scene) {
		ComponentAccess::RequireNoBorrows();
		SceneManager* manager = TryGet();
		if (!manager || !scene || !scene->m_IsLoaded || scene->m_LifecycleSuspended) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0) return false;
		if (std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene)
			== manager->m_LoadedScenes.end()) return false;
		manager->m_LoadInProgress = true;
		ScopeExit loadGuard([manager]() { manager->m_LoadInProgress = false; });
		if (!manager->CaptureSuspendedRecoveryState(scene)) return false;

		bool teardownSucceeded = true;
		scene->m_IsLoaded = false;
		try {
			scene->DestroyScene();
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene transaction suspension failed for '{}': {}",
				scene->GetName(), exception.what());
			teardownSucceeded = false;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene transaction suspension failed for '{}'",
				scene->GetName());
			teardownSucceeded = false;
		}
		scene->m_IsLoaded = true;
		scene->m_LifecycleSuspended = true;
		const bool baselineRestored = manager->RestoreSuspendedRecoveryState(scene, true);
		return teardownSucceeded && baselineRestored;
	}

	bool SceneManager::SuspendLoadedSceneForRelease(const std::shared_ptr<Scene>& scene) {
		ComponentAccess::RequireNoBorrows();
		SceneManager* manager = TryGet();
		if (!manager || !scene || !scene->m_IsLoaded || scene->m_LifecycleSuspended) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0) return false;
		if (std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene)
			== manager->m_LoadedScenes.end()) return false;
		manager->m_LoadInProgress = true;
		ScopeExit loadGuard([manager]() { manager->m_LoadInProgress = false; });
		// Teardown only runs system OnDestroy and leaves the registry alone, so serializing a baseline (seconds for
		// thousands of runtime-spawned entities) buys nothing a rollback couldn't get from the live entities.
		if (!manager->CaptureSuspendedRecoveryState(scene, false, false)) return false;

		bool teardownSucceeded = true;
		scene->m_IsLoaded = false;
		try {
			scene->DestroyScene();
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene release suspension failed for '{}': {}",
				scene->GetName(), exception.what());
			teardownSucceeded = false;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene release suspension failed for '{}'", scene->GetName());
			teardownSucceeded = false;
		}
		scene->m_IsLoaded = true;
		scene->m_LifecycleSuspended = true;
		// After a failed teardown the caller rolls back; give it the baseline right away, as BeginLoadedSceneRecovery does.
		if (!teardownSucceeded) manager->RestoreSuspendedRecoveryState(scene, true);
		return teardownSucceeded;
	}

	bool SceneManager::RollbackLoadedSceneRecovery(const std::shared_ptr<Scene>& scene) {
		ComponentAccess::RequireNoBorrows();
		SceneManager* manager = TryGet();
		if (!manager || !scene || !scene->m_IsLoaded) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0
			|| !manager->m_SuspendedRecoveryStates.contains(scene.get())) return false;
		if (std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene)
			== manager->m_LoadedScenes.end()) return false;
		manager->m_LoadInProgress = true;
		ScopeExit loadGuard([manager]() { manager->m_LoadInProgress = false; });

		bool teardownSucceeded = true;
		if (!scene->m_LifecycleSuspended) {
			scene->m_IsLoaded = false;
			try {
				scene->DestroyScene();
			}
			catch (const std::exception& exception) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene transaction rollback teardown failed for '{}': {}",
					scene->GetName(), exception.what());
				teardownSucceeded = false;
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene transaction rollback teardown failed for '{}'",
					scene->GetName());
				teardownSucceeded = false;
			}
			scene->m_IsLoaded = true;
			scene->m_LifecycleSuspended = true;
		}
		return manager->RestoreSuspendedRecoveryState(scene) && teardownSucceeded;
	}

	bool SceneManager::ActivateSuspendedScene(const std::shared_ptr<Scene>& scene, bool validateBaseline,
		std::shared_ptr<const Json::Value> knownBaseline) {
		FUNKE_PROFILE_SCOPE("Scene.Activate");
		SceneManager* manager = TryGet();
		if (!manager || !scene || !scene->m_IsLoaded || !scene->m_LifecycleSuspended) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0) return false;
		if (std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene)
			== manager->m_LoadedScenes.end()) return false;
		if (manager->HasPersistentIdentityCollision(*scene)) return false;
		manager->m_LoadInProgress = true;
		ScopeExit loadGuard([manager]() { manager->m_LoadInProgress = false; });
		const bool transactionBaseline = manager->m_SuspendedRecoveryStates.contains(scene.get());
		if (!transactionBaseline
			&& !manager->CaptureSuspendedRecoveryState(scene, validateBaseline, true, std::move(knownBaseline))) return false;

		size_t awakenedSystemCount = 0;
		try {
			scene->m_LifecycleSuspended = false;
			scene->InitializeRuntimeComponentState();
			WorldOrigin::AdoptScene(*scene);
			manager->EnsureDefaultCamera2D(*scene);
			scene->AwakeSystems(&awakenedSystemCount);
			scene->StartSystems();
			return true;
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneManager", "Suspended scene activation failed for '{}': {}",
				scene->GetName(), exception.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Suspended scene activation failed for '{}'",
				scene->GetName());
		}
		scene->m_IsLoaded = false;
		try {
			scene->DestroyScene(awakenedSystemCount);
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Suspended scene activation rollback failed for '{}'",
				scene->GetName());
		}
		scene->m_IsLoaded = true;
		scene->m_LifecycleSuspended = true;
		if (!manager->RestoreSuspendedRecoveryState(scene, transactionBaseline)) {
			FNK_CORE_ERROR_TAG("SceneManager", "Could not restore suspended scene '{}' after activation failure",
				scene->GetName());
		}
		return false;
	}

	bool SceneManager::ResuspendSceneForRecovery(const std::shared_ptr<Scene>& scene) {
		if (!scene || scene->m_LifecycleSuspended) return false;
		return RollbackLoadedSceneRecovery(scene);
	}

	bool SceneManager::CommitSuspendedSceneActivation(const std::shared_ptr<Scene>& scene) {
		SceneManager* manager = TryGet();
		if (!manager || !scene || !scene->m_IsLoaded || scene->m_LifecycleSuspended) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0) return false;
		if (std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene)
			== manager->m_LoadedScenes.end()) return false;
		return manager->m_SuspendedRecoveryStates.erase(scene.get()) == 1;
	}

	bool SceneManager::SetActiveSuspendedSceneForRecovery(const std::shared_ptr<Scene>& scene) {
		SceneManager* manager = TryGet();
		if (!manager || !scene || !scene->m_IsLoaded || !scene->m_LifecycleSuspended) return false;
		if (manager->m_LoadInProgress || manager->m_ReleaseDepth != 0) return false;
		if (std::find(manager->m_LoadedScenes.begin(), manager->m_LoadedScenes.end(), scene)
			== manager->m_LoadedScenes.end()) return false;
		manager->m_ActiveScene = scene.get();
		return true;
	}

	void SceneManager::UnloadSceneImpl(const std::string& name) {
		if (m_LoadInProgress) {
			FNK_CORE_WARN_TAG("SceneManager", "Cannot unload scene '{}' while a scene load is in progress", name);
			return;
		}
		if (m_ReleaseDepth != 0) {
			FNK_CORE_WARN_TAG("SceneManager", "Cannot unload scene '{}' from a scene unload callback", name);
			return;
		}
		auto it = FindLoadedSceneIterator(name);
		if (it == m_LoadedScenes.end()) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' is not loaded", name);
			return;
		}

		Scene& scene = *(*it);
		if (scene.m_Persistent) {
			return;
		}

		ReleaseScene(it);
		if (m_ActiveScene) {
			try {
				EnsureDefaultCamera2D(*m_ActiveScene);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Active-camera setup after scene unload failed: {}", e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Active-camera setup after scene unload failed");
			}
		}

		PurgeAssetsAfterSceneUnload();
	}

	void SceneManager::ReleaseScene(LoadedSceneList::iterator it, bool emitNotifications,
		bool runDefinitionUnloadCallbacks) {
		LoadingScope releaseTiming("Scene.Release", m_AsyncSceneLoadBudgetMs);
		if (it == m_LoadedScenes.end() || !(*it)) {
			return;
		}
		ComponentAccess::BeforeMutation((*it)->GetRegistry());
		++m_ReleaseDepth;
		ScopeExit releaseGuard([this]() { --m_ReleaseDepth; });

		std::shared_ptr<Scene> scenePointer = *it;
		Scene& scene = *scenePointer;
		const std::string sceneName = scene.GetName();
		const bool lifecycleWasSuspended = scene.m_LifecycleSuspended;
		m_SuspendedRecoveryStates.erase(&scene);

		scene.m_IsLoaded = false;
		if (m_ActiveScene == &scene) {
			m_ActiveScene = nullptr;
		}
		if (ScriptEngine::GetScene() == &scene) {
			ScriptEngine::SetScene(nullptr);
		}
		m_LoadedScenes.erase(it);
		RefreshActiveScene();

		if (emitNotifications && !lifecycleWasSuspended) {
			try {
				ScenePreStopEvent e(sceneName);
				ScriptEngine::RaiseBeforeSceneUnloaded(sceneName);
				Application* app = Application::GetInstance();
				if (app) app->DispatchEvent(e);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene pre-stop event failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene pre-stop event failed for '{}'", sceneName);
			}
		}

		if (scene.m_Definition && !lifecycleWasSuspended && runDefinitionUnloadCallbacks) {
			try {
				const auto unloadCallbacks = scene.m_Definition->m_UnloadCallbacks;
				for (const auto& callback : unloadCallbacks) {
					try {
						callback(scene);
					}
					catch (const std::exception& e) {
						FNK_CORE_ERROR_TAG("SceneManager", "Scene unload callback failed for '{}': {}", sceneName, e.what());
					}
					catch (...) {
						FNK_CORE_ERROR_TAG("SceneManager", "Scene unload callback failed for '{}'", sceneName);
					}
				}
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to snapshot unload callbacks for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to snapshot unload callbacks for '{}'", sceneName);
			}
		}
		if (!lifecycleWasSuspended) {
			try {
				scene.DestroyScene();
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene destroy failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene destroy failed for '{}'", sceneName);
			}
		}
		try {
			scene.ClearEntities();
		}
		catch (const std::exception& e) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene entity cleanup failed for '{}': {}", sceneName, e.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene entity cleanup failed for '{}'", sceneName);
		}
		scene.m_LifecycleSuspended = false;

		// Force-purge physics bodies even if ClearEntities threw mid-way, to prevent dangling Scene* in the global physics worlds.
		try {
			SceneExtensions::NotifySceneDestroyed(scene);
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene extension cleanup for unloaded scene '{}' failed", sceneName);
		}
		if (emitNotifications && !lifecycleWasSuspended) {
			try {
				ScenePostStopEvent e(sceneName);
				ScriptEngine::RaiseSceneUnloaded(sceneName);
				Application* app = Application::GetInstance();
				if (app) app->DispatchEvent(e);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene post-stop event failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene post-stop event failed for '{}'", sceneName);
			}
		}
		scene.m_Definition = nullptr;
	}

	void SceneManager::UnloadAllScenesImpl(bool includePersistent) {
		if (m_LoadInProgress) {
			FNK_CORE_WARN_TAG("SceneManager", "Cannot unload scenes while a scene load is in progress");
			return;
		}
		if (m_ReleaseDepth != 0) {
			FNK_CORE_WARN_TAG("SceneManager", "Cannot unload scenes from a scene unload callback");
			return;
		}
		CancelAllAsyncSceneLoads();
		UnloadAllScenesInternal(includePersistent, true);
	}

	void SceneManager::UnloadAllScenesInternal(bool includePersistent, bool ensureActiveCamera, const Scene* sceneToKeep) {
		ComponentAccess::RequireNoBorrows();
		for (auto it = m_LoadedScenes.begin(); it != m_LoadedScenes.end();) {
			if (it->get() == sceneToKeep || (!includePersistent && (*it)->IsPersistent())) {
				++it;
				continue;
			}

			ReleaseScene(it);
			it = m_LoadedScenes.begin();
		}
		if (ensureActiveCamera && m_ActiveScene) {
			try {
				EnsureDefaultCamera2D(*m_ActiveScene);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Active-camera setup after scene unload failed: {}", e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Active-camera setup after scene unload failed");
			}
		}

		if (!includePersistent) {
			PurgeAssetsAfterSceneUnload();
		}
	}

	bool SceneManager::CaptureSuspendedRecoveryState(const std::shared_ptr<Scene>& scene, bool validate, bool serialize,
		std::shared_ptr<const Json::Value> knownBaseline) {
		if (!scene || m_SuspendedRecoveryStates.contains(scene.get())) return false;
		try {
			SuspendedRecoveryState recovery;
			recovery.Name = scene->GetName();
			recovery.SceneId = scene->GetSceneId();
			recovery.Dirty = scene->IsDirty();
			recovery.UiDirty = scene->IsUIDirty();
			if (!serialize) {
				recovery.LiveEntities = true;
				return m_SuspendedRecoveryStates.emplace(scene.get(), std::move(recovery)).second;
			}
			if (knownBaseline) {
				recovery.KnownBaseline = std::move(knownBaseline);
				return m_SuspendedRecoveryStates.emplace(scene.get(), std::move(recovery)).second;
			}
			recovery.SerializedScene = Json::Stringify(SceneSerializer::SerializeScene(*scene), false);
			if (!validate) {
				return m_SuspendedRecoveryStates.emplace(scene.get(), std::move(recovery)).second;
			}

			Json::Value validationRoot;
			std::string parseError;
			if (!Json::TryParse(recovery.SerializedScene, validationRoot, &parseError)) {
				FNK_CORE_ERROR_TAG("SceneManager", "Could not parse scene recovery preflight: {}", parseError);
				return false;
			}
			std::unique_ptr<Scene> validationScene = Scene::CreateDetachedScene(recovery.Name);
			validationScene->m_SuppressEntityDestructionCallbacks = true;
			if (!SceneSerializer::DeserializeScene(*validationScene, validationRoot, "scene recovery preflight")) {
				FNK_CORE_ERROR_TAG("SceneManager", "Scene recovery preflight failed for '{}'", recovery.Name);
				return false;
			}

			return m_SuspendedRecoveryStates.emplace(scene.get(), std::move(recovery)).second;
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneManager", "Could not snapshot scene recovery state: {}", exception.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Could not snapshot scene recovery state");
		}
		return false;
	}

	bool SceneManager::HasPersistentIdentityCollision(const Scene& scene) const {
		try {
			std::unordered_set<uint64_t> identities;
			const auto sourceView = scene.GetRegistry().view<UUIDComponent>();
			identities.reserve(sourceView.size());
			for (EntityHandle entity : sourceView) {
				const uint64_t id = static_cast<uint64_t>(sourceView.get<UUIDComponent>(entity).Id);
				if (id == 0 || !identities.insert(id).second) {
					FNK_CORE_ERROR_TAG("SceneManager", "Scene '{}' has an invalid persistent entity identity",
						scene.GetName());
					return true;
				}
			}

			for (const std::shared_ptr<Scene>& loadedScene : m_LoadedScenes) {
				if (!loadedScene || loadedScene.get() == &scene || !loadedScene->m_IsLoaded) continue;
				const auto loadedView = loadedScene->GetRegistry().view<UUIDComponent>();
				for (EntityHandle entity : loadedView) {
					const uint64_t id = static_cast<uint64_t>(loadedView.get<UUIDComponent>(entity).Id);
					if (id != 0 && identities.contains(id)) {
						FNK_CORE_ERROR_TAG("SceneManager", "Scene '{}' collides with loaded scene '{}' on persistent entity {}",
							scene.GetName(), loadedScene->GetName(), id);
						return true;
					}
				}
			}
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneManager", "Could not validate scene identities: {}", exception.what());
			return true;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Could not validate scene identities");
			return true;
		}
		return false;
	}

	bool SceneManager::RestoreSuspendedRecoveryState(const std::shared_ptr<Scene>& scene,
		bool retainRecoveryState) {
		const auto recoveryIt = scene ? m_SuspendedRecoveryStates.find(scene.get()) : m_SuspendedRecoveryStates.end();
		if (recoveryIt == m_SuspendedRecoveryStates.end()) return false;
		const SuspendedRecoveryState& recovery = recoveryIt->second;
		bool restored = false;
		try {
			Json::Value root;
			std::string parseError;
			if (recovery.LiveEntities) restored = true;
			else if (recovery.KnownBaseline) restored = SceneSerializer::DeserializeScene(*scene, *recovery.KnownBaseline, recovery.Name);
			else if (!Json::TryParse(recovery.SerializedScene, root, &parseError)) {
				FNK_CORE_ERROR_TAG("SceneManager", "Could not parse scene recovery snapshot: {}", parseError);
			}
			else restored = SceneSerializer::DeserializeScene(*scene, root, recovery.Name);
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene recovery failed: {}", exception.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene recovery failed with an unknown exception");
		}
		scene->m_IsLoaded = true;
		scene->m_LifecycleSuspended = true;
		try {
			scene->SetName(recovery.Name);
		}
		catch (...) {
			restored = false;
		}
		scene->SetSceneId(recovery.SceneId);
		scene->m_Dirty = recovery.Dirty;
		scene->m_UIDirty = recovery.UiDirty;
		if (restored && !retainRecoveryState) m_SuspendedRecoveryStates.erase(recoveryIt);
		return restored;
	}
} // namespace Funke

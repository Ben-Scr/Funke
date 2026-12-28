#include "pch.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/WorldOrigin.hpp"
#include "Scene/SceneManagerInternal.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneExtensions.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Core/Application.hpp"
#include "Core/Exceptions.hpp"
#include "Events/SceneEvents.hpp"
#if FUNKE_WITH_3D && FUNKE_WITH_RENDER
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Graphics/MeshAsset.hpp"
#endif
#if FUNKE_WITH_RENDER
#include "Graphics/Material.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/SceneTextureBatch.hpp"
#endif
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Funke {
	using SceneManagerDetail::ScopeExit;

	namespace {
		// The first frame needs every enabled renderer's mesh (its bounds decide visibility), so load them side by side.
		void PreloadMeshes(Scene& scene) {
#if FUNKE_WITH_3D && FUNKE_WITH_RENDER
			Application* app = Application::GetInstance();
			if (!app || !app->GetRenderer3D()) return;
			std::vector<uint64_t> guids;
			auto& registry = scene.GetRegistry();
			for (auto [entity, renderer] : registry.view<MeshRendererComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>).each()) {
				if (renderer.CustomMesh) guids.push_back(renderer.CustomMesh);
			}
			for (auto [entity, renderer] : registry.view<SkinnedMeshRendererComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>).each()) {
				if (renderer.Model) guids.push_back(renderer.Model);
			}
			MeshLibrary::Preload(guids);
#else
			(void)scene;
#endif
		}

		// The scene file names materials, not their textures, so those used to decode one by one inside the first frame.
		void PreloadMaterialTextures(Scene& scene) {
#if FUNKE_WITH_RENDER
			if (!TextureManager::IsInitialized()) return;
			std::vector<uint64_t> guids;
			MaterialLibrary::CollectTextureReferences(scene, [&](uint64_t guid) { guids.push_back(guid); }, true);
			// A single texture gains nothing from a worker.
			if (guids.size() < 2 || TextureManager::PrefetchByUUID(guids) == 0) return;
			ScopeExit clear([]() { TextureManager::ClearPrefetched(); });
			SceneTextureBatch textures;
			// Sampler as Renderer3D asks for it; a texture's own import settings win over it.
			for (const uint64_t guid : guids) TextureManager::LoadTextureByUUID(guid, Filter::Bilinear, Wrap::Repeat, Wrap::Repeat);
#else
			(void)scene;
#endif
		}
	}

	SceneLoadResult SceneManager::TryLoadSceneImpl(const std::string& name) {
		return LoadSceneInternal(name, false);
	}

	SceneLoadResult SceneManager::TryLoadSceneAdditiveImpl(const std::string& name) {
		return LoadSceneInternal(name, true);
	}

	SceneLoadResult SceneManager::TryLoadSceneAdditiveSuspendedImpl(const std::string& name) {
		return LoadSceneInternal(name, true, {}, false, std::nullopt, false, true);
	}

	SceneLoadResult SceneManager::LoadSceneInternal(
		std::string name,
		bool additive,
		SceneSetupCallback setupCallback,
		bool makeActive,
		std::optional<size_t> insertIndex,
		bool emitNotifications,
		bool suspendLifecycle,
		const AsyncSceneLoad* preparedLoad,
		const Json::Value* snapshot) {
		if (!m_IsInitialized) {
			FNK_CORE_ERROR_TAG("SceneManager", "LoadScene called before SceneManager initialization");
			return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not initialized" };
		}
		if (m_ReleaseDepth != 0) {
			const std::string message = "Cannot load scene '" + name + "' from a scene unload callback";
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			return { SceneLoadStatus::ReentrantLoad, {}, message };
		}
		if (m_LoadInProgress) {
			const std::string message = "Cannot load scene '" + name + "' while another scene load is in progress";
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			return { SceneLoadStatus::ReentrantLoad, {}, message };
		}
		m_LoadInProgress = true;
		ScopeExit loadGuard([this]() { m_LoadInProgress = false; });

		SceneDefinition* definition = GetSceneDefinition(name);
		if (!definition) {
			return { SceneLoadStatus::NotRegistered, {}, "Scene definition is not registered" };
		}
		if (!additive) {
			if (IsSceneLoadedImpl(name)) {
				FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' is already loaded. Use LoadSceneAdditive() for multiple instances.", name);
				return { SceneLoadStatus::AlreadyLoaded, GetLoadedSceneImpl(name), {} };
			}
		}

		try {
			m_LoadedScenes.reserve(m_LoadedScenes.size() + 1);
		}
		catch (const std::exception& e) {
			const std::string message = "Failed to reserve scene storage for '" + name + "': " + e.what();
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			return { SceneLoadStatus::CommitFailed, {}, message };
		}
		catch (...) {
			const std::string message = "Failed to reserve scene storage for '" + name + "'";
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			return { SceneLoadStatus::CommitFailed, {}, message };
		}

		std::shared_ptr<Scene> newScene;
		try {
			newScene = preparedLoad ? preparedLoad->StagedScene : definition->Instantiate();
		}
		catch (const std::exception& e) {
			const std::string message = "Failed to instantiate scene '" + name + "': " + e.what();
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			return { SceneLoadStatus::InstantiationFailed, {}, message };
		}
		catch (...) {
			const std::string message = "Failed to instantiate scene '" + name + "'";
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			return { SceneLoadStatus::InstantiationFailed, {}, message };
		}
		newScene->m_LifecycleSuspended = suspendLifecycle;

		Scene* const previousActiveScene = m_ActiveScene;
		size_t awakenedSystemCount = 0;
		bool inserted = false;
		bool notificationsStarted = false;
		auto failStagedLoad = [&](SceneLoadStatus status, std::string message) -> SceneLoadResult {
			FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
			if (inserted) {
				auto insertedIt = std::find_if(m_LoadedScenes.begin(), m_LoadedScenes.end(), [&newScene](const std::shared_ptr<Scene>& loadedScene) {
					return loadedScene == newScene;
				});
				if (insertedIt != m_LoadedScenes.end()) {
					m_LoadedScenes.erase(insertedIt);
				}
				inserted = false;
			}
			newScene->m_IsLoaded = false;
			m_ActiveScene = previousActiveScene;
			try {
				RollbackSceneLoad(newScene, awakenedSystemCount, notificationsStarted, !suspendLifecycle);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to roll back scene '{}': {}", name, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to roll back scene '{}'", name);
			}
			return { status, {}, std::move(message) };
		};

		try {
			if (preparedLoad) {
				newScene->m_IsDetached = false;
				newScene->InitializeRuntimeComponentState();
			}
			if (snapshot) {
				SceneSerializer::NewSceneLoadScope scope(*newScene);
				if (!SceneSerializer::DeserializeScene(*newScene, *snapshot) || scope.HasRollbackFailure())
					return failStagedLoad(SceneLoadStatus::SetupFailed, "Could not restore the snapshot of " + name);
			}
			const auto loadCallbacks = (preparedLoad || snapshot) ? std::vector<SceneDefinition::LoadStep>{} : definition->m_LoadCallbacks;
			for (size_t i = 0; i < loadCallbacks.size(); ++i) {
				const auto& step = loadCallbacks[i];
				bool loaded = true;
				{
					SceneSerializer::NewSceneLoadScope contentScope(*newScene);
					if (step.Callback) {
						step.Callback(*newScene);
					}
					else {
						loaded = preparedLoad
							? SceneSerializer::DeserializeScene(*newScene, preparedLoad->Prepared.Roots[i], step.FilePath)
							: SceneSerializer::LoadFromFile(*newScene, step.FilePath);
						if (!loaded && step.FileFallback) loaded = step.FileFallback(*newScene);
					}
					loaded = loaded && !contentScope.HasRollbackFailure();
				}
				if (!loaded) {
					return failStagedLoad(SceneLoadStatus::LoadCallbackFailed, step.FilePath.empty()
						? "Failed to restore scene content after a load callback"
						: "Failed to load scene file '" + step.FilePath + "'");
				}
			}
		}
		catch (const std::exception& e) {
			return failStagedLoad(SceneLoadStatus::LoadCallbackFailed,
				"Load callback failed for scene '" + name + "': " + e.what());
		}
		catch (...) {
			return failStagedLoad(SceneLoadStatus::LoadCallbackFailed,
				"Load callback failed for scene '" + name + "'");
		}

		if (setupCallback) {
			try {
				if (!setupCallback(*newScene)) {
					return failStagedLoad(SceneLoadStatus::SetupFailed,
						"Scene setup rejected scene '" + name + "'");
				}
			}
			catch (const std::exception& e) {
				return failStagedLoad(SceneLoadStatus::SetupFailed,
					"Scene setup failed for '" + name + "': " + e.what());
			}
			catch (...) {
				return failStagedLoad(SceneLoadStatus::SetupFailed,
					"Scene setup failed for '" + name + "'");
			}
		}

		PreloadMeshes(*newScene);
		PreloadMaterialTextures(*newScene);

		const bool shouldActivate = !suspendLifecycle && (makeActive || !m_ActiveScene || !additive);
		if (shouldActivate) {
			try {
				EnsureDefaultCamera2D(*newScene);
			}
			catch (const std::exception& e) {
				return failStagedLoad(SceneLoadStatus::SetupFailed,
					"Default camera setup failed for scene '" + name + "': " + e.what());
			}
			catch (...) {
				return failStagedLoad(SceneLoadStatus::SetupFailed,
					"Default camera setup failed for scene '" + name + "'");
			}
		}

		if (emitNotifications && !suspendLifecycle) {
			notificationsStarted = true;
			try {
				ScenePreStartEvent e(name);
				ScriptEngine::RaiseBeforeSceneLoaded(name);
				Application* app = Application::GetInstance();
				if (app) app->DispatchEvent(e);
			}
			catch (const std::exception& e) {
				return failStagedLoad(SceneLoadStatus::BeforeStartFailed,
					"Before-start notification failed for scene '" + name + "': " + e.what());
			}
			catch (...) {
				return failStagedLoad(SceneLoadStatus::BeforeStartFailed,
					"Before-start notification failed for scene '" + name + "'");
			}
		}

		if (!suspendLifecycle) {
			// A new game world starts at zero again; a scene added to a running one joins its coordinates.
			if (!additive) WorldOrigin::Request(glm::dvec3(0.0)) && WorldOrigin::ApplyPending();
			else WorldOrigin::AdoptScene(*newScene);
			try {
				newScene->AwakeSystems(&awakenedSystemCount);
			}
			catch (const std::exception& e) {
				return failStagedLoad(SceneLoadStatus::AwakeFailed,
					"Awake failed for scene '" + name + "': " + e.what());
			}
			catch (...) {
				return failStagedLoad(SceneLoadStatus::AwakeFailed,
					"Awake failed for scene '" + name + "'");
			}

			try {
				newScene->StartSystems();
			}
			catch (const std::exception& e) {
				return failStagedLoad(SceneLoadStatus::StartFailed,
					"Start failed for scene '" + name + "': " + e.what());
			}
			catch (...) {
				return failStagedLoad(SceneLoadStatus::StartFailed,
					"Start failed for scene '" + name + "'");
			}
		}

		try {
			const size_t targetIndex = std::min(insertIndex.value_or(m_LoadedScenes.size()), m_LoadedScenes.size());
			m_LoadedScenes.insert(m_LoadedScenes.begin() + static_cast<std::ptrdiff_t>(targetIndex), newScene);
			inserted = true;
			newScene->m_IsLoaded = true;
			newScene->m_LifecycleSuspended = suspendLifecycle;
			if (shouldActivate) {
				m_ActiveScene = newScene.get();
			}
		}
		catch (const std::exception& e) {
			return failStagedLoad(SceneLoadStatus::CommitFailed,
				"Failed to commit scene '" + name + "': " + e.what());
		}
		catch (...) {
			return failStagedLoad(SceneLoadStatus::CommitFailed,
				"Failed to commit scene '" + name + "'");
		}

		if (emitNotifications && !suspendLifecycle) {
			try {
				ScenePostStartEvent e(name);
				ScriptEngine::RaiseSceneLoaded(name);
				Application* app = Application::GetInstance();
				if (app) app->DispatchEvent(e);
			}
			catch (const std::exception& e) {
				return failStagedLoad(SceneLoadStatus::AfterStartFailed,
					"After-start notification failed for scene '" + name + "': " + e.what());
			}
			catch (...) {
				return failStagedLoad(SceneLoadStatus::AfterStartFailed,
					"After-start notification failed for scene '" + name + "'");
			}
		}

		if (!additive) {
			UnloadAllScenesInternal(false, false, newScene.get());
			if (!suspendLifecycle) ScriptSystem::AwakeDeferredScripts(*newScene);
		}

		if (!suspendLifecycle) {
			FNK_CORE_ASSERT(m_ActiveScene, "Active Scene is null after loading");
		}
		return { SceneLoadStatus::Success, newScene, {} };
	}

	SceneLoadResult SceneManager::TryReloadSceneImpl(const std::string& name, bool restoreLiveState, const AsyncSceneLoad* preparedLoad) {
		auto it = FindLoadedSceneIterator(name);
		if (it == m_LoadedScenes.end()) {
			FNK_CORE_WARN_TAG("SceneManager", "ReloadScene: scene '{}' is not loaded", name);
			return { SceneLoadStatus::NotLoaded, {}, "Scene is not loaded" };
		}

		const size_t reloadIndex = static_cast<size_t>(std::distance(m_LoadedScenes.begin(), it));
		std::shared_ptr<Scene> scene = *it;
		const bool wasActive = m_ActiveScene == scene.get();
		const bool wasDirty = scene->IsDirty();
		if (!scene->m_Definition) {
			FNK_CORE_ERROR_TAG("SceneManager", "ReloadScene: scene '{}' has no definition", name);
			return { SceneLoadStatus::NotRegistered, scene, "Loaded scene has no definition" };
		}

		Json::Value snapshotRoot;
		SceneSetupCallback restoreSnapshot;
		if (restoreLiveState) {
			try {
				snapshotRoot = SceneSerializer::SerializeScene(*scene);
			}
			catch (const std::exception& e) {
				const std::string message = "Failed to snapshot scene '" + name + "': " + e.what();
				FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
				return { SceneLoadStatus::SnapshotFailed, scene, message };
			}
			catch (...) {
				const std::string message = "Failed to snapshot scene '" + name + "'";
				FNK_CORE_ERROR_TAG("SceneManager", "{}", message);
				return { SceneLoadStatus::SnapshotFailed, scene, message };
			}

			restoreSnapshot = [&snapshotRoot, wasDirty](Scene& restoredScene) {
				if (!SceneSerializer::DeserializeScene(restoredScene, snapshotRoot)) {
					FNK_CORE_ERROR_TAG("SceneManager", "ReloadScene: failed to restore snapshot for '{}'", restoredScene.GetName());
					return false;
				}

				// The snapshot holds coordinates of the running game; activation expects authored ones.
				WorldOrigin::ReleaseScene(restoredScene);
				if (wasDirty) {
					restoredScene.MarkDirty();
				}
				else {
					restoredScene.ClearDirty();
				}
				return true;
			};
		}

		// A restart is a real load from the game's point of view, so it raises the scene events; a reload stays silent.
		const bool emitNotifications = !restoreLiveState;
		SceneLoadResult result = LoadSceneInternal(name, true, std::move(restoreSnapshot), wasActive, reloadIndex,
			emitNotifications, false, preparedLoad);
		if (!result) {
			result.LoadedScene = scene;
			return result;
		}

		auto originalIt = std::find(m_LoadedScenes.begin(), m_LoadedScenes.end(), scene);
		if (originalIt != m_LoadedScenes.end()) {
			ReleaseScene(originalIt, emitNotifications);
			if (const auto newScene = result.LoadedScene.lock()) {
				// OnAwake may not load another scene, as in a first load.
				m_LoadInProgress = true;
				ScopeExit loadGuard([this]() { m_LoadInProgress = false; });
				ScriptSystem::AwakeDeferredScripts(*newScene);
			}
		}
		return result;
	}

	void SceneManager::RollbackSceneLoad(const std::shared_ptr<Scene>& scene, size_t awakenedSystemCount,
		bool emitNotifications, bool runDefinitionUnloadCallbacks) {
		if (!scene) {
			return;
		}
		ScopeExit definitionGuard([&scene]() { scene->m_Definition = nullptr; });

		const std::string sceneName = scene->GetName();

		if (emitNotifications) {
			try {
				ScriptEngine::RaiseBeforeSceneUnloaded(sceneName);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback before-unload notification failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback before-unload notification failed for '{}'", sceneName);
			}
			try {
				ScenePreStopEvent e(sceneName);
				Application* app = Application::GetInstance();
				if (app) app->DispatchEvent(e);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback pre-stop event failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback pre-stop event failed for '{}'", sceneName);
			}
		}

		if (scene->m_Definition && runDefinitionUnloadCallbacks) {
			try {
				const auto unloadCallbacks = scene->m_Definition->m_UnloadCallbacks;
				for (const auto& callback : unloadCallbacks) {
					try {
						callback(*scene);
					}
					catch (const std::exception& e) {
						FNK_CORE_ERROR_TAG("SceneManager", "Rollback unload callback failed for '{}': {}", sceneName, e.what());
					}
					catch (...) {
						FNK_CORE_ERROR_TAG("SceneManager", "Rollback unload callback failed for '{}'", sceneName);
					}
				}
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to snapshot rollback callbacks for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to snapshot rollback callbacks for '{}'", sceneName);
			}
		}

		scene->m_IsLoaded = false;
		try {
			scene->DestroyScene(awakenedSystemCount);
		}
		catch (const std::exception& e) {
			FNK_CORE_ERROR_TAG("SceneManager", "Rollback scene destroy failed for '{}': {}", sceneName, e.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Rollback scene destroy failed for '{}'", sceneName);
		}
		try {
			scene->ClearEntities();
		}
		catch (const std::exception& e) {
			FNK_CORE_ERROR_TAG("SceneManager", "Rollback entity cleanup failed for '{}': {}", sceneName, e.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Rollback entity cleanup failed for '{}'", sceneName);
		}

		try {
			SceneExtensions::NotifySceneDestroyed(*scene);
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneManager", "Rollback scene extension cleanup for '{}' failed", sceneName);
		}

		if (m_ActiveScene == scene.get()) {
			m_ActiveScene = nullptr;
		}
		RefreshActiveScene();
		if (m_ActiveScene) {
			try {
				EnsureDefaultCamera2D(*m_ActiveScene);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback active-camera setup failed: {}", e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback active-camera setup failed");
			}
		}

		if (emitNotifications) {
			try {
				ScriptEngine::RaiseSceneUnloaded(sceneName);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback unload notification failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback unload notification failed for '{}'", sceneName);
			}
			try {
				ScenePostStopEvent e(sceneName);
				Application* app = Application::GetInstance();
				if (app) app->DispatchEvent(e);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback post-stop event failed for '{}': {}", sceneName, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Rollback post-stop event failed for '{}'", sceneName);
			}
		}
	}
} // namespace Funke

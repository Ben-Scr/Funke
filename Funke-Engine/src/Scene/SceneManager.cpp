#include "pch.hpp"
#include "Video/VideoPlayerSystem.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneManagerInternal.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Systems/AnimatorSystem.hpp"
#include "Systems/AudioUpdateSystem.hpp"
#include "Systems/LocalizedTextSystem.hpp"
#include "Systems/UIEventSystem.hpp"
#include "Systems/UIFocusSystem.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Core/Application.hpp"
#include "Core/ApplicationConfig.hpp"
#include "Core/Exceptions.hpp"
#include "Core/EngineModules.hpp"
#if FUNKE_WITH_2D
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Systems/ParticleUpdateSystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/Graphics/Camera3DComponent.hpp"
#if FUNKE_WITH_PHYSICS3D
#include "Physics3D/PhysicsSystem3D.hpp"
#endif
#include "Systems/Particle3DUpdateSystem.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Systems/CameraFollowRigSystem.hpp"
#endif

#include <algorithm>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Funke {
	using SceneManagerDetail::ScopeExit;

	namespace SceneManagerDetail {
		bool TryCreateDefaultCamera2D(Scene& scene,
			bool rendererAvailable,
			bool applicationEnabled,
			bool sceneEnabled,
			bool sceneWillBeActive) {
#if FUNKE_WITH_2D
			if (!rendererAvailable || !applicationEnabled || !sceneEnabled || !sceneWillBeActive) {
				return false;
			}

			auto cameras = scene.GetRegistry().view<Camera2DComponent>();
			if (cameras.begin() != cameras.end()) {
				return false;
			}
#if FUNKE_WITH_3D
			// A 3D scene renders through its Camera3D; a fallback 2D camera would clear over it.
			auto cameras3D = scene.GetRegistry().view<Camera3DComponent>();
			if (cameras3D.begin() != cameras3D.end()) {
				return false;
			}
#endif

			Entity camera = scene.CreateRuntimeEntity("Main Camera");
			camera.AddComponent<Camera2DComponent>();
			return true;
#else
			(void)scene; (void)rendererAvailable; (void)applicationEnabled; (void)sceneEnabled; (void)sceneWillBeActive;
			return false;
#endif
		}
	}

	namespace {
		ApplicationConfig GetActiveAppConfig() {
			Application* app = Application::GetInstance();
			return app ? app->GetConfiguration() : ApplicationConfig{};
		}

		SceneLoadResult WrongThreadLoadResult() {
			return { SceneLoadStatus::WrongThread, {}, "SceneManager load operations must be called on the main thread" };
		}

		void AddStandardSceneSystems(SceneDefinition& definition) {
			const ApplicationConfig config = GetActiveAppConfig();
#if FUNKE_WITH_2D
			const bool with2D = EngineModules::IsActive(EngineModule::TwoD);
#endif
#if FUNKE_WITH_3D
			const bool with3D = EngineModules::IsActive(EngineModule::ThreeD);
#endif

			// TransformHierarchy runs first so all subsequent systems see up-to-date world transforms.
#if FUNKE_WITH_2D
			if (with2D) definition.AddSystem<TransformHierarchySystem>();
#endif
#if FUNKE_WITH_3D
			if (with3D) {
				definition.AddSystem<Transform3DHierarchySystem>();
#if FUNKE_WITH_PHYSICS3D
				if (EngineModules::IsActive(EngineModule::Physics3D)) definition.AddSystem<PhysicsInterpolationSystem3D>();
#endif
				definition.AddSystem<CameraFollowRigSystem>();
			}
#endif

			if (config.EnableSceneRendering) {
				definition.AddSystem<UILayoutSystem>();
			}

#if FUNKE_WITH_2D
			if (config.EnableSceneRendering && with2D) {
				definition.AddSystem<ParticleUpdateSystem>();
			}
#endif
#if FUNKE_WITH_3D
			if (with3D) {
				definition.AddSystem<Particle3DUpdateSystem>();
				definition.AddSystem<SkinnedMeshAnimationSystem>();
			}
#endif

			if (config.EnableScripting) {
				definition.AddSystem<ScriptSystem>();
			}

			// After the scripts so parameters they set apply this frame; before 3D physics reads kinematic bodies.
			definition.AddSystem<AnimatorSystem>();
			if (config.EnableSceneRendering) definition.AddSystem<VideoPlayerSystem>();

#if FUNKE_WITH_PHYSICS3D
			// After ScriptSystem: forces applied in OnFixedUpdate land in the same step. Idle (no world)
			// until play mode finds a 3D physics component.
			if (EngineModules::IsActive(EngineModule::Physics3D)) definition.AddSystem<PhysicsSystem3D>();
#endif

			if (config.EnableAudio) {
				definition.AddSystem<AudioUpdateSystem>();
			}

			// UIFocusSystem MUST run before UIEventSystem: it promotes mouse-focus and sets the Activate flag that UIEventSystem's hit-test reads.
			if (config.EnableSceneRendering) {
				definition.AddSystem<UIFocusSystem>();
			}

			if (config.EnableSceneRendering) {
				definition.AddSystem<UIEventSystem>();
				definition.AddSystem<LocalizedTextSystem>();
			}
		}
	}

	SceneManager& SceneManager::Get() {
		if (!Application::IsMainThread()) {
			FNK_THROW(FunkeErrorCode::InvalidArgument, "SceneManager operation must be called on the main thread");
		}
		SceneManager* manager = TryGet();
		if (!manager) {
			FNK_THROW(FunkeErrorCode::NotInitialized, "SceneManager is not available before the Application instance exists");
		}
		return *manager;
	}

	SceneManager* SceneManager::TryGet() noexcept {
		if (!Application::IsMainThread()) {
			return nullptr;
		}
		Application* app = Application::GetInstance();
		return app ? app->GetSceneManager() : nullptr;
	}

	ComponentRegistry& SceneManager::GetComponentRegistry() {
		return Get().m_ComponentRegistry;
	}

	ComponentRegistry& SceneManager::GetComponentRegistryOrBuiltIn() {
		// TryGet is null off the main thread (the editor's build worker), which must not touch the live registry.
		if (SceneManager* manager = TryGet()) {
			return manager->m_ComponentRegistry;
		}
		// Without it, registry-serialized components vanish when a headless tool rewrites a scene.
		static ComponentRegistry s_BuiltInRegistry;
		static const bool s_Registered = (RegisterBuiltInComponents(s_BuiltInRegistry), true);
		(void)s_Registered;
		return s_BuiltInRegistry;
	}

	const std::vector<SceneManager::EntityPresetInfo>& SceneManager::GetEntityPresets() {
		if (SceneManager* manager = TryGet()) {
			return manager->m_EntityPresets;
		}
		static const std::vector<EntityPresetInfo> empty;
		return empty;
	}

	bool SceneManager::IsInitialized() noexcept {
		SceneManager* manager = TryGet();
		return manager && manager->m_IsInitialized;
	}

	size_t SceneManager::GetLoadedSceneCount() noexcept {
		SceneManager* manager = TryGet();
		return manager ? manager->m_LoadedScenes.size() : 0;
	}

	Scene* SceneManager::GetLoadedSceneAt(size_t index) noexcept {
		SceneManager* manager = TryGet();
		return manager && index < manager->m_LoadedScenes.size() ? manager->m_LoadedScenes[index].get() : nullptr;
	}

	void SceneManager::RegisterEntityPreset(EntityPresetInfo preset) {
		Get().RegisterEntityPresetImpl(std::move(preset));
	}

	void SceneManager::SetRegistrationOwner(uint32_t owner) noexcept {
		if (SceneManager* manager = TryGet()) {
			manager->m_ComponentRegistry.SetRegistrationOwner(owner);
		}
	}

	bool SceneManager::UnregisterOwner(uint32_t owner) {
		SceneManager* manager = TryGet();
		if (!manager) return false;
		if (owner == 0) return true;
		manager->m_ComponentRegistry.UnregisterOwner(owner);
		std::erase_if(manager->m_EntityPresets, [owner](const EntityPresetInfo& preset) {
			return preset.OwnerId == owner;
		});
		return true;
	}

	void SceneManager::RegisterEntityPresetImpl(EntityPresetInfo preset) {
		if (preset.MenuPath.empty() || preset.Label.empty() || !preset.Create) {
			return;
		}
		if (preset.OwnerId == 0) {
			preset.OwnerId = m_ComponentRegistry.GetRegistrationOwner();
		}
		if (!preset.Module) {
			preset.Module = m_ComponentRegistry.GetRegistrationModule();
		}

		for (EntityPresetInfo& existing : m_EntityPresets) {
			if (existing.MenuPath == preset.MenuPath && existing.Label == preset.Label) {
				existing = std::move(preset);
				return;
			}
		}
		m_EntityPresets.push_back(std::move(preset));
	}

	SceneDefinition& SceneManager::RegisterScene(const std::string& name) {
		return Get().RegisterSceneImpl(name);
	}

	SceneLoadResult SceneManager::TryLoadScene(const std::string& name) {
		if (!Application::IsMainThread()) {
			return WrongThreadLoadResult();
		}
		SceneManager* manager = TryGet();
		if (!manager) {
			return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not available" };
		}
		return manager->TryLoadSceneImpl(name);
	}

	SceneLoadResult SceneManager::TryLoadSceneAdditive(const std::string& name) {
		if (!Application::IsMainThread()) {
			return WrongThreadLoadResult();
		}
		SceneManager* manager = TryGet();
		if (!manager) {
			return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not available" };
		}
		return manager->TryLoadSceneAdditiveImpl(name);
	}

	SceneLoadResult SceneManager::TryLoadSceneAdditiveSuspended(const std::string& name) {
		if (!Application::IsMainThread()) {
			return WrongThreadLoadResult();
		}
		SceneManager* manager = TryGet();
		if (!manager) {
			return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not available" };
		}
		return manager->TryLoadSceneAdditiveSuspendedImpl(name);
	}

	SceneLoadResult SceneManager::StageSceneSnapshot(const std::string& name, const Json::Value& snapshot) {
		if (!Application::IsMainThread()) return WrongThreadLoadResult();
		auto* manager = TryGet();
		if (!manager) return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not available" };
		return manager->LoadSceneInternal(name, true, {}, false, std::nullopt, false, true, nullptr, &snapshot);
	}

	void SceneManager::CancelPendingSceneLoads() {
		if (auto* manager = TryGet()) manager->CancelAllAsyncSceneLoads();
	}

	bool SceneManager::RetargetSceneFile(const std::string& from, const std::string& to, const std::string& path, bool validateOnly) {
		auto* manager = TryGet();
		if (!manager || manager->m_LoadInProgress || manager->m_ReleaseDepth || to.empty() || path.empty()) return false;
		if (from != to && manager->HasSceneDefinitionImpl(to)) return false;
		// Unopened assets may not have a scene definition yet.
		if (!manager->HasSceneDefinitionImpl(from)) return true;
		auto* definition = manager->GetSceneDefinition(from);
		for (const auto& load : manager->m_AsyncSceneLoads)
			if (load->Name == from || load->Name == to) return false;
		auto& steps = definition->m_LoadCallbacks;
		if (steps.size() != 1 || steps.front().FilePath.empty()) return false;
		if (validateOnly) return true;
		steps.front().FilePath = path;
		if (from != to) {
			auto node = manager->m_SceneDefinitions.extract(from);
			node.key() = to;
			manager->m_SceneDefinitions.insert(std::move(node));
			definition->m_Name = to;
			std::replace(manager->m_SceneDefinitionOrder.begin(), manager->m_SceneDefinitionOrder.end(), from, to);
			for (const auto& scene : manager->m_LoadedScenes)
				if (scene && scene->m_Definition == definition) scene->SetName(to);
		}
		return true;
	}

	SceneLoadResult SceneManager::TryReloadScene(const std::string& name) {
		if (!Application::IsMainThread()) {
			return WrongThreadLoadResult();
		}
		SceneManager* manager = TryGet();
		if (!manager) {
			return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not available" };
		}
		return manager->TryReloadSceneImpl(name);
	}

	SceneLoadResult SceneManager::TryRestartScene(const std::string& name) {
		if (!Application::IsMainThread()) {
			return WrongThreadLoadResult();
		}
		SceneManager* manager = TryGet();
		if (!manager) {
			return { SceneLoadStatus::NotInitialized, {}, "SceneManager is not available" };
		}
		return manager->TryReloadSceneImpl(name, false);
	}

	std::weak_ptr<Scene> SceneManager::LoadScene(const std::string& name) {
		return TryLoadScene(name).LoadedScene;
	}

	std::weak_ptr<Scene> SceneManager::LoadSceneAdditive(const std::string& name) {
		return TryLoadSceneAdditive(name).LoadedScene;
	}

	std::weak_ptr<Scene> SceneManager::ReloadScene(const std::string& name) {
		SceneLoadResult result = TryReloadScene(name);
		return result ? result.LoadedScene : std::weak_ptr<Scene>{};
	}

	void SceneManager::UnloadScene(const std::string& name) {
		if (SceneManager* manager = TryGet()) manager->UnloadSceneImpl(name);
	}

	void SceneManager::UnloadAllScenes(bool includePersistent) {
		if (SceneManager* manager = TryGet()) manager->UnloadAllScenesImpl(includePersistent);
	}

	void SceneManager::UnregisterScene(const std::string& name) {
		if (SceneManager* manager = TryGet()) manager->UnregisterSceneImpl(name);
	}

	std::vector<std::weak_ptr<Scene>> SceneManager::GetLoadedScenes() {
		SceneManager* manager = TryGet();
		return manager ? manager->GetLoadedScenesImpl() : std::vector<std::weak_ptr<Scene>>{};
	}

	std::weak_ptr<Scene> SceneManager::GetLoadedScene(const std::string& name) {
		SceneManager* manager = TryGet();
		return manager ? manager->GetLoadedSceneImpl(name) : std::weak_ptr<Scene>{};
	}

	Scene* SceneManager::GetActiveScene() {
		SceneManager* manager = TryGet();
		return manager ? manager->GetActiveSceneImpl() : nullptr;
	}

	bool SceneManager::SetActiveScene(const std::string& name) {
		SceneManager* manager = TryGet();
		return manager && manager->SetActiveSceneImpl(name);
	}

	bool SceneManager::SetActiveScene(const Scene& scene) {
		SceneManager* manager = TryGet();
		return manager && manager->SetActiveSceneImpl(scene);
	}

	bool SceneManager::MoveLoadedScene(const std::string& name, size_t newIndex) {
		SceneManager* manager = TryGet();
		return manager && manager->MoveLoadedSceneImpl(name, newIndex);
	}

	bool SceneManager::HasSceneDefinition(const std::string& name) {
		SceneManager* manager = TryGet();
		return manager && manager->HasSceneDefinitionImpl(name);
	}

	bool SceneManager::IsSceneLoaded(const std::string& name) {
		SceneManager* manager = TryGet();
		return manager && manager->IsSceneLoadedImpl(name);
	}

	std::vector<std::string> SceneManager::GetRegisteredSceneNames() {
		SceneManager* manager = TryGet();
		return manager ? manager->GetRegisteredSceneNamesImpl() : std::vector<std::string>{};
	}

	std::vector<std::string> SceneManager::GetLoadedSceneNames() {
		SceneManager* manager = TryGet();
		return manager ? manager->GetLoadedSceneNamesImpl() : std::vector<std::string>{};
	}

	void SceneManager::Initialize() {
		if (m_IsInitialized) {
			FNK_CORE_WARN_TAG("SceneManager", "Initialize called more than once");
			return;
		}
		if (m_SceneDefinitions.empty()) {
			FNK_CORE_ERROR_TAG("SceneManager", "No scenes were registered before SceneManager initialization");
			return;
		}

		m_IsInitialized = true;
		m_ShuttingDown = false;
		RegisterCoreComponents();
	}

	void SceneManager::RegisterCoreComponents() {
		RegisterBuiltInComponents(m_ComponentRegistry);
#if FUNKE_WITH_3D
		m_ComponentRegistry.SetRegistrationModule(EngineModule::ThreeD);
		RegisterBuiltIn3DEntityPresets();
		m_ComponentRegistry.SetRegistrationModule(std::nullopt);
#endif
	}

	void SceneManager::Shutdown() {
		m_ShuttingDown = true;
		m_StartupSceneCompletion = {};
		m_StartupQueueReady = false;
		CancelAllAsyncSceneLoads();
		auto operations = std::move(m_AsyncSceneLoads);
		for (const auto& operation : operations) {
			if (operation->Worker.valid()) operation->Worker.wait();
			if (operation->StagedScene) RollbackSceneLoad(operation->StagedScene, 0, false, true);
			if (operation->Completion) {
				FUNKE_TRY_CATCH_LOG(operation->Completion(operation->Id,
					SceneLoadResult{ SceneLoadStatus::Cancelled, {}, "SceneManager is shutting down" }));
			}
		}
		UnloadAllScenesInternal(true, false);
		m_SuspendedRecoveryStates.clear();
		m_SceneDefinitions.clear();
		m_SceneDefinitionOrder.clear();
		m_ActiveScene = nullptr;
		m_IsInitialized = false;
	}

	SceneDefinition& SceneManager::RegisterSceneImpl(const std::string& name) {
		auto [it, inserted] = m_SceneDefinitions.emplace(name, std::make_unique<SceneDefinition>(name));
		if (!inserted) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene definition '{}' already exists", name);
			return *it->second;
		}

		m_SceneDefinitionOrder.push_back(name);
		SceneDefinition& definition = *it->second;
		AddStandardSceneSystems(definition);
		return definition;
	}

	void SceneManager::UnregisterSceneImpl(const std::string& name) {
		if (m_LoadInProgress) {
			FNK_CORE_WARN_TAG("SceneManager", "Cannot unregister scene '{}' while a scene load is in progress", name);
			return;
		}
		if (m_ReleaseDepth != 0) {
			FNK_CORE_WARN_TAG("SceneManager", "Cannot unregister scene '{}' from a scene unload callback", name);
			return;
		}
		auto it = m_SceneDefinitions.find(name);
		if (it == m_SceneDefinitions.end()) {
			return;
		}
		const SceneDefinition* definition = it->second.get();
		const auto pendingLoads = m_AsyncSceneLoads;
		for (const auto& operation : pendingLoads) {
			if (operation->Name == name) {
				operation->Cancelled = true;
				if (operation->StagedScene) {
					m_LoadInProgress = true;
					ScopeExit loadGuard([this]() { m_LoadInProgress = false; });
					RollbackSceneLoad(operation->StagedScene, 0, false, true);
					operation->StagedScene.reset();
				}
			}
		}
		for (;;) {
			auto loadedIt = std::find_if(m_LoadedScenes.begin(), m_LoadedScenes.end(), [definition](const std::shared_ptr<Scene>& scene) {
				return scene && scene->m_Definition == definition;
			});
			if (loadedIt == m_LoadedScenes.end()) {
				break;
			}
			ReleaseScene(loadedIt);
		}
		auto eraseIt = m_SceneDefinitions.find(name);
		if (eraseIt != m_SceneDefinitions.end() && eraseIt->second.get() == definition) {
			m_SceneDefinitions.erase(eraseIt);
		}
		m_SceneDefinitionOrder.erase(
			std::remove(m_SceneDefinitionOrder.begin(), m_SceneDefinitionOrder.end(), name),
			m_SceneDefinitionOrder.end());
	}

	std::vector<std::weak_ptr<Scene>> SceneManager::GetLoadedScenesImpl() {
		std::vector<std::weak_ptr<Scene>> loadedScenes;
		loadedScenes.reserve(m_LoadedScenes.size());
		for (const std::shared_ptr<Scene>& scene : m_LoadedScenes) {
			loadedScenes.emplace_back(scene);
		}
		return loadedScenes;
	}

	std::weak_ptr<Scene> SceneManager::GetLoadedSceneImpl(const std::string& name) {
		auto it = FindLoadedSceneIterator(name);
		if (it == m_LoadedScenes.end()) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' is not loaded", name);
			return {};
		}
		return std::weak_ptr(*it);
	}

	Scene* SceneManager::GetActiveSceneImpl() const {
		return m_ActiveScene;
	}

	bool SceneManager::SetActiveSceneImpl(const std::string& name) {
		auto it = FindLoadedSceneIterator(name);
		if (it == m_LoadedScenes.end()) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' is not loaded, load it first", name);
			return false;
		}
		if ((*it)->IsLifecycleSuspended()) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' must be activated before it can become active", name);
			return false;
		}
		m_ActiveScene = it->get();
		EnsureDefaultCamera2D(*m_ActiveScene);
		return true;
	}

	bool SceneManager::SetActiveSceneImpl(const Scene& scene) {
		auto it = std::find_if(m_LoadedScenes.begin(), m_LoadedScenes.end(), [&scene](const std::shared_ptr<Scene>& loadedScene) {
			return loadedScene && loadedScene.get() == &scene;
		});
		if (it == m_LoadedScenes.end()) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' is not loaded, load it first", scene.GetName());
			return false;
		}
		if ((*it)->IsLifecycleSuspended()) {
			FNK_CORE_WARN_TAG("SceneManager", "Scene '{}' must be activated before it can become active", scene.GetName());
			return false;
		}
		m_ActiveScene = it->get();
		EnsureDefaultCamera2D(*m_ActiveScene);
		return true;
	}

	bool SceneManager::MoveLoadedSceneImpl(const std::string& name, size_t newIndex) {
		auto it = FindLoadedSceneIterator(name);
		if (it == m_LoadedScenes.end()) {
			FNK_CORE_WARN_TAG("SceneManager", "MoveLoadedScene: scene '{}' is not loaded", name);
			return false;
		}
		if (m_LoadedScenes.empty()) {
			return false;
		}

		const size_t oldIndex = static_cast<size_t>(std::distance(m_LoadedScenes.begin(), it));
		const size_t finalIndex = std::min(newIndex, m_LoadedScenes.size() - 1);
		if (oldIndex == finalIndex) {
			return false;
		}

		std::shared_ptr<Scene> scene = std::move(*it);
		m_LoadedScenes.erase(it);
		const size_t insertIndex = std::min(finalIndex, m_LoadedScenes.size());
		m_LoadedScenes.insert(m_LoadedScenes.begin() + static_cast<std::ptrdiff_t>(insertIndex), std::move(scene));
		return true;
	}

	bool SceneManager::HasSceneDefinitionImpl(const std::string& name) const {
		return m_SceneDefinitions.find(name) != m_SceneDefinitions.end();
	}

	bool SceneManager::IsSceneLoadedImpl(const std::string& name) const {
		return FindLoadedSceneIterator(name) != m_LoadedScenes.end();
	}

	std::vector<std::string> SceneManager::GetRegisteredSceneNamesImpl() const {
		return m_SceneDefinitionOrder;
	}
	std::vector<std::string> SceneManager::GetLoadedSceneNamesImpl() const {
		std::vector<std::string> names;
		names.reserve(m_LoadedScenes.size());
		for (const auto& scene : m_LoadedScenes) {
			names.push_back(scene->GetName());
		}
		return names;
	}

	void SceneManager::UpdateScenes() {
		const auto scenes = m_LoadedScenes;
		for (const auto& scene : scenes) {
			if (scene && scene->IsLoaded() && !scene->IsLifecycleSuspended()) scene->UpdateSystems();
		}
	}

	void SceneManager::OnPreRenderScenes() {
		const auto scenes = m_LoadedScenes;
		for (const auto& scene : scenes) {
			if (scene && scene->IsLoaded() && !scene->IsLifecycleSuspended()) scene->OnPreRenderSystems();
		}
	}

	void SceneManager::FixedUpdateScenes() {
		const auto scenes = m_LoadedScenes;
		for (const auto& scene : scenes) {
			if (scene && scene->IsLoaded() && !scene->IsLifecycleSuspended()) scene->FixedUpdateSystems();
		}
#if FUNKE_WITH_PHYSICS3D
		PhysicsSystem3D::FixedUpdateLoadedScenes();
#endif
	}

	void SceneManager::InitializeStartupScenes() {
		ScriptHosts::RegisterNativeStructs();
		if (!m_IsInitialized) {
			FNK_CORE_ERROR_TAG("SceneManager", "InitializeStartupScenes called before Initialize");
			return;
		}

		const std::vector<std::string> startupSceneNames = m_SceneDefinitionOrder;
		for (const std::string& name : startupSceneNames) {
			auto definitionIt = m_SceneDefinitions.find(name);
			if (definitionIt == m_SceneDefinitions.end()) {
				continue;
			}

			SceneDefinition* definition = definitionIt->second.get();
			if (!definition->IsStartupScene()) {
				continue;
			}
			try {
				if (m_ActiveScene == nullptr) {
					LoadSceneInternal(name, false);
				}
				else {
					LoadSceneInternal(name, true);
				}
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to load startup scene '{}': {}", name, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to load startup scene '{}'", name);
			}
		}

		if (m_LoadedScenes.empty() && !m_SceneDefinitionOrder.empty()) {
			const std::string fallbackScene = m_SceneDefinitionOrder.front();
			if (!LoadSceneInternal(fallbackScene, false)) {
				FNK_CORE_ERROR_TAG("SceneManager", "Failed to load fallback scene '{}'", fallbackScene);
			}
			else {
				FNK_CORE_WARN_TAG("SceneManager", "Loaded fallback scene '{}'", fallbackScene);
			}
		}
	}

	SceneDefinition* SceneManager::GetSceneDefinition(const std::string& name) {
		auto it = m_SceneDefinitions.find(name);
		if (it == m_SceneDefinitions.end()) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene definition '{}' not found, call RegisterScene() first", name);
			return nullptr;
		}
		return it->second.get();
	}

	const SceneDefinition* SceneManager::GetSceneDefinition(const std::string& name) const {
		auto it = m_SceneDefinitions.find(name);
		if (it == m_SceneDefinitions.end()) {
			FNK_CORE_ERROR_TAG("SceneManager", "Scene definition '{}' not found, call RegisterScene() first", name);
			return nullptr;
		}
		return it->second.get();
	}

	SceneManager::LoadedSceneList::iterator SceneManager::FindLoadedSceneIterator(const std::string& name) {
		return std::find_if(m_LoadedScenes.begin(), m_LoadedScenes.end(), [&name](const std::shared_ptr<Scene>& scene) {
			return scene && scene->GetName() == name;
			});
	}

	SceneManager::LoadedSceneList::const_iterator SceneManager::FindLoadedSceneIterator(const std::string& name) const {
		return std::find_if(m_LoadedScenes.begin(), m_LoadedScenes.end(), [&name](const std::shared_ptr<Scene>& scene) {
			return scene && scene->GetName() == name;
			});
	}

	void SceneManager::EnsureDefaultCamera2D(Scene& scene) {
		Application* app = Application::GetInstance();
		if (!app || Application::IsShuttingDown() || !scene.m_Definition) {
			return;
		}

		SceneManagerDetail::TryCreateDefaultCamera2D(scene,
			app->GetRenderer2D() != nullptr,
			app->m_Configuration.AutoCreateDefaultCamera2D,
			scene.m_Definition->m_AutoCreateDefaultCamera2D,
			true);
	}

	void SceneManager::RefreshActiveScene() {
		if (m_ActiveScene != nullptr) {
			return;
		}

		for (const auto& loadedScene : m_LoadedScenes) {
			if (loadedScene && loadedScene->IsLoaded() && !loadedScene->IsLifecycleSuspended()) {
				m_ActiveScene = loadedScene.get();
				break;
			}
		}
	}
} // namespace Funke

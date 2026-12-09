#include "pch.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Profiling/Profiler.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneExtensions.hpp"
#include "Scene/Scene.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <exception>
#include <future>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "SceneDefinition.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Systems/AnimatorSystem.hpp"
#include "Systems/AudioUpdateSystem.hpp"
#include "Systems/LocalizedTextSystem.hpp"
#include "Systems/UIEventSystem.hpp"
#include "Systems/UIFocusSystem.hpp"
#include "Systems/UILayoutSystem.hpp"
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
#include "Core/EngineModules.hpp"
#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scene/SceneExecutionContext.hpp"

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


namespace Funke {
	struct SceneManager::AsyncSceneLoad {
		struct PreparedFiles {
			std::vector<Json::Value> Roots;
			std::vector<uint64_t> References;
			std::vector<std::shared_ptr<const Json::Value>> Prefabs;
			std::string Error;
		};
		uint64_t Id = 0;
		std::string Name;
		bool Additive = false;
		bool Cancelled = false;
		bool Started = false;
		bool Preload = false;
		bool Ready = false;
		SceneLoadProgress Progress;
		std::unordered_set<uint64_t> SeenReferences;
		size_t NextReference = 0;
		std::vector<std::pair<uint64_t, std::string>> PendingPrefabs;
		std::vector<uint64_t> Assets;
		std::vector<uint64_t> AssetRequests;
		size_t NextAsset = 0;
		size_t Step = 0;
		size_t PreviousEntities = 0;
		SceneSerializer::SceneLoadState EntityState;
		std::shared_ptr<Scene> StagedScene;
		SceneLoadCompletion Completion;
		std::vector<SceneDefinition::LoadStep> Steps;
		std::future<PreparedFiles> Worker;
		PreparedFiles Prepared;
		~AsyncSceneLoad() {
			for (uint64_t request : AssetRequests) AssetLoader::Release(request);
			for (uint64_t asset : Assets) AssetLoader::ReleaseAsset(asset);
		}
	};

	namespace {
		// File and prefab preparation: a worker where threads exist; otherwise deferred to the next pump on the
		// main thread (browser builds), so loading stays cooperative instead of failing.
		constexpr std::launch k_PreparationLaunch = FNK_PLATFORM_HAS_THREADS ? std::launch::async : std::launch::deferred;

		void CollectSceneAssetReferences(const Json::Value& value, std::vector<uint64_t>& references, bool assetField = false) {
			if (value.IsObject()) {
				for (const auto& [key, child] : value.GetObject()) {
					if (key == "uuid" || key == "sceneId" || key == "parentUuid" || key == "RuntimeID"
						|| key == "SceneGUID" || key == "SourceEntityId") continue;
					const bool reference = key.find("Asset") != std::string::npos || key.find("asset") != std::string::npos
						|| key.find("Guid") != std::string::npos || key.find("GUID") != std::string::npos
						|| key == "customMesh" || key == "material" || key == "texture" || key == "shader" || key == "clip";
					CollectSceneAssetReferences(child, references, reference);
				}
			}
			else if (value.IsArray()) {
				for (const auto& child : value.GetArray()) CollectSceneAssetReferences(child, references, assetField);
			}
			else if (assetField) {
				uint64_t id = 0;
				if (value.IsString()) {
					const std::string text = value.AsStringOr();
					const auto result = std::from_chars(text.data(), text.data() + text.size(), id);
					if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return;
				}
				else if (value.IsNumber() && value.GetNumberKind() != Json::Value::NumberKind::Double) id = value.AsUInt64Or(0);
				if (id != 0) references.push_back(id);
			}
		}
	}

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
		uint64_t g_NextSceneLoadId = 1;
		template<typename TAction>
		class ScopeExit {
		public:
			explicit ScopeExit(TAction action)
				: m_Action(std::move(action)) {
			}

			~ScopeExit() { m_Action(); }

			ScopeExit(const ScopeExit&) = delete;
			ScopeExit& operator=(const ScopeExit&) = delete;

		private:
			TAction m_Action;
		};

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

	uint64_t SceneManager::LoadSceneAsync(const std::string& name, bool additive, SceneLoadCompletion completion) {
		if (!Application::IsMainThread()) return 0;
		SceneManager* manager = TryGet();
		if (!manager || !manager->m_IsInitialized || manager->m_ShuttingDown) return 0;
		auto operation = std::make_shared<AsyncSceneLoad>();
		operation->Id = g_NextSceneLoadId++;
		operation->Name = name;
		operation->Additive = additive;
		operation->Completion = std::move(completion);
		if (const auto* definition = manager->GetSceneDefinition(name)) {
			operation->Steps = definition->m_LoadCallbacks;
			for (const auto& step : operation->Steps) {
				if (!step.Callback && step.FilePath.empty()) operation->Prepared.Error = "Scene file path is empty";
			}
		}
		else {
			operation->Prepared.Error = "Scene definition is not registered";
		}
		manager->m_AsyncSceneLoads.push_back(operation);
		return operation->Id;
	}

	bool SceneManager::CancelSceneLoad(uint64_t operationId) {
		if (!Application::IsMainThread()) return false;
		SceneManager* manager = TryGet();
		if (!manager) return false;
		for (const auto& operation : manager->m_AsyncSceneLoads) {
			if (operation->Id == operationId) {
				operation->Cancelled = true;
				return true;
			}
		}
		return false;
	}

	uint64_t SceneManager::PreloadSceneAsync(const std::string& name, SceneLoadCompletion completion) {
		const uint64_t id = LoadSceneAsync(name, false, std::move(completion));
		if (id != 0) Get().m_AsyncSceneLoads.back()->Preload = true;
		return id;
	}

	bool SceneManager::ActivatePreloadedScene(uint64_t operationId, bool additive, SceneLoadCompletion completion) {
		if (!Application::IsMainThread()) return false;
		SceneManager* manager = TryGet();
		if (!manager || manager->m_ShuttingDown) return false;
		for (const auto& operation : manager->m_AsyncSceneLoads) {
			if (operation->Id != operationId || !operation->Preload || !operation->Ready || operation->Cancelled) continue;
			operation->Preload = false;
			operation->Additive = additive;
			operation->Completion = std::move(completion);
			operation->Progress.Phase = SceneLoadPhase::CreatingEntities;
			operation->Progress.Progress = 0.5f;
			return true;
		}
		return false;
	}

	std::optional<SceneLoadProgress> SceneManager::GetSceneLoadProgress(uint64_t operationId) {
		if (!Application::IsMainThread()) return std::nullopt;
		if (SceneManager* manager = TryGet()) {
			for (const auto& operation : manager->m_AsyncSceneLoads)
				if (operation->Id == operationId) return operation->Progress;
		}
		return std::nullopt;
	}

	void SceneManager::SetAsyncSceneLoadBudget(double milliseconds, size_t maxEntitiesPerFrame) {
		if (!Application::IsMainThread() || !std::isfinite(milliseconds) || milliseconds <= 0 || maxEntitiesPerFrame == 0) return;
		if (SceneManager* manager = TryGet()) {
			manager->m_AsyncSceneLoadBudgetMs = milliseconds;
			manager->m_AsyncSceneLoadMaxEntities = maxEntitiesPerFrame;
		}
	}

	double SceneManager::GetAsyncSceneLoadBudgetMs() {
		const SceneManager* manager = TryGet();
		return manager ? manager->m_AsyncSceneLoadBudgetMs : 2.0;
	}

	size_t SceneManager::GetAsyncSceneLoadMaxEntities() {
		const SceneManager* manager = TryGet();
		return manager ? manager->m_AsyncSceneLoadMaxEntities : 128;
	}

	void SceneManager::PumpAsyncSceneLoads() {
		if (m_StartupQueueReady && !m_ShuttingDown && !m_LoadInProgress && m_ReleaseDepth == 0) {
			m_StartupQueueReady = false;
			const std::string retry = std::exchange(m_StartupRetryName, {});
			if (!retry.empty() && !LoadSceneInternal(retry, m_ActiveScene != nullptr))
				FNK_CORE_ERROR_TAG("SceneManager", "Startup recovery failed for '{}'", retry);
			PumpStartupSceneQueue();
		}
		if (m_AsyncSceneLoads.empty() || m_ShuttingDown || m_LoadInProgress || m_ReleaseDepth != 0) return;
		const auto next = std::find_if(m_AsyncSceneLoads.begin(), m_AsyncSceneLoads.end(), [](const auto& candidate) {
			return candidate->Cancelled || !candidate->Preload || !candidate->Ready;
		});
		if (next == m_AsyncSceneLoads.end()) return;
		LoadingScope pumpTiming("Scene.Pump", m_AsyncSceneLoadBudgetMs);
		const auto operation = *next;
		auto complete = [&](SceneLoadResult result) {
			std::erase(m_AsyncSceneLoads, operation);
			if (!result && operation->StagedScene) {
				RollbackSceneLoad(operation->StagedScene, 0, false, true);
				operation->StagedScene.reset();
			}
			if (!operation->Completion) return;
			try {
				operation->Completion(operation->Id, result);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("SceneManager", "Async scene completion failed: {}", e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneManager", "Async scene completion failed");
			}
		};
		// Keep an in-flight future alive until ready; its destructor would otherwise block this frame.
		// Without threads the work is deferred: it runs on this thread at Worker.get() below, one step per pump.
		if (operation->Worker.valid()) {
			const auto state = operation->Worker.wait_for(std::chrono::seconds(0));
			if (state != std::future_status::ready && (FNK_PLATFORM_HAS_THREADS || state != std::future_status::deferred)) return;
		}
		if (operation->Cancelled) {
			complete({ SceneLoadStatus::Cancelled, {}, "Scene loading was cancelled" });
			return;
		}
		if (!operation->Started && operation->Prepared.Error.empty()) {
			operation->Started = true;
			operation->Progress.Phase = SceneLoadPhase::ReadingFiles;
			std::vector<std::string> paths;
			for (const auto& step : operation->Steps) paths.push_back(step.Callback ? std::string{} : step.FilePath);
			const bool hasFile = std::any_of(operation->Steps.begin(), operation->Steps.end(),
				[](const auto& step) { return !step.Callback; });
			if (!hasFile) {
				operation->Prepared.Roots.resize(paths.size());
				return;
			}
			try {
				operation->Worker = std::async(k_PreparationLaunch, [paths = std::move(paths)] {
					LoadingScope preparationTiming("Scene.PrepareWorker");
						AsyncSceneLoad::PreparedFiles prepared;
					prepared.Roots.resize(paths.size());
					for (size_t i = 0; i < paths.size(); ++i) {
						if (!paths[i].empty() && !SceneSerializer::PrepareFile(paths[i], prepared.Roots[i], &prepared.Error)) break;
						CollectSceneAssetReferences(prepared.Roots[i], prepared.References);
					}
					return prepared;
				});
			}
			catch (const std::exception& e) { operation->Prepared.Error = e.what(); }
			return;
		}
		if (operation->Worker.valid()) {
			try {
				auto prepared = operation->Worker.get();
				if (!prepared.Roots.empty()) {
					operation->Prepared.Roots = std::move(prepared.Roots);
					for (const auto& root : operation->Prepared.Roots) {
						if (const auto* entities = root.FindMember("entities"); entities && entities->IsArray())
							operation->Progress.TotalEntities += entities->GetArray().size();
					}
				}
				operation->Prepared.References = std::move(prepared.References);
				operation->NextReference = 0;
				operation->Prepared.Prefabs.insert(operation->Prepared.Prefabs.end(), prepared.Prefabs.begin(), prepared.Prefabs.end());
				operation->Prepared.Error = std::move(prepared.Error);
			}
			catch (const std::exception& e) { operation->Prepared.Error = e.what(); }
			catch (...) { operation->Prepared.Error = "Scene file preparation failed"; }
		}
		if (!operation->Prepared.Error.empty()) {
			FNK_CORE_ERROR_TAG("SceneManager", "Failed to prepare scene '{}': {}", operation->Name, operation->Prepared.Error);
			complete({ SceneLoadStatus::LoadCallbackFailed, {}, operation->Prepared.Error });
			return;
		}
		const bool activationReady = operation->Progress.Phase == SceneLoadPhase::Activating;
		try {
			if (!operation->Ready) {
				operation->Progress.Phase = SceneLoadPhase::LoadingAssets;
				operation->Progress.Progress = 0.2f;
				const auto deadline = std::chrono::steady_clock::now()
					+ std::chrono::duration<double, std::milli>(m_AsyncSceneLoadBudgetMs);
				size_t scanned = 0;
				while (operation->NextReference < operation->Prepared.References.size()) {
					const uint64_t id = operation->Prepared.References[operation->NextReference++];
					if (operation->SeenReferences.insert(id).second) {
						// Peek: references are guessed from key names, and an unknown number would force a full
						// Assets/ rescan; a real missing asset still recovers when deserialization loads it.
						const auto kind = AssetRegistry::PeekKind(id);
						if (kind == AssetKind::Prefab) operation->PendingPrefabs.emplace_back(id, AssetRegistry::ResolvePath(id));
						else if (kind == AssetKind::Texture || kind == AssetKind::Audio || kind == AssetKind::Font || kind == AssetKind::Mesh)
						{
							operation->Assets.push_back(id);
							AssetLoader::RetainAsset(id);
						}
					}
					if (++scanned >= 1024 || std::chrono::steady_clock::now() >= deadline) return;
				}
				if (!operation->PendingPrefabs.empty()) {
					operation->Worker = std::async(k_PreparationLaunch, [prefabs = std::move(operation->PendingPrefabs)] {
						LoadingScope preparationTiming("Scene.PrepareWorker");
						AsyncSceneLoad::PreparedFiles prepared;
						for (const auto& [id, path] : prefabs) {
							std::shared_ptr<const Json::Value> root;
							if (!SceneSerializer::PreparePrefab(id, path, root)) {
								prepared.Error = "Failed to prepare prefab: " + path;
								break;
							}
							CollectSceneAssetReferences(*root, prepared.References);
							prepared.Prefabs.push_back(std::move(root));
						}
						return prepared;
					});
					operation->PendingPrefabs.clear();
					return;
				}
				operation->Progress.TotalAssets = operation->Assets.size();
				for (auto it = operation->AssetRequests.begin(); it != operation->AssetRequests.end();) {
					const auto result = AssetLoader::GetResult(*it);
					if (result.Status == AssetLoadStatus::Pending) { ++it; continue; }
					AssetLoader::Release(*it);
					it = operation->AssetRequests.erase(it);
					if (result.Status != AssetLoadStatus::Success && result.Status != AssetLoadStatus::Unsupported) {
						complete({ SceneLoadStatus::LoadCallbackFailed, {}, "Scene asset loading failed: " + result.Message });
						return;
					}
					++operation->Progress.CompletedAssets;
				}
				// Enough requests in flight to keep every decode worker busy; completions are polled once per frame.
				while (operation->NextAsset < operation->Assets.size() && operation->AssetRequests.size() < 64) {
					const uint64_t request = AssetLoader::LoadAsync(operation->Assets[operation->NextAsset]);
					if (request == 0) break;
					++operation->NextAsset;
					operation->AssetRequests.push_back(request);
					if (std::chrono::steady_clock::now() >= deadline) break;
				}
				operation->Progress.Progress = 0.2f + 0.3f * static_cast<float>(operation->Progress.CompletedAssets)
					/ static_cast<float>(std::max(size_t{1}, operation->Assets.size()));
				if (operation->NextAsset != operation->Assets.size() || !operation->AssetRequests.empty()) return;
				operation->Ready = true;
				if (operation->Preload) {
					operation->Progress.Phase = SceneLoadPhase::Ready;
					operation->Progress.Progress = 1.0f;
					auto callback = std::move(operation->Completion);
					if (callback) FUNKE_TRY_CATCH_LOG(callback(operation->Id, SceneLoadResult{ SceneLoadStatus::Success, {}, {} }));
					return;
				}
			}
			operation->Progress.Phase = SceneLoadPhase::CreatingEntities;
			operation->Progress.Progress = std::max(operation->Progress.Progress, 0.5f);
			m_LoadInProgress = true;
			ScopeExit loadGuard([this]() { m_LoadInProgress = false; });
			if (!operation->StagedScene) {
				auto* definition = GetSceneDefinition(operation->Name);
				if (!definition) { complete({ SceneLoadStatus::NotRegistered, {}, "Scene definition is not registered" }); return; }
				operation->StagedScene = definition->Instantiate(true);
				return;
			}
			if (operation->Step < operation->Steps.size()) {
				const auto& step = operation->Steps[operation->Step];
				Scene& scene = *operation->StagedScene;
				SceneExecutionScope executionScope(scene);
				if (step.Callback) {
					LoadingScope callbackTiming("Scene.LoadCallback", m_AsyncSceneLoadBudgetMs);
					SceneSerializer::NewSceneLoadScope contentScope(scene);
					step.Callback(scene);
					if (contentScope.HasRollbackFailure()) { complete({ SceneLoadStatus::LoadCallbackFailed, {}, "Load callback rollback failed" }); return; }
				}
				else {
					const auto previousAdditional = operation->EntityState.additionalEntities;
                    if (!SceneSerializer::DeserializeSceneBatch(scene, operation->Prepared.Roots[operation->Step], step.FilePath,
						operation->EntityState, m_AsyncSceneLoadBudgetMs, m_AsyncSceneLoadMaxEntities)) {
						complete({ SceneLoadStatus::LoadCallbackFailed, {}, "Failed to load scene file: " + step.FilePath }); return;
					}
					operation->Progress.TotalEntities += operation->EntityState.additionalEntities - previousAdditional;
                    operation->Progress.CompletedEntities = operation->PreviousEntities + operation->EntityState.materializedEntities;
					operation->Progress.Progress = 0.5f + 0.4f * static_cast<float>(operation->Progress.CompletedEntities)
						/ static_cast<float>(std::max(size_t{1}, operation->Progress.TotalEntities));
					if (!operation->EntityState.complete) return;
					operation->PreviousEntities = operation->Progress.CompletedEntities;
					operation->EntityState = {};
				}
				++operation->Step;
				return;
			}
		}
		catch (const std::exception& e) { complete({ SceneLoadStatus::LoadCallbackFailed, {}, e.what() }); return; }
		catch (...) { complete({ SceneLoadStatus::LoadCallbackFailed, {}, "Scene preparation failed" }); return; }
		operation->Progress.Phase = SceneLoadPhase::Activating;
		operation->Progress.Progress = 0.95f;
		if (!activationReady) return;
		LoadingScope activationTiming("Scene.Activation", m_AsyncSceneLoadBudgetMs);
		// Remove before activation: script teardown can cancel other requests while this scene is committing.
		std::erase(m_AsyncSceneLoads, operation);
		try {
			const auto result = !operation->Additive && IsSceneLoadedImpl(operation->Name)
				? TryReloadSceneImpl(operation->Name, false, operation.get())
				: LoadSceneInternal(operation->Name, operation->Additive, {}, false, std::nullopt, true, false, operation.get());
			complete(result);
		}
		catch (const std::exception& e) { complete({ SceneLoadStatus::LoadCallbackFailed, {}, e.what() }); }
		catch (...) { complete({ SceneLoadStatus::LoadCallbackFailed, {}, "Asynchronous scene activation failed" }); }
	}

	void SceneManager::CancelAllAsyncSceneLoads() {
		const auto operations = m_AsyncSceneLoads;
		const bool wasLoading = std::exchange(m_LoadInProgress, true);
		ScopeExit loadGuard([this, wasLoading]() { m_LoadInProgress = wasLoading; });
		for (const auto& operation : operations) {
			operation->Cancelled = true;
			// Project teardown may unload component DLLs before the next frame can pump cancellation.
			if (operation->StagedScene) {
				RollbackSceneLoad(operation->StagedScene, 0, false, true);
				operation->StagedScene.reset();
			}
			operation->Steps.clear();
			for (uint64_t request : operation->AssetRequests) AssetLoader::Release(request);
			operation->AssetRequests.clear();
			for (uint64_t asset : operation->Assets) AssetLoader::ReleaseAsset(asset);
			operation->Assets.clear();
		}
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

	bool SceneManager::ActivateSuspendedScene(const std::shared_ptr<Scene>& scene, bool validateBaseline) {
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
			&& !manager->CaptureSuspendedRecoveryState(scene, validateBaseline)) return false;

		size_t awakenedSystemCount = 0;
		try {
			scene->m_LifecycleSuspended = false;
			scene->InitializeRuntimeComponentState();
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
		const AsyncSceneLoad* preparedLoad) {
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
			const auto loadCallbacks = preparedLoad ? std::vector<SceneDefinition::LoadStep>{} : definition->m_LoadCallbacks;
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
	}

	void SceneManager::InitializeStartupScenesAsync(std::function<void()> completion) {
		ScriptHosts::RegisterNativeStructs();
		m_StartupSceneQueue.clear();
		m_StartupSceneNext = 0;
		m_StartupFallbackAttempted = false;
		m_StartupQueueReady = false;
		m_StartupRetryName.clear();
		m_StartupSceneCompletion = std::move(completion);
		for (const std::string& name : m_SceneDefinitionOrder) {
			const auto found = m_SceneDefinitions.find(name);
			if (found != m_SceneDefinitions.end() && found->second->IsStartupScene()) m_StartupSceneQueue.push_back(name);
		}
		PumpStartupSceneQueue();
	}

	void SceneManager::PumpStartupSceneQueue() {
		if (m_ShuttingDown || !m_StartupSceneCompletion) return;
		while (m_StartupSceneNext < m_StartupSceneQueue.size()) {
			const std::string name = m_StartupSceneQueue[m_StartupSceneNext++];
			if (!m_SceneDefinitions.contains(name)) continue;
			if (LoadSceneAsync(name, m_ActiveScene != nullptr, [this, name](uint64_t, const SceneLoadResult& result) {
				if (m_ShuttingDown || result.Status == SceneLoadStatus::Cancelled) {
					m_StartupSceneCompletion = {};
					return;
				}
				if (!result) {
					const auto* definition = GetSceneDefinition(name);
					const bool hasFallback = definition && std::any_of(definition->m_LoadCallbacks.begin(), definition->m_LoadCallbacks.end(),
						[](const auto& step) { return static_cast<bool>(step.FileFallback); });
					if (hasFallback) m_StartupRetryName = name;
					else
						FNK_CORE_ERROR_TAG("SceneManager", "Failed to load startup scene '{}': {}", name, result.Message);
				}
				m_StartupQueueReady = true;
			}) != 0) return;
		}
		if (m_LoadedScenes.empty() && !m_SceneDefinitionOrder.empty() && !m_StartupFallbackAttempted) {
			m_StartupFallbackAttempted = true;
			m_StartupSceneQueue.push_back(m_SceneDefinitionOrder.front());
			PumpStartupSceneQueue();
			return;
		}
		auto completion = std::move(m_StartupSceneCompletion);
		if (completion) completion();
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

	bool SceneManager::CaptureSuspendedRecoveryState(const std::shared_ptr<Scene>& scene, bool validate, bool serialize) {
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
}

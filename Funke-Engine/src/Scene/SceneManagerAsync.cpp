#include "pch.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneManagerInternal.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Core/Application.hpp"
#include "Core/Exceptions.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scene/SceneExecutionContext.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Funke {
	using SceneManagerDetail::ScopeExit;

	namespace {
		uint64_t g_NextSceneLoadId = 1;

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
						|| key == "customMesh" || key == "farMesh" || key == "particleMesh"
						|| key == "customEffects" || key == "material" || key == "texture" || key == "shader" || key == "clip";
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

	uint64_t SceneManager::LoadSceneAsync(const std::string& name, bool additive, SceneLoadCompletion completion) {
		return LoadSceneAsyncChecked(name, additive, {}, std::move(completion));
	}

	uint64_t SceneManager::LoadSceneAsyncChecked(const std::string& name, bool additive,
		std::function<void(Scene&)> check, SceneLoadCompletion completion) {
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
			if (check) operation->Steps.push_back({ std::move(check), {}, {} });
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
} // namespace Funke

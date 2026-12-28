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
#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#endif

namespace Funke {
	using SceneManagerDetail::ScopeExit;

	namespace {
		uint64_t g_NextSceneLoadId = 1;

		constexpr bool k_UsePreparationWorker = FNK_PLATFORM_HAS_THREADS;

		// Dropping the whole tree can take several frames' worth of time. Only
		// discard source data before staging, when no entity uses it for rollback.
		bool DiscardSceneBatch(Json::Value& root, size_t& remaining) {
			if (root.IsArray()) {
				auto& items = root.GetArray();
				while (!items.empty()) {
					if (!DiscardSceneBatch(items.back(), remaining) || !remaining) return false;
					items.pop_back();
					--remaining;
				}
			}
			else if (root.IsObject()) {
				auto& members = root.GetObject();
				while (!members.empty()) {
					if (!DiscardSceneBatch(members.back().second, remaining) || !remaining) return false;
					members.pop_back();
					--remaining;
				}
			}
			return true;
		}

		bool DiscardSceneBatch(Json::Value& root) {
			size_t remaining = 4096;
			return DiscardSceneBatch(root, remaining);
		}

		bool IsIdentityField(const std::string& key) {
			return key == "uuid" || key == "sceneId" || key == "parentUuid" || key == "RuntimeID"
				|| key == "SceneGUID" || key == "SourceEntityId";
		}

		bool IsAssetField(const std::string& key) {
			return key.find("Asset") != std::string::npos || key.find("asset") != std::string::npos
				|| key.find("Guid") != std::string::npos || key.find("GUID") != std::string::npos
				|| key == "customMesh" || key == "farMesh" || key == "particleMesh"
				|| key == "customEffects" || key == "material" || key == "texture" || key == "shader" || key == "clip";
		}

		struct ReferenceBatch {
			std::vector<size_t>& Path;
			size_t Remaining = 4096;
		};

		bool CollectSceneAssetReferences(const Json::Value& value, std::vector<uint64_t>& references,
			bool assetField = false, ReferenceBatch* batch = nullptr) {
			if (value.IsObject() || value.IsArray()) {
				// Save indices while unwinding so the root index is on top at resume.
				size_t index = 0;
				if (batch && !batch->Path.empty()) {
					index = batch->Path.back();
					batch->Path.pop_back();
				}
				const auto* members = value.IsObject() ? &value.GetObject() : nullptr;
				const auto* items = value.IsArray() ? &value.GetArray() : nullptr;
				const auto count = members ? members->size() : items->size();
				for (; index < count; ++index) {
					if (batch) {
						if (!batch->Remaining) break;
						--batch->Remaining;
					}
					if (members) {
						const auto& [key, child] = (*members)[index];
						if (!IsIdentityField(key) && !CollectSceneAssetReferences(child, references, IsAssetField(key), batch)) break;
					}
					else if (!CollectSceneAssetReferences((*items)[index], references, assetField, batch)) break;
				}
				if (batch && index < count) {
					batch->Path.push_back(index);
					return false;
				}
			}
			else if (assetField) {
				uint64_t id = 0;
				if (value.IsString()) {
					const std::string text = value.AsStringOr();
					const auto result = std::from_chars(text.data(), text.data() + text.size(), id);
					if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return true;
				}
				else if (value.IsNumber() && value.GetNumberKind() != Json::Value::NumberKind::Double) id = value.AsUInt64Or(0);
				if (id != 0) references.push_back(id);
			}
			return true;
		}
	}

	Json::IncrementalObjectReader::Result SceneManager::AsyncSceneLoad::FilePreparation::Advance(
		const std::string& path, PreparedFiles& files) {
		using Result = Json::IncrementalObjectReader::Result;
		if (!Parsed) {
			const auto result = PrefabId ? Source.ReadPrefabBatch(PrefabId, path, PrefabRoot, files.Error)
				: Source.ReadBatch(path, files.Error);
			if (PrefabId && result == Result::Failed) {
				if (!files.Error.empty()) FNK_CORE_WARN_TAG("SceneSerializer", "Failed to parse prefab {}: {}", path, files.Error);
				files.Error = "Failed to prepare prefab: " + path;
			}
			if (result != Result::Complete) return result;
			Parsed = true;
			// A later JSON key may replace an earlier array. Discover references
			// only after the root is final and the schema has been checked.
			return Result::Pending;
		}

		const auto& root = PrefabRoot ? *PrefabRoot : Source.Reader->Root;
		ReferenceBatch batch{ ReferencePath };
		return CollectSceneAssetReferences(root, files.References, false, &batch) ? Result::Complete : Result::Pending;
	}

	bool SceneManager::AsyncSceneLoad::DiscardBatch() {
		if (CurrentFile) {
			auto& reader = CurrentFile->Source.Reader;
			if (reader && (!DiscardSceneBatch(reader->PendingMember()) || !DiscardSceneBatch(reader->Root))) return false;
			CurrentFile.reset();
		}
		auto& roots = Prepared.Roots;
		if (!roots.empty() && DiscardSceneBatch(roots.back())) roots.pop_back();
		return roots.empty();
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
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
		if (!m_ShuttingDown && !m_LoadInProgress && !m_ReleaseDepth && AssetLoader::BeginWebPackTrim()) {
			const auto keep = [](const std::string& name) {
				EM_ASM({ Module['funkeKeepScene'](UTF8ToString($0)); }, name.c_str());
			};
			for (const auto& scene : m_LoadedScenes) keep(scene->GetName());
			for (const auto& operation : m_AsyncSceneLoads) keep(operation->Name);
			EM_ASM({ Module['funkeEndPackTrim'](); });
		}
#endif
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
		if (operation->Worker.valid()) {
			const auto state = operation->Worker.wait_for(std::chrono::seconds(0));
			if (state != std::future_status::ready) return;
		}
		const auto deadline = std::chrono::steady_clock::now()
			+ std::chrono::duration<double, std::milli>(m_AsyncSceneLoadBudgetMs);
		const auto discardPreparation = [&] {
			if constexpr (!k_UsePreparationWorker) {
				if (operation->StagedScene) return true;
				while (!operation->DiscardBatch()) {
					if (std::chrono::steady_clock::now() >= deadline) return false;
				}
			}
			return true;
		};
		if (operation->Cancelled) {
			if (discardPreparation()) complete({ SceneLoadStatus::Cancelled, {}, "Scene loading was cancelled" });
			return;
		}
		const auto failPreparation = [&] {
			// A late syntax error can leave almost the entire document to release.
			// Keep the error until disposal finishes, and complete exactly once.
			if (!discardPreparation()) return;
			FNK_CORE_ERROR_TAG("SceneManager", "Failed to prepare scene '{}': {}", operation->Name, operation->Prepared.Error);
			complete({ SceneLoadStatus::LoadCallbackFailed, {}, operation->Prepared.Error });
		};
		if (!operation->Prepared.Error.empty()) return failPreparation();
#if defined(__EMSCRIPTEN__)
		// Material textures are first read synchronously by the renderer. Fetch their packs
		// alongside scene preparation and wait for them before exposing a ready scene.
		const int scenePacks = EM_ASM_INT({
			return Module['funkeRequestScene'] ? Module['funkeRequestScene'](UTF8ToString($0)) : 1;
		}, operation->Name.c_str());
		if (scenePacks < 0) {
			operation->Prepared.Error = "Web asset download failed for scene: " + operation->Name;
			return failPreparation();
		}
#endif
		const auto prepareFile = [](AsyncSceneLoad::PreparedFiles& files, const std::string& path) {
			auto& root = files.Roots.emplace_back();
			if (path.empty()) return true; // Keep callback slots aligned with load steps.
			if (!SceneSerializer::PrepareFile(path, root, &files.Error)) return false;
			CollectSceneAssetReferences(root, files.References);
			return true;
		};
		const auto preparePrefab = [](AsyncSceneLoad::PreparedFiles& files, uint64_t id, const std::string& path) {
			std::shared_ptr<const Json::Value> root;
			if (!SceneSerializer::PreparePrefab(id, path, root)) {
				files.Error = "Failed to prepare prefab: " + path;
				return false;
			}
			CollectSceneAssetReferences(*root, files.References);
			files.Prefabs.push_back(std::move(root));
			return true;
		};
		if (!operation->Started) {
			operation->Started = true;
			operation->Progress.Phase = SceneLoadPhase::ReadingFiles;
			if constexpr (!k_UsePreparationWorker) return;
			std::vector<std::string> paths;
			for (const auto& step : operation->Steps) paths.push_back(step.Callback ? std::string{} : step.FilePath);
			const bool hasFile = std::any_of(operation->Steps.begin(), operation->Steps.end(),
				[](const auto& step) { return !step.Callback; });
			if (!hasFile) {
				operation->Prepared.Roots.resize(paths.size());
				return;
			}
			try {
				operation->Worker = std::async(std::launch::async, [paths = std::move(paths), prepareFile] {
					LoadingScope preparationTiming("Scene.PrepareWorker");
					AsyncSceneLoad::PreparedFiles prepared;
					prepared.Roots.reserve(paths.size());
					for (const auto& path : paths) if (!prepareFile(prepared, path)) break;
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
		if (!operation->Prepared.Error.empty()) return failPreparation();
		const bool activationReady = operation->Progress.Phase == SceneLoadPhase::Activating;
		try {
			if (!operation->Ready) {
				if constexpr (!k_UsePreparationWorker) {
					// File reads, parsing and reference discovery share one deadline.
					auto& files = operation->Prepared;
					files.Roots.reserve(operation->Steps.size());
					while (files.Roots.size() < operation->Steps.size()) {
						const auto& step = operation->Steps[files.Roots.size()];
						if (step.Callback) files.Roots.emplace_back();
						else {
							if (!operation->CurrentFile) operation->CurrentFile = std::make_unique<AsyncSceneLoad::FilePreparation>();
							auto& file = *operation->CurrentFile;
							using Result = Json::IncrementalObjectReader::Result;
							for (;;) {
								const auto result = file.Advance(step.FilePath, files);
								if (result == Result::Failed) return failPreparation();
								if (result == Result::Complete) break;
								if (std::chrono::steady_clock::now() >= deadline) return;
							}
							files.Roots.push_back(std::move(file.Source.Reader->Root));
							operation->CurrentFile.reset();
						}
						const auto* entities = files.Roots.back().FindMember("entities");
						if (entities && entities->IsArray()) operation->Progress.TotalEntities += entities->GetArray().size();
						if (std::chrono::steady_clock::now() >= deadline) return;
					}
				}
				operation->Progress.Phase = SceneLoadPhase::LoadingAssets;
				operation->Progress.Progress = 0.2f;
				size_t uniqueReferences = 0;
				while (operation->CurrentFile || operation->NextReference < operation->Prepared.References.size()) {
					// Finish the current prefab before visiting any references it appended.
					if (operation->CurrentFile) {
						auto& file = *operation->CurrentFile;
						using Result = Json::IncrementalObjectReader::Result;
						const auto result = file.Advance(file.PrefabPath, operation->Prepared);
						if (result == Result::Failed) return failPreparation();
						if (result == Result::Complete) {
							operation->Prepared.Prefabs.push_back(std::move(file.PrefabRoot));
							operation->CurrentFile.reset();
						}
						if (std::chrono::steady_clock::now() >= deadline) return;
						continue;
					}
					const uint64_t id = operation->Prepared.References[operation->NextReference++];
					if (operation->SeenReferences.insert(id).second) {
						++uniqueReferences;
						// Peek: references are guessed from key names, and an unknown number would force a full
						// Assets/ rescan; a real missing asset still recovers when deserialization loads it.
						const auto kind = AssetRegistry::PeekKind(id);
						if (kind == AssetKind::Prefab) {
							auto path = AssetRegistry::ResolvePath(id);
							if constexpr (k_UsePreparationWorker) {
								operation->PendingPrefabs.emplace_back(id, std::move(path));
							}
							else {
								operation->CurrentFile = std::make_unique<AsyncSceneLoad::FilePreparation>();
								operation->CurrentFile->PrefabId = id;
								operation->CurrentFile->PrefabPath = std::move(path);
							}
						}
						else if (kind == AssetKind::Texture || kind == AssetKind::Audio || kind == AssetKind::Font || kind == AssetKind::Mesh)
						{
							operation->Assets.push_back(id);
							AssetLoader::RetainAsset(id);
						}
					}
					// Thousands of sprites can share one texture. Limit actual registry
					// lookups while still checking the clock for duplicate IDs.
					if (uniqueReferences >= 1024 || std::chrono::steady_clock::now() >= deadline) return;
				}
				if (k_UsePreparationWorker && !operation->PendingPrefabs.empty()) {
					operation->Worker = std::async(std::launch::async, [prefabs = std::move(operation->PendingPrefabs), preparePrefab] {
						LoadingScope preparationTiming("Scene.PrepareWorker");
						AsyncSceneLoad::PreparedFiles prepared;
						for (const auto& [id, path] : prefabs) {
							if (!preparePrefab(prepared, id, path)) break;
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
#if defined(__EMSCRIPTEN__)
				if (scenePacks == 0) return;
#endif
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

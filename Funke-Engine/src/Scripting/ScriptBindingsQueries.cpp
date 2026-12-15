#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Scripting/StructFieldBytes.hpp"
#include "Scripting/ScriptComponentLayout.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/Tags.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Profiling/Profiler.hpp"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

	struct QueryComponentRequirement {
		const ComponentInfo* Native = nullptr;
		std::string ManagedClassName;

		bool Has(Scene& scene, EntityHandle handle, Entity entity) const {
			if (Native && Native->has) {
				return Native->IsModuleActive() && Native->has(entity);
			}
			return HasManagedComponent(scene, handle, ManagedClassName);
		}
	};

	static bool BuildComponentRequirement(std::string_view name, QueryComponentRequirement& out) {
		if (name.empty()) {
			return false;
		}

		const ComponentInfo* info = FindComponentByName(name);
		if (info && info->has) {
			out.Native = info;
			return true;
		}

		// Owning string allocated here because QueryComponentRequirement outlives the caller's transient string_view.
		out.ManagedClassName.assign(name);
		return true;
	}

	// ── Scene Query ─────────────────────────────────────────────────────

	static Scene* ResolveLoadedSceneForQuery(const char* sceneName) {
		if (!sceneName || sceneName[0] == '\0') {
			return GetScene();
		}

		auto scene = SceneManager::GetLoadedScene(sceneName).lock();
		return scene && scene->IsLoaded() ? scene.get() : nullptr;
	}

	static int QueryEntitiesFilteredInScene(
		Scene* scene, const char* withComponents, const char* withoutComponents,
		const char* mustHaveComponents, int enableFilter, uint64_t* outEntityIDs, int maxOut);

	static int QueryEntitiesInScene(Scene* scene, const char* componentNames, uint64_t* outEntityIDs, int maxOut) {
		return QueryEntitiesFilteredInScene(scene, componentNames, nullptr, nullptr, 0, outEntityIDs, maxOut);
	}

	static int Funke_Scene_QueryEntities(const char* componentNames, uint64_t* outEntityIDs, int maxOut) {
		FNK_BINDING_TRY {
			return QueryEntitiesInScene(GetScene(), componentNames, outEntityIDs, maxOut);
		} FNK_BINDING_CATCH(0);
	}

	static int Funke_Scene_QueryEntitiesInScene(const char* sceneName, const char* componentNames, uint64_t* outEntityIDs, int maxOut) {
		FNK_BINDING_TRY {
			return QueryEntitiesInScene(ResolveLoadedSceneForQuery(sceneName), componentNames, outEntityIDs, maxOut);
		} FNK_BINDING_CATCH(0);
	}

	static bool ParseComponentNames(const char* names, std::vector<QueryComponentRequirement>& out) {
		if (!names || names[0] == '\0') return true; // empty is valid (no filter)
		const std::string_view str(names);
		size_t start = 0;
		while (start <= str.size()) {
			size_t end = str.find('|', start);
			if (end == std::string_view::npos) end = str.size();
			const std::string_view token = str.substr(start, end - start);
			if (!token.empty()) {
				QueryComponentRequirement requirement;
				if (!BuildComponentRequirement(token, requirement)) return false;
				out.push_back(std::move(requirement));
			}
			if (end == str.size()) break;
			start = end + 1;
		}
		return true;
	}

	static int QueryEntitiesFilteredInScene(
		Scene* scene,
		const char* withComponents,
		const char* withoutComponents,
		const char* mustHaveComponents,
		int enableFilter,
		uint64_t* outEntityIDs, int maxOut)
	{
		if (!scene || !outEntityIDs || maxOut <= 0) return 0;
		if (!scene->IsLoaded()) return 0;

		std::vector<QueryComponentRequirement> withInfos, withoutInfos, mustHaveInfos;
		if (!ParseComponentNames(withComponents, withInfos)) return 0;
		if (!ParseComponentNames(withoutComponents, withoutInfos)) return 0;
		if (!ParseComponentNames(mustHaveComponents, mustHaveInfos)) return 0;
		if (withInfos.empty() && mustHaveInfos.empty()) return 0;

		auto& registry = scene->GetRegistry();
		const entt::sparse_set* driverStorage = nullptr;
		DynamicComponentStorage::SceneView driverDynamicView;
		size_t driverSize = 0;
		bool hasDriver = false;

		auto considerStorage = [&](const entt::sparse_set* storage) {
			if (!storage || storage->empty()) return false;
			if (!hasDriver || storage->size() < driverSize) {
				driverStorage = storage;
				driverSize = storage->size();
				hasDriver = true;
			}
			return true;
		};
		auto considerRequirements = [&](const std::vector<QueryComponentRequirement>& requirements) {
			for (const auto& requirement : requirements) {
				const ComponentInfo* info = requirement.Native;
				if (info && !info->IsModuleActive()) return false;
				if (!info) {
					if (!considerStorage(registry.storage(entt::type_hash<ScriptComponent>::value()))) return false;
				} else if (info->dynamicStorage) {
					// Dynamic registrations have a hash, but their rows live outside EnTT.
					auto view = info->dynamicStorage->GetSceneView(registry);
					if (view.Size() == 0) return false;
					if (!hasDriver || view.Size() < driverSize) {
						driverStorage = nullptr;
						driverSize = view.Size();
						driverDynamicView = std::move(view);
						hasDriver = true;
					}
				} else if (info->storageHash != 0) {
					if (!considerStorage(registry.storage(info->storageHash))) return false;
				}
			}
			return true;
		};
		if (!considerRequirements(withInfos) || !considerRequirements(mustHaveInfos)) return 0;
		if (enableFilter == 2 && !considerStorage(registry.storage(entt::type_hash<DisabledTag>::value()))) return 0;

		int count = 0;
		auto collect = [&](EntityHandle entityHandle) {
			if (!registry.valid(entityHandle)) return;
			if (enableFilter == 1 && registry.all_of<DisabledTag>(entityHandle)) return;
			if (enableFilter == 2 && !registry.all_of<DisabledTag>(entityHandle)) return;

			Entity entity = scene->GetEntity(entityHandle);
			for (const auto& requirement : withInfos) {
				if (!requirement.Has(*scene, entityHandle, entity)) return;
			}
			for (const auto& requirement : mustHaveInfos) {
				if (!requirement.Has(*scene, entityHandle, entity)) return;
			}
			for (const auto& requirement : withoutInfos) {
				if (requirement.Has(*scene, entityHandle, entity)) return;
			}
			if (count < maxOut)
				outEntityIDs[count] = GetEntityScriptId(*scene, entityHandle);
			count++;
		};

		if (driverStorage) {
			for (EntityHandle handle : *driverStorage) collect(handle);
		} else if (hasDriver) {
			for (EntityHandle handle : driverDynamicView.Entities()) collect(handle);
		} else {
			// Custom requirements without an exposed pool still use their membership predicate.
			for (EntityHandle handle : registry.view<entt::entity>()) collect(handle);
		}
		return count;
	}

	static int Funke_Scene_QueryEntitiesFiltered(
		const char* withComponents,
		const char* withoutComponents,
		const char* mustHaveComponents,
		int enableFilter,
		uint64_t* outEntityIDs, int maxOut)
	{
		return QueryEntitiesFilteredInScene(GetScene(), withComponents, withoutComponents, mustHaveComponents, enableFilter, outEntityIDs, maxOut);
	}

	// Carries raw sparse_set* so the inner loop uses direct contains/value calls instead of std::function dispatch (one virtual-style call per entity×pool was the dominant cost at 10K+ entities).
	struct ResolvedQueryPool {
		const ComponentInfo*     Info = nullptr;
		entt::sparse_set*        Storage = nullptr;     // EnTT-backed (built-in components)
		DynamicComponentStorage* DynStorage = nullptr;  // dynamic (user-authored C# components)
		DynamicComponentStorage::SceneView DynView;
		bool RequiresValue = true;  // write/readonly pools must yield pointers
	};

	static bool ResolveQueryPools(
		entt::registry& registry,
		const char* names,
		std::vector<ResolvedQueryPool>& out,
		bool requireValue, bool excluded = false)
	{
		if (!names || names[0] == '\0') return true;
		const std::string_view str(names);
		size_t start = 0;
		while (start <= str.size()) {
			size_t end = str.find('|', start);
			if (end == std::string_view::npos) end = str.size();
			const std::string_view token = str.substr(start, end - start);
			if (!token.empty()) {
				const ComponentInfo* info = FindComponentByName(token);
				if (!info) return false;
				if (!info->IsModuleActive()) {
					if (!excluded) return false;
					if (end == str.size()) break;
					start = end + 1;
					continue;
				}
				// Write/readonly pools need a payload pointer. Empty / tag /
				// managed-only components can't supply one, so we reject them
				// here exactly as the prior ParseQueryViewPools did.
				if (requireValue && !info->getRaw) return false;
				if (!info->has) return false;
				// Both-null = pool never instantiated = zero rows for required pools / trivially satisfied for without pools.
				entt::sparse_set* storage =
					info->storageHash != 0 ? registry.storage(info->storageHash) : nullptr;
				DynamicComponentStorage* dynStorage =
					(storage == nullptr) ? info->dynamicStorage : nullptr;
				const auto dynView = dynStorage
					? dynStorage->GetSceneView(registry)
					: DynamicComponentStorage::SceneView{};
				out.push_back({ info, storage, dynStorage, dynView, requireValue });
			}
			if (end == str.size()) break;
			start = end + 1;
		}
		return true;
	}

	// Iterates the smallest AND-pool as driver; all other pools are probed via inline contains(). Cost scales with min(pool sizes) — O(matchingEntities) not O(totalEntities).
	static int Funke_Scene_OpenQueryViewImpl(
		const char* sceneName,
		const char* writeNames,
		const char* readonlyNames,
		const char* mustHaveNames,
		const char* withoutNames,
		int enableFilter,
		void** outPointers,
		uint64_t* outEntityIDs,
		int maxRows)
	{
		FNK_BINDING_TRY {
			Scene* scene = ResolveLoadedSceneForQuery(sceneName);
			if (!scene || !scene->IsLoaded()) return 0;
			auto& registry = scene->GetRegistry();

			FUNKE_PROFILE_SCOPE("Scene.OpenQueryView");

			std::vector<ResolvedQueryPool> writePools, roPools, withPools, withoutPools;
			if (!ResolveQueryPools(registry, writeNames,    writePools,   /*requireValue=*/true))  return 0;
			if (!ResolveQueryPools(registry, readonlyNames, roPools,      /*requireValue=*/true))  return 0;
			if (!ResolveQueryPools(registry, mustHaveNames, withPools,    /*requireValue=*/false)) return 0;
			if (!ResolveQueryPools(registry, withoutNames,  withoutPools, /*requireValue=*/false, /*excluded=*/true)) return 0;

			const size_t writeCount = writePools.size();
			const size_t roCount = roPools.size();
			const size_t poolCount = writeCount + roCount;
			if (poolCount == 0) return 0;  // empty query is a no-op

			// A writable Transform2D view lets the script move entities via ref-writes, which can't
			// flag the scene themselves; trip the hierarchy gate so moved parents propagate to their
			// children this frame. Placed before the single-pool fast path so that path is covered too.
			for (const ResolvedQueryPool& wp : writePools) {
				if (IsTransform2DComponentInfo(wp.Info)) { scene->MarkTransformDirty(entt::null); break; }
			}

			if (!outEntityIDs
				&& writeCount == 1
				&& roCount == 0
				&& withPools.empty()
				&& withoutPools.empty()
				&& writePools[0].Info->fillRawPointers) {
				return writePools[0].Info->fillRawPointers(registry, outPointers, maxRows, enableFilter);
			}

			auto poolSize = [](const ResolvedQueryPool& p) -> size_t {
				if (p.Storage)    return p.Storage->size();
				if (p.DynStorage) return p.DynView.Size();
				return 0;
			};

			// Empty-required short-circuit: any AND-pool with zero entities
			// means no entity in the scene satisfies the query.
			for (const auto& p : writePools) { if (poolSize(p) == 0) return 0; }
			for (const auto& p : roPools)    { if (poolSize(p) == 0) return 0; }
			for (const auto& p : withPools)  { if (poolSize(p) == 0) return 0; }

			// Pick the driver: smallest pool across writes ∪ readonlys ∪ must-haves.
			// The pointer is stable across the rest of this call (we don't touch
			// the pool vectors after this point).
			const ResolvedQueryPool* driver = nullptr;
			size_t driverSize = std::numeric_limits<size_t>::max();
			auto considerPool = [&](const std::vector<ResolvedQueryPool>& pools) {
				for (const auto& p : pools) {
					const size_t s = poolSize(p);
					if (s < driverSize) { driver = &p; driverSize = s; }
				}
			};
			considerPool(writePools);
			considerPool(roPools);
			considerPool(withPools);
			// At least one of write/ro must exist (poolCount > 0), so driver is
			// guaranteed non-null here. Belt-and-braces:
			if (!driver) return 0;

			const entt::sparse_set* disabledStorage = nullptr;
			if (enableFilter != 0) {
				disabledStorage = registry.storage(entt::type_hash<DisabledTag>::value());
				// enableFilter == 2 (DisabledOnly) with no disabled storage = 0 rows
				if (enableFilter == 2 && (!disabledStorage || disabledStorage->empty())) return 0;
			}

			// Vectors, not fixed arrays: With<>/Without<> chains and [WithAll]/[WithoutAll] have no upper bound.
			struct OtherPool {
				entt::sparse_set*        ss = nullptr;
				DynamicComponentStorage::SceneView dv;
			};
			std::vector<OtherPool> otherWrite, otherRo, otherWith, withoutP;
			otherWrite.reserve(writePools.size());
			otherRo.reserve(roPools.size());
			otherWith.reserve(withPools.size());
			withoutP.reserve(withoutPools.size());
			for (const auto& p : writePools) { if (&p != driver) otherWrite.push_back({ p.Storage, p.DynView }); }
			for (const auto& p : roPools)    { if (&p != driver) otherRo.push_back({ p.Storage, p.DynView }); }
			for (const auto& p : withPools)  { if (&p != driver) otherWith.push_back({ p.Storage, p.DynView }); }
			for (const auto& p : withoutPools) {
				// Both null = component pool never created = nobody has it →
				// the without-filter is trivially satisfied for every entity.
				// Drop the entry so the inner loop's contains() doesn't branch.
				if (p.Storage || p.DynStorage) {
					withoutP.push_back({ p.Storage, p.DynView });
				}
			}
			const size_t otherWriteCount = otherWrite.size();
			const size_t otherRoCount = otherRo.size();
			const size_t otherWithCount = otherWith.size();
			const size_t withoutCountResolved = withoutP.size();

			auto poolContains = [](const OtherPool& op, EntityHandle h) -> bool {
				return op.ss ? op.ss->contains(h) : op.dv.Contains(h);
			};

			auto matchesAllFilters = [&](EntityHandle h) -> bool {
				if (enableFilter == 1) {
					if (disabledStorage && disabledStorage->contains(h)) return false;
				} else if (enableFilter == 2) {
					// disabledStorage non-null guaranteed by the early-out above.
					if (!disabledStorage->contains(h)) return false;
				}
				for (size_t i = 0; i < otherWriteCount; ++i) if (!poolContains(otherWrite[i], h)) return false;
				for (size_t i = 0; i < otherRoCount;    ++i) if (!poolContains(otherRo[i],    h)) return false;
				for (size_t i = 0; i < otherWithCount;  ++i) if (!poolContains(otherWith[i],  h)) return false;
				for (size_t i = 0; i < withoutCountResolved; ++i) if (poolContains(withoutP[i], h)) return false;
				return true;
			};

			auto fillRow = [&](void** rowBase, EntityHandle h) {
				for (size_t j = 0; j < writeCount; ++j) {
					rowBase[j] = writePools[j].Storage
						? writePools[j].Storage->value(h)
						: writePools[j].DynView.Get(h);
				}
				for (size_t j = 0; j < roCount; ++j) {
					rowBase[writeCount + j] = roPools[j].Storage
						? roPools[j].Storage->value(h)
						: roPools[j].DynView.Get(h);
				}
			};

			// Driver packed array — random-accessible by index.
			// entt::sparse_set::data() and std::vector::data() both return contiguous
			// pointers into the dense entity list.
			const EntityHandle* drivePacked = driver->Storage
				? driver->Storage->data()
				: driver->DynView.Entities().data();

			// Path A (bitmap): one matchesAllFilters call per entity, result recorded in stack bitmap, then fill pass — faster when chunks fit in kMaxStackBitmap.
			// Path B (chunked-claim): two sweeps per chunk (count then fill) — fallback when chunks exceed bitmap budget.
			constexpr size_t kParallelThreshold = 1024;
			constexpr size_t kMaxStackBitmap = 8192;  // one bool per chunk entity, stack-allocated
			const int workerCount = JobSystem::GetWorkerCount();
			const bool tryParallel = driverSize >= kParallelThreshold && workerCount > 1;
			const size_t targetChunks = static_cast<size_t>(workerCount) * 4;
			const size_t expectedChunkSize = (targetChunks > 0)
				? (driverSize + targetChunks - 1) / targetChunks
				: driverSize;
			const bool useBitmap = tryParallel && expectedChunkSize <= kMaxStackBitmap;

			if (useBitmap) {
				FUNKE_PROFILE_SCOPE("Scene.OpenQueryView.Snapshot.ParallelBitmap");
				std::atomic<int> writeCursor{ 0 };
				ParallelFor(0, driverSize, [&](size_t lo, size_t hi) {
					const size_t chunkLen = hi - lo;
					// Defensive fallback if auto-grain exceeds stack budget.
					if (chunkLen > kMaxStackBitmap) {
						int lc = 0;
						for (size_t i = lo; i < hi; ++i) {
							if (matchesAllFilters(drivePacked[i])) ++lc;
						}
						if (lc == 0) return;
						const int ms = writeCursor.fetch_add(lc, std::memory_order_relaxed);
						if (!outPointers) return;
						int mi = ms;
						for (size_t i = lo; i < hi; ++i) {
							const EntityHandle h = drivePacked[i];
							if (!matchesAllFilters(h)) continue;
							if (mi < maxRows) {
								fillRow(outPointers + static_cast<size_t>(mi) * poolCount, h);
								if (outEntityIDs) {
									outEntityIDs[mi] = GetEntityScriptId(*scene, h);
								}
							}
							++mi;
						}
						return;
					}
					// Sweep 1: filter into bitmap, count matches.
					bool matches[kMaxStackBitmap];
					int localCount = 0;
					for (size_t i = lo; i < hi; ++i) {
						const bool m = matchesAllFilters(drivePacked[i]);
						matches[i - lo] = m;
						localCount += static_cast<int>(m);
					}
					if (localCount == 0) return;
					// Claim a contiguous output region (always — needed for total count).
					const int myStart = writeCursor.fetch_add(localCount, std::memory_order_relaxed);
					if (!outPointers) return;  // count-only call: skip the write sweep.
					// Sweep 2: write only matched rows using the bitmap. No filter recompute.
					int myIdx = myStart;
					for (size_t i = lo; i < hi; ++i) {
						if (!matches[i - lo]) continue;
						if (myIdx < maxRows) {
							fillRow(outPointers + static_cast<size_t>(myIdx) * poolCount, drivePacked[i]);
							if (outEntityIDs) {
								outEntityIDs[myIdx] = GetEntityScriptId(*scene, drivePacked[i]);
							}
						}
						++myIdx;
					}
				});
				return writeCursor.load(std::memory_order_relaxed);
			}

			if (tryParallel) {
				FUNKE_PROFILE_SCOPE("Scene.OpenQueryView.Snapshot.ParallelChunked");
				std::atomic<int> writeCursor{ 0 };
				ParallelFor(0, driverSize, [&](size_t lo, size_t hi) {
					int localCount = 0;
					for (size_t i = lo; i < hi; ++i) {
						if (matchesAllFilters(drivePacked[i])) ++localCount;
					}
					if (localCount == 0) return;
					const int myStart = writeCursor.fetch_add(localCount, std::memory_order_relaxed);
					if (!outPointers) return;
					int myIdx = myStart;
					for (size_t i = lo; i < hi; ++i) {
						const EntityHandle h = drivePacked[i];
						if (!matchesAllFilters(h)) continue;
						if (myIdx < maxRows) {
							fillRow(outPointers + static_cast<size_t>(myIdx) * poolCount, h);
							if (outEntityIDs) {
								outEntityIDs[myIdx] = GetEntityScriptId(*scene, h);
							}
						}
						++myIdx;
					}
				});
				return writeCursor.load(std::memory_order_relaxed);
			}

			// Serial fallback — small queries, or job system unavailable.
			FUNKE_PROFILE_SCOPE("Scene.OpenQueryView.Snapshot.Serial");
			int rowIndex = 0;
			for (size_t i = 0; i < driverSize; ++i) {
				const EntityHandle h = drivePacked[i];
				if (!matchesAllFilters(h)) continue;
				if (outPointers && rowIndex < maxRows) {
					fillRow(outPointers + static_cast<size_t>(rowIndex) * poolCount, h);
					if (outEntityIDs) {
						outEntityIDs[rowIndex] = GetEntityScriptId(*scene, h);
					}
				}
				++rowIndex;
			}
			return rowIndex;
		} FNK_BINDING_CATCH(0);
	}


	static uint64_t Funke_Scene_BeginJobQueryBorrow(const char* sceneName, const char* writes, const char* reads) {
		if (!Application::IsMainThread()) return 0;
		Scene* scene = ResolveLoadedSceneForQuery(sceneName);
		if (!scene || !scene->IsLoaded()) return 0;
		std::vector<uint32_t> writeIds, readIds;
		auto parse = [](const char* names, std::vector<uint32_t>& ids) {
			std::string_view remaining(names ? names : "");
			while (!remaining.empty()) {
				const auto separator = remaining.find('|');
				const std::string name(remaining.substr(0, separator));
				const auto* info = FindComponentByName(name.c_str());
				if (!info || !info->IsModuleActive()) return false;
				ids.push_back(info->typeIdU32);
				if (separator == std::string_view::npos) break;
				remaining.remove_prefix(separator + 1);
			}
			return true;
		};
		if (!parse(writes, writeIds) || !parse(reads, readIds)) return 0;
		return ComponentAccess::BeginJobBorrow(scene->GetRegistry(), writeIds, readIds);
	}
	static void Funke_Scene_EndJobQueryBorrow(uint64_t token) { ComponentAccess::EndJobBorrow(token); }

	static uint64_t Funke_Scene_BeginQueryBorrow(const char* sceneName) {
		if (!Application::IsMainThread()) return 0;
		Scene* scene = ResolveLoadedSceneForQuery(sceneName);
		return scene && scene->IsLoaded() ? ComponentAccess::BeginBorrow(scene->GetRegistry()) : 0;
	}
	static void Funke_Scene_EndQueryBorrow(uint64_t token) {
		ComponentAccess::EndBorrow(token);
	}
	static int Funke_Entity_CaptureComponent(uint64_t id, const char* name, uint64_t* identity) {
		if (!identity || !Application::IsMainThread()) return 0;
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(id, scene, handle)) return 0;
		const auto* info = FindComponentByName(name);
		if (!info || !info->IsModuleActive()) return 0;
		ComponentAccess::Identity captured;
		if (!ComponentAccess::Capture(scene->GetEntity(handle), *info, SceneManager::GetComponentRegistry().GetGeneration(), captured)) return 0;
		std::memcpy(identity, &captured, sizeof(captured));
		return 1;
	}
	static int Funke_Entity_TransferComponent(uint64_t id, const char* name, const uint64_t* identity, void* value, int size, int write) {
		if (!identity || !Application::IsMainThread()) return 0;
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(id, scene, handle)) return 0;
		const auto* info = FindComponentByName(name);
		if (!info || !info->IsModuleActive()) return 0;
		size_t payloadSize = info->managedSize;
		auto fields = info->managedFields;
		if (fields.empty() && !info->isDynamic) ScriptComponentLayoutAccess::BuiltIn(*info, fields, payloadSize);
		if (info->isDynamic) payloadSize = info->rawSize;
		ComponentAccess::Identity captured;
		std::memcpy(&captured, identity, sizeof(captured));
		return ComponentAccess::Transfer(scene->GetEntity(handle), *info, SceneManager::GetComponentRegistry().GetGeneration(),
			captured, value, size, write != 0, payloadSize) ? 1 : 0;
	}

	static int Funke_Scene_OpenQueryView(
		const char* sceneName,
		const char* writeNames,
		const char* readonlyNames,
		const char* mustHaveNames,
		const char* withoutNames,
		int enableFilter,
		void** outPointers,
		int maxRows)
	{
		return Funke_Scene_OpenQueryViewImpl(
			sceneName, writeNames, readonlyNames, mustHaveNames, withoutNames,
			enableFilter, outPointers, nullptr, maxRows);
	}

	static int Funke_Scene_OpenQueryViewWithEntities(
		const char* sceneName,
		const char* writeNames,
		const char* readonlyNames,
		const char* mustHaveNames,
		const char* withoutNames,
		int enableFilter,
		void** outPointers,
		uint64_t* outEntityIDs,
		int maxRows)
	{
		return Funke_Scene_OpenQueryViewImpl(
			sceneName, writeNames, readonlyNames, mustHaveNames, withoutNames,
			enableFilter, outPointers, outEntityIDs, maxRows);
	}

	static int Funke_Scene_QueryEntitiesFilteredInScene(
		const char* sceneName,
		const char* withComponents,
		const char* withoutComponents,
		const char* mustHaveComponents,
		int enableFilter,
		uint64_t* outEntityIDs, int maxOut)
	{
		return QueryEntitiesFilteredInScene(ResolveLoadedSceneForQuery(sceneName), withComponents, withoutComponents, mustHaveComponents, enableFilter, outEntityIDs, maxOut);
	}

	void ScriptBindingDetail::PopulateQueriesBindings(NativeBindings& b) {
		b.Scene_QueryEntities = FNK_GUARDED_BINDING(Funke_Scene_QueryEntities);
		b.Scene_QueryEntitiesFiltered = FNK_GUARDED_BINDING(Funke_Scene_QueryEntitiesFiltered);
		b.Scene_QueryEntitiesInScene = FNK_GUARDED_BINDING(Funke_Scene_QueryEntitiesInScene);
		b.Scene_QueryEntitiesFilteredInScene = FNK_GUARDED_BINDING(Funke_Scene_QueryEntitiesFilteredInScene);

		b.Scene_BeginQueryBorrow = FNK_GUARDED_BINDING(Funke_Scene_BeginQueryBorrow);
		b.Scene_EndQueryBorrow = FNK_GUARDED_BINDING(Funke_Scene_EndQueryBorrow);
		b.Scene_BeginJobQueryBorrow = FNK_GUARDED_BINDING(Funke_Scene_BeginJobQueryBorrow);
		b.Scene_EndJobQueryBorrow = FNK_GUARDED_BINDING(Funke_Scene_EndJobQueryBorrow);
		b.Entity_CaptureComponent = FNK_GUARDED_BINDING(Funke_Entity_CaptureComponent);
		b.Entity_TransferComponent = FNK_GUARDED_BINDING(Funke_Entity_TransferComponent);
		b.Scene_OpenQueryView      = FNK_GUARDED_BINDING(Funke_Scene_OpenQueryView);

		b.Scene_OpenQueryViewWithEntities = FNK_GUARDED_BINDING(Funke_Scene_OpenQueryViewWithEntities);
	}
} // namespace Funke

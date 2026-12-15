#include "pch.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Scene/Entity.hpp"
#include "Scene/SceneExtensions.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif
#include "Components/Tags.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/EntityBatchExecutor.hpp"
#include "Scripting/ScriptEngine.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

namespace Funke {
	namespace {
		// C# component wrappers are keyed by entity UUID. A scene restart loads the new copy before releasing
		// the old one, so both hold the same UUIDs; the old copy must not invalidate wrappers the new one uses.
		bool IsPersistentIdLiveInOtherScene(const Scene& self, uint64_t persistentId)
		{
			const size_t count = SceneManager::GetLoadedSceneCount();
			for (size_t i = 0; i < count; ++i) {
				const Scene* other = SceneManager::GetLoadedSceneAt(i);
				EntityHandle handle = entt::null;
				if (other && other != &self && other->TryResolveEntityRef(persistentId, handle)) {
					return true;
				}
			}
			return false;
		}

		void NotifyScriptsEntityDestroyed(const Scene& self, uint64_t persistentId)
		{
			if (persistentId != 0 && !IsPersistentIdLiveInOtherScene(self, persistentId)) {
				ScriptEngine::NotifyEntityDestroyed(persistentId);
			}
		}
	}

	Scene::~Scene()
	{
		// Empty the registry while every Scene member is still alive. Otherwise the
		// implicit dtor destroys m_Registry last, firing on_destroy hooks (camera,
		// transform, physics) that read/write already-destroyed members — UB. The
		// teardown gate stops the Camera2D hook from scanning a dying registry.
		// Normal scenes are already cleared by SceneManager::ReleaseScene (no-op here);
		// detached scenes (prefab inspector) reach this path with live entities.
		m_TearingDown = true;
		m_MainCameraEntity = entt::null;
		try {
			SceneExtensions::NotifySceneDestroyed(*this);
		}
		catch (...) {
		}
		try {
			if (!m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks) {
				m_Registry.view<UUIDComponent>().each([this](const UUIDComponent& uuid) {
					NotifyScriptsEntityDestroyed(*this, static_cast<uint64_t>(uuid.Id));
				});
			}
			m_Registry.clear();
		}
		catch (...) {
			// A destructor must not throw; destroy hooks are individually guarded,
			// but swallow defensively so teardown always completes.
		}
		try {
			if (Application* app = Application::GetInstance(); app && app->GetSceneManager()) {
				SceneManager::GetComponentRegistry().ScrubRegistry(m_Registry);
			}
		}
		catch (...) {
		}
		m_EntityLifetime.reset();
	}

	void Scene::DestroyEntity(Entity entity) {
		if (entity.IsValid() && entity.GetScene() == this) DestroyEntity(entity.GetHandle());
	}
	void Scene::DestroyEntity(EntityHandle nativeEntity) { DestroyEntityInternal(nativeEntity, true); }

	void Scene::DestroyEntity(EntityHandle nativeEntity, float delay) {
		if (delay <= 0.0f) {
			DestroyEntityInternal(nativeEntity, true);
			return;
		}
		if (!m_Registry.valid(nativeEntity) || IsEntityBeingDestroyed(nativeEntity)) return;
		m_PendingDestroys.Schedule(nativeEntity, delay);
	}

	void Scene::DetachDestroyedEntity(EntityHandle entity) {
		const auto* hierarchy = m_Registry.try_get<HierarchyComponent>(entity);
		if (!hierarchy || hierarchy->Parent == entt::null || !m_Registry.valid(hierarchy->Parent)) return;
		auto* parent = m_Registry.try_get<HierarchyComponent>(hierarchy->Parent);
		if (!parent) return;
		auto& children = parent->Children;
		const auto active = m_DestructionChildren.find(hierarchy->Parent);
		if (active == m_DestructionChildren.end()) {
			std::erase(children, entity);
			return;
		}

		auto& index = active->second;
		auto position = index.Positions.find(entity);
		if (index.Size != children.size() || index.HierarchyVersion != m_HierarchyVersion ||
			position == index.Positions.end() || position->second >= children.size() || children[position->second] != entity) {
			index.Positions.clear();
			index.Positions.reserve(children.size());
			index.Unique = true;
			for (size_t i = 0; i < children.size(); ++i) {
				if (!index.Positions.emplace(children[i], i).second) index.Unique = false;
			}
			index.Size = children.size();
			index.HierarchyVersion = m_HierarchyVersion;
			position = index.Positions.find(entity);
		}
		if (position == index.Positions.end()) return;
		if (!index.Unique) {
			std::erase(children, entity);
			index.HierarchyVersion = 0;
			return;
		}

		// Only doomed parents use swap-pop; the snapshot preserves callback order and every live sibling stays visible.
		const size_t slot = position->second;
		const EntityHandle moved = children.back();
		children[slot] = moved;
		children.pop_back();
		index.Positions.erase(position);
		if (slot < children.size()) index.Positions[moved] = slot;
		index.Size = children.size();
	}

	void Scene::DestroyEntityInternal(EntityHandle nativeEntity, bool markDirty) {
		if (nativeEntity == entt::null || !m_Registry.valid(nativeEntity) || IsEntityBeingDestroyed(nativeEntity)) return;

		ComponentAccess::BeforeMutation(m_Registry);
		TrackEntityDestruction(nativeEntity);
		m_PendingDestroys.Cancel(nativeEntity);
		try {
			if (markDirty && (m_IsDetached || !Application::GetIsPlaying())) { m_Dirty = true; ++m_Revision; }
			if (markDirty) m_UIDirty = true;

			if (const auto* hierarchy = m_Registry.try_get<HierarchyComponent>(nativeEntity)) {
				// Component storage can move and callbacks can mutate siblings during recursive destruction.
				const std::vector<EntityHandle> children = hierarchy->Children;
				if (!children.empty()) m_DestructionChildren.try_emplace(nativeEntity);
				for (EntityHandle child : children) DestroyEntityInternal(child, false);
			}
			m_DestructionChildren.erase(nativeEntity);
			DetachDestroyedEntity(nativeEntity);

			if (!m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks) {
				NotifyScriptsEntityDestroyed(*this, GetEntityPersistentID(nativeEntity));
			}

			UnregisterEntityIdentity(nativeEntity);
			// Dynamic components have no on_destroy hook, including in detached scenes.
			if (Application* app = Application::GetInstance(); app && app->GetSceneManager()) {
				SceneManager::GetComponentRegistry().ScrubEntity(m_Registry, nativeEntity);
			}
			m_Registry.destroy(nativeEntity);
			if (m_EntityCount > 0) --m_EntityCount;
		}
		catch (...) {
			m_DestructionChildren.erase(nativeEntity);
			UntrackEntityDestruction(nativeEntity);
			throw;
		}
		UntrackEntityDestruction(nativeEntity);
	}

	void Scene::TrackEntityDestruction(EntityHandle entity) {
		const size_t index = static_cast<size_t>(entt::to_entity(entity));
		if (index >= m_EntityDestructionMarks.size()) {
			m_EntityDestructionMarks.resize(index + 1, entt::null);
		}
		m_EntityDestructionMarks[index] = entity;
	}

	void Scene::UntrackEntityDestruction(EntityHandle entity) {
		const size_t index = static_cast<size_t>(entt::to_entity(entity));
		if (index < m_EntityDestructionMarks.size() && m_EntityDestructionMarks[index] == entity) {
			m_EntityDestructionMarks[index] = entt::null;
		}
	}

	bool Scene::IsEntityBeingDestroyed(EntityHandle entity) const {
		const size_t index = static_cast<size_t>(entt::to_entity(entity));
		return entity != entt::null && index < m_EntityDestructionMarks.size()
			&& m_EntityDestructionMarks[index] == entity;
	}

	void Scene::RollbackParallelEcbCreatedEntities(std::span<const EntityHandle> entities) noexcept
	{
		const bool wasSuppressed = std::exchange(m_SuppressEntityDestructionCallbacks, true);
		for (EntityHandle entity : entities) {
			try {
				if (m_Registry.valid(entity)) DestroyEntityInternal(entity, false);
			}
			catch (const std::exception& error) {
				FNK_CORE_ERROR_TAG("Scene", "Parallel ECB entity rollback failed: {}", error.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Scene", "Parallel ECB entity rollback failed");
			}
		}
		m_SuppressEntityDestructionCallbacks = wasSuppressed;
	}

	bool Scene::CanUseParallelEcbDestroy(std::span<const EntityHandle> entities)
	{
		if (!m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks
			&& !ScriptEngine::CanBatchEntityInvalidation()) return false;
		if (!CanUseParallelEcbComponent(entt::type_hash<EntityHandle>::value())) return false;
		for (EntityHandle entity : entities) {
			if (!m_Registry.valid(entity) || IsEntityBeingDestroyed(entity)) return false;
		}
		for (auto [hash, storage] : m_Registry.storage()) {
			if (storage.size() == 0) continue;
			if (CanUseParallelEcbComponent(hash)) continue;
			for (EntityHandle entity : entities) if (storage.contains(entity)) return false;
		}
		if (Application* app = Application::GetInstance(); app && app->GetSceneManager()) {
			bool hasDynamic = false;
			SceneManager::GetComponentRegistry().ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& info) {
				if (hasDynamic || !info.dynamicStorage) return;
				const auto view = info.dynamicStorage->GetSceneView(m_Registry);
				if (view.Size() == 0) return;
				for (EntityHandle entity : entities) {
					if (view.Contains(entity)) { hasDynamic = true; return; }
				}
			});
			if (hasDynamic) return false;
		}
		return true;
	}

	bool Scene::TryDestroyRuntimeEntityBatch(std::span<const uint64_t> ids)
	{
		const size_t n = ids.size();
		if (n < 128) return false;
		// Query workers may be writing component data used by the checks below.
		try { ComponentAccess::RequireNoBorrows(); }
		catch (const std::logic_error&) { return false; }
		const size_t loaded = SceneManager::GetLoadedSceneCount();
		if (n > m_RuntimeIdToEntity.size() || !m_EntityRefRemap.empty()
			|| loaded > 1 || (loaded == 1 && SceneManager::GetLoadedSceneAt(0) != this)
			|| !ScriptEngine::CanBatchEntityInvalidation()) return false;
		auto* app = Application::GetInstance();
		const auto& registry = std::as_const(m_Registry);
		if (!app || !app->GetSceneManager() || !registry.storage<ScriptComponent>()
			|| !registry.storage<EntityMetaDataComponent>() || !registry.storage<UUIDComponent>()) return false;
		static const bool timing = EcbEnvironmentFlag("FUNKE_ECB_TIMINGS");
		using Clock = std::chrono::steady_clock;
		const auto stamp = [&]() { return timing ? Clock::now() : Clock::time_point{}; };
		const auto start = stamp();
		auto& entityPool = m_Registry.storage<EntityHandle>();
		if (n > entityPool.free_list()) return false;
		const size_t first = entityPool.free_list() - n;
		const std::span<const EntityHandle> entityTail{entityPool.data() + first, n};
		auto& scripts = m_Registry.storage<ScriptComponent>();
		auto& metadata = m_Registry.storage<EntityMetaDataComponent>();
		auto& uuids = m_Registry.storage<UUIDComponent>();
		if (scripts.size() < n || metadata.size() < n || uuids.size() < n
			|| !CanStageEcbScriptMembership() || !CanUseParallelEcbComponent(entt::type_hash<EntityHandle>::value())
			|| !CanUseParallelEcbComponent(entt::type_hash<EntityMetaDataComponent>::value())
			|| !CanUseParallelEcbComponent(entt::type_hash<UUIDComponent>::value())) return false;

		// A spawn batch in its original order can resolve directly from consecutive identity rows.
		// Other selections use the normal UUID index, with generation marks to reject duplicates.
		auto identities = m_RuntimeIdToEntity.end() - static_cast<ptrdiff_t>(n);
		bool packed = true;
		for (size_t i = 0; i < n; ++i) {
			const auto [id, entity] = identities[static_cast<ptrdiff_t>(i)];
			if (entity != entityTail[i] || id != ids[i]) { packed = false; break; }
		}
		static thread_local std::vector<EntityHandle> dead;
		static thread_local std::vector<uint32_t> selected;
		static thread_local uint32_t generation = 0;
		if (packed) dead.assign(entityTail.begin(), entityTail.end());
		else {
			if (selected.size() < entityPool.size()) selected.resize(entityPool.size());
			if (!++generation) { std::fill(selected.begin(), selected.end(), 0); ++generation; }
			dead.clear();
			dead.reserve(n);
			for (auto id : ids) {
				EntityHandle entity;
				if (!TryResolveRuntimeID(id, entity)) return false;
				auto& mark = selected[entityPool.index(entity)];
				if (mark == generation) return false;
				mark = generation;
				dead.push_back(entity);
			}
		}
		const std::span<const EntityHandle> handles{dead};
		const auto isPoolTail = [&](const auto& pool) {
			return std::equal(handles.begin(), handles.end(), pool.data() + (pool.size() - n));
		};
		const bool aligned = isPoolTail(scripts) && isPoolTail(metadata) && isPoolTail(uuids);
		const auto scriptRows = scripts.crend() - static_cast<ptrdiff_t>(n);
		const auto metaRows = metadata.crend() - static_cast<ptrdiff_t>(n);
		const auto uuidRows = uuids.crend() - static_cast<ptrdiff_t>(n);
		for (size_t i = 0; i < n; ++i) {
			const auto entity = handles[i];
			const auto id = ids[i];
			if (!id || IsEntityBeingDestroyed(entity)) return false;
			if (!aligned && (!metadata.contains(entity) || !uuids.contains(entity) || !scripts.contains(entity))) return false;
			const auto& data = (aligned ? metaRows[i] : metadata.get(entity)).MetaData;
			if (data.Origin != EntityOrigin::Runtime || data.RuntimeID != id || uint64_t(data.SceneGUID)
				|| uint64_t((aligned ? uuidRows[i] : uuids.get(entity)).Id) != id) return false;
		}
		const auto resolved = stamp();
		auto& components = SceneManager::GetComponentRegistry();
		const auto& firstScripts = scripts.get(handles.front()).Scripts;
		if (firstScripts.size() != 1) return false;
		const auto& className = firstScripts.front().GetClassName();
		const auto* info = components.FindBySerializedName(className);
		if (!info || info->serializedName != className || !info->isDynamic || !info->dynamicStorage || info->remove.DynamicOwner() != info->dynamicStorage
			|| !components.OwnsDynamicStorage(info->typeIdU32, info->dynamicStorage)) return false;
		auto& dynamic = *info->dynamicStorage;
		const auto& rows = dynamic.Entities(m_Registry);
		if (rows.size() < n) return false;
		const bool dynamicTail = std::equal(handles.begin(), handles.end(), rows.end() - static_cast<ptrdiff_t>(n));
		const auto dynamicView = dynamicTail ? DynamicComponentStorage::SceneView{} : dynamic.GetSceneView(m_Registry);
		EcbExecutor execute(n >= 2048);
		std::atomic<bool> eligible{true};
		constexpr size_t chunk = 512;
		execute.RunTasks((n + chunk - 1) / chunk, [&](size_t task) noexcept {
			const size_t end = std::min((task + 1) * chunk, n);
			for (size_t i = task * chunk; i < end; ++i) {
				const auto entity = handles[i];
				const auto& membership = aligned ? scriptRows[i] : scripts.get(entity);
				if (membership.Scripts.size() == 1 && membership.ManagedComponents.empty() && (dynamicTail || dynamicView.Contains(entity))) {
					const auto& script = membership.Scripts.front();
					const auto& name = script.GetClassName();
					if (script.GetType() == ScriptType::Managed && !script.IsBound() && !script.HasAnyInstance()
						&& (&name == &className || name == className)) continue;
				}
				eligible.store(false, std::memory_order_relaxed);
				break;
			}
		});
		if (!eligible.load(std::memory_order_relaxed)) return false;
		// Editor and UI pools can be numerous but small. Inspect the smaller side of each intersection.
		const auto inBatch = [&](EntityHandle e) {
			return m_Registry.valid(e) && (packed ? entityPool.index(e) >= first : selected[entityPool.index(e)] == generation);
		};
		const auto overlaps = [&](const auto& pool, const EntityHandle* data, size_t size) {
			if (size == 0) return false;
			if (size < n) return std::any_of(data, data + size, inBatch);
			return std::any_of(handles.begin(), handles.end(), [&](auto e) { return pool.contains(e); });
		};
		for (auto [hash, pool] : m_Registry.storage()) {
			if (&pool == &scripts || &pool == &metadata || &pool == &uuids || &pool == &entityPool) continue;
			if (overlaps(pool, pool.data(), pool.size())) return false;
		}
		bool extraDynamic = false;
		components.ForEachDynamicStorage([&](DynamicComponentStorage& other) {
			if (extraDynamic || &other == &dynamic) return;
			const auto view = other.GetSceneView(m_Registry);
			const auto& members = view.Entities();
			extraDynamic = members.size() < n ? std::any_of(members.begin(), members.end(), inBatch)
				: std::any_of(handles.begin(), handles.end(), [&](auto e) { return view.Contains(e); });
		});
		if (extraDynamic) return false;
		const auto qualified = stamp();

		static thread_local decltype(scripts.prepare_bulk_remove(handles.begin(), handles.end())) scriptRemoval;
		static thread_local decltype(metadata.prepare_bulk_remove(handles.begin(), handles.end())) metaScratch;
		static thread_local decltype(uuids.prepare_bulk_remove(handles.begin(), handles.end())) idScratch;
		auto& metaRemoval = metaScratch;
		auto& idRemoval = idScratch;
		scripts.prepare_bulk_remove(scriptRemoval, handles.begin(), handles.end());
		metadata.prepare_bulk_remove(metaRemoval, handles.begin(), handles.end());
		uuids.prepare_bulk_remove(idRemoval, handles.begin(), handles.end());
		try { ComponentAccess::BeforeMutation(m_Registry); }
		catch (const std::logic_error&) { return false; }
		const auto prepared = stamp();
		if (!m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks)
			ScriptEngine::NotifyEntitiesDestroyed(ids.data(), static_cast<int>(n));
		if (m_PendingDestroys.Size()) for (auto entity : handles) m_PendingDestroys.Cancel(entity);
		const auto invalidated = stamp();

		// Sparse/packed arrays now have exclusive owners. Release the independent pools
		// alongside chunks of script destructors; EnTT joins before any moved rows are destroyed.
		EcbSerialExecutor serial;
		bool committedOtherPools = false;
		auto commit = [&](size_t count, auto&& kernel) noexcept {
			if (committedOtherPools) { execute(count, kernel); return; }
			committedOtherPools = true;
			constexpr size_t grain = 512;
			execute.RunTasks(3 + (count + grain - 1) / grain, [&](size_t task) noexcept {
				if (task == 0) {
					if (packed) m_RuntimeIdToEntity.erase(identities, m_RuntimeIdToEntity.end());
					else for (auto id : ids) m_RuntimeIdToEntity.erase(id);
				}
				else if (task == 1) {
					dynamic.RemoveBatch(m_Registry, handles, dynamicTail);
					metadata.bulk_remove(metaRemoval, serial);
					uuids.bulk_remove(idRemoval, serial);
				}
				else if (task == 2) {
					if (packed) entityPool.release_packed_suffix(n);
					else for (auto entity : handles) entityPool.erase(entity);
				}
				else {
					const size_t begin = (task - 3) * grain;
					for (size_t i = begin; i < std::min(begin + grain, count); ++i) kernel(i);
				}
			});
		};
		// ScriptComponent is nontrivial: bulk_remove always invokes the executor for its destructors.
		static_assert(!std::is_trivially_destructible_v<ScriptComponent>);
		scripts.bulk_remove(scriptRemoval, commit);
		const auto removed = stamp();
		m_EntityCount -= n;
		const bool removedScripts = !m_IsDetached && !m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks
			&& !scripts.on_destroy().empty();
		if (m_IsDetached || !Application::GetIsPlaying()) { m_Dirty = true; m_Revision += removedScripts ? 2 * n : n; }
		m_UIDirty = true;
		if (removedScripts) for (size_t i = 0; i < n; ++i) MarkStaticRenderDataDirty();
		if (timing) {
			const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
			FNK_CORE_INFO_TAG("EntityDestroyTiming", "entities={} resolve_ms={} qualify_ms={} prepare_ms={} invalidate_ms={} remove_ms={} finalize_ms={}",
				n, ms(start,resolved), ms(resolved,qualified), ms(qualified,prepared), ms(prepared,invalidated), ms(invalidated,removed), ms(removed,stamp()));
		}
		return true;
	}

	void Scene::PrepareParallelEcbDestroy(EntityHandle entity)
	{
		if (!m_Registry.valid(entity) || IsEntityBeingDestroyed(entity)) return;
		TrackEntityDestruction(entity);
		m_PendingDestroys.Cancel(entity);
		if (m_IsDetached || !Application::GetIsPlaying()) { m_Dirty = true; ++m_Revision; }
		m_UIDirty = true;
		if (!m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks) NotifyScriptsEntityDestroyed(*this, GetEntityPersistentID(entity));
		UnregisterEntityIdentity(entity);
#if FUNKE_WITH_2D
		if (m_Registry.all_of<Transform2DComponent>(entity)) OnTransform2DComponentDestroy(m_Registry, entity);
		if (m_Registry.all_of<SpriteRendererComponent>(entity)) OnSpriteRendererComponentDestroy(m_Registry, entity);
#endif
	}

	void Scene::PrepareParallelEcbDestroy(std::span<const EntityHandle> entities)
	{
		size_t required = m_EntityDestructionMarks.size();
		for (EntityHandle entity : entities) {
			if (m_Registry.valid(entity)) required = std::max(required, static_cast<size_t>(entt::to_entity(entity)) + 1);
		}
		m_EntityDestructionMarks.resize(required, entt::null);
		const bool notify = !m_LifecycleSuspended && !m_SuppressEntityDestructionCallbacks;
		if (notify && !ScriptEngine::CanBatchEntityInvalidation()) {
			for (EntityHandle entity : entities) PrepareParallelEcbDestroy(entity);
			return;
		}
		struct DestroyScratch {
			std::vector<uint64_t> Identities;
			std::vector<EntityHandle> Prepared;
			bool InUse = false;
		};
		static thread_local DestroyScratch shared;
		DestroyScratch local;
		auto& scratch = shared.InUse ? local : shared;
		struct ScratchScope {
			DestroyScratch& Value;
			~ScratchScope() { Value.InUse = false; }
		} scope{ scratch };
		scratch.InUse = true;
		auto& identities = scratch.Identities;
		auto& prepared = scratch.Prepared;
		identities.clear();
		prepared.clear();
		identities.reserve(entities.size());
		prepared.reserve(entities.size());
		const auto* uuids = std::as_const(m_Registry).storage<UUIDComponent>();
#if FUNKE_WITH_2D
		const auto* transforms = std::as_const(m_Registry).storage<Transform2DComponent>();
		const auto* sprites = std::as_const(m_Registry).storage<SpriteRendererComponent>();
		const auto* staticEntities = std::as_const(m_Registry).storage<StaticTag>();
#endif
		for (EntityHandle entity : entities) {
			if (!m_Registry.valid(entity) || IsEntityBeingDestroyed(entity)) continue;
			prepared.push_back(entity);
			TrackEntityDestruction(entity);
			m_PendingDestroys.Cancel(entity);
			if (notify && uuids && uuids->contains(entity)) {
				const uint64_t persistentId = static_cast<uint64_t>(uuids->get(entity).Id);
				if (persistentId != 0 && !IsPersistentIdLiveInOtherScene(*this, persistentId)) identities.push_back(persistentId);
			}
#if FUNKE_WITH_2D
			const bool hasTransform = transforms && transforms->contains(entity);
			if (hasTransform) m_TransformHierarchyDirty = true;
			if (staticEntities && staticEntities->contains(entity)) {
				if (hasTransform) MarkStaticRenderDataDirty();
				if (sprites && sprites->contains(entity)) MarkStaticRenderDataDirty();
			}
#endif
		}
		if (!prepared.empty()) {
			if (prepared.size() == m_EntityCount && prepared.size() == m_Registry.storage<EntityHandle>().free_list()) {
				m_RuntimeIdToEntity.clear();
				m_SceneGuidToEntity.clear();
			}
			else {
				for (EntityHandle entity : prepared) UnregisterEntityIdentity(entity);
			}
			MarkAllDirtyOnce();
		}
		if (notify) ScriptEngine::NotifyEntitiesDestroyed(identities.data(), static_cast<int>(identities.size()));
	}

	void Scene::FinalizeParallelEcbDestroy(EntityHandle entity)
	{
		if (!m_Registry.valid(entity) || !IsEntityBeingDestroyed(entity)) return;
		m_Registry.storage<EntityHandle>().erase(entity);
		if (m_EntityCount > 0) --m_EntityCount;
		UntrackEntityDestruction(entity);
	}

	void Scene::FinalizeParallelEcbDestroy(std::span<const EntityHandle> entities)
	{
		auto& storage = m_Registry.storage<EntityHandle>();
		for (EntityHandle entity : entities) {
			if (!m_Registry.valid(entity) || !IsEntityBeingDestroyed(entity)) continue;
			storage.erase(entity);
			if (m_EntityCount > 0) --m_EntityCount;
			UntrackEntityDestruction(entity);
		}
	}
} // namespace Funke

#include "pch.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Scene/Entity.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#endif
#include "Components/General/NameComponent.hpp"
#include "Core/EngineModules.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <typeindex>
#include <utility>

namespace Funke {
	namespace {
		void EnsureEntityCapacity(size_t current, size_t additional)
		{
			constexpr size_t k_MaxEntities = static_cast<size_t>(entt::entt_traits<EntityHandle>::entity_mask);
			if (current > k_MaxEntities || additional > k_MaxEntities - current) {
				FNK_THROW(FunkeErrorCode::OutOfRange,
					"Scene entity cap exceeded. Raise 'entityBits' in project.json and rebuild.");
			}
		}

		size_t CheckedReservationSize(size_t current, size_t additional)
		{
			if (additional > (std::numeric_limits<size_t>::max)() - current) {
				FNK_THROW(FunkeErrorCode::OutOfRange, "Scene reservation size overflow");
			}
			return current + additional;
		}

		size_t GrowingCapacity(size_t current, size_t requested, size_t maximum)
		{
			return std::max(requested, current > maximum / 2 ? maximum : current * 2);
		}

		template<typename TContainer>
		void ReserveGeometrically(TContainer& container, size_t requested)
		{
			const size_t capacity = container.capacity();
			if (requested <= capacity) return;
			size_t maximum = (std::numeric_limits<size_t>::max)();
			if constexpr (requires { container.max_size(); }) maximum = container.max_size();
			container.reserve(GrowingCapacity(capacity, requested, maximum));
		}

		template<typename TMap>
		void ReserveIdentityCapacity(TMap& identities, size_t requested)
		{
			const size_t maximum = identities.max_size();
			const long double available = static_cast<long double>(identities.bucket_count()) * identities.max_load_factor();
			const size_t capacity = available >= static_cast<long double>(maximum)
				? maximum : static_cast<size_t>(available);
			if (requested > capacity) identities.reserve(GrowingCapacity(capacity, requested, maximum));
		}
	}

	void Scene::AddDefaultTransform(EntityHandle entity) {
#if FUNKE_WITH_2D
		if (EngineModules::IsActive(EngineModule::TwoD)) {
			AddComponent<Transform2DComponent>(entity);
			return;
		}
#endif
#if FUNKE_WITH_3D
		if (EngineModules::IsActive(EngineModule::ThreeD)) {
			AddComponent<Transform3DComponent>(entity);
		}
#endif
		(void)entity;
	}

	Entity Scene::CreateEntity() {
		auto entityHandle = CreateEntityHandle(EntityOrigin::Scene);
		AddDefaultTransform(entityHandle);
		return Entity(entityHandle, *this);
	}
	Entity Scene::CreateEntity(const std::string& name) {
		auto entityHandle = CreateEntityHandle(EntityOrigin::Scene);
		AddDefaultTransform(entityHandle);
		if (!name.empty()) {
			AddComponent<NameComponent>(entityHandle, name);
		}
		return Entity(entityHandle, *this);
	}
	Entity Scene::CreateEmptyEntity() {
		auto entityHandle = CreateEntityHandle(EntityOrigin::Scene);
		return Entity(entityHandle, *this);
	}

	Entity Scene::CreateRuntimeEntity() {
		auto entityHandle = CreateEntityHandle(EntityOrigin::Runtime);
		AddDefaultTransform(entityHandle);
		return Entity(entityHandle, *this);
	}

	Entity Scene::CreateRuntimeEntity(const std::string& name) {
		auto entityHandle = CreateEntityHandle(EntityOrigin::Runtime);
		AddDefaultTransform(entityHandle);
		if (!name.empty()) {
			AddComponent<NameComponent>(entityHandle, name);
		}
		return Entity(entityHandle, *this);
	}

	Entity Scene::CreatePrefabInstance(AssetGUID prefabGuid, const std::string& name) {
		// Instantiate through the serializer so prefab component data, identity, and overrides follow one path.
		const EntityHandle entityHandle = SceneSerializer::InstantiatePrefab(*this, static_cast<uint64_t>(prefabGuid));
		if (entityHandle == entt::null) {
			FNK_CORE_WARN_TAG("Scene", "Failed to instantiate prefab '{}'", static_cast<uint64_t>(prefabGuid));
			return Entity::Null;
		}

		if (!name.empty()) {
			if (HasComponent<NameComponent>(entityHandle)) {
				GetComponent<NameComponent>(entityHandle).Name = name;
			}
			else {
				AddComponent<NameComponent>(entityHandle, name);
			}
		}
		return Entity(entityHandle, *this);
	}

	EntityHandle Scene::CreateEntityHandle(EntityOrigin origin, AssetGUID prefabGuid, AssetGUID sceneGuid, EntityID runtimeId) {
		ComponentAccess::BeforeMutation(m_Registry);
		EnsureEntityCapacity(m_EntityCount, 1);
		EntityHandle entityHandle = m_Registry.create();
		++m_EntityCount;
		MarkHierarchyStructureDirty();
		SetEntityMetaData(entityHandle, origin, prefabGuid, sceneGuid, runtimeId);
		if (origin != EntityOrigin::Runtime && (m_IsDetached || !Application::GetIsPlaying())) {
			m_Dirty = true;
			++m_Revision;
		}
		// MUST pulse in both editor and runtime: UIEventSystem preview path early-outs on !IsUIDirty(),
		// so newly-created widgets would render invisibly until the value was touched.
		m_UIDirty = true;
		return entityHandle;
	}

	void Scene::ReserveForLoadRuntime(std::size_t entityCount,
		std::span<const std::pair<uint32_t, std::size_t>> /*perTypeCounts*/)
	{
		if (entityCount == 0) return;
		auto& entities = m_Registry.storage<EntityHandle>();
		const size_t liveCount = CheckedReservationSize(entities.free_list(), entityCount);
		const size_t identityCount = CheckedReservationSize(m_RuntimeIdToEntity.size(), entityCount);
		const size_t dirtyCount = CheckedReservationSize(m_DirtyTransformEntities.size(), entityCount);
		ReserveGeometrically(entities, liveCount);
		ReserveIdentityCapacity(m_RuntimeIdToEntity, identityCount);
		ReserveGeometrically(m_DirtyTransformEntities, dirtyCount);
		ReserveGeometrically(m_DirtyTransformEntityMarks, std::max(entities.size(), liveCount));
		// Per-component reservation is omitted: our stable u32 ID doesn't map back to entt::id_type;
		// use the templated ReserveForLoad<T...> overload for statically-typed fast path.
	}

	void Scene::SetEntityMetaDataNoFlags(
		EntityHandle entity,
		EntityOrigin origin,
		AssetGUID prefabGuid,
		AssetGUID sceneGuid,
		EntityID runtimeId)
	{
		// Snapshot + restore m_Dirty/m_UIDirty so this is a no-op on dirty flags regardless of origin/play state; caller calls MarkAllDirtyOnce() for the batch.
		const bool savedDirty = m_Dirty;
		const bool savedUIDirty = m_UIDirty;
		SetEntityMetaData(entity, origin, prefabGuid, sceneGuid, runtimeId);
		m_Dirty = savedDirty;
		m_UIDirty = savedUIDirty;
	}

	void Scene::MarkAllDirtyOnce()
	{
		if (m_IsDetached || !Application::GetIsPlaying()) { m_Dirty = true; ++m_Revision; }
		m_UIDirty = true;
	}

	void Scene::SetRuntimeEntityMetaDataBulk(std::span<const EntityHandle> entities,
		std::span<const uint8_t> skip)
	{
		if ((!entities.empty() && entities.data() == nullptr)
			|| (!skip.empty() && (skip.size() != entities.size() || skip.data() == nullptr))) {
			FNK_THROW(FunkeErrorCode::InvalidArgument,
				"Scene::SetRuntimeEntityMetaDataBulk: invalid entity span or skip mask");
		}
		const size_t count = skip.empty() ? entities.size()
			: static_cast<size_t>(std::count(skip.begin(), skip.end(), uint8_t{ 0 }));
		if (count == 0) return;
		auto* metadata = &m_Registry.storage<EntityMetaDataComponent>();
		auto* legacyIds = &m_Registry.storage<UUIDComponent>();
		const auto* prefabs = std::as_const(m_Registry).storage<PrefabInstanceComponent>();
		ReserveGeometrically(*metadata, CheckedReservationSize(metadata->size(), count));
		ReserveGeometrically(*legacyIds, CheckedReservationSize(legacyIds->size(), count));
		ReserveIdentityCapacity(m_RuntimeIdToEntity, CheckedReservationSize(m_RuntimeIdToEntity.size(), count));
		bool hasConstructListeners = !metadata->on_construct().empty() || !legacyIds->on_construct().empty();
		for (size_t index = 0; index < entities.size(); ++index) {
			if (!skip.empty() && skip[index] != 0) continue;
			const EntityHandle entity = entities[index];
			if (!m_Registry.valid(entity)) continue;
			if (hasConstructListeners || metadata->contains(entity) || legacyIds->contains(entity)
				|| (prefabs != nullptr && prefabs->contains(entity))) {
				SetEntityMetaDataNoFlags(entity, EntityOrigin::Runtime);
				metadata = &m_Registry.storage<EntityMetaDataComponent>();
				legacyIds = &m_Registry.storage<UUIDComponent>();
				prefabs = std::as_const(m_Registry).storage<PrefabInstanceComponent>();
				hasConstructListeners = !metadata->on_construct().empty() || !legacyIds->on_construct().empty();
				continue;
			}
			EntityID runtimeId = 0;
			try {
				do {
					runtimeId = static_cast<uint64_t>(UUID());
				} while (runtimeId == 0 || m_SceneGuidToEntity.contains(runtimeId)
					|| !m_RuntimeIdToEntity.try_emplace(runtimeId, entity).second);
				// With no construction listeners, provisional indexing is unobservable and saves a second hash lookup.
				metadata->emplace(entity, EntityMetaDataComponent{
					EntityMetaData{ runtimeId, AssetGUID(0), AssetGUID(0), EntityOrigin::Runtime } });
				legacyIds->emplace(entity, runtimeId);
			}
			catch (...) {
				const auto provisional = m_RuntimeIdToEntity.find(runtimeId);
				if (provisional != m_RuntimeIdToEntity.end() && provisional->second == entity) {
					m_RuntimeIdToEntity.erase(provisional);
				}
				throw;
			}
		}
	}

	void Scene::CommitRuntimeEntityIdentities(std::span<const EntityHandle> entities, std::span<uint64_t> candidateIds)
	{
		if (entities.size() != candidateIds.size()
			|| (!entities.empty() && (!entities.data() || !candidateIds.data()))) {
			FNK_THROW(FunkeErrorCode::InvalidArgument, "Runtime identity batch has mismatched or null spans");
		}
		auto* metadata = const_cast<entt::registry::storage_for_type<EntityMetaDataComponent>*>(
			std::as_const(m_Registry).storage<EntityMetaDataComponent>());
		auto* legacyIds = const_cast<entt::registry::storage_for_type<UUIDComponent>*>(
			std::as_const(m_Registry).storage<UUIDComponent>());
		for (size_t index = 0; index < entities.size(); ++index) {
			const EntityHandle entity = entities[index];
			if (!m_Registry.valid(entity) || !metadata || !metadata->contains(entity)
				|| !legacyIds || !legacyIds->contains(entity)) {
				FNK_THROW(FunkeErrorCode::InvalidArgument, "Runtime identity batch requires prepared identity rows");
			}
			const auto& data = metadata->get(entity).MetaData;
			const auto indexed = m_RuntimeIdToEntity.find(data.RuntimeID);
			if (data.Origin != EntityOrigin::Runtime || data.RuntimeID != candidateIds[index]
				|| static_cast<uint64_t>(legacyIds->get(entity).Id) != candidateIds[index]
				|| (indexed != m_RuntimeIdToEntity.end() && indexed->second == entity)) {
				FNK_THROW(FunkeErrorCode::InvalidArgument, "Runtime identity batch requires fresh matching identity rows");
			}
		}
		ReserveIdentityCapacity(m_RuntimeIdToEntity, CheckedReservationSize(m_RuntimeIdToEntity.size(), entities.size()));
		size_t committed = 0;
		try {
			for (; committed < entities.size(); ++committed) {
				uint64_t runtimeId = candidateIds[committed];
				while (runtimeId == 0 || m_SceneGuidToEntity.contains(runtimeId)
					|| !m_RuntimeIdToEntity.try_emplace(runtimeId, entities[committed]).second) {
					runtimeId = static_cast<uint64_t>(UUID());
				}
				candidateIds[committed] = runtimeId;
				metadata->get(entities[committed]).MetaData.RuntimeID = runtimeId;
				legacyIds->get(entities[committed]).Id = UUID(runtimeId);
			}
		}
		catch (...) {
			for (size_t index = 0; index < committed; ++index) m_RuntimeIdToEntity.erase(candidateIds[index]);
			throw;
		}
	}

	void Scene::CreateEntitiesBulk(std::size_t n, std::span<EntityHandle> out) {
		if (n == 0) {
			return;
		}
		ComponentAccess::BeforeMutation(m_Registry);
		EnsureEntityCapacity(m_EntityCount, n);
		if (out.size() < n || out.data() == nullptr) {
			FNK_THROW(FunkeErrorCode::InvalidArgument,
				"Scene::CreateEntitiesBulk: output span is smaller than the requested count or null");
		}
		auto& entities = m_Registry.storage<EntityHandle>();
		ReserveGeometrically(entities, CheckedReservationSize(entities.free_list(), n));
		m_Registry.create(out.begin(), out.begin() + n);
		m_EntityCount += n;
		MarkHierarchyStructureDirty();
	}

	namespace {
		struct RuntimePoint {
			uint32_t Stamp;
			float X, Y;
		};
		std::atomic<uint64_t> s_NextPointBatch{1};

		template<class Pool>
		auto FindRuntimePoint(Pool& points, uint64_t id) -> decltype(&points.get(EntityHandle{})) {
			auto handle = static_cast<EntityHandle>(static_cast<uint32_t>(id));
			if (!points.contains(handle)) return nullptr;
			auto& point = points.get(handle);
			return point.Stamp == (id >> 32) ? &point : nullptr;
		}
	}

	void Scene::CreateRuntimePoints(std::span<uint64_t> ids) {
		if (ids.empty()) return;
		auto& points = m_Registry.storage<RuntimePoint>();
		auto& entities = m_Registry.storage<EntityHandle>();
		ComponentAccess::BeforeMutation(m_Registry);
		EnsureEntityCapacity(m_EntityCount, ids.size());
		const uint64_t stamp = s_NextPointBatch.fetch_add(1, std::memory_order_relaxed);
		if (stamp > UINT32_MAX) FNK_THROW(FunkeErrorCode::OutOfRange, "Runtime point ID space exhausted");
		ReserveGeometrically(points, CheckedReservationSize(points.size(), ids.size()));
		ReserveGeometrically(entities, CheckedReservationSize(entities.free_list(), ids.size()));
		if (entities.on_construct().empty() && entities.on_destroy().empty() && points.on_construct().empty()) {
			const size_t first = entities.free_list();
			const size_t end = first + ids.size();
			// Vacant EnTT slots already carry their next generation and their correct sparse index.
			entities.free_list(std::min(end, entities.size()));
			try {
				while (entities.free_list() < end) entities.generate();
				const EntityHandle* handles = entities.data() + first;
				points.bulk_insert(handles, handles + ids.size(),
					[](size_t count, auto& initialize) noexcept {
						for (size_t i = 0; i < count; ++i) initialize(i);
					},
					[&](RuntimePoint* point, size_t i) noexcept {
						std::construct_at(point, RuntimePoint{static_cast<uint32_t>(stamp), 0.f, 0.f});
						ids[i] = (stamp << 32) | entt::to_integral(handles[i]);
					});
			} catch (...) {
				// No IDs escaped and bulk_insert rolls back its component rows.
				entities.free_list(first);
				throw;
			}
			m_EntityCount += ids.size();
			MarkHierarchyStructureDirty();
			return;
		}
		size_t created = 0;
		try {
			for (uint64_t& id : ids) {
				const EntityHandle handle = m_Registry.create();
				id = (stamp << 32) | entt::to_integral(handle);
				++created;
				++m_EntityCount;
				points.emplace(handle, static_cast<uint32_t>(stamp), 0.f, 0.f);
			}
		} catch (...) {
			for (uint64_t id : ids.first(created)) DestroyEntity(static_cast<EntityHandle>(static_cast<uint32_t>(id)));
			std::fill(ids.begin(), ids.end(), uint64_t{0});
			throw;
		}
		MarkHierarchyStructureDirty();
	}

	int Scene::TranslateRuntimePoints(std::span<const uint64_t> ids, float dx, float dy) {
		auto& points = m_Registry.storage<RuntimePoint>();
		int matched = 0;
		for (uint64_t id : ids) {
			if (auto* point = FindRuntimePoint(points, id)) {
				point->X += dx;
				point->Y += dy;
				++matched;
			}
		}
		return matched;
	}

	int Scene::ReadRuntimePoints(std::span<const uint64_t> ids, float* xy) const {
		const auto* points = m_Registry.storage<RuntimePoint>();
		int matched = 0;
		for (uint64_t id : ids) {
			const RuntimePoint* point = points ? FindRuntimePoint(*points, id) : nullptr;
			if (xy) {
				*xy++ = point ? point->X : 0.f;
				*xy++ = point ? point->Y : 0.f;
			}
			if (point) ++matched;
		}
		return matched;
	}

	int Scene::DestroyRuntimePoints(std::span<const uint64_t> ids) {
		if (ids.empty()) return 0;
		ComponentAccess::BeforeMutation(m_Registry);
		auto& points = m_Registry.storage<RuntimePoint>();
		auto& entities = m_Registry.storage<EntityHandle>();
		// Native systems can attach other components. Preserve their hierarchy, script and destruction callbacks.
		bool plain = entities.on_destroy().empty() && points.on_destroy().empty();
		for (auto [hash, storage] : m_Registry.storage()) {
			if (!plain) break;
			if (hash == entt::type_hash<RuntimePoint>::value() || hash == entt::type_hash<EntityHandle>::value() || storage.empty()) continue;
			if (storage.size() < ids.size()) {
				for (EntityHandle entity : storage) {
					if (points.contains(entity)) { plain = false; break; }
				}
			} else {
				for (uint64_t id : ids) {
					if (storage.contains(static_cast<EntityHandle>(static_cast<uint32_t>(id)))) { plain = false; break; }
				}
			}
		}
		if (plain && Application::GetInstance() && Application::GetInstance()->GetSceneManager()) {
			SceneManager::GetComponentRegistry().ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& info) {
				if (!plain || !info.dynamicStorage) return;
				const auto view = info.dynamicStorage->GetSceneView(m_Registry);
				if (view.Size() < ids.size()) {
					for (EntityHandle entity : view.Entities()) {
						if (points.contains(entity)) { plain = false; break; }
					}
				} else {
					for (uint64_t id : ids) {
						if (view.Contains(static_cast<EntityHandle>(static_cast<uint32_t>(id)))) { plain = false; break; }
					}
				}
			});
		}
		const size_t live = entities.free_list();
		if (plain && !m_PendingDestroys.Size() && points.size() == ids.size() && live >= ids.size()) {
			const size_t first = live - ids.size();
			const EntityHandle* tail = entities.data() + first;
			bool wholeTail = true;
			for (size_t i = 0; i < ids.size(); ++i) {
				const auto handle = static_cast<EntityHandle>(static_cast<uint32_t>(ids[i]));
				if (tail[i] != handle || points.data()[i] != handle
					|| points.get(handle).Stamp != (ids[i] >> 32) || IsEntityBeingDestroyed(handle)) {
					wholeTail = false;
					break;
				}
			}
			if (wholeTail) {
				points.clear();
				for (size_t i = 0; i < ids.size(); ++i) entities.bump(entt::entt_traits<EntityHandle>::next(tail[i]));
				entities.free_list(first);
				m_EntityCount -= ids.size();
				MarkHierarchyStructureDirty();
				return static_cast<int>(ids.size());
			}
		}
		int destroyed = 0;
		for (uint64_t id : ids) {
			if (!FindRuntimePoint(points, id)) continue;
			const auto handle = static_cast<EntityHandle>(static_cast<uint32_t>(id));
			if (IsEntityBeingDestroyed(handle)) continue;
			if (plain) {
				if (m_PendingDestroys.Size()) m_PendingDestroys.Cancel(handle);
				points.erase(handle);
				entities.erase(handle);
				--m_EntityCount;
			} else {
				DestroyEntity(handle);
			}
			++destroyed;
		}
		if (plain && destroyed) MarkHierarchyStructureDirty();
		return destroyed;
	}
} // namespace Funke

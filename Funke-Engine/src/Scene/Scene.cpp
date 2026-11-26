#include "pch.hpp"
#include <atomic>
#include "Scene/ComponentAccess.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/Scene.hpp"
#include "Scene/Entity.hpp"
#include "Scene/SceneExtensions.hpp"

#include "Components/Audio/AudioSourceComponent.hpp"

#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Graphics/Renderer2D.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#endif
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Core/EngineModules.hpp"
#include "Graphics/StaticRenderData.hpp"
#include <Components/Tags.hpp>

#include "Components/General/UUIDComponent.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/EntityBatchExecutor.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <exception>
#include <limits>
#include <typeinfo>
#include <unordered_set>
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

		class ManagedSceneSystem final : public SceneSystem {
		public:
			explicit ManagedSceneSystem(std::string className)
				: m_ClassName(std::move(className)) {}

			~ManagedSceneSystem() noexcept override
			{
				const uint32_t handle = std::exchange(m_Handle, 0);
				if (handle == 0) return;

				// A failed Awake owns an instance but must not receive lifecycle callbacks.
				try {
					ScriptEngine::DestroySceneSystemInstance(handle);
				}
				catch (...) {
				}
			}

			const std::string& GetClassName() const { return m_ClassName; }
			uint32_t GetHandle() const { return m_Handle; }
			bool HasEnteredLifecycle() const { return m_Handle != 0 || m_AwakeInvoked || m_StartInvoked; }

			void Start(Scene& scene) override
			{
				if (!EnsureInstance(scene, true)) return;
				if (!IsEnabled()) return;
				InvokeEnableIfNeeded();
				if (!IsEnabled()) return;
				InvokeStartIfNeeded();
			}

			void Update(Scene&) override
			{
				if (!ShouldRunInCurrentMode()) {
					return;
				}
				if (m_Handle != 0) {
					FUNKE_PROFILE_SCOPE("ManagedSceneSystem");
					ScriptEngine::InvokeSceneSystemUpdate(m_Handle);
				}
			}

			// Lazy-creates managed instance and guards against double-fire across reload.
			void Awake(Scene& scene) override
			{
				if (!EnsureInstance(scene, false)) return;
				InvokeAwakeIfNeeded();
			}

			void FixedUpdate(Scene&) override
			{
				if (!ShouldRunInCurrentMode()) {
					return;
				}
				if (m_Handle != 0) {
					ScriptEngine::InvokeSceneSystemFixedUpdate(m_Handle);
				}
			}

			void OnEnable(Scene& scene) override
			{
				// If a SceneSystem starts disabled, Awake/Start are skipped by the
				// scene lifecycle. Enabling it later from code should still bring
				// the managed instance fully online before the next Update.
				if (!EnsureInstance(scene, true)) return;
				InvokeAwakeIfNeeded();
				if (!IsEnabled()) return;
				InvokeEnableIfNeeded();
				if (!IsEnabled()) return;
				InvokeStartIfNeeded();
			}

			void OnDisable(Scene&) override
			{
				if (m_Handle != 0 && m_EnableInvoked) {
					m_EnableInvoked = false;
					ScriptEngine::InvokeSceneSystemDisable(m_Handle);
				}
			}

			void OnDestroy(Scene&) override
			{
				const uint32_t handle = std::exchange(m_Handle, 0);
				const bool wasEnabled = std::exchange(m_EnableInvoked, false);
				m_StartInvoked = false;
				m_AwakeInvoked = false;
				if (handle == 0) return;
				if (wasEnabled) ScriptEngine::InvokeSceneSystemDisable(handle);
				ScriptEngine::InvokeSceneSystemDestroy(handle);
				ScriptEngine::DestroySceneSystemInstance(handle);
			}

		private:
			bool ShouldRunInCurrentMode() const
			{
				return !Application::IsEditor() || Application::GetIsPlaying();
			}

			bool EnsureInstance(Scene& scene, bool warnIfMissing)
			{
				if (!ShouldRunInCurrentMode()) {
					return false;
				}

				if (m_Handle != 0) {
					return true;
				}

				if (!ScriptEngine::SceneSystemClassExists(m_ClassName)) {
					if (warnIfMissing) {
						FNK_CORE_WARN_TAG("Scene", "SceneSystem '{}' was registered on scene '{}' but no matching class was found", m_ClassName, scene.GetName());
					}
					return false;
				}

				m_Handle = ScriptEngine::CreateSceneSystemInstance(m_ClassName, scene.GetName(), &scene);
				ApplyFieldOverrides(scene);
				return m_Handle != 0;
			}

			void InvokeAwakeIfNeeded()
			{
				if (m_Handle != 0 && !m_AwakeInvoked) {
					m_AwakeInvoked = true;
					ScriptEngine::InvokeSceneSystemAwake(m_Handle);
				}
			}

			void InvokeEnableIfNeeded()
			{
				if (m_Handle != 0 && !m_EnableInvoked) {
					m_EnableInvoked = true;
					ScriptEngine::InvokeSceneSystemEnable(m_Handle);
				}
			}

			void InvokeStartIfNeeded()
			{
				if (m_Handle != 0 && !m_StartInvoked) {
					m_StartInvoked = true;
					ScriptEngine::InvokeSceneSystemStart(m_Handle);
				}
			}

			void ApplyFieldOverrides(Scene& scene)
			{
				if (m_Handle == 0) return;
				const auto* overrides = scene.GetSceneSystemFieldValues(m_ClassName);
				if (!overrides) return;

				// Entity-ref fields (e.g. a Transform2D pointing at the Player) resolve
				// against ScriptEngine::GetScene(). In the standalone runtime these scene-
				// system overrides are applied during the scene's Awake pass, BEFORE the
				// scene is registered as loaded/active, so without a current-scene scope
				// ResolveEntityReference has nothing to search and the ref silently
				// resolves to null (the editor dodges this by applying scene-system fields
				// at play-start, after the scene is live). Point the current scene at this
				// one for the duration of the apply, mirroring ScriptSystem's ScriptSceneScope.
				Scene* const previousScene = ScriptEngine::GetScene();
				ScriptEngine::SetScene(&scene);
				for (const auto& [fieldName, value] : *overrides) {
					ScriptEngine::SetSceneSystemField(m_Handle, fieldName.c_str(), value.c_str());
				}
				ScriptEngine::SetScene(previousScene);
			}

			std::string m_ClassName;
			uint32_t m_Handle = 0;
			bool m_EnableInvoked = false;
			bool m_AwakeInvoked = false; // H7
			bool m_StartInvoked = false;
		};

		bool IsManagedSceneSystem(const std::unique_ptr<SceneSystem>& system)
		{
			return dynamic_cast<ManagedSceneSystem*>(system.get()) != nullptr;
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

	Scene::LoadGuard::LoadGuard(Scene& scene)
		: m_Scene(scene)
		// Only the outermost guard owns the suppression scope; inner guards become no-ops.
		, m_OwnsSuppression(!scene.m_SuppressConstructHooks)
	{
		if (m_OwnsSuppression) {
			m_Scene.m_SuppressConstructHooks = true;
		}
	}

	Scene::LoadGuard::~LoadGuard() {
		if (!m_OwnsSuppression) {
			return;
		}
		// Clear FIRST so re-invoked hooks run their body (each hook short-circuits while flag is set).
		m_Scene.m_SuppressConstructHooks = false;

		if (m_Scene.m_DeferredConstructHooks.empty()) {
			return;
		}

		// Move-out so hooks triggered during flush append to a fresh vector instead of mutating the one we're iterating.
		auto hooks = std::move(m_Scene.m_DeferredConstructHooks);
		const bool wasFlushing = std::exchange(m_Scene.m_FlushingDeferredHooks, true);
		for (auto& h : hooks) {
			if (m_Scene.m_Registry.valid(h.entity)) {
				(m_Scene.*h.fn)(m_Scene.m_Registry, h.entity);
			}
		}
		m_Scene.m_FlushingDeferredHooks = wasFlushing;
		if (m_Scene.m_DeferredConstructHooks.empty()
			&& m_Scene.m_DeferredConstructHooks.capacity() < hooks.capacity()) {
			hooks.clear();
			m_Scene.m_DeferredConstructHooks.swap(hooks);
		}
	}

	Scene::EnabledStateBatch::EnabledStateBatch(Scene* scene)
		: m_Scene(scene)
	{
		if (m_Scene) {
			++m_Scene->m_EnabledStateBatchDepth;
		}
	}

	Scene::EnabledStateBatch::~EnabledStateBatch()
	{
		if (m_Scene && --m_Scene->m_EnabledStateBatchDepth == 0) {
			m_Scene->FlushEnabledStateEdges();
		}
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

	bool Scene::CanStageEcbScriptMembership()
	{
		auto& scripts = m_Registry.storage<ScriptComponent>();
		return scripts.on_construct().empty() && scripts.on_update().empty()
			&& (scripts.on_destroy().empty() || scripts.on_destroy().only<&Scene::OnScriptComponentDestroy>(this));
	}

	bool Scene::CanUseParallelEcbComponent(entt::id_type storageHash)
	{
		const auto noSignals = [](auto* storage) {
			return !storage || (storage->on_construct().empty() && storage->on_destroy().empty()
				&& storage->on_update().empty());
		};
		if (storageHash == entt::type_hash<EntityHandle>::value()) return noSignals(&m_Registry.storage<EntityHandle>());
		if (storageHash == entt::type_hash<EntityMetaDataComponent>::value()) {
			return noSignals(const_cast<entt::registry::storage_for_type<EntityMetaDataComponent>*>(
				std::as_const(m_Registry).storage<EntityMetaDataComponent>()));
		}
		if (storageHash == entt::type_hash<UUIDComponent>::value()) {
			return noSignals(const_cast<entt::registry::storage_for_type<UUIDComponent>*>(
				std::as_const(m_Registry).storage<UUIDComponent>()));
		}
#if FUNKE_WITH_2D
		if (storageHash == entt::type_hash<Transform2DComponent>::value()) {
			auto& storage = m_Registry.storage<Transform2DComponent>();
			return storage.on_construct().only<&Scene::OnTransform2DComponentConstruct>(this)
				&& storage.on_destroy().only<&Scene::OnTransform2DComponentDestroy>(this)
				&& storage.on_update().empty();
		}
		if (storageHash == entt::type_hash<SpriteRendererComponent>::value()) {
			auto& storage = m_Registry.storage<SpriteRendererComponent>();
			return storage.on_construct().only<&Scene::OnSpriteRendererComponentConstruct>(this)
				&& storage.on_destroy().only<&Scene::OnSpriteRendererComponentDestroy>(this)
				&& storage.on_update().empty();
		}
#endif
		return false;
	}

	void Scene::NotifyParallelEcbComponentConstructed(entt::id_type storageHash, EntityHandle entity)
	{
		if (!m_Registry.valid(entity)) return;
#if FUNKE_WITH_2D
		if (storageHash == entt::type_hash<Transform2DComponent>::value()) OnTransform2DComponentConstruct(m_Registry, entity);
		else if (storageHash == entt::type_hash<SpriteRendererComponent>::value()) OnSpriteRendererComponentConstruct(m_Registry, entity);
#endif
	}

	void Scene::NotifyParallelEcbComponentDestroying(entt::id_type storageHash, EntityHandle entity)
	{
		if (!m_Registry.valid(entity)) return;
#if FUNKE_WITH_2D
		if (storageHash == entt::type_hash<Transform2DComponent>::value()) OnTransform2DComponentDestroy(m_Registry, entity);
		else if (storageHash == entt::type_hash<SpriteRendererComponent>::value()) OnSpriteRendererComponentDestroy(m_Registry, entity);
#endif
	}

	void Scene::NotifyParallelEcbComponentsConstructed(entt::id_type storageHash, std::span<const EntityHandle> entities)
	{
#if FUNKE_WITH_2D
		if (entities.empty()) return;
		auto* transforms = const_cast<entt::registry::storage_for_type<Transform2DComponent>*>(
			std::as_const(m_Registry).storage<Transform2DComponent>());
		if (m_SuppressConstructHooks) {
			for (EntityHandle entity : entities) {
				NotifyParallelEcbComponentConstructed(storageHash, entity);
				if (storageHash == entt::type_hash<Transform2DComponent>::value() && transforms && transforms->contains(entity)) {
					transforms->get(entity).MarkDirty();
				}
			}
			return;
		}
		if (storageHash == entt::type_hash<Transform2DComponent>::value() && transforms) {
			for (EntityHandle entity : entities) {
				if (!m_Registry.valid(entity) || !transforms->contains(entity)) continue;
				auto& transform = transforms->get(entity);
				transform.BindOwner(this, entity);
				transform.MarkDirty();
			}
		}
		if (storageHash == entt::type_hash<Transform2DComponent>::value()
			|| storageHash == entt::type_hash<SpriteRendererComponent>::value()) {
			const auto* staticEntities = std::as_const(m_Registry).storage<StaticTag>();
			if (staticEntities && !staticEntities->empty()) {
				for (EntityHandle entity : entities) {
					if (m_Registry.valid(entity) && staticEntities->contains(entity)) MarkStaticRenderDataDirty();
				}
			}
		}
#endif
	}

	void Scene::NotifyParallelEcbComponentsDestroying(entt::id_type storageHash, std::span<const EntityHandle> entities)
	{
#if FUNKE_WITH_2D
		if (entities.empty()) return;
		if (storageHash == entt::type_hash<Transform2DComponent>::value()) {
			for (EntityHandle entity : entities) {
				if (m_Registry.valid(entity)) { m_TransformHierarchyDirty = true; break; }
			}
		}
		if (storageHash == entt::type_hash<Transform2DComponent>::value()
			|| storageHash == entt::type_hash<SpriteRendererComponent>::value()) {
			const auto* staticEntities = std::as_const(m_Registry).storage<StaticTag>();
			if (staticEntities && !staticEntities->empty()) {
				for (EntityHandle entity : entities) {
					if (m_Registry.valid(entity) && staticEntities->contains(entity)) MarkStaticRenderDataDirty();
				}
			}
		}
#endif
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

	EntityID Scene::AllocateRuntimeEntityID() {
		EntityID runtimeId = 0;
		do {
			runtimeId = static_cast<uint64_t>(UUID());
		} while (runtimeId == 0
			|| m_RuntimeIdToEntity.contains(runtimeId)
			|| m_SceneGuidToEntity.contains(runtimeId));

		return runtimeId;
	}

	void Scene::RegisterEntityIdentity(EntityHandle entity) {
		if (!m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return;
		}

		const EntityMetaData& metaData = m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
		if (metaData.RuntimeID != 0) {
			m_RuntimeIdToEntity[metaData.RuntimeID] = entity;
		}
		if (metaData.Origin == EntityOrigin::Scene && static_cast<uint64_t>(metaData.SceneGUID) != 0) {
			m_SceneGuidToEntity[static_cast<uint64_t>(metaData.SceneGUID)] = entity;
		}
	}

	void Scene::UnregisterEntityIdentity(EntityHandle entity) {
		if (!m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return;
		}

		const EntityMetaData& metaData = m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
		if (metaData.RuntimeID != 0) {
			auto runtimeIt = m_RuntimeIdToEntity.find(metaData.RuntimeID);
			if (runtimeIt != m_RuntimeIdToEntity.end() && runtimeIt->second == entity) {
				m_RuntimeIdToEntity.erase(runtimeIt);
			}
		}
		if (static_cast<uint64_t>(metaData.SceneGUID) != 0) {
			auto sceneIt = m_SceneGuidToEntity.find(static_cast<uint64_t>(metaData.SceneGUID));
			if (sceneIt != m_SceneGuidToEntity.end() && sceneIt->second == entity) {
				m_SceneGuidToEntity.erase(sceneIt);
			}
		}
	}

	void Scene::SetEntityMetaData(
		EntityHandle entity,
		EntityOrigin origin,
		AssetGUID prefabGuid,
		AssetGUID sceneGuid,
		EntityID runtimeId) {
		if (entity == entt::null || !m_Registry.valid(entity)) {
			return;
		}

		EntityMetaData metaData;
		const auto* existing = m_Registry.try_get<EntityMetaDataComponent>(entity);
		if (existing != nullptr) {
			metaData = existing->MetaData;
			UnregisterEntityIdentity(entity);
		}

		metaData.RuntimeID = runtimeId != 0 ? runtimeId : (metaData.RuntimeID != 0 ? metaData.RuntimeID : AllocateRuntimeEntityID());
		metaData.Origin = origin;
		metaData.PrefabGUID = origin == EntityOrigin::Prefab ? prefabGuid : AssetGUID(0);
		metaData.SceneGUID = origin == EntityOrigin::Scene
			? (static_cast<uint64_t>(sceneGuid) != 0 ? sceneGuid : AssetGUID(UUID()))
			: AssetGUID(0);

		if (existing != nullptr) {
			m_Registry.replace<EntityMetaDataComponent>(entity, EntityMetaDataComponent{ metaData });
		}
		else {
			m_Registry.emplace<EntityMetaDataComponent>(entity, EntityMetaDataComponent{ metaData });
		}

		UUID legacyId = UUID(metaData.RuntimeID);
		if (metaData.Origin == EntityOrigin::Scene && static_cast<uint64_t>(metaData.SceneGUID) != 0) {
			legacyId = metaData.SceneGUID;
		}
		m_Registry.emplace_or_replace<UUIDComponent>(entity, legacyId);

		if (metaData.Origin == EntityOrigin::Prefab && static_cast<uint64_t>(metaData.PrefabGUID) != 0) {
			m_Registry.emplace_or_replace<PrefabInstanceComponent>(entity, PrefabInstanceComponent{ metaData.PrefabGUID });
		}
		else if (m_Registry.all_of<PrefabInstanceComponent>(entity)) {
			m_Registry.remove<PrefabInstanceComponent>(entity);
		}

		RegisterEntityIdentity(entity);
		if (origin != EntityOrigin::Runtime && (m_IsDetached || !Application::GetIsPlaying())) {
			m_Dirty = true;
			++m_Revision;
		}
	}

	EntityMetaData* Scene::GetEntityMetaData(EntityHandle entity) {
		if (entity == entt::null || !m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return nullptr;
		}

		return &m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
	}

	const EntityMetaData* Scene::GetEntityMetaData(EntityHandle entity) const {
		if (entity == entt::null || !m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return nullptr;
		}

		return &m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
	}

	EntityOrigin Scene::GetEntityOrigin(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->Origin : EntityOrigin::Runtime;
	}

	EntityID Scene::GetRuntimeID(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->RuntimeID : 0;
	}

	AssetGUID Scene::GetSceneEntityGUID(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->SceneGUID : AssetGUID(0);
	}

	AssetGUID Scene::GetPrefabGUID(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->PrefabGUID : AssetGUID(0);
	}

	bool Scene::TryResolveRuntimeID(EntityID runtimeId, EntityHandle& outHandle) const {
		outHandle = entt::null;
		if (runtimeId == 0) {
			return false;
		}

		const auto it = m_RuntimeIdToEntity.find(runtimeId);
		if (it == m_RuntimeIdToEntity.end() || !IsValid(it->second)) {
			return false;
		}

		outHandle = it->second;
		return true;
	}

	uint64_t Scene::GetEntityPersistentID(EntityHandle entity) const {
		if (entity == entt::null || !m_Registry.valid(entity) || !m_Registry.all_of<UUIDComponent>(entity)) {
			return 0;
		}
		return static_cast<uint64_t>(m_Registry.get<UUIDComponent>(entity).Id);
	}

	bool Scene::SetEntityPersistentID(
		EntityHandle entity,
		uint64_t persistentId,
		EntityHandle expectedPreviousOwner) {
		if (entity == entt::null || persistentId == 0 || !m_Registry.valid(entity)
			|| !m_Registry.all_of<EntityMetaDataComponent, UUIDComponent>(entity)) {
			return false;
		}
		const auto conflicts = [entity, expectedPreviousOwner, persistentId](const auto& identities) {
			const auto it = identities.find(persistentId);
			return it != identities.end() && it->second != entity && it->second != expectedPreviousOwner;
		};
		if (conflicts(m_RuntimeIdToEntity) || conflicts(m_SceneGuidToEntity)) {
			return false;
		}

		EntityMetaData& metaData = m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
		if (metaData.Origin == EntityOrigin::Scene && metaData.RuntimeID == persistentId) return false;
		auto& identities = metaData.Origin == EntityOrigin::Scene
			? m_SceneGuidToEntity
			: m_RuntimeIdToEntity;
		const uint64_t previousId = metaData.Origin == EntityOrigin::Scene
			? static_cast<uint64_t>(metaData.SceneGUID)
			: metaData.RuntimeID;
		if (previousId == persistentId) {
			identities[persistentId] = entity;
			m_Registry.get<UUIDComponent>(entity).Id = UUID(persistentId);
			return true;
		}

		auto target = identities.find(persistentId);
		if (target == identities.end()) {
			target = identities.emplace(persistentId, entity).first;
		}
		else {
			target->second = entity;
		}
		if (previousId != 0) {
			const auto previous = identities.find(previousId);
			if (previous != identities.end() && previous->second == entity) identities.erase(previous);
		}
		if (metaData.Origin == EntityOrigin::Scene) metaData.SceneGUID = AssetGUID(persistentId);
		else metaData.RuntimeID = persistentId;
		m_Registry.get<UUIDComponent>(entity).Id = UUID(persistentId);
		return true;
	}

	void Scene::PushEntityRefRemap() { ++m_EntityRefRemapDepth; }

	void Scene::PopEntityRefRemap() {
		if (m_EntityRefRemapDepth > 0 && --m_EntityRefRemapDepth == 0) {
			m_EntityRefRemap.clear();
		}
	}

	void Scene::RegisterEntityRefRemap(uint64_t oldId, uint64_t newId) {
		if (m_EntityRefRemapDepth == 0 || oldId == 0 || newId == 0 || oldId == newId) {
			return;
		}
		m_EntityRefRemap[oldId] = newId;
	}

	void Scene::RetargetEntityRefRemap(uint64_t fromId, uint64_t toId) {
		if (m_EntityRefRemapDepth == 0 || fromId == 0 || toId == 0) {
			return;
		}
		for (auto& [oldId, newId] : m_EntityRefRemap) {
			if (newId == fromId) newId = toId;
		}
	}

	uint64_t Scene::TranslateEntityRef(uint64_t id) const {
		if (m_EntityRefRemapDepth == 0 || id == 0) {
			return id;
		}
		const auto it = m_EntityRefRemap.find(id);
		return it != m_EntityRefRemap.end() ? it->second : id;
	}

	bool Scene::TryResolveEntityRef(uint64_t entityId, EntityHandle& outHandle) const {
		outHandle = entt::null;
		if (entityId == 0) {
			return false;
		}

		// During a clone/paste batch, retarget a ref that pointed into the duplicated subtree
		// to the corresponding clone; external ids are not in the map and pass through unchanged.
		entityId = TranslateEntityRef(entityId);

		if (TryResolveRuntimeID(entityId, outHandle)) {
			return true;
		}

		return TryResolveSceneGUID(AssetGUID(entityId), outHandle);
	}

	void Scene::DeferEntityRefFixup(std::function<void()> fixup) {
		if (fixup) {
			m_PendingEntityRefFixups.emplace_back(std::move(fixup));
		}
	}

	void Scene::RunPendingEntityRefFixups() {
		// Swap-and-drain in a loop: fixups can enqueue more fixups (forward refs resolved incrementally).
		while (!m_PendingEntityRefFixups.empty()) {
			std::vector<std::function<void()>> batch;
			batch.swap(m_PendingEntityRefFixups);
			for (auto& fn : batch) {
				if (fn) fn();
			}
		}
	}

	void Scene::RunPendingEntityRefFixupsFrom(std::size_t startIndex) {
		// Run only [startIndex, end). Fixups always append (DeferEntityRefFixup -> emplace_back), so any
		// new ones land past startIndex and get drained on a later loop pass; entries before startIndex are
		// left untouched for the outer drain.
		while (m_PendingEntityRefFixups.size() > startIndex) {
			std::vector<std::function<void()>> batch;
			batch.reserve(m_PendingEntityRefFixups.size() - startIndex);
			for (std::size_t i = startIndex; i < m_PendingEntityRefFixups.size(); ++i) {
				batch.push_back(std::move(m_PendingEntityRefFixups[i]));
			}
			m_PendingEntityRefFixups.erase(
				m_PendingEntityRefFixups.begin() + static_cast<std::ptrdiff_t>(startIndex),
				m_PendingEntityRefFixups.end());
			for (auto& fn : batch) {
				if (fn) fn();
			}
		}
	}

	void Scene::DiscardPendingEntityRefFixupsFrom(std::size_t startIndex) {
		if (startIndex < m_PendingEntityRefFixups.size()) {
			m_PendingEntityRefFixups.resize(startIndex);
		}
	}

	bool Scene::TryResolveSceneGUID(AssetGUID sceneGuid, EntityHandle& outHandle) const {
		outHandle = entt::null;
		const uint64_t guidValue = static_cast<uint64_t>(sceneGuid);
		if (guidValue == 0) {
			return false;
		}

		const auto it = m_SceneGuidToEntity.find(guidValue);
		if (it == m_SceneGuidToEntity.end() || !IsValid(it->second)) {
			return false;
		}

		outHandle = it->second;
		return true;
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

	Entity Scene::CloneEntity(Entity source) {
		if (!source.IsValid()) return Entity::Null;
		const std::string cloneName = source.GetName() + " (Clone)";
		const EntityHandle cloneHandle = SceneSerializer::CloneRuntimeEntity(*this, source);
		if (cloneHandle == entt::null || !IsValid(cloneHandle)) return Entity::Null;
		Entity clone(cloneHandle, *this);

		if (Application* app = Application::GetInstance(); app && app->GetSceneManager()) {
			const auto& componentRegistry = SceneManager::GetComponentRegistry();
			componentRegistry.ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& info) {
				if (info.category != ComponentCategory::Component || !info.has || !info.copyTo) return;
				if (info.has(source) && !info.has(clone)) info.copyTo(source, clone);
			});
		}

		if (source.HasComponent<ScriptComponent>() && HasComponent<ScriptComponent>(cloneHandle)) {
			const auto& sourceScripts = source.GetComponent<ScriptComponent>();
			auto& cloneScripts = GetComponent<ScriptComponent>(cloneHandle);
			for (const auto& [key, value] : sourceScripts.PendingFieldValues) {
				cloneScripts.PendingFieldValues.try_emplace(key, value);
			}
			for (const auto& [key, value] : sourceScripts.PendingDynamicComponentValues) {
				cloneScripts.PendingDynamicComponentValues.try_emplace(key, value);
			}
		}
		if (clone.HasComponent<NameComponent>()) clone.GetComponent<NameComponent>().Name = cloneName;
		else clone.AddComponent<NameComponent>(cloneName);
		if (Application::GetIsPlaying()) PlayOnAwakeSubtree(cloneHandle);
		return clone;
	}

	namespace {
		void PlayOnAwakeRecursive(entt::registry& registry, EntityHandle entity, int depth) {
			// Cap depth so a malformed (cyclic) hierarchy can't infinite-recurse.
			constexpr int kMaxDepth = 1024;
			if (depth > kMaxDepth || !registry.valid(entity)) return;

			// Disabled entities don't awaken — mirrors the scene-start passes' exclude<DisabledTag>.
			if (!registry.any_of<DisabledTag>(entity)) {
#if FUNKE_WITH_2D
				if (auto* particles = registry.try_get<ParticleSystem2DComponent>(entity)) particles->PlayOnAwakeIfEnabled();
#endif
#if FUNKE_WITH_3D
				if (auto* particles = registry.try_get<ParticleSystem3DComponent>(entity)) particles->PlayOnAwakeIfEnabled();
#endif
				if (auto* audio = registry.try_get<AudioSourceComponent>(entity)) audio->PlayOnAwakeIfEnabled();
			}

			if (auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
				for (EntityHandle child : hierarchy->Children) {
					PlayOnAwakeRecursive(registry, child, depth + 1);
				}
			}
		}
	}

	void Scene::PlayOnAwakeSubtree(EntityHandle root) {
		PlayOnAwakeRecursive(m_Registry, root, 0);
	}

	void Scene::ClearEntities() {
        LoadingScope releaseTiming("Scene.EntitiesRelease", -1, m_EntityCount);
		ComponentAccess::BeforeMutation(m_Registry);
		FUNKE_PROFILE_SCOPE("Scene.Teardown");
		// Gate m_TearingDown so Camera2D destroy hooks don't re-enter RefreshMainCameraSelection mid-iteration.
		m_MainCameraEntity = entt::null;
		const bool wasTearingDown = std::exchange(m_TearingDown, true);
		std::vector<EntityHandle> indexedParents;
		try {
			auto view = m_Registry.view<entt::entity>();
			std::vector<EntityHandle> entities;
			entities.reserve(view.size());

			for (EntityHandle entity : view) {
				entities.push_back(entity);
			}
			// Registry order can visit children first; every snapshotted parent is already doomed.
			for (EntityHandle entity : entities) {
				const auto* hierarchy = m_Registry.try_get<HierarchyComponent>(entity);
				if (hierarchy && !hierarchy->Children.empty() && m_DestructionChildren.try_emplace(entity).second) {
					indexedParents.push_back(entity);
				}
			}

			for (EntityHandle entity : entities) {
				if (m_Registry.valid(entity)) {
					DestroyEntityInternal(entity, false);
				}
			}
			if (Application* app = Application::GetInstance(); app && app->GetSceneManager()) {
				SceneManager::GetComponentRegistry().ScrubRegistry(m_Registry);
			}
		}
		catch (...) {
			for (EntityHandle entity : indexedParents) m_DestructionChildren.erase(entity);
			m_TearingDown = wasTearingDown;
			throw;
		}

		for (EntityHandle entity : indexedParents) m_DestructionChildren.erase(entity);
		m_TearingDown = wasTearingDown;
		m_TransformHierarchyDirty = true;
		m_TransformDirtyAll = true;
		m_DirtyTransformEntities.clear();
		m_DirtyTransformEntityMarks.clear();
		m_PendingDestroys.Clear();
		// Fixups hold raw pointers into component storage that was just destroyed.
		m_PendingEntityRefFixups.clear();
		MarkStaticRenderDataDirty();
#if FUNKE_WITH_2D
		Renderer2D::ClearSceneCache(this);
#endif
	}

	bool Scene::BeginContentReplacement(bool& restartLifecycle) {
		const bool restoreSuspendedLoadedState = m_IsLoaded && m_LifecycleSuspended;
		restartLifecycle = false;
		if (m_IsLoaded && !m_LifecycleSuspended) {
			FNK_CORE_ERROR_TAG("Scene", "Active loaded content requires an owner-level staged swap");
			return false;
		}
		if (restoreSuspendedLoadedState) {
			m_IsLoaded = false;
		}

		try {
			++m_ContentGeneration;
			ClearEntities();
			ClearSceneSystems();
		}
		catch (...) {
			if (restoreSuspendedLoadedState) m_IsLoaded = true;
			throw;
		}
		if (restoreSuspendedLoadedState) m_IsLoaded = true;
		return true;
	}

	void Scene::EndContentReplacement(bool restartLifecycle) {
		if (!restartLifecycle) return;

		size_t awakenedSystemCount = 0;
		try {
			AwakeSystems(&awakenedSystemCount);
			StartSystems();
			m_IsLoaded = true;
			m_LifecycleSuspended = false;
		}
		catch (...) {
			try {
				DestroyScene(awakenedSystemCount);
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Scene", "System rollback failed after content replacement");
			}
			throw;
		}
	}

	void Scene::MarkDirty() {
		// Detached scenes (the prefab-edit and prefab-inspector views) are NOT part of the
		// play-mode snapshot/restore cycle, so they must still flag dirty during play — that
		// is how their auto-save (RunPrefabAutoSaveTick / PrefabInspector) knows to write the
		// .prefab. Regular managed scenes skip dirtying in play so transient play-time entity
		// state is never saved back to disk.
		if (m_IsDetached || !Application::GetIsPlaying()) { m_Dirty = true; ++m_Revision; }
		m_UIDirty = true;
		MarkStaticRenderDataDirty();
	}

	bool Scene::HasSceneSystem(const std::string& className) const
	{
		return std::find(m_SceneSystemClassNames.begin(), m_SceneSystemClassNames.end(), className) != m_SceneSystemClassNames.end();
	}

	bool Scene::AddSceneSystem(const std::string& className)
	{
		if (className.empty() || HasSceneSystem(className)) {
			return false;
		}

		auto managedSystem = std::make_unique<ManagedSceneSystem>(className);
		SceneSystem* system = managedSystem.get();
		m_SceneSystemClassNames.push_back(className);
		m_Systems.push_back(std::move(managedSystem));

		if (m_IsLoaded && !m_LifecycleSuspended
			&& (!Application::IsEditor() || Application::GetIsPlaying())) {
			SceneExecutionScope executionScope(*this);
			system->Awake(*this);
			system->Start(*this);
			if (auto* gameSystem = dynamic_cast<ManagedSceneSystem*>(system);
				gameSystem && gameSystem->HasEnteredLifecycle()
				&& std::find(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), system) == m_AwakenedSystems.end()) {
				m_AwakenedSystems.push_back(system);
			}
		}

		MarkDirty();
		return true;
	}

	bool Scene::RemoveSceneSystem(size_t index)
	{
		if (index >= m_SceneSystemClassNames.size()) {
			return false;
		}

		const std::string className = m_SceneSystemClassNames[index];
		for (auto it = m_Systems.begin(); it != m_Systems.end(); ++it) {
			if (auto* managedSystem = dynamic_cast<ManagedSceneSystem*>(it->get());
				managedSystem && ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				if (m_IsLoaded && !m_LifecycleSuspended) {
					SceneExecutionScope executionScope(*this);
					managedSystem->OnDisable(*this);
					managedSystem->OnDestroy(*this);
				}
				m_AwakenedSystems.erase(std::remove(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), managedSystem), m_AwakenedSystems.end());
				m_Systems.erase(it);
				break;
			}
		}

		m_SceneSystemClassNames.erase(m_SceneSystemClassNames.begin() + static_cast<std::ptrdiff_t>(index));
		m_SceneSystemFieldOverrides.erase(className);
		MarkDirty();
		return true;
	}

	bool Scene::MoveSceneSystem(size_t fromIndex, size_t toIndex)
	{
		if (fromIndex >= m_SceneSystemClassNames.size() || toIndex >= m_SceneSystemClassNames.size() || fromIndex == toIndex) {
			return false;
		}

		// Reorder the names list.
		const std::string movedClassName = m_SceneSystemClassNames[fromIndex];
		m_SceneSystemClassNames.erase(m_SceneSystemClassNames.begin() + static_cast<std::ptrdiff_t>(fromIndex));
		m_SceneSystemClassNames.insert(m_SceneSystemClassNames.begin() + static_cast<std::ptrdiff_t>(toIndex), movedClassName);

		// Reorder managed systems to match new name order WITHOUT firing OnDisable/OnDestroy — drag-reorder must not trigger lifecycle callbacks.
		std::vector<std::unique_ptr<SceneSystem>> managedExtracted;
		std::vector<size_t> managedSlots;
		managedExtracted.reserve(m_SceneSystemClassNames.size());
		managedSlots.reserve(m_SceneSystemClassNames.size());

		for (size_t i = 0; i < m_Systems.size(); ++i) {
			if (IsManagedSceneSystem(m_Systems[i])) {
				managedExtracted.push_back(std::move(m_Systems[i]));
				managedSlots.push_back(i);
			}
		}

		std::vector<std::unique_ptr<SceneSystem>> managedReordered;
		managedReordered.reserve(m_SceneSystemClassNames.size());
		for (const std::string& className : m_SceneSystemClassNames) {
			bool placed = false;
			for (auto it = managedExtracted.begin(); it != managedExtracted.end(); ++it) {
				if (!*it) continue;
				auto* mg = static_cast<ManagedSceneSystem*>(it->get());
				if (mg->GetClassName() == className) {
					managedReordered.push_back(std::move(*it));
					placed = true;
					break;
				}
			}
			if (!placed) {
				managedReordered.push_back(std::make_unique<ManagedSceneSystem>(className));
			}
		}

		for (size_t i = 0; i < managedSlots.size() && i < managedReordered.size(); ++i) {
			m_Systems[managedSlots[i]] = std::move(managedReordered[i]);
		}
		for (size_t i = managedSlots.size(); i < managedReordered.size(); ++i) {
			m_Systems.push_back(std::move(managedReordered[i]));
		}

		// Purge m_AwakenedSystems raw pointers that match leftover managedExtracted entries before they dangle.
		std::erase_if(m_AwakenedSystems, [&](SceneSystem* awakened) {
			for (const auto& leftover : managedExtracted) {
				if (leftover && leftover.get() == awakened) {
					return true;
				}
			}
			return false;
		});

		MarkDirty();
		return true;
	}

	void Scene::ClearSceneSystems()
	{
		for (auto it = m_Systems.begin(); it != m_Systems.end(); ) {
			if (IsManagedSceneSystem(*it)) {
				SceneSystem* system = it->get();
				if (m_IsLoaded && !m_LifecycleSuspended) {
					SceneExecutionScope executionScope(*this);
					system->OnDisable(*this);
					system->OnDestroy(*this);
				}
				m_AwakenedSystems.erase(std::remove(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), system), m_AwakenedSystems.end());
				it = m_Systems.erase(it);
			}
			else {
				++it;
			}
		}
		m_SceneSystemClassNames.clear();
		m_SceneSystemFieldOverrides.clear();
	}

	uint32_t Scene::GetSceneSystemHandle(const std::string& className) const
	{
		for (const auto& sysPtr : m_Systems) {
			const auto* managedSystem = dynamic_cast<const ManagedSceneSystem*>(sysPtr.get());
			if (managedSystem && ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				return managedSystem->GetHandle();
			}
		}
		return 0;
	}

	void Scene::SetSceneSystemFieldValue(const std::string& className, const std::string& fieldName, const std::string& value)
	{
		m_SceneSystemFieldOverrides[className][fieldName] = value;
	}

	const std::unordered_map<std::string, std::string>* Scene::GetSceneSystemFieldValues(const std::string& className) const
	{
		auto it = m_SceneSystemFieldOverrides.find(className);
		if (it == m_SceneSystemFieldOverrides.end()) return nullptr;
		return &it->second;
	}

	void Scene::ClearSceneSystemFieldOverrides(const std::string& className)
	{
		m_SceneSystemFieldOverrides.erase(className);
	}

	bool Scene::IsSceneSystemEnabled(const std::string& className) const
	{
		if (className.empty()) {
			return false;
		}

		for (const auto& system : m_Systems) {
			const auto* managedSystem = dynamic_cast<const ManagedSceneSystem*>(system.get());
			if (managedSystem && ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				return managedSystem->IsEnabled();
			}
		}

		return false;
	}

	bool Scene::SetSceneSystemEnabled(const std::string& className, bool enabled)
	{
		if (className.empty()) {
			return false;
		}

		for (auto& system : m_Systems) {
			auto* managedSystem = dynamic_cast<ManagedSceneSystem*>(system.get());
			if (!managedSystem || !ScriptEngine::ManagedTypeNamesMatch(managedSystem->GetClassName(), className)) {
				continue;
			}

			if (managedSystem->IsEnabled() == enabled) {
				return true;
			}

			managedSystem->SetEnabled(enabled, *this);
			SceneSystem* systemBase = managedSystem;
			if (enabled && managedSystem->HasEnteredLifecycle()
				&& std::find(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), systemBase) == m_AwakenedSystems.end()) {
				m_AwakenedSystems.push_back(systemBase);
			}

			MarkDirty();
			return true;
		}

		return false;
	}

	void Scene::ResetManagedSceneSystemsForReload()
	{
		SceneExecutionScope executionScope(*this);
		for (const auto& system : m_Systems) {
			if (system && IsManagedSceneSystem(system)) system->OnDestroy(*this);
		}
	}

	void Scene::StartManagedSceneSystemsForPlayMode()
	{
		if (m_LifecycleSuspended) return;
		SceneExecutionScope executionScope(*this);
		for (const auto& systemPointer : m_Systems) {
			if (!systemPointer || !systemPointer->IsEnabled() || !IsManagedSceneSystem(systemPointer)) {
				continue;
			}

			if (!m_IsLoaded || m_LifecycleSuspended) break;
			SceneSystem* system = systemPointer.get();
			system->Awake(*this);
			if (!m_IsLoaded || m_LifecycleSuspended) break;
			system->Start(*this);
			if (std::find(m_AwakenedSystems.begin(), m_AwakenedSystems.end(), system) == m_AwakenedSystems.end()) {
				m_AwakenedSystems.push_back(system);
			}
		}
	}

	Camera2DComponent* Scene::GetMainCamera() {
#if FUNKE_WITH_2D
		const auto isUsableCamera = [this](EntityHandle entity) {
			return entity != entt::null
				&& m_Registry.valid(entity)
				&& m_Registry.all_of<Camera2DComponent, Transform2DComponent>(entity)
				&& !m_Registry.all_of<DisabledTag>(entity);
		};

		if (isUsableCamera(m_MainCameraEntity)) {
			return &m_Registry.get<Camera2DComponent>(m_MainCameraEntity);
		}

		auto view = m_Registry.view<Camera2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
		for (EntityHandle entity : view) {
			m_MainCameraEntity = entity;
			return &view.get<Camera2DComponent>(entity);
		}

		m_MainCameraEntity = entt::null;
		return nullptr;
#else
		return nullptr;
#endif
	}

	const Camera2DComponent* Scene::GetMainCamera() const {
#if FUNKE_WITH_2D
		// m_MainCameraEntity is `mutable` so this const overload can do
		// the same lazy-cache update without const_casting the registry.
		const auto isUsableCamera = [this](EntityHandle entity) {
			return entity != entt::null
				&& m_Registry.valid(entity)
				&& m_Registry.all_of<Camera2DComponent, Transform2DComponent>(entity)
				&& !m_Registry.all_of<DisabledTag>(entity);
		};

		if (isUsableCamera(m_MainCameraEntity)) {
			return &m_Registry.get<Camera2DComponent>(m_MainCameraEntity);
		}

		auto view = m_Registry.view<Camera2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
		for (EntityHandle entity : view) {
			m_MainCameraEntity = entity;
			return &view.get<Camera2DComponent>(entity);
		}

		m_MainCameraEntity = entt::null;
		return nullptr;
#else
		return nullptr;
#endif
	}

	EntityHandle Scene::GetMainCameraEntity() {
		// Side effect: refreshes m_MainCameraEntity if cached camera is stale.
		(void)GetMainCamera();
		return m_MainCameraEntity;
	}

	bool Scene::SetMainCamera(EntityHandle entity) {
#if !FUNKE_WITH_2D
		return false;
#endif
		if (entity == entt::null
			|| !m_Registry.valid(entity)
#if FUNKE_WITH_2D
			|| !m_Registry.all_of<Camera2DComponent, Transform2DComponent>(entity)
#endif
			|| m_Registry.all_of<DisabledTag>(entity)) {
			return false;
		}

		m_MainCameraEntity = entity;
		return true;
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

	void Scene::RunLifecycleSystems(const std::function<void(SceneSystem&)>& func, size_t* enteredSystemCount) {
		for (const auto& systemPointer : m_Systems) {
			SceneSystem& system = *systemPointer;
			if (!system.IsEnabled()) {
				continue;
			}

			if (enteredSystemCount) {
				++(*enteredSystemCount);
			}

			LoadingScope callbackTiming("Scene.LifecycleCallback");
			func(system);
		}
	}

	void Scene::AwakeSystems(size_t* enteredSystemCount) {
		SceneExecutionScope executionScope(*this);
		m_AwakenedSystems.clear();
		m_AwakenedSystems.reserve(m_Systems.size());
		for (const auto& systemPointer : m_Systems) {
			SceneSystem& system = *systemPointer;
			if (!system.IsEnabled()) {
				continue;
			}

			m_AwakenedSystems.push_back(&system);
			if (enteredSystemCount) {
				++(*enteredSystemCount);
			}
			LoadingScope callbackTiming("Scene.AwakeCallback");
			system.Awake(*this);
		}
	}

	void Scene::StartSystems(size_t* enteredSystemCount) {
		SceneExecutionScope executionScope(*this);
		RunLifecycleSystems([this](SceneSystem& s) { s.Start(*this); }, enteredSystemCount);
	}

	void Scene::InitializeRuntimeComponentState() {
#if FUNKE_WITH_2D
		for (EntityHandle entity : m_Registry.view<Camera2DComponent>()) {
			OnCamera2DComponentConstruct(m_Registry, entity);
		}
		for (EntityHandle entity : m_Registry.view<ParticleSystem2DComponent>()) {
			OnParticleSystem2DComponentConstruct(m_Registry, entity);
		}
#endif
		SceneExtensions::NotifyRuntimeStateInitialized(*this);
	}

	void Scene::UpdateSystems() {
		SceneExecutionScope executionScope(*this);
		// Drain delayed destroys BEFORE system updates so elapsed entities are gone when views are iterated.
		m_PendingDestroys.Advance(Time::GetDeltaTime());
		EntityHandle due;
		while (m_PendingDestroys.PopDue(due)) DestroyEntityInternal(due, true);

		ForeachEnabledSystem("Update", [this](SceneSystem& s) { s.Update(*this); });
	}

	void Scene::FixedUpdateSystems() {
		ForeachEnabledSystem("FixedUpdate", [this](SceneSystem& s) { s.FixedUpdate(*this); });
	}

	void Scene::OnPreRenderSystems() {
		ForeachEnabledSystem("OnPreRender", [this](SceneSystem& s) { s.OnPreRender(*this); });
	}

	void Scene::ForeachEnabledSystem(std::string_view phase, const std::function<void(SceneSystem&)>& func) {
		SceneExecutionScope executionScope(*this);
		for (size_t i = 0; i < m_Systems.size(); ++i) {
			if (!m_IsLoaded || m_LifecycleSuspended) break;
			SceneSystem& system = *m_Systems[i];
			if (!system.IsEnabled()) {
				continue;
			}

			try {
				func(system);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("Scene", "{} failed in '{}': {}", typeid(system).name(), phase, e.what());
				throw;
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Scene", "{} failed in '{}' with an unknown exception", typeid(system).name(), phase);
				throw;
			}
		}
	}

	void Scene::DestroyScene() {
		DestroyScene(std::numeric_limits<size_t>::max());
	}

	void Scene::DestroyScene(size_t awakenedSystemCount) {
		ComponentAccess::BeforeMutation(m_Registry);
		SceneExecutionScope executionScope(*this);
		std::vector<SceneSystem*> systemsToDestroy;
		systemsToDestroy.reserve(m_Systems.size());
		const bool fullTeardown = awakenedSystemCount == std::numeric_limits<size_t>::max();

		std::unordered_set<SceneSystem*> alreadyQueued;
		alreadyQueued.reserve(m_AwakenedSystems.size());

		if (!m_AwakenedSystems.empty()) {
			const size_t count = fullTeardown
				? m_AwakenedSystems.size()
				: std::min(awakenedSystemCount, m_AwakenedSystems.size());
			for (size_t i = 0; i < count; ++i) {
				SceneSystem* sys = m_AwakenedSystems[i];
				systemsToDestroy.push_back(sys);
				alreadyQueued.insert(sys);
			}
		}

		if (fullTeardown) {
			// Normal unload also destroys systems added after Awake.
			for (const auto& systemPointer : m_Systems) {
				SceneSystem* system = systemPointer.get();
				if (alreadyQueued.contains(system)) {
					continue;
				}
				const auto* managedSystem = dynamic_cast<const ManagedSceneSystem*>(system);
				if (!system->IsEnabled() && (!managedSystem || managedSystem->GetHandle() == 0)) {
					continue;
				}

				systemsToDestroy.push_back(system);
			}
		}

		std::exception_ptr firstFailure;
		for (auto it = systemsToDestroy.rbegin(); it != systemsToDestroy.rend(); ++it) {
			try {
				LoadingScope callbackTiming("Scene.DestroyCallback");
				(*it)->OnDestroy(*this);
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("Scene", "System error during destroy: {}", e.what());
				if (!firstFailure) {
					firstFailure = std::current_exception();
				}
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Scene", "Unknown system error during destroy");
				if (!firstFailure) {
					firstFailure = std::current_exception();
				}
			}
		}

		m_AwakenedSystems.clear();

		if (firstFailure) {
			std::rethrow_exception(firstFailure);
		}
	}

	std::unique_ptr<Scene> Scene::CreateDetachedScene(const std::string& name) {
		auto scene = std::unique_ptr<Scene>(new Scene(name, nullptr, false));
		scene->m_IsDetached = true;
		scene->m_SuppressEntityDestructionCallbacks = true;
		return scene;
	}

	Scene::Scene(const std::string& name, const SceneDefinition* definition, bool IsPersistent)
		: m_Name(name)
		, m_Definition(definition)
		, m_Persistent(IsPersistent)
		, m_IsLoaded(false) {

#if FUNKE_WITH_2D
		m_Registry.on_construct<Transform2DComponent>().connect<&Scene::OnTransform2DComponentConstruct>(this);
		m_Registry.on_destroy<Transform2DComponent>().connect<&Scene::OnTransform2DComponentDestroy>(this);
		m_Registry.on_construct<SpriteRendererComponent>().connect<&Scene::OnSpriteRendererComponentConstruct>(this);
		m_Registry.on_destroy<SpriteRendererComponent>().connect<&Scene::OnSpriteRendererComponentDestroy>(this);
		m_Registry.on_construct<Camera2DComponent>().connect<&Scene::OnCamera2DComponentConstruct>(this);
		m_Registry.on_construct<ParticleSystem2DComponent>().connect<&Scene::OnParticleSystem2DComponentConstruct>(this);
		m_Registry.on_destroy<Camera2DComponent>().connect<&Scene::OnCamera2DComponentDestruct>(this);
		m_Registry.on_destroy<ParticleSystem2DComponent>().connect<&Scene::OnParticleSystem2DComponentDestruct>(this);
#endif
		m_Registry.on_construct<DisabledTag>().connect<&Scene::OnDisabledTagConstruct>(this);
		m_Registry.on_construct<StaticTag>().connect<&Scene::OnStaticTagConstruct>(this);

		m_Registry.on_destroy<AudioSourceComponent>().connect<&Scene::OnAudioSourceComponentDestroy>(this);
		m_Registry.on_destroy<ScriptComponent>().connect<&Scene::OnScriptComponentDestroy>(this);
		m_Registry.on_destroy<DisabledTag>().connect<&Scene::OnDisabledTagDestroy>(this);
		m_Registry.on_destroy<StaticTag>().connect<&Scene::OnStaticTagDestroy>(this);

		SceneExtensions::NotifySceneCreated(*this);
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

	void Scene::MarkTransformDirty(EntityHandle entity)
	{
		m_TransformHierarchyDirty = true;

		if (entity == entt::null || !m_Registry.valid(entity)) {
			// No specific entity (e.g. a raw component pointer handed to C#): the
			// propagation pass must reprocess every root, including in flat scenes.
			m_TransformDirtyAll = true;
			return;
		}

		const size_t index = static_cast<size_t>(entt::to_entity(entity));
		if (index >= m_DirtyTransformEntityMarks.size()) {
			m_DirtyTransformEntityMarks.resize(index + 1, entt::null);
		}
		if (m_DirtyTransformEntityMarks[index] != entity) {
			m_DirtyTransformEntities.push_back(entity);
			m_DirtyTransformEntityMarks[index] = entity;
		}

		if (m_Registry.all_of<StaticTag>(entity)) {
			MarkStaticRenderDataDirty();
		}
	}

	std::vector<EntityHandle> Scene::ConsumeDirtyTransformEntities()
	{
		m_TransformHierarchyDirty = false;
		m_TransformDirtyAll = false;
		for (EntityHandle entity : m_DirtyTransformEntities) {
			m_DirtyTransformEntityMarks[static_cast<size_t>(entt::to_entity(entity))] = entt::null;
		}

		std::vector<EntityHandle> dirty;
		dirty.swap(m_DirtyTransformEntities);
		return dirty;
	}

	void Scene::MarkStaticRenderDataDirty()
	{
		++m_StaticRenderDataVersion;
		if (m_StaticRenderDataVersion == 0) {
			m_StaticRenderDataVersion = 1;
		}
	}

	// Dynamic sprites aren't in the static grid; bumping for them would rebuild it on every spawn/despawn.
	// Their draw-index lookup simply misses and falls back to group order until the next real rebuild.
	void Scene::MarkStaticRenderDataDirtyIfStatic(const entt::registry& registry, EntityHandle entity)
	{
		if (registry.valid(entity) && registry.all_of<StaticTag>(entity)) {
			MarkStaticRenderDataDirty();
		}
	}

	void Scene::MarkHierarchyStructureDirty()
	{
		++m_HierarchyVersion;
		if (m_HierarchyVersion == 0) {
			m_HierarchyVersion = 1;
		}
	}

#if FUNKE_WITH_2D
	namespace {
		// Lets a 2D component adopt a missing Transform2D, except on a 3D or UI entity: that transform would sit
		// next to the entity's own, so the component stays inert instead (the editor refuses the mix up front).
		bool EnsureTransform2D(entt::registry& registry, EntityHandle entity, const char* component) {
			if (registry.all_of<Transform2DComponent>(entity)) return true;
			const char* otherTransform = nullptr;
#if FUNKE_WITH_3D
			if (registry.all_of<Transform3DComponent>(entity)) otherTransform = "Transform3D";
#endif
			if (!otherTransform && registry.all_of<RectTransform2DComponent>(entity)) otherTransform = "RectTransform2D";
			if (otherTransform) {
				FNK_CORE_WARN_TAG("Scene", "{} on entity {} needs a Transform2D, but the entity uses {}; the component stays inactive.",
					component, static_cast<uint32_t>(entity), otherTransform);
				return false;
			}
			FNK_CORE_WARN_TAG("Scene", "Adding missing Transform2DComponent before creating {} for entity {}",
				component, static_cast<uint32_t>(entity));
			registry.emplace<Transform2DComponent>(entity);
			return true;
		}
	}
#endif

#if FUNKE_WITH_2D
	void Scene::OnTransform2DComponentConstruct(entt::registry& registry, EntityHandle entity)
	{
		if (m_SuppressConstructHooks) {
			m_DeferredConstructHooks.push_back({ &Scene::OnTransform2DComponentConstruct, entity });
			return;
		}
		auto* transform = registry.try_get<Transform2DComponent>(entity);
		if (transform == nullptr) return;
		transform->BindOwner(this, entity);
		transform->MarkDirty();
		MarkStaticRenderDataDirtyIfStatic(registry, entity);
	}

	void Scene::OnTransform2DComponentDestroy(entt::registry& registry, EntityHandle entity)
	{
		m_TransformHierarchyDirty = true;
		MarkStaticRenderDataDirtyIfStatic(registry, entity);
	}

	void Scene::OnSpriteRendererComponentConstruct(entt::registry& registry, EntityHandle entity)
	{
		if (m_SuppressConstructHooks) {
			m_DeferredConstructHooks.push_back({ &Scene::OnSpriteRendererComponentConstruct, entity });
			return;
		}
		MarkStaticRenderDataDirtyIfStatic(registry, entity);
	}

	void Scene::OnSpriteRendererComponentDestroy(entt::registry& registry, EntityHandle entity)
	{
		MarkStaticRenderDataDirtyIfStatic(registry, entity);
	}

#endif

	void Scene::OnAudioSourceComponentDestroy(entt::registry& registry, EntityHandle entity)
	{
		if (m_IsDetached) return;
		registry.get<AudioSourceComponent>(entity).Destroy();
	}

	void Scene::OnScriptComponentDestroy(entt::registry& registry, EntityHandle entity)
	{
		if (m_IsDetached || m_LifecycleSuspended || m_SuppressEntityDestructionCallbacks) return;
		(void)registry;
		ScriptSystem::RemoveAllScripts(Entity(entity, *this));
	}

#if FUNKE_WITH_2D
	void Scene::OnCamera2DComponentConstruct(entt::registry& registry, EntityHandle entity)
	{
		if (m_IsDetached || m_LifecycleSuspended) return;

		if (!EnsureTransform2D(registry, entity, "Camera2D")) return;

		Camera2DComponent& camera2D = GetComponent<Camera2DComponent>(entity);
		camera2D.Initialize(*this, entity);
		camera2D.UpdateViewport();

		if (!registry.all_of<DisabledTag>(entity)
			&& (m_MainCameraEntity == entt::null
				|| !registry.valid(m_MainCameraEntity)
				|| registry.all_of<DisabledTag>(m_MainCameraEntity))) {
			RefreshMainCameraSelection(registry, entity);
		}
	}

	void Scene::OnCamera2DComponentDestruct(entt::registry& registry, EntityHandle entity)
	{
		Camera2DComponent& camera2D = GetComponent<Camera2DComponent>(entity);
		camera2D.Destroy();

		// Skip during ClearEntities: every camera is doomed anyway; cache cleared up front.
		if (m_TearingDown) {
			return;
		}

		if (m_MainCameraEntity == entity) {
			RefreshMainCameraSelection(registry, entt::null, entity);
		}
	}
#endif

	void Scene::OnDisabledTagConstruct(entt::registry& registry, EntityHandle entity)
	{
		if (IsEntityBeingDestroyed(entity)) {
			return;
		}

		EnabledStateBatch batch(this);
		MarkStaticRenderDataDirtyIfStatic(registry, entity);
		QueueEnabledStateEdge(entity, false);

		// Snapshot children before iterating (emplace may reorder pool). InheritedDisabledTag tracks which DisabledTags this cascade owns.
		if (registry.all_of<HierarchyComponent>(entity)) {
			std::vector<EntityHandle> children = registry.get<HierarchyComponent>(entity).Children;
			for (EntityHandle child : children) {
				if (registry.valid(child) && !registry.all_of<DisabledTag>(child)) {
					registry.emplace<InheritedDisabledTag>(child);
					registry.emplace<DisabledTag>(child);
				}
			}
		}
	}

	void Scene::OnDisabledTagDestroy(entt::registry& registry, EntityHandle entity)
	{
		if (IsEntityBeingDestroyed(entity)) {
			return;
		}

		// EnTT drops the tag only after this hook returns. Without an outer batch (a raw registry removal) the
		// callbacks still see the tag; Entity::SetEnabled and SetParent batch around the removal.
		EnabledStateBatch batch(this);
		MarkStaticRenderDataDirtyIfStatic(registry, entity);
		if (registry.all_of<InheritedDisabledTag>(entity)) {
			registry.remove<InheritedDisabledTag>(entity);
		}

		QueueEnabledStateEdge(entity, true);

		if (registry.all_of<HierarchyComponent>(entity)) {
			std::vector<EntityHandle> children = registry.get<HierarchyComponent>(entity).Children;
			for (EntityHandle child : children) {
				if (registry.valid(child)
					&& registry.all_of<DisabledTag>(child)
					&& registry.all_of<InheritedDisabledTag>(child)) {
					registry.remove<InheritedDisabledTag>(child);
					registry.remove<DisabledTag>(child);
				}
			}
		}
	}

	void Scene::OnStaticTagConstruct(entt::registry&, EntityHandle entity)
	{
		if (m_SuppressConstructHooks) {
			m_DeferredConstructHooks.push_back({ &Scene::OnStaticTagConstruct, entity });
			return;
		}
		MarkStaticRenderDataDirty();
	}

	void Scene::OnStaticTagDestroy(entt::registry& registry, EntityHandle entity)
	{
		MarkStaticRenderDataDirty();
		if (registry.all_of<StaticRenderData>(entity)) {
			registry.remove<StaticRenderData>(entity);
		}
	}

#if FUNKE_WITH_2D
	void Scene::OnParticleSystem2DComponentConstruct(entt::registry& registry, EntityHandle entity) {
		if (m_LifecycleSuspended) return;
		if (m_SuppressConstructHooks) {
			m_DeferredConstructHooks.push_back({ &Scene::OnParticleSystem2DComponentConstruct, entity });
			return;
		}
		auto* ps = registry.try_get<ParticleSystem2DComponent>(entity);
		if (ps == nullptr) return;
		ps->m_EmitterScene = this;
		ps->m_EmitterEntity = entity;
	}

	void Scene::OnParticleSystem2DComponentDestruct(entt::registry& registry, EntityHandle entity) {
		auto& ps = registry.get<ParticleSystem2DComponent>(entity);
		ps.m_EmitterScene = nullptr;
		ps.m_EmitterEntity = entt::null;
	}

#endif

	void Scene::QueueEnabledStateEdge(EntityHandle entity, bool enabled)
	{
		if (m_LifecycleSuspended || m_TearingDown) {
			return;
		}

		if (auto it = m_PendingEnabledEdgeIndex.find(entity); it != m_PendingEnabledEdgeIndex.end()) {
			// Switched back before its callbacks ran: neither edge fires.
			if (m_PendingEnabledEdges[it->second].second != enabled) {
				m_PendingEnabledEdges[it->second].first = entt::null;
				m_PendingEnabledEdgeIndex.erase(it);
			}
			return;
		}

		m_PendingEnabledEdgeIndex.emplace(entity, m_PendingEnabledEdges.size());
		m_PendingEnabledEdges.emplace_back(entity, enabled);
	}

	void Scene::FlushEnabledStateEdges()
	{
		// Callbacks that toggle enabled state queue further edges; this loop runs them instead of recursing.
		if (m_FlushingEnabledEdges) {
			return;
		}

		m_FlushingEnabledEdges = true;
		for (size_t index = 0; index < m_PendingEnabledEdges.size(); ++index) {
			const auto [entity, enabled] = m_PendingEnabledEdges[index];
			if (entity == entt::null) {
				continue;
			}

			m_PendingEnabledEdgeIndex.erase(entity);
			if (!m_Registry.valid(entity)) {
				continue;
			}

			try {
				ApplyEntityEnabledState(m_Registry, entity, enabled);
				if (m_Registry.valid(entity) && m_OnEntityEnabledChanged.HasListeners()) {
					m_OnEntityEnabledChanged.Invoke(Entity(entity, *this), enabled);
				}
			}
			catch (const std::exception& e) {
				// The remaining edges must still run, or their entities keep a stale enabled state.
				FNK_CORE_ERROR_TAG("Scene", "Enabled-state callback for entity {} threw: {}", static_cast<uint32_t>(entity), e.what());
			}
		}

		m_PendingEnabledEdges.clear();
		m_PendingEnabledEdgeIndex.clear();
		m_FlushingEnabledEdges = false;
	}

	void Scene::ApplyEntityEnabledState(entt::registry& registry, EntityHandle entity, bool enabled)
	{
		if (m_IsDetached || m_LifecycleSuspended || !registry.valid(entity)) {
			return;
		}

		// Audio rides the enabled-state edge like PlayOnAwake: mute on disable, re-awaken on (re)enable while playing.
		// The DisabledTag cascade re-runs this per child, so a whole subtree mutes/awakens together.
		if (auto* audio = registry.try_get<AudioSourceComponent>(entity)) {
			if (!enabled) {
				audio->Stop();
			}
			else if (Application::GetIsPlaying()) {
				audio->PlayOnAwakeIfEnabled();
			}
		}

		SceneExtensions::NotifyEntityEnabledChanged(*this, entity, enabled);

		if (registry.all_of<ScriptComponent>(entity)) {
			ScriptSystem::SetScriptsEnabled(Entity(entity, *this), enabled);
		}

#if FUNKE_WITH_2D
		if (!registry.all_of<Camera2DComponent>(entity)) {
			return;
		}

		if (!enabled && m_MainCameraEntity == entity) {
			RefreshMainCameraSelection(registry, entt::null, entity);
		}
		else if (enabled
			&& (m_MainCameraEntity == entt::null
				|| !registry.valid(m_MainCameraEntity)
				|| registry.all_of<DisabledTag>(m_MainCameraEntity))) {
			RefreshMainCameraSelection(registry, entity);
		}
#endif
	}

#if FUNKE_WITH_2D
	void Scene::RefreshMainCameraSelection(entt::registry& registry, EntityHandle preferred, EntityHandle excluded)
	{
		const auto isUsableCamera = [&](EntityHandle entity) {
			return entity != entt::null
				&& entity != excluded
				&& registry.valid(entity)
				&& registry.all_of<Camera2DComponent, Transform2DComponent>(entity)
				&& !registry.all_of<DisabledTag>(entity);
		};

		if (isUsableCamera(preferred)) {
			m_MainCameraEntity = preferred;
			return;
		}

		auto view = registry.view<Camera2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
		for (EntityHandle candidate : view) {
			if (candidate != excluded) {
				m_MainCameraEntity = candidate;
				return;
			}
		}

		m_MainCameraEntity = entt::null;
	}
#endif
}

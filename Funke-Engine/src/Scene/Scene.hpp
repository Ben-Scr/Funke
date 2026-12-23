#pragma once
#include "Scene/Entity.hpp"
#include "Scene/SceneSystem.hpp"
#include "Scene/DelayedEntityDestruction.hpp"
#include "Collections/Ids.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Core/Export.hpp"
#include "Core/UUID.hpp"
#include "Utils/Event.hpp"
// Scene stores an entt::registry by value and its template members call
// view()/get(), so the complete type is required here.
#include <entt/entity/registry.hpp>
#include <entt/container/dense_map.hpp>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	class SceneDefinition;
	class Camera2DComponent;
	class Renderer2D;
	class Transform2DComponent;
	class TransformHierarchySystem;
	class SceneSerializer;
	class FUNKE_API Scene {
		friend class SceneManager;
		friend class SceneDefinition;
		friend class Application;
		friend class Renderer2D;
		friend class Entity;
		friend class Transform2DComponent;
		friend class TransformHierarchySystem;
		friend class SceneSerializer;
        friend struct SceneMaterializationTestAccess;

	public:
		Scene(const Scene&) = delete;
		// m_Registry is the first-declared member, so the implicit dtor destroys it
		// LAST — its on_destroy hooks would then touch already-destroyed Scene members
		// (UB). Detached scenes (e.g. the prefab inspector) are also dropped without a
		// prior ClearEntities(). The explicit dtor clears the registry while every
		// member is still alive, with the teardown gate set.
		~Scene();

		// Detached scene: no SceneDefinition, no tick, global subsystem hooks (physics/audio/scripts) gated off.
		static std::unique_ptr<Scene> CreateDetachedScene(const std::string& name);
		bool IsDetached() const { return m_IsDetached; }

		// Info: Creates an entity with a Transform2D component
		Entity CreateEntity();
		// Info: Creates an entity with a Transform2D and Name component
		Entity CreateEntity(const std::string& name);
		Entity CreateEmptyEntity();
		Entity CreateRuntimeEntity();
		Entity CreateRuntimeEntity(const std::string& name);
		Entity CreatePrefabInstance(AssetGUID prefabGuid, const std::string& name = "Entity");

		Entity CloneEntity(Entity source);
		// Info: Creates an entity handle and applies scene invariants such as UUID + dirty tracking
		EntityHandle CreateEntityHandle(
			EntityOrigin origin = EntityOrigin::Scene,
			AssetGUID prefabGuid = AssetGUID(0),
			AssetGUID sceneGuid = AssetGUID(0),
			EntityID runtimeId = 0);

		Entity GetEntity(EntityHandle nativeEntity) {
			if (!IsValid(nativeEntity)) {
				FNK_THROW(FunkeErrorCode::InvalidHandle, "Scene::GetEntity called with an invalid or destroyed handle");
			}
			return Entity(nativeEntity, *this);
		}
		[[deprecated("Returns a writable Entity from a const Scene; prefer Scene::GetComponent<T>(handle) const for read-only access")]]
		Entity GetEntity(EntityHandle nativeEntity) const {
			if (!IsValid(nativeEntity)) {
				FNK_THROW(FunkeErrorCode::InvalidHandle, "Scene::GetEntity called with an invalid or destroyed handle");
			}
			return Entity(nativeEntity, const_cast<Scene&>(*this));
		}

		void DestroyEntity(Entity entity);
		void DestroyEntity(EntityHandle nativeEntity);
		void DestroyEntity(EntityHandle nativeEntity, float delay);
		void ClearEntities();
		bool BeginContentReplacement(bool& restartLifecycle);
		void EndContentReplacement(bool restartLifecycle);

		template <typename... TComponent>
		void ReserveForLoad(std::size_t entityCount) {
			m_Registry.storage<EntityHandle>().reserve(entityCount);
			((m_Registry.storage<TComponent>().reserve(entityCount)), ..., (void)0);
			m_RuntimeIdToEntity.reserve(entityCount);
			m_SceneGuidToEntity.reserve(entityCount);
		}

		// IMPORTANT: does NOT populate identity components — caller must call SetEntityMetaData on each handle.
		void CreateEntitiesBulk(std::size_t n, std::span<EntityHandle> out);
		void CreateRuntimePoints(std::span<uint64_t> ids);
		int TranslateRuntimePoints(std::span<const uint64_t> ids, float dx, float dy);
		int ReadRuntimePoints(std::span<const uint64_t> ids, float* xy) const;
		int DestroyRuntimePoints(std::span<const uint64_t> ids);

		void ReserveForLoadRuntime(std::size_t entityCount,
			std::span<const std::pair<uint32_t, std::size_t>> perTypeCounts);

		// Variant that skips m_Dirty / m_UIDirty — ECB playback calls MarkAllDirtyOnce() at batch end instead.
		void SetEntityMetaDataNoFlags(
			EntityHandle entity,
			EntityOrigin origin,
			AssetGUID prefabGuid = AssetGUID(0),
			AssetGUID sceneGuid = AssetGUID(0),
			EntityID runtimeId = 0);
		// Preserves dirty flags; nonzero skip entries leave those handles and their identities untouched.
		void SetRuntimeEntityMetaDataBulk(std::span<const EntityHandle> entities,
			std::span<const uint8_t> skip = {});
		// Fresh runtime metadata/UUID rows hold candidate IDs; collision resolution updates both rows and the span.
		void CommitRuntimeEntityIdentities(std::span<const EntityHandle> entities, std::span<uint64_t> candidateIds);
		void RollbackParallelEcbCreatedEntities(std::span<const EntityHandle> entities) noexcept;
		bool CanUseParallelEcbComponent(entt::id_type storageHash);
		bool CanStageEcbScriptMembership();
		void NotifyParallelEcbComponentConstructed(entt::id_type storageHash, EntityHandle entity);
		void NotifyParallelEcbComponentDestroying(entt::id_type storageHash, EntityHandle entity);
		void NotifyParallelEcbComponentsConstructed(entt::id_type storageHash, std::span<const EntityHandle> entities);
		void NotifyParallelEcbComponentsDestroying(entt::id_type storageHash, std::span<const EntityHandle> entities);
		bool CanUseParallelEcbDestroy(std::span<const EntityHandle> entities);
		// Returns false before mutation when IDs or observable lifecycle hooks require ordered per-entity teardown.
		bool TryDestroyRuntimeEntityBatch(std::span<const uint64_t> ids);
		// Main-thread preparation precedes worker removal; finalization requires every component removed.
		void PrepareParallelEcbDestroy(EntityHandle entity);
		void PrepareParallelEcbDestroy(std::span<const EntityHandle> entities);
		void FinalizeParallelEcbDestroy(EntityHandle entity);
		void FinalizeParallelEcbDestroy(std::span<const EntityHandle> entities);

		void MarkAllDirtyOnce();

		// Defers idempotent on_construct hooks until the outermost guard destructor; Physics/Camera/DisabledTag hooks fire immediately (they read sibling state not yet ready during bulk load).
		class FUNKE_API LoadGuard {
		public:
			explicit LoadGuard(Scene& scene);
			~LoadGuard();
			LoadGuard(const LoadGuard&) = delete;
			LoadGuard& operator=(const LoadGuard&) = delete;
			LoadGuard(LoadGuard&&) = delete;
			LoadGuard& operator=(LoadGuard&&) = delete;
		private:
			Scene& m_Scene;
			bool m_OwnsSuppression;
		};

		bool IsConstructHooksSuppressed() const { return m_SuppressConstructHooks; }

		// Holds enabled-state callbacks (OnEnable/OnDisable, audio, physics, camera, OnEntityEnabledChanged) until the
		// outermost batch ends, so they run after the DisabledTag cascade and EnTT's tag removal: a callback reads the
		// final state and may toggle it again. Entity::SetEnabled and SetParent open one; nested batches join it.
		class FUNKE_API EnabledStateBatch {
		public:
			explicit EnabledStateBatch(Scene* scene);
			~EnabledStateBatch();
			EnabledStateBatch(const EnabledStateBatch&) = delete;
			EnabledStateBatch& operator=(const EnabledStateBatch&) = delete;
		private:
			Scene* m_Scene;
		};

		// One call per enabled-in-hierarchy edge once its batch ends; an edge undone before then never fires.
		Event<Entity, bool>& OnEntityEnabledChanged() { return m_OnEntityEnabledChanged; }

		bool IsValid(EntityHandle nativeEntity) const {
			return m_Registry.valid(nativeEntity);
		}
		template<typename TComponent, typename... Args>
			requires (!std::is_empty_v<TComponent>)
		TComponent& AddComponent(EntityHandle entity, Args&&... args) {
			return ComponentUtils::AddComponent<TComponent>(m_Registry, entity, std::forward<Args>(args)...);
		}

		template<typename TTag>
			requires std::is_empty_v<TTag>
		void AddComponent(EntityHandle entity) {
			ComponentUtils::AddComponent<TTag>(m_Registry, entity);
		}

		template<typename TComponent>
		bool HasComponent(EntityHandle entity) const {
			return ComponentUtils::HasComponent<TComponent>(m_Registry, entity);
		}

		template<typename... TComponent>
		bool HasAnyComponent(EntityHandle entity) const {
			return ComponentUtils::HasAnyComponent<TComponent...>(m_Registry, entity);
		}

		template<typename... TComponent, typename... TEntity>
		bool AnyHasComponent(TEntity... handles) const {
			return ComponentUtils::AnyHasComponent<TComponent...>(m_Registry, handles...);
		}

		template<typename TComponent>
		TComponent& GetComponent(EntityHandle entity) {
			return ComponentUtils::GetComponent<TComponent>(m_Registry, entity);
		}

		template<typename TComponent>
		const TComponent& GetComponent(EntityHandle entity) const {
			return ComponentUtils::GetComponent<TComponent>(m_Registry, entity);
		}

		template<typename TComponent>
		bool TryGetComponent(EntityHandle entity, TComponent*& out) {
			out = ComponentUtils::TryGetComponent<TComponent>(m_Registry, entity);
			return out != nullptr;
		}

		template<typename TComponent>
		void RemoveComponent(EntityHandle entity) {
			ComponentUtils::RemoveComponent<TComponent>(m_Registry, entity);
		}

		template<typename TComponent>
		TComponent* GetSingletonComponent() {
			auto view = m_Registry.view<TComponent>();
			const auto count = view.size();
			if (count == 0) {
				FNK_CORE_ERROR_TAG("Scene", "Singleton component '{}' not found", typeid(TComponent).name());
				return nullptr;
			}
			if (count > 1) {
				FNK_CORE_WARN_TAG("Scene", "Multiple ({}) instances of singleton component '{}', returning first", count, typeid(TComponent).name());
			}

			auto entity = *view.begin();
			return &view.template get<TComponent>(entity);
		}

		template<typename TComponent>
		entt::entity GetSingletonEntity() {
			auto view = m_Registry.view<TComponent>();

			const auto count = view.size();
			if (count == 0) {
				FNK_CORE_ERROR_TAG("Scene", "Singleton entity with component '{}' not found", typeid(TComponent).name());
				return entt::null;
			}
			FNK_VERIFY(count == 1, FunkeErrorCode::InvalidValue,
				"Multiple instances of singleton component '" + std::string(typeid(TComponent).name()) +
				"' (count=" + std::to_string(count) + "). Caller expects exactly one.");
			if (count > 1) {
				FNK_CORE_WARN_TAG("Scene", "Multiple ({}) instances of singleton component '{}', returning first", count, typeid(TComponent).name());
			}

			return *view.begin();
		}

		template<typename T>
		T* GetSystem() {
			static_assert(std::is_base_of<SceneSystem, T>::value, "T must derive from SceneSystem");

			for (auto& sysPtr : m_Systems) {
				// A final type needs no walk over the class hierarchy; bindings look systems up per call.
				if constexpr (std::is_final_v<T>) {
					if (sysPtr && typeid(*sysPtr) == typeid(T)) return static_cast<T*>(sysPtr.get());
				}
				else if (auto ptr = dynamic_cast<T*>(sysPtr.get())) {
					return ptr;
				}
			}

			// Demoted from ERROR to TRACE: GetSystem<T>() is a soft probe and was
			// spamming the log when callers legitimately treat a missing system as
			// "not present, skip this work". Callers that REQUIRE the system to be
			// present should FNK_CORE_ASSERT on the result themselves.
			FNK_CORE_TRACE_TAG("Scene", "System not found: {}", typeid(T).name());
			return nullptr;
		}

		template<typename T>
		bool HasSystem() const {
			static_assert(std::is_base_of<SceneSystem, T>::value, "T must derive from SceneSystem");

			for (const auto& sysPtr : m_Systems) {
				if (dynamic_cast<T*>(sysPtr.get())) {
					return true;
				}
			}
			return false;
		}

		template<typename T>
		bool IsSystemEnabled() const {
			static_assert(std::is_base_of<SceneSystem, T>::value, "T must derive from SceneSystem");

			for (const auto& sysPtr : m_Systems) {
				if (const auto* ptr = dynamic_cast<const T*>(sysPtr.get())) {
					return ptr->IsEnabled();
				}
			}
			return false;
		}

		template<typename T>
		void DisableSystem() {
			static_assert(std::is_base_of<SceneSystem, T>::value, "T must derive from SceneSystem");

			for (auto& sysPtr : m_Systems) {
				if (auto ptr = dynamic_cast<T*>(sysPtr.get())) {
					if (ptr->IsEnabled()) {
						ptr->SetEnabled(false, *this);
					}
				}
			}
		}

		template<typename T>
		void EnableSystem() {
			static_assert(std::is_base_of<SceneSystem, T>::value, "T must derive from SceneSystem");

			for (auto& sysPtr : m_Systems) {
				if (auto ptr = dynamic_cast<T*>(sysPtr.get())) {
					ptr->SetEnabled(true, *this);
				}
			}
		}

		entt::registry& GetRegistry() { return m_Registry; }
		const entt::registry& GetRegistry() const { return m_Registry; }

		std::size_t GetEntityCount() const { return m_EntityCount; }

		// Native and managed system instances; disabled instances are excluded.
        size_t GetEnabledSystemCount() const {
            size_t count = 0;
            for (const auto& system : m_Systems) if (system && system->IsEnabled()) ++count;
            return count;
        }
		const std::string& GetName() const { return m_Name; }
		void SetName(const std::string& name) { m_Name = name; }
		bool IsLoaded() const { return m_IsLoaded; }
		bool IsLifecycleSuspended() const { return m_LifecycleSuspended; }
		bool IsPersistent() const { return m_Persistent; }
		const SceneDefinition* GetDefinition() const { return m_Definition; }
		Camera2DComponent* GetMainCamera();
		const Camera2DComponent* GetMainCamera() const;
		EntityHandle GetMainCameraEntity();
		bool SetMainCamera(EntityHandle entity);

		bool IsDirty() const { return m_Dirty; }
		uint64_t GetRevision() const { return m_Revision; }
		uint64_t GetContentGeneration() const { return m_ContentGeneration; }
		void MarkDirty();
		void ClearDirty() { m_Dirty = false; }

		bool IsUIDirty() const { return m_UIDirty; }
		void MarkUIDirty() { m_UIDirty = true; }
		void ClearUIDirty() { m_UIDirty = false; }

		void MarkTransformDirty(EntityHandle entity);
		std::vector<EntityHandle> ConsumeDirtyTransformEntities();
		bool HasDirtyTransforms() const { return m_TransformHierarchyDirty; }
		// True when a blanket (non-entity-specific) dirty mark is pending: every root
		// transform must be re-derived, not just the entities in the dirty list.
		bool IsTransformDirtyAll() const { return m_TransformDirtyAll; }
		void MarkStaticRenderDataDirty();
		void MarkStaticRenderDataDirtyIfStatic(const entt::registry& registry, EntityHandle entity);
		uint64_t GetStaticRenderDataVersion() const { return m_StaticRenderDataVersion; }

		// Bumped on any change to the entity set/topology that the entity COUNT can't detect: parent/child changes
		// (Entity::SetParent) and prefab-instance refresh (RefreshPrefabInstance's balanced destroy+create). The editor
		// hierarchy panel polls this to rebuild its cached row order — e.g. a script reparenting at runtime, or a
		// root-level childless prefab instance being swapped to a fresh handle without changing the entity count.
		void MarkHierarchyStructureDirty();
		uint64_t GetHierarchyVersion() const { return m_HierarchyVersion; }

		// Plays the PlayOnAwake particle/audio of `root` and its descendants. Called after a
		// runtime prefab spawn so freshly created entities awaken the same way scene-start ones
		// do (the one-shot start passes only see entities that exist when play begins).
		void PlayOnAwakeSubtree(EntityHandle root);

		const std::vector<std::string>& GetSceneSystemClassNames() const { return m_SceneSystemClassNames; }
		bool HasSceneSystem(const std::string& className) const;
		bool AddSceneSystem(const std::string& className);
		bool RemoveSceneSystem(size_t index);
		bool MoveSceneSystem(size_t fromIndex, size_t toIndex);
		void ClearSceneSystems();
		bool IsSceneSystemEnabled(const std::string& className) const;
		bool SetSceneSystemEnabled(const std::string& className, bool enabled);
		void StartManagedSceneSystemsForPlayMode();
		void ResetManagedSceneSystemsForReload();

		uint32_t GetSceneSystemHandle(const std::string& className) const;
		void SetSceneSystemFieldValue(const std::string& className, const std::string& fieldName, const std::string& value);
		const std::unordered_map<std::string, std::string>* GetSceneSystemFieldValues(const std::string& className) const;
		const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& GetAllSceneSystemFieldOverrides() const { return m_SceneSystemFieldOverrides; }
		void ClearSceneSystemFieldOverrides(const std::string& className);

		void SetEntityMetaData(
			EntityHandle entity,
			EntityOrigin origin,
			AssetGUID prefabGuid = AssetGUID(0),
			AssetGUID sceneGuid = AssetGUID(0),
			EntityID runtimeId = 0);
		EntityMetaData* GetEntityMetaData(EntityHandle entity);
		const EntityMetaData* GetEntityMetaData(EntityHandle entity) const;
		EntityOrigin GetEntityOrigin(EntityHandle entity) const;
		EntityID GetRuntimeID(EntityHandle entity) const;
		AssetGUID GetSceneEntityGUID(EntityHandle entity) const;
		AssetGUID GetPrefabGUID(EntityHandle entity) const;
		bool TryResolveRuntimeID(EntityID runtimeId, EntityHandle& outHandle) const;
		bool TryResolveSceneGUID(AssetGUID sceneGuid, EntityHandle& outHandle) const;

		// MUST use this for persistent refs — RuntimeID is reallocated on reload.
		uint64_t GetEntityPersistentID(EntityHandle entity) const;
		bool SetEntityPersistentID(
			EntityHandle entity,
			uint64_t persistentId,
			EntityHandle expectedPreviousOwner = entt::null);

		bool TryResolveEntityRef(uint64_t entityId, EntityHandle& outHandle) const;

		void DeferEntityRefFixup(std::function<void()> fixup);
		void RunPendingEntityRefFixups();
		void DiscardPendingEntityRefFixupsFrom(std::size_t startIndex);

		// Drain only the fixups queued at/after startIndex (those added since GetPendingEntityRefFixupCount()
		// was last sampled), leaving earlier entries for an outer drain. Lets one prefab instantiation resolve
		// its own internal refs under its remap scope without prematurely resolving a sibling entity's forward ref.
		void RunPendingEntityRefFixupsFrom(std::size_t startIndex);

		// Non-zero means the prefab has cross-entity refs; PrefabTemplateCache marks it unbakeable.
		std::size_t GetPendingEntityRefFixupCount() const { return m_PendingEntityRefFixups.size(); }

		// Entity-ref remap window. While a remap scope is active, RegisterEntityRefRemap records
		// original->clone persistent-id pairs (built while a duplicated/pasted subtree is rebuilt) and
		// TryResolveEntityRef translates an incoming id through them. This is what makes a clone's
		// in-component entity refs (TextField.TextEntity, Button.TargetGraphic, ...) retarget to the new
		// children instead of the originals; ids absent from the map (external refs) pass through unchanged.
		void PushEntityRefRemap();
		void PopEntityRefRemap();
		void RegisterEntityRefRemap(uint64_t oldId, uint64_t newId);
		// Repoints every remap entry targeting fromId at toId (an entity was re-keyed after its remap was recorded).
		void RetargetEntityRefRemap(uint64_t fromId, uint64_t toId);
		// Applies ordered re-keys to all aliases in one pass over the active remap.
		void RetargetEntityRefRemaps(std::span<const std::pair<uint64_t, uint64_t>> changes);
		uint64_t TranslateEntityRef(uint64_t id) const;
		bool IsEntityRefRemapActive() const { return m_EntityRefRemapDepth > 0; }

		// RAII activator; re-entrant (only the outermost scope clears the map).
		class EntityRefRemapScope {
		public:
			explicit EntityRefRemapScope(Scene& scene) : m_Scene(scene) { m_Scene.PushEntityRefRemap(); }
			~EntityRefRemapScope() { m_Scene.PopEntityRefRemap(); }
			EntityRefRemapScope(const EntityRefRemapScope&) = delete;
			EntityRefRemapScope& operator=(const EntityRefRemapScope&) = delete;
		private:
			Scene& m_Scene;
		};

		UUID GetSceneId() const { return m_SceneId; }
		void SetSceneId(UUID id) { m_SceneId = id; }

	private:
		friend class PhysicsScene2D;
		Scene(const std::string& name, const SceneDefinition* definition, bool IsPersistent);

		// Transform2D while Funke.2D is active, else Transform3D while Funke.3D is, else none.
		void AddDefaultTransform(EntityHandle entity);
		void OnTransform2DComponentConstruct(entt::registry& registry, EntityHandle entity);
		void OnTransform2DComponentDestroy(entt::registry& registry, EntityHandle entity);
		void OnSpriteRendererComponentConstruct(entt::registry& registry, EntityHandle entity);
		void OnSpriteRendererComponentDestroy(entt::registry& registry, EntityHandle entity);
		void OnAudioSourceComponentDestroy(entt::registry& registry, EntityHandle entity);
		void OnScriptComponentDestroy(entt::registry& registry, EntityHandle entity);

		void OnCamera2DComponentConstruct(entt::registry& registry, EntityHandle entity);
		void OnCamera2DComponentDestruct(entt::registry& registry, EntityHandle entity);
		void OnDisabledTagConstruct(entt::registry& registry, EntityHandle entity);
		void OnDisabledTagDestroy(entt::registry& registry, EntityHandle entity);
		void OnStaticTagConstruct(entt::registry& registry, EntityHandle entity);
		void OnStaticTagDestroy(entt::registry& registry, EntityHandle entity);

		void OnParticleSystem2DComponentConstruct(entt::registry& registry, EntityHandle entity);
		void OnParticleSystem2DComponentDestruct(entt::registry& registry, EntityHandle entity);

		void DestroyEntityInternal(EntityHandle nativeEntity, bool markDirty);
		void DetachDestroyedEntity(EntityHandle entity);
		EntityID AllocateRuntimeEntityID();
		void RegisterEntityIdentity(EntityHandle entity);
		void UnregisterEntityIdentity(EntityHandle entity);
		void TrackEntityDestruction(EntityHandle entity);
		void UntrackEntityDestruction(EntityHandle entity);
		bool IsEntityBeingDestroyed(EntityHandle entity) const;
		void ApplyEntityEnabledState(entt::registry& registry, EntityHandle entity, bool enabled);
		void QueueEnabledStateEdge(EntityHandle entity, bool enabled);
		void FlushEnabledStateEdges();
		void RefreshMainCameraSelection(entt::registry& registry, EntityHandle preferred = entt::null, EntityHandle excluded = entt::null);

		void RunLifecycleSystems(const std::function<void(SceneSystem&)>& func, size_t* enteredSystemCount = nullptr);
		void AwakeSystems(size_t* enteredSystemCount = nullptr);
		void StartSystems(size_t* enteredSystemCount = nullptr);
		void InitializeRuntimeComponentState();
		void UpdateSystems();
		void FixedUpdateSystems();
		void OnPreRenderSystems();
		void DestroyScene();
		void DestroyScene(size_t awakenedSystemCount);
		void ForeachEnabledSystem(std::string_view phase, const std::function<void(SceneSystem&)>& func);

		entt::registry m_Registry;
		std::shared_ptr<Entity::LifetimeToken> m_EntityLifetime = std::make_shared<Entity::LifetimeToken>();
		std::vector<std::unique_ptr<SceneSystem>> m_Systems;
		std::vector<std::string> m_SceneSystemClassNames;
		std::unordered_map<std::string, std::unordered_map<std::string, std::string>> m_SceneSystemFieldOverrides;
		std::vector<SceneSystem*> m_AwakenedSystems; // in awakening order; DestroyScene walks in reverse for rollback


		std::string m_Name;
		const SceneDefinition* m_Definition;
		UUID m_SceneId;
		// Access ONLY via GetMainCamera()/GetMainCameraEntity() — both validate the cache.
		// mutable: const overload lazily refreshes without const_cast.
		mutable EntityHandle m_MainCameraEntity = entt::null;

		bool m_IsLoaded = false;
		bool m_LifecycleSuspended = false;
		bool m_Persistent = false;
		bool m_Dirty = false;
		uint64_t m_Revision = 0;
		uint64_t m_ContentGeneration = 0;

		std::size_t m_EntityCount = 0;
		// Guards ClearEntities — prevents RefreshMainCameraSelection from scanning a mutating registry.
		bool m_TearingDown = false;
		bool m_TransformHierarchyDirty = true;
		bool m_TransformDirtyAll = true;
		std::vector<EntityHandle> m_DirtyTransformEntities;
		std::vector<EntityHandle> m_DirtyTransformEntityMarks;
		uint64_t m_StaticRenderDataVersion = 1;
		uint64_t m_HierarchyVersion = 1;

		DelayedEntityDestruction m_PendingDestroys;

		std::vector<std::function<void()>> m_PendingEntityRefFixups;
		std::unordered_map<uint64_t, uint64_t> m_EntityRefRemap;
		int m_EntityRefRemapDepth = 0;
		bool m_UIDirty = true;
		bool m_IsDetached = false;
		bool m_SuppressEntityDestructionCallbacks = false;
		entt::dense_map<EntityID, EntityHandle> m_RuntimeIdToEntity;
		entt::dense_map<uint64_t, EntityHandle> m_SceneGuidToEntity;
		// Active guards must survive ClearEntities invoked from an on_destroy callback.
		std::vector<EntityHandle> m_EntityDestructionMarks;
		struct DestructionChildren {
			std::unordered_map<EntityHandle, size_t> Positions;
			size_t Size = 0;
			uint64_t HierarchyVersion = 0;
			bool Unique = true;
		};
		std::unordered_map<EntityHandle, DestructionChildren> m_DestructionChildren;

		bool m_SuppressConstructHooks = false;

		struct DeferredConstructHook {
			void (Scene::*fn)(entt::registry&, EntityHandle);
			EntityHandle entity;
		};
		std::vector<DeferredConstructHook> m_DeferredConstructHooks;
		// Prevents hooks from re-enqueuing themselves during the flush replay.
		bool m_FlushingDeferredHooks = false;

		std::vector<std::pair<EntityHandle, bool>> m_PendingEnabledEdges;
		// Index of each entity's unfired edge: the opposite edge cancels it instead of queueing a no-op pair.
		std::unordered_map<EntityHandle, size_t> m_PendingEnabledEdgeIndex;
		int m_EnabledStateBatchDepth = 0;
		bool m_FlushingEnabledEdges = false;
		Event<Entity, bool> m_OnEntityEnabledChanged;
	};
}

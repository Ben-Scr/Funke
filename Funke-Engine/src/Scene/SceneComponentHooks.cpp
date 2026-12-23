#include "pch.hpp"
#include "Scene/Scene.hpp"
#include "Scene/Entity.hpp"
#include "Scene/SceneExtensions.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#endif
#include "Components/General/RectTransform2DComponent.hpp"
#include "Graphics/StaticRenderData.hpp"
#include "Components/Tags.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Core/Application.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Systems/AudioUpdateSystem.hpp"

#include <exception>
#include <span>
#include <utility>
#include <vector>

namespace Funke {
	Camera2DComponent* Scene::GetMainCamera() {
#if FUNKE_WITH_2D
		const auto isUsableCamera = [this](EntityHandle entity) {
			return entity != entt::null
				&& m_Registry.valid(entity)
				&& m_Registry.all_of<Camera2DComponent, Transform2DComponent>(entity)
				&& !m_Registry.all_of<DisabledTag>(entity)
				&& m_Registry.get<Camera2DComponent>(entity).Output.Target != CameraTarget::Texture;
		};

		if (isUsableCamera(m_MainCameraEntity)) {
			return &m_Registry.get<Camera2DComponent>(m_MainCameraEntity);
		}

		auto view = m_Registry.view<Camera2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
		for (EntityHandle entity : view) {
			if (!isUsableCamera(entity)) continue;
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
				&& !m_Registry.all_of<DisabledTag>(entity)
				&& m_Registry.get<Camera2DComponent>(entity).Output.Target != CameraTarget::Texture;
		};

		if (isUsableCamera(m_MainCameraEntity)) {
			return &m_Registry.get<Camera2DComponent>(m_MainCameraEntity);
		}

		auto view = m_Registry.view<Camera2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
		for (EntityHandle entity : view) {
			if (!isUsableCamera(entity)) continue;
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
				AudioUpdateSystem::PlayOnAwake(registry, entity, *audio);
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
} // namespace Funke

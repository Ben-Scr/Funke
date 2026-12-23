#include "pch.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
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
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#endif
#include "Components/General/NameComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Core/Application.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Systems/AudioUpdateSystem.hpp"

#include <memory>
#include <string>
#include <typeindex>
#include <utility>
#include <vector>

namespace Funke {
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
				if (auto* audio = registry.try_get<AudioSourceComponent>(entity)) AudioUpdateSystem::PlayOnAwake(registry, entity, *audio);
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
} // namespace Funke

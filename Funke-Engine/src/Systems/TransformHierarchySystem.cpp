#include "pch.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#include "Core/Base.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Profiling/Profiler.hpp"

#include <span>

namespace Funke {
	namespace {
		// Hard cap recursion depth so a corrupted hierarchy can't infinite-loop.
		constexpr int kMaxHierarchyDepth = 1024;

		struct PropagationState {
			std::vector<EntityHandle> Roots;
			std::vector<uint32_t> RootSlots;
			Transform2DPropagationStats Stats;
		};

		// ProcessSubtree for an entity outside any hierarchy, with its transform already in hand: same rules, no
		// lookups. The full traversal (any native Transform 2D write marks the whole scene) visits every such entity
		// each frame, and three sparse-set lookups each were ~18 % of a frame with 100k sprites.
		FNK_FORCE_INLINE void ProcessOrphan(entt::registry& registry, EntityHandle entity, Transform2DComponent& tr,
			Transform2DPropagationStats& stats, const Transform2DExternalAdapter& adapter)
		{
			++stats.TransformsVisited;
			const auto external = adapter.GetState ? adapter.GetState(registry, entity) : Transform2DExternalState{};
			if (!external.OwnsWorldTransform || tr.IsDirty()) {
				const Vec2 previousPosition = tr.Position;
				const Vec2 previousScale = tr.Scale;
				const float previousRotation = tr.Rotation;
				tr.Position = tr.LocalPosition;
				tr.Rotation = tr.LocalRotation;
				tr.Scale = tr.LocalScale;
				if (!tr.IsDirty()
					&& external.RetainsDirtyFlag
					&& (tr.Position != previousPosition || tr.Scale != previousScale || tr.Rotation != previousRotation)) {
					tr.MarkDirty();
				}
			}
			if (!external.OwnsWorldTransform && !external.RetainsDirtyFlag) {
				tr.ClearDirty();
			}
		}

		// Resolve the two component pools once per pass. EnTT checks handle generations in contains().
		struct HierarchyPools {
			entt::registry& Registry;
			entt::storage_for_t<Transform2DComponent>& Transforms = Registry.storage<Transform2DComponent>();
			const entt::storage_for_t<HierarchyComponent>& Hierarchies = Registry.storage<HierarchyComponent>();

			const HierarchyComponent* Hierarchy(EntityHandle entity) const {
				return Hierarchies.contains(entity) ? &Hierarchies.get(entity) : nullptr;
			}
		};

		void ProcessSubtree(const HierarchyPools& pools, EntityHandle entity,
			const Transform2DComponent* parentWorld, int depth, Transform2DPropagationStats& stats,
			const Transform2DExternalAdapter& adapter)
		{
			if (depth > kMaxHierarchyDepth) return;
			if (!pools.Transforms.contains(entity)) return;

			Transform2DComponent* tr = &pools.Transforms.get(entity);
			++stats.TransformsVisited;

			const auto external = adapter.GetState ? adapter.GetState(pools.Registry, entity) : Transform2DExternalState{};
			// A body's pending local edit (load, instantiation under a moved parent) gets its world pose now so scripts
			// read it before the physics sync; the dirty flag stays set for that sync to move the body.
			if (!external.OwnsWorldTransform || tr->IsDirty()) {
				const Vec2 previousPosition = tr->Position;
				const Vec2 previousScale = tr->Scale;
				const float previousRotation = tr->Rotation;
				if (parentWorld) {
					tr->Position = parentWorld->TransformPoint(tr->LocalPosition);
					tr->Rotation = parentWorld->Rotation + tr->LocalRotation;
					tr->Scale = { parentWorld->Scale.x * tr->LocalScale.x,
								  parentWorld->Scale.y * tr->LocalScale.y };
				}
				else {
					tr->Position = tr->LocalPosition;
					tr->Rotation = tr->LocalRotation;
					tr->Scale = tr->LocalScale;
				}
				if (!tr->IsDirty()
					&& external.RetainsDirtyFlag
					&& (tr->Position != previousPosition || tr->Scale != previousScale || tr->Rotation != previousRotation)) {
					tr->MarkDirty();
				}
			}

			// Index + re-fetch instead of copying Children: the copy allocated per parent per pass.
			for (size_t i = 0;; ++i) {
				const HierarchyComponent* hierarchy = pools.Hierarchy(entity);
				if (!hierarchy || i >= hierarchy->Children.size()) break;
				ProcessSubtree(pools, hierarchy->Children[i], tr, depth + 1, stats, adapter);
			}

			if (!external.OwnsWorldTransform && !external.RetainsDirtyFlag) {
				tr->ClearDirty();
			}
		}

		FNK_FORCE_INLINE void ProcessRootTransform(entt::registry& registry, EntityHandle entity, Transform2DComponent& transform,
			Transform2DPropagationStats& stats,
			const Transform2DExternalAdapter& adapter) {
			auto* tr = &transform;
			++stats.TransformsVisited;

			const auto external = adapter.GetState ? adapter.GetState(registry, entity) : Transform2DExternalState{};
			if (!external.OwnsWorldTransform) {
				tr->Position = tr->LocalPosition;
				tr->Rotation = tr->LocalRotation;
				tr->Scale = tr->LocalScale;
			}

			if (!external.OwnsWorldTransform && !external.RetainsDirtyFlag) {
				tr->ClearDirty();
			}
		}

		void ProcessRootTransform(entt::registry& registry, EntityHandle entity, Transform2DPropagationStats& stats,
			const Transform2DExternalAdapter& adapter) {
			if (!registry.valid(entity)) return;
			if (auto* transform = registry.try_get<Transform2DComponent>(entity)) {
				ProcessRootTransform(registry, entity, *transform, stats, adapter);
			}
		}

		bool HasDirtyAncestor(const HierarchyPools& pools, EntityHandle entity,
			std::span<const EntityHandle> roots, std::span<const uint32_t> slots)
		{
			int depth = 0;
			const HierarchyComponent* hierarchy = pools.Hierarchy(entity);
			while (hierarchy && hierarchy->Parent != entt::null && depth++ < kMaxHierarchyDepth) {
				const size_t index = entt::to_entity(hierarchy->Parent);
				if (index < slots.size() && slots[index] < roots.size() && roots[slots[index]] == hierarchy->Parent)
					return true;
				// ProcessSubtree stops at an entity without a Transform2D, so nothing above it covers this one.
				if (!pools.Transforms.contains(hierarchy->Parent)) return false;
				hierarchy = pools.Hierarchy(hierarchy->Parent);
			}
			return false;
		}

		// Re-derives only the subtrees under dirty transforms; the topmost dirty ancestor covers its descendants.
		void PropagateDirtySubtrees(entt::registry& registry, PropagationState& state,
			const Transform2DExternalAdapter& adapter) {
			const HierarchyPools pools{ registry };
			auto& roots = state.Roots;
			auto& slots = state.RootSlots;
			auto& stats = state.Stats;
			// A slot only counts if the current compacted prefix contains the same versioned handle.
			// This lets sparse updates reuse the table without clearing it or hashing every parent.
			size_t count = 0;
			for (EntityHandle entity : roots) {
				if (!registry.valid(entity)) continue;
				if (!pools.Hierarchies.contains(entity)) {
					if (auto* transform = registry.try_get<Transform2DComponent>(entity))
						ProcessOrphan(registry, entity, *transform, stats, adapter);
					continue;
				}
				const size_t index = entt::to_entity(entity);
				if (index >= slots.size()) slots.resize(index + 1);
				if (slots[index] < count && roots[slots[index]] == entity) continue;
				slots[index] = static_cast<uint32_t>(count);
				roots[count++] = entity;
			}
			roots.resize(count);

			for (EntityHandle entity : roots) {
				if (HasDirtyAncestor(pools, entity, roots, slots)) continue;

				const Transform2DComponent* parentWorld = nullptr;
				if (const HierarchyComponent* hierarchy = pools.Hierarchy(entity);
					hierarchy && hierarchy->Parent != entt::null && registry.valid(hierarchy->Parent))
				{
					parentWorld = registry.try_get<Transform2DComponent>(hierarchy->Parent);
				}
				ProcessSubtree(pools, entity, parentWorld, 0, stats, adapter);
			}
		}

		void RunPropagation(Scene& scene, std::vector<EntityHandle>& dirtyTransforms) {
			auto& registry = scene.GetRegistry();
			const auto* registeredAdapter = registry.ctx().find<Transform2DExternalAdapter>();
			const auto adapter = registeredAdapter ? *registeredAdapter : Transform2DExternalAdapter{};
			auto* state = registry.ctx().find<PropagationState>();
			if (!state) state = &registry.ctx().emplace<PropagationState>();
			state->Stats = {};
			state->Roots.clear();

			const bool hasHierarchy = registry.view<HierarchyComponent>().size() > 0;
			const bool dirtyAll = scene.IsTransformDirtyAll();
			if (hasHierarchy && !dirtyAll && adapter.CollectDrivenRoots) {
				adapter.CollectDrivenRoots(registry, state->Roots);
				state->Stats.PhysicsRoots = state->Roots.size();
			}
			if (!scene.HasDirtyTransforms() && state->Roots.empty()) {
				return;
			}

			FUNKE_PROFILE_SCOPE("TransformHierarchy");

			dirtyTransforms = scene.ConsumeDirtyTransformEntities();
			state->Stats.FullTraversal = dirtyAll;

			if (!hasHierarchy) {
				if (dirtyAll) {
					auto all = registry.view<Transform2DComponent>();
					for (auto [entity, transform] : all.each()) {
						ProcessRootTransform(registry, entity, transform, state->Stats, adapter);
					}
				}
				else {
					for (EntityHandle entity : dirtyTransforms) {
						ProcessRootTransform(registry, entity, state->Stats, adapter);
					}
				}
				return;
			}

			if (!dirtyAll) {
				state->Roots.insert(state->Roots.end(), dirtyTransforms.begin(), dirtyTransforms.end());
				PropagateDirtySubtrees(registry, *state, adapter);
				return;
			}

			auto orphanRoots = registry.view<Transform2DComponent>(entt::exclude<HierarchyComponent>);
			for (auto [entity, transform] : orphanRoots.each()) {
				ProcessOrphan(registry, entity, transform, state->Stats, adapter);
			}

			const HierarchyPools pools{ registry };
			auto parented = registry.view<Transform2DComponent, HierarchyComponent>();
			for (auto entity : parented) {
				// Below a parent without a Transform2D the entity is a transform root of its own.
				if (const EntityHandle parent = parented.get<HierarchyComponent>(entity).Parent;
					parent != entt::null && pools.Transforms.contains(parent)) {
					continue;
				}
				ProcessSubtree(pools, entity, nullptr, 0, state->Stats, adapter);
			}
		}
	}

	void TransformHierarchySystem::Awake(Scene& scene) {
		// One-shot at scene awake so post-load world values are valid for
		// scripts' Awake/Start hooks.
		Propagate(scene);
	}

	void TransformHierarchySystem::Update(Scene& scene) {
		Propagate(scene);
	}

	void TransformHierarchySystem::OnPreRender(Scene& scene) {
		// Pre-render runs in both edit and play modes (Update is gated by play
		// mode), so this is the hook that keeps children visually following a
		// parent dragged in the inspector while the scene isn't ticking.
		Propagate(scene);
	}

	void TransformHierarchySystem::Propagate(Scene& scene) {
		std::vector<EntityHandle> dirty;
		RunPropagation(scene, dirty);
		// Recycle the consumed buffer only if propagation didn't queue fresh changes.
		if (scene.m_DirtyTransformEntities.empty() && dirty.capacity() > scene.m_DirtyTransformEntities.capacity()) {
			dirty.clear();
			dirty.swap(scene.m_DirtyTransformEntities);
		}
	}

	Transform2DPropagationStats TransformHierarchySystem::GetLastPropagationStats(const Scene& scene) {
		const auto* state = scene.GetRegistry().ctx().find<PropagationState>();
		return state ? state->Stats : Transform2DPropagationStats{};
	}
}

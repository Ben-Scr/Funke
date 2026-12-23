#pragma once

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Scene/Scene.hpp"
#include "Systems/TransformHierarchySystem.hpp"

#include <optional>
#include <vector>

namespace Funke::ScriptTransform2D {
	inline Transform2DComponent ComputeWorldTransform2D(const Scene& scene, EntityHandle entity)
	{
		const auto& registry = scene.GetRegistry();
		const auto* adapter = registry.ctx().find<Transform2DExternalAdapter>();
		std::vector<const Transform2DComponent*> ancestors;
		Transform2DComponent world;
		for (int depth = 0; depth < 1024 && registry.valid(entity); ++depth) {
			const auto* transform = registry.try_get<Transform2DComponent>(entity);
			if (!transform) break;
			// A clean physics body owns its world pose independently of its ancestors.
			if (!transform->IsDirty() && adapter && adapter->GetState
				&& adapter->GetState(registry, entity).OwnsWorldTransform) {
				world.Position = transform->Position;
				world.Rotation = transform->Rotation;
				world.Scale = transform->Scale;
				break;
			}
			ancestors.push_back(transform);
			const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
			entity = hierarchy ? hierarchy->Parent : entt::null;
		}
		for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
			world.Position = world.TransformPoint((*it)->LocalPosition);
			world.Rotation += (*it)->LocalRotation;
			world.Scale = { world.Scale.x * (*it)->LocalScale.x, world.Scale.y * (*it)->LocalScale.y };
		}
		return world;
	}

	// The stored world pose is the last hierarchy pass's: a child spawned since then (its OnAwake or OnStart) or below
	// a parent moved since then has to be composed. Reads and writes must agree, or `Position += step` drifts.
	inline Transform2DComponent GetCurrentWorld(const Scene& scene, EntityHandle handle, const Transform2DComponent& transform)
	{
		if (!scene.HasDirtyTransforms()) return transform;
		const auto* hierarchy = scene.GetRegistry().try_get<HierarchyComponent>(handle);
		const bool root = !hierarchy || hierarchy->Parent == entt::null;
		return root && !transform.IsDirty() ? transform : ComputeWorldTransform2D(scene, handle);
	}

	inline std::optional<Transform2DComponent> GetParentTransform(const Scene& scene, EntityHandle handle)
	{
		const auto& registry = scene.GetRegistry();
		const auto* hierarchy = registry.try_get<HierarchyComponent>(handle);
		if (!hierarchy || hierarchy->Parent == entt::null || !registry.valid(hierarchy->Parent)) return std::nullopt;
		const auto* parent = registry.try_get<Transform2DComponent>(hierarchy->Parent);
		return parent ? std::optional(GetCurrentWorld(scene, hierarchy->Parent, *parent)) : std::nullopt;
	}

	inline Vec2 WorldPositionToLocal(const Transform2DComponent* parent, const Vec2& worldPosition)
	{
		if (!parent) return worldPosition;
		Vec2 local = Rotate(worldPosition - parent->Position, -parent->Rotation);
		if (std::abs(parent->Scale.x) > 0.00001f) local.x /= parent->Scale.x;
		if (std::abs(parent->Scale.y) > 0.00001f) local.y /= parent->Scale.y;
		return local;
	}

	inline void SetWorldPosition(Scene& scene, EntityHandle handle, Transform2DComponent& transform, const Vec2& position)
	{
		const auto parent = GetParentTransform(scene, handle);
		transform.LocalPosition = WorldPositionToLocal(parent ? &*parent : nullptr, position);
		transform.Position = position;
		transform.MarkDirty();
	}
}

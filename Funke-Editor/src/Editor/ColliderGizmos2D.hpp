#pragma once
#include "Core/EngineModules.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Scene/Scene.hpp"
#include "Graphics/Gizmo.hpp"
#include "Math/VectorMath.hpp"

namespace Funke {
	inline void DrawColliderGizmos2D(Scene& scene, EntityHandle entity, const Color& color) {
		if (!EngineModules::IsActive(EngineModule::Physics2D) || !scene.HasComponent<Transform2DComponent>(entity)) return;
		const auto& transform = scene.GetComponent<Transform2DComponent>(entity);
		const auto previous = Gizmo::GetColor();
		const auto width = Gizmo::GetLineWidth();
		if (scene.HasComponent<BoxCollider2DComponent>(entity)) {
			auto& collider = scene.GetComponent<BoxCollider2DComponent>(entity);
			// Detached prefab scenes have no live Box2D shape; use the authored size for their gizmos.
			const Vec2 localScale = collider.GetLocalScale(scene);
			const Vec2 worldSize = collider.IsValid()
				? collider.GetScale()
				: Vec2{ transform.Scale.x * localScale.x, transform.Scale.y * localScale.y };
			if (worldSize.x != 0.0f && worldSize.y != 0.0f) {
				const Vec2 center = transform.Position + Vector::Rotated(collider.GetCenter(), transform.Rotation);
				Gizmo::SetColor(color);
				Gizmo::SetLineWidth(2.0f);
				Gizmo::DrawWireSquare(center, worldSize, transform.GetRotationDegrees());
			}
		}

		if (scene.HasComponent<CircleCollider2DComponent>(entity)) {
			auto& collider = scene.GetComponent<CircleCollider2DComponent>(entity);
			// Detached prefab-edit scene: no live shape â†’ GetRadius() is 0. Fall back to
			// the authored logical radius scaled by the larger transform axis (matches
			// CircleCollider2DComponent::ComputeWorldRadius).
			const float worldRadius = collider.IsValid()
				? collider.GetRadius()
				: collider.GetLocalRadius(scene) * std::max(std::abs(transform.Scale.x), std::abs(transform.Scale.y));
			if (worldRadius > 0.0f) {
				const Vec2 center = transform.Position + Vector::Rotated(collider.GetCenter(), transform.Rotation);
				Gizmo::SetColor(color);
				Gizmo::SetLineWidth(2.0f);
				Gizmo::DrawWireCircle(center, worldRadius);
			}
		}

		if (scene.HasComponent<PolygonCollider2DComponent>(entity)) {
			auto& collider = scene.GetComponent<PolygonCollider2DComponent>(entity);
			// A live shape gives its convex pieces in entity-local space; a detached
			// prefab-edit scene has none, so decompose the authored paths the same way.
			std::vector<std::vector<Vec2>> pieces = collider.GetShapePolygons();
			if (pieces.empty()) pieces = collider.ComputeLocalPieces(transform.Scale);
			Gizmo::SetColor(color);
			Gizmo::SetLineWidth(2.0f);
			const float rot = transform.Rotation;
			for (const std::vector<Vec2>& worldPoints : pieces) {
				if (worldPoints.size() < 3) continue;
				for (size_t i = 0; i < worldPoints.size(); ++i) {
					const Vec2 a = transform.Position + Vector::Rotated(worldPoints[i], rot);
					const Vec2 b = transform.Position + Vector::Rotated(worldPoints[(i + 1) % worldPoints.size()], rot);
					Gizmo::DrawLine(a, b);
				}
			}
		}

		Gizmo::SetLineWidth(width);
		Gizmo::SetColor(previous);
	}
}

#pragma once
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Graphics/Gizmo.hpp"
#include "Math/VectorMath.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <glm/trigonometric.hpp>

namespace Funke::Viewport2D {
	inline bool HasParticleSystem(Scene& scene, EntityHandle entity) {
		return entity != entt::null && scene.IsValid(entity)
			&& (scene.HasComponent<ParticleSystem2DComponent>(entity) || scene.HasComponent<ParticleSystem3DComponent>(entity));
	}

	// Calls fn with whichever particle component the entity has (2D and 3D conflict, so at most one).
	template <typename TFn>
	void WithParticleSystem(Scene& scene, EntityHandle entity, TFn&& fn) {
		if (!HasParticleSystem(scene, entity)) return;
		if (scene.HasComponent<ParticleSystem2DComponent>(entity)) fn(scene.GetComponent<ParticleSystem2DComponent>(entity));
		else fn(scene.GetComponent<ParticleSystem3DComponent>(entity));
	}

	inline void DrawEmitter(Scene& scene, EntityHandle id, const Transform2DComponent& transform, Color tint) {
		if (scene.HasComponent<ParticleSystem2DComponent>(id)) {
			auto& particleSystem = scene.GetComponent<ParticleSystem2DComponent>(id);
			Gizmo::SetColor(tint);
			Gizmo::SetLineWidth(2.0f);

			std::visit([&](auto&& shape) {
				using T = std::decay_t<decltype(shape)>;
				if constexpr (std::is_same_v<T, ParticleSystem2DComponent::CircleParams>) {
					const float radius = shape.Radius * std::max(std::abs(transform.Scale.x), std::abs(transform.Scale.y));
					const float arc = std::clamp(shape.Arc, 0.0f, 360.0f);
					if (arc >= 359.999f) {
						Gizmo::DrawWireCircle(transform.Position, radius);
					}
					else {
						// Sector matching the emission range: sweep `arc` degrees from the
						// entity's local +X (rotated by its rotation), plus the bounding radii.
						const Vec2 center = transform.Position;
						const float base = transform.Rotation;
						const float sweep = arc * 0.01745329252f;
						const int segments = std::max(2, static_cast<int>(arc / 6.0f) + 1);
						Vec2 prev = center + Vector::FromAngle(base) * radius;
						Gizmo::DrawLine(center, prev);
						for (int seg = 1; seg <= segments; ++seg) {
							const float a = base + sweep * (static_cast<float>(seg) / static_cast<float>(segments));
							const Vec2 cur = center + Vector::FromAngle(a) * radius;
							Gizmo::DrawLine(prev, cur);
							prev = cur;
						}
						Gizmo::DrawLine(center, prev);
					}
				}
				else if constexpr (std::is_same_v<T, ParticleSystem2DComponent::SquareParams>) {
					const Vec2 size(
						std::abs(shape.HalfExtends.x * transform.Scale.x) * 2.0f,
						std::abs(shape.HalfExtends.y * transform.Scale.y) * 2.0f);
					Gizmo::DrawWireSquare(transform.Position, size, transform.GetRotationDegrees());
				}
				else if constexpr (std::is_same_v<T, ParticleSystem2DComponent::EdgeParams>) {
					const float halfLength = shape.Length * 0.5f;
					Gizmo::DrawLine(
						transform.TransformPoint(Vec2{ -halfLength, 0.0f }),
						transform.TransformPoint(Vec2{ halfLength, 0.0f }));
				}
			}, particleSystem.Shape);

			Vec2 moveDirection = particleSystem.ParticleSettings.MoveDirection;
			if (Vector::LengthSquared(moveDirection) < 0.0001f) {
				moveDirection = Vector::Up();
			}
			moveDirection = Vector::Normalized(Vector::Rotated(moveDirection, transform.Rotation));
			const float indicatorLength = std::max(0.75f, std::max(std::abs(transform.Scale.x), std::abs(transform.Scale.y)));
			Gizmo::DrawLine(transform.Position, transform.Position + moveDirection * indicatorLength);
		}
	}

	inline void DrawRect(Scene& scene, EntityHandle id, bool componentGizmosEnabled, float worldPerScreenPx,
		Color rectColor, Color marginColor, std::array<Vec2, 4>* handles = nullptr) {
		// Layout is refreshed once up front by DrawEditorComponentGizmos (before
		// the selection walk), so the resolved corners read below are current.
		auto& rect = scene.GetComponent<RectTransform2DComponent>(id);

		// Mirror RenderSceneIntoFBO's uiInWorldSpace=true scale so the outline lands on the rendered widget.
		const float worldScale = GuiRenderer::ComputeWorldUIPixelScale();

		const Vec2 bl = rect.GetBottomLeft();
		const Vec2 tr = rect.GetTopRight();
		const Vec2 pivot = rect.ResolvedValid ? rect.ResolvedPivot
			: Vec2{ (bl.x + tr.x) * 0.5f, (bl.y + tr.y) * 0.5f };

		Vec2 corners[4] = {
			Vec2{ bl.x * worldScale, bl.y * worldScale },
			Vec2{ tr.x * worldScale, bl.y * worldScale },
			Vec2{ tr.x * worldScale, tr.y * worldScale },
			Vec2{ bl.x * worldScale, tr.y * worldScale },
		};

		// Rotate around the resolved pivot (in world units now) so
		// non-centered pivots match what the renderer draws.
		if (rect.Rotation != 0.0f) {
			const Vec2 worldPivot{ pivot.x * worldScale, pivot.y * worldScale };
			for (int i = 0; i < 4; ++i) {
				corners[i] = worldPivot + Vector::Rotated(corners[i] - worldPivot, rect.Rotation);
			}
		}

		Gizmo::SetColor(rectColor);
		Gizmo::SetLineWidth(2.0f);
		Gizmo::DrawLine(corners[0], corners[1]);
		Gizmo::DrawLine(corners[1], corners[2]);
		Gizmo::DrawLine(corners[2], corners[3]);
		Gizmo::DrawLine(corners[3], corners[0]);
		// Resize grips are drawn by the Bounds (Rect) tool during the interaction pass,
		// so they only appear in that mode. This block just draws the selection outline.

		if (componentGizmosEnabled && scene.HasComponent<TextRendererComponent>(id)) {
			const auto& text = scene.GetComponent<TextRendererComponent>(id);

			const float marginScale = worldScale * std::max(0.01f, std::abs(rect.Scale.x));
			const float ml = text.Margin.x * marginScale;
			const float mt = text.Margin.y * marginScale;
			const float mr = text.Margin.z * marginScale;
			const float mb = text.Margin.w * marginScale;

			// Work in unrotated space so margin offsets stay axis-aligned in the rect's local frame (Margin.x insets along local +X regardless of rotation), then rotate the result.
			const Vec2 innerBL{ bl.x * worldScale + ml, bl.y * worldScale + mb };
			const Vec2 innerTR{ tr.x * worldScale - mr, tr.y * worldScale - mt };
			Vec2 inner[4] = {
				Vec2{ innerBL.x, innerBL.y },
				Vec2{ innerTR.x, innerBL.y },
				Vec2{ innerTR.x, innerTR.y },
				Vec2{ innerBL.x, innerTR.y },
			};
			if (rect.Rotation != 0.0f) {
				const Vec2 worldPivot{ pivot.x * worldScale, pivot.y * worldScale };
				for (int i = 0; i < 4; ++i) {
					inner[i] = worldPivot + Vector::Rotated(inner[i] - worldPivot, rect.Rotation);
				}
			}

			Gizmo::SetColor(marginColor);
			Gizmo::SetLineWidth(1.0f);
			Gizmo::DrawLine(inner[0], inner[1]);
			Gizmo::DrawLine(inner[1], inner[2]);
			Gizmo::DrawLine(inner[2], inner[3]);
			Gizmo::DrawLine(inner[3], inner[0]);

			const float handleHalf = 5.0f * worldPerScreenPx;
			const Vec2 handleSize{ handleHalf * 2.0f, handleHalf * 2.0f };
			const float rectRotDeg = glm::degrees(rect.Rotation);

			const Vec2 midL{ (inner[0].x + inner[3].x) * 0.5f, (inner[0].y + inner[3].y) * 0.5f };
			const Vec2 midR{ (inner[1].x + inner[2].x) * 0.5f, (inner[1].y + inner[2].y) * 0.5f };
			const Vec2 midB{ (inner[0].x + inner[1].x) * 0.5f, (inner[0].y + inner[1].y) * 0.5f };
			const Vec2 midT{ (inner[2].x + inner[3].x) * 0.5f, (inner[2].y + inner[3].y) * 0.5f };
			if (handles) *handles = { midL, midT, midR, midB };
			Gizmo::DrawWireSquare(midL, handleSize, rectRotDeg);
			Gizmo::DrawWireSquare(midR, handleSize, rectRotDeg);
			Gizmo::DrawWireSquare(midB, handleSize, rectRotDeg);
			Gizmo::DrawWireSquare(midT, handleSize, rectRotDeg);
		}
	}
}

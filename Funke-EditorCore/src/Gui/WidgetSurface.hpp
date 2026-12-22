#pragma once
#include "Gui/ScreenOverlay.hpp"
#include "Scene/Scene.hpp"
#include "Systems/UILayoutSystem.hpp"
#include <glm/glm.hpp>

namespace Funke {
	struct WidgetSurface {
		Vec2 Origin, Size;
		float Width, Height;
		bool World;
		glm::mat4 Matrix{ 1.f };

		bool Map(Scene& scene, ScreenOverlay& layer, Vec2 mouse, Vec2& cursor) {
			if (Size.x <= 0 || Size.y <= 0 || !layer.DesignSize(Width, Height) || Width <= 0 || Height <= 0) return false;
			const float u = (mouse.x - Origin.x) / Size.x, v = (mouse.y - Origin.y) / Size.y;
			if (!World) { cursor = { u * Width, v * Height }; return true; }
			glm::mat4 vp;
			if (!WorldUI::CameraViewProjection(scene, Size.x / Size.y, vp)) return false;
			Matrix = vp * WorldUI::CanvasToWorld(scene.GetRegistry(), layer.WorldRoot);
			if (!WorldUI::ProjectPointer(Matrix, { 2 * u - 1, 1 - 2 * v }, cursor)) return false;
			cursor = { cursor.x + Width * .5f, Height * .5f - cursor.y };
			return true;
		}

		bool Point(float x, float y, Vec2& result) const {
			float u = x / Width, v = y / Height;
			if (World) {
				const auto p = Matrix * glm::vec4(x - Width * .5f, Height * .5f - y, 0, 1);
				if (p.w < 1e-6f) return false;
				u = .5f + .5f * p.x / p.w;
				v = .5f - .5f * p.y / p.w;
			}
			result = { Origin.x + u * Size.x, Origin.y + v * Size.y };
			return true;
		}
	};
}

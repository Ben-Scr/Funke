#pragma once
#include "FunkeUI.hpp"
#include "Core/Platform/Accessibility.hpp"
#include "Gui/ScreenOverlay.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace Funke::UI {
	// Clip before dividing by w. A panel intersecting the camera plane can have visible
	// pixels even when none of its original corners are inside the viewport.
	inline bool ProjectWidget(const OverlayPresentation& pass, float width, float height, Rect bounds,
		Rect& result, Platform::AccessibleShape& shape) {
		if (!(bounds.Width > 0 && bounds.Height > 0 && pass.Width > 0 && pass.Height > 0)) return false;
		const float left = bounds.X - width * .5f, right = left + bounds.Width;
		const float top = height * .5f - bounds.Y, bottom = top - bounds.Height;
		const auto& matrix = pass.CanvasToClip;
		std::array<glm::vec4, 12> a, b;
		a[0] = matrix * glm::vec4(left, top, 0, 1);
		a[1] = matrix * glm::vec4(right, top, 0, 1);
		a[2] = matrix * glm::vec4(right, bottom, 0, 1);
		a[3] = matrix * glm::vec4(left, bottom, 0, 1);
		auto* input = a.data();
		auto* output = b.data();
		int count = 4;
		auto clip = [&](auto distance) {
			int n = 0;
			glm::vec4 prev = input[count - 1];
			float d = distance(prev);
			for (int i = 0; i < count; ++i) {
				const glm::vec4 p = input[i];
				const float next = distance(p);
				if (!std::isfinite(next)) return false;
				if ((d < 0) != (next < 0)) output[n++] = prev + (p - prev) * (d / (d - next));
				if (next >= 0) output[n++] = p;
				d = next;
				prev = p;
			}
			std::swap(input, output);
			count = n;
			return n >= 3;
		};
		if (!clip([](auto p) { return p.w - 1e-6f; }) ||
			!clip([](auto p) { return p.z; }) || !clip([](auto p) { return p.w - p.z; }) ||
			!clip([](auto p) { return p.w + p.x; }) || !clip([](auto p) { return p.w - p.x; }) ||
			!clip([](auto p) { return p.w + p.y; }) || !clip([](auto p) { return p.w - p.y; })) return false;

		float x0 = float(pass.Width), x1 = 0, y0 = float(pass.Height), y1 = 0;
		double area = 0;
		shape = {};
		shape.Count = uint32_t(count);
		for (int i = 0; i < count; ++i) {
			const auto p = input[i];
			const float x = pass.Width * std::clamp(.5f + .5f * p.x / p.w, 0.f, 1.f);
			const float y = pass.Height * std::clamp(.5f - .5f * p.y / p.w, 0.f, 1.f);
			if (!std::isfinite(x) || !std::isfinite(y)) return false;
			x0 = std::min(x0, x); x1 = std::max(x1, x);
			y0 = std::min(y0, y); y1 = std::max(y1, y);
			shape.Points[i] = { pass.X + x, pass.Y + y };
			if (i >= 2) {
				const auto& origin = shape.Points[0];
				const auto& prev = shape.Points[i - 1];
				area += double(prev.X - origin.X) * (pass.Y + y - origin.Y) - double(prev.Y - origin.Y) * (pass.X + x - origin.X);
			}
		}
		if (std::abs(area) < 1e-4 || x1 <= x0 || y1 <= y0) return false;
		result = { pass.X + x0, pass.Y + y0, x1 - x0, y1 - y0 };
		return true;
	}
}

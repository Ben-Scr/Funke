#pragma once

#include "FunkeUI.hpp"
#include <algorithm>
#include <cmath>

namespace Funke::UI::RoundedPixels {
	// Match the edges of the solid strips and the texel grid of all four corners.
	inline Rect Snap(Rect b) {
		const float x = std::round(b.X), y = std::round(b.Y);
		return { x, y, std::round(b.X + b.Width) - x, std::round(b.Y + b.Height) - y };
	}

	// Pixel coordinates from the outside of one corner. Only boundary pixels need integration.
	inline float Coverage(int x, int y, int radius) {
		if (x < 0 || y < 0) return 0;
		if (x >= radius || y >= radius) return 1;
		const int u = radius - 1 - std::max(x, y), v = radius - 1 - std::min(x, y);
		const int squared = radius * radius;
		if (u * u + v * v >= squared) return 0;
		if ((u + 1) * (u + 1) + (v + 1) * (v + 1) <= squared) return 1;

		// Integrate along the shallower arc so exchanging x and y gives identical coverage.
		constexpr int samples = 8;
		float area = 0;
		for (int i = 0; i < samples; ++i) {
			const float t = u + (i + .5f) / samples;
			area += std::clamp(std::sqrt(squared - t * t) - v, 0.f, 1.f);
		}
		return area / samples;
	}
}

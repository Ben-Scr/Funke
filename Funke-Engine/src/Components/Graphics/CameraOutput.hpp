#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Funke {
	enum class CameraTarget : uint8_t { Automatic, Screen, Texture };
	enum class CameraClear : uint8_t { Background, Transparent };

	struct CameraPixels {
		int X = 0, Y = 0, Width = 0, Height = 0;
		bool Contains(float x, float y) const {
			return x >= X && y >= Y && x < X + Width && y < Y + Height;
		}
	};

	struct CameraOutput {
		CameraTarget Target = CameraTarget::Automatic;
		CameraClear Clear = CameraClear::Background;
		int Order = 0;
		float X = 0, Y = 0, Width = 1, Height = 1;

		bool operator==(const CameraOutput&) const = default;

		// Round shared edges instead of independent sizes so odd resolutions have no seam.
		CameraPixels Pixels(int width, int height) const {
			if (width <= 0 || height <= 0) return {};
			if (Target == CameraTarget::Automatic) return { 0, 0, width, height };
			if (!std::isfinite(X) || !std::isfinite(Y) || !std::isfinite(Width) || !std::isfinite(Height)
				|| Width <= 0 || Height <= 0) return {};
			auto edge = [](float t, int size) {
				return static_cast<int>(std::round(std::clamp<double>(t, 0, 1) * size));
			};
			const int x = edge(X, width), y = edge(Y, height);
			return { Target == CameraTarget::Texture ? 0 : x, Target == CameraTarget::Texture ? 0 : y,
				edge(X + Width, width) - x, edge(Y + Height, height) - y };
		}
	};
}

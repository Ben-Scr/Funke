#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Funke {

	// 9-slice mapping of a UI mask image, so the mask clips by the image as drawn instead of the stretched texture.
	// Per axis: where the borders end in the mask rect and in the sprite's UV range, as 0..1 fractions. Y runs from
	// the top edge, like V. Travels to the GPU as unorm16 pairs; all zero = plain stretch.
	struct MaskSlice {
		std::uint32_t Packed[4]{ 0u, 0u, 0u, 0u };

		bool IsActive() const { return (Packed[0] | Packed[1] | Packed[2] | Packed[3]) != 0u; }
	};

	struct MaskSliceAxis {
		float Rect0 = 0.0f;
		float Rect1 = 1.0f;
		float Uv0 = 0.0f;
		float Uv1 = 1.0f;
	};

	// Matches WGSL pack2x16unorm: `low` in bits 0..15.
	inline std::uint32_t PackUnorm16Pair(float low, float high) {
		const auto quantize = [](float v) {
			return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535.0f));
		};
		return quantize(low) | (quantize(high) << 16);
	}

	inline MaskSlice PackMaskSlice(const MaskSliceAxis& x, const MaskSliceAxis& yFromTop) {
		MaskSlice slice;
		slice.Packed[0] = PackUnorm16Pair(x.Rect0, x.Rect1);
		slice.Packed[1] = PackUnorm16Pair(x.Uv0, x.Uv1);
		slice.Packed[2] = PackUnorm16Pair(yFromTop.Rect0, yFromTop.Rect1);
		slice.Packed[3] = PackUnorm16Pair(yFromTop.Uv0, yFromTop.Uv1);
		return slice;
	}

	// CPU twin of fnk_maskSliceAxis in the UI shaders: rect fraction t -> fraction of the sprite's UV range.
	inline float RemapMaskSliceAxis(float t, const MaskSliceAxis& axis) {
		if (t < axis.Rect0) return axis.Rect0 > 0.0f ? t / axis.Rect0 * axis.Uv0 : 0.0f;
		if (t > axis.Rect1) {
			return axis.Rect1 < 1.0f ? axis.Uv1 + (t - axis.Rect1) / (1.0f - axis.Rect1) * (1.0f - axis.Uv1) : 1.0f;
		}
		return axis.Rect1 > axis.Rect0
			? axis.Uv0 + (t - axis.Rect0) / (axis.Rect1 - axis.Rect0) * (axis.Uv1 - axis.Uv0)
			: axis.Uv0;
	}

}

#pragma once

// WGSL twin of RemapMaskSliceAxis (Graphics/MaskSlice.hpp), shared by the sprite, text and custom Sprite2D shaders.
// A macro so the shaders can splice it into their raw string literals.
#define FUNKE_MASK_SLICE_WGSL R"WGSL(
fn fnk_maskSliceAxis(t: f32, rect: vec2<f32>, uv: vec2<f32>) -> f32 {
	if (t < rect.x) {
		return select(0.0, t / rect.x * uv.x, rect.x > 0.0);
	}
	if (t > rect.y) {
		return select(1.0, uv.y + (t - rect.y) / (1.0 - rect.y) * (1.0 - uv.y), rect.y < 1.0);
	}
	return select(uv.x, uv.x + (t - rect.x) / (rect.y - rect.x) * (uv.y - uv.x), rect.y > rect.x);
}

// mask01 is y-up within the mask rect; returns the sample point in the mask's UV rect.
fn fnk_maskSampleUv(mask01: vec2<f32>, maskUv: vec4<f32>, slice: vec4<u32>) -> vec2<f32> {
	var f = vec2<f32>(mask01.x, 1.0 - mask01.y);
	if (any(slice != vec4<u32>(0u))) {
		f = vec2<f32>(
			fnk_maskSliceAxis(f.x, unpack2x16unorm(slice.x), unpack2x16unorm(slice.y)),
			fnk_maskSliceAxis(f.y, unpack2x16unorm(slice.z), unpack2x16unorm(slice.w)));
	}
	return vec2<f32>(mix(maskUv.x, maskUv.z, f.x), mix(maskUv.y, maskUv.w, f.y));
}
)WGSL"

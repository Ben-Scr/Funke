#pragma once

namespace Funke::BuiltInShaders {
#define FUNKE_POST_TONE_CURVE_WGSL R"WGSL(
// Converts an HDR scene (display colour, above white as multiples of it) to exposed radiance and back.
// mode: 10 + ToneMappingMode, 0 when the scene holds plain display colour.
fn postWhite(mode: f32) -> f32 {
	return select(7.2417, 1.0, mode < 10.5);
}

fn postToRadiance(shown: vec3<f32>, mode: f32) -> vec3<f32> {
	let s = max(shown, vec3<f32>(0.0));
	let c = select(pow((s + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4)), s / 12.92, s <= vec3<f32>(0.04045));
	if (mode < 10.5) { return c; }
	if (mode < 11.5) {
		let y = min(c, vec3<f32>(0.9985));
		return y / (vec3<f32>(1.0) - y);
	}
	let y = min(c, vec3<f32>(1.0));
	let a = vec3<f32>(2.51) - 2.43 * y;
	let b = vec3<f32>(0.03) - 0.59 * y;
	let radiance = (-b + sqrt(max(b * b + 0.56 * a * y, vec3<f32>(0.0)))) / (2.0 * a);
	return select(radiance, c * 7.2417, c > vec3<f32>(1.0));
}

fn postToDisplay(radiance: vec3<f32>, mode: f32) -> vec3<f32> {
	var c = radiance;
	if (mode > 11.5) { c = (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
	else if (mode > 10.5) { c = c / (vec3<f32>(1.0) + c); }
	c = clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
	return select(1.055 * pow(c, vec3<f32>(1.0 / 2.4)) - vec3<f32>(0.055), c * 12.92, c <= vec3<f32>(0.0031308));
}
)WGSL"

	inline constexpr const char* k_PostToneCurveWGSL = FUNKE_POST_TONE_CURVE_WGSL;

	inline constexpr const char* k_PostBlitWGSL = R"WGSL(
@group(0) @binding(0) var t_src: texture_2d<f32>;
@group(0) @binding(1) var s_src: sampler;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	// Fullscreen triangle covering the viewport. Vertices in NDC:
	//   idx 0 -> (-1, -1)    uv (0, 1)
	//   idx 1 -> ( 3, -1)    uv (2, 1)
	//   idx 2 -> (-1,  3)    uv (0, -1)
	// The triangle extends past the clip rect; the rasterizer discards
	// the off-screen pixels. One triangle instead of a quad's two means
	// no diagonal seam where the two halves meet.
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0),
		vec2<f32>( 3.0, -1.0),
		vec2<f32>(-1.0,  3.0),
	);
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0),
		vec2<f32>(2.0, 1.0),
		vec2<f32>(0.0, -1.0),
	);
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	return textureSample(t_src, s_src, in.uv);
}
)WGSL";

		// Bloom: threshold extract at half-res, then H and V blur; postcomposite adds it to the scene.
		// Threshold extract â€” Uniform: { threshold, HDR tone mapping mode (0 = off), _, _ }.
	inline constexpr const char* k_PostBloomThresholdWGSL = FUNKE_POST_TONE_CURVE_WGSL R"WGSL(
struct Params { p: vec4<f32>, };
@group(0) @binding(0) var t_src: texture_2d<f32>;
@group(0) @binding(1) var s_src: sampler;
@group(0) @binding(2) var<uniform> u: Params;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0), vec2<f32>( 3.0, -1.0), vec2<f32>(-1.0,  3.0));
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

fn luma(c: vec3<f32>) -> f32 {
	return dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	var scene = textureSample(t_src, s_src, in.uv).rgb;
	var threshold = u.p.x;
	if (u.p.y > 9.5) {
		// In multiples of display white. The threshold picks the same pixels as without HDR; above 1 it counts in whites.
		scene = postToRadiance(scene, u.p.y) / postWhite(u.p.y);
		if (threshold < 1.0) { threshold = postToRadiance(vec3<f32>(threshold), u.p.y).x / postWhite(u.p.y); }
	}
	let l = luma(scene);
	// Soft-knee threshold. The /0.5 keeps the falloff narrow enough
	// that a pixel only slightly over threshold contributes a small
	// fraction (avoids a hard binary cutoff).
	let excess = max(l - threshold, 0.0);
	let knee = excess / (excess + 0.5);
	return vec4<f32>(scene * knee, 1.0);
}
)WGSL";

		// Shared H/V kernel; weights are normalized on the CPU, see BlurUniforms.
	inline constexpr const char* k_PostBloomBlurWGSL = R"WGSL(
struct Params { p: vec4<f32>, taps: array<vec4<f32>, 17>, };
@group(0) @binding(0) var t_src: texture_2d<f32>;
@group(0) @binding(1) var s_src: sampler;
@group(0) @binding(2) var<uniform> u: Params;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0), vec2<f32>( 3.0, -1.0), vec2<f32>(-1.0,  3.0));
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	let step = u.p.xy * u.p.z;
	let half_k = u32(clamp(u.p.w, 1.0, 16.0));
	var result = textureSample(t_src, s_src, in.uv).rgb * u.taps[0].x;
	for (var i = 1u; i <= half_k; i = i + 1u) {
		let tap = u.taps[i].xy;
		let offset = step * tap.y;
		let positive = textureSample(t_src, s_src, in.uv + offset).rgb;
		let negative = textureSample(t_src, s_src, in.uv - offset).rgb;
		result = result + (positive + negative) * tap.x;
	}
	return vec4<f32>(result, 1.0);
}
)WGSL";

		// Bloom level to level. p.xy = fetch distance in UV for a downsample, zero for an upsample.
		// The four fetches weight texels 1-3-3-1 per axis, so a small light moves smoothly instead of texel by texel.
	inline constexpr const char* k_PostBloomResampleWGSL = R"WGSL(
struct Params { p: vec4<f32>, };
@group(0) @binding(0) var t_src: texture_2d<f32>;
@group(0) @binding(1) var s_src: sampler;
@group(0) @binding(2) var<uniform> u: Params;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0), vec2<f32>( 3.0, -1.0), vec2<f32>(-1.0,  3.0));
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	if (u.p.x == 0.0) { return textureSampleLevel(t_src, s_src, in.uv, 0.0); }
	let d = u.p.xy;
	let sum = textureSampleLevel(t_src, s_src, in.uv + d, 0.0).rgb
		+ textureSampleLevel(t_src, s_src, in.uv - d, 0.0).rgb
		+ textureSampleLevel(t_src, s_src, in.uv + vec2<f32>(d.x, -d.y), 0.0).rgb
		+ textureSampleLevel(t_src, s_src, in.uv + vec2<f32>(-d.x, d.y), 0.0).rgb;
	return vec4<f32>(sum * 0.25, 1.0);
}
)WGSL";

		// Every per-pixel effect in one full-screen pass: bloom composite, color grading, lens distortion,
		// chromatic aberration, vignette and grain, in the order the effect list runs them. Bindings:
		// scene@0, sampler@1, bloom@2 (the scene again when bloom is off), uniform@3.
	inline constexpr const char* k_PostCompositeWGSL = FUNKE_POST_TONE_CURVE_WGSL R"WGSL(
struct Params {
	flags0:          vec4<f32>,  // bloom, colorGrading, lens, chromatic
	flags1:          vec4<f32>,  // vignette, grain, time, aspect
	bloom:           vec4<f32>,  // tint rgb (premultiplied by tint alpha), intensity
	cgFilter:        vec4<f32>,
	cgExposureCS:    vec4<f32>,  // exposure, contrast, saturation
	cgTempTint:      vec4<f32>,
	lens:            vec4<f32>,  // intensity, scale, center
	chroma:          vec4<f32>,  // intensity, HDR tone mapping mode (0 = off)
	vigColor:        vec4<f32>,
	vigCenterSmooth: vec4<f32>,  // center, intensity, smoothness
	vigRound:        vec4<f32>,  // roundness
	grain:           vec4<f32>,  // intensity, size, colored
};
@group(0) @binding(0) var t_scene: texture_2d<f32>;
@group(0) @binding(1) var s_lin:   sampler;
@group(0) @binding(2) var t_bloom: texture_2d<f32>;
@group(0) @binding(3) var<uniform> u: Params;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0), vec2<f32>( 3.0, -1.0), vec2<f32>(-1.0,  3.0));
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

fn grade(c_in: vec3<f32>) -> vec3<f32> {
	// Exposure (stops), color filter, then a cheap temperature/tint shift.
	var c = c_in * exp2(u.cgExposureCS.x) * u.cgFilter.rgb;
	c.r = c.r + u.cgTempTint.x * 0.1;
	c.b = c.b - u.cgTempTint.x * 0.1;
	c.g = c.g + u.cgTempTint.y * 0.1;
	c = max(c, vec3<f32>(0.0));
	// Contrast around mid grey, then saturation towards Rec.709 luma.
	c = max((c - 0.5) * u.cgExposureCS.y + 0.5, vec3<f32>(0.0));
	let luma = dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
	return mix(vec3<f32>(luma), c, u.cgExposureCS.z);
}

// The image the effects before chromatic aberration produce at p: scene + bloom, graded, lens-warped.
fn shade(p: vec2<f32>) -> vec4<f32> {
	var uv = p;
	var edge = 1.0;
	if (u.flags0.z > 0.5) {
		// Polynomial distortion; > 0 barrel, < 0 pincushion. Samples past the frame fade to black.
		let center = u.lens.zw;
		let d = p - center;
		let warped = d * (1.0 + u.lens.x * dot(d, d) * 2.0);
		let src_uv = center + warped / max(u.lens.y, 0.001);
		let edge_d = min(min(src_uv.x, 1.0 - src_uv.x), min(src_uv.y, 1.0 - src_uv.y));
		edge = smoothstep(-0.02, 0.0, edge_d);
		uv = clamp(src_uv, vec2<f32>(0.0), vec2<f32>(1.0));
	}
	var c = textureSampleLevel(t_scene, s_lin, uv, 0.0);
	if (u.flags0.x > 0.5) {
		let bloom = textureSampleLevel(t_bloom, s_lin, uv, 0.0).rgb;
		let glow = bloom * u.bloom.rgb * u.bloom.a;
		if (u.chroma.y > 9.5) {
			c = vec4<f32>(postToDisplay(postToRadiance(c.rgb, u.chroma.y) + glow * postWhite(u.chroma.y), u.chroma.y), c.a);
		}
		else { c = vec4<f32>(c.rgb + glow, c.a); }
	}
	else if (u.chroma.y > 9.5) {
		c = vec4<f32>(clamp(c.rgb, vec3<f32>(0.0), vec3<f32>(1.0)), c.a);
	}
	if (u.flags0.y > 0.5) {
		c = vec4<f32>(grade(c.rgb), c.a);
	}
	return vec4<f32>(c.rgb * edge, c.a);
}

// IQ-style cheap hash. Stable per UV; the time seed perturbs each frame.
fn hash21(p: vec2<f32>) -> f32 {
	let q = fract(p * vec2<f32>(123.34, 456.21));
	let r = q + dot(q, q + 78.233);
	return fract(r.x * r.y);
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	var c: vec4<f32>;
	if (u.flags0.w > 0.5) {
		// Offset grows towards the corners, like a real lens defect.
		let offset = (in.uv - vec2<f32>(0.5, 0.5)) * u.chroma.x * 0.05;
		let center = shade(in.uv);
		let r = shade(clamp(in.uv + offset, vec2<f32>(0.0), vec2<f32>(1.0))).r;
		let b = shade(clamp(in.uv - offset, vec2<f32>(0.0), vec2<f32>(1.0))).b;
		c = vec4<f32>(r, center.g, b, center.a);
	}
	else {
		c = shade(in.uv);
	}

	if (u.flags1.x > 0.5) {
		// roundness 1 = UV circle, 0 = aspect-corrected screen circle; 1.4142 puts r = 1 at a corner.
		let stretch = mix(u.flags1.w, 1.0, u.vigRound.x);
		let d = in.uv - u.vigCenterSmooth.xy;
		let r = length(vec2<f32>(d.x * stretch, d.y)) * 1.4142;
		let inner = 1.0 - u.vigCenterSmooth.z;
		let mask = smoothstep(inner, inner + max(u.vigCenterSmooth.w, 0.0001), r);
		c = vec4<f32>(mix(c.rgb, u.vigColor.rgb, mask), c.a);
	}

	if (u.flags1.y > 0.5) {
		let seed = in.uv * (1.0 / max(u.grain.y, 0.001)) * 1000.0 + vec2<f32>(u.flags1.z * 17.0, u.flags1.z * 23.0);
		let mono = hash21(seed) - 0.5;
		var noise = vec3<f32>(mono, mono, mono);
		if (u.grain.z > 0.5) {
			noise = vec3<f32>(mono, hash21(seed + vec2<f32>(11.7, 4.3)) - 0.5, hash21(seed + vec2<f32>(31.2, 17.9)) - 0.5);
		}
		c = vec4<f32>(c.rgb + noise * u.grain.x, c.a);
	}
	return c;
}
)WGSL";

		// Uniform: p = { BlockSize, ViewportWidth, ViewportHeight, PaletteSteps } (0=palette off, >=2=levels/channel).
	inline constexpr const char* k_PostPixelatedWGSL = R"WGSL(
struct Params { p: vec4<f32>, };
@group(0) @binding(0) var t_src: texture_2d<f32>;
@group(0) @binding(1) var s_src: sampler;
@group(0) @binding(2) var<uniform> u: Params;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0), vec2<f32>( 3.0, -1.0), vec2<f32>(-1.0,  3.0));
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	let block = max(u.p.x, 1.0);
	let vw = max(u.p.y, 1.0);
	let vh = max(u.p.z, 1.0);
	let palette = u.p.w;

	// Snap UV to the centre of its block. floor((uv * pixelDims) / block)
	// gives the integer cell index; multiply back to UV and add a half-
	// block centre offset so the sample lands on cell centre instead of
	// cell edge (looks more stable when the grid scrolls).
	let cellsX = vw / block;
	let cellsY = vh / block;
	let cell = floor(vec2<f32>(in.uv.x * cellsX, in.uv.y * cellsY));
	let snappedUv = (cell + vec2<f32>(0.5, 0.5)) / vec2<f32>(cellsX, cellsY);

	var sampled = textureSample(t_src, s_src, snappedUv);

	if (palette >= 2.0) {
		// Per-channel quantise to `palette` levels: round(c * (n-1)) / (n-1).
		let n = palette - 1.0;
		sampled = vec4<f32>(
			round(sampled.r * n) / n,
			round(sampled.g * n) / n,
			round(sampled.b * n) / n,
			sampled.a
		);
	}
	return sampled;
}
)WGSL";

		// FXAA (edge-walking luma anti-aliasing) at the source's own resolution; fs_low / fs_medium / fs_high are the
		// quality levels. Colors are premultiplied and filtered with alpha, so a transparent scene composites cleanly.
	inline constexpr const char* k_PostFxaaWGSL = R"WGSL(
@group(0) @binding(0) var t_src: texture_2d<f32>;
@group(0) @binding(1) var s_src: sampler;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> VertexOutput {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0), vec2<f32>( 3.0, -1.0), vec2<f32>(-1.0,  3.0));
	var uv = array<vec2<f32>, 3>(
		vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: VertexOutput;
	out.clip_position = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

fn sampleAt(uv: vec2<f32>) -> vec4<f32> {
	// Level 0 explicitly: the edge walk below is non-uniform control flow.
	return textureSampleLevel(t_src, s_src, uv, 0.0);
}

fn luma(c: vec4<f32>) -> f32 {
	return dot(c.rgb, vec3<f32>(0.299, 0.587, 0.114));
}

fn lumaAt(uv: vec2<f32>) -> f32 {
	return luma(sampleAt(uv));
}

fn fxaa(uv: vec2<f32>, quality: u32) -> vec4<f32> {
	// Search steps along the edge (in texels, the later ones jump), local contrast thresholds and how strongly
	// single-pixel features are softened.
	var stepCount = 12;
	var steps = array<f32, 12>(1.0, 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0);
	var edgeThreshold = 0.125;
	var edgeThresholdMin = 0.0312;
	var subpixel = 0.75;
	if (quality == 0u) {
		stepCount = 5;
		steps = array<f32, 12>(1.0, 1.5, 2.0, 4.0, 12.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
		edgeThreshold = 0.25;
		edgeThresholdMin = 0.0833;
		subpixel = 0.5;
	} else if (quality == 1u) {
		stepCount = 8;
		steps = array<f32, 12>(1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0, 0.0, 0.0, 0.0, 0.0);
		edgeThreshold = 0.166;
		edgeThresholdMin = 0.0625;
	}

	let texel = 1.0 / vec2<f32>(textureDimensions(t_src, 0));
	let center = sampleAt(uv);
	let lumaM = luma(center);
	let lumaN = lumaAt(uv + vec2<f32>(0.0, -texel.y));
	let lumaS = lumaAt(uv + vec2<f32>(0.0, texel.y));
	let lumaW = lumaAt(uv + vec2<f32>(-texel.x, 0.0));
	let lumaE = lumaAt(uv + vec2<f32>(texel.x, 0.0));

	let lumaMax = max(lumaM, max(max(lumaN, lumaS), max(lumaW, lumaE)));
	let lumaMin = min(lumaM, min(min(lumaN, lumaS), min(lumaW, lumaE)));
	let lumaRange = lumaMax - lumaMin;
	if (lumaRange < max(edgeThresholdMin, lumaMax * edgeThreshold)) {
		return center;
	}

	let lumaNW = lumaAt(uv + vec2<f32>(-texel.x, -texel.y));
	let lumaNE = lumaAt(uv + vec2<f32>(texel.x, -texel.y));
	let lumaSW = lumaAt(uv + vec2<f32>(-texel.x, texel.y));
	let lumaSE = lumaAt(uv + vec2<f32>(texel.x, texel.y));
	let lumaNS = lumaN + lumaS;
	let lumaWE = lumaW + lumaE;
	let lumaWestCorners = lumaNW + lumaSW;
	let lumaEastCorners = lumaNE + lumaSE;
	let lumaNorthCorners = lumaNW + lumaNE;
	let lumaSouthCorners = lumaSW + lumaSE;

	// A horizontal edge changes along y: compare the second differences of the three columns and rows.
	let edgeHorizontal = abs(lumaWestCorners - 2.0 * lumaW) + 2.0 * abs(lumaNS - 2.0 * lumaM)
		+ abs(lumaEastCorners - 2.0 * lumaE);
	let edgeVertical = abs(lumaNorthCorners - 2.0 * lumaN) + 2.0 * abs(lumaWE - 2.0 * lumaM)
		+ abs(lumaSouthCorners - 2.0 * lumaS);
	let isHorizontal = edgeHorizontal >= edgeVertical;

	// Neighbours across the edge on the negative (1) and positive (2) side; blend towards the steeper one.
	let luma1 = select(lumaW, lumaN, isHorizontal);
	let luma2 = select(lumaE, lumaS, isHorizontal);
	let gradient1 = luma1 - lumaM;
	let gradient2 = luma2 - lumaM;
	let is1Steepest = abs(gradient1) >= abs(gradient2);
	let gradientScaled = 0.25 * max(abs(gradient1), abs(gradient2));
	var stepLength = select(texel.x, texel.y, isHorizontal);
	var lumaLocalAverage = 0.5 * (luma2 + lumaM);
	if (is1Steepest) {
		stepLength = -stepLength;
		lumaLocalAverage = 0.5 * (luma1 + lumaM);
	}

	// Walk both ways along the edge, half a texel towards the steeper side, until the luma leaves the edge.
	var edgeUv = uv;
	if (isHorizontal) {
		edgeUv.y += 0.5 * stepLength;
	} else {
		edgeUv.x += 0.5 * stepLength;
	}
	let along = select(vec2<f32>(0.0, texel.y), vec2<f32>(texel.x, 0.0), isHorizontal);
	var uv1 = edgeUv;
	var uv2 = edgeUv;
	var lumaEnd1 = 0.0;
	var lumaEnd2 = 0.0;
	var reached1 = false;
	var reached2 = false;
	for (var i = 0; i < stepCount; i++) {
		if (!reached1) {
			uv1 -= along * steps[i];
			lumaEnd1 = lumaAt(uv1) - lumaLocalAverage;
			reached1 = abs(lumaEnd1) >= gradientScaled;
		}
		if (!reached2) {
			uv2 += along * steps[i];
			lumaEnd2 = lumaAt(uv2) - lumaLocalAverage;
			reached2 = abs(lumaEnd2) >= gradientScaled;
		}
		if (reached1 && reached2) {
			break;
		}
	}

	// Pixels near the closer end of the edge shift the most; only when that end's luma moves the other way.
	let distance1 = select(uv.y - uv1.y, uv.x - uv1.x, isHorizontal);
	let distance2 = select(uv2.y - uv.y, uv2.x - uv.x, isHorizontal);
	let isDirection1 = distance1 < distance2;
	let distanceFinal = min(distance1, distance2);
	let edgeLength = distance1 + distance2;
	let pixelOffset = 0.5 - distanceFinal / edgeLength;
	let isLumaMSmaller = lumaM < lumaLocalAverage;
	let correctVariation = (select(lumaEnd2, lumaEnd1, isDirection1) < 0.0) != isLumaMSmaller;
	var finalOffset = select(0.0, pixelOffset, correctVariation);

	// Single-pixel features: blend towards the 3x3 average.
	let lumaAverage = (2.0 * (lumaNS + lumaWE) + lumaWestCorners + lumaEastCorners) / 12.0;
	let subpixelBlend = clamp(abs(lumaAverage - lumaM) / lumaRange, 0.0, 1.0);
	let subpixelSmooth = (3.0 - 2.0 * subpixelBlend) * subpixelBlend * subpixelBlend;
	finalOffset = max(finalOffset, subpixelSmooth * subpixelSmooth * subpixel);

	var finalUv = uv;
	if (isHorizontal) {
		finalUv.y += finalOffset * stepLength;
	} else {
		finalUv.x += finalOffset * stepLength;
	}
	return sampleAt(finalUv);
}

@fragment
fn fs_low(in: VertexOutput) -> @location(0) vec4<f32> {
	return fxaa(in.uv, 0u);
}

@fragment
fn fs_medium(in: VertexOutput) -> @location(0) vec4<f32> {
	return fxaa(in.uv, 1u);
}

@fragment
fn fs_high(in: VertexOutput) -> @location(0) vec4<f32> {
	return fxaa(in.uv, 2u);
}
)WGSL";
#undef FUNKE_POST_TONE_CURVE_WGSL
} // namespace Funke::BuiltInShaders

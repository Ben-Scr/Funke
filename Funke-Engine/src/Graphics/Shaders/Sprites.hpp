#pragma once

#include "Graphics/Shaders/MaskSliceWGSL.hpp"

namespace Funke::BuiltInShaders {
	inline constexpr const char* k_SpriteWGSL = R"WGSL(
struct Uniforms {
	viewProj: mat4x4<f32>,
};

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var t_albedo: texture_2d<f32>;
@group(0) @binding(2) var s_albedo: sampler;
@group(0) @binding(3) var t_mask: texture_2d<f32>;
@group(0) @binding(4) var s_mask: sampler;

struct VertexInput {
	@location(0) position: vec3<f32>,
	@location(1) i_data0: vec4<f32>,  // Pos.xy, Scale.xy
	@location(2) i_data1: vec4<f32>,  // Color RGBA
	@location(3) i_data2: vec4<f32>,  // rotation (radians), _, _, _
	@location(4) i_data3: vec4<f32>,  // Sprite slice UV rect: (u0, v0, u1, v1)
	@location(5) i_data4: vec4<f32>,  // Mask rect: (minX, minY, invW, invH), zero inv disables
	@location(6) i_data5: vec4<f32>,  // Mask inverse rotation: (pivotX, pivotY, cos, sin)
	@location(7) i_data6: vec4<f32>,  // Mask UV rect: (u0, v0, u1, v1)
	@location(8) i_data7: vec4<u32>,  // Mask 9-slice (MaskSlice), zero = stretched
};

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) color: vec4<f32>,
	@location(1) uv: vec2<f32>,
	@location(2) world: vec2<f32>,
	@location(3) maskRect: vec4<f32>,
	@location(4) maskRot: vec4<f32>,
	@location(5) maskUv: vec4<f32>,
	@location(6) @interpolate(flat) arc: vec4<f32>,
	@location(7) @interpolate(flat) surface: f32,
	@location(8) @interpolate(flat) maskSlice: vec4<u32>,
	@location(9) @interpolate(flat) arcEnd: vec4<f32>,
	@location(10) @interpolate(flat) arcLead: f32,
};
)WGSL" FUNKE_MASK_SLICE_WGSL R"WGSL(

@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
	// Per-instance scale, then rotate by the rotation angle, then translate.
	// sin/cos previously ran once per instance on the CPU during
	// EncodeInstance44; doing it here parallelises it across the GPU and
	// keeps the CPU encode path as branch-free struct stores.
	let unsheared = in.position.xy * in.i_data0.zw;
	// i_data2.y shears the quad vertically (terrain segments); 0 for every ordinary sprite.
	// Arcs (i_data2.w = 1) keep the second gradient color there.
	let isArc = in.i_data2.w > 0.5;
	let scaled = vec2<f32>(unsheared.x, unsheared.y + unsheared.x * select(in.i_data2.y, 0.0, isArc));
	let r = in.i_data2.x;
	let c = cos(r);
	let s = sin(r);
	let rotated = vec2<f32>(
		scaled.x * c - scaled.y * s,
		scaled.x * s + scaled.y * c
	);
	let world = rotated + in.i_data0.xy;

	var out: VertexOutput;
	out.clip_position = u.viewProj * vec4<f32>(world, 0.0, 1.0);
	out.color = in.i_data1;
	out.world = world;
	out.maskRect = in.i_data4;
	out.maskRot = in.i_data5;
	out.maskUv = in.i_data6;
	out.maskSlice = in.i_data7;
	// Unit-quad UV: [-0.5, 0.5] -> [0, 1] on X, Y flipped so texture top-left
	// shows at the quad's visual top (engine has Y-up world space; textures
	// are top-left origin per stb's load).
	let baseUV = vec2<f32>(in.position.x + 0.5, 0.5 - in.position.y);
	// Remap unit-quad UV into the sprite-slice rect via mix(). For the
	// default full-texture case (UvRect = 0,0,1,1) this collapses to
	// identity â€” every legacy SpriteRenderer renders exactly as before.
	out.uv = vec2<f32>(
		mix(in.i_data3.x, in.i_data3.z, baseUV.x),
		mix(in.i_data3.y, in.i_data3.w, baseUV.y) + baseUV.x * in.i_data2.z
	);
	out.arc = vec4<f32>(0.0);
	// Negative i_data2.w is a world sprite's surface tag (SceneSurface2D); 1 marks a UI arc.
	out.surface = in.i_data2.w;
	out.arcEnd = vec4<f32>(0.0);
	out.arcLead = 0.0;
	if (isArc) {
		out.uv = in.position.xy * 2.0;
		out.arc = in.i_data3; // Midline radius, half thickness (shares of the quad's half size), signed sweep, gradient span in turns.
		let rgb = u32(in.i_data2.y);
		out.arcEnd = vec4<f32>(f32(rgb >> 16u), f32((rgb >> 8u) & 255u), f32(rgb & 255u), floor(in.i_data2.z)) / 255.0;
		out.arcLead = fract(in.i_data2.z);
	}
	return out;
}

fn spriteColor(in: VertexOutput) -> vec4<f32> {
	let texel = textureSample(t_albedo, s_albedo, in.uv);
	// One axis' gradient length is the pixel size at any rotation; fwidth would soften turned arcs.
	let pixelWidth = max(length(vec2<f32>(dpdx(in.uv.x), dpdy(in.uv.x))), 0.00001);
	var color = texel * in.color;
	if (in.arc.y > 0.0) {
		let tau = 6.28318530718;
		let sweep = abs(in.arc.z);
		let p = vec2<f32>(in.uv.x, in.uv.y * sign(in.arc.z));
		let rawAngle = atan2(p.y, p.x);
		let angle = select(rawAngle, rawAngle + tau, rawAngle < 0.0);
		var distance = abs(length(p) - in.arc.x) - in.arc.y;
		if (sweep >= tau - 0.00001 && in.arc.x <= in.arc.y) {
			distance = length(p) - in.arc.x - in.arc.y;
		}
		if (sweep < tau - 0.00001 && angle > sweep) {
			let start = vec2<f32>(in.arc.x, 0.0);
			let end = vec2<f32>(cos(sweep), sin(sweep)) * in.arc.x;
			distance = min(length(p - start), length(p - end)) - in.arc.y;
		}
		let coverage = 1.0 - smoothstep(-pixelWidth * 0.5, pixelWidth * 0.5, distance);
		var ink = in.color;
		if (in.arc.w > 0.0) {
			let along = fract(angle / tau + in.arcLead);
			// Past the span the nearer end's color holds.
			let t = select(along / in.arc.w, select(0.0, 1.0, along < in.arc.w + (1.0 - in.arc.w) * 0.5), along > in.arc.w);
			ink = mix(in.color, in.arcEnd, t);
		}
		color = vec4<f32>(ink.rgb, ink.a * coverage);
	}

	if (in.maskRect.z != 0.0 && in.maskRect.w != 0.0) {
		let delta = in.world - in.maskRot.xy;
		let local = vec2<f32>(
			delta.x * in.maskRot.z - delta.y * in.maskRot.w,
			delta.x * in.maskRot.w + delta.y * in.maskRot.z
		) + in.maskRot.xy;

		let mask01 = vec2<f32>(
			(local.x - in.maskRect.x) * in.maskRect.z,
			(local.y - in.maskRect.y) * in.maskRect.w
		);
		if (mask01.x < 0.0 || mask01.x > 1.0 || mask01.y < 0.0 || mask01.y > 1.0) {
			discard;
		}

		let maskSampleUv = fnk_maskSampleUv(mask01, in.maskUv, in.maskSlice);
		let maskAlpha = textureSampleLevel(t_mask, s_mask, maskSampleUv, 0.0).a;
		if (maskAlpha <= 0.001) {
			discard;
		}
		color.a = color.a * maskAlpha;
	}

	return color;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	return spriteColor(in);
}

// Darken keeps the smaller color: transparent parts turn white, which leaves what is behind as it is.
@fragment
fn fs_darken(in: VertexOutput) -> @location(0) vec4<f32> {
	let c = spriteColor(in);
	return vec4<f32>(mix(vec3<f32>(1.0), c.rgb, c.a), c.a);
}

// Premultiplied color for the add, multiply, screen and lighten blend pipelines.
@fragment
fn fs_premul(in: VertexOutput) -> @location(0) vec4<f32> {
	let c = spriteColor(in);
	return vec4<f32>(c.rgb * c.a, c.a);
}

// Scene pass with surface targets (Renderer2D::SceneEffect::WantsSurface).
@fragment
fn fs_surface(in: VertexOutput) -> FnkSurfaceOutput {
	return fnk_surfaceOutput(spriteColor(in), in.surface, true);
}

// Scene pass with surface targets and normals. A sprite with a normal map has it in the unused mask slot
// (maskSlice.x = 1, no mask rect). The map turns, flips and shears with the drawn image, so its axes come from how the
// UVs run over the world.
@fragment
fn fs_surface_normals(in: VertexOutput) -> FnkSurfaceOutput {
	let uvX = dpdx(in.uv);
	let uvY = dpdy(in.uv);
	let worldX = dpdx(in.world);
	let worldY = dpdy(in.world);
	let color = spriteColor(in);
	var out = fnk_surfaceOutput(color, in.surface, true);
	let det = uvX.x * uvY.y - uvX.y * uvY.x;
	if (in.maskRect.z == 0.0 && in.maskSlice.x == 1u && det != 0.0) {
		let map = textureSampleGrad(t_mask, s_mask, in.uv, uvX, uvY).xy * 2.0 - 1.0;
		// 128 of 255 is the closest a map can store to flat.
		let slope = select(map, vec2<f32>(0.0), abs(map) < vec2<f32>(0.0040));
		let right = (worldX * uvY.y - worldY * uvX.y) * sign(det);
		// v runs down, green points up.
		let up = (worldX * uvY.x - worldY * uvX.x) * sign(det);
		let n = right / max(length(right), 1e-12) * slope.x + up / max(length(up), 1e-12) * slope.y;
		out.normal = vec4<f32>(n / max(length(n), 1.0), 0.0, color.a);
	}
	return out;
}

// Wireframe-debug fragment entry point. Used by the Wireframe sprite
// pipeline (LineList topology, blending disabled) â€” outputs solid opaque
// black regardless of texture or instance colour so quad-edge lines render
// as the Editor View's debug overlay. Keeping the black-write in the
// shader (rather than mutating the shared instance buffer on the CPU)
// avoids aliasing the filled-pass's instance data in Mixed draw mode.
@fragment
fn fs_wire_main() -> @location(0) vec4<f32> {
	return vec4<f32>(0.0, 0.0, 0.0, 1.0);
}

// World sprites without a normal map (SpriteStream::Plain): vs_main and fs_main without masks and arcs, which leaves
// the GPU a third of the interpolated data. Keep the placement in step with vs_main.
struct PlainVertexInput {
	@location(0) position: vec3<f32>,
	@location(1) i_data0: vec4<f32>,
	@location(2) i_data1: vec4<f32>,
	@location(3) i_data2: vec4<f32>,
	@location(4) i_data3: vec4<f32>,
};

struct PlainVertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) @interpolate(flat) color: vec4<f32>,
	@location(1) uv: vec2<f32>,
	@location(2) @interpolate(flat) surface: f32,
};

@vertex
fn vs_plain(in: PlainVertexInput) -> PlainVertexOutput {
	let unsheared = in.position.xy * in.i_data0.zw;
	let scaled = vec2<f32>(unsheared.x, unsheared.y + unsheared.x * in.i_data2.y);
	let c = cos(in.i_data2.x);
	let s = sin(in.i_data2.x);
	let rotated = vec2<f32>(scaled.x * c - scaled.y * s, scaled.x * s + scaled.y * c);
	var out: PlainVertexOutput;
	out.clip_position = u.viewProj * vec4<f32>(rotated + in.i_data0.xy, 0.0, 1.0);
	out.color = in.i_data1;
	let baseUV = vec2<f32>(in.position.x + 0.5, 0.5 - in.position.y);
	out.uv = vec2<f32>(
		mix(in.i_data3.x, in.i_data3.z, baseUV.x),
		mix(in.i_data3.y, in.i_data3.w, baseUV.y) + baseUV.x * in.i_data2.z
	);
	out.surface = in.i_data2.w;
	return out;
}

@fragment
fn fs_plain(in: PlainVertexOutput) -> @location(0) vec4<f32> {
	return textureSample(t_albedo, s_albedo, in.uv) * in.color;
}

@fragment
fn fs_surface_plain(in: PlainVertexOutput) -> FnkSurfaceOutput {
	return fnk_surfaceOutput(textureSample(t_albedo, s_albedo, in.uv) * in.color, in.surface, true);
}
)WGSL";

	inline constexpr const char* k_TextWGSL = R"WGSL(
struct Uniforms {
	viewProj: mat4x4<f32>,
};

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var t_atlas: texture_2d<f32>;
@group(0) @binding(2) var s_atlas: sampler;
@group(0) @binding(3) var t_text_mask: texture_2d<f32>;
@group(0) @binding(4) var s_text_mask: sampler;

// One instance per glyph (TextVertex): a parallelogram from an origin and two edges.
struct VertexInput {
	@builtin(vertex_index) corner: u32,
	@location(0) origin:   vec2<f32>,
	@location(1) edgeX:    vec2<f32>,
	@location(2) edgeY:    vec2<f32>,
	@location(3) uvRect:   vec4<f32>,
	@location(4) color:    vec4<f32>,
	@location(5) maskRect: vec4<f32>,
	@location(6) maskRot:  vec4<f32>,
	@location(7) maskUv:   vec4<f32>,
	@location(8) maskSlice: vec4<u32>,
};

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) color: vec4<f32>,
	@location(1) uv:    vec2<f32>,
	@location(2) world: vec2<f32>,
	@location(3) maskRect: vec4<f32>,
	@location(4) maskRot: vec4<f32>,
	@location(5) maskUv: vec4<f32>,
	@location(6) @interpolate(flat) surface: f32,
	@location(7) @interpolate(flat) maskSlice: vec4<u32>,
};
)WGSL" FUNKE_MASK_SLICE_WGSL R"WGSL(

@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
	// Corners 0..3 run (0, 0), (1, 0), (1, 1), (0, 1); the index buffer draws them as 0 1 2, 0 2 3.
	let f = vec2<f32>(select(0.0, 1.0, in.corner == 1u || in.corner == 2u), select(0.0, 1.0, in.corner >= 2u));
	let position = in.origin + in.edgeX * f.x + in.edgeY * f.y;
	var out: VertexOutput;
	out.clip_position = u.viewProj * vec4<f32>(position, 0.0, 1.0);
	out.color = in.color;
	out.uv = mix(in.uvRect.xy, in.uvRect.zw, f);
	out.world = position;
	out.maskRect = in.maskRect;
	out.maskRot = in.maskRot;
	out.maskUv = in.maskUv;
	out.maskSlice = in.maskSlice;
	// Unmasked world text carries its surface tag in maskRect.x (see TextVertex).
	out.surface = select(0.0, in.maskRect.x, in.maskRect.z == 0.0);
	return out;
}

fn textColor(in: VertexOutput) -> vec4<f32> {
	// Coverage pages are R8. Color glyph pages (emoji) are premultiplied RGBA, flagged by a negative red: -1 keeps
	// the glyph's colors, below -1.5 draws its silhouette in the pass color with red stored as -2 - red.
	let texel = textureSample(t_atlas, s_atlas, in.uv);
	var rgb = in.color.rgb;
	var alpha = texel.r;
	if (in.color.r < -1.5) {
		rgb = vec3<f32>(-2.0 - in.color.r, in.color.g, in.color.b);
		alpha = texel.a;
	} else if (in.color.r < -0.5) {
		rgb = texel.rgb / max(texel.a, 0.0001);
		alpha = texel.a;
	}
	var outAlpha = in.color.a * alpha;

	if (in.maskRect.z != 0.0 && in.maskRect.w != 0.0) {
		let delta = in.world - in.maskRot.xy;
		let local = vec2<f32>(
			delta.x * in.maskRot.z - delta.y * in.maskRot.w,
			delta.x * in.maskRot.w + delta.y * in.maskRot.z
		) + in.maskRot.xy;

		let mask01 = vec2<f32>(
			(local.x - in.maskRect.x) * in.maskRect.z,
			(local.y - in.maskRect.y) * in.maskRect.w
		);
		if (mask01.x < 0.0 || mask01.x > 1.0 || mask01.y < 0.0 || mask01.y > 1.0) {
			discard;
		}

		let maskSampleUv = fnk_maskSampleUv(mask01, in.maskUv, in.maskSlice);
		let maskAlpha = textureSampleLevel(t_text_mask, s_text_mask, maskSampleUv, 0.0).a;
		if (maskAlpha <= 0.001) {
			discard;
		}
		outAlpha = outAlpha * maskAlpha;
	}

	return vec4<f32>(rgb, outAlpha);
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	return textColor(in);
}

// World text in a surface pass (Renderer2D::SceneEffect::WantsSurface).
@fragment
fn fs_surface(in: VertexOutput) -> FnkSurfaceOutput {
	return fnk_surfaceOutput(textColor(in), in.surface, true);
}
)WGSL";

	inline constexpr const char* k_GizmoWGSL = R"WGSL(
struct Uniforms {
	viewProj: mat4x4<f32>,
};

@group(0) @binding(0) var<uniform> u: Uniforms;

struct VertexInput {
	@location(0) position: vec3<f32>,
	@location(1) color:    vec4<f32>,
};

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) color: vec4<f32>,
};

@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
	var out: VertexOutput;
	out.clip_position = u.viewProj * vec4<f32>(in.position, 1.0);
	out.color = in.color;
	return out;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	return in.color;
}
)WGSL";
} // namespace Funke::BuiltInShaders

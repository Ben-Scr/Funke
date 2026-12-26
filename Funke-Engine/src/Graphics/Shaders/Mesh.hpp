#pragma once
#include "Graphics/Shaders/MeshFeatures.hpp"

namespace Funke::BuiltInShaders {

	inline constexpr const char* k_MeshWGSL = FUNKE_MESH_FEATURES_WGSL R"WGSL(
const PI: f32 = 3.14159265;
const MAX_LIGHTS: u32 = 64u;

struct Frame {
	viewProj:      mat4x4<f32>,
	lightViewProj: mat4x4<f32>,  // matrix of the shadow cascade being drawn; shading uses shadowMatrices
	cameraPos:     vec4<f32>,  // w = exposure
	ambient:       vec4<f32>,  // linear flat ambient, w = sky ambient strength
	skyTop:        vec4<f32>,  // linear
	skyHorizon:    vec4<f32>,
	skyGround:     vec4<f32>,
	params:        vec4<f32>,  // x = light count, y = tone mapping, z = 1 encodes sRGB, w = shadowed light index or -1
	shadowParams:  vec4<f32>,  // xy = shadow atlas texel size in uv, z = cascade count, w = shadow distance
	fogColor:      vec4<f32>,  // linear, w = 1 when fog is on
	fogParams:     vec4<f32>,  // x = start, y = end, z = soft shadow quality (1 low, 2 high)
    worldOrigin: vec4<f32>,
    relativeCameraPos: vec4<f32>,
	shadowMatrices: array<mat4x4<f32>, 4>,  // camera-relative world -> shadow atlas clip, one per cascade
	cascadeRects:   array<vec4<f32>, 4>,    // atlas uv bounds of each cascade: min.xy, max.xy
	cascadeParams:  array<vec4<f32>, 4>,    // x = depth bias, y = normal offset, z = far distance from the camera
	ambientOcclusion: vec4<f32>,            // x = 1 when ambientOcclusionMap holds this view, yzw = camera forward
	ambientOcclusionViewport: vec4<f32>,    // xy = viewport origin in target pixels, zw = 1 / viewport size
	indirectDiffuse: vec4<f32>,             // x = 1 when indirectDiffuseMap holds this view
};

struct Light {
	positionRange: vec4<f32>,
	directionType: vec4<f32>,  // xyz = direction the light travels, w = 0 directional / 1 point / 2 spot
	radiance:      vec4<f32>,  // linear color * intensity
	spot:          vec4<f32>,  // x = cos inner, y = cos outer, z = first point/spot shadow tile or -1
};

struct Lights {
	items: array<Light, 64>,
};

// Point/spot shadow atlas (Lighting3D::GetLocalShadowAtlasLayout); point lights use six tiles in face order.
struct LocalShadows {
	matrices: array<mat4x4<f32>, 8>,  // camera-relative world -> local atlas clip, one per tile
	rects:    array<vec4<f32>, 8>,    // atlas uv bounds: min.xy, max.xy
	params:   array<vec4<f32>, 8>,    // x = texel size per unit of distance, y = depth bias, z = normal offset (texels)
	atlas:    vec4<f32>,              // xy = atlas texel size in uv
};

@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var<uniform> lights: Lights;
@group(0) @binding(2) var shadowMap: texture_depth_2d;
@group(0) @binding(3) var shadowSampler: sampler_comparison;
@group(0) @binding(4) var<uniform> localShadows: LocalShadows;
@group(0) @binding(5) var localShadowMap: texture_depth_2d;
// Screen-space ambient occlusion at half resolution: r = visibility, g = view depth (Renderer3DAmbientOcclusion.cpp).
@group(0) @binding(6) var ambientOcclusionMap: texture_2d<f32>;
// Image-based lighting (Renderer3DEnvironment.cpp): GGX-prefiltered specular mips (roughness 0 .. 1) and irradiance / PI of
// the camera's environment, linear radiance. 1 x 1 placeholders while params.x is 0.
struct ReflectionProbe {
	toLocal: array<vec4<f32>, 3>,  // rows: camera-relative world -> box space
	box:     vec4<f32>,            // xyz = half size, w = blend distance
	capture: vec4<f32>,            // xyz = capture point in box space
	params:  vec4<f32>,            // x = cube index, y = intensity, z = 1 with box projection, w = last mip
};
struct Environment {
	params:   vec4<f32>,  // x = 1 when on, y = intensity, z = last specular mip, w = local probes
	rotation: vec4<f32>,  // xy = cos, sin of the turn around +Y applied to lookups
	probes:   array<ReflectionProbe, 8>,
};
@group(0) @binding(7) var environmentSpecularMap: texture_cube<f32>;
@group(0) @binding(8) var environmentIrradianceMap: texture_cube<f32>;
@group(0) @binding(9) var environmentSampler: sampler;
@group(0) @binding(10) var<uniform> environment: Environment;
// Screen-space indirect diffuse light at half resolution: rgb = bounced light, a = view depth (Renderer3DIndirect.cpp).
@group(0) @binding(11) var indirectDiffuseMap: texture_2d<f32>;
@group(0) @binding(12) var reflectionProbeMap: texture_cube_array<f32>;
@group(1) @binding(0) var baseTexture: texture_2d<f32>;
@group(1) @binding(1) var baseSampler: sampler;
@group(1) @binding(2) var normalTexture: texture_2d<f32>;
@group(1) @binding(3) var normalSampler: sampler;
@group(1) @binding(4) var metallicRoughnessTexture: texture_2d<f32>;
@group(1) @binding(5) var metallicRoughnessSampler: sampler;
@group(1) @binding(6) var emissiveTexture: texture_2d<f32>;
@group(1) @binding(7) var emissiveSampler: sampler;
@group(1) @binding(8) var occlusionTexture: texture_2d<f32>;
@group(1) @binding(9) var occlusionSampler: sampler;
struct MaterialParameters {
    params: vec4<f32>, // cutoff, normal scale (zero without a map), occlusion strength
    flags: vec4<f32>,  // linear color factors, double sided
};
@group(1) @binding(10) var<uniform> material: MaterialParameters;

struct VertexInput {
	@location(0)  position:    vec3<f32>,
	@location(1)  normal:      vec3<f32>,
	@location(2)  uv:          vec2<f32>,
	@location(3)  model0:      vec4<f32>,
	@location(4)  model1:      vec4<f32>,
	@location(5)  model2:      vec4<f32>,
	@location(6)  model3:      vec4<f32>,
	@location(7)  normal0:     vec4<f32>,
	@location(8)  normal1:     vec4<f32>,
	@location(9)  normal2:     vec4<f32>,
	@location(10) color:       vec4<f32>,  // sRGB base color * tint
	@location(11) emissive:    vec4<f32>,  // linear, w = 1 when fog applies
	@location(12) surface:     vec4<f32>,  // x = metallic, y = roughness, z = lit, w = transparent
	@location(13) uvTransform: vec4<f32>,  // xy = tiling, zw = offset
	@location(14) tangent: vec4<f32>,
};

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) worldPos: vec3<f32>,
	@location(1) normal:   vec3<f32>,
	@location(2) uv:       vec2<f32>,
	@location(3) color:    vec4<f32>,
	@location(4) emissive: vec3<f32>,
	@location(5) @interpolate(flat) surface: vec4<f32>,
	@location(6) @interpolate(flat) fogged: f32,
	@location(7) tangent: vec4<f32>,
};

@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let normalMatrix = mat3x3<f32>(in.normal0.xyz, in.normal1.xyz, in.normal2.xyz);
	let world = model * vec4<f32>(in.position, 1.0);
	var out: VertexOutput;
	out.clip_position = frame.viewProj * world;
	out.worldPos = world.xyz;
	out.normal = normalMatrix * in.normal;
    let basis = mat3x3<f32>(model[0].xyz, model[1].xyz, model[2].xyz);
    out.tangent = vec4<f32>(basis * in.tangent.xyz,
        in.tangent.w * select(1.0, -1.0, determinant(basis) < 0.0));
	out.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
	out.color = in.color;
	out.emissive = in.emissive.rgb;
	out.surface = in.surface;
	out.fogged = in.emissive.w;
	return out;
}

// Editor wireframe (LineList). Edges are pulled slightly towards the camera so they pass the depth test against the
// surfaces they outline in the Mixed draw mode.
const WIRE_PULL: f32 = 0.003;

@vertex
fn vs_wire(in: VertexInput) -> @builtin(position) vec4<f32> {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let world = (model * vec4<f32>(in.position, 1.0)).xyz;
	// An orthographic view-projection has (0, 0, 0, 1) as its last row; its rays are parallel, so pull in depth only.
	if (abs(frame.viewProj[0].w) + abs(frame.viewProj[1].w) + abs(frame.viewProj[2].w) > 0.0) {
		return frame.viewProj * vec4<f32>(mix(world, frame.relativeCameraPos.xyz, WIRE_PULL), 1.0);
	}
	var clip = frame.viewProj * vec4<f32>(world, 1.0);
	clip.z = clip.z * (1.0 - WIRE_PULL);
	return clip;
}

@fragment
fn fs_wire() -> @location(0) vec4<f32> {
	return vec4<f32>(0.0, 0.0, 0.0, 1.0);
}

// Distance fog blended over the display-range color (after tone mapping), so FogColor shows as configured.
fn applyFog(color: vec3<f32>, worldPos: vec3<f32>, fogged: f32) -> vec3<f32> {
	if ((fnk_features & FNK_HAS_FOG) == 0u || frame.fogColor.w < 0.5 || fogged < 0.5) {
		return color;
	}
	let dist = length(worldPos - frame.relativeCameraPos.xyz);
	let t = clamp((dist - frame.fogParams.x) / max(frame.fogParams.y - frame.fogParams.x, 1e-3), 0.0, 1.0);
	return mix(color, frame.fogColor.rgb, t * t * (3.0 - 2.0 * t));
}

fn srgbToLinear(c: vec3<f32>) -> vec3<f32> {
	let lo = c / 12.92;
	let hi = pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
	return select(hi, lo, c <= vec3<f32>(0.04045));
}

fn linearToSrgb(c: vec3<f32>) -> vec3<f32> {
	let x = max(c, vec3<f32>(0.0));
	let lo = x * 12.92;
	let hi = 1.055 * pow(x, vec3<f32>(1.0 / 2.4)) - vec3<f32>(0.055);
	return select(hi, lo, x <= vec3<f32>(0.0031308));
}

// Exposed radiance that reaches display white with None (1) and ACES.
const TONE_WHITE_ACES: f32 = 7.2417;

// Modes from 10 on (HDR scene colour): light brighter than display white keeps its brightness as a multiple of it, so
// the image looks the same once clamped and post-processing can still tell a lamp from a white wall.
fn toneMap(c: vec3<f32>) -> vec3<f32> {
	if (frame.params.y > 9.5) {
		let mode = frame.params.y - 10.0;
		let shown = toneMapDisplay(c, mode);
		if (mode > 0.5 && mode < 1.5) { return shown; }
		return max(shown, c / select(1.0, TONE_WHITE_ACES, mode > 1.5));
	}
	return toneMapDisplay(c, frame.params.y);
}

fn toneMapDisplay(c: vec3<f32>, mode: f32) -> vec3<f32> {
	if (mode < -0.5) { return c; }  // reflection probe captures
	if (mode < 0.5) {
		return clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
	}
	if (mode < 1.5) {
		return c / (vec3<f32>(1.0) + c);
	}
	// ACES filmic fit (Narkowicz).
	return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), vec3<f32>(0.0), vec3<f32>(1.0));
}

fn encodeOutput(c: vec3<f32>) -> vec3<f32> {
	if (frame.params.z > 0.5) {
		return linearToSrgb(c);
	}
	return c;
}

// Same gradient as the "sky" shader, evaluated in linear space.
fn skyColor(dir: vec3<f32>) -> vec3<f32> {
	let up = dir.y;
	if (up >= 0.0) {
		return mix(frame.skyHorizon.rgb, frame.skyTop.rgb, pow(up, 0.6));
	}
	return mix(frame.skyHorizon.rgb, frame.skyGround.rgb, smoothstep(0.0, 0.2, -up));
}

fn environmentDirection(d: vec3<f32>) -> vec3<f32> {
	let c = environment.rotation.x;
	let s = environment.rotation.y;
	return vec3<f32>(c * d.x + s * d.z, d.y, -s * d.x + c * d.z);
}

// Linear radiance arriving from `direction`, blurred like a GGX lobe of `roughness` (perceptual, 0 = mirror).
fn sampleEnvironment(direction: vec3<f32>, roughness: f32) -> vec3<f32> {
	let lod = clamp(roughness, 0.0, 1.0) * environment.params.z;
	return textureSampleLevel(environmentSpecularMap, environmentSampler, environmentDirection(direction), lod).rgb * environment.params.y;
}

// Cosine-weighted mean radiance over the hemisphere around `normal`: diffuse light = albedo * this.
fn environmentIrradiance(normal: vec3<f32>) -> vec3<f32> {
	return textureSampleLevel(environmentIrradianceMap, environmentSampler, environmentDirection(normal), 0.0).rgb * environment.params.y;
}

)WGSL" R"WGSL(
// Replaces the environment, sky and flat ambient `light` seen along `direction` by the local reflection probes around
// `position` (camera-relative world), each fading in from the walls of its box; later probes cover earlier ones.
fn reflectionProbes(light: vec3<f32>, position: vec3<f32>, direction: vec3<f32>, roughness: f32) -> vec3<f32> {
	var result = light;
	let count = i32(environment.params.w);
	for (var i = 0; i < count; i++) {
		let row0 = environment.probes[i].toLocal[0];
		let row1 = environment.probes[i].toLocal[1];
		let row2 = environment.probes[i].toLocal[2];
		let box = environment.probes[i].box;
		let params = environment.probes[i].params;
		let local = vec3<f32>(dot(row0, vec4<f32>(position, 1.0)), dot(row1, vec4<f32>(position, 1.0)), dot(row2, vec4<f32>(position, 1.0)));
		let inside = box.xyz - abs(local);
		let edge = min(inside.x, min(inside.y, inside.z));
		if (edge <= 0.0) { continue; }
		var d = direction;
		if (params.z > 0.5) {
			// Where the ray leaves the box, seen from the capture point.
			var ray = vec3<f32>(dot(row0.xyz, d), dot(row1.xyz, d), dot(row2.xyz, d));
			ray = select(ray, vec3<f32>(1e-5), abs(ray) < vec3<f32>(1e-5));
			let planes = (sign(ray) * box.xyz - local) / ray;
			let hit = local + ray * min(planes.x, min(planes.y, planes.z)) - environment.probes[i].capture.xyz;
			d = row0.xyz * hit.x + row1.xyz * hit.y + row2.xyz * hit.z;
		}
		let lod = clamp(roughness, 0.0, 1.0) * params.w;
		let radiance = textureSampleLevel(reflectionProbeMap, environmentSampler, d, i32(params.x), lod).rgb * params.y;
		result = mix(result, radiance, clamp(edge / max(box.w, 1e-4), 0.0, 1.0));
	}
	return result;
}

fn distributionGGX(NoH: f32, a: f32) -> f32 {
	let a2 = a * a;
	let f = (NoH * a2 - NoH) * NoH + 1.0;
	return a2 / (PI * f * f);
}

fn visibilitySmithGGX(NoV: f32, NoL: f32, a: f32) -> f32 {
	let a2 = a * a;
	let ggxL = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
	let ggxV = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
	return 0.5 / max(ggxV + ggxL, 1e-5);
}

fn fresnelSchlick(VoH: f32, f0: vec3<f32>) -> vec3<f32> {
	return f0 + (vec3<f32>(1.0) - f0) * pow(1.0 - VoH, 5.0);
}

// Karis' analytic fit of the split-sum environment BRDF.
fn envBRDF(f0: vec3<f32>, roughness: f32, NoV: f32) -> vec3<f32> {
	let c0 = vec4<f32>(-1.0, -0.0275, -0.572, 0.022);
	let c1 = vec4<f32>(1.0, 0.0425, 1.04, -0.04);
	let r = roughness * c0 + c1;
	let a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
	let ab = vec2<f32>(-1.04, 1.04) * a004 + r.zw;
	return f0 * ab.x + vec3<f32>(ab.y);
}

fn pointAttenuation(distanceSq: f32, rangeSq: f32) -> f32 {
	let ratioSq = distanceSq / rangeSq;
	let window = clamp(1.0 - ratioSq * ratioSq, 0.0, 1.0);
	return (window * window) / (distanceSq + 1.0);
}

// Geometric normal (xyz) and a per-pixel rotation (w) for the soft shadow filter, set before lighting.
var<private> shadowSurface: vec4<f32>;

fn setShadowSurface(normal: vec3<f32>, pixel: vec2<f32>) {
	shadowSurface = vec4<f32>(normal, 6.2831853 * fract(52.9829189 * fract(dot(pixel, vec2<f32>(0.06711056, 0.00583715)))));
}

// Taps spiral outwards by the golden angle (2.3999632): turning the last direction needs no sine or cosine per tap.
fn shadowTurn(d: vec2<f32>) -> vec2<f32> {
	return vec2<f32>(d.x * -0.7373689 - d.y * 0.6754903, d.x * 0.6754903 + d.y * -0.7373689);
}

fn shadowTurn4(d: vec2<f32>) -> vec2<f32> {
	return vec2<f32>(d.x * -0.9847135 - d.y * -0.1741818, d.x * -0.1741818 + d.y * -0.9847135);
}

fn softShadowTap(uv: vec2<f32>, offset: vec2<f32>, rect: vec4<f32>, texel: vec2<f32>, depth: f32, slope: vec2<f32>) -> f32 {
	return textureSampleCompareLevel(shadowMap, shadowSampler, clamp(uv + offset * texel, rect.xy, rect.zw), depth + dot(slope, offset));
}

// Percentage-closer soft shadows: the mean depth of the blockers around the receiver sets the filter width, so an edge
// is sharp at its caster and widens with the distance to it. cascadeParams.w = penumbra in texels per unit of depth.
fn softShadow(index: i32, uv: vec2<f32>, depth: f32) -> f32 {
	let params = frame.cascadeParams[index];
	let rect = frame.cascadeRects[index];
	let texel = frame.shadowParams.xy;
	// Depth of the receiver's plane per texel, so a wide filter on a slope does not shade the slope itself.
	let m = frame.shadowMatrices[index];
	let ax = vec3<f32>(m[0].x, m[1].x, m[2].x);
	let ay = vec3<f32>(m[0].y, m[1].y, m[2].y);
	let az = vec3<f32>(m[0].z, m[1].z, m[2].z);
	let g = shadowSurface.xyz;
	let nz = min(dot(g, az) / dot(az, az), -0.15 / length(az));
	let slope = -vec2<f32>(dot(g, ax) / dot(ax, ax), dot(g, ay) / dot(ay, ay)) / nz * vec2<f32>(2.0, -2.0) * texel;
	// The widest filter spans the same world size in every cascade, so their borders do not show.
	let widest = max(256.0 * frame.cascadeParams[0].y / params.y, 1.0);
	let search = clamp(params.w * depth, 1.0, widest);
	let high = frame.fogParams.z > 1.5;
	let searchCount = select(8, 16, high);
	let size = vec2<f32>(textureDimensions(shadowMap));
	let first = vec2<f32>(cos(shadowSurface.w), sin(shadowSurface.w));
	var blockers = 0.0;
	var blockerDepth = 0.0;
	// Four taps per round: the reads do not wait for each other.
	let searchScale = search / sqrt(f32(searchCount));
	var around = mat4x2<f32>(first, shadowTurn(first), shadowTurn(shadowTurn(first)), shadowTurn(shadowTurn(shadowTurn(first))));
	for (var i = 0; i < searchCount; i += 4) {
		let r = searchScale * sqrt(vec4<f32>(f32(i)) + vec4<f32>(0.5, 1.5, 2.5, 3.5));
		let offsets = mat4x2<f32>(around[0] * r.x, around[1] * r.y, around[2] * r.z, around[3] * r.w);
		let casters = vec4<f32>(
			textureLoad(shadowMap, vec2<i32>(clamp(uv + offsets[0] * texel, rect.xy, rect.zw) * size), 0),
			textureLoad(shadowMap, vec2<i32>(clamp(uv + offsets[1] * texel, rect.xy, rect.zw) * size), 0),
			textureLoad(shadowMap, vec2<i32>(clamp(uv + offsets[2] * texel, rect.xy, rect.zw) * size), 0),
			textureLoad(shadowMap, vec2<i32>(clamp(uv + offsets[3] * texel, rect.xy, rect.zw) * size), 0)) - slope * offsets;
		let blocked = select(vec4<f32>(0.0), vec4<f32>(1.0), casters < vec4<f32>(depth));
		blockers += dot(blocked, vec4<f32>(1.0));
		blockerDepth += dot(blocked, casters);
		around = mat4x2<f32>(shadowTurn4(around[0]), shadowTurn4(around[1]), shadowTurn4(around[2]), shadowTurn4(around[3]));
	}
	if (blockers < 0.5) { return 1.0; }
	// The filter below is never wider than the search, so a spot whose every tap is blocked lies in full shadow.
	if (blockers > f32(searchCount) - 0.5) { return 0.0; }
	let radius = clamp((depth - blockerDepth / blockers) * params.w, 1.0, widest);
	let count = select(16, 32, high);
	let scale = radius / sqrt(f32(count));
	var turned = mat4x2<f32>(first, shadowTurn(first), shadowTurn(shadowTurn(first)), shadowTurn(shadowTurn(shadowTurn(first))));
	var sum = 0.0;
	for (var i = 0; i < count; i += 4) {
		let r = scale * sqrt(vec4<f32>(f32(i)) + vec4<f32>(0.5, 1.5, 2.5, 3.5));
		sum += softShadowTap(uv, turned[0] * r.x, rect, texel, depth, slope)
			+ softShadowTap(uv, turned[1] * r.y, rect, texel, depth, slope)
			+ softShadowTap(uv, turned[2] * r.z, rect, texel, depth, slope)
			+ softShadowTap(uv, turned[3] * r.w, rect, texel, depth, slope);
		turned = mat4x2<f32>(shadowTurn4(turned[0]), shadowTurn4(turned[1]), shadowTurn4(turned[2]), shadowTurn4(turned[3]));
	}
	return sum / f32(count);
}

fn shadowCascade(index: i32, worldPos: vec3<f32>, normal: vec3<f32>) -> f32 {
	let params = frame.cascadeParams[index];
	let rect = frame.cascadeRects[index];
	let lp = frame.shadowMatrices[index] * vec4<f32>(worldPos + normal * params.y, 1.0);
	let ndc = lp.xyz / lp.w;
	let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
	if (uv.x < rect.x || uv.x > rect.z || uv.y < rect.y || uv.y > rect.w || ndc.z > 1.0) {
		return 1.0;
	}
	let depth = ndc.z - params.x;
	if ((fnk_features & FNK_HAS_SOFT_SHADOW) != 0u && params.w > 0.0) { return softShadow(index, uv, depth); }
	var sum = 0.0;
	for (var y = -1; y <= 1; y++) {
		for (var x = -1; x <= 1; x++) {
			// Clamped so the filter never reads the neighboring cascade's tile.
			let tap = clamp(uv + vec2<f32>(f32(x), f32(y)) * frame.shadowParams.xy, rect.xy, rect.zw);
			sum += textureSampleCompareLevel(shadowMap, shadowSampler, tap, depth);
		}
	}
	return sum / 9.0;
}

// Mirrors Lighting3D::SelectShadowCascade: the cascade ends at cascadeParams.z; its last tenth blends into the next.
fn shadowFactor(worldPos: vec3<f32>, normal: vec3<f32>) -> f32 {
	let range = length(worldPos - frame.relativeCameraPos.xyz);
	let maxRange = frame.shadowParams.w;
	if (range >= maxRange) {
		return 1.0;
	}
	let last = select(0, max(i32(frame.shadowParams.z) - 1, 0), (fnk_features & FNK_HAS_CASCADES) != 0u);
	var index = last;
	for (var i = 0; i < last; i++) {
		if (range < frame.cascadeParams[i].z) {
			index = i;
			break;
		}
	}
	var blend = 0.0;
	if (index < last) {
		let end = frame.cascadeParams[index].z;
		blend = clamp((range - end * 0.9) / (end * 0.1), 0.0, 1.0);
	}
	// A loop, not two calls: the compiler would inline the whole filter twice.
	var visibility = 0.0;
	for (var i = 0; i < select(1, 2, blend > 0.0); i++) {
		visibility += shadowCascade(index + i, worldPos, normal) * select(1.0 - blend, blend, i == 1);
	}
	let fade = smoothstep(maxRange * 0.85, maxRange, range);
	return mix(visibility, 1.0, fade);
}
)WGSL" R"WGSL(
// Mirrors Lighting3D::SelectPointShadowFace: +X, -X, +Y, -Y, +Z, -Z by the major axis seen from the light.
fn pointShadowFace(d: vec3<f32>) -> i32 {
	let a = abs(d);
	if (a.x >= a.y && a.x >= a.z) { return select(1, 0, d.x >= 0.0); }
	if (a.y >= a.z) { return select(3, 2, d.y >= 0.0); }
	return select(5, 4, d.z >= 0.0);
}

// Point/spot shadow: offsets grow with the texel size at the receiver's distance from the light.
fn localShadowFactor(light: Light, worldPos: vec3<f32>, normal: vec3<f32>) -> f32 {
	let toLight = light.positionRange.xyz - worldPos;
	var tile = i32(light.spot.z);
	// Every face of a point light has the same parameters.
	let params = localShadows.params[tile];
	let distance = length(toLight);
	let texel = params.x * distance;
	let p = worldPos + normal * (texel * params.z) + toLight * (texel * params.y / max(distance, 1e-4));
	if (light.directionType.w < 1.5) {
		// The offset point picks the face, so offsets near a cube edge never leave it.
		tile += pointShadowFace(p - light.positionRange.xyz);
	}
	let rect = localShadows.rects[tile];
	let lp = localShadows.matrices[tile] * vec4<f32>(p, 1.0);
	if (lp.w <= 0.0) {
		return 1.0;
	}
	let ndc = lp.xyz / lp.w;
	let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
	if (uv.x < rect.x || uv.x > rect.z || uv.y < rect.y || uv.y > rect.w || ndc.z > 1.0) {
		return 1.0;
	}
	var sum = 0.0;
	for (var y = -1; y <= 1; y++) {
		for (var x = -1; x <= 1; x++) {
			let tap = clamp(uv + vec2<f32>(f32(x), f32(y)) * localShadows.atlas.xy, rect.xy, rect.zw);
			sum += textureSampleCompareLevel(localShadowMap, shadowSampler, tap, ndc.z);
		}
	}
	return sum / 9.0;
}

// Screen-space ambient occlusion at this fragment, 1 when off. Depth-aware bilinear: texels of other surfaces (a
// different depth) are left out, so blended and displaced surfaces, which the AO prepass never saw, get 1.
fn screenAmbientOcclusion(fragCoord: vec2<f32>, worldPos: vec3<f32>) -> f32 {
	if ((fnk_features & FNK_HAS_AMBIENT_OCCLUSION) == 0u || frame.ambientOcclusion.x < 0.5) {
		return 1.0;
	}
	let size = vec2<i32>(textureDimensions(ambientOcclusionMap));
	// The blurred texel i is centred on coordinate i, not i + 0.5 (fs_blur averages texels i-2..i+1).
	let p = (fragCoord - frame.ambientOcclusionViewport.xy) * frame.ambientOcclusionViewport.zw * vec2<f32>(size);
	let base = vec2<i32>(floor(p));
	let f = p - floor(p);
	let depth = dot(worldPos - frame.relativeCameraPos.xyz, frame.ambientOcclusion.yzw);
	var sum = 0.0;
	var weight = 0.0;
	for (var i = 0; i < 4; i++) {
		let offset = vec2<i32>(i & 1, i >> 1u);
		let texel = textureLoad(ambientOcclusionMap, clamp(base + offset, vec2<i32>(0), size - vec2<i32>(1)), 0);
		let bilinear = select(1.0 - f.x, f.x, offset.x == 1) * select(1.0 - f.y, f.y, offset.y == 1);
		let w = bilinear * max(0.0, 1.0 - abs(texel.y - depth) / max(depth * 0.1, 1e-4));
		sum += texel.x * w;
		weight += w;
	}
	if (weight < 1e-4) {
		return 1.0;
	}
	return sum / weight;
}

// Light bounced onto this fragment from lit surfaces on screen (diffuse light = albedo * this); upsampled like
// screenAmbientOcclusion. Only called while frame.indirectDiffuse.x is 1.
fn screenIndirectDiffuse(fragCoord: vec2<f32>, worldPos: vec3<f32>) -> vec3<f32> {
	let size = vec2<i32>(textureDimensions(indirectDiffuseMap));
	let p = (fragCoord - frame.ambientOcclusionViewport.xy) * frame.ambientOcclusionViewport.zw * vec2<f32>(size);
	let base = vec2<i32>(floor(p));
	let f = p - floor(p);
	let depth = dot(worldPos - frame.relativeCameraPos.xyz, frame.ambientOcclusion.yzw);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var i = 0; i < 4; i++) {
		let offset = vec2<i32>(i & 1, i >> 1u);
		let texel = textureLoad(indirectDiffuseMap, clamp(base + offset, vec2<i32>(0), size - vec2<i32>(1)), 0);
		let bilinear = select(1.0 - f.x, f.x, offset.x == 1) * select(1.0 - f.y, f.y, offset.y == 1);
		let w = bilinear * max(0.0, 1.0 - abs(texel.a - depth) / max(depth * 0.1, 1e-4));
		sum += texel.rgb * w;
		weight += w;
	}
	if (weight < 1e-4) {
		return vec3<f32>(0.0);
	}
	return sum / weight;
}

// Jimenez et al. 2016: light bouncing between the occluding surfaces brightens bright albedos.
fn ambientOcclusionMultiBounce(visibility: f32, albedo: vec3<f32>) -> vec3<f32> {
	let a = 2.0404 * albedo - vec3<f32>(0.3324);
	let b = -4.7951 * albedo + vec3<f32>(0.6417);
	let c = 2.7552 * albedo + vec3<f32>(0.6903);
	let x = vec3<f32>(visibility);
	return max(x, ((x * a + b) * x + c) * x);
}

// Lagarde and de Rousiers 2014: occlusion of the reflected sky, sharper for glossy surfaces.
fn specularOcclusion(NoV: f32, visibility: f32, roughness: f32) -> f32 {
	return clamp(pow(NoV + visibility, exp2(-16.0 * roughness - 1.0)) - 1.0 + visibility, 0.0, 1.0);
}

@fragment
fn fs_outline(in: VertexOutput) -> @location(0) f32 {
    let coverage = clamp(in.color.a * textureSample(baseTexture, baseSampler, in.uv).a, 0.0, 1.0);
    if (in.surface.w > 1.5 && coverage < material.params.x) { discard; }
    if (in.surface.w > 0.5 && in.surface.w < 1.5 && coverage == 0.0) { discard; }
    return 1.0;
}

struct SurfaceSample {
    albedo: vec3<f32>,
    emissive: vec3<f32>,
    normal: vec3<f32>,
    mr: vec4<f32>,
    occlusion: f32,
    coverage: f32,
};

fn sampleSurface(in: VertexOutput) -> SurfaceSample {
    // Per-draw uniform branches keep derivatives valid. Missing maps used to sample
    // the white fallback even when all five texture slots were empty.
    let maps = u32(material.params.w);
    var texel = vec4<f32>(1.0);
    if ((maps & 1u) != 0u) { texel = textureSample(baseTexture, baseSampler, in.uv); }
    var emissive = in.emissive;
    if ((maps & 8u) != 0u) {
        emissive *= srgbToLinear(textureSample(emissiveTexture, emissiveSampler, in.uv).rgb);
    }
    var mr = vec4<f32>(1.0);
    if ((maps & 4u) != 0u) { mr = textureSample(metallicRoughnessTexture, metallicRoughnessSampler, in.uv); }
    var occlusion = 1.0;
    if ((maps & 16u) != 0u) {
        occlusion = mix(1.0, textureSample(occlusionTexture, occlusionSampler, in.uv).r, material.params.z);
    }
    var n = normalize(in.normal);
    if (material.params.y > 0.0) {
        let normalTexel = textureSample(normalTexture, normalSampler, in.uv).xyz * 2.0 - 1.0;
        let dp1 = dpdx(in.worldPos);
        let dp2 = dpdy(in.worldPos);
        let duv1 = dpdx(in.uv);
        let duv2 = dpdy(in.uv);
        // Authored tangents survive node transforms and CPU/GPU skinning. Legacy/procedural
        // meshes use UV derivatives, with a geometric-normal fallback for degenerate UVs.
        var t = in.tangent.xyz - n * dot(n, in.tangent.xyz);
        var b = cross(n, t) * in.tangent.w;
        if (abs(in.tangent.w) < 0.5 || dot(t, t) < 1e-12) {
            let uvDet = duv1.x * duv2.y - duv1.y * duv2.x;
            let direction = select(1.0, -1.0, uvDet < 0.0);
            t = (dp1 * duv2.y - dp2 * duv1.y) * direction;
            t -= n * dot(n, t);
            b = cross(n, t) * direction;
            if (abs(uvDet) < 1e-12) { t = vec3<f32>(0.0); b = vec3<f32>(0.0); }
        }
        if (dot(t, t) > 1e-12 && dot(b, b) > 1e-12) {
            let mapped = normalize(t) * normalTexel.x * material.params.y
                + normalize(b) * normalTexel.y * material.params.y + n * normalTexel.z;
            if (dot(mapped, mapped) > 1e-12) { n = normalize(mapped); }
        }
    }
    var albedo: vec3<f32>;
    if (material.flags.x > 0.5) {
        albedo = in.color.rgb * srgbToLinear(texel.rgb);
    } else {
        albedo = srgbToLinear(in.color.rgb * texel.rgb);
    }
    let coverage = clamp(in.color.a * texel.a, 0.0, 1.0);
    return SurfaceSample(albedo, emissive, n, mr, occlusion, coverage);
}

fn shadeSurface(in: VertexOutput, front: bool, surfaceSample: SurfaceSample) -> vec4<f32> {
    setShadowSurface(normalize(select(-in.normal, in.normal, front || material.flags.y < 0.5)), in.clip_position.xy);
    let albedo = surfaceSample.albedo;
    let emissive = surfaceSample.emissive;
    var n = surfaceSample.normal;
    let mr = surfaceSample.mr;
    let occlusion = surfaceSample.occlusion;
    let coverage = surfaceSample.coverage;
    let transparent = in.surface.w > 0.5 && in.surface.w < 1.5;
    let alpha = select(1.0, coverage, transparent);
    if (in.surface.z < 0.5) {
        return vec4<f32>(encodeOutput(applyFog(albedo + emissive, in.worldPos, in.fogged)), alpha);
    }
    let metallic = clamp(in.surface.x * mr.b, 0.0, 1.0);
    let roughness = clamp(in.surface.y * mr.g, 0.045, 1.0);
    let a = roughness * roughness;
    if (material.flags.y > 0.5 && !front) { n = -n; }
	let v = normalize(frame.relativeCameraPos.xyz - in.worldPos);
	let NoV = max(dot(n, v), 1e-4);
	let f0 = mix(vec3<f32>(0.04), albedo, metallic);
	let diffuseColor = albedo * (1.0 - metallic);

	var color = vec3<f32>(0.0);
	let count = min(u32(frame.params.x), MAX_LIGHTS);
	let shadowedLight = i32(frame.params.w);
	for (var i = 0u; i < count; i++) {
		let light = lights.items[i];
		let lightType = light.directionType.w;
		var l = -light.directionType.xyz;
		var attenuation = 1.0;
		if ((fnk_features & FNK_HAS_LOCAL_LIGHTS) != 0u && lightType > 0.5) {
			let toLight = light.positionRange.xyz - in.worldPos;
			let distanceSq = dot(toLight, toLight);
			let rangeSq = light.positionRange.w * light.positionRange.w;
			if (distanceSq >= rangeSq || dot(n, toLight) <= 0.0) {
				continue;
			}
			l = toLight * inverseSqrt(max(distanceSq, 1e-8));
			attenuation = pointAttenuation(distanceSq, rangeSq);
			if (lightType > 1.5) {
				let cosAngle = dot(-l, light.directionType.xyz);
				let t = clamp((cosAngle - light.spot.y) / max(light.spot.x - light.spot.y, 1e-4), 0.0, 1.0);
				attenuation *= t * t;
			}
		}
		let NoL = dot(n, l);
		if (NoL <= 0.0 || attenuation <= 0.0) {
			continue;
		}
		if ((fnk_features & FNK_HAS_SUN_SHADOW) != 0u && i32(i) == shadowedLight) {
			attenuation *= shadowFactor(in.worldPos, n);
		}
		else if ((fnk_features & FNK_HAS_LOCAL_SHADOWS) != 0u && light.spot.z >= 0.0) {
			attenuation *= localShadowFactor(light, in.worldPos, n);
		}
		let h = normalize(l + v);
		let NoH = max(dot(n, h), 0.0);
		let VoH = max(dot(v, h), 0.0);
		let f = fresnelSchlick(VoH, f0);
		let specular = distributionGGX(NoH, a) * visibilitySmithGGX(NoV, NoL, a) * f;
		let diffuse = diffuseColor * (vec3<f32>(1.0) - f) / PI;
		// Scaled by PI so a white light of intensity 1 lights a white surface head-on to 1.
		color += (diffuse + specular) * light.radiance.rgb * (attenuation * NoL * PI);
	}

	let skyStrength = frame.ambient.w;
	var ambientDiffuse = frame.ambient.rgb;
	var ambientSpecular = frame.ambient.rgb;
	if ((fnk_features & FNK_HAS_ENVIRONMENT) != 0u && environment.params.x > 0.5) {
		// Dominant direction of the GGX lobe, towards the normal for rough surfaces (Lagarde and de Rousiers 2014).
		let r = reflect(-v, n);
		let smoothness = 1.0 - a;
		ambientDiffuse += environmentIrradiance(n);
		ambientSpecular += sampleEnvironment(normalize(mix(n, r, smoothness * (sqrt(smoothness) + a))), roughness);
	}
	else if (skyStrength > 0.0) {
		let r = reflect(-v, n);
		ambientDiffuse += skyColor(n) * skyStrength;
		ambientSpecular += skyColor(normalize(mix(r, n, a))) * skyStrength;
	}
	var volume = FnkVolumeLight(vec3<f32>(0.0), 0.0, 0.0);
	if ((fnk_features & FNK_HAS_LIGHT_VOLUMES) != 0u && fnk_lightVolumes.info.x > 0.5) {
		volume = fnk_volumeLight(in.worldPos, n, reflect(-v, n));
		ambientDiffuse = mix(ambientDiffuse, frame.ambient.rgb, volume.weight) + volume.light;
		ambientSpecular = fnk_volumeSpecular(ambientSpecular, frame.ambient.rgb, volume);
	}
	if ((fnk_features & FNK_HAS_REFLECTION_PROBES) != 0u && environment.params.w > 0.5) {
		let smoothness = 1.0 - a;
		ambientSpecular = reflectionProbes(ambientSpecular, in.worldPos, normalize(mix(n, reflect(-v, n), smoothness * (sqrt(smoothness) + a))), roughness);
	}
	let reflectance = envBRDF(f0, roughness, NoV);
	let screenOcclusion = screenAmbientOcclusion(in.clip_position.xy, in.worldPos);
	if (screenOcclusion < 1.0) {
		let visibility = min(occlusion, screenOcclusion);
		color += diffuseColor * ambientDiffuse * ambientOcclusionMultiBounce(visibility, diffuseColor)
			+ reflectance * ambientSpecular * specularOcclusion(NoV, visibility, roughness);
	}
	else {
		color += (diffuseColor * ambientDiffuse + reflectance * ambientSpecular) * occlusion;
	}
	if ((fnk_features & FNK_HAS_INDIRECT_DIFFUSE) != 0u && frame.indirectDiffuse.x > 0.5) {
		color += diffuseColor * fnk_volumeBounce(screenIndirectDiffuse(in.clip_position.xy, in.worldPos), volume) * occlusion;
	}
	color += emissive;

	// Reflected light isn't filtered by the surface's transparency: glass and water turn mirror-like at grazing angles.
	let fresnelAlpha = clamp(alpha + (1.0 - alpha) * max(reflectance.r, max(reflectance.g, reflectance.b)), 0.0, 1.0);
	return vec4<f32>(encodeOutput(applyFog(toneMap(color * frame.cameraPos.w), in.worldPos, in.fogged)),
		select(alpha, fresnelAlpha, transparent));
}

// Keep discard out of opaque entry points so hidden fragments can fail depth early.
@fragment
fn fs_cutout(in: VertexOutput, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
    let s = sampleSurface(in);
    // discard alone lets the shader run on.
    if (s.coverage < material.params.x) { discard; return vec4<f32>(0.0); }
    return shadeSurface(in, front, s);
}

// Opaque materials without maps need no UV, tangent, or derivatives.
struct SolidOutput {
    @builtin(position) clip_position: vec4<f32>,
    @location(0) worldPos: vec3<f32>,
    @location(1) normal: vec3<f32>,
    @location(2) color: vec3<f32>,
    @location(3) emissive: vec3<f32>,
    @location(4) @interpolate(flat) surface: vec4<f32>,
};

@vertex
fn vs_solid(@location(0) position: vec3<f32>, @location(1) normal: vec3<f32>,
            @location(3) m0: vec4<f32>, @location(4) m1: vec4<f32>,
            @location(5) m2: vec4<f32>, @location(6) m3: vec4<f32>,
            @location(7) n0: vec4<f32>, @location(8) n1: vec4<f32>, @location(9) n2: vec4<f32>,
            @location(10) color: vec4<f32>, @location(11) emissive: vec4<f32>,
            @location(12) surface: vec4<f32>) -> SolidOutput {
    let world = mat4x4<f32>(m0, m1, m2, m3) * vec4<f32>(position, 1.0);
    let n = mat3x3<f32>(n0.xyz, n1.xyz, n2.xyz) * normal;
    return SolidOutput(frame.viewProj * world, world.xyz, n, color.rgb, emissive.rgb,
        vec4<f32>(surface.xyz, emissive.w));
}

@fragment
fn fs_solid(in: SolidOutput, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
    var v: VertexOutput;
    v.clip_position = in.clip_position;
    v.worldPos = in.worldPos;
    v.normal = in.normal;
    v.surface = vec4<f32>(in.surface.xyz, 0.0);
    v.fogged = in.surface.w;
    var albedo = in.color;
    if (material.flags.x <= 0.5) { albedo = srgbToLinear(in.color); }
    let s = SurfaceSample(albedo, in.emissive, normalize(in.normal), vec4<f32>(1.0), 1.0, 1.0);
    return shadeSurface(v, front, s);
}

@fragment
fn fs_main(in: VertexOutput, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
	return shadeSurface(in, front, sampleSurface(in));
}

struct OitOutput {
	@location(0) accum:  vec4<f32>,  // sum of premultiplied color * weight, sum of alpha * weight (additive)
	@location(1) reveal: vec4<f32>,  // r: product of (1 - alpha), applied by the blend state
};

// Weighted blended order-independent transparency (McGuire & Bavoil 2013, eq. 7 on the camera distance). The cap
// stays far below the paper's 3e3 so dozens of near layers still fit RGBA16F.
@fragment
fn fs_oit(in: VertexOutput, @builtin(front_facing) front: bool) -> OitOutput {
	let color = shadeSurface(in, front, sampleSurface(in));
	let alpha = clamp(color.a, 0.0, 1.0);
	let z = length(in.worldPos - frame.relativeCameraPos.xyz);
	let weight = alpha * clamp(10.0 / (1e-5 + pow(z / 5.0, 2.0) + pow(z / 200.0, 6.0)), 1e-2, 300.0);
	var out: OitOutput;
	out.accum = vec4<f32>(color.rgb * weight, weight);
	out.reveal = vec4<f32>(alpha);
	return out;
}
)WGSL";

	inline constexpr const char* k_Shadow3DWGSL = R"WGSL(
struct ShadowFrame { lightViewProj: mat4x4<f32>, };
struct MaterialParameters { params: vec4<f32>, flags: vec4<f32>, };
@group(0) @binding(0) var<uniform> shadowFrame: ShadowFrame;
@group(1) @binding(0) var baseTexture: texture_2d<f32>;
@group(1) @binding(1) var baseSampler: sampler;
@group(1) @binding(10) var<uniform> material: MaterialParameters;
struct VertexInput {
    @location(0) position: vec3<f32>,
    @location(2) uv: vec2<f32>,
    @location(3) model0: vec4<f32>,
    @location(4) model1: vec4<f32>,
    @location(5) model2: vec4<f32>,
    @location(6) model3: vec4<f32>,
    @location(10) color: vec4<f32>,
    @location(12) surface: vec4<f32>,
    @location(13) uvTransform: vec4<f32>,
};
struct VertexOutput {
    @builtin(position) position: vec4<f32>,
    @location(0) uv: vec2<f32>,
    @location(1) @interpolate(flat) alphaSurface: vec2<f32>,
};
@vertex
fn vs_depth(@location(0) position: vec3<f32>, @location(3) m0: vec4<f32>, @location(4) m1: vec4<f32>,
            @location(5) m2: vec4<f32>, @location(6) m3: vec4<f32>) -> @builtin(position) vec4<f32> {
    return shadowFrame.lightViewProj * mat4x4<f32>(m0, m1, m2, m3) * vec4<f32>(position, 1.0);
}
@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
    let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
    var out: VertexOutput;
    out.position = shadowFrame.lightViewProj * model * vec4<f32>(in.position, 1.0);
    out.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
    out.alphaSurface = vec2<f32>(in.color.a, in.surface.w);
    return out;
}
@fragment
fn fs_main(in: VertexOutput) {
    let coverage = clamp(textureSample(baseTexture, baseSampler, in.uv).a * in.alphaSurface.x, 0.0, 1.0);
    if (in.alphaSurface.y > 1.5 && coverage < material.params.x) { discard; }
    // Dithered transparent shadow (flags.z): a 4x4 ordered pattern keeps 'coverage' of the texels; the PCF filter averages it.
    if (in.alphaSurface.y > 0.5 && in.alphaSurface.y < 1.5 && material.flags.z > 0.5) {
        var bayer = array<f32, 16>(0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
        let cell = vec2<u32>(in.position.xy) % vec2<u32>(4u);
        if (coverage <= (bayer[cell.y * 4u + cell.x] + 0.5) / 16.0) { discard; }
    }
}
)WGSL";
} // namespace Funke::BuiltInShaders

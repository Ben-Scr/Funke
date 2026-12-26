#include "pch.hpp"
#include "Graphics/CustomShader.hpp"
#include "Components/Graphics/MaterialInstanceValuesComponent.hpp"
#include "Graphics/ComputeShader.hpp"
#include "Graphics/SceneSurface2D.hpp"
#if FUNKE_WITH_3D
#include "Graphics/Shaders/LightProbeVolume.hpp"
#endif
#include "Graphics/Shaders/MaskSliceWGSL.hpp"
#include "Graphics/Shaders/MeshFeatures.hpp"
#include "Utils/CharConv.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <unordered_set>

namespace Funke {
	namespace {
		constexpr const char* k_CommonPrelude = R"WGSL(
struct Globals {
	view: mat4x4<f32>,
	projection: mat4x4<f32>,
	viewProj: mat4x4<f32>,
	invViewProj: mat4x4<f32>,
	cameraPosition: vec4<f32>,
	time: f32,
	deltaTime: f32,
	frame: f32,
	fnk_pad0: f32,
	screenSize: vec4<f32>,
};

@group(1) @binding(0) var<uniform> globals: Globals;

fn srgbToLinear(c: vec3<f32>) -> vec3<f32> {
	let x = max(c, vec3<f32>(0.0));
	let lo = x / 12.92;
	let hi = pow((x + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
	return select(hi, lo, x <= vec3<f32>(0.04045));
}

fn linearToSrgb(c: vec3<f32>) -> vec3<f32> {
	let x = max(c, vec3<f32>(0.0));
	let lo = x * 12.92;
	let hi = 1.055 * pow(x, vec3<f32>(1.0 / 2.4)) - vec3<f32>(0.055);
	return select(hi, lo, x <= vec3<f32>(0.0031308));
}
)WGSL";

		// Mirrors the lighting of the built-in WGSL in Shaders/Mesh.hpp. Keep both in step.
		constexpr const char* k_Mesh3DPrelude = FUNKE_MESH_FEATURES_WGSL R"WGSL(
const FNK_PI: f32 = 3.14159265;

struct FnkFrame {
	viewProj: mat4x4<f32>,
	lightViewProj: mat4x4<f32>,
	cameraPos: vec4<f32>,
	ambient: vec4<f32>,
	skyTop: vec4<f32>,
	skyHorizon: vec4<f32>,
	skyGround: vec4<f32>,
	params: vec4<f32>,
	shadowParams: vec4<f32>,
	fogColor: vec4<f32>,
	fogParams: vec4<f32>,
    worldOrigin: vec4<f32>,
    relativeCameraPos: vec4<f32>,
	shadowMatrices: array<mat4x4<f32>, 4>,
	cascadeRects: array<vec4<f32>, 4>,
	cascadeParams: array<vec4<f32>, 4>,
	ambientOcclusion: vec4<f32>,
	ambientOcclusionViewport: vec4<f32>,
	indirectDiffuse: vec4<f32>,
};

struct FnkLight {
	positionRange: vec4<f32>,
	directionType: vec4<f32>,
	radiance: vec4<f32>,
	spot: vec4<f32>,
};

struct FnkLights {
	items: array<FnkLight, 64>,
};

struct FnkLocalShadows {
	matrices: array<mat4x4<f32>, 8>,
	rects: array<vec4<f32>, 8>,
	params: array<vec4<f32>, 8>,
	atlas: vec4<f32>,
};

@group(0) @binding(0) var<uniform> fnk_frame: FnkFrame;
@group(0) @binding(1) var<uniform> fnk_lights: FnkLights;
@group(0) @binding(2) var fnk_shadowMap: texture_depth_2d;
@group(0) @binding(3) var fnk_shadowSampler: sampler_comparison;
@group(0) @binding(4) var<uniform> fnk_localShadows: FnkLocalShadows;
@group(0) @binding(5) var fnk_localShadowMap: texture_depth_2d;
@group(0) @binding(6) var fnk_ambientOcclusionMap: texture_2d<f32>;

struct FnkReflectionProbe {
	toLocal: array<vec4<f32>, 3>,  // rows: camera-relative world -> box space
	box:     vec4<f32>,            // xyz = half size, w = blend distance
	capture: vec4<f32>,            // xyz = capture point in box space
	params:  vec4<f32>,            // x = cube index, y = intensity, z = 1 with box projection, w = last mip
};

struct FnkEnvironment {
	params: vec4<f32>,
	rotation: vec4<f32>,
	probes: array<FnkReflectionProbe, 8>,
};

@group(0) @binding(7) var fnk_environmentSpecularMap: texture_cube<f32>;
@group(0) @binding(8) var fnk_environmentIrradianceMap: texture_cube<f32>;
@group(0) @binding(9) var fnk_environmentSampler: sampler;
@group(0) @binding(10) var<uniform> fnk_environment: FnkEnvironment;
@group(0) @binding(11) var fnk_indirectDiffuseMap: texture_2d<f32>;
@group(0) @binding(12) var fnk_reflectionProbeMap: texture_cube_array<f32>;

struct VertexData {
    // Add small world-space motion here without rounding it into a large absolute coordinate.
    positionOffset: vec3<f32>,
    cameraRelativePosition: vec3<f32>,
	localPosition: vec3<f32>,
	localNormal: vec3<f32>,
	worldPosition: vec3<f32>,
	worldNormal: vec3<f32>,
	uv: vec2<f32>,
	color: vec4<f32>,
	model: mat4x4<f32>,
};

struct SurfaceInput {
    relativePosition: vec3<f32>,
    cameraRelativePosition: vec3<f32>,
	worldPosition: vec3<f32>,
	worldNormal: vec3<f32>,
	viewDirection: vec3<f32>,
	localPosition: vec3<f32>,
	objectPosition: vec3<f32>,
	uv: vec2<f32>,
	screenUV: vec2<f32>,
	color: vec4<f32>,
	frontFacing: bool,
	// Screen-space ambient occlusion here (0 = fully occluded), 1 when the project's Ambient Occlusion is off.
	ambientOcclusion: f32,
	// Light bounced here from lit surfaces on screen, linear; diffuse light = albedo * this. 0 when the project's
	// Indirect Light is off.
	indirectDiffuse: vec3<f32>,
};

struct SurfaceOutput {
	baseColor: vec3<f32>,
	alpha: f32,
	metallic: f32,
	roughness: f32,
	normal: vec3<f32>,
	emissive: vec3<f32>,
	unlit: bool,
};

fn defaultSurface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.baseColor = in.color.rgb;
	out.alpha = in.color.a;
	out.metallic = 0.0;
	out.roughness = 0.5;
	out.normal = in.worldNormal;
	out.emissive = vec3<f32>(0.0);
	out.unlit = false;
	return out;
}
)WGSL";

		// `// @sceneInputs`: group 2 holds a copy of the scene behind blended surfaces (Renderer3DSceneInputs.cpp).
		constexpr const char* k_Mesh3DScenePrelude = R"WGSL(
struct FnkSceneInputs {
	invViewProj: mat4x4<f32>,
	// x: 1 when the scene colour was captured, y: depth (0 none, 1 single-sample, >1 sample count),
	// z, w: unused.
	params: vec4<f32>,
};
@group(2) @binding(0) var fnk_sceneColor: texture_2d<f32>;
@group(2) @binding(1) var fnk_sceneSampler: sampler;
@group(2) @binding(2) var fnk_sceneDepth: texture_depth_2d;
@group(2) @binding(3) var fnk_sceneDepthMsaa: texture_depth_multisampled_2d;
@group(2) @binding(4) var<uniform> fnk_scene: FnkSceneInputs;

// in.screenUV -> UV of the captured target (screenUV is relative to globals.screenSize).
fn fnk_sceneTexUV(uv: vec2<f32>) -> vec2<f32> {
	return uv * globals.screenSize.xy / vec2<f32>(textureDimensions(fnk_sceneColor));
}

// True when the scene behind could be captured (an offscreen 3D target: MSAA, post-processing, render scale or editor view).
fn hasSceneInputs() -> bool {
	return fnk_scene.params.x > 0.5;
}

// The opaque scene (and blended surfaces without @sceneInputs) behind this pixel, as display (sRGB) colour after
// tone mapping, like a PostProcess shader's screenColor. Safe in non-uniform control flow.
fn sampleSceneColor(uv: vec2<f32>) -> vec3<f32> {
	if (fnk_scene.params.x < 0.5) { return vec3<f32>(0.0); }
	let c = textureSampleLevel(fnk_sceneColor, fnk_sceneSampler, clamp(fnk_sceneTexUV(uv), vec2<f32>(0.0), vec2<f32>(1.0)), 0.0).rgb;
	// The mesh pass encodes to sRGB itself only on non-sRGB targets; otherwise the stored (and read) colour is linear.
	if (fnk_frame.params.z < 0.5) { return linearToSrgb(c); }
	return c;
}

// Raw WebGPU depth of the opaque scene (0 near, 1 far; 1 where nothing was drawn or no depth is available).
fn sampleSceneDepth(uv: vec2<f32>) -> f32 {
	let mode = fnk_scene.params.y;
	if (mode < 0.5) { return 1.0; }
	if (mode > 1.5) {
		let size = vec2<i32>(textureDimensions(fnk_sceneDepthMsaa));
		let p = clamp(vec2<i32>(uv * globals.screenSize.xy), vec2<i32>(0), size - 1);
		var depth = 1.0;
		for (var i = 0; i < i32(mode); i++) {
			depth = min(depth, textureLoad(fnk_sceneDepthMsaa, p, i));
		}
		return depth;
	}
	let size = vec2<i32>(textureDimensions(fnk_sceneDepth));
	return textureLoad(fnk_sceneDepth, clamp(vec2<i32>(uv * globals.screenSize.xy), vec2<i32>(0), size - 1), 0);
}

// World position of the scene surface seen at uv with the given depth (as from sampleSceneDepth).
fn sceneWorldPosition(uv: vec2<f32>, depth: f32) -> vec3<f32> {
	let p = fnk_scene.invViewProj * vec4<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
	return p.xyz / p.w + fnk_frame.worldOrigin.xyz;
}

// Distance in metres from this fragment to the scene surface behind it along the view ray (depth fade, shore foam,
// soft intersections); a large value where nothing was drawn behind.
fn sceneDepthDifference(uv: vec2<f32>, fragmentWorldPosition: vec3<f32>) -> f32 {
	let depth = sampleSceneDepth(uv);
	if (depth >= 0.999999) { return 1.0e6; }
	return length(sceneWorldPosition(uv, depth) - fragmentWorldPosition);
}
)WGSL";

		// `// @reflection`: group 3 holds the camera's planar reflection (Renderer3DReflections.cpp).
		constexpr const char* k_Mesh3DReflectionPrelude = R"WGSL(
struct FnkReflection {
	// xy = origin of the camera viewport in target pixels, zw = 1 / its size in pixels.
	viewport: vec4<f32>,
	// x: 1 when the image holds this camera's planar reflection, y: plane height (world y of the plane point),
	// zw: unused.
	params: vec4<f32>,
};
@group(3) @binding(0) var fnk_reflectionMap: texture_2d<f32>;
@group(3) @binding(1) var fnk_reflectionSampler: sampler;
@group(3) @binding(2) var<uniform> fnk_reflection: FnkReflection;

// True when a Planar Reflection of the scene was rendered for this camera (the camera is above its plane).
fn hasReflection() -> bool {
	return fnk_reflection.params.x > 0.5;
}

// The scene mirrored at the Planar Reflection plane, seen at this screen uv (in.screenUV, offset it for ripples), as
// display (sRGB) colour after tone mapping like sampleSceneColor; black without a reflection. Safe in non-uniform
// control flow.
fn sampleReflection(uv: vec2<f32>) -> vec3<f32> {
	if (fnk_reflection.params.x < 0.5) { return vec3<f32>(0.0); }
	let local = (uv * globals.screenSize.xy - fnk_reflection.viewport.xy) * fnk_reflection.viewport.zw;
	// The mirrored pass is drawn left-right flipped, which keeps its triangle winding.
	let flipped = clamp(vec2<f32>(1.0 - local.x, local.y), vec2<f32>(0.0), vec2<f32>(1.0));
	return textureSampleLevel(fnk_reflectionMap, fnk_reflectionSampler, flipped, 0.0).rgb;
}
)WGSL";

		constexpr const char* k_Mesh3DEntryPoints = R"WGSL(
struct FnkVertexInput {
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
	@location(10) color:       vec4<f32>,
	@location(11) emissive:    vec4<f32>,
	@location(12) surface:     vec4<f32>,
	@location(13) uvTransform: vec4<f32>,
};

struct FnkVaryings {
	@builtin(position) clip: vec4<f32>,
	@location(0) worldPosition: vec3<f32>,
	@location(1) worldNormal: vec3<f32>,
	@location(2) uv: vec2<f32>,
	@location(3) color: vec4<f32>,
	@location(4) localPosition: vec3<f32>,
	@location(5) objectPosition: vec3<f32>,
	@location(6) @interpolate(flat) fogged: f32,
};

@vertex
fn vs_main(in: FnkVertexInput) -> FnkVaryings {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let normalMatrix = mat3x3<f32>(in.normal0.xyz, in.normal1.xyz, in.normal2.xyz);
	var v: VertexData;
	v.localPosition = in.position;
	v.localNormal = in.normal;
	let relative = (model * vec4<f32>(in.position, 1.0)).xyz;
    let absolute = relative + fnk_frame.worldOrigin.xyz;
    v.worldPosition = absolute;
    v.positionOffset = vec3<f32>(0.0);
    v.cameraRelativePosition = relative - fnk_frame.relativeCameraPos.xyz;
	v.worldNormal = normalMatrix * in.normal;
	v.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
	v.color = in.color;
	v.model = model;
    v.model[3] = vec4<f32>(model[3].xyz + fnk_frame.worldOrigin.xyz, 1.0);
	FNK_VERTEX_CALL
    let displaced = relative + (v.worldPosition - absolute) + v.positionOffset;
	var out: FnkVaryings;
	out.clip = fnk_frame.viewProj * vec4<f32>(displaced, 1.0);
	out.worldPosition = displaced;
	out.worldNormal = v.worldNormal;
	out.uv = v.uv;
	out.color = v.color;
	out.localPosition = v.localPosition;
	out.objectPosition = model[3].xyz + fnk_frame.worldOrigin.xyz;
	out.fogged = in.emissive.w;
	return out;
}

// Depth-only shadow pass, so fn vertex moves the shadow too.
@vertex
fn vs_shadow(in: FnkVertexInput) -> @builtin(position) vec4<f32> {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let normalMatrix = mat3x3<f32>(in.normal0.xyz, in.normal1.xyz, in.normal2.xyz);
	var v: VertexData;
	v.localPosition = in.position;
	v.localNormal = in.normal;
	let relative = (model * vec4<f32>(in.position, 1.0)).xyz;
    let absolute = relative + fnk_frame.worldOrigin.xyz;
    v.worldPosition = absolute;
    v.positionOffset = vec3<f32>(0.0);
    v.cameraRelativePosition = relative - fnk_frame.relativeCameraPos.xyz;
	v.worldNormal = normalMatrix * in.normal;
	v.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
	v.color = in.color;
	v.model = model;
    v.model[3] = vec4<f32>(model[3].xyz + fnk_frame.worldOrigin.xyz, 1.0);
	FNK_VERTEX_CALL
    let displaced = relative + (v.worldPosition - absolute) + v.positionOffset;
	return fnk_frame.lightViewProj * vec4<f32>(displaced, 1.0);
}

struct FnkAoVaryings {
	@builtin(position) clip: vec4<f32>,
	@location(0) worldNormal: vec3<f32>,
	@location(1) viewDepth: f32,
};

struct FnkAoOutput {
	@location(0) depth: f32,
	@location(1) normal: vec4<f32>,
};

// Ambient occlusion prepass (Renderer3DAmbientOcclusion.cpp): view depth and world normal, so fn vertex moves it too.
@vertex
fn vs_ao(in: FnkVertexInput) -> FnkAoVaryings {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let normalMatrix = mat3x3<f32>(in.normal0.xyz, in.normal1.xyz, in.normal2.xyz);
	var v: VertexData;
	v.localPosition = in.position;
	v.localNormal = in.normal;
	let relative = (model * vec4<f32>(in.position, 1.0)).xyz;
    let absolute = relative + fnk_frame.worldOrigin.xyz;
    v.worldPosition = absolute;
    v.positionOffset = vec3<f32>(0.0);
    v.cameraRelativePosition = relative - fnk_frame.relativeCameraPos.xyz;
	v.worldNormal = normalMatrix * in.normal;
	v.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
	v.color = in.color;
	v.model = model;
    v.model[3] = vec4<f32>(model[3].xyz + fnk_frame.worldOrigin.xyz, 1.0);
	FNK_VERTEX_CALL
    let displaced = relative + (v.worldPosition - absolute) + v.positionOffset;
	var out: FnkAoVaryings;
	out.clip = fnk_frame.viewProj * vec4<f32>(displaced, 1.0);
	out.worldNormal = v.worldNormal;
	out.viewDepth = dot(displaced - fnk_frame.relativeCameraPos.xyz, fnk_frame.ambientOcclusion.yzw);
	return out;
}

@fragment
fn fs_ao(in: FnkAoVaryings, @builtin(front_facing) frontFacing: bool) -> FnkAoOutput {
	var n = normalize(in.worldNormal);
	if (!frontFacing) {
		n = -n;
	}
	return FnkAoOutput(in.viewDepth, vec4<f32>(n * 0.5 + vec3<f32>(0.5), 1.0));
}

// Light probe faces: a back face is the inside of a solid object, marked by a negative depth.
@fragment
fn fs_probe(in: FnkAoVaryings, @builtin(front_facing) frontFacing: bool) -> FnkAoOutput {
	return FnkAoOutput(select(-in.viewDepth, in.viewDepth, frontFacing), vec4<f32>(0.5, 0.5, 0.5, 1.0));
}

// Same as toneMap in the mesh shader.
fn fnk_toneMap(c: vec3<f32>) -> vec3<f32> {
	if (fnk_frame.params.y > 9.5) {
		let mode = fnk_frame.params.y - 10.0;
		let shown = fnk_toneMapDisplay(c, mode);
		if (mode > 0.5 && mode < 1.5) { return shown; }
		return max(shown, c / select(1.0, 7.2417, mode > 1.5));
	}
	return fnk_toneMapDisplay(c, fnk_frame.params.y);
}

fn fnk_toneMapDisplay(c: vec3<f32>, mode: f32) -> vec3<f32> {
	if (mode < -0.5) { return c; }  // reflection probe captures
	if (mode < 0.5) {
		return clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
	}
	if (mode < 1.5) {
		return c / (vec3<f32>(1.0) + c);
	}
	return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), vec3<f32>(0.0), vec3<f32>(1.0));
}

fn fnk_encodeOutput(c: vec3<f32>) -> vec3<f32> {
	if (fnk_frame.params.z > 0.5) {
		return linearToSrgb(c);
	}
	return c;
}

)WGSL" R"WGSL(
fn fnk_environmentDirection(d: vec3<f32>) -> vec3<f32> {
	let c = fnk_environment.rotation.x;
	let s = fnk_environment.rotation.y;
	return vec3<f32>(c * d.x + s * d.z, d.y, -s * d.x + c * d.z);
}

// Linear radiance arriving from `direction` (world space), blurred like a GGX lobe of `roughness` (0 = mirror, 1 =
// fully rough). With the camera's Environment Lighting on it is the prefiltered environment; otherwise the camera's sky
// gradient (Sky Top / Horizon / Ground). Safe in non-uniform control flow.
fn sampleEnvironment(direction: vec3<f32>, roughness: f32) -> vec3<f32> {
	if ((fnk_features & FNK_HAS_ENVIRONMENT) == 0u || fnk_environment.params.x < 0.5) { return fnk_skyColor(normalize(direction)); }
	let lod = clamp(roughness, 0.0, 1.0) * fnk_environment.params.z;
	return textureSampleLevel(fnk_environmentSpecularMap, fnk_environmentSampler, fnk_environmentDirection(direction), lod).rgb
		* fnk_environment.params.y;
}

// Replaces the environment, sky and flat ambient `light` seen along `direction` by the local reflection probes around
// `position` (camera-relative world), each fading in from the walls of its box; later probes cover earlier ones.
fn fnk_reflectionProbes(light: vec3<f32>, position: vec3<f32>, direction: vec3<f32>, roughness: f32) -> vec3<f32> {
	var result = light;
	let count = i32(fnk_environment.params.w);
	for (var i = 0; i < count; i++) {
		let row0 = fnk_environment.probes[i].toLocal[0];
		let row1 = fnk_environment.probes[i].toLocal[1];
		let row2 = fnk_environment.probes[i].toLocal[2];
		let box = fnk_environment.probes[i].box;
		let params = fnk_environment.probes[i].params;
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
			let hit = local + ray * min(planes.x, min(planes.y, planes.z)) - fnk_environment.probes[i].capture.xyz;
			d = row0.xyz * hit.x + row1.xyz * hit.y + row2.xyz * hit.z;
		}
		let lod = clamp(roughness, 0.0, 1.0) * params.w;
		let radiance = textureSampleLevel(fnk_reflectionProbeMap, fnk_environmentSampler, d, i32(params.x), lod).rgb * params.y;
		result = mix(result, radiance, clamp(edge / max(box.w, 1e-4), 0.0, 1.0));
	}
	return result;
}

// Cosine-weighted mean radiance over the hemisphere around `normal` (linear): diffuse light = albedo * this. Without
// Environment Lighting the sky gradient in that direction.
fn environmentIrradiance(normal: vec3<f32>) -> vec3<f32> {
	if ((fnk_features & FNK_HAS_ENVIRONMENT) == 0u || fnk_environment.params.x < 0.5) { return fnk_skyColor(normalize(normal)); }
	return textureSampleLevel(fnk_environmentIrradianceMap, fnk_environmentSampler, fnk_environmentDirection(normal), 0.0).rgb
		* fnk_environment.params.y;
}

fn fnk_skyColor(dir: vec3<f32>) -> vec3<f32> {
	let up = dir.y;
	if (up >= 0.0) {
		return mix(fnk_frame.skyHorizon.rgb, fnk_frame.skyTop.rgb, pow(up, 0.6));
	}
	return mix(fnk_frame.skyHorizon.rgb, fnk_frame.skyGround.rgb, smoothstep(0.0, 0.2, -up));
}

fn fnk_distributionGGX(NoH: f32, a: f32) -> f32 {
	let a2 = a * a;
	let f = (NoH * a2 - NoH) * NoH + 1.0;
	return a2 / (FNK_PI * f * f);
}

fn fnk_visibilitySmithGGX(NoV: f32, NoL: f32, a: f32) -> f32 {
	let a2 = a * a;
	let ggxL = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
	let ggxV = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
	return 0.5 / max(ggxV + ggxL, 1e-5);
}

fn fnk_fresnelSchlick(VoH: f32, f0: vec3<f32>) -> vec3<f32> {
	return f0 + (vec3<f32>(1.0) - f0) * pow(1.0 - VoH, 5.0);
}

fn fnk_envBRDF(f0: vec3<f32>, roughness: f32, NoV: f32) -> vec3<f32> {
	let c0 = vec4<f32>(-1.0, -0.0275, -0.572, 0.022);
	let c1 = vec4<f32>(1.0, 0.0425, 1.04, -0.04);
	let r = roughness * c0 + c1;
	let a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
	let ab = vec2<f32>(-1.04, 1.04) * a004 + r.zw;
	return f0 * ab.x + vec3<f32>(ab.y);
}

fn fnk_pointAttenuation(distanceSq: f32, rangeSq: f32) -> f32 {
	let ratioSq = distanceSq / rangeSq;
	let window = clamp(1.0 - ratioSq * ratioSq, 0.0, 1.0);
	return (window * window) / (distanceSq + 1.0);
}

)WGSL" R"WGSL(
// Mirrors softShadow in the "mesh" WGSL.
// Geometric normal (xyz) and a per-pixel rotation (w) for the soft shadow filter, set before lighting.
var<private> fnk_shadowSurface: vec4<f32>;

fn fnk_setShadowSurface(normal: vec3<f32>, pixel: vec2<f32>) {
	fnk_shadowSurface = vec4<f32>(normal, 6.2831853 * fract(52.9829189 * fract(dot(pixel, vec2<f32>(0.06711056, 0.00583715)))));
}

// Taps spiral outwards by the golden angle (2.3999632): turning the last direction needs no sine or cosine per tap.
fn fnk_shadowTurn(d: vec2<f32>) -> vec2<f32> {
	return vec2<f32>(d.x * -0.7373689 - d.y * 0.6754903, d.x * 0.6754903 + d.y * -0.7373689);
}

fn fnk_shadowTurn4(d: vec2<f32>) -> vec2<f32> {
	return vec2<f32>(d.x * -0.9847135 - d.y * -0.1741818, d.x * -0.1741818 + d.y * -0.9847135);
}

fn fnk_softShadowTap(uv: vec2<f32>, offset: vec2<f32>, rect: vec4<f32>, texel: vec2<f32>, depth: f32, slope: vec2<f32>) -> f32 {
	return textureSampleCompareLevel(fnk_shadowMap, fnk_shadowSampler, clamp(uv + offset * texel, rect.xy, rect.zw), depth + dot(slope, offset));
}

// Percentage-closer soft shadows: the mean depth of the blockers around the receiver sets the filter width, so an edge
// is sharp at its caster and widens with the distance to it. cascadeParams.w = penumbra in texels per unit of depth.
fn fnk_softShadow(index: i32, uv: vec2<f32>, depth: f32) -> f32 {
	let params = fnk_frame.cascadeParams[index];
	let rect = fnk_frame.cascadeRects[index];
	let texel = fnk_frame.shadowParams.xy;
	// Depth of the receiver's plane per texel, so a wide filter on a slope does not shade the slope itself.
	let m = fnk_frame.shadowMatrices[index];
	let ax = vec3<f32>(m[0].x, m[1].x, m[2].x);
	let ay = vec3<f32>(m[0].y, m[1].y, m[2].y);
	let az = vec3<f32>(m[0].z, m[1].z, m[2].z);
	let g = fnk_shadowSurface.xyz;
	let nz = min(dot(g, az) / dot(az, az), -0.15 / length(az));
	let slope = -vec2<f32>(dot(g, ax) / dot(ax, ax), dot(g, ay) / dot(ay, ay)) / nz * vec2<f32>(2.0, -2.0) * texel;
	// The widest filter spans the same world size in every cascade, so their borders do not show.
	let widest = max(256.0 * fnk_frame.cascadeParams[0].y / params.y, 1.0);
	let search = clamp(params.w * depth, 1.0, widest);
	let high = fnk_frame.fogParams.z > 1.5;
	let searchCount = select(8, 16, high);
	let size = vec2<f32>(textureDimensions(fnk_shadowMap));
	let first = vec2<f32>(cos(fnk_shadowSurface.w), sin(fnk_shadowSurface.w));
	var blockers = 0.0;
	var blockerDepth = 0.0;
	// Four taps per round: the reads do not wait for each other.
	let searchScale = search / sqrt(f32(searchCount));
	var around = mat4x2<f32>(first, fnk_shadowTurn(first), fnk_shadowTurn(fnk_shadowTurn(first)), fnk_shadowTurn(fnk_shadowTurn(fnk_shadowTurn(first))));
	for (var i = 0; i < searchCount; i += 4) {
		let r = searchScale * sqrt(vec4<f32>(f32(i)) + vec4<f32>(0.5, 1.5, 2.5, 3.5));
		let offsets = mat4x2<f32>(around[0] * r.x, around[1] * r.y, around[2] * r.z, around[3] * r.w);
		let casters = vec4<f32>(
			textureLoad(fnk_shadowMap, vec2<i32>(clamp(uv + offsets[0] * texel, rect.xy, rect.zw) * size), 0),
			textureLoad(fnk_shadowMap, vec2<i32>(clamp(uv + offsets[1] * texel, rect.xy, rect.zw) * size), 0),
			textureLoad(fnk_shadowMap, vec2<i32>(clamp(uv + offsets[2] * texel, rect.xy, rect.zw) * size), 0),
			textureLoad(fnk_shadowMap, vec2<i32>(clamp(uv + offsets[3] * texel, rect.xy, rect.zw) * size), 0)) - slope * offsets;
		let blocked = select(vec4<f32>(0.0), vec4<f32>(1.0), casters < vec4<f32>(depth));
		blockers += dot(blocked, vec4<f32>(1.0));
		blockerDepth += dot(blocked, casters);
		around = mat4x2<f32>(fnk_shadowTurn4(around[0]), fnk_shadowTurn4(around[1]), fnk_shadowTurn4(around[2]), fnk_shadowTurn4(around[3]));
	}
	if (blockers < 0.5) { return 1.0; }
	// The filter below is never wider than the search, so a spot whose every tap is blocked lies in full shadow.
	if (blockers > f32(searchCount) - 0.5) { return 0.0; }
	let radius = clamp((depth - blockerDepth / blockers) * params.w, 1.0, widest);
	let count = select(16, 32, high);
	let scale = radius / sqrt(f32(count));
	var turned = mat4x2<f32>(first, fnk_shadowTurn(first), fnk_shadowTurn(fnk_shadowTurn(first)), fnk_shadowTurn(fnk_shadowTurn(fnk_shadowTurn(first))));
	var sum = 0.0;
	for (var i = 0; i < count; i += 4) {
		let r = scale * sqrt(vec4<f32>(f32(i)) + vec4<f32>(0.5, 1.5, 2.5, 3.5));
		sum += fnk_softShadowTap(uv, turned[0] * r.x, rect, texel, depth, slope)
			+ fnk_softShadowTap(uv, turned[1] * r.y, rect, texel, depth, slope)
			+ fnk_softShadowTap(uv, turned[2] * r.z, rect, texel, depth, slope)
			+ fnk_softShadowTap(uv, turned[3] * r.w, rect, texel, depth, slope);
		turned = mat4x2<f32>(fnk_shadowTurn4(turned[0]), fnk_shadowTurn4(turned[1]), fnk_shadowTurn4(turned[2]), fnk_shadowTurn4(turned[3]));
	}
	return sum / f32(count);
}

fn fnk_shadowCascade(index: i32, worldPos: vec3<f32>, normal: vec3<f32>) -> f32 {
	let params = fnk_frame.cascadeParams[index];
	let rect = fnk_frame.cascadeRects[index];
	let lp = fnk_frame.shadowMatrices[index] * vec4<f32>(worldPos + normal * params.y, 1.0);
	let ndc = lp.xyz / lp.w;
	let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
	if (uv.x < rect.x || uv.x > rect.z || uv.y < rect.y || uv.y > rect.w || ndc.z > 1.0) {
		return 1.0;
	}
	let depth = ndc.z - params.x;
	if ((fnk_features & FNK_HAS_SOFT_SHADOW) != 0u && params.w > 0.0) { return fnk_softShadow(index, uv, depth); }
	var sum = 0.0;
	for (var y = -1; y <= 1; y++) {
		for (var x = -1; x <= 1; x++) {
			// Clamped so the filter never reads the neighboring cascade's tile.
			let tap = clamp(uv + vec2<f32>(f32(x), f32(y)) * fnk_frame.shadowParams.xy, rect.xy, rect.zw);
			sum += textureSampleCompareLevel(fnk_shadowMap, fnk_shadowSampler, tap, depth);
		}
	}
	return sum / 9.0;
}

)WGSL" R"WGSL(
// Mirrors Lighting3D::SelectShadowCascade: the cascade ends at cascadeParams.z; its last tenth blends into the next.
fn fnk_shadowFactor(worldPos: vec3<f32>, normal: vec3<f32>) -> f32 {
	let range = length(worldPos - fnk_frame.relativeCameraPos.xyz);
	let maxRange = fnk_frame.shadowParams.w;
	if (range >= maxRange) {
		return 1.0;
	}
	let last = select(0, max(i32(fnk_frame.shadowParams.z) - 1, 0), (fnk_features & FNK_HAS_CASCADES) != 0u);
	var index = last;
	for (var i = 0; i < last; i++) {
		if (range < fnk_frame.cascadeParams[i].z) {
			index = i;
			break;
		}
	}
	var blend = 0.0;
	if (index < last) {
		let end = fnk_frame.cascadeParams[index].z;
		blend = clamp((range - end * 0.9) / (end * 0.1), 0.0, 1.0);
	}
	// A loop, not two calls: the compiler would inline the whole filter twice.
	var visibility = 0.0;
	for (var i = 0; i < select(1, 2, blend > 0.0); i++) {
		visibility += fnk_shadowCascade(index + i, worldPos, normal) * select(1.0 - blend, blend, i == 1);
	}
	let fade = smoothstep(maxRange * 0.85, maxRange, range);
	return mix(visibility, 1.0, fade);
}

// Mirrors localShadowFactor in the "mesh" WGSL (point/spot shadows; spot.z = first tile or -1).
fn fnk_localShadowFactor(light: FnkLight, worldPos: vec3<f32>, normal: vec3<f32>) -> f32 {
	let toLight = light.positionRange.xyz - worldPos;
	var tile = i32(light.spot.z);
	let params = fnk_localShadows.params[tile];
	let distance = length(toLight);
	let texel = params.x * distance;
	let p = worldPos + normal * (texel * params.z) + toLight * (texel * params.y / max(distance, 1e-4));
	if (light.directionType.w < 1.5) {
		let d = p - light.positionRange.xyz;
		let a = abs(d);
		var face = select(5, 4, d.z >= 0.0);
		if (a.x >= a.y && a.x >= a.z) {
			face = select(1, 0, d.x >= 0.0);
		}
		else if (a.y >= a.z) {
			face = select(3, 2, d.y >= 0.0);
		}
		tile += face;
	}
	let rect = fnk_localShadows.rects[tile];
	let lp = fnk_localShadows.matrices[tile] * vec4<f32>(p, 1.0);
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
			let tap = clamp(uv + vec2<f32>(f32(x), f32(y)) * fnk_localShadows.atlas.xy, rect.xy, rect.zw);
			sum += textureSampleCompareLevel(fnk_localShadowMap, fnk_shadowSampler, tap, ndc.z);
		}
	}
	return sum / 9.0;
}

// Same distance fog as the standard material, blended over the display-range color.
fn fnk_applyFog(color: vec3<f32>, worldPos: vec3<f32>, fogged: f32) -> vec3<f32> {
	if ((fnk_features & FNK_HAS_FOG) == 0u || fnk_frame.fogColor.w < 0.5 || fogged < 0.5) {
		return color;
	}
	let dist = length(worldPos - fnk_frame.relativeCameraPos.xyz);
	let t = clamp((dist - fnk_frame.fogParams.x) / max(fnk_frame.fogParams.y - fnk_frame.fogParams.x, 1e-3), 0.0, 1.0);
	return mix(color, fnk_frame.fogColor.rgb, t * t * (3.0 - 2.0 * t));
}

fn fnk_outputAlpha(alpha: f32) -> f32 {
	if (FNK_BLEND_MODE == 0u) {
		return 1.0;
	}
	return clamp(alpha, 0.0, 1.0);
}

// Mirrors screenAmbientOcclusion, ambientOcclusionMultiBounce and specularOcclusion in the "mesh" WGSL.
fn fnk_screenAmbientOcclusion(fragCoord: vec2<f32>, relativePosition: vec3<f32>) -> f32 {
	if ((fnk_features & FNK_HAS_AMBIENT_OCCLUSION) == 0u || fnk_frame.ambientOcclusion.x < 0.5) {
		return 1.0;
	}
	let size = vec2<i32>(textureDimensions(fnk_ambientOcclusionMap));
	let p = (fragCoord - fnk_frame.ambientOcclusionViewport.xy) * fnk_frame.ambientOcclusionViewport.zw * vec2<f32>(size);
	let base = vec2<i32>(floor(p));
	let f = p - floor(p);
	let depth = dot(relativePosition - fnk_frame.relativeCameraPos.xyz, fnk_frame.ambientOcclusion.yzw);
	var sum = 0.0;
	var weight = 0.0;
	for (var i = 0; i < 4; i++) {
		let offset = vec2<i32>(i & 1, i >> 1u);
		let texel = textureLoad(fnk_ambientOcclusionMap, clamp(base + offset, vec2<i32>(0), size - vec2<i32>(1)), 0);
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

// Mirrors screenIndirectDiffuse in the "mesh" WGSL.
fn fnk_screenIndirectDiffuse(fragCoord: vec2<f32>, relativePosition: vec3<f32>) -> vec3<f32> {
	if ((fnk_features & FNK_HAS_INDIRECT_DIFFUSE) == 0u || fnk_frame.indirectDiffuse.x < 0.5) {
		return vec3<f32>(0.0);
	}
	let size = vec2<i32>(textureDimensions(fnk_indirectDiffuseMap));
	let p = (fragCoord - fnk_frame.ambientOcclusionViewport.xy) * fnk_frame.ambientOcclusionViewport.zw * vec2<f32>(size);
	let base = vec2<i32>(floor(p));
	let f = p - floor(p);
	let depth = dot(relativePosition - fnk_frame.relativeCameraPos.xyz, fnk_frame.ambientOcclusion.yzw);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var i = 0; i < 4; i++) {
		let offset = vec2<i32>(i & 1, i >> 1u);
		let texel = textureLoad(fnk_indirectDiffuseMap, clamp(base + offset, vec2<i32>(0), size - vec2<i32>(1)), 0);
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

fn fnk_ambientOcclusionMultiBounce(visibility: f32, albedo: vec3<f32>) -> vec3<f32> {
	let a = 2.0404 * albedo - vec3<f32>(0.3324);
	let b = -4.7951 * albedo + vec3<f32>(0.6417);
	let c = 2.7552 * albedo + vec3<f32>(0.6903);
	let x = vec3<f32>(visibility);
	return max(x, ((x * a + b) * x + c) * x);
}

fn fnk_specularOcclusion(NoV: f32, visibility: f32, roughness: f32) -> f32 {
	return clamp(pow(NoV + visibility, exp2(-16.0 * roughness - 1.0)) - 1.0 + visibility, 0.0, 1.0);
}

fn fnk_shade(s: SurfaceInput, o: SurfaceOutput, fogged: f32) -> vec4<f32> {
	let albedo = srgbToLinear(o.baseColor);
	let alpha = fnk_outputAlpha(o.alpha);
	if (o.unlit) {
		return vec4<f32>(fnk_encodeOutput(fnk_applyFog(albedo + max(o.emissive, vec3<f32>(0.0)), s.relativePosition, fogged)), alpha);
	}

	let metallic = clamp(o.metallic, 0.0, 1.0);
	let roughness = clamp(o.roughness, 0.045, 1.0);
	let a = roughness * roughness;
	var n = s.worldNormal;
	if (dot(o.normal, o.normal) > 1e-8) {
		n = normalize(o.normal);
	}
	let v = s.viewDirection;
	let NoV = max(dot(n, v), 1e-4);
	let f0 = mix(vec3<f32>(0.04), albedo, metallic);
	let diffuseColor = albedo * (1.0 - metallic);

	var color = vec3<f32>(0.0);
	let count = min(u32(fnk_frame.params.x), 64u);
	let shadowedLight = i32(fnk_frame.params.w);
	for (var i = 0u; i < count; i++) {
		let light = fnk_lights.items[i];
		let lightType = light.directionType.w;
		var l = -light.directionType.xyz;
		var attenuation = 1.0;
		if ((fnk_features & FNK_HAS_LOCAL_LIGHTS) != 0u && lightType > 0.5) {
			let toLight = light.positionRange.xyz - s.relativePosition;
			let distanceSq = dot(toLight, toLight);
			let rangeSq = light.positionRange.w * light.positionRange.w;
			if (distanceSq >= rangeSq || dot(n, toLight) <= 0.0) {
				continue;
			}
			l = toLight * inverseSqrt(max(distanceSq, 1e-8));
			attenuation = fnk_pointAttenuation(distanceSq, rangeSq);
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
			attenuation *= fnk_shadowFactor(s.relativePosition, n);
		}
		else if ((fnk_features & FNK_HAS_LOCAL_SHADOWS) != 0u && light.spot.z >= 0.0) {
			attenuation *= fnk_localShadowFactor(light, s.relativePosition, n);
		}
		let h = normalize(l + v);
		let NoH = max(dot(n, h), 0.0);
		let VoH = max(dot(v, h), 0.0);
		let f = fnk_fresnelSchlick(VoH, f0);
		let specular = fnk_distributionGGX(NoH, a) * fnk_visibilitySmithGGX(NoV, NoL, a) * f;
		let diffuse = diffuseColor * (vec3<f32>(1.0) - f) / FNK_PI;
		color += (diffuse + specular) * light.radiance.rgb * (attenuation * NoL * FNK_PI);
	}

	let skyStrength = fnk_frame.ambient.w;
	let r = reflect(-v, n);
	var ambientDiffuse = fnk_frame.ambient.rgb + fnk_skyColor(n) * skyStrength;
	var ambientSpecular = fnk_frame.ambient.rgb + fnk_skyColor(normalize(mix(r, n, a))) * skyStrength;
	if ((fnk_features & FNK_HAS_ENVIRONMENT) != 0u && fnk_environment.params.x > 0.5) {
		// Same as the built-in shader: the GGX lobe's dominant direction, towards the normal for rough surfaces.
		let smoothness = 1.0 - a;
		ambientDiffuse = fnk_frame.ambient.rgb + environmentIrradiance(n);
		ambientSpecular = fnk_frame.ambient.rgb + sampleEnvironment(normalize(mix(n, r, smoothness * (sqrt(smoothness) + a))), roughness);
	}
	var volume = FnkVolumeLight(vec3<f32>(0.0), 0.0, 0.0);
	if ((fnk_features & FNK_HAS_LIGHT_VOLUMES) != 0u && fnk_lightVolumes.info.x > 0.5) {
		volume = fnk_volumeLight(s.relativePosition, n, r);
		ambientDiffuse = mix(ambientDiffuse, fnk_frame.ambient.rgb, volume.weight) + volume.light;
		ambientSpecular = fnk_volumeSpecular(ambientSpecular, fnk_frame.ambient.rgb, volume);
	}
	if ((fnk_features & FNK_HAS_REFLECTION_PROBES) != 0u && fnk_environment.params.w > 0.5) {
		let smoothness = 1.0 - a;
		ambientSpecular = fnk_reflectionProbes(ambientSpecular, s.relativePosition, normalize(mix(n, r, smoothness * (sqrt(smoothness) + a))), roughness);
	}
	let reflectance = fnk_envBRDF(f0, roughness, NoV);
	if (s.ambientOcclusion < 1.0) {
		let visibility = max(s.ambientOcclusion, 0.0);
		color += diffuseColor * ambientDiffuse * fnk_ambientOcclusionMultiBounce(visibility, diffuseColor)
			+ reflectance * ambientSpecular * fnk_specularOcclusion(NoV, visibility, roughness);
	}
	else {
		color += diffuseColor * ambientDiffuse + reflectance * ambientSpecular;
	}
	if ((fnk_features & FNK_HAS_INDIRECT_DIFFUSE) != 0u && fnk_frame.indirectDiffuse.x > 0.5) {
		color += diffuseColor * fnk_volumeBounce(s.indirectDiffuse, volume);
	}
	color += max(o.emissive, vec3<f32>(0.0));
	return vec4<f32>(fnk_encodeOutput(fnk_applyFog(fnk_toneMap(color * fnk_frame.cameraPos.w), s.relativePosition, fogged)), alpha);
}

fn fnk_surfaceInput(in: FnkVaryings, frontFacing: bool) -> SurfaceInput {
	var n = normalize(in.worldNormal);
	if (!frontFacing) {
		n = -n;
	}
	fnk_setShadowSurface(n, in.clip.xy);
	var s: SurfaceInput;
	s.relativePosition = in.worldPosition;
    s.worldPosition = in.worldPosition + fnk_frame.worldOrigin.xyz;
    s.cameraRelativePosition = in.worldPosition - fnk_frame.relativeCameraPos.xyz;
	s.worldNormal = n;
	s.viewDirection = normalize(fnk_frame.relativeCameraPos.xyz - in.worldPosition);
	s.localPosition = in.localPosition;
	s.objectPosition = in.objectPosition;
	s.uv = in.uv;
	s.screenUV = in.clip.xy * globals.screenSize.zw;
	s.color = in.color;
	s.frontFacing = frontFacing;
	s.ambientOcclusion = fnk_screenAmbientOcclusion(in.clip.xy, in.worldPosition);
	s.indirectDiffuse = fnk_screenIndirectDiffuse(in.clip.xy, in.worldPosition);
	return s;
}

@fragment
fn fs_outline(in: FnkVaryings, @builtin(front_facing) frontFacing: bool) -> @location(0) f32 {
	let s = fnk_surfaceInput(in, frontFacing);
	if (fnk_outputAlpha(surface(s).alpha) == 0.0) { discard; }
	return 1.0;
}

@fragment
fn fs_main(in: FnkVaryings, @builtin(front_facing) frontFacing: bool) -> @location(0) vec4<f32> {
	let s = fnk_surfaceInput(in, frontFacing);
	return fnk_shade(s, surface(s), in.fogged);
}
)WGSL";

		// Only for shaders that discard: shadow map and AO prepass with the holes of fn surface.
		constexpr const char* k_Mesh3DCutoutEntryPoints = R"WGSL(
@vertex
fn vs_shadow_cutout(in: FnkVertexInput) -> FnkVaryings {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let normalMatrix = mat3x3<f32>(in.normal0.xyz, in.normal1.xyz, in.normal2.xyz);
	var v: VertexData;
	v.localPosition = in.position;
	v.localNormal = in.normal;
	let relative = (model * vec4<f32>(in.position, 1.0)).xyz;
	let absolute = relative + fnk_frame.worldOrigin.xyz;
	v.worldPosition = absolute;
	v.positionOffset = vec3<f32>(0.0);
	v.cameraRelativePosition = relative - fnk_frame.relativeCameraPos.xyz;
	v.worldNormal = normalMatrix * in.normal;
	v.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
	v.color = in.color;
	v.model = model;
	v.model[3] = vec4<f32>(model[3].xyz + fnk_frame.worldOrigin.xyz, 1.0);
	FNK_VERTEX_CALL
	let displaced = relative + (v.worldPosition - absolute) + v.positionOffset;
	var out: FnkVaryings;
	out.clip = fnk_frame.lightViewProj * vec4<f32>(displaced, 1.0);
	out.worldPosition = displaced;
	out.worldNormal = v.worldNormal;
	out.uv = v.uv;
	out.color = v.color;
	out.localPosition = v.localPosition;
	out.objectPosition = model[3].xyz + fnk_frame.worldOrigin.xyz;
	out.fogged = in.emissive.w;
	return out;
}

@fragment
fn fs_shadow_cutout(in: FnkVaryings, @builtin(front_facing) frontFacing: bool) {
	if (fnk_outputAlpha(surface(fnk_surfaceInput(in, frontFacing)).alpha) == 0.0) { discard; }
}

@fragment
fn fs_ao_cutout(in: FnkVaryings, @builtin(front_facing) frontFacing: bool) -> FnkAoOutput {
	let s = fnk_surfaceInput(in, frontFacing);
	if (fnk_outputAlpha(surface(s).alpha) == 0.0) { discard; }
	return FnkAoOutput(dot(s.cameraRelativePosition, fnk_frame.ambientOcclusion.yzw),
		vec4<f32>(s.worldNormal * 0.5 + vec3<f32>(0.5), 1.0));
}

@fragment
fn fs_probe_cutout(in: FnkVaryings, @builtin(front_facing) frontFacing: bool) -> FnkAoOutput {
	let s = fnk_surfaceInput(in, frontFacing);
	if (fnk_outputAlpha(surface(s).alpha) == 0.0) { discard; }
	let depth = dot(s.cameraRelativePosition, fnk_frame.ambientOcclusion.yzw);
	return FnkAoOutput(select(-depth, depth, frontFacing), vec4<f32>(0.5, 0.5, 0.5, 1.0));
}
)WGSL";

		constexpr const char* k_Sprite2DPrelude = R"WGSL(
struct FnkSpriteUniforms {
	viewProj: mat4x4<f32>,
};

@group(0) @binding(0) var<uniform> fnk_sprite: FnkSpriteUniforms;
@group(0) @binding(1) var mainTexture: texture_2d<f32>;
@group(0) @binding(2) var mainSampler: sampler;
@group(0) @binding(3) var fnk_maskTexture: texture_2d<f32>;
@group(0) @binding(4) var fnk_maskSampler: sampler;

struct VertexData {
	worldPosition: vec2<f32>,
	uv: vec2<f32>,
	quadUV: vec2<f32>,
	color: vec4<f32>,
};

struct SurfaceInput {
	worldPosition: vec2<f32>,
	uv: vec2<f32>,
	quadUV: vec2<f32>,
	screenUV: vec2<f32>,
	color: vec4<f32>,
	texColor: vec4<f32>,
};

struct SurfaceOutput {
	color: vec4<f32>,
};

fn defaultSurface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.color = in.texColor * in.color;
	return out;
}
)WGSL";

		constexpr const char* k_Sprite2DEntryPoints = R"WGSL(
struct FnkVertexInput {
	@location(0) position: vec3<f32>,
	@location(1) i_data0: vec4<f32>,
	@location(2) i_data1: vec4<f32>,
	@location(3) i_data2: vec4<f32>,
	@location(4) i_data3: vec4<f32>,
	@location(5) i_data4: vec4<f32>,
	@location(6) i_data5: vec4<f32>,
	@location(7) i_data6: vec4<f32>,
	@location(8) i_data7: vec4<u32>,
};

struct FnkVaryings {
	@builtin(position) clip: vec4<f32>,
	@location(0) color: vec4<f32>,
	@location(1) uv: vec2<f32>,
	@location(2) worldPosition: vec2<f32>,
	@location(3) maskRect: vec4<f32>,
	@location(4) maskRot: vec4<f32>,
	@location(5) maskUv: vec4<f32>,
	@location(6) quadUV: vec2<f32>,
	@location(7) @interpolate(flat) fnk_surface: f32,
	@location(8) @interpolate(flat) maskSlice: vec4<u32>,
};
)WGSL" FUNKE_MASK_SLICE_WGSL R"WGSL(

@vertex
fn vs_main(in: FnkVertexInput) -> FnkVaryings {
	let unsheared = in.position.xy * in.i_data0.zw;
	let scaled = vec2<f32>(unsheared.x, unsheared.y + unsheared.x * in.i_data2.y);
	let c = cos(in.i_data2.x);
	let s = sin(in.i_data2.x);
	let rotated = vec2<f32>(scaled.x * c - scaled.y * s, scaled.x * s + scaled.y * c);
	let quadUV = vec2<f32>(in.position.x + 0.5, 0.5 - in.position.y);
	var v: VertexData;
	v.worldPosition = rotated + in.i_data0.xy;
	v.uv = vec2<f32>(mix(in.i_data3.x, in.i_data3.z, quadUV.x), mix(in.i_data3.y, in.i_data3.w, quadUV.y) + quadUV.x * in.i_data2.z);
	v.quadUV = quadUV;
	v.color = in.i_data1;
	FNK_VERTEX_CALL
	var out: FnkVaryings;
	out.clip = fnk_sprite.viewProj * vec4<f32>(v.worldPosition, 0.0, 1.0);
	out.color = v.color;
	out.uv = v.uv;
	out.worldPosition = v.worldPosition;
	out.maskRect = in.i_data4;
	out.maskRot = in.i_data5;
	out.maskUv = in.i_data6;
	out.maskSlice = in.i_data7;
	out.quadUV = v.quadUV;
	out.fnk_surface = in.i_data2.w;
	return out;
}

fn fnk_spriteColor(in: FnkVaryings) -> vec4<f32> {
	var s: SurfaceInput;
	s.worldPosition = in.worldPosition;
	s.uv = in.uv;
	s.quadUV = in.quadUV;
	s.screenUV = in.clip.xy * globals.screenSize.zw;
	s.color = in.color;
	s.texColor = textureSample(mainTexture, mainSampler, in.uv);
	var color = surface(s).color;

	if (in.maskRect.z != 0.0 && in.maskRect.w != 0.0) {
		let delta = in.worldPosition - in.maskRot.xy;
		let local = vec2<f32>(delta.x * in.maskRot.z - delta.y * in.maskRot.w, delta.x * in.maskRot.w + delta.y * in.maskRot.z) + in.maskRot.xy;
		let mask01 = vec2<f32>((local.x - in.maskRect.x) * in.maskRect.z, (local.y - in.maskRect.y) * in.maskRect.w);
		if (mask01.x < 0.0 || mask01.x > 1.0 || mask01.y < 0.0 || mask01.y > 1.0) {
			discard;
		}
		let maskSampleUv = fnk_maskSampleUv(mask01, in.maskUv, in.maskSlice);
		let maskAlpha = textureSampleLevel(fnk_maskTexture, fnk_maskSampler, maskSampleUv, 0.0).a;
		if (maskAlpha <= 0.001) {
			discard;
		}
		color.a = color.a * maskAlpha;
	}
	if (FNK_BLEND_MODE == 0u) {
		color.a = 1.0;
	}
	return color;
}

@fragment
fn fs_main(in: FnkVaryings) -> @location(0) vec4<f32> {
	return fnk_spriteColor(in);
}

// Scene pass with surface targets (SceneSurface2D); additive fragments never take over the pixel's light groups.
@fragment
fn fs_surface(in: FnkVaryings) -> FnkSurfaceOutput {
	return fnk_surfaceOutput(fnk_spriteColor(in), in.fnk_surface, FNK_BLEND_MODE != 2u);
}
)WGSL";

		constexpr const char* k_PostProcessPrelude = R"WGSL(
@group(0) @binding(0) var screenTexture: texture_2d<f32>;
@group(0) @binding(1) var screenSampler: sampler;

struct FnkPostScene {
	lightViewProj: mat4x4<f32>,
	sunDirection: vec4<f32>,
	sunRadiance: vec4<f32>,
	shadowParams: vec4<f32>,
	flags: vec4<f32>,
    invRelativeViewProj: mat4x4<f32>,
    worldOrigin: vec4<f32>,
    relativeCameraPos: vec4<f32>,
	shadowMatrices: array<mat4x4<f32>, 4>,
	cascadeRects: array<vec4<f32>, 4>,
	cascadeParams: array<vec4<f32>, 4>,
};
@group(2) @binding(0) var<uniform> scene: FnkPostScene;
@group(2) @binding(1) var fnk_sceneDepth: texture_depth_2d;
@group(2) @binding(2) var fnk_sceneDepthMsaa: texture_depth_multisampled_2d;
@group(2) @binding(3) var fnk_sceneShadow: texture_depth_2d;
@group(2) @binding(4) var fnk_sceneShadowSampler: sampler_comparison;

// Raw WebGPU depth (0 near, 1 far). MSAA chooses the nearest sample to avoid edge halos.
fn sampleSceneDepth(uv: vec2<f32>) -> f32 {
	if (scene.flags.x < 0.5) { return 1.0; }
	if (scene.flags.y > 1.5) {
		let size = vec2<i32>(textureDimensions(fnk_sceneDepthMsaa));
		let p = clamp(vec2<i32>(uv * vec2<f32>(size)), vec2<i32>(0), size - 1);
		var depth = 1.0;
		for (var i = 0; i < i32(scene.flags.y); i++) {
			depth = min(depth, textureLoad(fnk_sceneDepthMsaa, p, i));
		}
		return depth;
	}
	let size = vec2<i32>(textureDimensions(fnk_sceneDepth));
	return textureLoad(fnk_sceneDepth, clamp(vec2<i32>(uv * vec2<f32>(size)), vec2<i32>(0), size - 1), 0);
}

fn sceneRelativePosition(uv: vec2<f32>, depth: f32) -> vec3<f32> {
	let p = scene.invRelativeViewProj * vec4<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
	return p.xyz / p.w;
}

fn sceneWorldPosition(uv: vec2<f32>, depth: f32) -> vec3<f32> {
    return sceneRelativePosition(uv, depth) + scene.worldOrigin.xyz;
}

// Visibility of the main shadowed sun at a point in space. Outside the shadow volume is unknown/dark.
fn fnk_sunCascade(index: i32, p: vec3<f32>) -> f32 {
	let rect = scene.cascadeRects[index];
	let light = scene.shadowMatrices[index] * vec4<f32>(p, 1.0);
	let ndc = light.xyz / light.w;
	let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
	if (any(uv < rect.xy) || any(uv > rect.zw) || ndc.z < 0.0 || ndc.z > 1.0) { return 0.0; }
	return textureSampleCompareLevel(fnk_sceneShadow, fnk_sceneShadowSampler, uv, ndc.z - scene.cascadeParams[index].x * 0.15);
}

// Same cascade choice and blend as the mesh shader's shadowFactor.
fn sampleRelativeSunVisibility(p: vec3<f32>) -> f32 {
	if (scene.flags.z < 0.5) { return 0.0; }
	let range = distance(p, scene.relativeCameraPos.xyz);
	let last = max(i32(scene.shadowParams.z) - 1, 0);
	var index = last;
	for (var i = 0; i < last; i++) {
		if (range < scene.cascadeParams[i].z) {
			index = i;
			break;
		}
	}
	var visible = fnk_sunCascade(index, p);
	if (index < last) {
		let end = scene.cascadeParams[index].z;
		let blend = clamp((range - end * 0.9) / (end * 0.1), 0.0, 1.0);
		if (blend > 0.0) {
			visible = mix(visible, fnk_sunCascade(index + 1, p), blend);
		}
	}
	return visible * (1.0 - smoothstep(scene.shadowParams.w * 0.85, scene.shadowParams.w, range));
}

fn sampleSunVisibility(p: vec3<f32>) -> f32 {
    return sampleRelativeSunVisibility(p - scene.worldOrigin.xyz);
}

struct SurfaceInput {
	uv: vec2<f32>,
	pixel: vec2<f32>,
	screenColor: vec4<f32>,
};

struct SurfaceOutput {
	color: vec4<f32>,
};

fn defaultSurface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.color = in.screenColor;
	return out;
}
)WGSL";

		constexpr const char* k_PostProcessEntryPoints = R"WGSL(
struct FnkVaryings {
	@builtin(position) clip: vec4<f32>,
	@location(0) uv: vec2<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> FnkVaryings {
	var pos = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));
	var uv = array<vec2<f32>, 3>(vec2<f32>(0.0, 1.0), vec2<f32>(2.0, 1.0), vec2<f32>(0.0, -1.0));
	var out: FnkVaryings;
	out.clip = vec4<f32>(pos[idx], 0.0, 1.0);
	out.uv = uv[idx];
	return out;
}

// Set by the engine when the pass writes to an sRGB view, which encodes on write: SurfaceOutput.color stays display colour.
override fnk_decodeOutput: bool = false;

@fragment
fn fs_main(in: FnkVaryings) -> @location(0) vec4<f32> {
	var s: SurfaceInput;
	s.uv = in.uv;
	s.pixel = in.clip.xy;
	s.screenColor = textureSample(screenTexture, screenSampler, in.uv);
	var color = surface(s).color;
	if (fnk_decodeOutput) {
		color = vec4<f32>(srgbToLinear(color.rgb), color.a);
	}
	return color;
}
)WGSL";

		// Group 0 is Renderer3D's sky block (the one the built-in gradient sky reads).
		constexpr const char* k_SkyboxPrelude = R"WGSL(
struct FnkSky {
	inverseViewProj: mat4x4<f32>,
	top: vec4<f32>,
	horizon: vec4<f32>,
	ground: vec4<f32>,
	sunDirection: vec4<f32>,
	sunColor: vec4<f32>,
	params: vec4<f32>,
};

@group(0) @binding(0) var<uniform> fnk_sky: FnkSky;

const FNK_PI: f32 = 3.14159265;

struct SurfaceInput {
	// World-space direction from the camera through the pixel (normalized).
	direction: vec3<f32>,
	// Equirectangular coordinates of the direction: u around the horizon, v from top (0) to bottom (1).
	panoramaUv: vec2<f32>,
	// Towards the main DirectionalLight, its color pulled towards white, and 1 when the scene has one.
	sunDirection: vec3<f32>,
	sunColor: vec3<f32>,
	hasSun: f32,
	// cos of the camera's Sun Size; a disc is `dot(direction, sunDirection) > sunCosRadius`.
	sunCosRadius: f32,
};

struct SurfaceOutput {
	// Display (sRGB) color, like color properties; the engine converts it for the target.
	color: vec3<f32>,
};

fn directionToPanoramaUv(d: vec3<f32>) -> vec2<f32> {
	return vec2<f32>(0.5 + atan2(d.x, -d.z) / (2.0 * FNK_PI), acos(clamp(d.y, -1.0, 1.0)) / FNK_PI);
}

// Rotates a direction around the vertical axis (degrees), e.g. to turn a panorama.
fn rotateY(d: vec3<f32>, degrees: f32) -> vec3<f32> {
	let r = radians(degrees);
	let c = cos(r);
	let s = sin(r);
	return vec3<f32>(c * d.x + s * d.z, d.y, -s * d.x + c * d.z);
}

// The camera's sun disc and glow over `color`, as the built-in gradient sky draws them.
fn addSun(color: vec3<f32>, in: SurfaceInput) -> vec3<f32> {
	if (in.hasSun < 0.5) {
		return color;
	}
	let cosAngle = dot(in.direction, in.sunDirection);
	let edge = (1.0 - in.sunCosRadius) * 0.25 + 1e-5;
	let disc = smoothstep(in.sunCosRadius - edge, in.sunCosRadius + edge, cosAngle);
	let glow = pow(max(cosAngle, 0.0), 256.0) * 0.6 + pow(max(cosAngle, 0.0), 16.0) * 0.12;
	let horizonFade = smoothstep(-0.05, 0.02, in.direction.y);
	return mix(color, in.sunColor, disc * horizonFade) + in.sunColor * glow * horizonFade;
}
)WGSL";

		constexpr const char* k_SkyboxEntryPoints = R"WGSL(
struct FnkVaryings {
	@builtin(position) clip: vec4<f32>,
	@location(0) nearPoint: vec4<f32>,
	@location(1) farPoint: vec4<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> FnkVaryings {
	let uv = vec2<f32>(f32((idx << 1u) & 2u), f32(idx & 2u));
	let ndc = uv * 2.0 - vec2<f32>(1.0);
	var out: FnkVaryings;
	out.clip = vec4<f32>(ndc, 0.0, 1.0);
	out.nearPoint = fnk_sky.inverseViewProj * vec4<f32>(ndc, 0.0, 1.0);
	out.farPoint = fnk_sky.inverseViewProj * vec4<f32>(ndc, 1.0, 1.0);
	return out;
}

@fragment
fn fs_main(in: FnkVaryings) -> @location(0) vec4<f32> {
	var s: SurfaceInput;
	s.direction = normalize(in.farPoint.xyz / in.farPoint.w - in.nearPoint.xyz / in.nearPoint.w);
	s.panoramaUv = directionToPanoramaUv(s.direction);
	s.sunDirection = fnk_sky.sunDirection.xyz;
	s.sunColor = fnk_sky.sunColor.rgb;
	s.hasSun = fnk_sky.sunColor.a;
	s.sunCosRadius = fnk_sky.sunDirection.w;
	var color = max(surface(s).color, vec3<f32>(0.0));
	if (fnk_sky.params.x > 0.5) {
		color = srgbToLinear(color);
	}
	return vec4<f32>(color, 1.0);
}
)WGSL";

		constexpr const char* k_SkyboxFallback = R"WGSL(fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.color = select(vec3<f32>(0.25, 0.0, 0.25), vec3<f32>(1.0, 0.0, 1.0), in.direction.y > 0.0);
	return out;
}
)WGSL";

		constexpr const char* k_Mesh3DFallback = R"WGSL(fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = vec3<f32>(1.0, 0.0, 1.0);
	out.alpha = 1.0;
	out.unlit = true;
	return out;
}
)WGSL";

		constexpr const char* k_Sprite2DFallback = R"WGSL(fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.color = vec4<f32>(1.0, 0.0, 1.0, in.texColor.a * in.color.a);
	return out;
}
)WGSL";

		// A broken effect must not hide the game: the screen stays visible, tinted.
		constexpr const char* k_PostProcessFallback = R"WGSL(fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.color = vec4<f32>(mix(in.screenColor.rgb, vec3<f32>(1.0, 0.0, 1.0), 0.35), in.screenColor.a);
	return out;
}
)WGSL";

		// Names the template declares at module scope; a user declaration of them would collide.
		const std::unordered_set<std::string_view>& ReservedNames() {
			static const std::unordered_set<std::string_view> s_Names = {
				"globals", "material", "Globals", "MaterialProperties", "VertexData", "SurfaceInput", "SurfaceOutput",
				"defaultSurface", "surface", "vertex", "srgbToLinear", "linearToSrgb", "vs_main", "fs_main", "vs_shadow",
				"fs_surface", "FnkSurfaceOutput", "fnk_surfaceOutput", "fnk_spriteColor",
				"mainTexture", "mainSampler", "screenTexture", "screenSampler",
				"scene", "sampleSceneDepth", "sceneWorldPosition", "sampleSunVisibility",
				"directionToPanoramaUv", "rotateY", "addSun", "sampleEnvironment", "environmentIrradiance",
				// WGSL keywords and predeclared types a property name could plausibly hit.
				"alias", "break", "case", "const", "continue", "default", "diagnostic", "discard", "else", "enable",
				"false", "fn", "for", "if", "let", "loop", "override", "return", "struct", "switch", "true", "var", "while",
				"bool", "f32", "f16", "i32", "u32", "vec2", "vec3", "vec4", "mat2x2", "mat3x3", "mat4x4", "array",
				"sampler", "texture_2d", "ptr", "atomic", "uniform", "storage", "function", "private", "workgroup",
			};
			return s_Names;
		}

		bool IsIdentifierStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }

		bool ContainsWord(std::string_view text, std::string_view word) {
			auto isPart = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
			for (size_t pos = text.find(word); pos != std::string_view::npos; pos = text.find(word, pos + 1)) {
				const size_t end = pos + word.size();
				if ((pos == 0 || !isPart(text[pos - 1])) && (end == text.size() || !isPart(text[end]))) return true;
			}
			return false;
		}
		bool IsIdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

		bool IsIdentifier(std::string_view text) {
			if (text.empty() || !IsIdentifierStart(text[0])) return false;
			return std::all_of(text.begin(), text.end(), IsIdentifierChar);
		}

		// Comments become spaces so line numbers and offsets survive the scan for functions and bindings.
		std::string StripComments(std::string_view source) {
			std::string result(source);
			int blockDepth = 0;
			for (size_t i = 0; i < result.size(); ++i) {
				if (blockDepth == 0 && result[i] == '/' && i + 1 < result.size() && result[i + 1] == '/') {
					while (i < result.size() && result[i] != '\n') result[i++] = ' ';
					continue;
				}
				// WGSL block comments nest.
				if (result[i] == '/' && i + 1 < result.size() && result[i + 1] == '*') {
					++blockDepth;
					result[i] = result[i + 1] = ' ';
					++i;
					continue;
				}
				if (blockDepth > 0 && result[i] == '*' && i + 1 < result.size() && result[i + 1] == '/') {
					--blockDepth;
					result[i] = result[i + 1] = ' ';
					++i;
					continue;
				}
				if (blockDepth > 0 && result[i] != '\n') result[i] = ' ';
			}
			return result;
		}

		int LineAt(std::string_view text, size_t offset) {
			return 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(std::min(offset, text.size())), '\n'));
		}

		// Line of the first module-scope `fn <name>(`, 0 when there is none.
		int FindFunction(std::string_view code, std::string_view name) {
			size_t pos = 0;
			while ((pos = code.find("fn", pos)) != std::string_view::npos) {
				const bool startsToken = pos == 0 || !IsIdentifierChar(code[pos - 1]);
				size_t cursor = pos + 2;
				if (!startsToken || cursor >= code.size() || !std::isspace(static_cast<unsigned char>(code[cursor]))) {
					pos = cursor;
					continue;
				}
				while (cursor < code.size() && std::isspace(static_cast<unsigned char>(code[cursor]))) ++cursor;
				size_t nameEnd = cursor;
				while (nameEnd < code.size() && IsIdentifierChar(code[nameEnd])) ++nameEnd;
				if (code.substr(cursor, nameEnd - cursor) == name) return LineAt(code, pos);
				pos = nameEnd;
			}
			return 0;
		}

		bool ParseFloat(std::string_view text, float& out) {
			text = StringHelper::TrimView(text);
			if (!text.empty() && text.front() == '+') text.remove_prefix(1);
			if (text.empty()) return false;
			const auto result = CharConv::ParseFloat(text.data(), text.data() + text.size(), out);
			return result.ec == std::errc() && result.ptr == text.data() + text.size();
		}

		bool ParseHexColor(std::string_view text, glm::vec4& out) {
			if (text.size() != 7 && text.size() != 9) return false;
			float channels[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			for (size_t i = 0; i * 2 + 1 < text.size(); ++i) {
				unsigned value = 0;
				const char* begin = text.data() + 1 + i * 2;
				const auto result = std::from_chars(begin, begin + 2, value, 16);
				if (result.ec != std::errc() || result.ptr != begin + 2) return false;
				channels[i] = static_cast<float>(value) / 255.0f;
			}
			out = { channels[0], channels[1], channels[2], channels[3] };
			return true;
		}

		// "1.5", "(1, 2, 3)" or "#RRGGBB[AA]" (colors). A single number fills every component.
		bool ParseVector(std::string_view text, ShaderPropertyType type, glm::vec4& out, std::string& error) {
			text = StringHelper::TrimView(text);
			const int count = type == ShaderPropertyType::Float ? 1
				: type == ShaderPropertyType::Vec2 ? 2
				: type == ShaderPropertyType::Vec3 ? 3 : 4;
			if (type == ShaderPropertyType::Color && !text.empty() && text.front() == '#') {
				if (ParseHexColor(text, out)) return true;
				error = "'" + std::string(text) + "' is not a #RRGGBB or #RRGGBBAA color";
				return false;
			}
			float single = 0.0f;
			if (ParseFloat(text, single)) {
				out = glm::vec4(single);
				if (type == ShaderPropertyType::Color) out.a = 1.0f;
				return true;
			}
			if (text.size() < 2 || text.front() != '(' || text.back() != ')') {
				error = count == 1 ? "default must be a number" : "default must be a number or (x, y, ...)";
				return false;
			}
			std::vector<float> values;
			std::string_view inner = text.substr(1, text.size() - 2);
			while (true) {
				const size_t comma = inner.find(',');
				float value = 0.0f;
				if (!ParseFloat(inner.substr(0, comma), value)) {
					error = "'" + std::string(StringHelper::TrimView(inner.substr(0, comma))) + "' is not a number";
					return false;
				}
				values.push_back(value);
				if (comma == std::string_view::npos) break;
				inner.remove_prefix(comma + 1);
			}
			const bool colorWithoutAlpha = type == ShaderPropertyType::Color && values.size() == 3;
			if (static_cast<int>(values.size()) != count && !colorWithoutAlpha) {
				error = "expected " + std::to_string(count) + " components, got " + std::to_string(values.size());
				return false;
			}
			out = glm::vec4(0.0f);
			for (size_t i = 0; i < values.size(); ++i) out[static_cast<int>(i)] = values[i];
			if (colorWithoutAlpha) out.a = 1.0f;
			return true;
		}

		bool ParsePropertyType(std::string_view text, ShaderPropertyType& out) {
			const std::string lower = StringHelper::ToLower(text);
			if (lower == "float" || lower == "f32") out = ShaderPropertyType::Float;
			else if (lower == "vec2") out = ShaderPropertyType::Vec2;
			else if (lower == "vec3") out = ShaderPropertyType::Vec3;
			else if (lower == "vec4") out = ShaderPropertyType::Vec4;
			else if (lower == "color") out = ShaderPropertyType::Color;
			else if (lower == "texture") out = ShaderPropertyType::Texture;
			else if (lower == "storagetexture") out = ShaderPropertyType::StorageTexture;
			else if (lower == "buffer" || lower == "storagebuffer") out = ShaderPropertyType::StorageBuffer;
			else return false;
			return true;
		}

		bool ParseStorageAccess(std::string_view text, StorageAccess& out) {
			const std::string lower = StringHelper::ToLower(text);
			if (lower == "read") out = StorageAccess::Read;
			else if (lower == "write") out = StorageAccess::Write;
			else if (lower == "read_write" || lower == "readwrite") out = StorageAccess::ReadWrite;
			else return false;
			return true;
		}

		// `<format> [access]` of a storageTexture, `<wgsl element type> [access]` of a buffer. Access defaults to
		// write (textures) / read_write (buffers) and is checked against the target after the header is read.
		bool ParseStorageDeclaration(std::string_view rest, ShaderProperty& out, bool& accessGiven, std::string& error) {
			rest = StringHelper::TrimView(rest);
			std::string_view typeText = rest;
			std::string_view accessText;
			// The element type may hold spaces inside <...>; the access keyword, if any, follows the last '>' or word.
			const size_t close = rest.rfind('>');
			const size_t space = rest.find_last_of(" \t");
			if (space != std::string_view::npos && (close == std::string_view::npos || space > close)) {
				typeText = StringHelper::TrimView(rest.substr(0, space));
				accessText = StringHelper::TrimView(rest.substr(space + 1));
			}
			if (typeText.empty()) {
				error = out.Type == ShaderPropertyType::StorageTexture
					? "storageTexture needs a format: r32float, rgba16float or rgba32float"
					: "buffer needs a WGSL element type, e.g. `// @property buffer points vec4<f32>`";
				return false;
			}
			accessGiven = !accessText.empty();
			out.Access = out.Type == ShaderPropertyType::StorageTexture ? StorageAccess::Write : StorageAccess::ReadWrite;
			if (accessGiven && !ParseStorageAccess(accessText, out.Access)) {
				error = "unknown access '" + std::string(accessText) + "' (read, write, read_write)";
				return false;
			}
			if (out.Type == ShaderPropertyType::StorageTexture) {
				const std::string format = StringHelper::ToLower(typeText);
				if (format == "r32float") out.StorageFormat = StorageTextureFormat::R32Float;
				else if (format == "rgba16float") out.StorageFormat = StorageTextureFormat::Rgba16Float;
				else if (format == "rgba32float") out.StorageFormat = StorageTextureFormat::Rgba32Float;
				else {
					error = "storage texture format '" + std::string(typeText) + "' is not supported (r32float, rgba16float, rgba32float)";
					return false;
				}
				if (out.Access == StorageAccess::ReadWrite && out.StorageFormat != StorageTextureFormat::R32Float) {
					error = "read_write storage access needs r32float on WebGPU; use read in one pass and write in another (ping-pong)";
					return false;
				}
				return true;
			}
			std::string type;
			for (char c : typeText) if (!std::isspace(static_cast<unsigned char>(c))) type += c;
			if (type.empty() || !IsIdentifierStart(type[0]) || type.find_first_of(";,=(){}") != std::string::npos) {
				error = "'" + std::string(typeText) + "' is not a WGSL type";
				return false;
			}
			if (out.Access == StorageAccess::Write) {
				error = "storage buffers are read or read_write";
				return false;
			}
			out.ElementType = std::move(type);
			out.ElementSize = GetStorageElementSize(out.ElementType);
			return true;
		}

		// `[instance] <type> <name> [= <default>] [range(<min>, <max>)]`
		bool ParseProperty(std::string_view text, int line, ShaderProperty& out, std::string& error, bool& accessGiven) {
			text = StringHelper::TrimView(text);
			size_t cursor = 0;
			auto readWord = [&]() {
				while (cursor < text.size() && std::isspace(static_cast<unsigned char>(text[cursor]))) ++cursor;
				const size_t begin = cursor;
				while (cursor < text.size() && IsIdentifierChar(text[cursor])) ++cursor;
				return text.substr(begin, cursor - begin);
			};
			std::string_view typeText = readWord();
			if (typeText == "instance") {
				out.PerInstance = true;
				typeText = readWord();
			}
			if (!ParsePropertyType(typeText, out.Type)) {
				error = typeText.empty() ? "@property needs a type: float, vec2, vec3, vec4, color, texture, storageTexture or buffer"
					: "unknown property type '" + std::string(typeText) + "' (float, vec2, vec3, vec4, color, texture, storageTexture, buffer)";
				return false;
			}
			const std::string_view name = readWord();
			if (!IsIdentifier(name)) {
				error = "@property needs a name after the type";
				return false;
			}
			if (name.size() >= 4 && name.substr(0, 4) == "fnk_") {
				error = "property names starting with 'fnk_' are reserved for the engine";
				return false;
			}
			if (ReservedNames().count(name)) {
				error = "'" + std::string(name) + "' is reserved; pick another property name";
				return false;
			}
			out.Name = std::string(name);
			out.NameHash = HashShaderPropertyName(name);
			out.Line = line;
			out.Default = out.Type == ShaderPropertyType::Color ? glm::vec4(1.0f) : glm::vec4(0.0f);
			if (out.Type == ShaderPropertyType::StorageTexture || out.Type == ShaderPropertyType::StorageBuffer) {
				return ParseStorageDeclaration(text.substr(cursor), out, accessGiven, error);
			}

			std::string_view rest = StringHelper::TrimView(text.substr(cursor));
			std::string_view rangeText;
			const std::string lowerRest = StringHelper::ToLower(rest);
			if (const size_t range = lowerRest.find("range"); range != std::string::npos) {
				rangeText = StringHelper::TrimView(rest.substr(range + 5));
				rest = StringHelper::TrimView(rest.substr(0, range));
			}
			if (!rest.empty()) {
				if (rest.front() != '=') {
					error = "unexpected '" + std::string(rest) + "' (expected '= <default>' or 'range(min, max)')";
					return false;
				}
				const std::string_view value = StringHelper::TrimView(rest.substr(1));
				if (out.Type == ShaderPropertyType::Texture) {
					const std::string lower = StringHelper::ToLower(value);
					if (lower == "white") out.DefaultTexture = ShaderDefaultTexture::White;
					else if (lower == "black") out.DefaultTexture = ShaderDefaultTexture::Black;
					else if (lower == "gray" || lower == "grey") out.DefaultTexture = ShaderDefaultTexture::Gray;
					else if (lower == "normal" || lower == "bump") out.DefaultTexture = ShaderDefaultTexture::Normal;
					else {
						error = "texture default must be white, black, gray or normal";
						return false;
					}
				}
				else if (!ParseVector(value, out.Type, out.Default, error)) {
					return false;
				}
			}
			if (!rangeText.empty()) {
				if (out.Type == ShaderPropertyType::Texture || out.Type == ShaderPropertyType::Color) {
					error = "range() applies to float and vector properties only";
					return false;
				}
				glm::vec4 bounds{ 0.0f };
				std::string rangeError;
				if (!ParseVector(rangeText, ShaderPropertyType::Vec2, bounds, rangeError) || rangeText.front() != '(') {
					error = "range must be range(min, max)";
					return false;
				}
				if (bounds.x > bounds.y) {
					error = "range minimum is greater than its maximum";
					return false;
				}
				out.HasRange = true;
				out.Min = bounds.x;
				out.Max = bounds.y;
				out.Default = glm::clamp(out.Default, glm::vec4(out.Min), glm::vec4(out.Max));
			}
			return true;
		}

		bool ParseBool(std::string_view text, bool& out) {
			const std::string lower = StringHelper::ToLower(StringHelper::TrimView(text));
			if (lower == "true" || lower == "on" || lower == "yes" || lower == "1") { out = true; return true; }
			if (lower == "false" || lower == "off" || lower == "no" || lower == "0") { out = false; return true; }
			return false;
		}

		uint32_t AlignUp(uint32_t value, uint32_t alignment) {
			return (value + alignment - 1) / alignment * alignment;
		}

		const char* WgslType(ShaderPropertyType type) {
			switch (type) {
				case ShaderPropertyType::Float: return "f32";
				case ShaderPropertyType::Vec2: return "vec2<f32>";
				case ShaderPropertyType::Vec3: return "vec3<f32>";
				case ShaderPropertyType::Vec4:
				case ShaderPropertyType::Color: return "vec4<f32>";
				case ShaderPropertyType::Texture:
				case ShaderPropertyType::StorageTexture:
				case ShaderPropertyType::StorageBuffer: break;
			}
			return "";
		}

		int CountLines(std::string_view text) {
			return static_cast<int>(std::count(text.begin(), text.end(), '\n'));
		}

		void ReplaceAll(std::string& text, std::string_view from, std::string_view to) {
			for (size_t pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos + to.size())) {
				text.replace(pos, from.size(), to);
			}
		}
	}

	namespace {
		// `instance` holds this draw's values; the entry points fill it before they call user code.
		std::string ComposeInstanceProperties(const ShaderDescription& description) {
			std::string fields, assignments;
			for (const ShaderProperty& property : description.Properties) {
				const int components = property.GetComponentCount();
				if (!property.PerInstance || components == 0 || property.InstanceOffset + components > k_MaxShaderInstanceFloats) continue;
				fields += "\t" + property.Name + ": " + WgslType(property.Type) + ",\n";
				assignments += "\tinstance." + property.Name + " = v." + std::string("xyzw").substr(property.InstanceOffset, components) + ";\n";
			}
			return "\nstruct InstanceProperties {\n" + fields + "};\nvar<private> instance: InstanceProperties;\nfn fnk_setInstance(v: vec4<f32>) {\n"
				+ assignments + "}\n";
		}

		// Adds the instance vec4 to the vertex input and the varyings of a template that has none.
		void RouteInstanceValues(std::string& entries, ShaderTarget target) {
			auto after = [&](std::string_view line, const std::string& added) {
				FNK_CORE_ASSERT(entries.find(line) != std::string::npos, FunkeErrorCode::InvalidArgument, "Shader template changed: instance values have no anchor");
				ReplaceAll(entries, line, std::string(line) + added);
			};
			const bool mesh = target == ShaderTarget::Mesh3D;
			const std::string input = "\n\t@location(" + std::to_string(mesh ? k_MeshInstanceValuesLocation : k_SpriteInstanceValuesLocation)
				+ ") fnk_instance: vec4<f32>,";
			const std::string pass = "\n\tout.fnk_instance = in.fnk_instance;", read = "\n\tfnk_setInstance(in.fnk_instance);";
			if (mesh) {
				after("@location(13) uvTransform: vec4<f32>,", input);
				after("@location(6) @interpolate(flat) fogged: f32,", "\n\t@location(7) @interpolate(flat) fnk_instance: vec4<f32>,");
				after("out.fogged = in.emissive.w;", pass);
				after("fn fnk_surfaceInput(in: FnkVaryings, frontFacing: bool) -> SurfaceInput {", read);
			}
			else {
				after("@location(8) i_data7: vec4<u32>,", input);
				after("@location(8) @interpolate(flat) maskSlice: vec4<u32>,", "\n\t@location(9) @interpolate(flat) fnk_instance: vec4<f32>,");
				after("out.fnk_surface = in.i_data2.w;", pass);
				after("fn fnk_spriteColor(in: FnkVaryings) -> vec4<f32> {", read);
			}
		}
	}

	namespace {
		// Whether user code may sample the sun's shadow map at places other than the pixel being shaded.
		bool ReadsSunShadowElsewhere(std::string_view code, ShaderTarget target) {
			if (target == ShaderTarget::PostProcess) {
				for (const std::string_view name : { "SunVisibility", "sceneShadow", "fnk_sunCascade" }) {
					if (code.find(name) != std::string_view::npos) return true;
				}
				return false;
			}
			if (target != ShaderTarget::Mesh3D) return false;
			for (const std::string_view name : { "fnk_shadowMap", "fnk_shadowCascade", "fnk_softShadow" }) {
				if (code.find(name) != std::string_view::npos) return true;
			}
			// fnk_shadowFactor(in.relativePosition, ...) is the pixel itself.
			constexpr std::string_view call = "fnk_shadowFactor(", own = ".relativePosition,";
			for (size_t at = code.find(call); at != std::string_view::npos; at = code.find(call, at + 1)) {
				const std::string_view argument = code.substr(at + call.size());
				size_t name = 0;
				while (name < argument.size() && (std::isalnum(static_cast<unsigned char>(argument[name])) || argument[name] == '_')) ++name;
				if (argument.substr(name, own.size()) != own) return true;
			}
			return false;
		}
	}

	int ShaderProperty::GetComponentCount() const {
		switch (Type) {
			case ShaderPropertyType::Float: return 1;
			case ShaderPropertyType::Vec2: return 2;
			case ShaderPropertyType::Vec3: return 3;
			case ShaderPropertyType::Vec4:
			case ShaderPropertyType::Color: return 4;
			case ShaderPropertyType::Texture:
			case ShaderPropertyType::StorageTexture:
			case ShaderPropertyType::StorageBuffer: break;
		}
		return 0;
	}

	const ComputeKernel* ShaderDescription::FindKernel(std::string_view name) const {
		if (name.empty()) return Kernels.empty() ? nullptr : &Kernels.front();
		for (const ComputeKernel& kernel : Kernels) {
			if (kernel.Name == name) return &kernel;
		}
		return nullptr;
	}

	const ShaderProperty* ShaderDescription::FindProperty(std::string_view name) const {
		for (const ShaderProperty& property : Properties) {
			if (property.Name == name) return &property;
		}
		return nullptr;
	}

	bool ShaderParseResult::HasErrors() const {
		return std::any_of(Diagnostics.begin(), Diagnostics.end(), [](const ShaderDiagnostic& d) { return d.IsError; });
	}

	ShaderParseResult ParseCustomShader(std::string_view source) {
		ShaderParseResult result;
		ShaderDescription& description = result.Description;
		auto error = [&](int line, std::string message) { result.Diagnostics.push_back({ line, std::move(message), true }); };
		auto warning = [&](int line, std::string message) { result.Diagnostics.push_back({ line, std::move(message), false }); };

		bool blendSet = false, cullSet = false, depthWriteSet = false;
		int sceneInputsLine = 0;
		int reflectionLine = 0;
		std::unordered_set<std::string> declaredNames;
		std::unordered_set<std::string> explicitAccess;
		int lineNumber = 0;
		size_t lineStart = 0;
		while (lineStart <= source.size()) {
			const size_t lineEnd = std::min(source.find('\n', lineStart), source.size());
			const std::string_view line = StringHelper::TrimView(source.substr(lineStart, lineEnd - lineStart));
			++lineNumber;
			lineStart = lineEnd + 1;
			if (line.size() < 3 || line.substr(0, 2) != "//") continue;
			const std::string_view comment = StringHelper::TrimView(line.substr(2));
			if (comment.empty() || comment.front() != '@') continue;

			size_t keyEnd = 1;
			while (keyEnd < comment.size() && IsIdentifierChar(comment[keyEnd])) ++keyEnd;
			const std::string key = StringHelper::ToLower(comment.substr(1, keyEnd - 1));
			const std::string_view value = StringHelper::TrimView(comment.substr(keyEnd));

			if (key == "name" || key == "shader") {
				std::string_view name = value;
				if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size() - 2);
				description.Name = std::string(StringHelper::TrimView(name));
			}
			else if (key == "target") {
				const std::string lower = StringHelper::ToLower(value);
				if (lower == "mesh3d" || lower == "mesh") description.Target = ShaderTarget::Mesh3D;
				else if (lower == "sprite2d" || lower == "sprite") description.Target = ShaderTarget::Sprite2D;
				else if (lower == "ui") description.Target = ShaderTarget::UI;
				else if (lower == "postprocess" || lower == "post") description.Target = ShaderTarget::PostProcess;
				else if (lower == "skybox" || lower == "sky") description.Target = ShaderTarget::Skybox;
				else if (lower == "compute") description.Target = ShaderTarget::Compute;
				else error(lineNumber, "unknown target '" + std::string(value) + "' (Mesh3D, Sprite2D, UI, PostProcess, Skybox, Compute)");
			}
			else if (key == "blend") {
				const std::string lower = StringHelper::ToLower(value);
				blendSet = true;
				if (lower == "opaque" || lower == "off") description.Blend = ShaderBlend::Opaque;
				else if (lower == "alpha" || lower == "transparent") description.Blend = ShaderBlend::Alpha;
				else if (lower == "additive" || lower == "add") description.Blend = ShaderBlend::Additive;
				else error(lineNumber, "unknown blend '" + std::string(value) + "' (Opaque, Alpha, Additive)");
			}
			else if (key == "cull") {
				const std::string lower = StringHelper::ToLower(value);
				cullSet = true;
				if (lower == "back") description.Cull = ShaderCull::Back;
				else if (lower == "front") description.Cull = ShaderCull::Front;
				else if (lower == "none" || lower == "off") description.Cull = ShaderCull::None;
				else error(lineNumber, "unknown cull mode '" + std::string(value) + "' (Back, Front, None)");
			}
			else if (key == "depthwrite") {
				depthWriteSet = true;
				if (!ParseBool(value, description.DepthWrite)) error(lineNumber, "@depthWrite expects true or false");
			}
			else if (key == "sceneinputs") {
				sceneInputsLine = lineNumber;
				bool on = true;
				if (!value.empty() && !ParseBool(value, on)) error(lineNumber, "@sceneInputs expects nothing, true or false");
				description.ReadsScene = on;
			}
			else if (key == "reflection") {
				reflectionLine = lineNumber;
				bool on = true;
				if (!value.empty() && !ParseBool(value, on)) error(lineNumber, "@reflection expects nothing, true or false");
				description.ReadsReflection = on;
			}
			else if (key == "displacement") {
				if (!ParseFloat(value, description.Displacement) || description.Displacement < 0.0f) {
					description.Displacement = 0.0f;
					error(lineNumber, "@displacement expects a distance >= 0 (local units)");
				}
			}
			else if (key == "property") {
				ShaderProperty property;
				std::string message;
				bool accessGiven = false;
				if (!ParseProperty(value, lineNumber, property, message, accessGiven)) {
					error(lineNumber, message);
					continue;
				}
				const std::string samplerName = property.Name + "Sampler";
				// Mesh3D binds storage textures sampled, with a sampler like texture properties.
				const bool hasSampler = property.Type == ShaderPropertyType::Texture || property.Type == ShaderPropertyType::StorageTexture;
				if (declaredNames.count(property.Name) || (hasSampler && declaredNames.count(samplerName))) {
					error(lineNumber, "property '" + property.Name + "' is declared twice");
					continue;
				}
				declaredNames.insert(property.Name);
				if (hasSampler) declaredNames.insert(samplerName);
				if (accessGiven) explicitAccess.insert(property.Name);
				description.Properties.push_back(std::move(property));
			}
			else {
				warning(lineNumber, "unknown directive '@" + key + "' is ignored (@name, @target, @blend, @cull, @depthWrite, @displacement, @sceneInputs, @reflection, @property)");
			}
		}

		if (!blendSet) {
			description.Blend = description.Target == ShaderTarget::Sprite2D || description.Target == ShaderTarget::UI
				? ShaderBlend::Alpha : ShaderBlend::Opaque;
		}
		if (!cullSet) description.Cull = description.Target == ShaderTarget::Mesh3D ? ShaderCull::Back : ShaderCull::None;
		if (!depthWriteSet) description.DepthWrite = description.Blend == ShaderBlend::Opaque;
		if (description.Target == ShaderTarget::PostProcess && blendSet && description.Blend != ShaderBlend::Opaque) {
			warning(0, "@blend is ignored for PostProcess shaders: they replace the screen");
		}
		if (description.Target == ShaderTarget::Skybox) {
			if (blendSet && description.Blend != ShaderBlend::Opaque) warning(0, "@blend is ignored for Skybox shaders: the sky is the background");
			description.Blend = ShaderBlend::Opaque;
			description.DepthWrite = false;
		}

		if (description.ReadsReflection && description.Target != ShaderTarget::Mesh3D) {
			error(reflectionLine, "@reflection is only for Mesh3D shaders");
			description.ReadsReflection = false;
		}
		else if (!description.ReadsReflection && description.Target == ShaderTarget::Mesh3D
			&& (source.find("sampleReflection(") != std::string_view::npos || source.find("hasReflection(") != std::string_view::npos)
			&& source.find("fn sampleReflection") == std::string_view::npos && source.find("fn hasReflection") == std::string_view::npos) {
			error(0, "sampleReflection and hasReflection need `// @reflection` in the header");
		}

		if (description.ReadsScene) {
			if (description.Target != ShaderTarget::Mesh3D) {
				error(sceneInputsLine, "@sceneInputs is only for Mesh3D shaders (PostProcess shaders already read the screen and depth)");
				description.ReadsScene = false;
			}
			else if (description.Blend == ShaderBlend::Opaque) {
				error(sceneInputsLine, "@sceneInputs needs `// @blend Alpha` or `// @blend Additive`: an opaque surface would hide the scene it reads");
				description.ReadsScene = false;
			}
		}

		// WGSL uniform layout: f32 aligns to 4, vec2 to 8, vec3 and vec4 to 16; the block is padded to 16.
		uint32_t cursor = 0;
		uint32_t textureSlot = 0;
		uint32_t storageSlot = 0;
		const bool storageTarget = description.Target == ShaderTarget::Mesh3D || description.Target == ShaderTarget::Compute;
		std::string storageSignature;
		for (ShaderProperty& property : description.Properties) {
			if (property.PerInstance) {
				if (property.GetComponentCount() == 0) error(property.Line, "instance properties are float, vec2, vec3, vec4 or color; '" + property.Name + "' is not");
				else if (description.Target != ShaderTarget::Mesh3D && description.Target != ShaderTarget::UI) {
					error(property.Line, "instance properties are for Mesh3D and UI shaders");
				}
			}
			if (property.Type == ShaderPropertyType::Texture) {
				property.TextureSlot = textureSlot++;
				continue;
			}
			if (property.Type == ShaderPropertyType::StorageTexture || property.Type == ShaderPropertyType::StorageBuffer) {
				const bool texture = property.Type == ShaderPropertyType::StorageTexture;
				if (!storageTarget) {
					error(property.Line, std::string(texture ? "storageTexture" : "buffer") + " properties are for Mesh3D and Compute shaders");
					continue;
				}
				if (description.Target == ShaderTarget::Mesh3D) {
					// Vertex and fragment stages only read: a Compute shader writes the resource earlier in the frame.
					if (explicitAccess.count(property.Name) && property.Access != StorageAccess::Read) {
						error(property.Line, "Mesh3D shaders only read '" + property.Name + "'; write it from a Compute shader");
					}
					property.Access = StorageAccess::Read;
				}
				if (storageSlot >= k_MaxShaderStorageProperties) {
					error(property.Line, "'" + property.Name + "' exceeds the limit of " + std::to_string(k_MaxShaderStorageProperties)
						+ " storageTexture/buffer properties per shader");
				}
				property.StorageSlot = storageSlot++;
				if (texture) ++description.StorageTextureCount;
				else ++description.StorageBufferCount;
				storageSignature += std::to_string(static_cast<int>(property.Type)) + ":" + std::to_string(static_cast<int>(property.StorageFormat))
					+ ":" + std::to_string(static_cast<int>(property.Access)) + ":" + property.ElementType + ";";
				continue;
			}
			const int components = property.GetComponentCount();
			if (property.PerInstance && (description.Target == ShaderTarget::Mesh3D || description.Target == ShaderTarget::UI)) {
				property.InstanceOffset = description.InstanceFloats;
				description.InstanceFloats += static_cast<uint32_t>(components);
				if (description.InstanceFloats > k_MaxShaderInstanceFloats) {
					error(property.Line, "'" + property.Name + "' exceeds the " + std::to_string(k_MaxShaderInstanceFloats)
						+ " floats all instance properties of a shader share");
				}
			}
			const uint32_t alignment = components == 1 ? 4u : components == 2 ? 8u : 16u;
			property.Offset = AlignUp(cursor, alignment);
			cursor = property.Offset + static_cast<uint32_t>(components) * 4u;
		}
		description.UniformSize = std::max(16u, AlignUp(cursor, 16u));
		description.TextureCount = textureSlot;
		if (!storageSignature.empty()) {
			// FNV-1a over the storage declarations plus the texture count: the bind group layout depends on both.
			storageSignature += "t" + std::to_string(textureSlot);
			uint32_t hash = 2166136261u;
			for (unsigned char c : storageSignature) hash = (hash ^ c) * 16777619u;
			description.StorageSignature = hash & 0x7FFFFFFFu;
		}
		if (textureSlot > k_MaxShaderTextureProperties) {
			for (const auto& property : description.Properties) {
				if (property.Type == ShaderPropertyType::Texture && property.TextureSlot >= k_MaxShaderTextureProperties) {
					error(property.Line, "texture property '" + property.Name + "' exceeds the "
						+ ShaderTargetToString(description.Target) + " material budget of "
						+ std::to_string(k_MaxShaderTextureProperties) + " textures (found " + std::to_string(textureSlot) + ")");
				}
			}
		}

		const std::string code = StripComments(source);
		if (description.Target == ShaderTarget::Compute) {
			for (const ShaderProperty& property : description.Properties) {
				if (property.Name == "params" || property.Name == "paramsSampler") {
					error(property.Line, "'params' is the Compute shader's property block; pick another property name");
				}
			}
			ParseComputeKernels(code, result);
			for (const char* attribute : { "@group", "@binding" }) {
				if (const size_t pos = code.find(attribute); pos != std::string::npos) {
					error(LineAt(code, pos), std::string(attribute) + " is generated by the engine; declare resources with "
						"`// @property storageTexture <name> <format>`, `// @property buffer <name> <type>` or `// @property texture <name>`");
				}
			}
			return result;
		}
		description.CutsOut = description.Target == ShaderTarget::Mesh3D && !description.ReadsScene && !description.ReadsReflection
			&& ContainsWord(code, "discard");
		description.ReadsSunShadow = ReadsSunShadowElsewhere(code, description.Target);
		if (FindFunction(code, "surface") == 0) {
			error(0, "missing `fn surface(in: SurfaceInput) -> SurfaceOutput`");
		}
		if (const int vertexLine = FindFunction(code, "vertex"); vertexLine != 0) {
			if (description.Target == ShaderTarget::PostProcess || description.Target == ShaderTarget::Skybox) {
				warning(vertexLine, std::string(ShaderTargetToString(description.Target)) + " shaders have no vertex stage; fn vertex is not called");
			}
			else {
				description.HasVertexFunction = true;
				// The engine cannot bound what fn vertex does; only the author can.
				if (description.Target == ShaderTarget::Mesh3D && description.Displacement <= 0.0f) {
					warning(vertexLine, "fn vertex without `// @displacement <distance>`: meshes with this shader are never culled, "
						"and their selection box and bounds picking ignore the motion");
				}
			}
		}
		for (const char* attribute : { "@group", "@binding" }) {
			if (const size_t pos = code.find(attribute); pos != std::string::npos) {
				error(LineAt(code, pos), std::string(attribute) + " is generated by the engine; declare textures with `// @property texture <name>`");
			}
		}
		for (const char* entry : { "vs_main", "fs_main", "vs_shadow" }) {
			if (const int line = FindFunction(code, entry); line != 0) {
				error(line, std::string(entry) + " is the engine's entry point; write fn surface (and optionally fn vertex) instead");
			}
		}
		return result;
	}

	int ComposedShader::ToUserLine(int composedLine) const {
		const int line = composedLine - UserLineOffset;
		return line >= 1 && line <= UserLineCount ? line : 0;
	}

	ComposedShader ComposeCustomShader(const ShaderDescription& description, std::string_view userSource) {
		if (description.Target == ShaderTarget::Compute) return ComposeComputeShader(description, userSource);
		std::string prelude = "// Generated by Funke from a user shader; the user source follows the prelude verbatim.\n";
		prelude += k_CommonPrelude;

		prelude += "\nstruct MaterialProperties {\n";
		bool anyValue = false;
		for (const ShaderProperty& property : description.Properties) {
			if (property.GetComponentCount() == 0) continue;
			prelude += "\t" + property.Name + ": " + WgslType(property.Type) + ",\n";
			anyValue = true;
		}
		if (!anyValue) prelude += "\tfnk_unused: vec4<f32>,\n";
		prelude += "};\n\n@group(1) @binding(1) var<uniform> material: MaterialProperties;\n";
		if (description.InstanceFloats > 0) prelude += ComposeInstanceProperties(description);
		for (const ShaderProperty& property : description.Properties) {
			if (property.Type != ShaderPropertyType::Texture) continue;
			const uint32_t binding = k_CustomShaderFirstTextureBinding + property.TextureSlot * 2;
			prelude += "@group(1) @binding(" + std::to_string(binding) + ") var " + property.Name + ": texture_2d<f32>;\n";
			prelude += "@group(1) @binding(" + std::to_string(binding + 1) + ") var " + property.Name + "Sampler: sampler;\n";
		}
		// Mesh3D reads storage resources a Compute shader wrote: textures sampled (32-bit formats with a nearest
		// sampler), buffers as read-only arrays.
		for (const ShaderProperty& property : description.Properties) {
			const uint32_t binding = k_CustomShaderFirstStorageBinding + property.StorageSlot * 2;
			if (property.Type == ShaderPropertyType::StorageTexture) {
				prelude += "@group(1) @binding(" + std::to_string(binding) + ") var " + property.Name + ": texture_2d<f32>;\n";
				prelude += "@group(1) @binding(" + std::to_string(binding + 1) + ") var " + property.Name + "Sampler: sampler;\n";
			}
			else if (property.Type == ShaderPropertyType::StorageBuffer) {
				prelude += "@group(1) @binding(" + std::to_string(binding) + ") var<storage, read> " + property.Name
					+ ": array<" + property.ElementType + ">;\n";
			}
		}

		const char* targetPrelude = k_Mesh3DPrelude;
		const char* entryPoints = k_Mesh3DEntryPoints;
		switch (description.Target) {
			case ShaderTarget::Mesh3D: break;
			case ShaderTarget::Sprite2D:
			case ShaderTarget::UI:
				targetPrelude = k_Sprite2DPrelude;
				entryPoints = k_Sprite2DEntryPoints;
				break;
			case ShaderTarget::PostProcess:
				targetPrelude = k_PostProcessPrelude;
				entryPoints = k_PostProcessEntryPoints;
				break;
			case ShaderTarget::Skybox:
				targetPrelude = k_SkyboxPrelude;
				entryPoints = k_SkyboxEntryPoints;
				break;
			case ShaderTarget::Compute: break;
		}
		prelude += targetPrelude;
		if (description.Target == ShaderTarget::Mesh3D && description.ReadsScene) prelude += k_Mesh3DScenePrelude;
		if (description.Target == ShaderTarget::Mesh3D && description.ReadsReflection) prelude += k_Mesh3DReflectionPrelude;
		prelude += "\nconst FNK_BLEND_MODE: u32 = " + std::to_string(static_cast<int>(description.Blend)) + "u;\n";
		prelude += "// ---- user source ----\n";

		std::string entries = entryPoints;
		if (description.CutsOut) entries += k_Mesh3DCutoutEntryPoints;
#if FUNKE_WITH_3D
		if (description.Target == ShaderTarget::Mesh3D) entries += BuiltInShaders::k_LightProbeVolumeWGSL;
#endif
		ReplaceAll(entries, "FNK_VERTEX_CALL", !description.HasVertexFunction ? ""
			: description.InstanceFloats > 0 ? "fnk_setInstance(in.fnk_instance);\n\tv = vertex(v);" : "v = vertex(v);");
		if (description.InstanceFloats > 0) RouteInstanceValues(entries, description.Target);

		ComposedShader composed;
		composed.UserLineOffset = CountLines(prelude);
		composed.UserLineCount = CountLines(userSource) + 1;
		composed.Wgsl.reserve(prelude.size() + userSource.size() + entries.size() + 64);
		composed.Wgsl += prelude;
		composed.Wgsl.append(userSource.data(), userSource.size());
		composed.Wgsl += "\n// ---- engine entry points ----\n";
		if (description.Target == ShaderTarget::Sprite2D || description.Target == ShaderTarget::UI) {
			composed.Wgsl += SceneSurface2D::k_SurfaceWGSL;
		}
		composed.Wgsl += entries;
		return composed;
	}

	std::string_view GetFallbackShaderSource(ShaderTarget target) {
		switch (target) {
			case ShaderTarget::Mesh3D: return k_Mesh3DFallback;
			case ShaderTarget::Sprite2D:
			case ShaderTarget::UI: return k_Sprite2DFallback;
			case ShaderTarget::PostProcess: return k_PostProcessFallback;
			case ShaderTarget::Skybox: return k_SkyboxFallback;
			case ShaderTarget::Compute: break;
		}
		return k_Mesh3DFallback;
	}

	const std::vector<ShaderTemplate>& GetSkyboxShaderTemplates() {
		static const std::vector<ShaderTemplate> s_Templates = {
			{ "Gradient Sky", "GradientSky", R"WGSL(// @name Gradient Sky
// @target Skybox
// @property color top = (0.24, 0.45, 0.78, 1)
// @property color horizon = (0.73, 0.83, 0.93, 1)
// @property color ground = (0.36, 0.34, 0.31, 1)
// @property float curve = 0.6 range(0.05, 4)
// @property float showSun = 1 range(0, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	let up = in.direction.y;
	var color = mix(material.horizon.rgb, material.ground.rgb, smoothstep(0.0, 0.2, -up));
	if (up >= 0.0) {
		color = mix(material.horizon.rgb, material.top.rgb, pow(up, material.curve));
	}
	if (material.showSun > 0.5) {
		color = addSun(color, in);
	}
	out.color = color;
	return out;
}
)WGSL" },
			{ "6-Sided Sky", "SixSidedSky", R"WGSL(// @name 6-Sided Sky
// @target Skybox
// Each cube face shows its texture times its color; leave a texture empty for a plain color.
// Front looks down -Z (the default camera direction).
// @property texture front = white
// @property texture back = white
// @property texture left = white
// @property texture right = white
// @property texture up = white
// @property texture down = white
// @property color frontColor = (1, 1, 1, 1)
// @property color backColor = (1, 1, 1, 1)
// @property color leftColor = (1, 1, 1, 1)
// @property color rightColor = (1, 1, 1, 1)
// @property color upColor = (1, 1, 1, 1)
// @property color downColor = (1, 1, 1, 1)
// @property float rotation = 0 range(0, 360)
// @property float exposure = 1 range(0, 8)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	let d = rotateY(in.direction, material.rotation);
	let a = abs(d);
	// Face-local UV in 0..1, image upright when seen from inside the cube.
	var color: vec3<f32>;
	if (a.x >= a.y && a.x >= a.z) {
		if (d.x > 0.0) {
			let uv = vec2<f32>(-d.z, -d.y) / a.x * 0.5 + 0.5;
			color = textureSampleLevel(right, rightSampler, uv, 0.0).rgb * material.rightColor.rgb;
		} else {
			let uv = vec2<f32>(d.z, -d.y) / a.x * 0.5 + 0.5;
			color = textureSampleLevel(left, leftSampler, uv, 0.0).rgb * material.leftColor.rgb;
		}
	} else if (a.y >= a.z) {
		if (d.y > 0.0) {
			let uv = vec2<f32>(d.x, d.z) / a.y * 0.5 + 0.5;
			color = textureSampleLevel(up, upSampler, uv, 0.0).rgb * material.upColor.rgb;
		} else {
			let uv = vec2<f32>(d.x, -d.z) / a.y * 0.5 + 0.5;
			color = textureSampleLevel(down, downSampler, uv, 0.0).rgb * material.downColor.rgb;
		}
	} else {
		if (d.z < 0.0) {
			let uv = vec2<f32>(d.x, -d.y) / a.z * 0.5 + 0.5;
			color = textureSampleLevel(front, frontSampler, uv, 0.0).rgb * material.frontColor.rgb;
		} else {
			let uv = vec2<f32>(-d.x, -d.y) / a.z * 0.5 + 0.5;
			color = textureSampleLevel(back, backSampler, uv, 0.0).rgb * material.backColor.rgb;
		}
	}
	out.color = color * material.exposure;
	return out;
}
)WGSL" },
			{ "Panoramic Sky", "PanoramicSky", R"WGSL(// @name Panoramic Sky
// @target Skybox
// An equirectangular (2:1) panorama image around the camera.
// @property texture panorama = gray
// @property color tint = (1, 1, 1, 1)
// @property float rotation = 0 range(0, 360)
// @property float exposure = 1 range(0, 8)
// @property float showSun = 0 range(0, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	let uv = directionToPanoramaUv(rotateY(in.direction, material.rotation));
	var color = textureSampleLevel(panorama, panoramaSampler, uv, 0.0).rgb * material.tint.rgb * material.exposure;
	if (material.showSun > 0.5) {
		color = addSun(color, in);
	}
	out.color = color;
	return out;
}
)WGSL" },
		};
		return s_Templates;
	}

	const char* ShaderTargetToString(ShaderTarget target) {
		switch (target) {
			case ShaderTarget::Mesh3D: return "Mesh3D";
			case ShaderTarget::Sprite2D: return "Sprite2D";
			case ShaderTarget::UI: return "UI";
			case ShaderTarget::PostProcess: return "PostProcess";
			case ShaderTarget::Skybox: return "Skybox";
			case ShaderTarget::Compute: return "Compute";
		}
		return "Mesh3D";
	}

	std::vector<ShaderDiagnostic> ValidateCustomShaderTextureBudget(const ShaderDescription& description,
		uint32_t maxTexturesPerStage, uint32_t maxSamplersPerStage) {
		uint32_t reservedTextures = 0, reservedSamplers = 0;
		switch (description.Target) {
			// Shadow, point/spot shadow, AO and indirect light maps, the environment's cubes and the reflection probes; the
			// shadow maps share the comparison sampler, the cubes the environment sampler.
			case ShaderTarget::Mesh3D: reservedTextures = 7; reservedSamplers = 2; break;
			case ShaderTarget::Sprite2D:
			case ShaderTarget::UI: reservedTextures = 2; reservedSamplers = 2; break;
			case ShaderTarget::PostProcess: reservedTextures = 4; reservedSamplers = 2; break;
			case ShaderTarget::Skybox:
			case ShaderTarget::Compute: break;
		}
		std::vector<ShaderDiagnostic> diagnostics;
		if (reservedTextures > maxTexturesPerStage || reservedSamplers > maxSamplersPerStage) {
			diagnostics.push_back({ 0, std::string(ShaderTargetToString(description.Target))
				+ " engine bindings require " + std::to_string(reservedTextures) + " textures / "
				+ std::to_string(reservedSamplers) + " samplers per stage; device provides "
				+ std::to_string(maxTexturesPerStage) + " / " + std::to_string(maxSamplersPerStage), true });
			return diagnostics;
		}
		const uint32_t budget = std::min({ k_MaxShaderTextureProperties,
			maxTexturesPerStage - reservedTextures, maxSamplersPerStage - reservedSamplers });
		for (const auto& property : description.Properties) {
			if (property.Type == ShaderPropertyType::Texture && property.TextureSlot >= budget) {
				diagnostics.push_back({ property.Line, "texture property '" + property.Name + "' exceeds "
					+ ShaderTargetToString(description.Target) + " device budget of " + std::to_string(budget)
					+ " material textures (engine reserves " + std::to_string(reservedTextures) + " textures / "
					+ std::to_string(reservedSamplers) + " samplers per stage)", true });
			}
		}
		return diagnostics;
	}

	const char* ShaderPropertyTypeToString(ShaderPropertyType type) {
		switch (type) {
			case ShaderPropertyType::Float: return "float";
			case ShaderPropertyType::Vec2: return "vec2";
			case ShaderPropertyType::Vec3: return "vec3";
			case ShaderPropertyType::Vec4: return "vec4";
			case ShaderPropertyType::Color: return "color";
			case ShaderPropertyType::Texture: return "texture";
			case ShaderPropertyType::StorageTexture: return "storageTexture";
			case ShaderPropertyType::StorageBuffer: return "buffer";
		}
		return "float";
	}

}

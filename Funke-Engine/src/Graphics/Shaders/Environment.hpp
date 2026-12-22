#pragma once

namespace Funke::BuiltInShaders {
	inline constexpr const char* k_Grid3DWGSL = R"WGSL(
struct Uniforms {
	viewProj: mat4x4<f32>,
};
@group(0) @binding(0) var<uniform> u: Uniforms;

struct VertexOutput {
	@builtin(position) position: vec4<f32>,
	@location(0) local: vec2<f32>,
	@location(1) @interpolate(flat) centerSpacing: vec4<f32>,
	@location(2) @interpolate(flat) color: vec4<f32>,
	@location(3) @interpolate(flat) extent: f32,
};

@vertex
fn vs_main(@builtin(vertex_index) vertex: u32,
	@location(0) centerSpacing: vec4<f32>,
	@location(1) color: vec4<f32>,
	@location(2) originExtent: vec4<f32>) -> VertexOutput {
	let corners = array<vec2<f32>, 6>(vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0),
		vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
	var out: VertexOutput;
	out.local = corners[vertex] * originExtent.w;
	let relative = centerSpacing.xyz - originExtent.xyz + vec3(out.local.x, 0.0, out.local.y);
	out.position = u.viewProj * vec4(relative, 1.0);
	out.centerSpacing = centerSpacing;
	out.color = color;
	out.extent = originExtent.w;
	return out;
}

fn gridCoverage(local: vec2<f32>, center: vec2<f32>, footprint: vec2<f32>, spacing: f32) -> f32 {
	let phase = fract(center / spacing);
	let distance = abs(fract(local / spacing + phase + 0.5) - 0.5) * spacing;
	let pixels = distance / footprint;
	let lines = vec2(1.0) - smoothstep(vec2(0.0), vec2(1.0), pixels);
	let densityFade = vec2(1.0) - smoothstep(vec2(0.125), vec2(0.5), footprint / spacing);
	let coverage = lines * densityFade;
	return max(coverage.x, coverage.y);
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	let dx = dpdx(in.local);
	let dy = dpdy(in.local);
	let footprint = max(vec2(length(vec2(dx.x, dy.x)), length(vec2(dx.y, dy.y))), vec2(0.000001));
	let level = log2(max(1.0, max(footprint.x, footprint.y) * 8.0 / in.centerSpacing.w)) / log2(10.0);
	let spacing = in.centerSpacing.w * pow(10.0, floor(level));
	let transition = smoothstep(0.0, 1.0, fract(level));
	let fine = gridCoverage(in.local, in.centerSpacing.xz, footprint, spacing);
	let major = gridCoverage(in.local, in.centerSpacing.xz, footprint, spacing * 10.0);
	let coarse = gridCoverage(in.local, in.centerSpacing.xz, footprint, spacing * 100.0);
	let coverage = max(max(fine * 0.45 * (1.0 - transition), major * mix(1.0, 0.45, transition)), coarse);
	let axisDistance = abs(in.local + in.centerSpacing.xz) / footprint;
	let axes = vec2(1.0) - smoothstep(vec2(0.35), vec2(1.35), axisDistance);
	var color = mix(in.color.rgb, vec3(0.86, 0.31, 0.31), axes.y);
	color = mix(color, vec3(0.31, 0.47, 0.90), axes.x);
	let fade = 1.0 - smoothstep(0.25, 1.0, length(in.local) / in.extent);
	return vec4(color, max(coverage, max(axes.x, axes.y)) * in.color.a * fade);
}
)WGSL";

	inline constexpr const char* k_SkyWGSL = R"WGSL(
struct Sky {
	inverseViewProj: mat4x4<f32>,
	top:          vec4<f32>,  // display (sRGB) colors
	horizon:      vec4<f32>,
	ground:       vec4<f32>,
	sunDirection: vec4<f32>,  // xyz = towards the sun, w = cos of the disc radius
	sunColor:     vec4<f32>,  // a = 1 when the sun is drawn
	params:       vec4<f32>,  // x = 1 when the target format is sRGB (output must be linear)
};

@group(0) @binding(0) var<uniform> sky: Sky;

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) nearPoint: vec4<f32>,
	@location(1) farPoint:  vec4<f32>,
};

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> VertexOutput {
	// One triangle covering the viewport; homogeneous points stay linear in screen space.
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	let ndc = uv * 2.0 - vec2<f32>(1.0);
	var out: VertexOutput;
	out.clip_position = vec4<f32>(ndc, 0.0, 1.0);
	out.nearPoint = sky.inverseViewProj * vec4<f32>(ndc, 0.0, 1.0);
	out.farPoint = sky.inverseViewProj * vec4<f32>(ndc, 1.0, 1.0);
	return out;
}

fn srgbToLinear(c: vec3<f32>) -> vec3<f32> {
	let lo = c / 12.92;
	let hi = pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
	return select(hi, lo, c <= vec3<f32>(0.04045));
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	let dir = normalize(in.farPoint.xyz / in.farPoint.w - in.nearPoint.xyz / in.nearPoint.w);
	let up = dir.y;
	var color: vec3<f32>;
	if (up >= 0.0) {
		color = mix(sky.horizon.rgb, sky.top.rgb, pow(up, 0.6));
	} else {
		color = mix(sky.horizon.rgb, sky.ground.rgb, smoothstep(0.0, 0.2, -up));
	}

	if (sky.sunColor.a > 0.5) {
		let cosAngle = dot(dir, sky.sunDirection.xyz);
		let edge = (1.0 - sky.sunDirection.w) * 0.25 + 1e-5;
		let disc = smoothstep(sky.sunDirection.w - edge, sky.sunDirection.w + edge, cosAngle);
		let glow = pow(max(cosAngle, 0.0), 256.0) * 0.6 + pow(max(cosAngle, 0.0), 16.0) * 0.12;
		let horizonFade = smoothstep(-0.05, 0.02, up);
		color = mix(color, sky.sunColor.rgb, disc * horizonFade) + sky.sunColor.rgb * glow * horizonFade;
	}

	color = clamp(color, vec3<f32>(0.0), vec3<f32>(1.0));
	if (sky.params.x > 0.5) {
		color = srgbToLinear(color);
	}
	return vec4<f32>(color, 1.0);
}
)WGSL";

	inline constexpr const char* k_Particle3DWGSL = R"WGSL(
struct ParticleFrame {
	viewProj:    mat4x4<f32>,
	cameraRight: vec4<f32>,
	cameraUp:    vec4<f32>,
	params:      vec4<f32>,  // x = 1 when the target format is sRGB (output must be linear)
};

@group(0) @binding(0) var<uniform> frame: ParticleFrame;
@group(1) @binding(0) var particleTexture: texture_2d<f32>;
@group(1) @binding(1) var particleSampler: sampler;

struct ParticleMeshVertex {
	@location(4) position: vec3<f32>,
	@location(5) normal: vec3<f32>,
	@location(6) uv: vec2<f32>,
};

fn particleRotate(v: vec3<f32>, angle: f32) -> vec3<f32> {
	let c = cos(angle);
	let s = sin(angle);
	return vec3<f32>(c * v.x - s * v.y, s * v.x + c * v.y, v.z);
}

struct InstanceInput {
	@location(3) edge: f32,
	@location(0) positionSize: vec4<f32>,  // xyz = world center, w = edge length
	@location(1) color:        vec4<f32>,  // sRGB
	@location(2) params:       vec4<f32>,  // x = rotation in radians, y = 1 draws a soft round dot instead of the texture
};

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
	@location(1) color: vec4<f32>,
	@location(2) @interpolate(flat) softDot: f32,
};

@vertex
fn vs_main(@builtin(vertex_index) index: u32, in: InstanceInput) -> VertexOutput {
	var corners = array<vec2<f32>, 6>(
		vec2<f32>(-0.5, -0.5), vec2<f32>(0.5, -0.5), vec2<f32>(-0.5, 0.5),
		vec2<f32>(-0.5, 0.5), vec2<f32>(0.5, -0.5), vec2<f32>(0.5, 0.5));
	let corner = corners[index];
	let rotated = particleRotate(vec3<f32>(corner.x * in.positionSize.w, corner.y * in.edge, 0.0), in.params.x);
	let world = in.positionSize.xyz + frame.cameraRight.xyz * rotated.x + frame.cameraUp.xyz * rotated.y;
	var out: VertexOutput;
	out.clip_position = frame.viewProj * vec4<f32>(world, 1.0);
	out.uv = vec2<f32>(corner.x + 0.5, 0.5 - corner.y);
	out.color = in.color;
	out.softDot = in.params.y;
	return out;
}

fn srgbToLinear(c: vec3<f32>) -> vec3<f32> {
	let lo = c / 12.92;
	let hi = pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
	return select(hi, lo, c <= vec3<f32>(0.04045));
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	var texel = textureSample(particleTexture, particleSampler, in.uv);
	if (in.softDot > 0.5) {
		let a = clamp(1.0 - length(in.uv - vec2<f32>(0.5)) * 2.0, 0.0, 1.0);
		texel = vec4<f32>(1.0, 1.0, 1.0, a * a * (3.0 - 2.0 * a));
	}
	var rgb = clamp(in.color.rgb * texel.rgb, vec3<f32>(0.0), vec3<f32>(1.0));
	let alpha = clamp(in.color.a * texel.a, 0.0, 1.0);
	if (frame.params.x > 0.5) {
		rgb = srgbToLinear(rgb);
	}
	return vec4<f32>(rgb, alpha);
}

// Lit and soft particles (vs_fx/fs_fx); vs_main/fs_main above stay the plain unlit path without group 2.
struct ParticleFx {
	ambient:     vec4<f32>,  // linear flat + sky ambient
	depthParams: vec4<f32>,  // projection [2][2], [3][2], [2][3], [3][3]: linearizes depth for any projection
	params:      vec4<f32>,  // x = light count, y = exposure, z = tone mapping, w = scene depth: 0 none, 1 single-sampled, 2 multisampled
};

struct ParticleLight {
	positionRange: vec4<f32>,
	directionType: vec4<f32>,  // xyz = direction the light travels, w = 0 directional / 1 point / 2 spot
	radiance:      vec4<f32>,  // linear color * intensity
	spot:          vec4<f32>,  // x = cos inner, y = cos outer
};

struct ParticleLights {
	items: array<ParticleLight, 64>,
};

@group(2) @binding(0) var<uniform> fx: ParticleFx;
@group(2) @binding(1) var<uniform> fxLights: ParticleLights;
@group(2) @binding(2) var sceneDepth: texture_depth_2d;
@group(2) @binding(3) var sceneDepthMs: texture_depth_multisampled_2d;

struct FxVertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) uv: vec2<f32>,
	@location(1) color: vec4<f32>,
	@location(2) @interpolate(flat) softDot: f32,
	@location(3) lighting: vec3<f32>,
	@location(4) @interpolate(flat) effect: vec2<f32>,  // x = soft fade distance, y = 1 when lit
};

fn fxPointAttenuation(distanceSq: f32, rangeSq: f32) -> f32 {
	let ratioSq = distanceSq / rangeSq;
	let window = clamp(1.0 - ratioSq * ratioSq, 0.0, 1.0);
	return (window * window) / (distanceSq + 1.0);
}

// Same light model as lit meshes, but a half-Lambert wrap around the billboard normal: particles stand in for
// volumes (smoke, dust), so they still catch light from behind. No shadows.
fn particleLighting(world: vec3<f32>, n: vec3<f32>) -> vec3<f32> {
	var total = fx.ambient.rgb;
	let count = min(u32(fx.params.x), 64u);
	for (var i = 0u; i < count; i++) {
		let light = fxLights.items[i];
		let lightType = light.directionType.w;
		var l = -light.directionType.xyz;
		var attenuation = 1.0;
		if (lightType > 0.5) {
			let toLight = light.positionRange.xyz - world;
			let distanceSq = dot(toLight, toLight);
			let rangeSq = light.positionRange.w * light.positionRange.w;
			if (distanceSq >= rangeSq) {
				continue;
			}
			l = toLight * inverseSqrt(max(distanceSq, 1e-8));
			attenuation = fxPointAttenuation(distanceSq, rangeSq);
			if (lightType > 1.5) {
				let t = clamp((dot(-l, light.directionType.xyz) - light.spot.y) / max(light.spot.x - light.spot.y, 1e-4), 0.0, 1.0);
				attenuation *= t * t;
			}
		}
		total += light.radiance.rgb * (attenuation * (dot(n, l) * 0.5 + 0.5));
	}
	return total;
}

@vertex
fn vs_fx(@builtin(vertex_index) index: u32, in: InstanceInput) -> FxVertexOutput {
	var corners = array<vec2<f32>, 6>(
		vec2<f32>(-0.5, -0.5), vec2<f32>(0.5, -0.5), vec2<f32>(-0.5, 0.5),
		vec2<f32>(-0.5, 0.5), vec2<f32>(0.5, -0.5), vec2<f32>(0.5, 0.5));
	let corner = corners[index];
	let rotated = particleRotate(vec3<f32>(corner.x * in.positionSize.w, corner.y * in.edge, 0.0), in.params.x);
	let world = in.positionSize.xyz + frame.cameraRight.xyz * rotated.x + frame.cameraUp.xyz * rotated.y;
	var out: FxVertexOutput;
	out.clip_position = frame.viewProj * vec4<f32>(world, 1.0);
	out.uv = vec2<f32>(corner.x + 0.5, 0.5 - corner.y);
	out.color = in.color;
	out.softDot = in.params.y;
	out.effect = in.params.zw;
	out.lighting = vec3<f32>(1.0);
	if (in.params.w > 0.5) {
		// The billboard plane faces the camera.
		out.lighting = particleLighting(world, normalize(cross(frame.cameraRight.xyz, frame.cameraUp.xyz)));
	}
	return out;
}

@vertex
fn vs_mesh(in: InstanceInput, v: ParticleMeshVertex) -> VertexOutput {
	let world = in.positionSize.xyz + particleRotate(v.position, in.params.x) * in.positionSize.w;
	var out: VertexOutput;
	out.clip_position = frame.viewProj * vec4<f32>(world, 1.0);
	out.uv = v.uv;
	out.color = in.color;
	out.softDot = 0.0;
	return out;
}

@vertex
fn vs_mesh_fx(in: InstanceInput, v: ParticleMeshVertex) -> FxVertexOutput {
	let world = in.positionSize.xyz + particleRotate(v.position, in.params.x) * in.positionSize.w;
	var out: FxVertexOutput;
	out.clip_position = frame.viewProj * vec4<f32>(world, 1.0);
	out.uv = v.uv;
	out.color = in.color;
	out.softDot = 0.0;
	out.effect = in.params.zw;
	out.lighting = vec3<f32>(1.0);
	if (in.params.w > 0.5) {
		out.lighting = particleLighting(world, particleRotate(v.normal, in.params.x));
	}
	return out;
}

// Distance from the camera plane for a depth-buffer value.
fn viewDistance(depth: f32) -> f32 {
	let p = fx.depthParams;
	return (depth * p.w - p.y) / (depth * p.z - p.x);
}

fn fxLinearToSrgb(c: vec3<f32>) -> vec3<f32> {
	let x = max(c, vec3<f32>(0.0));
	let lo = x * 12.92;
	let hi = 1.055 * pow(x, vec3<f32>(1.0 / 2.4)) - vec3<f32>(0.055);
	return select(hi, lo, x <= vec3<f32>(0.0031308));
}

// Same as toneMap in the mesh shader.
fn fxToneMap(c: vec3<f32>) -> vec3<f32> {
	if (fx.params.z > 9.5) {
		let mode = fx.params.z - 10.0;
		let shown = fxToneMapDisplay(c, mode);
		if (mode > 0.5 && mode < 1.5) { return shown; }
		return max(shown, c / select(1.0, 7.2417, mode > 1.5));
	}
	return fxToneMapDisplay(c, fx.params.z);
}

fn fxToneMapDisplay(c: vec3<f32>, mode: f32) -> vec3<f32> {
	if (mode < 0.5) {
		return clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
	}
	if (mode < 1.5) {
		return c / (vec3<f32>(1.0) + c);
	}
	return clamp((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), vec3<f32>(0.0), vec3<f32>(1.0));
}

@fragment
fn fs_fx(in: FxVertexOutput) -> @location(0) vec4<f32> {
	var texel = textureSample(particleTexture, particleSampler, in.uv);
	if (in.softDot > 0.5) {
		let a = clamp(1.0 - length(in.uv - vec2<f32>(0.5)) * 2.0, 0.0, 1.0);
		texel = vec4<f32>(1.0, 1.0, 1.0, a * a * (3.0 - 2.0 * a));
	}
	let tinted = clamp(in.color.rgb * texel.rgb, vec3<f32>(0.0), vec3<f32>(1.0));
	var alpha = clamp(in.color.a * texel.a, 0.0, 1.0);
	if (in.effect.x > 0.0 && fx.params.w > 0.5) {
		let pixel = vec2<i32>(in.clip_position.xy);
		var depth = 1.0;
		if (fx.params.w > 1.5) {
			let size = vec2<i32>(textureDimensions(sceneDepthMs)) - vec2<i32>(1);
			depth = textureLoad(sceneDepthMs, clamp(pixel, vec2<i32>(0), size), 0);
		} else {
			let size = vec2<i32>(textureDimensions(sceneDepth)) - vec2<i32>(1);
			depth = textureLoad(sceneDepth, clamp(pixel, vec2<i32>(0), size), 0);
		}
		let gap = viewDistance(depth) - viewDistance(in.clip_position.z);
		let t = clamp(gap / in.effect.x, 0.0, 1.0);
		alpha *= t * t * (3.0 - 2.0 * t);
	}
	var rgb = tinted;
	if (in.effect.y > 0.5) {
		// Lit output follows lit meshes: exposure and tone mapping in linear space, then the target's encoding.
		rgb = fxToneMap(srgbToLinear(tinted) * in.lighting * fx.params.y);
		if (frame.params.x < 0.5) {
			rgb = fxLinearToSrgb(rgb);
		}
	} else if (frame.params.x > 0.5) {
		rgb = srgbToLinear(rgb);
	}
	return vec4<f32>(rgb, alpha);
}
)WGSL";
} // namespace Funke::BuiltInShaders

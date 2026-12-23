#pragma once
#include "Graphics/Shaders/Mesh.hpp"

#include <string>

namespace Funke::BuiltInShaders {
	// Part of the "mesh" WGSL (MeshWGSL) and the Mesh3D template, hence the fnk_ names. Layout: LightVolumeHeader in
	// Renderer3DUniforms.hpp, then four words of vec4<u32> per probe, written by Renderer3DLightProbeVolumes.cpp:
	// 0..5   light arriving around +x, -x, +y, -y, +z, -z of the box (RGB9E5, cosine-weighted mean radiance)
	// 6..12  27 bytes, one per neighbour (x + 1) + 3 (y + 1) + 9 (z + 1): distance to the first surface on the way to it
	//        in units of that way * 254 / 1.5; 255 = nothing there
	// 13, 14 six bytes of sky visibility around the same axes, then the state: 255 = usable
	inline constexpr const char* k_LightProbeVolumeWGSL = R"WGSL(
struct FnkLightVolume {
	toLocal: array<vec4<f32>, 3>,  // rows: camera-relative world -> box space (world units)
	grid:    vec4<f32>,            // xyz = probe counts, w = first probe
	box:     vec4<f32>,            // xyz = half size, w = blend distance
	params:  vec4<f32>,            // x = intensity
};
struct FnkLightVolumes {
	info:    vec4<f32>,  // x = volumes in this view, y = 1 while probes are captured
	volumes: array<FnkLightVolume, 4>,
	probes:  array<vec4<u32>, 4000>,
};
@group(0) @binding(13) var<uniform> fnk_lightVolumes: FnkLightVolumes;

// light and sky are weighted by weight, the share of the environment's light the volumes replace.
struct FnkVolumeLight { light: vec3<f32>, sky: f32, weight: f32 };


fn fnk_probeBlocker(near: vec4<u32>, far: vec4<u32>, index: u32) -> f32 {
	// Words 6 .. 12 of the probe: near.zw, then far, then tail.x in near.x.
	let word = index >> 2u;
	let pair = select(select(select(near.xy, far.zw, word < 6u), far.xy, word < 4u), near.zw, word < 2u);
	let stored = f32((select(pair.x, pair.y, (word & 1u) == 1u) >> ((index & 3u) * 8u)) & 255u);
	return select(254.0 / 1.5 / max(stored, 1.0), 0.0, stored > 254.5);
}

// 1 where the probe sees a point `rel` cells away from it. The three stored neighbours around that direction span a plane
// through the surfaces the probe sees there; a point beyond it lies behind the wall.
fn fnk_probeVisibility(near: vec4<u32>, far: vec4<u32>, rel: vec3<f32>) -> f32 {
	let a = abs(rel);
	// Shorter forms with nested select() or scalar steps come out wrong from FXC, although each part is right on its own.
	let s = select(vec3<i32>(1), vec3<i32>(-1), rel < vec3<f32>(0.0));
	let axisX = vec3<i32>(s.x, 0, 0);
	let axisY = vec3<i32>(0, s.y, 0);
	let axisZ = vec3<i32>(0, 0, s.z);
	var first = axisX;
	var second = axisY;
	if (a.y >= a.x && a.y >= a.z) { first = axisY; second = select(axisX, axisZ, a.z > a.x); }
	else if (a.z >= a.x && a.z >= a.y) { first = axisZ; second = select(axisX, axisY, a.y > a.x); }
	else { second = select(axisY, axisZ, a.z > a.y); }
	let high = max(a.x, max(a.y, a.z));
	let low = min(a.x, min(a.y, a.z));
	let middle = a.x + a.y + a.z - high - low;
	let reach = (high - middle) * fnk_probeBlocker(near, far, u32(13 + dot(first, vec3<i32>(1, 3, 9)))) + (middle - low) * fnk_probeBlocker(near, far, u32(13 + dot(first + second, vec3<i32>(1, 3, 9))))
		+ low * fnk_probeBlocker(near, far, u32(13 + dot(s, vec3<i32>(1, 3, 9))));
	return 1.0 - smoothstep(1.0, 1.3, reach);
}

// Light around the normal and sky visibility around the reflected direction, both in box space.
fn fnk_sampleLightVolume(volume: i32, local: vec3<f32>, normal: vec3<f32>, reflected: vec3<f32>) -> FnkVolumeLight {
	let grid = fnk_lightVolumes.volumes[volume].grid;
	let count = vec3<i32>(grid.xyz);
	let halfSize = fnk_lightVolumes.volumes[volume].box.xyz;
	let cell = 2.0 * halfSize / grid.xyz;
	let g = (local + halfSize) / cell - vec3<f32>(0.5);
	// Off the surface, so its own depth in the probes does not hide it.
	let biased = g + normal * 0.25;
	let base = clamp(vec3<i32>(floor(biased)), vec3<i32>(0), max(count - vec3<i32>(2), vec3<i32>(0)));
	let t = clamp(biased - vec3<f32>(base), vec3<f32>(0.0), vec3<f32>(1.0));
	let negative = normal < vec3<f32>(0.0);
	let skyShift = vec3<u32>(0u, 16u, 0u) + select(vec3<u32>(0u), vec3<u32>(8u), reflected < vec3<f32>(0.0));
	let normalSq = normal * normal;
	let reflectedSq = reflected * reflected / 255.0;
	var light = vec3<f32>(0.0);
	var sky = 0.0;
	var total = 0.0;
	var known = 0.0;
	for (var i = 0; i < 8; i++) {
		let offset = vec3<i32>(i & 1, (i >> 1u) & 1, (i >> 2u) & 1);
		let share = mix(vec3<f32>(1.0) - t, t, vec3<f32>(offset));
		let trilinear = share.x * share.y * share.z;
		if (trilinear < 1e-5) { continue; }
		let c = min(base + offset, count - vec3<i32>(1));
		let probe = u32(grid.w) + u32(c.x + count.x * (c.y + count.y * c.z));
		let tail = fnk_lightVolumes.probes[probe * 4u + 3u];
		if (((tail.z >> 16u) & 255u) != 255u) { continue; }
		known += trilinear;
		// Probes behind the surface see the light of its other side.
		let facing = dot(normalize((vec3<f32>(c) - g) * cell + vec3<f32>(1e-5)), normal) * 0.5 + 0.5;
		let second = fnk_lightVolumes.probes[probe * 4u + 1u];
		let weight = trilinear * ((facing * facing + 0.2) * fnk_probeVisibility(vec4<u32>(tail.x, 0u, second.zw), fnk_lightVolumes.probes[probe * 4u + 2u], biased - vec3<f32>(c)) + 1e-4);
		let xy = fnk_lightVolumes.probes[probe * 4u];
		let z = second.xy;
		// One axis per component.
		let e = select(vec3<u32>(xy.xz, z.x), vec3<u32>(xy.yw, z.y), negative);
		// 2^(exponent - 24), built from its bits.
		let scale = weight * normalSq * bitcast<vec3<f32>>(((e >> vec3<u32>(27u)) + vec3<u32>(103u)) << vec3<u32>(23u));
		light += vec3<f32>(dot(vec3<f32>(e & vec3<u32>(511u)), scale), dot(vec3<f32>((e >> vec3<u32>(9u)) & vec3<u32>(511u)), scale),
			dot(vec3<f32>((e >> vec3<u32>(18u)) & vec3<u32>(511u)), scale));
		sky += weight * dot(vec3<f32>((tail.yyz >> skyShift) & vec3<u32>(255u)), reflectedSq);
		total += weight;
	}
	// Until a probe is known its surroundings keep the environment's light, but other probes must not see that: it would
	// fill closed rooms and take many bounces to fade.
	if (total <= 0.0) { return FnkVolumeLight(vec3<f32>(0.0), 0.0, fnk_lightVolumes.info.y); }
	return FnkVolumeLight(light / total * fnk_lightVolumes.volumes[volume].params.x, sky / total, max(min(known * 4.0, 1.0), fnk_lightVolumes.info.y));
}

// What the light probe volumes around `position` (camera-relative world) know; later volumes cover earlier ones.
fn fnk_volumeLight(position: vec3<f32>, normal: vec3<f32>, reflected: vec3<f32>) -> FnkVolumeLight {
	var result = FnkVolumeLight(vec3<f32>(0.0), 0.0, 0.0);
	let count = i32(fnk_lightVolumes.info.x);
	for (var i = 0; i < count; i++) {
		let row0 = fnk_lightVolumes.volumes[i].toLocal[0];
		let row1 = fnk_lightVolumes.volumes[i].toLocal[1];
		let row2 = fnk_lightVolumes.volumes[i].toLocal[2];
		let box = fnk_lightVolumes.volumes[i].box;
		let local = vec3<f32>(dot(row0, vec4<f32>(position, 1.0)), dot(row1, vec4<f32>(position, 1.0)), dot(row2, vec4<f32>(position, 1.0)));
		// Full strength up to the walls, so a box around a room lights its floor and walls too; fades out beyond them.
		let outside = max(abs(local) - box.xyz, vec3<f32>(0.0));
		let fade = 1.0 - max(outside.x, max(outside.y, outside.z)) / box.w;
		if (fade <= 0.0) { continue; }
		let volume = fnk_sampleLightVolume(i, local, vec3<f32>(dot(row0.xyz, normal), dot(row1.xyz, normal), dot(row2.xyz, normal)),
			vec3<f32>(dot(row0.xyz, reflected), dot(row1.xyz, reflected), dot(row2.xyz, reflected)));
		let weight = volume.weight * fade;
		result = FnkVolumeLight(mix(result.light, volume.light, weight), mix(result.sky, volume.sky, weight), mix(result.weight, 1.0, weight));
	}
	return result;
}

// Specular light of the environment where part of the sky is hidden: that part shows the volumes' light instead.
fn fnk_volumeSpecular(specular: vec3<f32>, flatAmbient: vec3<f32>, volume: FnkVolumeLight) -> vec3<f32> {
	let own = flatAmbient * volume.weight + (specular - flatAmbient) * volume.sky + volume.light * (1.0 - volume.sky / max(volume.weight, 1e-4));
	return specular * (1.0 - volume.weight) + own;
}

// Screen-space bounced light only adds what the volumes, which hold that light already, do not reach.
fn fnk_volumeBounce(bounce: vec3<f32>, volume: FnkVolumeLight) -> vec3<f32> {
	return mix(bounce, max(bounce - volume.light, vec3<f32>(0.0)), volume.weight);
}
)WGSL";

	// The whole "mesh" module.
	inline const std::string& MeshWGSL() {
		static const std::string s_Source = std::string(k_MeshWGSL) + k_LightProbeVolumeWGSL;
		return s_Source;
	}
}

#pragma once

namespace Funke::BuiltInShaders {
	// Image-based lighting filters (Renderer3DEnvironment.cpp). Cube faces are in WebGPU order +X, -X, +Y, -Y, +Z, -Z;
	// texel row 0 is the top of a face. Everything is linear radiance in RGBA16Float.
	inline constexpr const char* k_EnvironmentCommonWGSL = R"WGSL(
const PI: f32 = 3.14159265;

struct Filter {
	params: vec4<f32>,  // x = roughness (specular) or sample count (irradiance), y = source face size, z = samples, w = output face size
};

// Direction through texel `id` of a face `size` texels wide (the cube sampling rules run backwards).
fn faceDirection(face: u32, id: vec2<u32>, size: u32) -> vec3<f32> {
	let st = (vec2<f32>(id) + vec2<f32>(0.5)) / f32(size) * 2.0 - vec2<f32>(1.0);
	let sc = st.x;
	let tc = st.y;
	switch (face) {
		case 0u: { return normalize(vec3<f32>(1.0, -tc, -sc)); }
		case 1u: { return normalize(vec3<f32>(-1.0, -tc, sc)); }
		case 2u: { return normalize(vec3<f32>(sc, 1.0, tc)); }
		case 3u: { return normalize(vec3<f32>(sc, -1.0, -tc)); }
		case 4u: { return normalize(vec3<f32>(sc, -tc, 1.0)); }
		default: { return normalize(vec3<f32>(-sc, -tc, -1.0)); }
	}
}

fn hammersley(i: u32, count: u32) -> vec2<f32> {
	return vec2<f32>((f32(i) + 0.5) / f32(count), f32(reverseBits(i)) * 2.3283064365386963e-10);
}

fn tangentToWorld(v: vec3<f32>, n: vec3<f32>) -> vec3<f32> {
	let up = select(vec3<f32>(1.0, 0.0, 0.0), vec3<f32>(0.0, 0.0, 1.0), abs(n.z) < 0.999);
	let t = normalize(cross(up, n));
	let b = cross(n, t);
	return t * v.x + b * v.y + n * v.z;
}

// Same panorama mapping as the Skybox prelude's directionToPanoramaUv.
fn directionToPanoramaUv(d: vec3<f32>) -> vec2<f32> {
	return vec2<f32>(0.5 + atan2(d.x, -d.z) / (2.0 * PI), acos(clamp(d.y, -1.0, 1.0)) / PI);
}

)WGSL";

	// Separate modules: every kernel declares its own group 0.
	inline constexpr const char* k_EnvironmentPanoramaWGSL = R"WGSL(
// Equirectangular panorama -> face mip 0, 4 x 4 supersampled.
@group(0) @binding(0) var panorama: texture_2d<f32>;
@group(0) @binding(1) var panoramaSampler: sampler;
@group(0) @binding(2) var panoramaOutput: texture_storage_2d_array<rgba16float, write>;

@compute @workgroup_size(8, 8, 1)
fn cs_panorama(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = textureDimensions(panoramaOutput).x;
	if (id.x >= size || id.y >= size) { return; }
	var sum = vec3<f32>(0.0);
	for (var y = 0u; y < 4u; y++) {
		for (var x = 0u; x < 4u; x++) {
			let sub = vec2<f32>(id.xy) * 4.0 + vec2<f32>(f32(x), f32(y)) + vec2<f32>(0.5);
			let st = sub / f32(size * 4u) * 2.0 - vec2<f32>(1.0);
			var d: vec3<f32>;
			switch (id.z) {
				case 0u: { d = vec3<f32>(1.0, -st.y, -st.x); }
				case 1u: { d = vec3<f32>(-1.0, -st.y, st.x); }
				case 2u: { d = vec3<f32>(st.x, 1.0, st.y); }
				case 3u: { d = vec3<f32>(st.x, -1.0, -st.y); }
				case 4u: { d = vec3<f32>(st.x, -st.y, 1.0); }
				default: { d = vec3<f32>(-st.x, -st.y, -1.0); }
			}
			sum += textureSampleLevel(panorama, panoramaSampler, directionToPanoramaUv(normalize(d)), 0.0).rgb;
		}
	}
	textureStore(panoramaOutput, id.xy, id.z, vec4<f32>(sum / 16.0, 1.0));
}

)WGSL";

	inline constexpr const char* k_EnvironmentDownsampleWGSL = R"WGSL(
// 2 x 2 box downsample of one mip into the next.
@group(0) @binding(0) var downsampleSource: texture_2d_array<f32>;
@group(0) @binding(1) var downsampleOutput: texture_storage_2d_array<rgba16float, write>;

@compute @workgroup_size(8, 8, 1)
fn cs_downsample(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = textureDimensions(downsampleOutput).x;
	if (id.x >= size || id.y >= size) { return; }
	let p = vec2<i32>(id.xy) * 2;
	let face = i32(id.z);
	let sum = textureLoad(downsampleSource, p, face, 0) + textureLoad(downsampleSource, p + vec2<i32>(1, 0), face, 0)
		+ textureLoad(downsampleSource, p + vec2<i32>(0, 1), face, 0) + textureLoad(downsampleSource, p + vec2<i32>(1, 1), face, 0);
	textureStore(downsampleOutput, id.xy, id.z, vec4<f32>(sum.rgb * 0.25, 1.0));
}

)WGSL";

	// GGX prefilter (cs_specular) and cosine irradiance (cs_irradiance) from the source cube with all its mips.
	inline constexpr const char* k_EnvironmentConvolveWGSL = R"WGSL(
// Filtered importance sampling (Krivanek and Colbert 2008): each sample reads the mip whose texel matches its solid
// angle, so a few dozen samples give a smooth result.
@group(0) @binding(0) var filterSource: texture_cube<f32>;
@group(0) @binding(1) var filterSampler: sampler;
@group(0) @binding(2) var filterOutput: texture_storage_2d_array<rgba16float, write>;
@group(0) @binding(3) var<uniform> filterParams: Filter;

fn sourceLod(pdf: f32, count: f32) -> f32 {
	let sourceSize = filterParams.params.y;
	let texelSolidAngle = 4.0 * PI / (6.0 * sourceSize * sourceSize);
	let sampleSolidAngle = 1.0 / (count * pdf + 1e-6);
	return max(0.5 * log2(sampleSolidAngle / texelSolidAngle) + 1.0, 0.0);
}

// Split-sum prefilter with N = V = R (Karis 2013), weighted by N.L.
@compute @workgroup_size(8, 8, 1)
fn cs_specular(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = u32(filterParams.params.w);
	if (id.x >= size || id.y >= size) { return; }
	let n = faceDirection(id.z, id.xy, size);
	let roughness = filterParams.params.x;
	let a = roughness * roughness;
	let a2 = a * a;
	let count = u32(filterParams.params.z);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var i = 0u; i < count; i++) {
		let xi = hammersley(i, count);
		let phi = 2.0 * PI * xi.x;
		let cosTheta = sqrt((1.0 - xi.y) / (1.0 + (a2 - 1.0) * xi.y));
		let sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
		let h = tangentToWorld(vec3<f32>(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta), n);
		let NoH = cosTheta;
		let l = 2.0 * NoH * h - n;
		let NoL = dot(n, l);
		if (NoL > 0.0) {
			let f = (NoH * a2 - NoH) * NoH + 1.0;
			let pdf = a2 / (PI * f * f) * 0.25;
			sum += textureSampleLevel(filterSource, filterSampler, l, sourceLod(pdf, f32(count))).rgb * NoL;
			weight += NoL;
		}
	}
	textureStore(filterOutput, id.xy, id.z, vec4<f32>(sum / max(weight, 1e-4), 1.0));
}

// Cosine-weighted mean radiance over the hemisphere around N: irradiance / PI, so diffuse = albedo * this.
@compute @workgroup_size(8, 8, 1)
fn cs_irradiance(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = u32(filterParams.params.w);
	if (id.x >= size || id.y >= size) { return; }
	let n = faceDirection(id.z, id.xy, size);
	let count = u32(filterParams.params.z);
	var sum = vec3<f32>(0.0);
	for (var i = 0u; i < count; i++) {
		let xi = hammersley(i, count);
		let phi = 2.0 * PI * xi.x;
		let cosTheta = sqrt(1.0 - xi.y);
		let sinTheta = sqrt(xi.y);
		let l = tangentToWorld(vec3<f32>(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta), n);
		sum += textureSampleLevel(filterSource, filterSampler, l, sourceLod(max(cosTheta, 1e-3) / PI, f32(count))).rgb;
	}
	textureStore(filterOutput, id.xy, id.z, vec4<f32>(sum / f32(count), 1.0));
}
)WGSL";
} // namespace Funke::BuiltInShaders

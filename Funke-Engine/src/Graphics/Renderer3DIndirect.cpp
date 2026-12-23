#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Profiling/Profiler.hpp"

// Screen-space indirect diffuse light (GraphicsSettings::IndirectDiffuse): one bounce of light from lit surfaces on screen.
// Only while the setting is on, the half-resolution depth/normal prepass of ambient occlusion runs; from every prepass
// pixel a few cosine-distributed rays march over that depth. Where a ray meets a surface facing it, the surface's lit colour
// comes from the history: the previous frame's opaque result, reprojected with that frame's camera, at half resolution and
// with tone mapping, fog and exposure undone. Misses add nothing, so the ambient/environment light the shading already has
// is the fallback for what lies off screen. A fixed 4x4 pattern of ray directions, its 4x4 bilateral blur and a wider
// depth- and normal-aware blur keep still images still; the mesh shaders upsample the result depth-aware and add
// albedo * it to their ambient diffuse light.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		constexpr wgpu::TextureFormat k_IndirectFormat = wgpu::TextureFormat::RGBA16Float;

		struct IndirectUniforms {
			glm::mat4 WorldToView;            // camera-relative world -> AO space (x right, y up, z forward), rotation only
			glm::mat4 ViewToRelative;         // AO space -> camera-relative world position
			glm::mat4 HistoryViewProjection;  // camera-relative world (this frame) -> clip of the history's view
			glm::vec4 Projection;             // xy = 1 / P00, 1 / P11; zw = the projection's x/y offset terms
			glm::vec4 Size;                   // xy = prepass size, zw = 1 / size
			glm::vec4 Params;                 // x = radius, y = intensity, z = 1 orthographic, w = 1 history valid
			glm::vec4 Counts;                 // x = rays, y = steps per ray, z = thickness per unit of view depth, w = wide blur stride
			glm::vec4 HistoryCamera;          // xyz = the history's camera, camera-relative world of this frame
			glm::vec4 HistoryForward;         // xyz = its forward
			glm::vec4 Capture;                // xy = viewport origin in target pixels, zw = viewport size
			glm::vec4 Output;                 // x = tone mapping, y = 1 when the target holds sRGB-encoded values, z = exposure,
			                                  // w = wide blur taps per side
			glm::vec4 FogColor;               // linear, w = 1 when fog is on
			glm::vec4 FogParams;              // x = start, y = end
		};
		static_assert(sizeof(IndirectUniforms) == 352);

		constexpr const char* k_IndirectWGSL = R"WGSL(
const GI_PI: f32 = 3.14159265;

struct Indirect {
	worldToView: mat4x4<f32>,
	viewToRelative: mat4x4<f32>,
	historyViewProj: mat4x4<f32>,
	projection: vec4<f32>,
	size: vec4<f32>,
	params: vec4<f32>,
	counts: vec4<f32>,
	historyCamera: vec4<f32>,
	historyForward: vec4<f32>,
	capture: vec4<f32>,
	output: vec4<f32>,
	fogColor: vec4<f32>,
	fogParams: vec4<f32>,
};
@group(0) @binding(0) var<uniform> gi: Indirect;
// AO prepass: linear view depth (0 = nothing drawn) and world normal.
@group(0) @binding(1) var giDepth: texture_2d<f32>;
@group(0) @binding(2) var giNormal: texture_2d<f32>;
// fs_trace: the history; fs_blur: the traced result; fs_blur_wide: fs_blur's result; fs_capture: the drawn scene colour.
@group(0) @binding(3) var giSource: texture_2d<f32>;

@vertex
fn vs_fullscreen(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}

// Same reconstruction as the AO trace: prepass pixel (texel centres at .5) and view depth -> AO space.
fn giViewPosition(pixel: vec2<f32>, depth: f32) -> vec3<f32> {
	let uv = pixel * gi.size.zw;
	let ndc = vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	if (gi.params.z > 0.5) {
		return vec3<f32>((ndc - gi.projection.zw) * gi.projection.xy, depth);
	}
	return vec3<f32>((ndc + gi.projection.zw) * gi.projection.xy * depth, depth);
}

// Prepass pixel of an AO-space point; z = 0 behind the camera.
fn giProject(p: vec3<f32>) -> vec3<f32> {
	var ndc: vec2<f32>;
	if (gi.params.z > 0.5) {
		ndc = p.xy / gi.projection.xy + gi.projection.zw;
	}
	else {
		if (p.z <= 1e-3) { return vec3<f32>(0.0); }
		ndc = p.xy / (gi.projection.xy * p.z) - gi.projection.zw;
	}
	return vec3<f32>((ndc.x * 0.5 + 0.5) * gi.size.x, (0.5 - ndc.y * 0.5) * gi.size.y, 1.0);
}

fn giNormalAt(texel: vec2<i32>) -> vec3<f32> {
	return normalize((gi.worldToView * vec4<f32>(textureLoad(giNormal, texel, 0).xyz * 2.0 - vec3<f32>(1.0), 0.0)).xyz);
}

// Two decorrelated 4x4 ordered patterns, as in the AO trace; the blur spans exactly one tile.
fn giNoise(pixel: vec2<i32>) -> vec2<f32> {
	var bayer = array<f32, 16>(0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
	let c = vec2<u32>(pixel) & vec2<u32>(3u);
	let a = bayer[c.y * 4u + c.x];
	let b = bayer[((c.x + 2u) & 3u) * 4u + ((c.y + 1u) & 3u)];
	return (vec2<f32>(a, b) + vec2<f32>(0.5)) / 16.0;
}

// Linear radiance the history saw at an AO-space point; 0 where the history's view did not see that point.
fn giHistory(p: vec3<f32>) -> vec3<f32> {
	let relative = (gi.viewToRelative * vec4<f32>(p, 1.0)).xyz;
	let clip = gi.historyViewProj * vec4<f32>(relative, 1.0);
	if (clip.w <= 1e-4) { return vec3<f32>(0.0); }
	let ndc = clip.xy / clip.w;
	let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
	if (any(uv < vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) { return vec3<f32>(0.0); }
	let expected = dot(relative - gi.historyCamera.xyz, gi.historyForward.xyz);
	// Bilinear over the texels that hold this surface (their depth matches), so edges neither bleed nor flicker.
	let coord = uv * gi.size.xy - vec2<f32>(0.5);
	let base = vec2<i32>(floor(coord));
	let f = coord - floor(coord);
	let last = vec2<i32>(gi.size.xy) - vec2<i32>(1);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var i = 0; i < 4; i++) {
		let offset = vec2<i32>(i & 1, i >> 1u);
		let texel = textureLoad(giSource, clamp(base + offset, vec2<i32>(0), last), 0);
		let bilinear = select(1.0 - f.x, f.x, offset.x == 1) * select(1.0 - f.y, f.y, offset.y == 1);
		let w = select(0.0, bilinear, texel.a > 0.0 && abs(texel.a - expected) <= 0.1 * expected + 0.05);
		sum += texel.rgb * w;
		weight += w;
	}
	if (weight < 1e-3) { return vec3<f32>(0.0); }
	return sum / weight;
}

// Radiance arriving along one ray from the first surface it meets on screen, 0 when it meets none.
fn giTrace(center: vec3<f32>, n: vec3<f32>, bias: f32, direction: vec3<f32>, jitter: f32) -> vec3<f32> {
	let origin = center + n * bias;
	let steps = max(u32(gi.counts.y), 1u);
	var previous = 0.0;
	// The way across the screen, before the division by depth.
	let toPixel = vec2<f32>(0.5, -0.5) * gi.size.xy;
	let flat = gi.params.z > 0.5;
	let scale = toPixel / gi.projection.xy;
	let screenOrigin = origin.xy * scale;
	let screenStep = direction.xy * scale;
	let middle = 0.5 * gi.size.xy + toPixel * select(-gi.projection.zw, gi.projection.zw, flat);
	for (var i = 1u; i <= steps; i++) {
		// Quadratic spacing: fine steps near the surface, where the nearby walls of creases and pits are.
		let f = (f32(i) - jitter) / f32(steps);
		let t = gi.params.x * f * f;
		let p = origin + direction * t;
		if (!flat && p.z <= 1e-3) { break; }
		let projected = (screenOrigin + screenStep * t) * select(1.0 / p.z, 1.0, flat) + middle;
		if (any(projected.xy < vec2<f32>(0.0)) || any(projected.xy >= gi.size.xy)) { break; }
		let texel = vec2<i32>(projected.xy);
		let sceneDepth = textureLoad(giDepth, texel, 0).r;
		let behind = p.z - sceneDepth;
		let thickness = max(gi.counts.z * p.z, (t - previous) * 1.5);
		if (sceneDepth > 0.0 && behind > 0.0 && behind < thickness) {
			let hit = giViewPosition(vec2<f32>(texel) + vec2<f32>(0.5), sceneDepth);
			// The shading point's own plane (a texel of the same floor) and back faces bounce nothing towards it.
			if (dot(hit - center, n) > bias * 0.5 && dot(giNormalAt(texel), origin - hit) > 0.0) {
				let local = projected.xy * gi.size.zw;
				let edge = min(min(local.x, 1.0 - local.x), min(local.y, 1.0 - local.y));
				let fade = smoothstep(0.0, 0.05, edge) * (1.0 - smoothstep(0.6, 1.0, f * f));
				return giHistory(hit) * fade;
			}
		}
		previous = t;
	}
	return vec3<f32>(0.0);
}

@fragment
fn fs_trace(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let depth = textureLoad(giDepth, pixel, 0).r;
	if (depth <= 0.0) { return vec4<f32>(0.0); }
	if (gi.params.w < 0.5) { return vec4<f32>(0.0, 0.0, 0.0, depth); }
	let center = giViewPosition(position.xy, depth);
	let n = giNormalAt(pixel);
	// Orthonormal basis around n (Duff et al. 2017).
	let s = select(-1.0, 1.0, n.z >= 0.0);
	let a = -1.0 / (s + n.z);
	let b = n.x * n.y * a;
	let tangent = vec3<f32>(1.0 + s * n.x * n.x * a, s * b, -s * n.x);
	let bitangent = vec3<f32>(b, s + n.y * n.y * a, -n.y);
	let noise = giNoise(pixel);
	let rays = max(u32(gi.counts.x), 1u);
	let bias = 0.02 + 0.004 * depth;
	var sum = vec3<f32>(0.0);
	for (var k = 0u; k < rays; k++) {
		// Cosine-distributed, so the mean radiance of the rays is the bounced irradiance / PI.
		let u = (f32(k) + noise.x) / f32(rays);
		let phi = 2.0 * GI_PI * fract(noise.y + f32(k) * 0.618034);
		let r = sqrt(u);
		let direction = normalize(tangent * (r * cos(phi)) + bitangent * (r * sin(phi)) + n * sqrt(max(1.0 - u, 0.0)));
		sum += giTrace(center, n, bias, direction, fract(noise.x * 4.0 + noise.y + f32(k) * 0.5));
	}
	return vec4<f32>(sum * (gi.params.y / f32(rays)), depth);
}

// 4x4 depth-aware box over texels -2..+1, as the AO blur: covers one noise tile; the mesh shaders' upsampling accounts
// for its centre lying half a texel up-left.
@fragment
fn fs_blur(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let size = vec2<i32>(textureDimensions(giSource));
	let center = textureLoad(giSource, pixel, 0);
	if (center.a <= 0.0) { return vec4<f32>(0.0); }
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var y = -2; y <= 1; y++) {
		for (var x = -2; x <= 1; x++) {
			let tap = textureLoad(giSource, clamp(pixel + vec2<i32>(x, y), vec2<i32>(0), size - vec2<i32>(1)), 0);
			let w = select(0.0, max(0.0, 1.0 - abs(tap.a - center.a) / (center.a * 0.1)), tap.a > 0.0);
			sum += tap.rgb * w;
			weight += w;
		}
	}
	return vec4<f32>(sum / max(weight, 1e-4), center.a);
}

// Wider bilateral pass over a (2 taps + 1)^2 grid of stride texels: the bounce is low-frequency, its noise is not. Taps of
// other surfaces (depth) or facing elsewhere (normal) are left out, so light does not cross object edges.
@fragment
fn fs_blur_wide(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let size = vec2<i32>(textureDimensions(giSource));
	let center = textureLoad(giSource, pixel, 0);
	if (center.a <= 0.0) { return vec4<f32>(0.0); }
	let n = textureLoad(giNormal, pixel, 0).xyz * 2.0 - vec3<f32>(1.0);
	let taps = i32(gi.output.w);
	let stride = i32(gi.counts.w);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var y = -taps; y <= taps; y++) {
		for (var x = -taps; x <= taps; x++) {
			let p = clamp(pixel + vec2<i32>(x, y) * stride, vec2<i32>(0), size - vec2<i32>(1));
			let tap = textureLoad(giSource, p, 0);
			let facing = max(dot(textureLoad(giNormal, p, 0).xyz * 2.0 - vec3<f32>(1.0), n), 0.0);
			let w = select(0.0, max(0.0, 1.0 - abs(tap.a - center.a) / (center.a * 0.05)), tap.a > 0.0) * pow(facing, 8.0);
			sum += tap.rgb * w;
			weight += w;
		}
	}
	return vec4<f32>(sum / max(weight, 1e-4), center.a);
}

fn giSrgbToLinear(c: vec3<f32>) -> vec3<f32> {
	let lo = c / 12.92;
	let hi = pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
	return select(hi, lo, c <= vec3<f32>(0.04045));
}

// Inverse of the mesh shader's toneMap on [0, 1).
fn giInverseToneMap(c: vec3<f32>) -> vec3<f32> {
	if (gi.output.x > 9.5) {
		let mode = gi.output.x - 10.0;
		if (mode > 0.5 && mode < 1.5) { return giInverseToneMapDisplay(clamp(c, vec3<f32>(0.0), vec3<f32>(0.9985)), mode); }
		// Above display white the target holds multiples of it.
		return select(giInverseToneMapDisplay(clamp(c, vec3<f32>(0.0), vec3<f32>(1.0)), mode), c * select(1.0, 7.2417, mode > 1.5), c > vec3<f32>(1.0));
	}
	return giInverseToneMapDisplay(clamp(c, vec3<f32>(0.0), vec3<f32>(0.995)), gi.output.x);
}

fn giInverseToneMapDisplay(y: vec3<f32>, mode: f32) -> vec3<f32> {
	if (mode < 0.5) { return y; }
	if (mode < 1.5) { return y / (vec3<f32>(1.0) - y); }
	let a = vec3<f32>(2.51) - 2.43 * y;
	let b = vec3<f32>(0.03) - 0.59 * y;
	let c4 = -0.14 * y;
	return (-b + sqrt(max(b * b - 4.0 * a * c4, vec3<f32>(0.0)))) / (2.0 * a);
}

// The next frame's history: the drawn opaque colour over each prepass texel as linear radiance before exposure, with
// the prepass view depth that validates reprojected lookups.
@fragment
fn fs_capture(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let depth = textureLoad(giDepth, pixel, 0).r;
	if (depth <= 0.0) { return vec4<f32>(0.0); }
	let first = vec2<i32>(gi.capture.xy);
	let last = min(vec2<i32>(gi.capture.xy + gi.capture.zw) - vec2<i32>(1), vec2<i32>(textureDimensions(giSource)) - vec2<i32>(1));
	var shown = vec3<f32>(0.0);
	for (var i = 0; i < 4; i++) {
		let p = clamp(first + pixel * 2 + vec2<i32>(i & 1, i >> 1u), first, last);
		var c = textureLoad(giSource, p, 0).rgb;
		if (gi.output.y > 0.5) { c = giSrgbToLinear(c); }
		shown += c;
	}
	shown *= 0.25;
	if (gi.fogColor.w > 0.5) {
		let t = clamp((length(giViewPosition(position.xy, depth)) - gi.fogParams.x) / max(gi.fogParams.y - gi.fogParams.x, 1e-3), 0.0, 1.0);
		let fog = t * t * (3.0 - 2.0 * t);
		if (fog > 0.98) { return vec4<f32>(0.0, 0.0, 0.0, depth); }
		shown = (shown - gi.fogColor.rgb * fog) / (1.0 - fog);
	}
	return vec4<f32>(max(giInverseToneMap(shown) / max(gi.output.z, 1e-4), vec3<f32>(0.0)), depth);
}
)WGSL";

		wgpu::BindGroupLayoutEntry IndirectTextureEntry(uint32_t binding) {
			wgpu::BindGroupLayoutEntry entry{};
			entry.binding = binding;
			entry.visibility = wgpu::ShaderStage::Fragment;
			entry.texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
			entry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
			return entry;
		}

		wgpu::Texture CreateIndirectTarget(wgpu::Device device, uint32_t width, uint32_t height, const char* label, wgpu::TextureView& view) {
			wgpu::TextureDescriptor desc{};
			desc.size = { width, height, 1 };
			desc.format = k_IndirectFormat;
			desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
			desc.label = label;
			wgpu::Texture texture = device.CreateTexture(&desc);
			view = texture ? texture.CreateView() : nullptr;
			return texture;
		}

		wgpu::BindGroup CreateIndirectGroup(wgpu::Device device, const wgpu::BindGroupLayout& layout, const wgpu::Buffer& uniforms,
			const wgpu::TextureView& depth, const wgpu::TextureView& normal, const wgpu::TextureView& source, const char* label) {
			wgpu::BindGroupEntry entries[4] = {};
			entries[0].binding = 0;
			entries[0].buffer = uniforms;
			entries[0].size = sizeof(IndirectUniforms);
			entries[1].binding = 1;
			entries[1].textureView = depth;
			entries[2].binding = 2;
			entries[2].textureView = normal;
			entries[3].binding = 3;
			entries[3].textureView = source;
			wgpu::BindGroupDescriptor desc{};
			desc.label = label;
			desc.layout = layout;
			desc.entryCount = 4;
			desc.entries = entries;
			return device.CreateBindGroup(&desc);
		}

		void IndirectPass(wgpu::CommandEncoder& encoder, const wgpu::TextureView& output, const char* label,
			const wgpu::RenderPipeline& pipeline, const wgpu::BindGroup& group) {
			wgpu::RenderPassColorAttachment color{};
			color.view = output;
			color.loadOp = wgpu::LoadOp::Clear;
			color.clearValue = { 0.0, 0.0, 0.0, 0.0 };
			color.storeOp = wgpu::StoreOp::Store;
			color.depthSlice = wgpu::kDepthSliceUndefined;
			wgpu::RenderPassDescriptor desc{};
			desc.label = label;
			desc.colorAttachmentCount = 1;
			desc.colorAttachments = &color;
			GpuPassTrace passTrace(encoder, desc);
			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, group);
			pass.Draw(3);
			pass.End();
			passTrace.Resolve();
		}
	}

	bool Renderer3D::GpuState::InitializeIndirect(wgpu::Device device) {
		wgpu::ShaderSourceWGSL source{};
		source.code = k_IndirectWGSL;
		wgpu::ShaderModuleDescriptor moduleDesc{};
		moduleDesc.nextInChain = &source;
		moduleDesc.label = "renderer3d-indirect";
		IndirectModule = device.CreateShaderModule(&moduleDesc);
		if (!WebGPUBackend::ShaderModuleCompiled(IndirectModule)) {
			IndirectModule = nullptr;
			return false;
		}
		const wgpu::BindGroupLayoutEntry entries[4] = { UniformEntry(0, sizeof(IndirectUniforms), wgpu::ShaderStage::Fragment),
			IndirectTextureEntry(1), IndirectTextureEntry(2), IndirectTextureEntry(3) };
		IndirectLayout = CreateLayout(device, entries, 4, "renderer3d-indirect-bgl");
		if (!IndirectLayout) return false;
		IndirectPipelineLayout = CreatePipelineLayout(device, &IndirectLayout, 1, "renderer3d-indirect-layout");
		if (!IndirectPipelineLayout) return false;
		auto pipeline = [&](const char* entry, const char* label, wgpu::RenderPipeline& out) {
			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = k_IndirectFormat;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;
			wgpu::FragmentState fragment{};
			fragment.module = IndirectModule;
			fragment.entryPoint = entry;
			fragment.targetCount = 1;
			fragment.targets = &colorTarget;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = label;
			desc.layout = IndirectPipelineLayout;
			desc.vertex.module = IndirectModule;
			desc.vertex.entryPoint = "vs_fullscreen";
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFF;
			++g_PipelineCreations;
			ScreenEffectPipelines.Add(device, desc, out);
		};
		pipeline("fs_trace", "renderer3d-indirect-trace-pipeline", IndirectTracePipeline);
		pipeline("fs_blur", "renderer3d-indirect-blur-pipeline", IndirectBlurPipeline);
		pipeline("fs_blur_wide", "renderer3d-indirect-wide-blur-pipeline", IndirectWidePipeline);
		pipeline("fs_capture", "renderer3d-indirect-capture-pipeline", IndirectCapturePipeline);
		return true;
	}

	void Renderer3D::GpuState::ReleaseIndirectTargets() {
		for (IndirectTargets& set : IndirectSets) set = {};
		IndirectPending = nullptr;
		IndirectCapturePending = nullptr;
		IndirectPrepass = nullptr;
		IndirectView = IndirectDummyView;
	}

	void Renderer3D::GpuState::PrepareIndirect(wgpu::Device device, const IndirectRequest& request, FrameUniforms& frame) {
		IndirectPending = nullptr;
		IndirectCapturePending = nullptr;
		IndirectPrepass = nullptr;
		IndirectView = IndirectDummyView;
		frame.IndirectDiffuse = glm::vec4(0.0f);
		if (request.Quality == IndirectDiffuseQualityLevel::Off || !IndirectTracePipeline || !IndirectBlurPipeline
			|| !IndirectWidePipeline || !IndirectCapturePipeline || !AoPending) {
			return;
		}
		AmbientOcclusionTargets& prepass = *AoPending;
		IndirectTargets& set = IndirectSets[static_cast<size_t>(AoPending - AoTargets.data())];
		if (set.Width != prepass.Width || set.Height != prepass.Height || !set.ResultView) {
			set = {};
			set.History = CreateIndirectTarget(device, prepass.Width, prepass.Height, "renderer3d-indirect-history", set.HistoryView);
			set.Raw = CreateIndirectTarget(device, prepass.Width, prepass.Height, "renderer3d-indirect-raw", set.RawView);
			set.Blurred = CreateIndirectTarget(device, prepass.Width, prepass.Height, "renderer3d-indirect-blurred", set.BlurredView);
			set.Result = CreateIndirectTarget(device, prepass.Width, prepass.Height, "renderer3d-indirect-result", set.ResultView);
			set.Uniforms = CreateUniformBuffer(device, sizeof(IndirectUniforms), "renderer3d-indirect-ubo");
			if (!set.HistoryView || !set.RawView || !set.BlurredView || !set.ResultView || !set.Uniforms) {
				set = {};
				return;
			}
			set.Width = prepass.Width;
			set.Height = prepass.Height;
		}
		// AO recreates its targets when a view of another size takes the slot.
		if (set.BoundDepth != prepass.ViewDepthView.Get()) {
			set.TraceGroup = CreateIndirectGroup(device, IndirectLayout, set.Uniforms, prepass.ViewDepthView, prepass.NormalView,
				set.HistoryView, "renderer3d-indirect-trace-bg");
			set.BlurGroup = CreateIndirectGroup(device, IndirectLayout, set.Uniforms, prepass.ViewDepthView, prepass.NormalView,
				set.RawView, "renderer3d-indirect-blur-bg");
			set.WideGroup = CreateIndirectGroup(device, IndirectLayout, set.Uniforms, prepass.ViewDepthView, prepass.NormalView,
				set.BlurredView, "renderer3d-indirect-wide-blur-bg");
			set.CaptureGroup = nullptr;
			set.BoundCapture = nullptr;
			set.BoundDepth = set.TraceGroup && set.BlurGroup && set.WideGroup ? prepass.ViewDepthView.Get() : nullptr;
			if (!set.BoundDepth) return;
		}
		frame.IndirectDiffuse = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
		IndirectView = set.ResultView;
		IndirectPending = &set;
		IndirectCapturePending = &set;
		IndirectPrepass = &prepass;
		IndirectFrame = request;
	}

	uint32_t Renderer3D::GpuState::EncodeIndirect(wgpu::Device device, wgpu::CommandEncoder& encoder, const FrameUniforms& frame) {
		IndirectTargets* set = IndirectPending;
		IndirectPending = nullptr;
		if (!set || !IndirectPrepass) return 0;
		FUNKE_PROFILE_SCOPE("Renderer3D.IndirectDiffuse");
		const IndirectRequest& request = IndirectFrame;
		const glm::mat4& projection = AoRequest.Projection;
		const bool orthographic = projection[3][3] > 0.5f;
		const bool high = request.Quality == IndirectDiffuseQualityLevel::High;

		IndirectUniforms uniforms{};
		uniforms.WorldToView = glm::mat4(glm::mat3(AoRequest.RelativeView));
		// The view looks down -z; AO space has z forward.
		for (int column = 0; column < 3; ++column) uniforms.WorldToView[column][2] = -uniforms.WorldToView[column][2];
		uniforms.ViewToRelative = glm::translate(glm::mat4(1.0f), request.Camera) * glm::mat4(glm::transpose(glm::mat3(uniforms.WorldToView)));
		// The history's camera-relative space is offset by the change of render origin since.
		const glm::vec3 originShift = request.Origin - set->HistoryOrigin;
		uniforms.HistoryViewProjection = set->HistoryViewProjection * glm::translate(glm::mat4(1.0f), originShift);
		uniforms.Projection = glm::vec4(1.0f / projection[0][0], 1.0f / projection[1][1],
			orthographic ? projection[3][0] : projection[2][0], orthographic ? projection[3][1] : projection[2][1]);
		uniforms.Size = glm::vec4(static_cast<float>(set->Width), static_cast<float>(set->Height),
			1.0f / static_cast<float>(set->Width), 1.0f / static_cast<float>(set->Height));
		uniforms.Params = glm::vec4(request.Radius, request.Intensity, orthographic ? 1.0f : 0.0f, set->HistoryValid ? 1.0f : 0.0f);
		// Wide blur: 5 x 5 taps 3 texels apart (High), 3 x 3 taps 4 apart (Low).
		uniforms.Counts = high ? glm::vec4(4.0f, 12.0f, 0.05f, 3.0f) : glm::vec4(2.0f, 8.0f, 0.05f, 4.0f);
		uniforms.HistoryCamera = glm::vec4(set->HistoryCamera - originShift, 0.0f);
		uniforms.HistoryForward = glm::vec4(set->HistoryForward, 0.0f);
		uniforms.Capture = glm::vec4(frame.AmbientOcclusionViewport.x, frame.AmbientOcclusionViewport.y,
			1.0f / std::max(frame.AmbientOcclusionViewport.z, 1e-9f), 1.0f / std::max(frame.AmbientOcclusionViewport.w, 1e-9f));
		uniforms.Output = glm::vec4(frame.Params.y, frame.Params.z, frame.CameraPosition.w, high ? 2.0f : 1.0f);
		uniforms.FogColor = frame.FogColor;
		uniforms.FogParams = frame.FogParams;
		device.GetQueue().WriteBuffer(set->Uniforms, 0, &uniforms, sizeof(uniforms));

		IndirectPass(encoder, set->RawView, "renderer3d-indirect-trace", IndirectTracePipeline, set->TraceGroup);
		IndirectPass(encoder, set->BlurredView, "renderer3d-indirect-blur", IndirectBlurPipeline, set->BlurGroup);
		IndirectPass(encoder, set->ResultView, "renderer3d-indirect-wide-blur", IndirectWidePipeline, set->WideGroup);
		return 3;
	}

	bool Renderer3D::GpuState::CaptureIndirectHistory(wgpu::Device device, wgpu::CommandEncoder& encoder,
		const WebGPUBackend::CurrentTargetInfo& target) {
		IndirectTargets* set = IndirectCapturePending;
		AmbientOcclusionTargets* prepass = IndirectPrepass;
		IndirectCapturePending = nullptr;
		if (!set || !prepass || !set->Uniforms) return false;
		FUNKE_PROFILE_SCOPE("Renderer3D.IndirectDiffuseCapture");
		// A multisampled target is resolved first; the swap chain allows neither sampling nor a resolve.
		wgpu::TextureView source;
		if (target.SampleCount > 1) source = CaptureSceneColor(device, encoder, target);
		else if (!target.IsSwapChain) source = target.ColorView;
		if (!source) {
			set->HistoryValid = false;
			return false;
		}
		if (!set->CaptureGroup || set->BoundCapture != source.Get()) {
			set->CaptureGroup = CreateIndirectGroup(device, IndirectLayout, set->Uniforms, prepass->ViewDepthView, prepass->NormalView,
				source, "renderer3d-indirect-capture-bg");
			set->BoundCapture = set->CaptureGroup ? source.Get() : nullptr;
			if (!set->CaptureGroup) {
				set->HistoryValid = false;
				return false;
			}
		}
		IndirectPass(encoder, set->HistoryView, "renderer3d-indirect-capture", IndirectCapturePipeline, set->CaptureGroup);
		const glm::mat4& view = AoRequest.RelativeView;
		set->HistoryValid = true;
		set->HistoryViewProjection = IndirectFrame.ViewProjection;
		set->HistoryOrigin = IndirectFrame.Origin;
		set->HistoryCamera = IndirectFrame.Camera;
		set->HistoryForward = -glm::vec3(view[0][2], view[1][2], view[2][2]);
		return true;
	}
}

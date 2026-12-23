#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Profiling/Profiler.hpp"

// Screen-space ambient occlusion (GFX-058). Only while GraphicsSettings::AmbientOcclusion is on: the opaque draws of the
// view go once more into a half-resolution prepass that writes linear view depth and the view-space normal; ground-truth
// ambient occlusion (Jimenez et al. 2016, after XeGTAO) turns those into a visibility value, and a 4x4 depth-aware blur
// cancels the 4x4 sample pattern. The result (r = visibility, g = view depth) is group 0 binding 6 of the mesh shaders,
// which upsample it depth-aware and apply it to the ambient and sky terms only. Indirect diffuse light
// (Renderer3DIndirect.cpp) traces over the same prepass, which then runs even while AO itself is off.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		constexpr wgpu::TextureFormat k_AoDepthFormat = wgpu::TextureFormat::Depth24Plus;
		constexpr wgpu::TextureFormat k_AoViewDepthFormat = wgpu::TextureFormat::R32Float;
		constexpr wgpu::TextureFormat k_AoNormalFormat = wgpu::TextureFormat::RGBA8Unorm;
		constexpr wgpu::TextureFormat k_AoResultFormat = wgpu::TextureFormat::RG16Float;

		struct AoViewUniforms {
			glm::mat4 ViewProjection;
			glm::mat4 View;
		};
		static_assert(sizeof(AoViewUniforms) == 128);

		struct AoTraceUniforms {
			glm::mat4 WorldToView;  // camera-relative world -> AO space (x right, y up, z forward)
			glm::vec4 Projection;  // xy = 1 / P00, 1 / P11; zw = the projection's x/y offset terms
			glm::vec4 Size;        // xy = target size, zw = 1 / size
			glm::vec4 Params;      // x = radius, y = intensity, z = pixels per world unit at depth 1, w = 1 orthographic
			glm::vec4 Falloff;     // x = mul, y = add, z = largest radius in pixels
			glm::vec4 Counts;      // x = directions, y = steps per side
		};
		static_assert(sizeof(AoTraceUniforms) == 144);

		// Key layout of DrawItem::Key (Renderer3DMeshes.cpp): mesh slot << 40, bit 33 hidden, low 32 bits texture slot.
		size_t AoKeyMesh(uint64_t key) { return static_cast<size_t>(key >> 40); }
		bool AoKeyHidden(uint64_t key) { return (key & (uint64_t(1) << 33)) != 0; }
		uint32_t AoKeySlot(uint64_t key) { return static_cast<uint32_t>(key & 0xFFFFFFFFu); }

		constexpr const char* k_AmbientOcclusionWGSL = R"WGSL(
const AO_PI: f32 = 3.14159265;
const AO_HALF_PI: f32 = 1.57079633;

struct AoView {
	viewProj: mat4x4<f32>,
	view: mat4x4<f32>,  // camera-relative world -> view (looks down -z)
};
struct MaterialParameters { params: vec4<f32>, flags: vec4<f32>, };
@group(0) @binding(0) var<uniform> aoView: AoView;
@group(1) @binding(0) var baseTexture: texture_2d<f32>;
@group(1) @binding(1) var baseSampler: sampler;
@group(1) @binding(10) var<uniform> material: MaterialParameters;

struct PrepassInput {
	@location(0) position: vec3<f32>,
	@location(1) normal: vec3<f32>,
	@location(2) uv: vec2<f32>,
	@location(3) model0: vec4<f32>,
	@location(4) model1: vec4<f32>,
	@location(5) model2: vec4<f32>,
	@location(6) model3: vec4<f32>,
	@location(7) normal0: vec4<f32>,
	@location(8) normal1: vec4<f32>,
	@location(9) normal2: vec4<f32>,
	@location(10) color: vec4<f32>,
	@location(13) uvTransform: vec4<f32>,
};

struct PrepassVaryings {
	@builtin(position) position: vec4<f32>,
	@location(0) worldNormal: vec3<f32>,
	@location(1) viewDepth: f32,
	@location(2) uv: vec2<f32>,
	@location(3) @interpolate(flat) alpha: f32,
};

@vertex
fn vs_prepass(in: PrepassInput) -> PrepassVaryings {
	let model = mat4x4<f32>(in.model0, in.model1, in.model2, in.model3);
	let world = model * vec4<f32>(in.position, 1.0);
	let normalMatrix = mat3x3<f32>(in.normal0.xyz, in.normal1.xyz, in.normal2.xyz);
	var out: PrepassVaryings;
	out.position = aoView.viewProj * world;
	out.worldNormal = normalMatrix * in.normal;
	out.viewDepth = -(aoView.view * world).z;
	out.uv = in.uv * in.uvTransform.xy + in.uvTransform.zw;
	out.alpha = in.color.a;
	return out;
}

struct PrepassOutput {
	@location(0) depth: f32,
	@location(1) normal: vec4<f32>,
};

// Same output as fs_ao of the Mesh3D template: view depth and the world normal (camera-relative world space).
fn prepassOutput(in: PrepassVaryings, front: bool) -> PrepassOutput {
	var n = normalize(in.worldNormal);
	if (!front) { n = -n; }
	return PrepassOutput(in.viewDepth, vec4<f32>(n * 0.5 + vec3<f32>(0.5), 1.0));
}

@fragment
fn fs_prepass(in: PrepassVaryings, @builtin(front_facing) front: bool) -> PrepassOutput {
	return prepassOutput(in, front);
}

@fragment
fn fs_prepass_cutout(in: PrepassVaryings, @builtin(front_facing) front: bool) -> PrepassOutput {
	let coverage = clamp(in.alpha * textureSample(baseTexture, baseSampler, in.uv).a, 0.0, 1.0);
	if (coverage < material.params.x) { discard; }
	return prepassOutput(in, front);
}

// Light probe faces (Renderer3DLightProbeVolumes.cpp): back faces are the inside of a solid object, marked by a negative depth.
fn probeOutput(in: PrepassVaryings, front: bool) -> PrepassOutput {
	let out = prepassOutput(in, front);
	return PrepassOutput(select(-out.depth, out.depth, front), out.normal);
}

@fragment
fn fs_probe(in: PrepassVaryings, @builtin(front_facing) front: bool) -> PrepassOutput {
	return probeOutput(in, front);
}

@fragment
fn fs_probe_cutout(in: PrepassVaryings, @builtin(front_facing) front: bool) -> PrepassOutput {
	let coverage = clamp(in.alpha * textureSample(baseTexture, baseSampler, in.uv).a, 0.0, 1.0);
	if (coverage < material.params.x) { discard; }
	return probeOutput(in, front);
}

struct AoTrace {
	worldToView: mat4x4<f32>,
	projection: vec4<f32>,
	size: vec4<f32>,
	params: vec4<f32>,
	falloff: vec4<f32>,
	counts: vec4<f32>,
};
@group(0) @binding(0) var aoDepth: texture_2d<f32>;
@group(0) @binding(1) var aoNormal: texture_2d<f32>;
@group(0) @binding(2) var<uniform> trace: AoTrace;

@vertex
fn vs_fullscreen(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}

fn aoViewPosition(pixel: vec2<f32>, depth: f32) -> vec3<f32> {
	let uv = pixel * trace.size.zw;
	let ndc = vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	if (trace.params.w > 0.5) {
		return vec3<f32>((ndc - trace.projection.zw) * trace.projection.xy, depth);
	}
	return vec3<f32>((ndc + trace.projection.zw) * trace.projection.xy * depth, depth);
}

// Cosine of the angle above the view-perpendicular plane at which the sample is seen, faded to lowCos with distance.
fn aoHorizon(pixel: vec2<f32>, center: vec3<f32>, v: vec3<f32>, lowCos: f32) -> f32 {
	let texel = vec2<i32>(floor(pixel));
	let inside = all(pixel >= vec2<f32>(0.0)) && all(pixel < trace.size.xy);
	let depth = textureLoad(aoDepth, texel, 0).r;
	let delta = aoViewPosition(floor(pixel) + vec2<f32>(0.5), depth) - center;
	let lengthSq = dot(delta, delta);
	let inverseLength = inverseSqrt(max(lengthSq, 1e-12));
	let weight = clamp(lengthSq * inverseLength * trace.falloff.x + trace.falloff.y, 0.0, 1.0);
	return select(lowCos, mix(lowCos, dot(delta, v) * inverseLength, weight), inside && depth > 0.0 && lengthSq >= 1e-12);
}

// Two decorrelated 4x4 ordered patterns: direction rotation and step jitter. The blur spans exactly one tile.
fn aoNoise(pixel: vec2<i32>) -> vec2<f32> {
	var bayer = array<f32, 16>(0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
	let c = vec2<u32>(pixel) & vec2<u32>(3u);
	let a = bayer[c.y * 4u + c.x];
	let b = bayer[((c.x + 2u) & 3u) * 4u + ((c.y + 1u) & 3u)];
	return (vec2<f32>(a, b) + vec2<f32>(0.5)) / 16.0;
}

@fragment
fn fs_trace(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let depth = textureLoad(aoDepth, pixel, 0).r;
	if (depth <= 0.0) { return vec4<f32>(1.0, 0.0, 0.0, 0.0); }
	let center = aoViewPosition(position.xy, depth);
	let n = normalize((trace.worldToView * vec4<f32>(textureLoad(aoNormal, pixel, 0).xyz * 2.0 - vec3<f32>(1.0), 0.0)).xyz);
	var v = vec3<f32>(0.0, 0.0, -1.0);
	var radiusPixels = trace.params.z * trace.params.x;
	if (trace.params.w < 0.5) {
		v = normalize(-center);
		radiusPixels = radiusPixels / depth;
	}
	if (radiusPixels < 1.0) { return vec4<f32>(1.0, depth, 0.0, 0.0); }
	radiusPixels = min(radiusPixels, trace.falloff.z);
	let noise = aoNoise(pixel);
	let sliceStep = AO_PI / trace.counts.x;
	let slices = u32(trace.counts.x);
	let steps = u32(trace.counts.y);
	let inverseSteps = 1.0 / trace.counts.y;
	var visibility = 0.0;
	for (var slice = 0u; slice < slices; slice++) {
		let phi = (f32(slice) + noise.x) * sliceStep;
		let direction = vec3<f32>(cos(phi), sin(phi), 0.0);
		// Screen y grows downwards, view y upwards.
		let omega = vec2<f32>(direction.x, -direction.y);
		let orthoDirection = direction - dot(direction, v) * v;
		let axis = normalize(cross(orthoDirection, v));
		let projectedNormal = n - axis * dot(n, axis);
		let projectedLength = length(projectedNormal);
		let signNormal = select(-1.0, 1.0, dot(orthoDirection, projectedNormal) >= 0.0);
		let cosNormal = clamp(dot(projectedNormal, v) / max(projectedLength, 1e-4), 0.0, 1.0);
		let normalAngle = signNormal * acos(cosNormal);
		let sinNormal = signNormal * sqrt(max(1.0 - cosNormal * cosNormal, 0.0));
		let lowCos0 = -sinNormal;
		let lowCos1 = sinNormal;
		var horizonCos0 = lowCos0;
		var horizonCos1 = lowCos1;
		for (var step = 0u; step < steps; step++) {
			var s = (f32(step) + noise.y) * inverseSteps;
			s = s * s;
			let offset = omega * (1.0 + s * (radiusPixels - 1.0));
			horizonCos0 = max(horizonCos0, aoHorizon(position.xy + offset, center, v, lowCos0));
			horizonCos1 = max(horizonCos1, aoHorizon(position.xy - offset, center, v, lowCos1));
		}
		let h0 = normalAngle + clamp(-acos(clamp(horizonCos1, -1.0, 1.0)) - normalAngle, -AO_HALF_PI, AO_HALF_PI);
		let h1 = normalAngle + clamp(acos(clamp(horizonCos0, -1.0, 1.0)) - normalAngle, -AO_HALF_PI, AO_HALF_PI);
		let arc0 = (cosNormal + 2.0 * h0 * sinNormal - cos(2.0 * h0 - normalAngle)) / 4.0;
		let arc1 = (cosNormal + 2.0 * h1 * sinNormal - cos(2.0 * h1 - normalAngle)) / 4.0;
		visibility += projectedLength * (arc0 + arc1);
	}
	visibility = clamp(visibility / f32(max(slices, 1u)), 0.0, 1.0);
	return vec4<f32>(pow(visibility, trace.params.y), depth, 0.0, 0.0);
}

@group(0) @binding(0) var aoRaw: texture_2d<f32>;

// 4x4 depth-aware box over texels -2..+1: covers one noise tile, so the result has no sample pattern left. Its centre is
// half a texel up-left of the texel centre; the mesh shaders' upsampling accounts for that.
@fragment
fn fs_blur(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let size = vec2<i32>(textureDimensions(aoRaw));
	let center = textureLoad(aoRaw, pixel, 0);
	if (center.y <= 0.0) { return vec4<f32>(1.0, 0.0, 0.0, 0.0); }
	var sum = 0.0;
	var weight = 0.0;
	for (var y = -2; y <= 1; y++) {
		for (var x = -2; x <= 1; x++) {
			let tap = textureLoad(aoRaw, clamp(pixel + vec2<i32>(x, y), vec2<i32>(0), size - vec2<i32>(1)), 0);
			let w = select(0.0, max(0.0, 1.0 - abs(tap.y - center.y) / (center.y * 0.1)), tap.y > 0.0);
			sum += tap.x * w;
			weight += w;
		}
	}
	return vec4<f32>(sum / max(weight, 1e-4), center.y, 0.0, 0.0);
}
)WGSL";

		wgpu::BindGroupLayoutEntry AoTextureEntry(uint32_t binding) {
			wgpu::BindGroupLayoutEntry entry{};
			entry.binding = binding;
			entry.visibility = wgpu::ShaderStage::Fragment;
			entry.texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
			entry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
			return entry;
		}

		wgpu::Texture CreateTarget(wgpu::Device device, uint32_t width, uint32_t height, wgpu::TextureFormat format, const char* label,
			wgpu::TextureView& view) {
			wgpu::TextureDescriptor desc{};
			desc.size = { width, height, 1 };
			desc.format = format;
			desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
			desc.label = label;
			wgpu::Texture texture = device.CreateTexture(&desc);
			view = texture ? texture.CreateView() : nullptr;
			return texture;
		}

		void AddFullscreenPipeline(PipelineBatch& batch, wgpu::Device device, wgpu::ShaderModule module, wgpu::PipelineLayout layout,
			const char* fragmentEntry, const char* label, wgpu::RenderPipeline& out) {
			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = k_AoResultFormat;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;
			wgpu::FragmentState fragment{};
			fragment.module = module;
			fragment.entryPoint = fragmentEntry;
			fragment.targetCount = 1;
			fragment.targets = &colorTarget;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = label;
			desc.layout = layout;
			desc.vertex.module = module;
			desc.vertex.entryPoint = "vs_fullscreen";
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFF;
			++g_PipelineCreations;
			batch.Add(device, desc, out);
		}

		void FullscreenPass(wgpu::CommandEncoder& encoder, const wgpu::TextureView& output, const char* label,
			const wgpu::RenderPipeline& pipeline, const wgpu::BindGroup& group) {
			wgpu::RenderPassColorAttachment color{};
			color.view = output;
			color.loadOp = wgpu::LoadOp::Clear;
			color.clearValue = { 1.0, 0.0, 0.0, 0.0 };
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

	bool Renderer3D::GpuState::InitializeAmbientOcclusion(wgpu::Device device) {
		wgpu::ShaderSourceWGSL source{};
		source.code = k_AmbientOcclusionWGSL;
		wgpu::ShaderModuleDescriptor moduleDesc{};
		moduleDesc.nextInChain = &source;
		moduleDesc.label = "renderer3d-ambient-occlusion";
		AoModule = device.CreateShaderModule(&moduleDesc);
		if (!WebGPUBackend::ShaderModuleCompiled(AoModule)) {
			AoModule = nullptr;
			return false;
		}

		const wgpu::BindGroupLayoutEntry viewEntry = UniformEntry(0, sizeof(AoViewUniforms), wgpu::ShaderStage::Vertex);
		AoViewLayout = CreateLayout(device, &viewEntry, 1, "renderer3d-ao-view-bgl");
		const wgpu::BindGroupLayoutEntry traceEntries[3] = { AoTextureEntry(0), AoTextureEntry(1),
			UniformEntry(2, sizeof(AoTraceUniforms), wgpu::ShaderStage::Fragment) };
		AoTraceLayout = CreateLayout(device, traceEntries, 3, "renderer3d-ao-trace-bgl");
		const wgpu::BindGroupLayoutEntry blurEntry = AoTextureEntry(0);
		AoBlurLayout = CreateLayout(device, &blurEntry, 1, "renderer3d-ao-blur-bgl");
		if (!AoViewLayout || !AoTraceLayout || !AoBlurLayout || !MaterialLayout) return false;

		const wgpu::BindGroupLayout cutoutLayouts[2] = { AoViewLayout, MaterialLayout };
		AoSolidPipelineLayout = CreatePipelineLayout(device, &AoViewLayout, 1, "renderer3d-ao-prepass-layout");
		AoCutoutPipelineLayout = CreatePipelineLayout(device, cutoutLayouts, 2, "renderer3d-ao-prepass-cutout-layout");
		AoTracePipelineLayout = CreatePipelineLayout(device, &AoTraceLayout, 1, "renderer3d-ao-trace-layout");
		AoBlurPipelineLayout = CreatePipelineLayout(device, &AoBlurLayout, 1, "renderer3d-ao-blur-layout");
		AoViewBuffer = CreateUniformBuffer(device, sizeof(AoViewUniforms), "renderer3d-ao-view-ubo");
		AoTraceBuffer = CreateUniformBuffer(device, sizeof(AoTraceUniforms), "renderer3d-ao-trace-ubo");
		if (!AoSolidPipelineLayout || !AoCutoutPipelineLayout || !AoTracePipelineLayout || !AoBlurPipelineLayout
			|| !AoViewBuffer || !AoTraceBuffer) {
			return false;
		}
		AoViewGroup = CreateUniformBindGroup(device, AoViewLayout, AoViewBuffer, sizeof(AoViewUniforms), "renderer3d-ao-view-bg");
		AddFullscreenPipeline(ScreenEffectPipelines, device, AoModule, AoTracePipelineLayout, "fs_trace", "renderer3d-ao-trace-pipeline", AoTracePipeline);
		AddFullscreenPipeline(ScreenEffectPipelines, device, AoModule, AoBlurPipelineLayout, "fs_blur", "renderer3d-ao-blur-pipeline", AoBlurPipeline);
		return static_cast<bool>(AoViewGroup);
	}

	void Renderer3D::GpuState::ReleaseAmbientOcclusionTargets() {
		for (AmbientOcclusionTargets& targets : AoTargets) targets = {};
		AoPending = nullptr;
	}

	wgpu::TextureView Renderer3D::GpuState::PrepareAmbientOcclusion(wgpu::Device device, const AmbientOcclusionRequest& request,
		FrameUniforms& frame) {
		AoPending = nullptr;
		frame.AmbientOcclusion = glm::vec4(0.0f);
		frame.AmbientOcclusionViewport = glm::vec4(0.0f);
		const bool occlusion = request.Quality != AmbientOcclusionQualityLevel::Off;
		if (!occlusion && !request.Prepass) return AoDummyView;
		ScreenEffectPipelines.Finish();
		if (!AoTracePipeline || !AoBlurPipeline || !AoViewGroup) return AoDummyView;

		// Nothing to occlude with: skip the passes and keep the cost at zero.
		bool anyOpaque = false;
		for (size_t i = 0; i < request.OpaqueEnd && i < DrawItems.size() && !anyOpaque; ++i) {
			const DrawItem& item = DrawItems[i];
			if (AoKeyHidden(item.Key)) continue;
			if (item.Custom == 0) {
				anyOpaque = true;
				continue;
			}
			const CustomShaderProgram* program = FrameCustoms[item.Custom - 1].Program;
			anyOpaque = program && program->Description.DepthWrite && program->Description.Blend == ShaderBlend::Opaque;
		}
		if (!anyOpaque) return AoDummyView;

		uint32_t viewportX = 0, viewportY = 0, viewportWidth = request.TargetWidth, viewportHeight = request.TargetHeight;
		if (!WebGPUBackend::GetCachedViewport(viewportX, viewportY, viewportWidth, viewportHeight)) {
			viewportX = viewportY = 0;
			viewportWidth = request.TargetWidth;
			viewportHeight = request.TargetHeight;
		}
		if (viewportWidth == 0 || viewportHeight == 0) return AoDummyView;
		const uint32_t width = std::max(1u, (viewportWidth + 1) / 2);
		const uint32_t height = std::max(1u, (viewportHeight + 1) / 2);

		// Two sets, so the editor's Editor View and Game View each keep theirs.
		AmbientOcclusionTargets* targets = nullptr;
		for (AmbientOcclusionTargets& candidate : AoTargets) {
			if (candidate.ResultView && candidate.Width == width && candidate.Height == height) {
				targets = &candidate;
				break;
			}
		}
		if (!targets) {
			targets = &*std::min_element(AoTargets.begin(), AoTargets.end(),
				[](const AmbientOcclusionTargets& a, const AmbientOcclusionTargets& b) { return a.LastUse < b.LastUse; });
			*targets = {};
			targets->Depth = CreateTarget(device, width, height, k_AoDepthFormat, "renderer3d-ao-depth", targets->DepthView);
			targets->ViewDepth = CreateTarget(device, width, height, k_AoViewDepthFormat, "renderer3d-ao-view-depth", targets->ViewDepthView);
			targets->Normal = CreateTarget(device, width, height, k_AoNormalFormat, "renderer3d-ao-normal", targets->NormalView);
			targets->Raw = CreateTarget(device, width, height, k_AoResultFormat, "renderer3d-ao-raw", targets->RawView);
			targets->Result = CreateTarget(device, width, height, k_AoResultFormat, "renderer3d-ao-result", targets->ResultView);
			if (targets->DepthView && targets->ViewDepthView && targets->NormalView && targets->RawView && targets->ResultView) {
				wgpu::BindGroupEntry traceEntries[3] = {};
				traceEntries[0].binding = 0;
				traceEntries[0].textureView = targets->ViewDepthView;
				traceEntries[1].binding = 1;
				traceEntries[1].textureView = targets->NormalView;
				traceEntries[2].binding = 2;
				traceEntries[2].buffer = AoTraceBuffer;
				traceEntries[2].size = sizeof(AoTraceUniforms);
				wgpu::BindGroupDescriptor traceDesc{};
				traceDesc.label = "renderer3d-ao-trace-bg";
				traceDesc.layout = AoTraceLayout;
				traceDesc.entryCount = 3;
				traceDesc.entries = traceEntries;
				targets->TraceGroup = device.CreateBindGroup(&traceDesc);
				wgpu::BindGroupEntry blurEntry{};
				blurEntry.binding = 0;
				blurEntry.textureView = targets->RawView;
				wgpu::BindGroupDescriptor blurDesc{};
				blurDesc.label = "renderer3d-ao-blur-bg";
				blurDesc.layout = AoBlurLayout;
				blurDesc.entryCount = 1;
				blurDesc.entries = &blurEntry;
				targets->BlurGroup = device.CreateBindGroup(&blurDesc);
			}
			if (!targets->TraceGroup || !targets->BlurGroup) {
				*targets = {};
				return AoDummyView;
			}
			targets->Width = width;
			targets->Height = height;
		}
		targets->LastUse = ++AoUseCounter;

		const glm::mat4& view = request.RelativeView;
		const glm::vec3 forward = -glm::vec3(view[0][2], view[1][2], view[2][2]);
		frame.AmbientOcclusion = glm::vec4(occlusion ? 1.0f : 0.0f, forward);
		frame.AmbientOcclusionViewport = glm::vec4(static_cast<float>(viewportX), static_cast<float>(viewportY),
			1.0f / static_cast<float>(viewportWidth), 1.0f / static_cast<float>(viewportHeight));
		AoPending = targets;
		AoRequest = request;
		return occlusion ? targets->ResultView : AoDummyView;
	}

	std::vector<Renderer3D::GpuState::OpaqueBatch> Renderer3D::GpuState::CollectOpaqueBatches(size_t opaqueEnd) const {
		std::vector<OpaqueBatch> batches;
		opaqueEnd = std::min(opaqueEnd, DrawItems.size());
		for (size_t begin = 0; begin < opaqueEnd;) {
			const DrawItem& first = DrawItems[begin];
			const size_t mesh = AoKeyMesh(first.Key);
			const uint32_t slot = AoKeySlot(first.Key);
			size_t end = begin + 1;
			while (end < opaqueEnd && DrawItems[end].Custom == first.Custom && AoKeyMesh(DrawItems[end].Key) == mesh
				&& DrawItems[end].Pass == first.Pass && AoKeySlot(DrawItems[end].Key) == slot
				&& AoKeyHidden(DrawItems[end].Key) == AoKeyHidden(first.Key)) {
				++end;
			}
			if (!AoKeyHidden(first.Key) && mesh < FrameMeshes.size() && FrameMeshes[mesh] && FrameMeshes[mesh]->Vertices && FrameMeshes[mesh]->Indices) {
				batches.push_back({ FrameMeshes[mesh], slot, first.Custom, first.Pass, static_cast<uint32_t>(begin), static_cast<uint32_t>(end - begin) });
			}
			begin = end;
		}
		return batches;
	}

	// Custom Mesh3D shaders draw through the vs_ao/fs_ao entry points of their own module, so fn vertex applies.
	// Shaders that discard run fn surface as well.
	wgpu::RenderPipeline Renderer3D::GpuState::GetCustomPrepassPipeline(wgpu::Device device, const CustomShaderProgram& program, bool probeFaces) {
		const bool markBackFaces = probeFaces && program.Description.Cull == ShaderCull::Back;
		const uint64_t key = program.Id | (markBackFaces ? uint64_t(1) << 63 : 0);
		if (auto it = AoCustomPipelines.find(key); it != AoCustomPipelines.end()) return it->second;
		if (AoCustomPipelines.size() > 128) AoCustomPipelines.clear();
		const ShaderDescription& description = program.Description;
		wgpu::BindGroupLayout customLayout = CustomBindings.GetLayout(description);
		if (customLayout && program.Module) {
			wgpu::PipelineLayout& layout = CustomPipelineLayouts[description.GetLayoutKey()];
			if (!layout) {
				const wgpu::BindGroupLayout layouts[2] = { FrameLayout, customLayout };
				layout = CreatePipelineLayout(device, layouts, 2, "renderer3d-custom-layout");
			}
			auto attribute = [](wgpu::VertexAttribute& out, wgpu::VertexFormat format, uint64_t offset, uint32_t location) {
				out.format = format;
				out.offset = offset;
				out.shaderLocation = location;
			};
			wgpu::VertexAttribute vertexAttributes[3] = {};
			attribute(vertexAttributes[0], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Position), 0);
			attribute(vertexAttributes[1], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Normal), 1);
			attribute(vertexAttributes[2], wgpu::VertexFormat::Float32x2, offsetof(MeshVertex, UV), 2);
			wgpu::VertexAttribute instanceAttributes[k_InstanceVec4Count + 1] = {};
			const uint32_t instanceAttributeCount = FillCustomInstanceAttributes(instanceAttributes, description);
			wgpu::VertexBufferLayout buffers[2] = {};
			buffers[0].arrayStride = sizeof(MeshVertex);
			buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
			buffers[0].attributeCount = 3;
			buffers[0].attributes = vertexAttributes;
			buffers[1].arrayStride = sizeof(MeshInstance);
			buffers[1].stepMode = wgpu::VertexStepMode::Instance;
			buffers[1].attributeCount = instanceAttributeCount;
			buffers[1].attributes = instanceAttributes;
			wgpu::ColorTargetState colorTargets[2] = {};
			colorTargets[0].format = k_AoViewDepthFormat;
			colorTargets[0].writeMask = wgpu::ColorWriteMask::All;
			colorTargets[1].format = k_AoNormalFormat;
			colorTargets[1].writeMask = wgpu::ColorWriteMask::All;
			wgpu::FragmentState fragment{};
			fragment.module = program.Module;
			fragment.entryPoint = markBackFaces ? (description.CutsOut ? "fs_probe_cutout" : "fs_probe")
				: description.CutsOut ? "fs_ao_cutout" : "fs_ao";
			fragment.targetCount = 2;
			fragment.targets = colorTargets;
			wgpu::DepthStencilState depth{};
			depth.format = k_AoDepthFormat;
			depth.depthWriteEnabled = true;
			depth.depthCompare = wgpu::CompareFunction::Less;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = "renderer3d-ao-prepass-custom-pipeline";
			desc.layout = layout;
			desc.vertex.module = program.Module;
			desc.vertex.entryPoint = description.CutsOut ? "vs_main" : "vs_ao";
			desc.vertex.bufferCount = 2;
			desc.vertex.buffers = buffers;
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.primitive.frontFace = wgpu::FrontFace::CCW;
			desc.primitive.cullMode = markBackFaces ? wgpu::CullMode::None : CustomShaderGpu::ToCullMode(description.Cull);
			desc.depthStencil = &depth;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFF;
			if (layout) return CreateCustomPipeline(AoCustomPipelines, key, desc, program);
		}
		AoCustomPipelines.emplace(key, nullptr);
		return nullptr;
	}

	void Renderer3D::GpuState::CollectPrepassDraws(wgpu::Device device, const std::vector<OpaqueBatch>& batches, const wgpu::BindGroup& frameGroup,
		const wgpu::BindGroup& viewGroup, bool probeFaces, std::vector<BundleDraw>& out) {
		auto prepassPipeline = [&](bool cutout, wgpu::CullMode cull, bool markBackFaces) -> wgpu::RenderPipeline {
			const uint32_t key = (cutout ? 1u : 0u) | (static_cast<uint32_t>(cull) << 1) | (markBackFaces ? 256u : 0u);
			if (auto it = AoPrepassPipelines.find(key); it != AoPrepassPipelines.end()) return it->second;
			auto attribute = [](wgpu::VertexAttribute& out, wgpu::VertexFormat format, uint64_t offset, uint32_t location) {
				out.format = format;
				out.offset = offset;
				out.shaderLocation = location;
			};
			wgpu::VertexAttribute vertexAttributes[3] = {};
			attribute(vertexAttributes[0], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Position), 0);
			attribute(vertexAttributes[1], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Normal), 1);
			attribute(vertexAttributes[2], wgpu::VertexFormat::Float32x2, offsetof(MeshVertex, UV), 2);
			// MeshInstance: model (vec4 0..3), normal matrix (4..6), color (7), uv transform (10).
			constexpr uint32_t k_InstanceSlots[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 10 };
			wgpu::VertexAttribute instanceAttributes[9] = {};
			for (uint32_t i = 0; i < 9; ++i) {
				attribute(instanceAttributes[i], wgpu::VertexFormat::Float32x4, k_InstanceSlots[i] * 16ull, 3u + k_InstanceSlots[i]);
			}
			wgpu::VertexBufferLayout buffers[2] = {};
			buffers[0].arrayStride = sizeof(MeshVertex);
			buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
			buffers[0].attributeCount = 3;
			buffers[0].attributes = vertexAttributes;
			buffers[1].arrayStride = sizeof(MeshInstance);
			buffers[1].stepMode = wgpu::VertexStepMode::Instance;
			buffers[1].attributeCount = 9;
			buffers[1].attributes = instanceAttributes;

			wgpu::ColorTargetState colorTargets[2] = {};
			colorTargets[0].format = k_AoViewDepthFormat;
			colorTargets[0].writeMask = wgpu::ColorWriteMask::All;
			colorTargets[1].format = k_AoNormalFormat;
			colorTargets[1].writeMask = wgpu::ColorWriteMask::All;
			wgpu::FragmentState fragment{};
			fragment.module = AoModule;
			fragment.entryPoint = markBackFaces ? (cutout ? "fs_probe_cutout" : "fs_probe") : cutout ? "fs_prepass_cutout" : "fs_prepass";
			fragment.targetCount = 2;
			fragment.targets = colorTargets;
			wgpu::DepthStencilState depth{};
			depth.format = k_AoDepthFormat;
			depth.depthWriteEnabled = true;
			depth.depthCompare = wgpu::CompareFunction::Less;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = cutout ? "renderer3d-ao-prepass-cutout-pipeline" : "renderer3d-ao-prepass-pipeline";
			desc.layout = cutout ? AoCutoutPipelineLayout : AoSolidPipelineLayout;
			desc.vertex.module = AoModule;
			desc.vertex.entryPoint = "vs_prepass";
			desc.vertex.bufferCount = 2;
			desc.vertex.buffers = buffers;
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.primitive.frontFace = wgpu::FrontFace::CCW;
			desc.primitive.cullMode = cull;
			desc.depthStencil = &depth;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFF;
			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
			++g_PipelineCreations;
			AoPrepassPipelines.emplace(key, pipeline);
			return pipeline;
		};

		for (const OpaqueBatch& batch : batches) {
			wgpu::RenderPipeline pipeline;
			WGPUBindGroup frame = viewGroup.Get();
			WGPUBindGroup materialGroup = nullptr;
			if (batch.Custom != 0) {
				const FrameCustom& custom = FrameCustoms[batch.Custom - 1];
				if (!custom.Program || !custom.Group || !frameGroup || !custom.Program->Description.DepthWrite
					|| custom.Program->Description.Blend != ShaderBlend::Opaque) {
					continue;
				}
				pipeline = GetCustomPrepassPipeline(device, *custom.Program, probeFaces);
				frame = frameGroup.Get();
				materialGroup = custom.Group.Get();
			}
			else {
				if (batch.Slot >= FrameTextures.size()) continue;
				const bool cutout = batch.Pass == MeshPass::Cutout;
				const bool doubleSided = FrameTextures[batch.Slot].DoubleSided;
				// A probe sees the back faces of single-sided materials only from inside a solid object.
				pipeline = prepassPipeline(cutout, doubleSided || probeFaces ? wgpu::CullMode::None : wgpu::CullMode::Back, probeFaces && !doubleSided);
				if (cutout) {
					materialGroup = FrameTextures[batch.Slot].Group.Get();
					if (!materialGroup) continue;
				}
			}
			if (!pipeline) continue;
			out.push_back({ pipeline.Get(), frame, materialGroup, batch.Buffers->Vertices.Get(), batch.Buffers->Indices.Get(),
				batch.Buffers->IndexCount, batch.Count, batch.First, batch.Buffers->FirstIndex });
		}
	}

	uint32_t Renderer3D::GpuState::EncodeAmbientOcclusion(wgpu::Device device, wgpu::CommandEncoder& encoder, const wgpu::BindGroup& frameGroup) {
		AmbientOcclusionTargets* targets = AoPending;
		AoPending = nullptr;
		if (!targets) return 0;
		FUNKE_PROFILE_SCOPE("Renderer3D.AmbientOcclusion");
		const AmbientOcclusionRequest& request = AoRequest;

		// The opaque draws of the color pass. Blended surfaces find no matching depth in the AO texture and keep the full
		// ambient.
		AoDraws.clear();
		CollectPrepassDraws(device, CollectOpaqueBatches(request.OpaqueEnd), frameGroup, AoViewGroup, false, AoDraws);

		wgpu::Queue queue = device.GetQueue();
		const AoViewUniforms viewUniforms{ request.ViewProjection, request.RelativeView };
		queue.WriteBuffer(AoViewBuffer, 0, &viewUniforms, sizeof(viewUniforms));

		const glm::mat4& projection = request.Projection;
		const bool orthographic = projection[3][3] > 0.5f;
		const float radius = request.Radius;
		const float falloffRange = 0.615f * radius;
		const float falloffFrom = radius - falloffRange;
		const bool high = request.Quality == AmbientOcclusionQualityLevel::High;
		AoTraceUniforms trace{};
		trace.WorldToView = glm::mat4(glm::mat3(request.RelativeView));
		// The view looks down -z; AO space has z forward.
		for (int column = 0; column < 3; ++column) trace.WorldToView[column][2] = -trace.WorldToView[column][2];
		trace.Projection = glm::vec4(1.0f / projection[0][0], 1.0f / projection[1][1],
			orthographic ? projection[3][0] : projection[2][0], orthographic ? projection[3][1] : projection[2][1]);
		trace.Size = glm::vec4(static_cast<float>(targets->Width), static_cast<float>(targets->Height),
			1.0f / static_cast<float>(targets->Width), 1.0f / static_cast<float>(targets->Height));
		trace.Params = glm::vec4(radius, request.Intensity, 0.5f * static_cast<float>(targets->Width) * projection[0][0], orthographic ? 1.0f : 0.0f);
		trace.Falloff = glm::vec4(-1.0f / falloffRange, falloffFrom / falloffRange + 1.0f,
			0.25f * static_cast<float>(std::max(targets->Width, targets->Height)), 0.0f);
		trace.Counts = high ? glm::vec4(3.0f, 8.0f, 0.0f, 0.0f) : glm::vec4(2.0f, 4.0f, 0.0f, 0.0f);
		queue.WriteBuffer(AoTraceBuffer, 0, &trace, sizeof(trace));

		wgpu::RenderPassColorAttachment colors[2] = {};
		colors[0].view = targets->ViewDepthView;
		colors[0].loadOp = wgpu::LoadOp::Clear;
		colors[0].clearValue = { 0.0, 0.0, 0.0, 0.0 };
		colors[0].storeOp = wgpu::StoreOp::Store;
		colors[0].depthSlice = wgpu::kDepthSliceUndefined;
		colors[1].view = targets->NormalView;
		colors[1].loadOp = wgpu::LoadOp::Clear;
		colors[1].clearValue = { 0.5, 0.5, 0.0, 1.0 };
		colors[1].storeOp = wgpu::StoreOp::Store;
		colors[1].depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDepthStencilAttachment depth{};
		depth.view = targets->DepthView;
		depth.depthLoadOp = wgpu::LoadOp::Clear;
		depth.depthClearValue = 1.0f;
		depth.depthStoreOp = wgpu::StoreOp::Discard;
		wgpu::RenderPassDescriptor prepassDesc{};
		prepassDesc.label = "renderer3d-ao-prepass";
		prepassDesc.colorAttachmentCount = 2;
		prepassDesc.colorAttachments = colors;
		prepassDesc.depthStencilAttachment = &depth;
		{
			GpuPassTrace passTrace(encoder, prepassDesc);
			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&prepassDesc);
			if (!AoDraws.empty()) {
				GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ pass.Get() },
					{ InstanceBuffer.Get(), k_AoViewDepthFormat, k_AoDepthFormat, 1 }, AoDraws);
			}
			pass.End();
			passTrace.Resolve();
		}
		if (request.Quality == AmbientOcclusionQualityLevel::Off) return static_cast<uint32_t>(AoDraws.size());
		FullscreenPass(encoder, targets->RawView, "renderer3d-ao-trace", AoTracePipeline, targets->TraceGroup);
		FullscreenPass(encoder, targets->ResultView, "renderer3d-ao-blur", AoBlurPipeline, targets->BlurGroup);
		return static_cast<uint32_t>(AoDraws.size()) + 2;
	}
}

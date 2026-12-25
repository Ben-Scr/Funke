#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Graphics/Shaders/LightProbeVolume.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"

#include <cstddef>
#include <string>

// Screen-space reflections (GraphicsSettings::ScreenSpaceReflections). After the opaque pass of a view the colour is
// captured like for `@sceneInputs`, and glossy opaque surfaces of the standard shader draw once more through fs_ssr
// (the "mesh" WGSL plus the code below) against the read-only depth: each marches its reflected ray over the scene
// depth and, where the ray hits, replaces the sky/environment reflection of its shading with the colour found there.
// Misses keep the shading untouched, so the sky or environment is the fallback.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		// Same 80 bytes as the scene input block its layout binding expects.
		struct SsrUniforms {
			glm::vec4 Viewport{ 0.0f };
			glm::vec4 Projection{ 0.0f };
			glm::vec4 Trace{ 0.0f };
			glm::vec4 DepthEnd{ 0.0f };
			glm::vec4 Params{ 0.0f };
		};
		static_assert(sizeof(SsrUniforms) == 80);

		// Rough surfaces fade out of the effect between these roughness values.
		constexpr float k_MaxRoughness = 0.6f;

		// Appended to BuiltInShaders::MeshWGSL(); reuses its sampleSurface, envBRDF, tone mapping, fog and ambient terms.
		constexpr const char* k_SsrWGSL = R"WGSL(
// ---- screen-space reflections (Renderer3DScreenSpaceReflections.cpp) ----
struct SsrScene {
	viewport: vec4<f32>,    // xy = viewport origin in target pixels, zw = its size
	projection: vec4<f32>,  // view depth = y / (depth + x); zw = 1 / target size
	trace: vec4<f32>,       // x = steps, y = longest ray (world units), z = thickness per unit of view depth
	depthEnd: vec4<f32>,    // xy = last texel of the depth
	params: vec4<f32>,      // x = 1 when the colour was captured
};
@group(2) @binding(0) var ssrColor: texture_2d<f32>;
@group(2) @binding(1) var ssrSampler: sampler;
@group(2) @binding(2) var ssrDepth: texture_depth_2d;
@group(2) @binding(4) var<uniform> ssr: SsrScene;

const SSR_ROUGHNESS_START: f32 = 0.3;
const SSR_ROUGHNESS_END: f32 = 0.6;
const SSR_NEAR_STEP: f32 = 0.5;
const SSR_REFINE: i32 = 6;

// With MSAA this holds the first sample: one is enough for a ray, and marching over multisampled depth cost far more.
fn ssrSceneDepth(pixel: vec2<f32>) -> f32 {
	let p = vec2<i32>(clamp(pixel, vec2<f32>(0.0), ssr.depthEnd.xy));
	return textureLoad(ssrDepth, p, 0);
}

// How far a point (target pixel, view depth) lies behind the scene surface drawn at its pixel, in view depth; < 0 in front of it.
fn ssrBehind(p: vec3<f32>) -> f32 {
	let depth = ssrSceneDepth(p.xy);
	if (depth >= 1.0) { return -1.0e6; }
	return p.z - ssr.projection.y / (depth + ssr.projection.x);
}

// Where a value that changes linearly along the ray, from value at its start, reaches zero.
fn ssrLimit(value: f32, slope: f32, end: f32) -> f32 {
	return select(end, min(end, value / -slope), slope < -1e-6);
}

// The part of a ray that is on screen. 1 / view depth is linear across the screen, so points between need no projection.
struct SsrRay {
	start: vec3<f32>, // xy = target pixel, z = 1 / view depth
	end: vec3<f32>,
};

fn ssrPoint(ray: SsrRay, s: f32) -> vec3<f32> {
	let p = mix(ray.start, ray.end, s);
	return vec3<f32>(p.xy, 1.0 / p.z);
}

fn ssrToPixel(clip: vec4<f32>) -> vec3<f32> {
	let ndc = clip.xy / clip.w;
	return vec3<f32>(ssr.viewport.xy + vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) * ssr.viewport.zw, 1.0 / clip.w);
}

// Target uv of the first surface the ray meets and the confidence of that hit (0 = miss); edges of the viewport and the
// end of the ray fade out.
fn ssrTrace(origin: vec3<f32>, direction: vec3<f32>, jitter: f32) -> vec3<f32> {
	let clipOrigin = frame.viewProj * vec4<f32>(origin, 1.0);
	let clipDirection = frame.viewProj * vec4<f32>(direction, 0.0);
	if (clipOrigin.w <= 1e-3) { return vec3<f32>(0.0); }
	// Every step lands on the screen: the ray ends where it leaves the view, not at its full length.
	var length = ssr.trace.y;
	length = ssrLimit(clipOrigin.w * 0.98, clipDirection.w, length);
	length = ssrLimit(clipOrigin.w + clipOrigin.x, clipDirection.w + clipDirection.x, length);
	length = ssrLimit(clipOrigin.w - clipOrigin.x, clipDirection.w - clipDirection.x, length);
	length = ssrLimit(clipOrigin.w + clipOrigin.y, clipDirection.w + clipDirection.y, length);
	length = ssrLimit(clipOrigin.w - clipOrigin.y, clipDirection.w - clipDirection.y, length);
	if (length <= 0.0) { return vec3<f32>(0.0); }
	let ray = SsrRay(ssrToPixel(clipOrigin), ssrToPixel(clipOrigin + clipDirection * length));
	let pixels = distance(ray.start.xy, ray.end.xy);
	let steps = min(ssr.trace.x, max(ceil(pixels), 1.0));
	var previous = 0.0;
	var previousDepth = clipOrigin.w;
	// Four steps at a time, so their depth reads do not wait for each other.
	for (var i = 1.0; i <= steps; i += 4.0) {
		let step = vec4<f32>(i, i + 1.0, i + 2.0, i + 3.0);
		// Finer steps near the surface, where contact reflections are judged.
		let f = (step - vec4<f32>(jitter)) / steps;
		let s = f * mix(vec4<f32>(SSR_NEAR_STEP), vec4<f32>(1.0), f);
		let px = mix(vec4<f32>(ray.start.x), vec4<f32>(ray.end.x), s);
		let py = mix(vec4<f32>(ray.start.y), vec4<f32>(ray.end.y), s);
		let pz = vec4<f32>(1.0) / mix(vec4<f32>(ray.start.z), vec4<f32>(ray.end.z), s);
		let depths = vec4<f32>(ssrSceneDepth(vec2<f32>(px.x, py.x)), ssrSceneDepth(vec2<f32>(px.y, py.y)),
			ssrSceneDepth(vec2<f32>(px.z, py.z)), ssrSceneDepth(vec2<f32>(px.w, py.w)));
		let behind = pz - vec4<f32>(ssr.projection.y) / (depths + vec4<f32>(ssr.projection.x));
		// The ray covers a range of depths since the last step; a surface anywhere in it is a candidate.
		let covered = ssr.trace.z * pz + abs(pz - vec4<f32>(previousDepth, pz.xyz));
		let candidates = (step <= vec4<f32>(steps)) & (depths < vec4<f32>(1.0)) & (behind > vec4<f32>(0.0)) & (behind < covered);
		if (!any(candidates)) {
			previous = s.w;
			previousDepth = pz.w;
			continue;
		}
		let starts = vec4<f32>(previous, s.xyz);
		for (var k = 0; k < 4; k++) {
			if (!candidates[k]) { continue; }
			let thickness = ssr.trace.z * pz[k];
			var near = starts[k];
			var far = s[k];
			for (var j = 0; j < SSR_REFINE; j++) {
				let middle = 0.5 * (near + far);
				if (ssrBehind(ssrPoint(ray, middle)) > 0.0) { far = middle; } else { near = middle; }
			}
			let hit = ssrPoint(ray, far);
			// A real hit lies on the surface. Behind an edge the ray only passes: it goes on.
			if (ssrBehind(hit) < thickness) {
				let local = (hit.xy - ssr.viewport.xy) / ssr.viewport.zw;
				let edge = min(min(local.x, 1.0 - local.x), min(local.y, 1.0 - local.y));
				let travelled = far * ray.end.z / mix(ray.start.z, ray.end.z, far) * length;
				let fade = smoothstep(0.0, 0.1, edge) * (1.0 - smoothstep(0.75, 1.0, travelled / ssr.trace.y));
				return vec3<f32>(hit.xy * ssr.projection.zw, fade);
			}
		}
		previous = s.w;
		previousDepth = pz.w;
	}
	return vec3<f32>(0.0);
}

fn ssrDecode(c: vec3<f32>) -> vec3<f32> {
	if (frame.params.z > 0.5) { return srgbToLinear(c); }
	return c;
}

// Inverse of toneMap on [0, 1).
fn ssrInverseToneMap(c: vec3<f32>) -> vec3<f32> {
	if (frame.params.y > 9.5) {
		let mode = frame.params.y - 10.0;
		if (mode > 0.5 && mode < 1.5) { return ssrInverseToneMapDisplay(clamp(c, vec3<f32>(0.0), vec3<f32>(0.9985)), mode); }
		// Above display white the target holds multiples of it.
		return select(ssrInverseToneMapDisplay(clamp(c, vec3<f32>(0.0), vec3<f32>(1.0)), mode), c * select(1.0, 7.2417, mode > 1.5), c > vec3<f32>(1.0));
	}
	return ssrInverseToneMapDisplay(clamp(c, vec3<f32>(0.0), vec3<f32>(0.995)), frame.params.y);
}

fn ssrInverseToneMapDisplay(y: vec3<f32>, mode: f32) -> vec3<f32> {
	if (mode < 0.5) { return y; }
	if (mode < 1.5) { return y / (vec3<f32>(1.0) - y); }
	let a = vec3<f32>(2.51) - 2.43 * y;
	let b = vec3<f32>(0.03) - 0.59 * y;
	let c4 = -0.14 * y;
	return (-b + sqrt(max(b * b - 4.0 * a * c4, vec3<f32>(0.0)))) / (2.0 * a);
}

fn ssrFogAmount(worldPos: vec3<f32>, fogged: f32) -> f32 {
	if (frame.fogColor.w < 0.5 || fogged < 0.5) { return 0.0; }
	let dist = length(worldPos - frame.relativeCameraPos.xyz);
	let t = clamp((dist - frame.fogParams.x) / max(frame.fogParams.y - frame.fogParams.x, 1e-3), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}

// Mirrors the ambient specular light of shadeSurface (environment, else sky); keep both in step.
fn ssrAmbientSpecular(position: vec3<f32>, n: vec3<f32>, v: vec3<f32>, roughness: f32, a: f32) -> vec3<f32> {
	var light = frame.ambient.rgb;
	let r = reflect(-v, n);
	if (environment.params.x > 0.5) {
		let smoothness = 1.0 - a;
		light += sampleEnvironment(normalize(mix(n, r, smoothness * (sqrt(smoothness) + a))), roughness);
	}
	else if (frame.ambient.w > 0.0) {
		light += skyColor(normalize(mix(r, n, a))) * frame.ambient.w;
	}
	if (fnk_lightVolumes.info.x > 0.5) {
		light = fnk_volumeSpecular(light, frame.ambient.rgb, fnk_volumeLight(position, n, r));
	}
	if (environment.params.w > 0.5) {
		let smoothness = 1.0 - a;
		light = reflectionProbes(light, position, normalize(mix(n, r, smoothness * (sqrt(smoothness) + a))), roughness);
	}
	return light;
}

@fragment
fn fs_ssr(in: VertexOutput, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
	let s = sampleSurface(in);
	// discard alone lets the shader run on, rays included.
	if (in.surface.w > 1.5 && s.coverage < material.params.x) { discard; return vec4<f32>(0.0); }
	let metallic = clamp(in.surface.x * s.mr.b, 0.0, 1.0);
	let roughness = clamp(in.surface.y * s.mr.g, 0.045, 1.0);
	let a = roughness * roughness;
	var n = s.normal;
	if (material.flags.y > 0.5 && !front) { n = -n; }
	let v = normalize(frame.relativeCameraPos.xyz - in.worldPos);
	let r = reflect(-v, n);
	// Rays back towards the camera leave the screen through the surface itself.
	let weight = (1.0 - smoothstep(SSR_ROUGHNESS_START, SSR_ROUGHNESS_END, roughness)) * (1.0 - smoothstep(0.0, 0.5, dot(r, v)));
	let fog = ssrFogAmount(in.worldPos, in.fogged);
	if (in.surface.z < 0.5 || weight <= 0.0 || ssr.params.x < 0.5 || fog > 0.98) { discard; return vec4<f32>(0.0); }
	// Interleaved gradient noise against banding; fixed per pixel, so still images stay still.
	let jitter = fract(52.9829189 * fract(dot(in.clip_position.xy, vec2<f32>(0.06711056, 0.00583715))));
	let depth = length(in.worldPos - frame.relativeCameraPos.xyz);
	let hit = ssrTrace(in.worldPos + n * (0.002 * depth + 0.01), r, jitter);
	let amount = hit.z * weight;
	if (amount <= 0.0) { discard; return vec4<f32>(0.0); }

	let exposure = max(frame.cameraPos.w, 1e-4);
	var shown = ssrDecode(textureLoad(ssrColor, vec2<i32>(in.clip_position.xy), 0).rgb);
	if (fog > 0.0) { shown = (shown - frame.fogColor.rgb * fog) / (1.0 - fog); }
	let base = ssrInverseToneMap(shown) / exposure;
	let incoming = ssrInverseToneMap(ssrDecode(textureSampleLevel(ssrColor, ssrSampler, hit.xy, 0.0).rgb)) / exposure;
	let NoV = max(dot(n, v), 1e-4);
	let f0 = mix(vec3<f32>(0.04), s.albedo, metallic);
	var occlusion = s.occlusion;
	let screenOcclusion = screenAmbientOcclusion(in.clip_position.xy, in.worldPos);
	if (screenOcclusion < 1.0) { occlusion = specularOcclusion(NoV, min(s.occlusion, screenOcclusion), roughness); }
	let reflectance = envBRDF(f0, roughness, NoV) * occlusion;
	let color = max(base + reflectance * (incoming - ssrAmbientSpecular(in.worldPos, n, v, roughness, a)) * amount, vec3<f32>(0.0));
	return vec4<f32>(encodeOutput(applyFog(toneMap(color * exposure), in.worldPos, in.fogged)), 1.0);
}
)WGSL";
	}

	wgpu::TextureView Renderer3D::GpuState::ResolveSsrDepth(wgpu::Device device, wgpu::CommandEncoder& encoder,
		const wgpu::TextureView& depth, uint32_t width, uint32_t height) {
		if (!SsrDepthPipeline) {
			wgpu::ShaderSourceWGSL wgsl{};
			wgsl.code = R"WGSL(
@group(0) @binding(0) var source: texture_depth_multisampled_2d;
@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}
@fragment
fn fs_main(@builtin(position) position: vec4<f32>) -> @builtin(frag_depth) f32 {
	return textureLoad(source, vec2<i32>(position.xy), 0);
}
)WGSL";
			wgpu::ShaderModuleDescriptor moduleDesc{};
			moduleDesc.nextInChain = &wgsl;
			moduleDesc.label = "renderer3d-ssr-depth";
			const wgpu::ShaderModule module = device.CreateShaderModule(&moduleDesc);
			wgpu::FragmentState fragment{};
			fragment.module = module;
			fragment.entryPoint = "fs_main";
			wgpu::DepthStencilState state{};
			state.format = wgpu::TextureFormat::Depth32Float;
			state.depthWriteEnabled = true;
			state.depthCompare = wgpu::CompareFunction::Always;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = "renderer3d-ssr-depth-pipeline";
			desc.vertex.module = module;
			desc.vertex.entryPoint = "vs_main";
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.depthStencil = &state;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFF;
			SsrDepthPipeline = device.CreateRenderPipeline(&desc);
			++g_PipelineCreations;
			if (!SsrDepthPipeline) return nullptr;
		}
		constexpr wgpu::TextureFormat format = wgpu::TextureFormat::Depth32Float;
		SceneCopy& copy = PickSceneCopy(SsrDepthCopies, width, height, format, 1);
		if (!copy.Matches(width, height, format, 1)) {
			wgpu::TextureDescriptor desc{};
			desc.size = { width, height, 1 };
			desc.format = format;
			desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
			desc.label = "renderer3d-ssr-depth";
			copy.Texture = device.CreateTexture(&desc);
			copy.View = copy.Texture ? copy.Texture.CreateView() : nullptr;
			SsrGroup = nullptr;
		}
		if (!copy.View) return nullptr;
		if (!SsrDepthGroup || SsrDepthGroupSource != depth.Get()) {
			wgpu::BindGroupEntry entry{};
			entry.binding = 0;
			entry.textureView = depth;
			wgpu::BindGroupDescriptor desc{};
			desc.label = "renderer3d-ssr-depth-bg";
			desc.layout = SsrDepthPipeline.GetBindGroupLayout(0);
			desc.entryCount = 1;
			desc.entries = &entry;
			SsrDepthGroup = device.CreateBindGroup(&desc);
			SsrDepthGroupSource = SsrDepthGroup ? depth.Get() : nullptr;
			if (!SsrDepthGroup) return nullptr;
		}
		wgpu::RenderPassDepthStencilAttachment attachment{};
		attachment.view = copy.View;
		attachment.depthLoadOp = wgpu::LoadOp::Clear;
		attachment.depthClearValue = 1.0f;
		attachment.depthStoreOp = wgpu::StoreOp::Store;
		wgpu::RenderPassDescriptor desc{};
		desc.label = "renderer3d-ssr-depth";
		desc.depthStencilAttachment = &attachment;
		GpuPassTrace passTrace(encoder, desc);
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
		pass.SetPipeline(SsrDepthPipeline);
		pass.SetBindGroup(0, SsrDepthGroup);
		pass.Draw(3);
		pass.End();
		passTrace.Resolve();
		return copy.View;
	}

	bool Renderer3D::GpuState::EnsureScreenSpaceReflections(wgpu::Device device) {
		if (SsrModule && SsrPipelineLayout && SsrUniformBuffer) return true;
		if (SsrAttempted || !SceneInputsReady) return false;
		SsrAttempted = true;
		const std::string source = WebGPUBackend::AdaptMeshWGSL(BuiltInShaders::MeshWGSL() + k_SsrWGSL);
		wgpu::ShaderSourceWGSL wgsl{};
		wgsl.code = source.c_str();
		wgpu::ShaderModuleDescriptor moduleDesc{};
		moduleDesc.nextInChain = &wgsl;
		moduleDesc.label = "renderer3d-ssr";
		SsrModule = device.CreateShaderModule(&moduleDesc);
		if (!WebGPUBackend::ShaderModuleCompiled(SsrModule)) {
			SsrModule = nullptr;
			FNK_CORE_WARN_TAG("Renderer3D", "The screen-space reflection shader did not compile; Screen-Space Reflections has no effect");
			return false;
		}
		const wgpu::BindGroupLayout layouts[3] = { FrameLayout, MaterialLayout, SceneInputLayout };
		SsrPipelineLayout = CreatePipelineLayout(device, layouts, 3, "renderer3d-ssr-layout");
		SsrUniformBuffer = CreateUniformBuffer(device, sizeof(SsrUniforms), "renderer3d-ssr-ubo");
		return SsrPipelineLayout && SsrUniformBuffer;
	}

	wgpu::RenderPipeline Renderer3D::GpuState::GetSsrPipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount,
		bool doubleSided) {
		const uint64_t key = static_cast<uint64_t>(static_cast<uint32_t>(colorFormat)) | (static_cast<uint64_t>(sampleCount & 0xFFu) << 32)
			| (static_cast<uint64_t>(doubleSided ? 1 : 0) << 40);
		if (auto it = SsrPipelines.find(key); it != SsrPipelines.end()) return it->second;
		if (!EnsureScreenSpaceReflections(device)) return nullptr;

		// Same vertex streams as the "mesh" pipelines.
		auto attribute = [](wgpu::VertexAttribute& out, wgpu::VertexFormat format, uint64_t offset, uint32_t location) {
			out.format = format;
			out.offset = offset;
			out.shaderLocation = location;
		};
		wgpu::VertexAttribute vertexAttributes[4] = {};
		attribute(vertexAttributes[0], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Position), 0);
		attribute(vertexAttributes[1], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Normal), 1);
		attribute(vertexAttributes[2], wgpu::VertexFormat::Float32x2, offsetof(MeshVertex, UV), 2);
		attribute(vertexAttributes[3], wgpu::VertexFormat::Float32x4, offsetof(MeshVertex, Tangent), 14);
		wgpu::VertexAttribute instanceAttributes[k_InstanceVec4Count] = {};
		for (uint32_t i = 0; i < k_InstanceVec4Count; ++i) {
			attribute(instanceAttributes[i], wgpu::VertexFormat::Float32x4, static_cast<uint64_t>(i) * 16u, 3u + i);
		}
		wgpu::VertexBufferLayout buffers[2] = {};
		buffers[0].arrayStride = sizeof(MeshVertex);
		buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
		buffers[0].attributeCount = 4;
		buffers[0].attributes = vertexAttributes;
		buffers[1].arrayStride = sizeof(MeshInstance);
		buffers[1].stepMode = wgpu::VertexStepMode::Instance;
		buffers[1].attributeCount = k_InstanceVec4Count;
		buffers[1].attributes = instanceAttributes;

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;
		wgpu::FragmentState fragment{};
		fragment.module = SsrModule;
		fragment.entryPoint = "fs_ssr";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;
		// Only where the surface itself is the nearest: a nudge towards the camera absorbs vs_main/vs_solid rounding.
		wgpu::DepthStencilState depth{};
		depth.format = k_DepthFormat;
		depth.depthWriteEnabled = false;
		depth.depthCompare = wgpu::CompareFunction::LessEqual;
		depth.depthBias = -4;
		depth.depthBiasSlopeScale = -1.0f;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-ssr-pipeline";
		desc.layout = SsrPipelineLayout;
		desc.vertex.module = SsrModule;
		desc.vertex.entryPoint = "vs_main";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.frontFace = wgpu::FrontFace::CCW;
		desc.primitive.cullMode = doubleSided ? wgpu::CullMode::None : wgpu::CullMode::Back;
		desc.depthStencil = &depth;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;
		if (Batch) {
			Batch->Add(device, desc, [this, key](wgpu::RenderPipeline created, const std::string& error) {
				++g_PipelineCreations;
				if (!created) FNK_CORE_ERROR_TAG("Renderer3D", "The screen-space reflection pipeline could not be created: {}", error);
				SsrPipelines.emplace(key, std::move(created));
			});
			return nullptr;
		}
		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
		++g_PipelineCreations;
		SsrPipelines.emplace(key, pipeline);
		return pipeline;
	}

	bool Renderer3D::GpuState::IsScreenSpaceReflectionCandidate(const MeshInstance& instance) {
		// Lit, opaque or cutout, glossy enough for the effect.
		return instance.Surface.z > 0.5f && (instance.Surface.w < 0.5f || instance.Surface.w > 1.5f) && instance.Surface.y < k_MaxRoughness;
	}

	uint32_t Renderer3D::GpuState::DrawScreenSpaceReflections(wgpu::Device device, wgpu::CommandEncoder& encoder,
		const WebGPUBackend::CurrentTargetInfo& target, const wgpu::TextureView& depthView, const glm::mat4& projection,
		ScreenSpaceReflectionsQualityLevel quality) {
		if (SsrDraws.empty() || !EnsureScreenSpaceReflections(device)) return 0;
		FUNKE_PROFILE_SCOPE("Renderer3D.ScreenSpaceReflections");
		const wgpu::TextureView colorCopy = CaptureSceneColor(device, encoder, target);
		wgpu::TextureView sceneDepth = target.HasDepth ? WebGPUBackend::LookupFramebufferDepthSampleViewForAttachment(target.DepthView)
			: GetOwnDepthSampleView();
		if (!colorCopy || !sceneDepth) return 0;
		if (target.HasDepth && target.SampleCount > 1) {
			sceneDepth = ResolveSsrDepth(device, encoder, sceneDepth, target.Width, target.Height);
			if (!sceneDepth) return 0;
		}

		uint32_t x = 0, y = 0, width = target.Width, height = target.Height;
		if (!WebGPUBackend::GetCachedViewport(x, y, width, height) || width == 0 || height == 0) {
			x = y = 0;
			width = target.Width;
			height = target.Height;
		}
		const bool high = quality == ScreenSpaceReflectionsQualityLevel::High;
		SsrUniforms uniforms;
		uniforms.Viewport = glm::vec4(static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
		uniforms.Projection = glm::vec4(projection[2][2], projection[3][2],
			1.0f / static_cast<float>(target.Width), 1.0f / static_cast<float>(target.Height));
		uniforms.Trace = glm::vec4(high ? 48.0f : 24.0f, high ? 80.0f : 30.0f, 0.02f, 0.0f);
		uniforms.DepthEnd = glm::vec4(static_cast<float>(target.Width) - 1.0f, static_cast<float>(target.Height) - 1.0f, 0.0f, 0.0f);
		uniforms.Params = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
		device.GetQueue().WriteBuffer(SsrUniformBuffer, 0, &uniforms, sizeof(uniforms));

		if (!SsrGroup || SsrGroupColor != colorCopy.Get() || SsrGroupDepth != sceneDepth.Get()) {
			wgpu::BindGroupEntry entries[5] = {};
			entries[0].binding = 0;
			entries[0].textureView = colorCopy;
			entries[1].binding = 1;
			entries[1].sampler = SceneInputSampler;
			entries[2].binding = 2;
			entries[2].textureView = sceneDepth;
			entries[3].binding = 3;
			entries[3].textureView = SceneInputDummyDepthMsView;
			entries[4].binding = 4;
			entries[4].buffer = SsrUniformBuffer;
			entries[4].size = sizeof(SsrUniforms);
			wgpu::BindGroupDescriptor desc{};
			desc.label = "renderer3d-ssr-bg";
			desc.layout = SceneInputLayout;
			desc.entryCount = 5;
			desc.entries = entries;
			SsrGroup = device.CreateBindGroup(&desc);
			SsrGroupColor = SsrGroup ? colorCopy.Get() : nullptr;
			SsrGroupDepth = SsrGroup ? sceneDepth.Get() : nullptr;
		}
		if (!SsrGroup) return 0;

		const auto drawSurfaces = [this, format = target.ColorFormat, samples = target.SampleCount](const wgpu::RenderPassEncoder& pass) {
			pass.SetBindGroup(2, SsrGroup);
			GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ pass.Get() },
				{ InstanceBuffer.Get(), format, k_DepthFormat, samples }, SsrDraws);
		};
		if (ScenePass) {
			// These sample a resolved depth, so the attachment stays writable for the draws that follow.
			ScenePass->Add("renderer3d-ssr", drawSurfaces, MultisampledScenePass::Reads::ColorCopy);
			return static_cast<uint32_t>(SsrDraws.size());
		}

		wgpu::RenderPassColorAttachment colorAttachment{};
		colorAttachment.view = target.ColorView;
		colorAttachment.loadOp = wgpu::LoadOp::Load;
		colorAttachment.storeOp = wgpu::StoreOp::Store;
		colorAttachment.depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDepthStencilAttachment depthAttachment{};
		depthAttachment.view = depthView;
		// Ignored without a clear, but browsers reject the non-finite default.
		depthAttachment.depthClearValue = 1.0f;
		depthAttachment.depthReadOnly = true;
		depthAttachment.stencilReadOnly = true;
		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "renderer3d-ssr";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAttachment;
		passDesc.depthStencilAttachment = &depthAttachment;
		GpuPassTrace passTrace(encoder, passDesc);
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		drawSurfaces(pass);
		pass.End();
		passTrace.Resolve();
		return static_cast<uint32_t>(SsrDraws.size());
	}
}

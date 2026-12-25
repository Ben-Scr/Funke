#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Time.hpp"
#include "Graphics/Frustum.hpp"
#include "Graphics/RenderApi.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <string>

// Light probe volumes: a few probes per frame draw the opaque scene into six small linear faces plus the distance to what
// they see. A compute pass turns each into the light around six axes, sky visibility and the distance to the surfaces
// towards the neighbouring probes (Shaders/LightProbeVolume.hpp). Captured surfaces are lit by the volumes themselves, so
// every round over the box adds one bounce.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		constexpr uint32_t k_FaceSize = 16;
		constexpr uint32_t k_MaxBatch = 32;
		// Probes per frame until every probe of a new box has been captured once.
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
		constexpr uint32_t k_FirstBatch = 4;
#else
		constexpr uint32_t k_FirstBatch = 16;
#endif
		constexpr int k_SettleRounds = 3;
		// An interval update keeps this much of the old light, so single probes don't pop.
		constexpr float k_RefreshBlend = 0.6f;
		constexpr float k_SettleSeconds = 10.0f;
		constexpr float k_SettleDelay = 0.3f;
		constexpr uint64_t k_ProbeLodView = 0x4C49474854505242ull;
		constexpr wgpu::TextureFormat k_ColorFormat = wgpu::TextureFormat::RGBA16Float;
		constexpr wgpu::TextureFormat k_DistanceFormat = wgpu::TextureFormat::R32Float;
		constexpr wgpu::TextureFormat k_NormalFormat = wgpu::TextureFormat::RGBA8Unorm;
		constexpr wgpu::TextureFormat k_DistanceDepthFormat = wgpu::TextureFormat::Depth24Plus;

		struct ProbeViewUniforms {
			glm::mat4 ViewProjection;
			glm::mat4 View;
		};
		constexpr uint64_t k_FaceStride = sizeof(FrameUniforms) + sizeof(ProbeViewUniforms);

		struct ProbeFilterUniforms {
			std::array<glm::vec4, 3> Axes;  // box axes in the world
			glm::vec4 Cell;                 // xyz = probe spacing, w = share of the new capture
			glm::vec4 Sky;                  // x = 0 none, 1 gradient, 2 environment map; y = intensity, zw = map rotation
			glm::vec4 SkyTop, SkyHorizon, SkyGround;
			std::array<glm::uvec4, k_MaxBatch> Probes;  // x = slot
		};

		constexpr const char* k_FilterWGSL = R"WGSL(
struct Filter {
	axes:       array<vec4<f32>, 3>,
	cell:       vec4<f32>,
	sky:        vec4<f32>,
	skyTop:     vec4<f32>,
	skyHorizon: vec4<f32>,
	skyGround:  vec4<f32>,
	probes:     array<vec4<u32>, 32>,
};
@group(0) @binding(0) var<uniform> filterParams: Filter;
@group(0) @binding(1) var faceColor: texture_2d_array<f32>;
@group(0) @binding(2) var faceDistance: texture_2d_array<f32>;
@group(0) @binding(3) var skyMap: texture_cube<f32>;
@group(0) @binding(4) var skySampler: sampler;
@group(0) @binding(5) var<storage, read_write> volume: array<u32>;

const SIZE: i32 = 16;
const HEADER: u32 = 100u;

fn faceForward(face: i32) -> vec3<f32> {
	var forward = array<vec3<f32>, 6>(vec3<f32>(1.0, 0.0, 0.0), vec3<f32>(-1.0, 0.0, 0.0), vec3<f32>(0.0, 1.0, 0.0),
		vec3<f32>(0.0, -1.0, 0.0), vec3<f32>(0.0, 0.0, 1.0), vec3<f32>(0.0, 0.0, -1.0));
	return forward[face];
}
fn faceUp(face: i32) -> vec3<f32> {
	if (face == 2) { return vec3<f32>(0.0, 0.0, -1.0); }
	if (face == 3) { return vec3<f32>(0.0, 0.0, 1.0); }
	return vec3<f32>(0.0, 1.0, 0.0);
}

fn skyLight(local: vec3<f32>) -> vec3<f32> {
	let d = normalize(filterParams.axes[0].xyz * local.x + filterParams.axes[1].xyz * local.y + filterParams.axes[2].xyz * local.z);
	if (filterParams.sky.x > 1.5) {
		let turn = filterParams.sky.zw;
		// environmentDirection of the "mesh" WGSL.
		let looked = vec3<f32>(turn.x * d.x + turn.y * d.z, d.y, -turn.y * d.x + turn.x * d.z);
		return textureSampleLevel(skyMap, skySampler, looked, 3.0).rgb * filterParams.sky.y;
	}
	if (filterParams.sky.x > 0.5) {
		var sky = mix(filterParams.skyHorizon.rgb, filterParams.skyGround.rgb, smoothstep(0.0, 0.2, -d.y));
		if (d.y >= 0.0) { sky = mix(filterParams.skyHorizon.rgb, filterParams.skyTop.rgb, pow(d.y, 0.6)); }
		return sky * filterParams.sky.y;
	}
	return vec3<f32>(0.0);
}

fn packLight(light: vec3<f32>) -> u32 {
	let c = clamp(light, vec3<f32>(0.0), vec3<f32>(65408.0));
	let high = max(c.r, max(c.g, c.b));
	if (high < 1e-6) { return 0u; }
	var exponent = max(-16.0, floor(log2(high))) + 16.0;
	if (floor(high / exp2(exponent - 24.0) + 0.5) > 511.0) { exponent += 1.0; }
	let mantissa = vec3<u32>(min(floor(c / exp2(exponent - 24.0) + vec3<f32>(0.5)), vec3<f32>(511.0)));
	return mantissa.r | (mantissa.g << 9u) | (mantissa.b << 18u) | (u32(exponent) << 27u);
}
fn unpackLight(e: u32) -> vec3<f32> {
	return vec3<f32>(f32(e & 511u), f32((e >> 9u) & 511u), f32((e >> 18u) & 511u)) * exp2(f32(e >> 27u) - 24.0);
}

// The way to the neighbour `d` cells away, up to the first surface: 0 .. 254 for 0 .. 1.5 of it, 255 = free.
fn blocker(layer: i32, d: vec3<i32>) -> u32 {
	let way = vec3<f32>(d) * filterParams.cell.xyz;
	var nearest = 1e9;
	for (var axis = 0; axis < 3; axis++) {
		if (d[axis] == 0) { continue; }
		let face = axis * 2 + select(0, 1, d[axis] < 0);
		let depth = abs(way[axis]);
		let up = faceUp(face);
		let p = vec2<f32>(dot(way, cross(faceForward(face), up)), -dot(way, up)) / depth;
		if (max(abs(p.x), abs(p.y)) > 1.001) { continue; }
		let texel = clamp(vec2<i32>(floor((p * 0.5 + vec2<f32>(0.5)) * f32(SIZE))), vec2<i32>(0), vec2<i32>(SIZE - 1));
		let seen = abs(textureLoad(faceDistance, texel, layer + face, 0).r);
		// Depth along the face's axis: exact for walls along the box whatever texel is read.
		if (seen > 0.0) { nearest = min(nearest, seen / depth); }
	}
	if (nearest >= 1.5) { return 255u; }
	return u32(nearest * 254.0 / 1.5 + 0.5);
}

// Every invocation gathers its share of the 6 * SIZE * SIZE texels, then the shares are added up.
const LANES: u32 = 64u;
const TEXELS: u32 = 1536u;
struct ProbeShare { light: array<vec4<f32>, 6>, weights: array<f32, 6>, solid: f32, all: f32 };
var<workgroup> shares: array<ProbeShare, 64>;
var<workgroup> skies: array<u32, 6>;

@compute @workgroup_size(64)
fn cs_probe(@builtin(workgroup_id) id: vec3<u32>, @builtin(local_invocation_index) lane: u32) {
	let layer = i32(id.x) * 6;
	var light: array<vec4<f32>, 6>;  // a = visible sky
	var weights: array<f32, 6>;
	var solid = 0.0;
	var all = 0.0;
	for (var texel = lane; texel < TEXELS; texel += LANES) {
		let face = i32(texel >> 8u);
		let x = i32(texel & 15u);
		let y = i32((texel >> 4u) & 15u);
		let forward = faceForward(face);
		let up = faceUp(face);
		let right = cross(forward, up);
		let p = (vec2<f32>(f32(x), f32(y)) + vec2<f32>(0.5)) * 2.0 / f32(SIZE) - vec2<f32>(1.0);
		let lengthSq = 1.0 + dot(p, p);
		let angle = 1.0 / (lengthSq * sqrt(lengthSq));
		let d = (forward + right * p.x - up * p.y) * inverseSqrt(lengthSq);
		let distance = textureLoad(faceDistance, vec2<i32>(x, y), layer + face, 0).r;
		var radiance = vec4<f32>(0.0);
		if (distance == 0.0) {
			radiance = vec4<f32>(skyLight(d), 1.0);
		}
		else if (distance > 0.0) {
			radiance = vec4<f32>(clamp(textureLoad(faceColor, vec2<i32>(x, y), layer + face, 0).rgb, vec3<f32>(0.0), vec3<f32>(200.0)), 0.0);
		}
		else { solid += angle; }
		all += angle;
		for (var axis = 0; axis < 6; axis++) {
			let share = angle * max(dot(d, faceForward(axis)), 0.0);
			light[axis] += radiance * share;
			weights[axis] += share;
		}
	}
	shares[lane] = ProbeShare(light, weights, solid, all);
	let base = HEADER + filterParams.probes[id.x].x * 16u;
	let known = (volume[base + 14u] >> 16u) & 255u;
	workgroupBarrier();

	let blend = select(1.0, filterParams.cell.w, known == 255u);
	if (lane < 6u) {
		var sum = vec4<f32>(0.0);
		var weight = 0.0;
		for (var i = 0u; i < LANES; i++) {
			sum += shares[i].light[lane];
			weight += shares[i].weights[lane];
		}
		volume[base + lane] = packLight(mix(unpackLight(volume[base + lane]), sum.rgb / weight, blend));
		skies[lane] = u32(clamp(sum.a / weight, 0.0, 1.0) * 255.0 + 0.5);
	}
	if (lane < 7u) {
		var packed = 0u;
		for (var i = lane * 4u; i < min(lane * 4u + 4u, 27u); i++) {
			if (i == 13u) { continue; }
			let n = i32(i);
			packed |= blocker(layer, vec3<i32>(n % 3 - 1, (n / 3) % 3 - 1, n / 9 - 1)) << ((i & 3u) * 8u);
		}
		volume[base + 6u + lane] = packed;
	}
	workgroupBarrier();
	if (lane != 0u) { return; }
	for (var i = 1u; i < LANES; i++) {
		solid += shares[i].solid;
		all += shares[i].all;
	}
	volume[base + 13u] = skies[0] | (skies[1] << 8u) | (skies[2] << 16u) | (skies[3] << 24u);
	// Inside a solid object: its light must not reach the surfaces around it.
	volume[base + 14u] = skies[4] | (skies[5] << 8u) | (select(255u, 128u, solid > all * 0.25) << 16u);
}
)WGSL";

		glm::mat4 FaceView(int face, const glm::dmat3& axes) {
			static const glm::vec3 k_Forward[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
			static const glm::vec3 k_Up[6] = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
			const glm::mat3 world(axes);
			return glm::lookAtRH(glm::vec3(0.0f), world * k_Forward[face], world * k_Up[face]);
		}

		float SecondsSince(std::chrono::steady_clock::time_point time, std::chrono::steady_clock::time_point now) {
			return std::chrono::duration<float>(now - time).count();
		}

		wgpu::TextureView LayerView(const wgpu::Texture& texture, uint32_t first, uint32_t count) {
			wgpu::TextureViewDescriptor desc{};
			desc.dimension = count == 1 ? wgpu::TextureViewDimension::e2D : wgpu::TextureViewDimension::e2DArray;
			desc.baseArrayLayer = first;
			desc.arrayLayerCount = count;
			return texture.CreateView(&desc);
		}

		glm::ivec3 GridCounts(const glm::vec3& halfSize, float spacing, uint32_t budget, bool& truncated) {
			for (float cell = std::max(spacing, 0.05f);; cell *= 1.05f) {
				const glm::vec3 wanted = glm::clamp(glm::round(halfSize * 2.0f / cell), glm::vec3(1.0f), glm::vec3(4096.0f));
				if (double(wanted.x) * double(wanted.y) * double(wanted.z) <= double(budget)) return glm::ivec3(wanted);
				truncated = true;
			}
		}

		struct Candidate {
			const LightProbeVolumeComponent* Volume = nullptr;
			Scene* Owner = nullptr;
			EntityHandle Entity = entt::null;
			glm::dvec3 Center{ 0.0 };
			glm::dmat3 Axes{ 1.0 };
			glm::vec3 HalfSize{ 0.0f };
			float Distance = 0.0f;
			int Slot = -1;
		};
	}

	bool Renderer3D::GpuState::InitializeLightVolumes(wgpu::Device device) {
		wgpu::BufferDescriptor desc{};
		desc.size = k_LightVolumeBufferSize;
		desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::Storage;
		desc.label = "renderer3d-light-volumes";
		LightVolumeBuffer = device.CreateBuffer(&desc);
		return static_cast<bool>(LightVolumeBuffer);
	}

	bool Renderer3D::GpuState::EnsureLightProbeCapture(wgpu::Device device) {
		if (!LightProbePipeline) {
			if (LightVolumesAttempted || !AoModule || !AoViewLayout || !EnsureEnvironmentFilters()) return false;
			LightVolumesAttempted = true;
			wgpu::ShaderSourceWGSL source{};
			source.code = k_FilterWGSL;
			wgpu::ShaderModuleDescriptor moduleDesc{};
			moduleDesc.nextInChain = &source;
			moduleDesc.label = "renderer3d-light-probe-filter";
			wgpu::ShaderModule module = device.CreateShaderModule(&moduleDesc);
			if (!WebGPUBackend::ShaderModuleCompiled(module)) {
				FNK_CORE_WARN_TAG("Renderer3D", "The light probe shader did not compile; Light Probe Volumes have no effect");
				return false;
			}
			wgpu::BindGroupLayoutEntry entries[6] = { UniformEntry(0, sizeof(ProbeFilterUniforms), wgpu::ShaderStage::Compute) };
			for (uint32_t i = 1; i < 6; ++i) {
				entries[i].binding = i;
				entries[i].visibility = wgpu::ShaderStage::Compute;
			}
			entries[1].texture.sampleType = entries[2].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
			entries[1].texture.viewDimension = entries[2].texture.viewDimension = wgpu::TextureViewDimension::e2DArray;
			entries[3].texture.sampleType = wgpu::TextureSampleType::Float;
			entries[3].texture.viewDimension = wgpu::TextureViewDimension::Cube;
			entries[4].sampler.type = wgpu::SamplerBindingType::Filtering;
			entries[5].buffer.type = wgpu::BufferBindingType::Storage;
			LightProbeLayout = CreateLayout(device, entries, 6, "renderer3d-light-probe-bgl");
			wgpu::PipelineLayout layout = CreatePipelineLayout(device, &LightProbeLayout, 1, "renderer3d-light-probe-layout");
			LightProbeParamsBuffer = CreateUniformBuffer(device, sizeof(ProbeFilterUniforms), "renderer3d-light-probe-ubo");
			LightProbeViewBuffer = CreateUniformBuffer(device, sizeof(ProbeViewUniforms), "renderer3d-light-probe-view-ubo");
			LightProbeViewGroup = CreateUniformBindGroup(device, AoViewLayout, LightProbeViewBuffer, sizeof(ProbeViewUniforms), "renderer3d-light-probe-view-bg");
			wgpu::BufferDescriptor faces{};
			faces.size = k_FaceStride * k_MaxBatch * 6;
			faces.usage = wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::CopyDst;
			faces.label = "renderer3d-light-probe-faces";
			LightProbeFaceBuffer = device.CreateBuffer(&faces);
			if (!layout || !LightProbeParamsBuffer || !LightProbeViewGroup || !LightProbeFaceBuffer) return false;
			wgpu::ComputePipelineDescriptor desc{};
			desc.label = "renderer3d-light-probe-filter";
			desc.layout = layout;
			desc.compute.module = module;
			desc.compute.entryPoint = "cs_probe";
			++g_PipelineCreations;
			LightProbePipeline = device.CreateComputePipeline(&desc);
			if (!LightProbePipeline) return false;
		}
		if (LightProbeColor) return true;
		auto texture = [&](wgpu::TextureFormat format, uint32_t layers, const char* label) {
			wgpu::TextureDescriptor desc{};
			desc.size = { k_FaceSize, k_FaceSize, layers };
			desc.format = format;
			desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
			desc.label = label;
			return device.CreateTexture(&desc);
		};
		constexpr uint32_t k_Layers = k_MaxBatch * 6;
		LightProbeColor = texture(k_ColorFormat, k_Layers, "renderer3d-light-probe-color");
		LightProbeDistance = texture(k_DistanceFormat, k_Layers, "renderer3d-light-probe-distance");
		LightProbeNormal = texture(k_NormalFormat, 1, "renderer3d-light-probe-normal");
		LightProbeDepth = texture(k_DistanceDepthFormat, 1, "renderer3d-light-probe-depth");
		if (!LightProbeColor || !LightProbeDistance || !LightProbeNormal || !LightProbeDepth) {
			ReleaseLightProbeCapture();
			return false;
		}
		LightProbeColorArray = LayerView(LightProbeColor, 0, k_Layers);
		LightProbeDistanceArray = LayerView(LightProbeDistance, 0, k_Layers);
		LightProbeNormalView = LightProbeNormal.CreateView();
		LightProbeDepthView = LightProbeDepth.CreateView();
		for (uint32_t layer = 0; layer < k_Layers; ++layer) {
			LightProbeColorFaces.push_back(LayerView(LightProbeColor, layer, 1));
			LightProbeDistanceFaces.push_back(LayerView(LightProbeDistance, layer, 1));
		}
		return true;
	}

	void Renderer3D::GpuState::ReleaseLightProbeCapture() {
		LightProbeColor = LightProbeDistance = LightProbeNormal = LightProbeDepth = nullptr;
		LightProbeColorArray = LightProbeDistanceArray = LightProbeNormalView = LightProbeDepthView = nullptr;
		LightProbeColorFaces.clear();
		LightProbeDistanceFaces.clear();
		LightProbeGroup = nullptr;
		LightProbeGroupEnvironment = nullptr;
		LightVolumeTargets.Clear();
	}

	void Renderer3D::GpuState::WriteLightVolumes(const wgpu::Queue& queue, const glm::vec3& origin) {
		LightVolumeHeader header;
		header.Info.y = LightProbesActive && !LightVolumeViews.empty() ? 1.0f : 0.0f;
		for (const LightVolumeView& view : LightVolumeViews) {
			GpuLightVolume& out = header.Volumes[static_cast<size_t>(header.Info.x)];
			out = view.Data;
			for (int axis = 0; axis < 3; ++axis) {
				const glm::dvec3& direction = view.Axes[axis];
				out.ToLocal[axis] = glm::vec4(glm::vec3(direction), static_cast<float>(-glm::dot(direction, view.Center - glm::dvec3(origin))));
			}
			header.Info.x += 1.0f;
		}
		queue.WriteBuffer(LightVolumeBuffer, 0, &header, LightVolumeViews.empty() ? sizeof(header.Info) : sizeof(header));
	}

	uint32_t Renderer3D::GpuState::EncodeLightProbeFaces(wgpu::Device device, wgpu::CommandEncoder& encoder, const FrameUniforms& frame,
		const wgpu::BindGroup& frameGroup, const wgpu::TextureView& depth, size_t opaqueEnd, LightProbeCapture& capture) {
		FUNKE_PROFILE_SCOPE("Renderer3D.LightProbeFaces");
		const std::vector<OpaqueBatch> batches = CollectOpaqueBatches(opaqueEnd);
		std::vector<BundleDraw> color, distance;
		for (const OpaqueBatch& batch : batches) {
			wgpu::RenderPipeline pipeline;
			wgpu::BindGroup material;
			if (batch.Custom != 0) {
				const FrameCustom& custom = FrameCustoms[batch.Custom - 1];
				// The distance pass leaves out what writes no depth.
				if (!custom.Program || !custom.Program->Description.DepthWrite) continue;
				pipeline = custom.Pipeline;
				material = custom.Group;
			}
			else {
				material = FrameTextures[batch.Slot].Group;
				pipeline = GetMeshPipeline(device, k_ColorFormat, 1, false, FrameTextures[batch.Slot].DoubleSided, batch.Pass);
			}
			if (!pipeline || !material) continue;
			color.push_back({ pipeline.Get(), frameGroup.Get(), material.Get(), batch.Buffers->Vertices.Get(), batch.Buffers->Indices.Get(),
				batch.Buffers->IndexCount, batch.Count, batch.First, batch.Buffers->FirstIndex });
		}
		CollectPrepassDraws(device, batches, frameGroup, LightProbeViewGroup, true, distance);

		const uint32_t faces = static_cast<uint32_t>(capture.Positions.size()) * 6;
		std::vector<std::byte> upload(faces * k_FaceStride);
		const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.05f, capture.FarPlane);
		for (uint32_t face = 0; face < faces; ++face) {
			const glm::mat4 rotation = FaceView(static_cast<int>(face % 6), capture.Axes);
			const glm::vec3 eye = glm::vec3(capture.Positions[face / 6] - glm::dvec3(frame.WorldOrigin));
			glm::mat4 view = rotation;
			view[3] = glm::vec4(-(glm::mat3(rotation) * eye), 1.0f);
			FrameUniforms faceFrame = frame;
			faceFrame.ViewProjection = projection * view;
			faceFrame.CameraPosition = glm::vec4(glm::vec3(capture.Positions[face / 6]), frame.CameraPosition.w);
			faceFrame.RelativeCameraPosition = glm::vec4(eye, 0.0f);
			// x = 0: no occlusion image; the forward direction gives custom shaders their depth.
			faceFrame.AmbientOcclusion = glm::vec4(0.0f, -view[0][2], -view[1][2], -view[2][2]);
			const ProbeViewUniforms faceView{ faceFrame.ViewProjection, view };
			std::memcpy(upload.data() + face * k_FaceStride, &faceFrame, sizeof(faceFrame));
			std::memcpy(upload.data() + face * k_FaceStride + sizeof(faceFrame), &faceView, sizeof(faceView));
		}
		device.GetQueue().WriteBuffer(LightProbeFaceBuffer, 0, upload.data(), upload.size());

		// The faces of a probe share the scene, so each draws only the instances its own quarter of the view can hold.
		const size_t itemCount = std::min(opaqueEnd, DrawItems.size());
		std::vector<uint8_t> seenBy(itemCount);
		std::vector<BundleDraw> visible;
		const glm::mat3 toBox = glm::transpose(glm::mat3(capture.Axes));
		const glm::mat3 toBoxSize(glm::abs(toBox[0]), glm::abs(toBox[1]), glm::abs(toBox[2]));
		uint32_t issued = 0;
		auto drawFace = [&](const wgpu::RenderPassEncoder& pass, const std::vector<BundleDraw>& draws, uint32_t side,
			wgpu::TextureFormat colorFormat, wgpu::TextureFormat depthFormat) {
			visible.clear();
			for (const BundleDraw& draw : draws) {
				const uint32_t end = draw.FirstInstance + draw.InstanceCount;
				for (uint32_t i = draw.FirstInstance; i < end;) {
					if (!(seenBy[i] >> side & 1)) { ++i; continue; }
					BundleDraw run = draw;
					run.FirstInstance = i;
					// A few unseen instances cost less than another draw.
					uint32_t last = i;
					for (uint32_t next = i + 1; next < end && next - last <= 4; ++next) if (seenBy[next] >> side & 1) last = next;
					run.InstanceCount = last - i + 1;
					visible.push_back(run);
					i = last + 1;
				}
			}
			EncodeBundleDraws(DirectDrawEncoder{ pass.Get() }, { InstanceBuffer.Get(), colorFormat, depthFormat, 1 }, visible);
			issued += static_cast<uint32_t>(visible.size());
		};
		for (uint32_t face = 0; face < faces; ++face) {
			const uint32_t side = face % 6;
			if (side == 0) {
				const glm::vec3 eye = glm::vec3(capture.Positions[face / 6] - glm::dvec3(frame.WorldOrigin));
				for (size_t i = 0; i < itemCount; ++i) {
					const LightProbeBox& box = LightProbeBounds[DrawItems[i].Instance];
					seenBy[i] = std::isinf(box.Extent.x) ? 0x3F : GetCubeFacesSeeingBox(toBox * (box.Center - eye), toBoxSize * box.Extent, capture.FarPlane);
				}
			}
			encoder.CopyBufferToBuffer(LightProbeFaceBuffer, face * k_FaceStride, FrameUniformBuffer, 0, sizeof(FrameUniforms));
			encoder.CopyBufferToBuffer(LightProbeFaceBuffer, face * k_FaceStride + sizeof(FrameUniforms), LightProbeViewBuffer, 0, sizeof(ProbeViewUniforms));
			wgpu::RenderPassColorAttachment colors[2] = {};
			for (auto& attachment : colors) {
				attachment.loadOp = wgpu::LoadOp::Clear;
				attachment.storeOp = wgpu::StoreOp::Store;
				attachment.depthSlice = wgpu::kDepthSliceUndefined;
			}
			wgpu::RenderPassDepthStencilAttachment depthAttachment{};
			depthAttachment.depthLoadOp = wgpu::LoadOp::Clear;
			depthAttachment.depthClearValue = 1.0f;
			depthAttachment.depthStoreOp = wgpu::StoreOp::Discard;
			wgpu::RenderPassDescriptor desc{};
			desc.colorAttachments = colors;
			desc.depthStencilAttachment = &depthAttachment;

			colors[0].view = LightProbeDistanceFaces[face];
			colors[1].view = LightProbeNormalView;
			colors[1].storeOp = wgpu::StoreOp::Discard;
			depthAttachment.view = LightProbeDepthView;
			desc.colorAttachmentCount = 2;
			desc.label = "renderer3d-light-probe-distance";
			GpuPassTrace distanceTrace(encoder, desc);
			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
			drawFace(pass, distance, side, k_DistanceFormat, k_DistanceDepthFormat);
			pass.End();
			distanceTrace.Resolve();

			colors[0].view = LightProbeColorFaces[face];
			depthAttachment.view = depth;
			depthAttachment.stencilLoadOp = wgpu::LoadOp::Clear;
			depthAttachment.stencilStoreOp = wgpu::StoreOp::Discard;
			desc.colorAttachmentCount = 1;
			desc.label = "renderer3d-light-probe-color";
			desc.timestampWrites = nullptr;
			GpuPassTrace colorTrace(encoder, desc);
			pass = encoder.BeginRenderPass(&desc);
			drawFace(pass, color, side, k_ColorFormat, k_DepthFormat);
			pass.End();
			colorTrace.Resolve();
		}
		capture.Drawn = true;
		return issued;
	}

	bool Renderer3D::GpuState::FilterLightProbes(wgpu::Device device, const LightProbeCapture& capture, const Camera3DEnvironment& environment) {
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!encoder) return false;
		const uint32_t count = static_cast<uint32_t>(capture.Slots.size());
		if (!capture.Drawn) {
			// Nothing to draw anywhere near: only sky.
			for (uint32_t face = 0; face < count * 6; ++face) {
				wgpu::RenderPassColorAttachment color{};
				color.view = LightProbeDistanceFaces[face];
				color.loadOp = wgpu::LoadOp::Clear;
				color.storeOp = wgpu::StoreOp::Store;
				color.depthSlice = wgpu::kDepthSliceUndefined;
				wgpu::RenderPassDescriptor desc{};
				desc.label = "renderer3d-light-probe-clear";
				desc.colorAttachmentCount = 1;
				desc.colorAttachments = &color;
				encoder.BeginRenderPass(&desc).End();
			}
		}
		if (!LightProbeGroup || LightProbeGroupEnvironment != EnvironmentSpecularView.Get()) {
			wgpu::BindGroupEntry entries[6] = {};
			for (uint32_t i = 0; i < 6; ++i) entries[i].binding = i;
			entries[0].buffer = LightProbeParamsBuffer;
			entries[0].size = sizeof(ProbeFilterUniforms);
			entries[1].textureView = LightProbeColorArray;
			entries[2].textureView = LightProbeDistanceArray;
			entries[3].textureView = EnvironmentSpecularView;
			entries[4].sampler = EnvironmentSampler;
			entries[5].buffer = LightVolumeBuffer;
			entries[5].size = k_LightVolumeBufferSize;
			wgpu::BindGroupDescriptor desc{};
			desc.layout = LightProbeLayout;
			desc.entryCount = 6;
			desc.entries = entries;
			desc.label = "renderer3d-light-probe-bg";
			LightProbeGroup = device.CreateBindGroup(&desc);
			LightProbeGroupEnvironment = EnvironmentSpecularView.Get();
			if (!LightProbeGroup) return false;
		}
		// The sky light the volumes take over from shadeSurface: the environment, else the gradient's share.
		ProbeFilterUniforms params{};
		for (int axis = 0; axis < 3; ++axis) params.Axes[axis] = glm::vec4(glm::vec3(capture.Axes[axis]), 0.0f);
		params.Cell = glm::vec4(capture.Cell, capture.Blend);
		if (EnvironmentFrame.Params.x > 0.5f) {
			params.Sky = glm::vec4(2.0f, EnvironmentFrame.Params.y, EnvironmentFrame.Rotation.x, EnvironmentFrame.Rotation.y);
		}
		else if (environment.Background == CameraBackground::Skybox && environment.SkyAmbient > 0.0f) {
			params.Sky = glm::vec4(1.0f, environment.SkyAmbient, 0.0f, 0.0f);
		}
		params.SkyTop = glm::vec4(Lighting3D::SrgbToLinear(environment.SkyTop), 1.0f);
		params.SkyHorizon = glm::vec4(Lighting3D::SrgbToLinear(environment.SkyHorizon), 1.0f);
		params.SkyGround = glm::vec4(Lighting3D::SrgbToLinear(environment.SkyGround), 1.0f);
		for (uint32_t i = 0; i < count; ++i) params.Probes[i].x = capture.Slots[i];
		device.GetQueue().WriteBuffer(LightProbeParamsBuffer, 0, &params, sizeof(params));

		wgpu::ComputePassDescriptor desc{};
		desc.label = "renderer3d-light-probe-filter";
		GpuPassTrace passTrace(encoder, desc);
		wgpu::ComputePassEncoder pass = encoder.BeginComputePass(&desc);
		pass.SetPipeline(LightProbePipeline);
		pass.SetBindGroup(0, LightProbeGroup);
		pass.DispatchWorkgroups(count, 1, 1);
		pass.End();
		passTrace.Resolve();
		return true;
	}

	void Renderer3D::UpdateLightProbeVolumes(std::span<Scene* const> scenes, const Camera3DView& view) {
		GpuState& gpu = *m_Gpu;
		gpu.LightVolumeViews.clear();
		const auto volumesOf = [](Scene& scene) {
			return std::as_const(scene.GetRegistry()).view<const LightProbeVolumeComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
		};
		if (std::none_of(scenes.begin(), scenes.end(), [&](Scene* scene) {
				const auto volumes = volumesOf(*scene);
				return volumes.begin() != volumes.end();
			}) || !m_ViewOptions.Lighting || RenderApi::GetPolygonMode() == PolygonMode::Wireframe) return;
		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!device) return;
		FUNKE_PROFILE_SCOPE("Renderer3D.LightProbeVolumes");

		const glm::dvec3 camera = glm::dvec3(view.Position) + view.PositionRemainder;
		std::vector<Candidate> candidates;
		const auto collect = [&](Scene& scene, EntityHandle entity, const LightProbeVolumeComponent& volume) {
			const entt::registry& registry = scene.GetRegistry();
			if (EditorVisibility::IsHidden(registry, entity)) return;
			const glm::dmat4 world = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, entity);
			Candidate candidate;
			candidate.Volume = &volume;
			candidate.Owner = &scene;
			candidate.Entity = entity;
			candidate.Center = glm::dvec3(world[3]);
			bool valid = true;
			for (int axis = 0; axis < 3; ++axis) {
				const double length = glm::length(glm::dvec3(world[axis]));
				valid = valid && length > 1e-6;
				candidate.Axes[axis] = valid ? glm::dvec3(world[axis]) / length : glm::dvec3(0.0);
				candidate.HalfSize[axis] = std::max(volume.BoxSize[axis], 0.0f) * 0.5f * static_cast<float>(length);
				valid = valid && candidate.HalfSize[axis] > 1e-3f;
			}
			if (!valid) return;
			const glm::dvec3 local = glm::transpose(candidate.Axes) * (camera - candidate.Center);
			candidate.Distance = static_cast<float>(glm::length(glm::max(glm::abs(local) - glm::dvec3(candidate.HalfSize), glm::dvec3(0.0))));
			candidates.push_back(candidate);
		};
		for (Scene* scene : scenes) {
			const auto volumes = volumesOf(*scene);
			for (EntityHandle entity : volumes) collect(*scene, entity, volumes.get<const LightProbeVolumeComponent>(entity));
		}
		if (candidates.empty()) return;
		std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.Distance < b.Distance; });
		if (candidates.size() > k_MaxLightVolumes) candidates.resize(k_MaxLightVolumes);

		const auto now = std::chrono::steady_clock::now();
		const int frame = Time::GetFrameCount();
		std::array<bool, k_MaxLightVolumes> taken{};
		// The boxes that need the fewest probes get theirs, the others share what is left.
		bool truncated = false;
		std::vector<glm::ivec3> counts(candidates.size());
		std::vector<std::pair<uint32_t, size_t>> needs;
		for (size_t c = 0; c < candidates.size(); ++c) {
			bool limited = false;
			counts[c] = GridCounts(candidates[c].HalfSize, candidates[c].Volume->ProbeSpacing, k_MaxLightProbes, limited);
			truncated = truncated || limited;
			needs.emplace_back(static_cast<uint32_t>(counts[c].x * counts[c].y * counts[c].z), c);
		}
		std::sort(needs.begin(), needs.end());
		uint32_t left = k_MaxLightProbes;
		for (size_t n = 0; n < needs.size(); ++n) {
			const auto [need, c] = needs[n];
			const uint32_t share = left / static_cast<uint32_t>(needs.size() - n);
			if (need > share) counts[c] = GridCounts(candidates[c].HalfSize, candidates[c].Volume->ProbeSpacing, share, truncated);
			left -= static_cast<uint32_t>(counts[c].x * counts[c].y * counts[c].z);
		}
		for (size_t c = 0; c < candidates.size(); ++c) {
			Candidate& candidate = candidates[c];
			for (size_t i = 0; i < gpu.LightVolumes.size(); ++i) {
				const auto& entry = gpu.LightVolumes[i];
				if (entry.Used && entry.Owner == candidate.Owner
					&& entry.SceneId == static_cast<uint64_t>(candidate.Owner->GetSceneId()) && entry.Entity == candidate.Entity
					&& entry.Counts == counts[c] && glm::length(entry.HalfSize - candidate.HalfSize) < 1e-4f) {
					candidate.Slot = static_cast<int>(i);
					taken[i] = true;
				}
			}
		}
		if (truncated && !gpu.LightVolumesTruncated) {
			FNK_CORE_WARN_TAG("Renderer3D", "Light Probe Volumes in view need more than {} probes; their spacing was widened to fit", k_MaxLightProbes);
		}
		gpu.LightVolumesTruncated = truncated;

		for (size_t c = 0; c < candidates.size(); ++c) {
			Candidate& candidate = candidates[c];
			if (candidate.Slot >= 0) continue;
			const uint32_t needed = static_cast<uint32_t>(counts[c].x * counts[c].y * counts[c].z);
			// Entries this view does not use make room, the one unused longest first.
			for (;;) {
				int slot = -1;
				uint32_t first = 0;
				for (size_t i = 0; i < gpu.LightVolumes.size(); ++i) if (!gpu.LightVolumes[i].Used) slot = static_cast<int>(i);
				for (bool moved = true; moved;) {
					moved = false;
					for (const auto& entry : gpu.LightVolumes) {
						if (entry.Used && first < entry.FirstProbe + entry.ProbeCount && entry.FirstProbe < first + needed) {
							first = entry.FirstProbe + entry.ProbeCount;
							moved = true;
						}
					}
				}
				if (slot >= 0 && first + needed <= k_MaxLightProbes) {
					auto& entry = gpu.LightVolumes[slot];
					entry = {};
					entry.Used = true;
					entry.Owner = candidate.Owner;
					entry.SceneId = static_cast<uint64_t>(candidate.Owner->GetSceneId());
					entry.Entity = candidate.Entity;
					entry.Center = entry.LastCenter = candidate.Center;
					entry.Axes = entry.LastAxes = candidate.Axes;
					entry.HalfSize = candidate.HalfSize;
					entry.Counts = counts[c];
					entry.FirstProbe = first;
					entry.ProbeCount = needed;
					entry.RoundsLeft = k_SettleRounds;
					entry.FirstSeen = entry.RoundStarted = now;
					entry.Request = candidate.Volume->CaptureRequest;
					entry.LayerMask = candidate.Volume->LayerMask;
					entry.TextureRevision = WebGPUBackend::GetTextureRevision();
					entry.MeshCount = gpu.CustomMeshes.size();
					entry.CaptureDistance = candidate.Volume->CaptureDistance;
					if (gpu.RestoreLightVolume(device, entry, entry.CaptureDistance)) {
						entry.RoundsLeft = 0;
						entry.Settled = true;
						// Textures and meshes that finish loading later were already there for the bake.
						entry.FirstSeen = now - std::chrono::seconds(static_cast<int>(k_SettleSeconds) + 1);
					}
					// Unknown probes give no light.
					else if (wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder()) {
						encoder.ClearBuffer(gpu.LightVolumeBuffer, sizeof(LightVolumeHeader) + uint64_t(first) * k_LightProbeWords * 4,
							uint64_t(needed) * k_LightProbeWords * 4);
					}
					candidate.Slot = slot;
					taken[slot] = true;
					break;
				}
				int oldest = -1;
				for (size_t i = 0; i < gpu.LightVolumes.size(); ++i) {
					if (!gpu.LightVolumes[i].Used || taken[i]) continue;
					if (oldest < 0 || gpu.LightVolumes[i].LastFrame < gpu.LightVolumes[oldest].LastFrame) oldest = static_cast<int>(i);
				}
				if (oldest < 0) break;
				gpu.LightVolumes[oldest] = {};
			}
		}

		// Later volumes cover earlier ones: low priority first, then the larger boxes. Set before the capture, whose
		// surfaces are lit by what is known so far.
		std::vector<const Candidate*> order;
		for (const Candidate& candidate : candidates) if (candidate.Slot >= 0) order.push_back(&candidate);
		std::stable_sort(order.begin(), order.end(), [](const Candidate* a, const Candidate* b) {
			if (a->Volume->Priority != b->Volume->Priority) return a->Volume->Priority < b->Volume->Priority;
			return a->HalfSize.x * a->HalfSize.y * a->HalfSize.z > b->HalfSize.x * b->HalfSize.y * b->HalfSize.z;
		});

		const Candidate* due = nullptr;
		bool idle = true;
		for (const Candidate& candidate : candidates) {
			if (candidate.Slot < 0) continue;
			auto& entry = gpu.LightVolumes[candidate.Slot];
			auto moved = [&](const glm::dvec3& center, const glm::dmat3& axes) {
				return glm::length(candidate.Center - center) > 1e-3 || glm::length(candidate.Axes[0] - axes[0]) + glm::length(candidate.Axes[1] - axes[1]) > 1e-4;
			};
			const bool rests = !moved(entry.LastCenter, entry.LastAxes);
			entry.LastCenter = candidate.Center;
			entry.LastAxes = candidate.Axes;
			entry.LastFrame = frame;
			const float age = SecondsSince(entry.RoundStarted, now);
			const bool loaded = age > k_SettleDelay && SecondsSince(entry.FirstSeen, now) < k_SettleSeconds
				&& (entry.TextureRevision != WebGPUBackend::GetTextureRevision() || entry.MeshCount != gpu.CustomMeshes.size());
			const bool shifted = rests && moved(entry.Center, entry.Axes);
			if (loaded || shifted || entry.Request != candidate.Volume->CaptureRequest || entry.LayerMask != candidate.Volume->LayerMask) {
				entry.Request = candidate.Volume->CaptureRequest;
				entry.LayerMask = candidate.Volume->LayerMask;
				entry.TextureRevision = WebGPUBackend::GetTextureRevision();
				entry.MeshCount = gpu.CustomMeshes.size();
				entry.Center = candidate.Center;
				entry.Axes = candidate.Axes;
				entry.RoundsLeft = k_SettleRounds;
				entry.RoundStarted = now;
				// Otherwise the rounds go on from here: a game may ask every frame while the sun moves.
				if (shifted) entry.NextProbe = 0;
			}
			const float interval = candidate.Volume->RefreshInterval;
			if (entry.RoundsLeft == 0 && interval > 0.0f && age >= interval) {
				entry.RoundsLeft = 1;
				entry.RoundStarted = now;
			}
			if (entry.RoundsLeft > 0 && (!due || (!entry.Settled && gpu.LightVolumes[due->Slot].Settled))) due = &candidate;
			idle = idle && entry.RoundsLeft == 0 && interval <= 0.0f && SecondsSince(entry.FirstSeen, now) >= k_SettleSeconds;
		}

		for (const Candidate* candidate : order) {
			const auto& entry = gpu.LightVolumes[candidate->Slot];
			GpuState::LightVolumeView& out = gpu.LightVolumeViews.emplace_back();
			out.Center = entry.Center;
			out.Axes = entry.Axes;
			out.Data.Grid = glm::vec4(glm::vec3(entry.Counts), static_cast<float>(entry.FirstProbe));
			out.Data.Box = glm::vec4(entry.HalfSize, std::max(candidate->Volume->BlendDistance, 1e-3f));
			out.Data.Params.x = std::max(candidate->Volume->Intensity, 0.0f);
		}
		FUNKE_PROFILE_VALUE("Renderer3D.LightProbeVolumes", float(order.size()));

		if (!due) {
			if (idle && gpu.LightProbeColor) gpu.ReleaseLightProbeCapture();
			return;
		}
		auto& entry = gpu.LightVolumes[due->Slot];
		if (gpu.LightVolumeStepFrame == frame && entry.Settled) return;
		if (!gpu.EnsureLightProbeCapture(device)) return;
		const auto caller = WebGPUBackend::BeginRenderToCurrentTarget(true);
		Framebuffer* target = caller.Valid
			? gpu.LightVolumeTargets.Acquire({ static_cast<int>(k_FaceSize), static_cast<int>(k_FaceSize), TextureFormat::RGBA16F, 1, true }) : nullptr;
		if (!target) return;
		uint32_t vx = 0, vy = 0, vw = caller.Width, vh = caller.Height;
		if (!WebGPUBackend::GetCachedViewport(vx, vy, vw, vh)) {
			vx = vy = 0;
			vw = caller.Width;
			vh = caller.Height;
		}

		LightProbeCapture capture;
		capture.Axes = entry.Axes;
		capture.Cell = entry.HalfSize * 2.0f / glm::vec3(entry.Counts);
		capture.FarPlane = std::clamp(due->Volume->CaptureDistance, 1.0f, 10000.0f);
		capture.Reach = glm::length(entry.HalfSize) + capture.FarPlane;
		const bool refresh = entry.Settled && entry.RoundsLeft == 1 && due->Volume->RefreshInterval > 0.0f;
		capture.Blend = refresh ? k_RefreshBlend : 1.0f;
		const uint32_t batch = std::min(entry.Settled ? static_cast<uint32_t>(std::clamp(due->Volume->ProbesPerFrame, 1, static_cast<int>(k_MaxBatch)))
			: k_FirstBatch, entry.ProbeCount - entry.NextProbe);
		for (uint32_t i = entry.NextProbe; i < entry.NextProbe + batch; ++i) {
			const glm::ivec3 cell(static_cast<int>(i) % entry.Counts.x, static_cast<int>(i) / entry.Counts.x % entry.Counts.y,
				static_cast<int>(i) / (entry.Counts.x * entry.Counts.y));
			capture.Positions.push_back(entry.Center + entry.Axes * glm::dvec3((glm::vec3(cell) + 0.5f) * capture.Cell - entry.HalfSize));
			capture.Slots.push_back(entry.FirstProbe + i);
		}

		Camera3DView eye;
		eye.Position = glm::vec3(entry.Center);
		eye.PositionRemainder = entry.Center - glm::dvec3(eye.Position);
		eye.View = glm::translate(glm::mat4(1.0f), -eye.Position);
		eye.Projection = glm::orthoRH_ZO(-capture.Reach, capture.Reach, -capture.Reach, capture.Reach, -capture.Reach, capture.Reach);
		eye.Environment = view.Environment;
		eye.Environment.FogEnabled = false;
		eye.LodViewId = k_ProbeLodView;

		const auto saved = WebGPUBackend::SaveBoundTarget();
		RenderApi::BindFramebuffer(*target);
		RenderApi::SetViewport(0, 0, k_FaceSize, k_FaceSize);
		gpu.MirrorPassActive = gpu.ProbeCaptureActive = gpu.LightProbesActive = true;
		gpu.SwapMirrorHistory();
		gpu.ReflectionShadows.Valid = false;
		const MirrorPass pass{ &eye, entry.LayerMask, true, &capture };
		Scene* const drawn[] = { due->Owner };
		RenderMeshes(drawn, eye, &pass);
		gpu.ReflectionShadows.Valid = false;
		gpu.SwapMirrorHistory();
		gpu.MirrorPassActive = gpu.ProbeCaptureActive = gpu.LightProbesActive = false;
		const bool filtered = gpu.FilterLightProbes(device, capture, view.Environment);
		// Another batch in this submit would overwrite the queued uniforms.
		WebGPUBackend::FlushCommands();
		WebGPUBackend::RestoreBoundTarget(saved);
		RenderApi::SetViewport(static_cast<int>(vx), static_cast<int>(vy), static_cast<int>(vw), static_cast<int>(vh));
		gpu.LightVolumeStepFrame = frame;
		if (!filtered) return;
		entry.NextProbe += batch;
		if (entry.NextProbe >= entry.ProbeCount) {
			entry.NextProbe = 0;
			--entry.RoundsLeft;
			entry.Settled = true;
		}
	}
} // namespace Funke

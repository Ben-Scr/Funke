#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ReflectionProbeComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Time.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Shaders/EnvironmentLighting.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <string>

// Local reflection probes: RenderScene draws the scene six times from a ReflectionProbe into a linear cube, filters it
// with the environment's GGX kernels into the probe's layer of a cube array and lists the nearest probes for the mesh
// shaders. A probe's first capture runs at once, one probe per view pass; repeats draw one face per frame.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
#if defined(__ANDROID__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
		constexpr uint32_t k_FaceSize = 128;
#else
		constexpr uint32_t k_FaceSize = 256;
#endif
		// 256 .. 8 (128 .. 4), roughness 0 .. 1.
		constexpr uint32_t k_SpecularMips = 6;
		constexpr uint32_t k_SpecularSamples = 64;
		// Faces draw at twice the size and are averaged down.
		constexpr uint32_t k_TargetSize = k_FaceSize * 2;
		constexpr wgpu::TextureFormat k_Format = wgpu::TextureFormat::RGBA16Float;
		constexpr uint64_t k_ProbeLodView = 0x5245464C50524F42ull;
		// Textures and meshes that finish loading this soon after a probe was first seen repeat its capture.
		constexpr float k_SettleSeconds = 10.0f;
		constexpr float k_SettleDelay = 0.3f;

		constexpr uint32_t SourceMips() {
			uint32_t mips = 1;
			for (uint32_t size = k_FaceSize; size > 1; size /= 2) ++mips;
			return mips;
		}

		// The camera image of a face (up = the face's top) is the cube face mirrored left-right.
		constexpr const char* k_ProbeFaceWGSL = R"WGSL(
@group(0) @binding(0) var faceSource: texture_2d_array<f32>;
@group(0) @binding(1) var faceOutput: texture_storage_2d_array<rgba16float, write>;

@compute @workgroup_size(8, 8, 1)
fn cs_face(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = textureDimensions(faceOutput).x;
	if (id.x >= size || id.y >= size) { return; }
	let p = vec2<i32>(i32(size - 1u - id.x), i32(id.y)) * 2;
	let sum = textureLoad(faceSource, p, 0, 0) + textureLoad(faceSource, p + vec2<i32>(1, 0), 0, 0)
		+ textureLoad(faceSource, p + vec2<i32>(0, 1), 0, 0) + textureLoad(faceSource, p + vec2<i32>(1, 1), 0, 0);
	textureStore(faceOutput, id.xy, 0, vec4<f32>(clamp(sum.rgb * 0.25, vec3<f32>(0.0), vec3<f32>(1000.0)), 1.0));
}
)WGSL";

		wgpu::TextureView CreateView(const wgpu::Texture& texture, wgpu::TextureViewDimension dimension, uint32_t mip, uint32_t mipCount,
			uint32_t layer, uint32_t layerCount) {
			wgpu::TextureViewDescriptor desc{};
			desc.format = k_Format;
			desc.dimension = dimension;
			desc.baseMipLevel = mip;
			desc.mipLevelCount = mipCount;
			desc.baseArrayLayer = layer;
			desc.arrayLayerCount = layerCount;
			return texture.CreateView(&desc);
		}

		wgpu::BindGroup CreateGroup(wgpu::Device device, const wgpu::BindGroupLayout& layout, const wgpu::BindGroupEntry* entries, size_t count,
			const char* label) {
			wgpu::BindGroupDescriptor desc{};
			desc.layout = layout;
			desc.entryCount = count;
			desc.entries = entries;
			desc.label = label;
			return device.CreateBindGroup(&desc);
		}

		glm::mat4 FaceRotation(int face) {
			static const glm::vec3 k_Forward[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
			static const glm::vec3 k_Up[6] = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
			return glm::lookAtRH(glm::vec3(0.0f), k_Forward[face], k_Up[face]);
		}

		float SecondsSince(std::chrono::steady_clock::time_point time, std::chrono::steady_clock::time_point now) {
			return std::chrono::duration<float>(now - time).count();
		}

		struct Candidate {
			const ReflectionProbeComponent* Probe = nullptr;
			Scene* Owner = nullptr;
			EntityHandle Entity = entt::null;
			glm::dvec3 Position{ 0.0 };
			glm::dmat3 Axes{ 1.0 };
			glm::dvec3 Center{ 0.0 };
			glm::vec3 HalfSize{ 0.0f };
			float Distance = 0.0f;  // from the camera to the box
			int Slot = -1;
		};
	}

	bool Renderer3D::GpuState::InitializeReflectionProbes(wgpu::Device device) {
		wgpu::TextureDescriptor desc{};
		desc.size = { 1, 1, 6 };
		desc.format = k_Format;
		desc.usage = wgpu::TextureUsage::TextureBinding;
		desc.label = "renderer3d-probe-dummy";
		ReflectionProbeDummy = device.CreateTexture(&desc);
		ReflectionProbeDummyView = ReflectionProbeDummy
			? CreateView(ReflectionProbeDummy, wgpu::TextureViewDimension::CubeArray, 0, 1, 0, 6) : nullptr;
		ReflectionProbeView = nullptr;
		return static_cast<bool>(ReflectionProbeDummyView);
	}

	bool Renderer3D::GpuState::EnsureReflectionProbeCubes(wgpu::Device device, uint32_t count) {
		if (count <= ReflectionProbeCapacity) return true;
		uint32_t capacity = std::max(ReflectionProbeCapacity, 1u);
		while (capacity < count) capacity *= 2;
		wgpu::TextureDescriptor desc{};
		desc.format = k_Format;
		desc.size = { k_FaceSize, k_FaceSize, capacity * 6 };
		desc.mipLevelCount = k_SpecularMips;
		desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::StorageBinding | wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::CopySrc;
		desc.label = "renderer3d-probes";
		wgpu::Texture grown = device.CreateTexture(&desc);
		wgpu::TextureView view = grown ? CreateView(grown, wgpu::TextureViewDimension::CubeArray, 0, k_SpecularMips, 0, capacity * 6) : nullptr;
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!view || !encoder) return false;
		if (ReflectionProbeCubes) {
			for (uint32_t mip = 0; mip < k_SpecularMips; ++mip) {
				wgpu::TexelCopyTextureInfo source{}, destination{};
				source.texture = ReflectionProbeCubes;
				destination.texture = grown;
				source.mipLevel = destination.mipLevel = mip;
				const wgpu::Extent3D extent{ k_FaceSize >> mip, k_FaceSize >> mip, ReflectionProbeCapacity * 6 };
				encoder.CopyTextureToTexture(&source, &destination, &extent);
			}
		}
		ReflectionProbeCubes = grown;
		ReflectionProbeView = view;
		ReflectionProbeCapacity = capacity;
		return true;
	}

	bool Renderer3D::GpuState::EnsureReflectionProbeSource(wgpu::Device device) {
		if (ReflectionProbeSource) return true;
		if (!EnsureEnvironmentFilters()) return false;
		if (!ReflectionProbeFacePipeline) {
			wgpu::ShaderSourceWGSL source{};
			source.code = k_ProbeFaceWGSL;
			wgpu::ShaderModuleDescriptor moduleDesc{};
			moduleDesc.nextInChain = &source;
			moduleDesc.label = "renderer3d-probe-face";
			wgpu::ShaderModule module = device.CreateShaderModule(&moduleDesc);
			wgpu::PipelineLayout layout = CreatePipelineLayout(device, &EnvironmentDownsampleLayout, 1, "renderer3d-probe-face");
			if (!layout || !WebGPUBackend::ShaderModuleCompiled(module)) return false;
			wgpu::ComputePipelineDescriptor desc{};
			desc.label = "renderer3d-probe-face";
			desc.layout = layout;
			desc.compute.module = module;
			desc.compute.entryPoint = "cs_face";
			++g_PipelineCreations;
			ReflectionProbeFacePipeline = device.CreateComputePipeline(&desc);
			if (!ReflectionProbeFacePipeline) return false;
			ReflectionProbeFilterBuffers.clear();
			for (uint32_t mip = 1; mip < k_SpecularMips; ++mip) {
				const glm::vec4 filter(static_cast<float>(mip) / static_cast<float>(k_SpecularMips - 1), static_cast<float>(k_FaceSize),
					static_cast<float>(k_SpecularSamples), static_cast<float>(k_FaceSize >> mip));
				ReflectionProbeFilterBuffers.push_back(CreateBufferWithData(device, wgpu::BufferUsage::Uniform, &filter, sizeof(filter),
					"renderer3d-probe-filter-ubo"));
			}
		}
		wgpu::TextureDescriptor desc{};
		desc.format = k_Format;
		desc.size = { k_FaceSize, k_FaceSize, 6 };
		desc.mipLevelCount = SourceMips();
		desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::StorageBinding | wgpu::TextureUsage::CopySrc;
		desc.label = "renderer3d-probe-source";
		wgpu::Texture texture = device.CreateTexture(&desc);
		if (!texture) return false;
		using Dimension = wgpu::TextureViewDimension;
		ReflectionProbeSourceCube = CreateView(texture, Dimension::Cube, 0, SourceMips(), 0, 6);
		for (uint32_t face = 0; face < 6; ++face) ReflectionProbeSourceFaces[face] = CreateView(texture, Dimension::e2DArray, 0, 1, face, 1);
		ReflectionProbeDownsampleGroups.clear();
		for (uint32_t mip = 1; mip < SourceMips(); ++mip) {
			const wgpu::BindGroupEntry entries[2] = {
				{ .binding = 0, .textureView = CreateView(texture, Dimension::e2DArray, mip - 1, 1, 0, 6) },
				{ .binding = 1, .textureView = CreateView(texture, Dimension::e2DArray, mip, 1, 0, 6) },
			};
			ReflectionProbeDownsampleGroups.push_back(CreateGroup(device, EnvironmentDownsampleLayout, entries, 2, "renderer3d-probe-downsample-bg"));
		}
		ReflectionProbeSource = texture;
		return true;
	}

	void Renderer3D::GpuState::ReleaseReflectionProbeSource() {
		ReflectionProbeSource = nullptr;
		ReflectionProbeSourceCube = nullptr;
		ReflectionProbeSourceFaces.fill(nullptr);
		ReflectionProbeDownsampleGroups.clear();
		ReflectionProbeTargets.Clear();
		ReflectionProbeBusy = -1;
	}

	bool Renderer3D::GpuState::FilterReflectionProbe(wgpu::Device device, uint32_t index) {
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!encoder) return false;
		std::array<wgpu::BindGroup, k_SpecularMips> specular;
		for (uint32_t mip = 1; mip < k_SpecularMips; ++mip) {
			const wgpu::BindGroupEntry entries[4] = {
				{ .binding = 0, .textureView = ReflectionProbeSourceCube },
				{ .binding = 1, .sampler = EnvironmentSampler },
				{ .binding = 2, .textureView = CreateView(ReflectionProbeCubes, wgpu::TextureViewDimension::e2DArray, mip, 1, index * 6, 6) },
				{ .binding = 3, .buffer = ReflectionProbeFilterBuffers[mip - 1], .size = sizeof(glm::vec4) },
			};
			specular[mip] = CreateGroup(device, EnvironmentConvolveLayout, entries, 4, "renderer3d-probe-specular-bg");
			if (!specular[mip]) return false;
		}
		auto groups = [](uint32_t size) { return (size + 7) / 8; };
		wgpu::ComputePassDescriptor passDesc{};
		passDesc.label = "renderer3d-probe-filter";
		GpuPassTrace passTrace(encoder, passDesc);
		wgpu::ComputePassEncoder pass = encoder.BeginComputePass(&passDesc);
		pass.SetPipeline(EnvironmentDownsamplePipeline);
		for (uint32_t mip = 1; mip < SourceMips(); ++mip) {
			pass.SetBindGroup(0, ReflectionProbeDownsampleGroups[mip - 1]);
			pass.DispatchWorkgroups(groups(k_FaceSize >> mip), groups(k_FaceSize >> mip), 6);
		}
		pass.SetPipeline(EnvironmentSpecularPipeline);
		for (uint32_t mip = 1; mip < k_SpecularMips; ++mip) {
			pass.SetBindGroup(0, specular[mip]);
			pass.DispatchWorkgroups(groups(k_FaceSize >> mip), groups(k_FaceSize >> mip), 6);
		}
		pass.End();
		passTrace.Resolve();

		wgpu::TexelCopyTextureInfo source{}, destination{};
		source.texture = ReflectionProbeSource;
		destination.texture = ReflectionProbeCubes;
		destination.origin = { 0, 0, index * 6 };
		const wgpu::Extent3D extent{ k_FaceSize, k_FaceSize, 6 };
		encoder.CopyTextureToTexture(&source, &destination, &extent);
		return true;
	}

	void Renderer3D::CaptureReflectionProbeFace(Scene& scene, const Camera3DView& view, const glm::dvec3& position, uint64_t layerMask, int face) {
		GpuState& gpu = *m_Gpu;
		wgpu::Device device = WebGPUBackend::GetDevice();
		Framebuffer* target = gpu.ReflectionProbeTargets.Acquire({ static_cast<int>(k_TargetSize), static_cast<int>(k_TargetSize), TextureFormat::RGBA16F, 1, true });
		if (!target) return;
		const auto look = WebGPUBackend::LookupFramebufferByFboId(target->GetBackendId());
		if (!look.Valid || !look.ColorTexture) return;

		Camera3DView eye;
		eye.Position = glm::vec3(position);
		eye.PositionRemainder = position - glm::dvec3(eye.Position);
		eye.View = FaceRotation(face);
		eye.View[3] = glm::vec4(-(glm::mat3(eye.View) * eye.Position), 1.0f);
		eye.Projection = glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.05f, 1000.0f);
		eye.Environment = view.Environment;
		// The reflecting surface gets the view's fog itself.
		eye.Environment.FogEnabled = false;
		eye.LodViewId = k_ProbeLodView;

		const Color clear = eye.Environment.ClearColor;
		const glm::vec3 linearClear = Lighting3D::SrgbToLinear(clear);
		RenderApi::BindFramebuffer(*target);
		RenderApi::SetViewport(0, 0, k_TargetSize, k_TargetSize);
		RenderApi::SetClearColor(Color(linearClear.r, linearClear.g, linearClear.b, 1.0f));
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
		RenderSky(eye, &scene);
		gpu.ReflectionShadows.Valid = false;
		const MirrorPass pass{ &eye, layerMask, true };
		Scene* const drawn[] = { &scene };
		RenderMeshes(drawn, eye, &pass);
		gpu.ReflectionShadows.Valid = false;

		const wgpu::BindGroupEntry entries[2] = {
			{ .binding = 0, .textureView = CreateView(look.ColorTexture, wgpu::TextureViewDimension::e2DArray, 0, 1, 0, 1) },
			{ .binding = 1, .textureView = gpu.ReflectionProbeSourceFaces[face] },
		};
		wgpu::BindGroup group = CreateGroup(device, gpu.EnvironmentDownsampleLayout, entries, 2, "renderer3d-probe-face-bg");
		// Submits the clear when nothing drew, and hands the finished image to the copy.
		WebGPUBackend::FlushCommands();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!group || !encoder) return;
		wgpu::ComputePassDescriptor desc{};
		desc.label = "renderer3d-probe-face";
		GpuPassTrace passTrace(encoder, desc);
		wgpu::ComputePassEncoder compute = encoder.BeginComputePass(&desc);
		compute.SetPipeline(gpu.ReflectionProbeFacePipeline);
		compute.SetBindGroup(0, group);
		compute.DispatchWorkgroups(k_FaceSize / 8, k_FaceSize / 8, 1);
		compute.End();
		passTrace.Resolve();
	}

	void Renderer3D::UpdateReflectionProbes(std::span<Scene* const> scenes, const Camera3DView& view) {
		GpuState& gpu = *m_Gpu;
		gpu.EnvironmentFrame.Params.w = 0.0f;
		const auto probesOf = [](Scene& scene) {
			return std::as_const(scene.GetRegistry()).view<const ReflectionProbeComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
		};
		if (std::none_of(scenes.begin(), scenes.end(), [&](Scene* scene) {
				const auto probes = probesOf(*scene);
				return probes.begin() != probes.end();
			}) || !m_ViewOptions.Lighting || !gpu.EnsureEnvironmentFilters()
			|| RenderApi::GetPolygonMode() == PolygonMode::Wireframe) return;
		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!device) return;
		FUNKE_PROFILE_SCOPE("Renderer3D.ReflectionProbes");

		const glm::dvec3 camera = glm::dvec3(view.Position) + view.PositionRemainder;
		std::vector<Candidate> candidates;
		const auto collect = [&](Scene& scene, EntityHandle entity, const ReflectionProbeComponent& probe) {
			const entt::registry& registry = scene.GetRegistry();
			if (EditorVisibility::IsHidden(registry, entity)) return;
			const glm::dmat4 world = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, entity);
			Candidate candidate;
			candidate.Probe = &probe;
			candidate.Owner = &scene;
			candidate.Entity = entity;
			candidate.Position = glm::dvec3(world[3]);
			candidate.Center = glm::dvec3(world * glm::dvec4(glm::dvec3(probe.BoxOffset), 1.0));
			bool valid = true;
			for (int axis = 0; axis < 3; ++axis) {
				const double length = glm::length(glm::dvec3(world[axis]));
				valid = valid && length > 1e-6;
				candidate.Axes[axis] = valid ? glm::dvec3(world[axis]) / length : glm::dvec3(0.0);
				candidate.HalfSize[axis] = std::max(probe.BoxSize[axis], 0.0f) * 0.5f * static_cast<float>(length);
				valid = valid && candidate.HalfSize[axis] > 1e-4f;
			}
			if (!valid) return;
			const glm::dvec3 local = glm::transpose(candidate.Axes) * (camera - candidate.Center);
			candidate.Distance = static_cast<float>(glm::length(glm::max(glm::abs(local) - glm::dvec3(candidate.HalfSize), glm::dvec3(0.0))));
			candidates.push_back(candidate);
		};
		for (Scene* scene : scenes) {
			const auto probes = probesOf(*scene);
			for (EntityHandle entity : probes) collect(*scene, entity, probes.get<const ReflectionProbeComponent>(entity));
		}
		if (candidates.empty()) return;
		std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.Distance < b.Distance; });
		if (candidates.size() > k_MaxReflectionProbes) candidates.resize(k_MaxReflectionProbes);

		const auto now = std::chrono::steady_clock::now();
		const int frame = Time::GetFrameCount();
		std::array<bool, k_MaxReflectionProbes> taken{};
		for (Candidate& candidate : candidates) {
			for (size_t i = 0; i < gpu.ReflectionProbes.size(); ++i) {
				const auto& entry = gpu.ReflectionProbes[i];
				if (entry.Used && entry.Owner == candidate.Owner
					&& entry.SceneId == static_cast<uint64_t>(candidate.Owner->GetSceneId()) && entry.Entity == candidate.Entity) {
					candidate.Slot = static_cast<int>(i);
					taken[i] = true;
				}
			}
		}
		for (Candidate& candidate : candidates) {
			if (candidate.Slot >= 0) continue;
			// A free slot, else the one unused longest.
			int best = -1;
			for (size_t i = 0; i < gpu.ReflectionProbes.size(); ++i) {
				if (taken[i]) continue;
				const auto& entry = gpu.ReflectionProbes[i];
				if (!entry.Used) { best = static_cast<int>(i); break; }
				if (best < 0 || entry.LastFrame < gpu.ReflectionProbes[best].LastFrame) best = static_cast<int>(i);
			}
			if (best < 0) break;
			if (gpu.ReflectionProbeBusy == best) gpu.ReflectionProbeBusy = -1;
			auto& entry = gpu.ReflectionProbes[best];
			entry = {};
			entry.Used = true;
			entry.Owner = candidate.Owner;
			entry.SceneId = static_cast<uint64_t>(candidate.Owner->GetSceneId());
			entry.Entity = candidate.Entity;
			entry.LastPosition = candidate.Position;
			entry.FirstSeen = now;
			candidate.Slot = best;
			taken[best] = true;
		}

		// What to capture now: a probe without an image first, else the running sliced capture, else the next one due.
		const Candidate* first = nullptr;
		const Candidate* sliced = nullptr;
		bool idle = true;
		for (const Candidate& candidate : candidates) {
			if (candidate.Slot < 0) continue;
			auto& entry = gpu.ReflectionProbes[candidate.Slot];
			const bool rests = glm::length(candidate.Position - entry.LastPosition) < 1e-4;
			entry.LastPosition = candidate.Position;
			entry.LastFrame = frame;
			if (!entry.Captured) {
				if (!first) first = &candidate;
				continue;
			}
			const float age = SecondsSince(entry.CapturedAt, now);
			const bool loaded = age > k_SettleDelay && SecondsSince(entry.FirstSeen, now) < k_SettleSeconds
				&& (entry.TextureRevision != WebGPUBackend::GetTextureRevision() || entry.MeshCount != gpu.CustomMeshes.size());
			const bool interval = candidate.Probe->RefreshInterval > 0.0f && age >= candidate.Probe->RefreshInterval;
			const bool due = entry.NextFace > 0 || interval || loaded || entry.Request != candidate.Probe->CaptureRequest
				|| entry.LayerMask != candidate.Probe->LayerMask || (rests && glm::length(candidate.Position - entry.Position) > 1e-3);
			if (due && (!sliced || gpu.ReflectionProbeBusy == candidate.Slot)) sliced = &candidate;
			idle = idle && !due && candidate.Probe->RefreshInterval <= 0.0f && SecondsSince(entry.FirstSeen, now) >= k_SettleSeconds;
		}
		const Candidate* capture = first ? first : gpu.ReflectionProbeStepFrame != frame ? sliced : nullptr;
		if (capture) {
			const uint32_t slot = static_cast<uint32_t>(capture->Slot);
			auto& entry = gpu.ReflectionProbes[slot];
			const auto caller = WebGPUBackend::BeginRenderToCurrentTarget(true);
			if (caller.Valid && gpu.EnsureReflectionProbeCubes(device, slot + 1) && gpu.EnsureReflectionProbeSource(device)) {
				uint32_t vx = 0, vy = 0, vw = caller.Width, vh = caller.Height;
				if (!WebGPUBackend::GetCachedViewport(vx, vy, vw, vh)) {
					vx = vy = 0;
					vw = caller.Width;
					vh = caller.Height;
				}
				const auto saved = WebGPUBackend::SaveBoundTarget();
				const Color previousClear = RenderApi::GetClearColor();
				// Another capture used the source cube in between: start over.
				if (gpu.ReflectionProbeBusy != static_cast<int>(slot)) entry.NextFace = 0;
				if (entry.NextFace == 0) {
					entry.Position = capture->Position;
					entry.Request = capture->Probe->CaptureRequest;
					entry.LayerMask = capture->Probe->LayerMask;
				}
				gpu.ReflectionProbeBusy = static_cast<int>(slot);
				gpu.MirrorPassActive = gpu.ProbeCaptureActive = true;
				gpu.SwapMirrorHistory();
				const int end = entry.Captured ? entry.NextFace + 1 : 6;
				for (int face = entry.NextFace; face < end; ++face) {
					CaptureReflectionProbeFace(*capture->Owner, view, entry.Position, entry.LayerMask, face);
				}
				gpu.SwapMirrorHistory();
				gpu.MirrorPassActive = gpu.ProbeCaptureActive = false;
				entry.NextFace = end;
				if (end == 6) {
					entry.NextFace = 0;
					gpu.ReflectionProbeBusy = -1;
					entry.Captured = gpu.FilterReflectionProbe(device, slot) || entry.Captured;
					entry.CapturedAt = now;
					entry.TextureRevision = WebGPUBackend::GetTextureRevision();
					entry.MeshCount = gpu.CustomMeshes.size();
				}
				gpu.ReflectionProbeStepFrame = frame;
				WebGPUBackend::RestoreBoundTarget(saved);
				RenderApi::SetClearColor(previousClear);
				RenderApi::SetViewport(static_cast<int>(vx), static_cast<int>(vy), static_cast<int>(vw), static_cast<int>(vh));
			}
		}
		else if (idle && gpu.ReflectionProbeSource) {
			gpu.ReleaseReflectionProbeSource();
		}

		// Later probes cover earlier ones: low priority first, then the larger boxes.
		std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
			if (a.Probe->Priority != b.Probe->Priority) return a.Probe->Priority < b.Probe->Priority;
			return a.HalfSize.x * a.HalfSize.y * a.HalfSize.z > b.HalfSize.x * b.HalfSize.y * b.HalfSize.z;
		});
		const glm::dvec3 origin(view.RenderOrigin());
		uint32_t count = 0;
		for (const Candidate& candidate : candidates) {
			if (candidate.Slot < 0 || !gpu.ReflectionProbes[candidate.Slot].Captured) continue;
			GpuReflectionProbe& out = gpu.EnvironmentFrame.Probes[count++];
			for (int axis = 0; axis < 3; ++axis) {
				const glm::dvec3& direction = candidate.Axes[axis];
				out.ToLocal[axis] = glm::vec4(glm::vec3(direction), static_cast<float>(-glm::dot(direction, candidate.Center - origin)));
				out.Capture[axis] = static_cast<float>(glm::dot(direction, candidate.Position - candidate.Center));
			}
			const float smallest = std::min({ candidate.HalfSize.x, candidate.HalfSize.y, candidate.HalfSize.z });
			out.Box = glm::vec4(candidate.HalfSize, std::clamp(candidate.Probe->BlendDistance, 0.0f, smallest));
			out.Params = glm::vec4(static_cast<float>(candidate.Slot), std::max(candidate.Probe->Intensity, 0.0f),
				candidate.Probe->BoxProjection ? 1.0f : 0.0f, static_cast<float>(k_SpecularMips - 1));
		}
		gpu.EnvironmentFrame.Params.w = static_cast<float>(count);
		FUNKE_PROFILE_VALUE("Renderer3D.ReflectionProbes", float(count));
	}
} // namespace Funke

#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/PlanarReflectionComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Time.hpp"
#include "Graphics/RenderApi.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <limits>

// Planar reflection: before the meshes of a view, each of its scenes is drawn mirrored at its first enabled
// PlanarReflection into a target of its own (sky, meshes, optionally particles). The mirrored pass shares the main
// view's lights, shadow cascades and render origin, so it draws the frame's shadow maps and the main pass skips them.
// `// @reflection` Mesh3D shaders read the image through group 3; they are left out of the mirrored pass itself.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		struct ReflectionUniforms {
			glm::vec4 Viewport{ 0.0f };
			glm::vec4 Params{ 0.0f };
		};

		// Lengyel's oblique near plane for [0, 1] depth; clipPlane is in view space, the kept side positive.
		bool MakeObliqueProjection(const glm::mat4& projection, const glm::vec4& clipPlane, glm::mat4& out) {
			const auto sign = [](float value) { return value > 0.0f ? 1.0f : value < 0.0f ? -1.0f : 0.0f; };
			const glm::vec4 corner = glm::inverse(projection) * glm::vec4(sign(clipPlane.x), sign(clipPlane.y), 1.0f, 1.0f);
			const float scale = glm::dot(clipPlane, corner);
			// The mirrored frustum lies entirely under the plane (the camera looks straight away from it).
			if (!(scale > 1e-8f) || !std::isfinite(scale)) return false;
			const glm::vec4 row = clipPlane / scale;
			out = projection;
			out[0][2] = row.x;
			out[1][2] = row.y;
			out[2][2] = row.z;
			out[3][2] = row.w;
			return true;
		}
	}

	bool Renderer3D::MakePlanarReflectionView(const Camera3DView& view, const glm::dvec3& planePoint, const glm::vec3& planeNormal,
		float clipOffset, Camera3DView& outMirror) {
		if (glm::dot(planeNormal, planeNormal) < 1e-12f) return false;
		const glm::dvec3 normal = glm::normalize(glm::dvec3(planeNormal));
		const glm::dvec3 camera = glm::dvec3(view.Position) + view.PositionRemainder;
		const double height = glm::dot(camera - planePoint, normal);
		if (!(height > 1e-4)) return false;

		const glm::dvec3 mirrored = camera - 2.0 * height * normal;
		const glm::dmat3 reflect = glm::dmat3(1.0) - 2.0 * glm::outerProduct(normal, normal);
		// Mirroring flips the handedness; flipping view x as well makes it a rotation again, so culling stays as authored.
		const glm::dmat3 flipX(glm::dvec3(-1.0, 0.0, 0.0), glm::dvec3(0.0, 1.0, 0.0), glm::dvec3(0.0, 0.0, 1.0));
		const glm::dmat3 rotation = flipX * glm::dmat3(glm::mat3(view.View)) * reflect;

		Camera3DView mirror = view;
		mirror.Position = glm::vec3(mirrored);
		mirror.PositionRemainder = mirrored - glm::dvec3(mirror.Position);
		mirror.View = glm::mat4(glm::mat3(rotation));
		mirror.View[3] = glm::vec4(glm::vec3(-(rotation * mirrored)), 1.0f);
		mirror.Outline = nullptr;

		// The clip plane in mirror view space: kept points satisfy n.x + d > 0 with the plane lowered by clipOffset.
		const glm::dvec3 clipPoint = planePoint - normal * static_cast<double>(std::max(clipOffset, 0.0f));
		const glm::dvec3 viewNormal = rotation * normal;
		const glm::vec4 clipPlane(glm::vec3(viewNormal), static_cast<float>(glm::dot(normal, mirrored - clipPoint)));
		glm::mat4 oblique;
		if (MakeObliqueProjection(view.Projection, clipPlane, oblique)) mirror.Projection = oblique;
		outMirror = mirror;
		return true;
	}

	bool Renderer3D::GpuState::InitializeReflections(wgpu::Device device) {
		wgpu::BindGroupLayoutEntry entries[3] = {};
		entries[0].binding = 0;
		entries[0].visibility = wgpu::ShaderStage::Fragment | wgpu::ShaderStage::Vertex;
		entries[0].texture.sampleType = wgpu::TextureSampleType::Float;
		entries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		entries[1].binding = 1;
		entries[1].visibility = wgpu::ShaderStage::Fragment | wgpu::ShaderStage::Vertex;
		entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
		entries[2] = UniformEntry(2, sizeof(ReflectionUniforms), wgpu::ShaderStage::Fragment | wgpu::ShaderStage::Vertex);
		ReflectionLayout = CreateLayout(device, entries, 3, "renderer3d-reflection-bgl");
		ReflectionDummyUniformBuffer = CreateUniformBuffer(device, sizeof(ReflectionUniforms), "renderer3d-reflection-dummy-ubo");

		wgpu::SamplerDescriptor sampler{};
		sampler.addressModeU = wgpu::AddressMode::ClampToEdge;
		sampler.addressModeV = wgpu::AddressMode::ClampToEdge;
		sampler.magFilter = wgpu::FilterMode::Linear;
		sampler.minFilter = wgpu::FilterMode::Linear;
		sampler.label = "renderer3d-reflection-sampler";
		ReflectionSampler = device.CreateSampler(&sampler);

		wgpu::TextureDescriptor dummy{};
		dummy.size = { 1, 1, 1 };
		dummy.format = wgpu::TextureFormat::RGBA8Unorm;
		dummy.usage = wgpu::TextureUsage::TextureBinding;
		dummy.label = "renderer3d-reflection-dummy";
		ReflectionDummy = device.CreateTexture(&dummy);
		ReflectionDummyView = ReflectionDummy ? ReflectionDummy.CreateView() : nullptr;
		if (!ReflectionLayout || !ReflectionDummyUniformBuffer || !ReflectionSampler || !ReflectionDummyView) {
			return false;
		}
		// Created zeroed: params.x = 0, so hasReflection() is false.
		wgpu::BindGroupEntry groupEntries[3] = {};
		groupEntries[0].binding = 0;
		groupEntries[0].textureView = ReflectionDummyView;
		groupEntries[1].binding = 1;
		groupEntries[1].sampler = ReflectionSampler;
		groupEntries[2].binding = 2;
		groupEntries[2].buffer = ReflectionDummyUniformBuffer;
		groupEntries[2].size = sizeof(ReflectionUniforms);
		wgpu::BindGroupDescriptor groupDesc{};
		groupDesc.label = "renderer3d-reflection-dummy-bg";
		groupDesc.layout = ReflectionLayout;
		groupDesc.entryCount = 3;
		groupDesc.entries = groupEntries;
		ReflectionDummyGroup = device.CreateBindGroup(&groupDesc);
		return static_cast<bool>(ReflectionDummyGroup);
	}

	wgpu::PipelineLayout Renderer3D::GpuState::GetCustomColorPipelineLayout(const ShaderDescription& description,
		const wgpu::BindGroupLayout& customLayout) {
		if (!customLayout) return nullptr;
		if (description.ReadsReflection) {
			// Group 2 is the scene inputs (their placeholder without `@sceneInputs`), so every pass binds the same pair.
			if (!ReflectionDummyGroup || !SceneInputsReady) return nullptr;
			wgpu::PipelineLayout& layout = ReflectionPipelineLayouts[description.GetLayoutKey()];
			if (!layout) {
				const wgpu::BindGroupLayout layouts[4] = { FrameLayout, customLayout, SceneInputLayout, ReflectionLayout };
				layout = CreatePipelineLayout(WebGPUBackend::GetDevice(), layouts, 4, "renderer3d-custom-reflection-layout");
			}
			return layout;
		}
		// Group 2 = the scene behind (Renderer3DSceneInputs.cpp); outline and pick passes bind a placeholder.
		if (description.ReadsScene) return GetSceneInputPipelineLayout(description.GetLayoutKey(), customLayout);
		wgpu::PipelineLayout& shared = CustomPipelineLayouts[description.GetLayoutKey()];
		if (!shared) {
			const wgpu::BindGroupLayout layouts[2] = { FrameLayout, customLayout };
			shared = CreatePipelineLayout(WebGPUBackend::GetDevice(), layouts, 2, "renderer3d-custom-layout");
		}
		return shared;
	}

	void Renderer3D::GpuState::ClearReflections() {
		for (PlanarReflectionSlot& slot : Reflections) {
			slot.Owner = nullptr;
			slot.View = nullptr;
		}
		ReflectionCount = 0;
	}

	uint8_t Renderer3D::GpuState::FindReflection(const Scene& scene) const {
		size_t index = 0;
		while (index < ReflectionCount && Reflections[index].Owner != &scene) ++index;
		return static_cast<uint8_t>(index);
	}

	void Renderer3D::GpuState::PrepareReflectionGroups(wgpu::Device device, bool mirrored, uint32_t targetWidth, uint32_t targetHeight) {
		if (!ReflectionDummyGroup) return;
		for (size_t i = 0; !mirrored && i < ReflectionCount; ++i) {
			FrameReflectionGroups.push_back(PrepareReflectionGroup(device, Reflections[i], targetWidth, targetHeight));
		}
		FrameReflectionGroups.push_back(ReflectionDummyGroup);
	}

	wgpu::BindGroup Renderer3D::GpuState::PrepareReflectionGroup(wgpu::Device device, PlanarReflectionSlot& slot,
		uint32_t targetWidth, uint32_t targetHeight) {
		if (!slot.UniformBuffer) slot.UniformBuffer = CreateUniformBuffer(device, sizeof(ReflectionUniforms), "renderer3d-reflection-ubo");
		if (!slot.UniformBuffer) return ReflectionDummyGroup;
		uint32_t x = 0, y = 0, width = targetWidth, height = targetHeight;
		if (!WebGPUBackend::GetCachedViewport(x, y, width, height) || width == 0 || height == 0) {
			x = y = 0;
			width = targetWidth;
			height = targetHeight;
		}
		ReflectionUniforms uniforms;
		uniforms.Viewport = glm::vec4(static_cast<float>(x), static_cast<float>(y),
			1.0f / static_cast<float>(std::max(width, 1u)), 1.0f / static_cast<float>(std::max(height, 1u)));
		uniforms.Params = glm::vec4(1.0f, slot.PlaneHeight, 0.0f, 0.0f);
		device.GetQueue().WriteBuffer(slot.UniformBuffer, 0, &uniforms, sizeof(uniforms));
		if (!slot.Group || slot.GroupView != slot.View.Get()) {
			wgpu::BindGroupEntry entries[3] = {};
			entries[0].binding = 0;
			entries[0].textureView = slot.View;
			entries[1].binding = 1;
			entries[1].sampler = ReflectionSampler;
			entries[2].binding = 2;
			entries[2].buffer = slot.UniformBuffer;
			entries[2].size = sizeof(ReflectionUniforms);
			wgpu::BindGroupDescriptor desc{};
			desc.label = "renderer3d-reflection-bg";
			desc.layout = ReflectionLayout;
			desc.entryCount = 3;
			desc.entries = entries;
			slot.Group = device.CreateBindGroup(&desc);
			slot.GroupView = slot.Group ? slot.View.Get() : nullptr;
		}
		return slot.Group ? slot.Group : ReflectionDummyGroup;
	}

	void Renderer3D::RenderPlanarReflections(std::span<Scene* const> scenes, const Camera3DView& view) {
		GpuState& gpu = *m_Gpu;
		gpu.ClearReflections();
		gpu.ReflectionShadows.Valid = false;
		if (!gpu.ReflectionDummyGroup || !m_ViewOptions.Lighting || RenderApi::GetPolygonMode() == PolygonMode::Wireframe) return;
		for (Scene* scene : scenes) {
			if (gpu.ReflectionCount < std::numeric_limits<uint8_t>::max()) RenderPlanarReflection(*scene, view);
		}
		// Images of scenes that were unloaded.
		constexpr int k_IdleFrames = 120;
		while (gpu.Reflections.size() > std::max<size_t>(gpu.ReflectionCount, 1)
			&& Time::GetFrameCount() - gpu.Reflections.back().LastFrame > k_IdleFrames) {
			gpu.Reflections.pop_back();
		}
	}

	void Renderer3D::RenderPlanarReflection(Scene& scene, const Camera3DView& view) {
		GpuState& gpu = *m_Gpu;
		const entt::registry& registry = scene.GetRegistry();
		const auto planes = registry.view<const PlanarReflectionComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
		EntityHandle planeEntity = entt::null;
		for (EntityHandle entity : planes) {
			if (EditorVisibility::IsHidden(registry, entity)) continue;
			planeEntity = entity;
			break;
		}
		if (planeEntity == entt::null) return;
		const auto& settings = planes.get<const PlanarReflectionComponent>(planeEntity);
		const glm::dmat4 world = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, planeEntity);
		Camera3DView mirror;
		if (!MakePlanarReflectionView(view, glm::dvec3(world[3]), glm::vec3(world[1]), settings.ClipOffset, mirror)) return;

		const auto caller = WebGPUBackend::BeginRenderToCurrentTarget(true);
		if (!caller.Valid) return;
		uint32_t vx = 0, vy = 0, vw = caller.Width, vh = caller.Height;
		const bool hadViewport = WebGPUBackend::GetCachedViewport(vx, vy, vw, vh);
		if (!hadViewport) {
			vx = vy = 0;
			vw = caller.Width;
			vh = caller.Height;
		}
		const float scale = std::clamp(settings.ResolutionScale, PlanarReflectionComponent::MinResolutionScale,
			PlanarReflectionComponent::MaxResolutionScale);
		const int width = std::max(1, static_cast<int>(std::lround(static_cast<float>(vw) * scale)));
		const int height = std::max(1, static_cast<int>(std::lround(static_cast<float>(vh) * scale)));
		if (gpu.Reflections.size() == gpu.ReflectionCount) gpu.Reflections.emplace_back();
		GpuState::PlanarReflectionSlot& slot = gpu.Reflections[gpu.ReflectionCount];
		Framebuffer* target = slot.Targets.Acquire({ width, height, TextureFormat::RGBA8, 1, true });
		if (!target) return;
		const auto look = WebGPUBackend::LookupFramebufferByFboId(target->GetBackendId());
		if (!look.Valid || !look.ColorView) return;

		FUNKE_PROFILE_SCOPE("Renderer3D.PlanarReflection");
		const auto saved = WebGPUBackend::SaveBoundTarget();
		const Color previousClear = RenderApi::GetClearColor();
		RenderApi::BindFramebuffer(*target);
		RenderApi::SetViewport(0, 0, width, height);
		RenderApi::SetClearColor(view.Environment.ClearColor);
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);

		gpu.MirrorPassActive = true;
		// The sky needs no clipping; its rays come from the plain projection.
		Camera3DView sky = mirror;
		sky.Projection = view.Projection;
		RenderSky(sky, &scene);
		gpu.SwapMirrorHistory();
		gpu.ReflectionShadows.Valid = false;
		const MirrorPass pass{ &view, settings.LayerMask };
		Scene* const drawn[] = { &scene };
		RenderMeshes(drawn, mirror, &pass);
		gpu.SwapMirrorHistory();
		if (settings.IncludeParticles && m_ViewOptions.Particles) RenderParticles(drawn, mirror);
		gpu.MirrorPassActive = false;

		// Submits, so the main pass cannot rewrite the uniforms this pass reads.
		WebGPUBackend::RestoreBoundTarget(saved);
		RenderApi::SetClearColor(previousClear);
		// Without a cached viewport the passes covered the whole target, which this restores.
		RenderApi::SetViewport(static_cast<int>(vx), static_cast<int>(vy), static_cast<int>(vw), static_cast<int>(vh));
		slot.Owner = &scene;
		slot.View = look.ColorView;
		slot.PlaneHeight = static_cast<float>(world[3].y);
		slot.LastFrame = Time::GetFrameCount();
		++gpu.ReflectionCount;
	}
}

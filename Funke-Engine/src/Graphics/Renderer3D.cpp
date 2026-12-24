#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Graphics/FramebufferCache.hpp"
#include "Graphics/GizmoRenderer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/SurfacePick3D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Scene/Scene.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstdlib>
#include <cstring>
#include <bit>
#include "Graphics/ImageProcessing.hpp"
#include <limits>
#include <optional>

namespace Funke {
	using namespace Renderer3DDetail;

	namespace Renderer3DDetail {
		// Every render/compute pipeline this renderer creates (custom-shader ones included); Prewarm reports and tests compare it.
		std::atomic<size_t> g_PipelineCreations = 0;
	}

	Renderer3D::Renderer3D() = default;
	Renderer3D::~Renderer3D() = default;

	void Renderer3D::SetGraphicsSettings(const GraphicsSettings& settings) {
		m_Settings = ClampGraphicsSettings(settings);
		if (m_Gpu) {
			if (wgpu::Device device = WebGPUBackend::GetDevice()) {
				m_Gpu->ApplyTextureSampling(device, m_Settings.TextureQuality, m_Settings.AnisotropicFiltering);
			}
		}
		// Indirect diffuse light draws its rays over the ambient occlusion prepass.
		if (m_Gpu && m_Settings.AmbientOcclusion == AmbientOcclusionQualityLevel::Off
			&& m_Settings.IndirectDiffuse == IndirectDiffuseQualityLevel::Off) {
			m_Gpu->ReleaseAmbientOcclusionTargets();
		}
		if (m_Gpu && m_Settings.IndirectDiffuse == IndirectDiffuseQualityLevel::Off) m_Gpu->ReleaseIndirectTargets();
		// A 4x target at 1080p holds about 65 MB of colour and depth.
		if (m_PostProcess && !m_PostProcess->Active && GetMultisampleCount(m_Settings.AntiAliasing) == 1) {
			m_PostProcess->MsaaTargets.Clear();
		}
	}

	bool Renderer3D::Initialize() {
		if (m_IsInitialized) return true;
		if (!WebGPUBackend::IsInitialized()) {
			FNK_CORE_ERROR_TAG("Renderer3D", "Initialize called before the WebGPU backend");
			return false;
		}

		m_MeshShader = std::make_unique<Shader>(std::string("FunkeAssets/Shaders/MeshShader.vs"), std::string("FunkeAssets/Shaders/MeshShader.fs"));
		m_SkyShader = std::make_unique<Shader>(std::string("FunkeAssets/Shaders/SkyShader.vs"), std::string("FunkeAssets/Shaders/SkyShader.fs"));
		m_ShadowShader = std::make_unique<Shader>(std::string("FunkeAssets/Shaders/Shadow3DShader.vs"), std::string("FunkeAssets/Shaders/Shadow3DShader.fs"));
		m_LineShader = std::make_unique<Shader>(std::string("FunkeAssets/Shaders/GizmoShader.vs"), std::string("FunkeAssets/Shaders/GizmoShader.fs"));
		auto lookup = [](const std::unique_ptr<Shader>& shader) {
			return shader->IsValid() ? WebGPUBackend::LookupShader(shader->GetHandle()) : WebGPUBackend::ShaderLookup{};
		};
		const auto meshLookup = lookup(m_MeshShader);
		const auto skyLookup = lookup(m_SkyShader);
		const auto shadowLookup = lookup(m_ShadowShader);
		const auto lineLookup = lookup(m_LineShader);
		if (!meshLookup.Valid || !skyLookup.Valid || !shadowLookup.Valid || !lineLookup.Valid) {
			FNK_CORE_ERROR_TAG("Renderer3D", "A 3D shader failed to load; 3D rendering disabled");
			m_MeshShader.reset();
			m_SkyShader.reset();
			m_ShadowShader.reset();
			m_LineShader.reset();
			return false;
		}

		wgpu::Device device = WebGPUBackend::GetDevice();
		m_Gpu = std::make_unique<GpuState>();
		GpuState& gpu = *m_Gpu;
		gpu.MeshModule = meshLookup.Module;
		gpu.SkyModule = skyLookup.Module;
		gpu.ShadowModule = shadowLookup.Module;
		gpu.LineModule = lineLookup.Module;
		// Phone GPUs keep fewer threads busy the more registers a shader could need, used or not. Desktop GPUs showed no
		// difference, so they do without the extra pipelines.
		const char* variants = std::getenv("FUNKE_TEST_MESH_VARIANTS");
		gpu.SpecializesMeshes = PipelineBatch::IsSupported() && (variants ? variants[0] == '1' : FNK_PLATFORM_MOBILE != 0);

		{
			wgpu::BindGroupLayoutEntry entries[14] = {
				UniformEntry(0, sizeof(FrameUniforms), wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment),
				UniformEntry(1, sizeof(LightUniforms), wgpu::ShaderStage::Fragment),
				{}, {},
				UniformEntry(4, sizeof(LocalShadowUniforms), wgpu::ShaderStage::Fragment),
				{}, {}, {}, {}, {},
				UniformEntry(10, sizeof(EnvironmentUniforms), wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment),
				{}, {},
				UniformEntry(13, k_LightVolumeBufferSize, wgpu::ShaderStage::Fragment),
			};
			// Screen-space indirect diffuse light: rgb = bounced light, a = view depth (Renderer3DIndirect.cpp).
			entries[11].binding = 11;
			entries[11].visibility = wgpu::ShaderStage::Fragment;
			entries[11].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
			entries[11].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			// Local reflection probes: one prefiltered specular cube each (Renderer3DReflectionProbes.cpp).
			entries[12].binding = 12;
			entries[12].visibility = wgpu::ShaderStage::Fragment;
			entries[12].texture.sampleType = wgpu::TextureSampleType::Float;
			entries[12].texture.viewDimension = wgpu::TextureViewDimension::CubeArray;
			// Image-based lighting: prefiltered specular and irradiance cubes and their sampler (Renderer3DEnvironment.cpp).
			// Custom shaders may read them in fn vertex too.
			for (uint32_t binding = 7; binding <= 8; ++binding) {
				entries[binding].binding = binding;
				entries[binding].visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
				entries[binding].texture.sampleType = wgpu::TextureSampleType::Float;
				entries[binding].texture.viewDimension = wgpu::TextureViewDimension::Cube;
			}
			entries[9].binding = 9;
			entries[9].visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
			entries[9].sampler.type = wgpu::SamplerBindingType::Filtering;
			// Screen-space ambient occlusion: rg = visibility, view depth (Renderer3DAmbientOcclusion.cpp).
			entries[6].binding = 6;
			entries[6].visibility = wgpu::ShaderStage::Fragment;
			entries[6].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
			entries[6].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[2].binding = 2;
			entries[2].visibility = wgpu::ShaderStage::Fragment;
			entries[2].texture.sampleType = wgpu::TextureSampleType::Depth;
			entries[2].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[3].binding = 3;
			entries[3].visibility = wgpu::ShaderStage::Fragment;
			entries[3].sampler.type = wgpu::SamplerBindingType::Comparison;
			entries[5].binding = 5;
			entries[5].visibility = wgpu::ShaderStage::Fragment;
			entries[5].texture.sampleType = wgpu::TextureSampleType::Depth;
			entries[5].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			if (WebGPUBackend::UsesStorageLightVolumes()) entries[13].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
			gpu.FrameLayout = CreateLayout(device, entries, 14, "renderer3d-frame-bgl");
		}
		{
			wgpu::BindGroupLayoutEntry entries[11] = {};
			for (uint32_t i = 0; i < 5; ++i) {
				entries[i * 2].binding = i * 2;
				entries[i * 2].visibility = wgpu::ShaderStage::Fragment;
				entries[i * 2].texture.sampleType = wgpu::TextureSampleType::Float;
				entries[i * 2].texture.viewDimension = wgpu::TextureViewDimension::e2D;
				entries[i * 2 + 1].binding = i * 2 + 1;
				entries[i * 2 + 1].visibility = wgpu::ShaderStage::Fragment;
				entries[i * 2 + 1].sampler.type = wgpu::SamplerBindingType::Filtering;
			}
			entries[10] = UniformEntry(10, sizeof(GpuState::MaterialUniforms), wgpu::ShaderStage::Fragment);
			gpu.MaterialLayout = CreateLayout(device, entries, 11, "renderer3d-material-bgl");
		}
		const wgpu::BindGroupLayoutEntry skyEntry = UniformEntry(0, sizeof(SkyUniforms), wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment);
		const wgpu::BindGroupLayoutEntry shadowEntry = UniformEntry(0, sizeof(glm::mat4), wgpu::ShaderStage::Vertex);
		const wgpu::BindGroupLayoutEntry lineEntry = UniformEntry(0, sizeof(glm::mat4), wgpu::ShaderStage::Vertex);
		gpu.SkyLayout = CreateLayout(device, &skyEntry, 1, "renderer3d-sky-bgl");
		gpu.ShadowLayout = CreateLayout(device, &shadowEntry, 1, "renderer3d-shadow-bgl");
		gpu.LineLayout = CreateLayout(device, &lineEntry, 1, "renderer3d-line-bgl");
		const wgpu::BindGroupLayoutEntry customShadowFrameEntry = UniformEntry(0, sizeof(FrameUniforms), wgpu::ShaderStage::Vertex);
		gpu.CustomShadowFrameLayout = CreateLayout(device, &customShadowFrameEntry, 1, "renderer3d-custom-shadow-frame-bgl");

		const wgpu::BindGroupLayout meshLayouts[2] = { gpu.FrameLayout, gpu.MaterialLayout };
		gpu.MeshPipelineLayout = CreatePipelineLayout(device, meshLayouts, 2, "renderer3d-mesh-layout");
		gpu.SkyPipelineLayout = CreatePipelineLayout(device, &gpu.SkyLayout, 1, "renderer3d-sky-layout");
		const wgpu::BindGroupLayout shadowLayouts[] = { gpu.ShadowLayout, gpu.MaterialLayout };
		gpu.DepthShadowLayout = CreatePipelineLayout(device, shadowLayouts, 1, "renderer3d-shadow-depth-layout");
		gpu.ShadowPipelineLayout = CreatePipelineLayout(device, shadowLayouts, 2, "renderer3d-shadow-layout");
		gpu.LinePipelineLayout = CreatePipelineLayout(device, &gpu.LineLayout, 1, "renderer3d-line-layout");
		gpu.WirePipelineLayout = CreatePipelineLayout(device, &gpu.FrameLayout, 1, "renderer3d-wire-layout");

		gpu.FrameUniformBuffer = CreateUniformBuffer(device, sizeof(FrameUniforms), "renderer3d-frame-ubo");
		gpu.LightBuffer = CreateUniformBuffer(device, sizeof(LightUniforms), "renderer3d-lights-ubo");
		gpu.SkyUniformBuffer = CreateUniformBuffer(device, sizeof(SkyUniforms), "renderer3d-sky-ubo");
		for (size_t i = 0; i < gpu.ShadowUniformBuffers.size(); ++i) {
			gpu.ShadowUniformBuffers[i] = CreateUniformBuffer(device, sizeof(glm::mat4), "renderer3d-shadow-ubo");
			if (i > 0) gpu.CascadeFrameBuffers[i] = CreateUniformBuffer(device, sizeof(FrameUniforms), "renderer3d-cascade-frame-ubo");
		}
		gpu.LocalShadowBuffer = CreateUniformBuffer(device, sizeof(LocalShadowUniforms), "renderer3d-local-shadows-ubo");
		for (size_t i = 0; i < k_LocalShadowTiles; ++i) {
			gpu.LocalShadowUniformBuffers[i] = CreateUniformBuffer(device, sizeof(glm::mat4), "renderer3d-local-shadow-ubo");
			gpu.LocalFrameBuffers[i] = CreateUniformBuffer(device, sizeof(FrameUniforms), "renderer3d-local-shadow-frame-ubo");
		}
		gpu.LineUniformBuffer = CreateUniformBuffer(device, sizeof(glm::mat4), "renderer3d-line-ubo");

		{
			wgpu::SamplerDescriptor desc{};
			desc.addressModeU = wgpu::AddressMode::ClampToEdge;
			desc.addressModeV = wgpu::AddressMode::ClampToEdge;
			desc.magFilter = wgpu::FilterMode::Linear;
			desc.minFilter = wgpu::FilterMode::Linear;
			desc.compare = wgpu::CompareFunction::LessEqual;
			desc.maxAnisotropy = 1;
			desc.label = "renderer3d-shadow-sampler";
			gpu.ShadowSampler = device.CreateSampler(&desc);
		}
		gpu.ApplyTextureSampling(device, m_Settings.TextureQuality, m_Settings.AnisotropicFiltering);
		gpu.PointRepeatSampler = CreateRepeatSampler(device, wgpu::FilterMode::Nearest, "renderer3d-point-repeat");
		gpu.DummyShadowTexture = gpu.CreateShadowTexture(device, 1, 1, "renderer3d-shadow-dummy");
		gpu.DummyShadowView = gpu.DummyShadowTexture ? gpu.DummyShadowTexture.CreateView() : nullptr;
		{
			wgpu::TextureDescriptor aoDummy{};
			aoDummy.size = { 1, 1, 1 };
			aoDummy.format = wgpu::TextureFormat::RG16Float;
			aoDummy.usage = wgpu::TextureUsage::TextureBinding;
			aoDummy.label = "renderer3d-ao-dummy";
			gpu.AoDummy = device.CreateTexture(&aoDummy);
			gpu.AoDummyView = gpu.AoDummy ? gpu.AoDummy.CreateView() : nullptr;
			wgpu::TextureDescriptor indirectDummy = aoDummy;
			indirectDummy.format = wgpu::TextureFormat::RGBA16Float;
			indirectDummy.label = "renderer3d-indirect-dummy";
			gpu.IndirectDummy = device.CreateTexture(&indirectDummy);
			gpu.IndirectDummyView = gpu.IndirectDummy ? gpu.IndirectDummy.CreateView() : nullptr;
			gpu.IndirectView = gpu.IndirectDummyView;
		}

		if (!gpu.MeshPipelineLayout || !gpu.SkyPipelineLayout || !gpu.ShadowPipelineLayout || !gpu.DepthShadowLayout || !gpu.LinePipelineLayout
			|| !gpu.FrameUniformBuffer || !gpu.LightBuffer || !gpu.SkyUniformBuffer || !gpu.LineUniformBuffer || !gpu.LocalShadowBuffer
			|| std::any_of(gpu.LocalShadowUniformBuffers.begin(), gpu.LocalShadowUniformBuffers.end(), [](const wgpu::Buffer& buffer) { return !buffer; })
			|| std::any_of(gpu.ShadowUniformBuffers.begin(), gpu.ShadowUniformBuffers.end(), [](const wgpu::Buffer& buffer) { return !buffer; })
			|| !gpu.ShadowSampler || !gpu.LinearRepeatSampler || !gpu.AnisotropicRepeatSampler || !gpu.PointRepeatSampler
			|| !gpu.DummyShadowView || !gpu.AoDummyView || !gpu.IndirectDummyView) {
			FNK_CORE_ERROR_TAG("Renderer3D", "Failed to create GPU layouts, buffers or samplers");
			m_Gpu.reset();
			return false;
		}
		gpu.SkyBindGroup = CreateUniformBindGroup(device, gpu.SkyLayout, gpu.SkyUniformBuffer, sizeof(SkyUniforms), "renderer3d-sky-bg");
		for (size_t i = 0; i < gpu.ShadowBindGroups.size(); ++i) {
			gpu.ShadowBindGroups[i] = CreateUniformBindGroup(device, gpu.ShadowLayout, gpu.ShadowUniformBuffers[i], sizeof(glm::mat4), "renderer3d-shadow-bg");
			const wgpu::Buffer& frameBuffer = i == 0 ? gpu.FrameUniformBuffer : gpu.CascadeFrameBuffers[i];
			if (gpu.CustomShadowFrameLayout && frameBuffer) {
				gpu.CustomShadowFrameGroups[i] = CreateUniformBindGroup(device, gpu.CustomShadowFrameLayout, frameBuffer,
					sizeof(FrameUniforms), "renderer3d-custom-shadow-frame-bg");
			}
		}
		for (size_t i = 0; i < k_LocalShadowTiles; ++i) {
			gpu.LocalShadowBindGroups[i] = CreateUniformBindGroup(device, gpu.ShadowLayout, gpu.LocalShadowUniformBuffers[i], sizeof(glm::mat4), "renderer3d-local-shadow-bg");
			if (gpu.CustomShadowFrameLayout && gpu.LocalFrameBuffers[i]) {
				gpu.LocalCustomShadowFrameGroups[i] = CreateUniformBindGroup(device, gpu.CustomShadowFrameLayout, gpu.LocalFrameBuffers[i],
					sizeof(FrameUniforms), "renderer3d-local-custom-shadow-frame-bg");
			}
		}
		gpu.LineBindGroup = CreateUniformBindGroup(device, gpu.LineLayout, gpu.LineUniformBuffer, sizeof(glm::mat4), "renderer3d-line-bg");

		m_ParticleShader = std::make_unique<Shader>(std::string("FunkeAssets/Shaders/Particle3DShader.vs"), std::string("FunkeAssets/Shaders/Particle3DShader.fs"));
		if (const auto particleLookup = lookup(m_ParticleShader); particleLookup.Valid) {
			const wgpu::BindGroupLayoutEntry particleEntry = UniformEntry(0, sizeof(ParticleFrameUniforms), wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment);
			gpu.ParticleModule = particleLookup.Module;
			gpu.ParticleLayout = CreateLayout(device, &particleEntry, 1, "renderer3d-particle-bgl");
			const wgpu::BindGroupLayout particleLayouts[2] = { gpu.ParticleLayout, gpu.MaterialLayout };
			gpu.ParticlePipelineLayout = CreatePipelineLayout(device, particleLayouts, 2, "renderer3d-particle-layout");
			gpu.ParticleUniformBuffer = CreateUniformBuffer(device, sizeof(ParticleFrameUniforms), "renderer3d-particle-ubo");
			if (gpu.ParticleLayout && gpu.ParticleUniformBuffer) {
				gpu.ParticleBindGroup = CreateUniformBindGroup(device, gpu.ParticleLayout, gpu.ParticleUniformBuffer, sizeof(ParticleFrameUniforms), "renderer3d-particle-bg");
			}
		}
		if (!gpu.ParticleBindGroup || !gpu.ParticlePipelineLayout) {
			FNK_CORE_WARN_TAG("Renderer3D", "Particle shader or resources unavailable; ParticleSystem3D will not draw");
			gpu.ParticleModule = nullptr;
		}
		else if (!gpu.InitializeParticleFx(device)) {
			FNK_CORE_WARN_TAG("Renderer3D", "Lit/soft particle resources unavailable; such particles draw unlit and hard");
		}
		if (gpu.ParticleModule) gpu.ParticleCompute = GpuParticles::Acquire(device);
		if (!gpu.InitializeSceneInputs(device)) {
			FNK_CORE_WARN_TAG("Renderer3D", "Scene input resources unavailable; @sceneInputs shaders will not draw");
		}
		if (!gpu.InitializeReflections(device)) {
			FNK_CORE_WARN_TAG("Renderer3D", "Reflection resources unavailable; @reflection shaders will not draw");
		}
		if (!gpu.InitializeAmbientOcclusion(device)) {
			FNK_CORE_WARN_TAG("Renderer3D", "Ambient occlusion resources unavailable; the setting has no effect");
		}
		else if (!gpu.InitializeIndirect(device)) {
			FNK_CORE_WARN_TAG("Renderer3D", "Indirect light resources unavailable; the setting has no effect");
		}
		if (!gpu.InitializeEnvironment(device) || !gpu.InitializeReflectionProbes(device) || !gpu.InitializeLightVolumes(device)) {
			FNK_CORE_ERROR_TAG("Renderer3D", "Failed to create the environment lighting placeholders; 3D rendering disabled");
			m_Gpu.reset();
			return false;
		}

		for (size_t i = 0; i < k_MeshTypeCount; ++i) {
			const PrimitiveMeshData data = BuildPrimitiveMesh(static_cast<PrimitiveMeshType>(i));
			auto& mesh = gpu.Meshes[i];
			mesh.Vertices = CreateBufferWithData(device, wgpu::BufferUsage::Vertex, data.Vertices.data(), data.Vertices.size() * sizeof(MeshVertex), "renderer3d-mesh-vb");
			mesh.Indices = CreateBufferWithData(device, wgpu::BufferUsage::Index, data.Indices.data(), data.Indices.size() * sizeof(uint32_t), "renderer3d-mesh-ib");
			mesh.IndexCount = static_cast<uint32_t>(data.Indices.size());
			mesh.VertexCount = static_cast<uint32_t>(data.Vertices.size());
			const std::vector<uint32_t> lines = BuildWireIndices(data.Indices);
			mesh.WireIndices = CreateBufferWithData(device, wgpu::BufferUsage::Index, lines.data(), lines.size() * sizeof(uint32_t), "renderer3d-mesh-wire-ib");
			mesh.WireIndexCount = mesh.WireIndices ? static_cast<uint32_t>(lines.size()) : 0;
			glm::vec3 boundsMin(std::numeric_limits<float>::max());
			glm::vec3 boundsMax(std::numeric_limits<float>::lowest());
			for (const MeshVertex& vertex : data.Vertices) {
				const glm::vec3 position(vertex.Position[0], vertex.Position[1], vertex.Position[2]);
				boundsMin = glm::min(boundsMin, position);
				boundsMax = glm::max(boundsMax, position);
			}
			if (data.Vertices.empty()) boundsMin = boundsMax = glm::vec3(0.0f);
			gpu.MeshBoundsMin[i] = boundsMin;
			gpu.MeshBoundsMax[i] = boundsMax;
		}

		if (!gpu.CustomBindings.Initialize("renderer3d-custom")) {
			FNK_CORE_WARN_TAG("Renderer3D", "Custom shader resources unavailable; materials with a shader draw with the standard one");
		}

		GpuState* state = m_Gpu.get();
		// Bind groups hold texture views; drop them before the view dies.
		gpu.TextureDestroyToken = TextureManager::AddDestroyListener([state](TextureHandle handle) {
			state->MaterialGroups.clear();
			std::erase_if(state->MaterialTextures, [handle](const auto& pair) { return pair.second.Handle == handle; });
		});

		m_IsInitialized = true;
		return true;
	}

	void Renderer3D::Shutdown() {
		if (m_Gpu) {
			if (m_Gpu->TextureDestroyToken != 0) TextureManager::RemoveDestroyListener(m_Gpu->TextureDestroyToken);
		}
		// Dawn objects must die before RenderApi::Shutdown.
		if (m_SurfacePick) m_SurfacePick->Release();
		if (m_PostProcess) {
			m_PostProcess->Processor.Shutdown();
			m_PostProcess->SceneTargets.Clear();
			m_PostProcess->AntiAliasTargets.Clear();
			m_PostProcess->EffectTargets.Clear();
			m_PostProcess->MsaaTargets.Clear();
			m_PostProcess.reset();
		}
		if (m_Gpu) m_Gpu->ReflectionTargets.Clear();
		if (m_Gpu) m_Gpu->ReflectionProbeTargets.Clear();
		if (m_Gpu) m_Gpu->LightVolumeTargets.Clear();
		m_Gpu.reset();
		m_MeshShader.reset();
		m_SkyShader.reset();
		m_ShadowShader.reset();
		m_LineShader.reset();
		m_ParticleShader.reset();
		m_Lines.clear();
		MaterialLibrary::Clear();
		CustomShaderLibrary::Clear();
		m_IsInitialized = false;
	}

	void Renderer3D::ShiftOrigin(const glm::dvec3& delta) {
		if (!m_Gpu) return;
		for (auto& probe : m_Gpu->ReflectionProbes) {
			probe.Position -= delta;
			probe.LastPosition -= delta;
		}
		for (auto& volume : m_Gpu->LightVolumes) {
			volume.Center -= delta;
			volume.LastCenter -= delta;
		}
		for (auto& set : m_Gpu->IndirectSets) set.HistoryOrigin = glm::vec3(glm::dvec3(set.HistoryOrigin) - delta);
	}

	size_t Renderer3D::PurgeUnusedMeshes(std::chrono::milliseconds maxIdle) {
		if (!m_Gpu) return 0;
		GpuState& gpu = *m_Gpu;
		gpu.FrameMeshes.clear();
		gpu.FrameSkinning.clear();
		gpu.FrameTextures.clear();
		gpu.FrameSubmeshes.clear();
		gpu.FrameSubmeshSlots.clear();
		const auto now = std::chrono::steady_clock::now();
		const size_t before = gpu.CustomMeshes.size() + gpu.SkinnedMeshes.size();
		gpu.LodSweep.Purge(gpu.LodHistory, now, maxIdle, [](const auto& state) { return state.LastUsed; });
		const auto lastUse = [](const auto& entry) { return entry.LastUse; };
		const size_t removedMaterials = gpu.MaterialSweep.Purge(gpu.MaterialGroups, now, maxIdle, lastUse);
		const size_t removedTextures = gpu.TextureSweep.Purge(gpu.ModelTextures, now, maxIdle, lastUse);
		if (removedTextures) gpu.MaterialGroups.clear();
		for (auto it = gpu.SkinnedMeshes.begin(); it != gpu.SkinnedMeshes.end();) {
			auto& entry = it->second;
			const bool used = std::exchange(entry.UsedSincePurge, false);
			if (!used && now - entry.LastUsed >= maxIdle) it = gpu.SkinnedMeshes.erase(it);
			else ++it;
		}
		for (auto it = gpu.CustomMeshes.begin(); it != gpu.CustomMeshes.end();) {
			auto& entry = it->second;
			const bool used = std::exchange(entry.UsedSincePurge, false);
			const bool expired = IsRuntimeMeshGuid(it->first)
				? !MeshLibrary::IsLiveRuntime(it->first) : now - entry.LastUsed >= maxIdle;
			if (!used && expired) it = gpu.CustomMeshes.erase(it);
			else ++it;
		}
		const size_t removed = before - gpu.CustomMeshes.size() - gpu.SkinnedMeshes.size();
		if (removed != 0 || removedMaterials != 0 || removedTextures != 0) {
			gpu.ResetShadowBundles();
			gpu.ColorDrawBundle.Reset();
			gpu.MirrorHistory.ColorDrawBundle.Reset();
		}
		return removed;
	}

	uint32_t Renderer3D::GetShadowMapResolution(ShadowQualityLevel quality) {
		switch (quality) {
			case ShadowQualityLevel::Low: return 1024;
			case ShadowQualityLevel::Medium: return 2048;
			case ShadowQualityLevel::High: return 4096;
			case ShadowQualityLevel::Off: break;
		}
		return 0;
	}

	namespace {
		template <typename Visit>
		void ForEachInSubtree(const entt::registry& registry, EntityHandle root, Visit&& visit) {
			std::vector<EntityHandle> stack{ root };
			while (!stack.empty()) {
				const EntityHandle entity = stack.back();
				stack.pop_back();
				if (!registry.valid(entity)) continue;
				visit(entity);
				if (const auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
					stack.insert(stack.end(), hierarchy->Children.begin(), hierarchy->Children.end());
				}
			}
		}
	}

	namespace {
		// A null root visits every renderer entity of the scene.
		template <typename Visit>
		void ForEachPrewarmEntity(const entt::registry& registry, EntityHandle root, Visit&& visit) {
			if (root != entt::null) {
				ForEachInSubtree(registry, root, visit);
				return;
			}
			for (const EntityHandle entity : registry.view<MeshRendererComponent>()) visit(entity);
			for (const EntityHandle entity : registry.view<SkinnedMeshRendererComponent>()) {
				if (!registry.any_of<MeshRendererComponent>(entity)) visit(entity);
			}
		}
	}

	size_t Renderer3D::GetPipelineCreationCount() { return g_PipelineCreations.load(); }

	size_t Renderer3D::Prewarm(Scene& scene, EntityHandle root) {
		const entt::registry& registry = scene.GetRegistry();
		if (root != entt::null && !registry.valid(root)) return 0;
		size_t renderers = 0;
		ForEachPrewarmEntity(registry, root, [&](EntityHandle entity) {
			renderers += registry.any_of<MeshRendererComponent>(entity) ? 1 : 0;
			renderers += registry.any_of<SkinnedMeshRendererComponent>(entity) ? 1 : 0;
		});
		if (renderers == 0) return 0;
		// A few frames, so every view of the scene (editor Scene and Game View, MSAA or post-processing targets) gets its variants.
		PrewarmRequest request;
		request.Owner = &scene;
		request.Root = root;
		request.ExpiresAfterFrame = Time::GetFrameCount() + 2;
		request.Renderers = renderers;
		m_Prewarms.push_back(std::move(request));
		return renderers;
	}

	void Renderer3D::RunPrewarms(Scene& scene) {
		const int frame = Time::GetFrameCount();
		// Report on completion, so the warm-up cost stays visible instead of silently moving out of the first frame.
		std::erase_if(m_Prewarms, [frame](const PrewarmRequest& request) {
			if (frame <= request.ExpiresAfterFrame) return false;
			if (request.Runs > 0) {
				FNK_CORE_INFO_TAG("Renderer3D", "Prewarm of {} renderer(s): {} pipeline(s) and {} shader program(s) created in {:.2f} ms over {} frame(s)",
					request.Renderers, request.Pipelines, request.Programs, request.Milliseconds, request.Runs);
			}
			for (const uint64_t shader : request.FailedShaders) {
				FNK_CORE_WARN_TAG("Renderer3D", "Prewarm: shader {} did not compile; its materials draw with the fallback shader", shader);
			}
			return true;
		});
		if (!m_Gpu || RenderApi::GetPolygonMode() == PolygonMode::Wireframe) return;
		if (std::none_of(m_Prewarms.begin(), m_Prewarms.end(), [&](const PrewarmRequest& r) { return r.Owner == &scene; })) return;
		FUNKE_PROFILE_SCOPE("Renderer3D.Prewarm");
		wgpu::Device device = WebGPUBackend::GetDevice();
		const auto target = WebGPUBackend::BeginRenderToCurrentTarget();
		if (!device || !target.Valid) return;
		GpuState& gpu = *m_Gpu;
		const entt::registry& registry = scene.GetRegistry();
		static const Material k_FallbackMaterial;

		std::vector<uint64_t>* failedShaders = nullptr;

		// Mirrors the per-material work of RenderMeshes' submit and its first draw.
		auto warmMaterial = [&](uint64_t materialGuid, const ImportedMeshMaterial* imported, const MeshAsset* model, uint64_t modelGuid, bool castShadows) {
			const Material* selected = imported ? &imported->Surface : MaterialLibrary::Get(materialGuid);
			const Material& material = selected ? *selected : k_FallbackMaterial;
			const bool wantsShader = material.Shader != 0 && m_ViewOptions.Lighting && m_ViewOptions.AllowsShader(material.Shader)
				&& gpu.CustomBindings.IsInitialized();
			const CustomShaderProgram* program = wantsShader ? CustomShaderGpu::GetProgram(material.Shader, ShaderTarget::Mesh3D) : nullptr;
			if (castShadows) gpu.GetShadowPipeline(device, !program && material.Surface == MaterialSurface::Opaque);
			// A shader that never compiled draws as the magenta fallback (a failed recompile keeps its last good version).
			if (program && program->IsFallback && failedShaders
				&& std::find(failedShaders->begin(), failedShaders->end(), material.Shader) == failedShaders->end()) {
				failedShaders->push_back(material.Shader);
			}
			if (program) {
				if (gpu.GetCustomPipeline(target.ColorFormat, target.SampleCount, *program) || gpu.Batch) {
					if (!gpu.Batch) gpu.CustomBindings.GetGroup(materialGuid, &material, *program);
					if (castShadows && program->Description.HasOwnShadowPass()) gpu.GetCustomShadowPipeline(*program);
				}
				return;
			}
			std::array<uint64_t, 5> textures{};
			if (imported && model) {
				const auto& images = gpu.ResolveModelTextures(modelGuid, *model);
				for (size_t i = 0; i < textures.size(); ++i) {
					const int32_t image = imported->Textures[i];
					if (image >= 0 && static_cast<size_t>(image) < images.size() && images[image]) textures[i] = images[image]->GetHandle();
				}
			}
			else {
				const uint64_t ids[] = { material.BaseColorTexture, material.NormalTexture, material.MetallicRoughnessTexture, material.EmissiveTexture, material.OcclusionTexture };
				for (size_t i = 0; i < textures.size(); ++i) {
					if (ids[i] == 0) continue;
					auto* texture = TextureManager::GetTexture(gpu.ResolveMaterialTexture(ids[i]));
					if (texture && texture->IsValid()) textures[i] = texture->GetHandle();
				}
			}
			gpu.GetMaterialBindGroup(device, textures, material);
			if (IsWeightedBlended(material)) {
				gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, true, material.DoubleSided, MeshPass::WeightedBlended);
			}
			else if (BackFacesFirst(material)) {
				gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, true, false, MeshPass::BackFaces);
				gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, true, false);
			}
			else {
				gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, material.Surface == MaterialSurface::Transparent, material.DoubleSided, ColorPass(material.Surface, textures));
			}
		};

		auto warmRenderer = [&](uint64_t materialGuid, uint64_t modelGuid, const ModelMaterialOverrides& overrides, bool castShadows) {
			const MeshAsset* asset = modelGuid != 0 ? MeshLibrary::Get(modelGuid) : nullptr;
			if (asset) {
				gpu.ResolveCustomMesh(device, modelGuid, *asset, false);
				if (asset->Skin) gpu.EnsureSkinPipeline(device);
			}
			if (!asset || asset->Submeshes.empty() || materialGuid != 0) {
				warmMaterial(materialGuid, nullptr, nullptr, 0, castShadows);
				return;
			}
			for (const auto& range : asset->Submeshes) {
				if (range.MaterialIndex >= asset->Materials.size()) continue;
				const uint64_t overrideGuid = overrides.Get(modelGuid, asset->Materials[range.MaterialIndex].Key);
				warmMaterial(overrideGuid, overrideGuid == 0 ? &asset->Materials[range.MaterialIndex] : nullptr, asset, modelGuid, castShadows);
			}
		};

		for (PrewarmRequest& request : m_Prewarms) {
			if (request.Owner != &scene) continue;
			const size_t pipelinesBefore = g_PipelineCreations.load();
			const size_t programsBefore = CustomShaderLibrary::GetCompiledCount();
			const auto start = std::chrono::steady_clock::now();
			failedShaders = &request.FailedShaders;
			size_t warmed = 0;
			auto warmAll = [&] { ForEachPrewarmEntity(registry, request.Root, [&](EntityHandle entity) {
				if (const auto* renderer = registry.try_get<MeshRendererComponent>(entity)) {
					warmRenderer(renderer->Material, renderer->CustomMesh, renderer->MaterialOverrides, renderer->CastShadows);
					++warmed;
				}
				if (const auto* renderer = registry.try_get<SkinnedMeshRendererComponent>(entity)) {
					warmRenderer(renderer->Material, renderer->Model, renderer->MaterialOverrides, renderer->CastShadows);
					++warmed;
				}
			}); };
			if (PipelineBatch::IsSupported()) {
				// Start every missing pipeline first; the second pass finds them and builds the material groups.
				PipelineBatch batch;
				gpu.Batch = &batch;
				warmAll();
				batch.Finish();
				gpu.Batch = nullptr;
				warmed = 0;
			}
			warmAll();
			failedShaders = nullptr;
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			++request.Runs;
			request.Milliseconds += ms;
			request.Pipelines += g_PipelineCreations.load() - pipelinesBefore;
			request.Programs += CustomShaderLibrary::GetCompiledCount() - programsBefore;
			LoadingDiagnostics::Record("Renderer3D.Prewarm", ms, -1, warmed);
		}
	}
} // namespace Funke

#include "pch.hpp"
#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Graphics/PostProcessing/PostProcessorInternal.hpp"
#include "Core/Log.hpp"
#include "Graphics/FramebufferCache.hpp"

namespace Funke {
	using namespace PostProcessingDetail;

	PostProcessor::PostProcessor() : m_Impl(std::make_unique<Impl>()) {}

	PostProcessor::~PostProcessor() {
		Shutdown();
	}

	bool PostProcessor::IsInitialized() const {
		return m_Impl && m_Impl->Initialized;
	}

	bool PostProcessor::Initialize() {
		if (!m_Impl) m_Impl = std::make_unique<Impl>();
		if (m_Impl->Initialized) return true;

		if (!WebGPUBackend::IsInitialized()) {
			FNK_CORE_ERROR_TAG("PostProcessor",
				"Initialize called before WebGPU backend is up");
			return false;
		}

		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!device) {
			FNK_CORE_ERROR_TAG("PostProcessor", "WebGPU device handle null");
			return false;
		}

		m_BlitShader = std::make_unique<Shader>("postblit", "postblit");
		if (!m_BlitShader->IsValid()) {
			FNK_CORE_ERROR_TAG("PostProcessor",
				"Failed to compile post-blit shader (built-in lookup miss)");
			m_BlitShader.reset();
			return false;
		}

		wgpu::BindGroupLayoutEntry bglEntries[2]{};
		bglEntries[0].binding = 0;
		bglEntries[0].visibility = wgpu::ShaderStage::Fragment;
		bglEntries[0].texture.sampleType = wgpu::TextureSampleType::Float;
		bglEntries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		bglEntries[0].texture.multisampled = false;

		bglEntries[1].binding = 1;
		bglEntries[1].visibility = wgpu::ShaderStage::Fragment;
		bglEntries[1].sampler.type = wgpu::SamplerBindingType::Filtering;

		wgpu::BindGroupLayoutDescriptor bglDesc{};
		bglDesc.label = "postprocess-blit-bgl";
		bglDesc.entryCount = 2;
		bglDesc.entries = bglEntries;
		m_Impl->BindGroupLayout = device.CreateBindGroupLayout(&bglDesc);
		if (!m_Impl->BindGroupLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreateBindGroupLayout failed");
			return false;
		}

		wgpu::PipelineLayoutDescriptor plDesc{};
		plDesc.label = "postprocess-blit-pipeline-layout";
		plDesc.bindGroupLayoutCount = 1;
		plDesc.bindGroupLayouts = &m_Impl->BindGroupLayout;
		m_Impl->PipelineLayout = device.CreatePipelineLayout(&plDesc);
		if (!m_Impl->PipelineLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreatePipelineLayout failed");
			return false;
		}
		bglEntries[1].sampler.type = wgpu::SamplerBindingType::NonFiltering;
		bglDesc.label = "postprocess-point-blit-bgl";
		m_Impl->PointBindGroupLayout = device.CreateBindGroupLayout(&bglDesc);
		if (!m_Impl->PointBindGroupLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "Create point bind group layout failed");
			return false;
		}
		plDesc.label = "postprocess-point-blit-pipeline-layout";
		plDesc.bindGroupLayouts = &m_Impl->PointBindGroupLayout;
		m_Impl->PointPipelineLayout = device.CreatePipelineLayout(&plDesc);
		if (!m_Impl->PointPipelineLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "Create point pipeline layout failed");
			return false;
		}

		wgpu::SamplerDescriptor samplerDesc{};
		samplerDesc.label = "postprocess-linear-sampler";
		samplerDesc.addressModeU = wgpu::AddressMode::ClampToEdge;
		samplerDesc.addressModeV = wgpu::AddressMode::ClampToEdge;
		samplerDesc.addressModeW = wgpu::AddressMode::ClampToEdge;
		samplerDesc.magFilter = wgpu::FilterMode::Linear;
		samplerDesc.minFilter = wgpu::FilterMode::Linear;
		samplerDesc.mipmapFilter = wgpu::MipmapFilterMode::Nearest;
		samplerDesc.lodMinClamp = 0.0f;
		samplerDesc.lodMaxClamp = 1.0f;
		samplerDesc.maxAnisotropy = 1;
		m_Impl->LinearSampler = device.CreateSampler(&samplerDesc);
		if (!m_Impl->LinearSampler) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreateSampler failed");
			return false;
		}
		samplerDesc.label = "postprocess-point-sampler";
		samplerDesc.magFilter = wgpu::FilterMode::Nearest;
		samplerDesc.minFilter = wgpu::FilterMode::Nearest;
		m_Impl->PointSampler = device.CreateSampler(&samplerDesc);
		if (!m_Impl->PointSampler) {
			FNK_CORE_ERROR_TAG("PostProcessor", "Create point sampler failed");
			return false;
		}

		wgpu::BindGroupLayoutEntry effectBglEntries[3]{};
		effectBglEntries[0].binding = 0;
		effectBglEntries[0].visibility = wgpu::ShaderStage::Fragment;
		effectBglEntries[0].texture.sampleType = wgpu::TextureSampleType::Float;
		effectBglEntries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		effectBglEntries[0].texture.multisampled = false;

		effectBglEntries[1].binding = 1;
		effectBglEntries[1].visibility = wgpu::ShaderStage::Fragment;
		effectBglEntries[1].sampler.type = wgpu::SamplerBindingType::Filtering;

		effectBglEntries[2].binding = 2;
		effectBglEntries[2].visibility = wgpu::ShaderStage::Fragment;
		effectBglEntries[2].buffer.type = wgpu::BufferBindingType::Uniform;
		effectBglEntries[2].buffer.hasDynamicOffset = false;
		effectBglEntries[2].buffer.minBindingSize = 0;

		wgpu::BindGroupLayoutDescriptor effectBglDesc{};
		effectBglDesc.label = "postprocess-effect-bgl";
		effectBglDesc.entryCount = 3;
		effectBglDesc.entries = effectBglEntries;
		m_Impl->EffectBindGroupLayout = device.CreateBindGroupLayout(&effectBglDesc);
		if (!m_Impl->EffectBindGroupLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreateBindGroupLayout (effect) failed");
			return false;
		}

		wgpu::PipelineLayoutDescriptor effectPlDesc{};
		effectPlDesc.label = "postprocess-effect-pipeline-layout";
		effectPlDesc.bindGroupLayoutCount = 1;
		effectPlDesc.bindGroupLayouts = &m_Impl->EffectBindGroupLayout;
		m_Impl->EffectPipelineLayout = device.CreatePipelineLayout(&effectPlDesc);
		if (!m_Impl->EffectPipelineLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreatePipelineLayout (effect) failed");
			return false;
		}

		auto makeUniformBuffer = [&](const char* label, uint64_t size) -> wgpu::Buffer {
			wgpu::BufferDescriptor d{};
			d.label = label;
			d.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
			d.size = size;
			d.mappedAtCreation = false;
			return device.CreateBuffer(&d);
		};

		m_Impl->BloomThresholdUniformBuffer  = makeUniformBuffer("postprocess-bloom-threshold-uniforms", 16);
		m_Impl->BloomBlurUniformBufferH      = makeUniformBuffer("postprocess-bloom-blur-h-uniforms", sizeof(BlurUniforms));
		m_Impl->BloomBlurUniformBufferV      = makeUniformBuffer("postprocess-bloom-blur-v-uniforms", sizeof(BlurUniforms));
		bool bloomLevelBuffers = true;
		for (int level = 0; level < k_MaxBloomLevels; ++level) {
			m_Impl->BloomDownsampleUniformBuffers[level] = makeUniformBuffer("postprocess-bloom-downsample-uniforms", 16);
			m_Impl->BloomUpsampleUniformBuffers[level]   = makeUniformBuffer("postprocess-bloom-upsample-uniforms", 16);
			bloomLevelBuffers = bloomLevelBuffers && m_Impl->BloomDownsampleUniformBuffers[level] && m_Impl->BloomUpsampleUniformBuffers[level];
		}
		m_Impl->CompositeUniformBuffers[0]   = makeUniformBuffer("postprocess-composite-uniforms-0", sizeof(CompositeUniforms));
		m_Impl->CompositeUniformBuffers[1]   = makeUniformBuffer("postprocess-composite-uniforms-1", sizeof(CompositeUniforms));
		m_Impl->PixelatedUniformBuffer       = makeUniformBuffer("postprocess-pixelated-uniforms", 16);
		m_Impl->GaussianBlurUniformBufferH   = makeUniformBuffer("postprocess-gaussian-blur-h-uniforms", sizeof(BlurUniforms));
		m_Impl->GaussianBlurUniformBufferV   = makeUniformBuffer("postprocess-gaussian-blur-v-uniforms", sizeof(BlurUniforms));

		if (!m_Impl->BloomThresholdUniformBuffer
			|| !m_Impl->BloomBlurUniformBufferH
			|| !m_Impl->BloomBlurUniformBufferV
			|| !bloomLevelBuffers
			|| !m_Impl->CompositeUniformBuffers[0]
			|| !m_Impl->CompositeUniformBuffers[1]
			|| !m_Impl->PixelatedUniformBuffer
			|| !m_Impl->GaussianBlurUniformBufferH
			|| !m_Impl->GaussianBlurUniformBufferV)
		{
			FNK_CORE_ERROR_TAG("PostProcessor", "CreateBuffer (per-effect uniform) failed");
			return false;
		}

		// The composite pass uses 4 bindings (scene + sampler + bloom + uniform) unlike all other effects.
		wgpu::BindGroupLayoutEntry compositeBglEntries[4]{};
		compositeBglEntries[0].binding = 0;
		compositeBglEntries[0].visibility = wgpu::ShaderStage::Fragment;
		compositeBglEntries[0].texture.sampleType = wgpu::TextureSampleType::Float;
		compositeBglEntries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;

		compositeBglEntries[1].binding = 1;
		compositeBglEntries[1].visibility = wgpu::ShaderStage::Fragment;
		compositeBglEntries[1].sampler.type = wgpu::SamplerBindingType::Filtering;

		compositeBglEntries[2].binding = 2;
		compositeBglEntries[2].visibility = wgpu::ShaderStage::Fragment;
		compositeBglEntries[2].texture.sampleType = wgpu::TextureSampleType::Float;
		compositeBglEntries[2].texture.viewDimension = wgpu::TextureViewDimension::e2D;

		compositeBglEntries[3].binding = 3;
		compositeBglEntries[3].visibility = wgpu::ShaderStage::Fragment;
		compositeBglEntries[3].buffer.type = wgpu::BufferBindingType::Uniform;
		compositeBglEntries[3].buffer.hasDynamicOffset = false;
		compositeBglEntries[3].buffer.minBindingSize = 0;

		wgpu::BindGroupLayoutDescriptor compositeBglDesc{};
		compositeBglDesc.label = "postprocess-composite-bgl";
		compositeBglDesc.entryCount = 4;
		compositeBglDesc.entries = compositeBglEntries;
		m_Impl->CompositeBgl = device.CreateBindGroupLayout(&compositeBglDesc);
		if (!m_Impl->CompositeBgl) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreateBindGroupLayout (composite) failed");
			return false;
		}

		wgpu::PipelineLayoutDescriptor compositePlDesc{};
		compositePlDesc.label = "postprocess-composite-pipeline-layout";
		compositePlDesc.bindGroupLayoutCount = 1;
		compositePlDesc.bindGroupLayouts = &m_Impl->CompositeBgl;
		m_Impl->CompositePipelineLayout = device.CreatePipelineLayout(&compositePlDesc);
		if (!m_Impl->CompositePipelineLayout) {
			FNK_CORE_ERROR_TAG("PostProcessor", "CreatePipelineLayout (composite) failed");
			return false;
		}

		auto loadShader = [](const char* name) -> std::unique_ptr<Shader> {
			auto s = std::make_unique<Shader>(name, name);
			if (!s->IsValid()) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"Failed to compile post-effect shader '{}' (built-in lookup miss)",
					name);
				return nullptr;
			}
			return s;
		};

		m_BloomThresholdShader  = loadShader("postbloomthreshold");
		m_BloomBlurShader       = loadShader("postbloomblur");
		m_BloomResampleShader   = loadShader("postbloomresample");
		m_CompositeShader       = loadShader("postcomposite");
		m_PixelatedShader       = loadShader("postpixelated");

		if (!m_BloomThresholdShader || !m_BloomBlurShader || !m_BloomResampleShader || !m_CompositeShader || !m_PixelatedShader)
		{
			m_BloomThresholdShader.reset();
			m_BloomBlurShader.reset();
			m_BloomResampleShader.reset();
			m_CompositeShader.reset();
			m_PixelatedShader.reset();
			return false;
		}
		m_FxaaShader = loadShader("postfxaa");

		// Screen-space effects: their textures (LUTs, noise) keep full detail at every texture quality.
		wgpu::BindGroupLayoutEntry sceneEntries[5]{};
		for (uint32_t i = 0; i < 5; ++i) {
			sceneEntries[i].binding = i;
			sceneEntries[i].visibility = wgpu::ShaderStage::Fragment;
		}
		sceneEntries[0].buffer.type = wgpu::BufferBindingType::Uniform;
		sceneEntries[0].buffer.minBindingSize = sizeof(PostSceneUniforms);
		for (uint32_t i : {1u, 2u, 3u}) {
			sceneEntries[i].texture.sampleType = wgpu::TextureSampleType::Depth;
			sceneEntries[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		}
		sceneEntries[2].texture.multisampled = true;
		sceneEntries[4].sampler.type = wgpu::SamplerBindingType::Comparison;
		wgpu::BindGroupLayoutDescriptor sceneLayout{};
		sceneLayout.label = "postprocess-scene-layout";
		sceneLayout.entries = sceneEntries;
		sceneLayout.entryCount = 5;
		m_Impl->SceneLayout = device.CreateBindGroupLayout(&sceneLayout);
		wgpu::BufferDescriptor sceneBuffer{};
		sceneBuffer.label = "postprocess-scene-uniforms";
		sceneBuffer.size = sizeof(PostSceneUniforms);
		sceneBuffer.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
		m_Impl->SceneUniformBuffer = device.CreateBuffer(&sceneBuffer);
		wgpu::SamplerDescriptor shadowSampler{};
		shadowSampler.compare = wgpu::CompareFunction::LessEqual;
		shadowSampler.minFilter = shadowSampler.magFilter = wgpu::FilterMode::Linear;
		m_Impl->ShadowSampler = device.CreateSampler(&shadowSampler);
		// The inactive depth binding still needs a correctly typed texture. Helpers return before reading it.
		wgpu::TextureDescriptor dummy{};
		dummy.label = "postprocess-dummy-depth";
		dummy.size = {1, 1, 1};
		dummy.format = wgpu::TextureFormat::Depth32Float;
		dummy.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment;
		m_Impl->DummyDepth = device.CreateTexture(&dummy);
		m_Impl->DummyDepthView = m_Impl->DummyDepth.CreateView();
		dummy.sampleCount = 4;
		m_Impl->DummyDepthMsaa = device.CreateTexture(&dummy);
		m_Impl->DummyDepthMsaaView = m_Impl->DummyDepthMsaa.CreateView();
		if (!m_Impl->CustomBindings.Initialize("postprocess-custom", false)) {
			FNK_CORE_WARN_TAG("PostProcessor", "Custom effect resources unavailable; custom post effects are skipped");
		}

		m_Impl->Initialized = true;
		return true;
	}

	void PostProcessor::Shutdown() {
		if (!m_Impl) return;
		m_Impl->EffectBindings.clear();
		m_Impl->SourceBindings = {};
		m_Impl->NextSourceBinding = 0;

		m_Impl->CustomPipelines.clear();
		m_Impl->CustomPipelineLayouts.clear();
		m_Impl->CustomBindings.Shutdown();
		m_Impl->SceneGroup = nullptr;
		m_Impl->SceneBindings = {};
		m_Impl->NextSceneBinding = 0;
		m_Impl->SceneLayout = nullptr;
		m_Impl->SceneUniformBuffer = nullptr;
		m_Impl->SceneSubmitSerial = UINT64_MAX;
		m_Impl->DummyDepthView = nullptr;
		m_Impl->DummyDepthMsaaView = nullptr;
		m_Impl->DummyDepth = nullptr;
		m_Impl->DummyDepthMsaa = nullptr;
		m_Impl->ShadowSampler = nullptr;

		m_Impl->BloomThresholdPipelines.clear();
		m_Impl->BloomBlurPipelines.clear();
		m_Impl->BloomResamplePipelines.clear();
		m_Impl->CompositePipelines.clear();
		m_Impl->PixelatedPipelines.clear();
		m_Impl->GaussianBlurPipelines.clear();
		m_Impl->FxaaPipelines.clear();

		m_Impl->BloomThresholdUniformBuffer = nullptr;
		m_Impl->BloomBlurUniformBufferH = nullptr;
		m_Impl->BloomBlurUniformBufferV = nullptr;
		m_Impl->BloomDownsampleUniformBuffers.fill(nullptr);
		m_Impl->BloomUpsampleUniformBuffers.fill(nullptr);
		m_Impl->CompositeUniformBuffers = {};
		m_Impl->PixelatedUniformBuffer = nullptr;
		m_Impl->GaussianBlurUniformBufferH = nullptr;
		m_Impl->GaussianBlurUniformBufferV = nullptr;

		m_Impl->CompositePipelineLayout = nullptr;
		m_Impl->CompositeBgl = nullptr;
		for (auto& level : m_Impl->BloomLevels) level.Clear();
		for (auto& level : m_Impl->BloomBlurTemps) level.Clear();
		m_Impl->GaussianBlurTemp.Clear();

		m_Impl->PingPongA.Clear();
		m_Impl->PingPongB.Clear();
		m_Impl->EffectPipelineLayout = nullptr;
		m_Impl->EffectBindGroupLayout = nullptr;
		m_Impl->BlitPipelines.clear();
		m_Impl->PointBlitPipelines.clear();
		m_Impl->LinearSampler = nullptr;
		m_Impl->PointSampler = nullptr;
		m_Impl->PointPipelineLayout = nullptr;
		m_Impl->PointBindGroupLayout = nullptr;
		m_Impl->PipelineLayout = nullptr;
		m_Impl->BindGroupLayout = nullptr;
		m_Impl->Initialized = false;

		m_FxaaShader.reset();
		m_PixelatedShader.reset();
		m_CompositeShader.reset();
		m_BloomBlurShader.reset();
		m_BloomResampleShader.reset();
		m_BloomThresholdShader.reset();
		m_BlitShader.reset();
	}
} // namespace Funke

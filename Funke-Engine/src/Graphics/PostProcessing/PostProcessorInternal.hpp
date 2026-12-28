#pragma once

#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Graphics/PostProcessing/BloomKernel.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/FramebufferCache.hpp"
#include "Graphics/Material.hpp"
#include <array>
#include <unordered_map>

namespace Funke {
	namespace PostProcessingDetail {
		// Mirrors Params in the "postcomposite" WGSL.
		struct CompositeUniforms {
			std::array<float, 4> Flags0;  // bloom, color grading, lens distortion, chromatic aberration
			std::array<float, 4> Flags1;  // vignette, grain, time, aspect
			std::array<float, 4> Bloom;
			std::array<float, 4> ColorFilter;
			std::array<float, 4> ExposureContrastSaturation;
			std::array<float, 4> TemperatureTint;
			std::array<float, 4> Lens;
			std::array<float, 4> Chromatic;
			std::array<float, 4> VignetteColor;
			std::array<float, 4> VignetteCenterSmooth;
			std::array<float, 4> VignetteRound;
			std::array<float, 4> Grain;
		};
		static_assert(sizeof(CompositeUniforms) == 12 * 16);
		struct PostSceneUniforms {
			glm::mat4 LightViewProjection{1.0f};
			glm::vec4 SunDirection{0.0f}, SunRadiance{0.0f}, ShadowParams{0.0f}, Flags{0.0f};
            glm::mat4 InverseRelativeViewProjection{1.0f};
            glm::vec4 WorldOrigin{0.0f};
            glm::vec4 RelativeCameraPosition{0.0f};
			std::array<glm::mat4, 4> ShadowMatrices{};
			std::array<glm::vec4, 4> CascadeRects{};
			std::array<glm::vec4, 4> CascadeParams{};
		};
		static_assert(sizeof(PostSceneUniforms) == 608);

		struct EffectBinding {
			struct SourceGroup {
				wgpu::BindGroup Group;
				wgpu::TextureView Source, Bloom;
				size_t UniformSize = 0;
			};
			std::array<SourceGroup, 2> Groups;
			size_t NextGroup = 0;
			wgpu::Buffer Buffer;
			std::array<uint8_t, std::max(sizeof(CompositeUniforms), sizeof(BlurUniforms))> UniformData{};
			size_t UniformSize = 0;
			uint64_t SubmitSerial = UINT64_MAX;
		};

		struct SourceBinding {
			wgpu::BindGroup Group;
			wgpu::TextureView Source;
			bool PointFiltered = false;
		};
		struct SceneBinding {
			wgpu::BindGroup Group;
			std::array<wgpu::TextureView, 3> Views;
		};
	}

	struct PostProcessor::Impl {
		// Blit pass (2-binding bgl: texture + sampler).
		wgpu::BindGroupLayout BindGroupLayout;
		wgpu::PipelineLayout  PipelineLayout;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> BlitPipelines;
		wgpu::BindGroupLayout PointBindGroupLayout;
		wgpu::PipelineLayout  PointPipelineLayout;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> PointBlitPipelines;

		wgpu::BindGroupLayout EffectBindGroupLayout;
		wgpu::PipelineLayout  EffectPipelineLayout;

		// Bloom blur H/V use SEPARATE uniform buffers: Dawn's queue.WriteBuffer collapses successive writes
		// to the same buffer within one submission â€” sharing would make both passes read the vertical direction.
		wgpu::Buffer          BloomThresholdUniformBuffer;      // 16 bytes
		wgpu::Buffer          BloomBlurUniformBufferH;
		wgpu::Buffer          BloomBlurUniformBufferV;
		std::array<wgpu::Buffer, PostProcessingDetail::k_MaxBloomLevels> BloomDownsampleUniformBuffers;  // by target level
		std::array<wgpu::Buffer, PostProcessingDetail::k_MaxBloomLevels> BloomUpsampleUniformBuffers;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> BloomThresholdPipelines;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> BloomBlurPipelines;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> BloomResamplePipelines;
		// By level; only the blurred level needs the second target.
		std::array<FramebufferCache<>, PostProcessingDetail::k_MaxBloomLevels> BloomLevels;
		std::array<FramebufferCache<>, PostProcessingDetail::k_MaxBloomLevels> BloomBlurTemps;

		// The fused per-pixel pass; one buffer per composite step in a frame (a Gaussian Blur splits the
		// list into at most two), for the same WriteBuffer-collapsing reason as the blur buffers.
		std::array<wgpu::Buffer, 2> CompositeUniformBuffers;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> CompositePipelines;
		wgpu::BindGroupLayout CompositeBgl;
		wgpu::PipelineLayout  CompositePipelineLayout;

		wgpu::Buffer          PixelatedUniformBuffer;           // 16 bytes
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> PixelatedPipelines;

		wgpu::Buffer          GaussianBlurUniformBufferH;
		wgpu::Buffer          GaussianBlurUniformBufferV;
		std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> GaussianBlurPipelines;
		FramebufferCache<>    GaussianBlurTemp;

		FramebufferCache<>    PingPongA;
		FramebufferCache<>    PingPongB;

		// By (format, quality); one fragment entry point per quality level, blit layout.
		std::unordered_map<uint32_t, wgpu::RenderPipeline> FxaaPipelines;

		// User PostProcess shaders: group 0 = the blit layout (source + sampler), group 1 = the material's.
		CustomMaterialBindings CustomBindings;
		// By program id and target format; failed creations stay cached as null.
		std::unordered_map<uint64_t, wgpu::RenderPipeline> CustomPipelines;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> CustomPipelineLayouts;
		wgpu::BindGroupLayout SceneLayout;
		wgpu::BindGroup SceneGroup;
		std::array<PostProcessingDetail::SceneBinding, 2> SceneBindings;
		size_t NextSceneBinding = 0;
		wgpu::Buffer SceneUniformBuffer;
		uint64_t SceneSubmitSerial = UINT64_MAX;
		wgpu::Texture DummyDepth, DummyDepthMsaa;
		wgpu::TextureView DummyDepthView, DummyDepthMsaaView;
		wgpu::Sampler ShadowSampler;

		// Shared.
		wgpu::Sampler         LinearSampler;
		wgpu::Sampler         PointSampler;
		std::unordered_map<WGPUBuffer, PostProcessingDetail::EffectBinding> EffectBindings;
		std::array<PostProcessingDetail::SourceBinding, 4> SourceBindings;
		size_t NextSourceBinding = 0;
		bool                  Initialized = false;
	};

	namespace PostProcessingDetail {
		wgpu::BindGroup GetSourceBinding(PostProcessor::Impl& impl, wgpu::TextureView source, bool pointFiltered);
		wgpu::RenderPipeline GetOrCreateBlitPipeline(
			PostProcessor::Impl& impl,
			const Shader& blitShader,
			wgpu::TextureFormat dstFormat,
			bool pointFiltered);
		wgpu::RenderPipeline GetOrCreateFxaaPipeline(
			PostProcessor::Impl& impl,
			const Shader& fxaaShader,
			wgpu::TextureFormat dstFormat,
			AntiAliasingQualityLevel quality);
		wgpu::RenderPipeline GetOrCreateEffectPipeline(
			PostProcessor::Impl& impl,
			const Shader& shader,
			std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline>& cache,
			wgpu::TextureFormat dstFormat,
			const char* label);
		void RunEffectPass(
			PostProcessor::Impl& impl,
			wgpu::RenderPipeline pipeline,
			wgpu::TextureView srcView,
			wgpu::TextureView dstView,
			wgpu::Buffer uniformBuffer,
			const void* uniformData,
			size_t uniformSize,
			const char* passLabel,
			bool clearTarget);
		wgpu::RenderPipeline GetCustomEffectPipeline(PostProcessor::Impl& impl, const CustomShaderProgram& program, wgpu::TextureFormat dstFormat);
		void RunCustomEffectPass(PostProcessor::Impl& impl, uint64_t materialGuid, const Material* material,
			const CustomShaderProgram* program, wgpu::TextureView srcView, wgpu::TextureView dstView, wgpu::TextureFormat dstFormat,
			bool clearTarget);
		wgpu::TextureView ViewOf(const Framebuffer& fb);
		void ClearViewTransparent(wgpu::TextureView view);
		wgpu::RenderPipeline GetOrCreateCompositePipeline(
			PostProcessor::Impl& impl,
			const Shader& shader,
			wgpu::TextureFormat dstFormat);
		void RunCompositePass(
			PostProcessor::Impl& impl,
			wgpu::RenderPipeline pipeline,
			wgpu::TextureView sceneView,
			wgpu::TextureView bloomView,
			wgpu::TextureView dstView,
			wgpu::Buffer uniformBuffer,
			const void* uniformData,
			size_t uniformSize,
			bool clearTarget);
	}
} // namespace Funke

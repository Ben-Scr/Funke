#include "pch.hpp"
#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Graphics/PostProcessing/PostProcessorInternal.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Core/Log.hpp"
#include "Core/Time.hpp"
#include "Graphics/FramebufferCache.hpp"
#include <cmath>
#include <cstring>

namespace Funke {
	using namespace PostProcessingDetail;

	namespace {
		BlurUniforms MakeBlurUniforms(float dirX, float dirY, float texel, int halfKernel) {
			static const auto k_Kernels = [] {
				std::array<decltype(BlurUniforms::Taps), k_MaxBlurHalfKernel + 1> kernels{};
				for (int half = 1; half <= k_MaxBlurHalfKernel; ++half) {
					const float sigma = static_cast<float>(half) / 3.0f;
					float sum = 0.0f;
					for (int i = 0; i <= half; ++i) {
						const float weight = std::exp(-static_cast<float>(i * i) / (2.0f * sigma * sigma));
						kernels[half][i] = { weight, static_cast<float>(i), 0.0f, 0.0f };
						sum += weight * (i == 0 ? 1.0f : 2.0f);
					}
					for (auto& tap : kernels[half]) tap[0] /= sum;
				}
				return kernels;
			}();
			halfKernel = std::clamp(halfKernel, 1, k_MaxBlurHalfKernel);
			return { { dirX, dirY, texel, static_cast<float>(halfKernel) }, k_Kernels[halfKernel] };
		}

		// Threshold + blur; returns the blurred level's view, or null when bloom can't run this frame.
		wgpu::TextureView RunBloomPrepass(
			PostProcessor::Impl& impl,
			const Shader& thresholdShader,
			const Shader& blurShader,
			const Shader& resampleShader,
			wgpu::TextureView srcView,
			uint32_t dstWidth, uint32_t dstHeight,
			const PostProcessing2DComponent::BloomSettings& b,
			int maximumTaps, float hdrToneMapping)
		{
			// The threshold pass's bilinear fetch doubles as the 2x2 downsample to half resolution (level 0).
			// Wide glows are blurred on a smaller level: spreading the taps apart instead would draw a small
			// bright light as a grid of dots. The composite samples by UV, so it's resolution-agnostic.
			const BloomBlurPlan plan = PlanBloomBlur(std::max(3, std::min(maximumTaps, b.Taps)), b.Scatter);
			struct Level { int Width, Height; wgpu::TextureView View; };
			std::array<Level, k_MaxBloomLevels> levels;
			const int fullW = std::max(1, static_cast<int>(dstWidth));
			const int fullH = std::max(1, static_cast<int>(dstHeight));
			for (int i = 0; i <= plan.Level; ++i) {
				levels[i] = { BloomLevelSize(fullW, i), BloomLevelSize(fullH, i), nullptr };
				const Framebuffer* target = impl.BloomLevels[i].Acquire({ levels[i].Width, levels[i].Height });
				if (!target) return nullptr;
				levels[i].View = ViewOf(*target);
				if (!levels[i].View) return nullptr;
			}
			const Level& blurred = levels[plan.Level];
			const Framebuffer* temp = impl.BloomBlurTemps[plan.Level].Acquire({ blurred.Width, blurred.Height });
			const wgpu::TextureView tempView = temp ? ViewOf(*temp) : nullptr;
			if (!tempView) return nullptr;

			const wgpu::TextureFormat format = wgpu::TextureFormat::RGBA16Float;
			wgpu::RenderPipeline thresholdPipeline = GetOrCreateEffectPipeline(
				impl, thresholdShader, impl.BloomThresholdPipelines, format, "postprocess-bloom-threshold-pipeline");
			wgpu::RenderPipeline blurPipeline = GetOrCreateEffectPipeline(
				impl, blurShader, impl.BloomBlurPipelines, format, "postprocess-bloom-blur-pipeline");
			if (!thresholdPipeline || !blurPipeline) return nullptr;
			wgpu::RenderPipeline resamplePipeline;
			if (plan.Level > 0) {
				resamplePipeline = GetOrCreateEffectPipeline(
					impl, resampleShader, impl.BloomResamplePipelines, format, "postprocess-bloom-resample-pipeline");
				if (!resamplePipeline) return nullptr;
			}

			const float threshold[4]{ b.Threshold, hdrToneMapping, 0.0f, 0.0f };
			RunEffectPass(impl, thresholdPipeline, srcView, levels[0].View,
				impl.BloomThresholdUniformBuffer, threshold, sizeof(threshold), "postprocess-bloom-threshold", true);

			for (int i = 1; i <= plan.Level; ++i) {
				const float u[4]{ 0.75f / static_cast<float>(levels[i - 1].Width), 0.75f / static_cast<float>(levels[i - 1].Height), 0.0f, 0.0f };
				RunEffectPass(impl, resamplePipeline, levels[i - 1].View, levels[i].View,
					impl.BloomDownsampleUniformBuffers[i], u, sizeof(u), "postprocess-bloom-downsample", true);
			}

			const float sigmaX = plan.Sigma * static_cast<float>(blurred.Width) / static_cast<float>(fullW);
			const float sigmaY = plan.Sigma * static_cast<float>(blurred.Height) / static_cast<float>(fullH);
			const BlurUniforms horizontal = MakeBloomBlurUniforms(true, sigmaX, blurred.Width);
			RunEffectPass(impl, blurPipeline, blurred.View, tempView,
				impl.BloomBlurUniformBufferH, &horizontal, sizeof(horizontal), "postprocess-bloom-blur-h", true);
			const BlurUniforms vertical = MakeBloomBlurUniforms(false, sigmaY, blurred.Height);
			RunEffectPass(impl, blurPipeline, tempView, blurred.View,
				impl.BloomBlurUniformBufferV, &vertical, sizeof(vertical), "postprocess-bloom-blur-v", true);

			// Doubling step by step keeps the glow round; one large bilinear step shows its texels as facets.
			for (int i = plan.Level; i > plan.OutputLevel; --i) {
				const float u[4]{};
				RunEffectPass(impl, resamplePipeline, levels[i].View, levels[i - 1].View,
					impl.BloomUpsampleUniformBuffers[i - 1], u, sizeof(u), "postprocess-bloom-upsample", true);
			}
			return levels[plan.OutputLevel].View;
		}

		void RunGaussianBlurPass(
			PostProcessor::Impl& impl,
			const Shader& blurShader,
			wgpu::TextureView srcView,
			wgpu::TextureView dstView,
			wgpu::TextureFormat dstFormat,
			uint32_t dstWidth, uint32_t dstHeight,
			const PostProcessing2DComponent::GaussianBlurSettings& g,
			int maximumTaps,
			bool clearTarget)
		{
			const int fullW = std::max(1, static_cast<int>(dstWidth));
			const int fullH = std::max(1, static_cast<int>(dstHeight));
			// The horizontal pass writes half-res: its bilinear fetches already average 2x2, and the
			// vertical pass reads it back by UV.
			const Framebuffer* temp = impl.GaussianBlurTemp.Acquire({ std::max(1, (fullW + 1) / 2), std::max(1, (fullH + 1) / 2) });
			if (!temp) return;

			WebGPUBackend::FramebufferLookup tempLook =
				WebGPUBackend::LookupFramebufferByFboId(temp->GetBackendId());
			if (!tempLook.Valid || !tempLook.ColorView) return;

			wgpu::RenderPipeline pipelineToTemp = GetOrCreateEffectPipeline(
				impl, blurShader, impl.GaussianBlurPipelines,
				wgpu::TextureFormat::RGBA16Float,
				"postprocess-gaussianblur-pipeline-temp");
			wgpu::RenderPipeline pipelineToDst = GetOrCreateEffectPipeline(
				impl, blurShader, impl.GaussianBlurPipelines, dstFormat,
				"postprocess-gaussianblur-pipeline-dst");
			if (!pipelineToTemp || !pipelineToDst) return;

			// Same radius, at most 33 taps per direction: the step widens instead, still far below sigma.
			const int tapsClamped = std::max(3, std::min(maximumTaps, g.Taps));
			const float requestedHalfKernel = static_cast<float>(std::max(1, (tapsClamped - 1) / 2));
			const float halfKernel = std::min(requestedHalfKernel, static_cast<float>(k_MaxBlurHalfKernel));
			const float stepScale = requestedHalfKernel / halfKernel;

			const float radiusMul = (0.5f + 6.0f * g.Radius) * stepScale;
			const float texelW = radiusMul / static_cast<float>(fullW);
			const float texelH = radiusMul / static_cast<float>(fullH);

			// â”€â”€ Pass 1: Horizontal blur (srcView -> GaussianBlurTemp) â”€â”€
			{
				const BlurUniforms u = MakeBlurUniforms(1.0f, 0.0f, texelW, static_cast<int>(halfKernel));
				RunEffectPass(impl, pipelineToTemp, srcView, tempLook.ColorView,
					impl.GaussianBlurUniformBufferH, &u, sizeof(u),
					"postprocess-gaussianblur-h", true);
			}

			// â”€â”€ Pass 2: Vertical blur (GaussianBlurTemp -> dstView) â”€â”€
			{
				const BlurUniforms u = MakeBlurUniforms(0.0f, 1.0f, texelH, static_cast<int>(halfKernel));
				RunEffectPass(impl, pipelineToDst, tempLook.ColorView, dstView,
					impl.GaussianBlurUniformBufferV, &u, sizeof(u),
					"postprocess-gaussianblur-v", clearTarget);
			}
		}

		void RunPixelatedPass(PostProcessor::Impl& impl, const Shader& shader,
			wgpu::TextureView srcView, wgpu::TextureView dstView,
			wgpu::TextureFormat dstFormat,
			uint32_t dstWidth, uint32_t dstHeight,
			const PostProcessing2DComponent::PixelatedSettings& p,
			bool clearTarget)
		{
			wgpu::RenderPipeline pipeline = GetOrCreateEffectPipeline(
				impl, shader, impl.PixelatedPipelines, dstFormat,
				"postprocess-pixelated-pipeline");
			if (!pipeline) return;

			float u[4]{};
			u[0] = p.BlockSize;
			u[1] = static_cast<float>(dstWidth);
			u[2] = static_cast<float>(dstHeight);
			// 0 disables palette quantisation in the shader; >= 2 sets the
			// per-channel level count.
			u[3] = p.QuantizeColor
				? static_cast<float>(p.PaletteSteps < 2 ? 2 : p.PaletteSteps)
				: 0.0f;
			RunEffectPass(impl, pipeline, srcView, dstView,
				impl.PixelatedUniformBuffer, u, sizeof(u), "postprocess-pixelated", clearTarget);
		}

		// Which per-pixel effects one composite pass applies.
		struct CompositeEffects {
			bool Bloom = false;
			bool ColorGrading = false;
			bool LensDistortion = false;
			bool Chromatic = false;
			bool Vignette = false;
			bool Grain = false;
		};

		void RunCompositeStep(PostProcessor::Impl& impl,
			const Shader& thresholdShader, const Shader& blurShader, const Shader& resampleShader, const Shader& compositeShader,
			wgpu::TextureView srcView, wgpu::TextureView dstView, wgpu::TextureFormat dstFormat,
			uint32_t dstWidth, uint32_t dstHeight,
			const PostProcessing2DComponent& settings, const CompositeEffects& effects,
			int maximumTaps, float timeSeconds, wgpu::Buffer uniformBuffer, bool clearTarget,
			float hdrToneMapping)
		{
			wgpu::RenderPipeline pipeline = GetOrCreateCompositePipeline(impl, compositeShader, dstFormat);
			if (!pipeline) return;

			wgpu::TextureView bloomView = effects.Bloom
				? RunBloomPrepass(impl, thresholdShader, blurShader, resampleShader, srcView, dstWidth, dstHeight, settings.Bloom, maximumTaps, hdrToneMapping)
				: nullptr;

			const auto& bloom = settings.Bloom;
			const auto& cg = settings.ColorGrading;
			const auto& lens = settings.LensDistortion;
			const auto& vignette = settings.Vignette;
			const auto& grain = settings.Grain;
			auto flag = [](bool on) { return on ? 1.0f : 0.0f; };

			CompositeUniforms u{};
			u.Flags0 = { flag(bloomView != nullptr), flag(effects.ColorGrading), flag(effects.LensDistortion), flag(effects.Chromatic) };
			u.Flags1 = { flag(effects.Vignette), flag(effects.Grain), effects.Grain ? timeSeconds : 0.0f,
				dstHeight > 0 ? static_cast<float>(dstWidth) / static_cast<float>(dstHeight) : 1.0f };
			u.Bloom = { bloom.Tint.r * bloom.Tint.a, bloom.Tint.g * bloom.Tint.a, bloom.Tint.b * bloom.Tint.a, bloom.Intensity };
			u.ColorFilter = { cg.ColorFilter.r, cg.ColorFilter.g, cg.ColorFilter.b, cg.ColorFilter.a };
			u.ExposureContrastSaturation = { cg.Exposure, cg.Contrast, cg.Saturation, 0.0f };
			u.TemperatureTint = { cg.Temperature, cg.Tint, 0.0f, 0.0f };
			u.Lens = { lens.Intensity, lens.Scale, lens.Center.x, lens.Center.y };
			u.Chromatic = { settings.ChromaticAberration.Intensity, hdrToneMapping, 0.0f, 0.0f };
			u.VignetteColor = { vignette.Color.r, vignette.Color.g, vignette.Color.b, vignette.Color.a };
			u.VignetteCenterSmooth = { vignette.Center.x, vignette.Center.y, vignette.Intensity, vignette.Smoothness };
			u.VignetteRound = { vignette.Roundness, 0.0f, 0.0f, 0.0f };
			u.Grain = { grain.Intensity, grain.Size, flag(grain.Colored), 0.0f };

			RunCompositePass(impl, pipeline, srcView, bloomView ? bloomView : srcView, dstView,
				uniformBuffer, &u, sizeof(u), clearTarget);
		}
	}

	void PostProcessor::Blit(const Framebuffer& src,
		wgpu::TextureView dstView,
		wgpu::TextureFormat dstFormat,
		uint32_t dstWidth,
		uint32_t dstHeight,
		UpscaleFilterMode filter)
	{
		if (!IsInitialized()) {
			FNK_CORE_WARN_TAG("PostProcessor", "Blit called before Initialize()");
			return;
		}
		if (!src.IsValid()) {
			FNK_CORE_WARN_TAG("PostProcessor", "Blit src framebuffer is invalid");
			return;
		}
		if (!dstView) {
			FNK_CORE_WARN_TAG("PostProcessor", "Blit dst view is null");
			return;
		}
		if (dstWidth == 0 || dstHeight == 0) return;

		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!device) return;

		WebGPUBackend::FramebufferLookup srcLook =
			WebGPUBackend::LookupFramebufferByFboId(src.GetBackendId());
		if (!srcLook.Valid || !srcLook.ColorView) {
			FNK_CORE_WARN_TAG("PostProcessor",
				"Blit src color view lookup failed (fboId={})", src.GetBackendId());
			return;
		}

		const bool pointFiltered = filter == UpscaleFilterMode::Point;
		wgpu::RenderPipeline pipeline = GetOrCreateBlitPipeline(
			*m_Impl, *m_BlitShader, dstFormat, pointFiltered);
		if (!pipeline) return;

		wgpu::BindGroup bindGroup = GetSourceBinding(*m_Impl, srcLook.ColorView, pointFiltered);
		if (!bindGroup) {
			FNK_CORE_WARN_TAG("PostProcessor", "CreateBindGroup failed");
			return;
		}

		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!encoder) return;

		wgpu::RenderPassColorAttachment colorAtt{};
		colorAtt.view       = dstView;
		colorAtt.loadOp     = wgpu::LoadOp::Load;
		colorAtt.storeOp    = wgpu::StoreOp::Store;
		colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "postprocess-blit";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAtt;
		passDesc.depthStencilAttachment = nullptr;
		GpuPassTrace passTrace(encoder, passDesc);

		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		// MUST apply viewport before draw: aspect-lock caller sets a sub-rect so the blit
		// respects the letterbox region painted by the swap-chain clear.
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		pass.SetPipeline(pipeline);
		pass.SetBindGroup(0, bindGroup);
		pass.Draw(/*vertexCount=*/3, /*instanceCount=*/1, /*firstVertex=*/0, /*firstInstance=*/0);
		pass.End();
		passTrace.Resolve();
	}

	bool PostProcessor::RunAntiAliasing(const Framebuffer& src,
		wgpu::TextureView dstView,
		wgpu::TextureFormat dstFormat,
		AntiAliasingQualityLevel quality,
		bool finalTarget)
	{
		if (!IsInitialized() || !m_FxaaShader || !src.IsValid() || !dstView) return false;
		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		const wgpu::TextureView srcView = ViewOf(src);
		if (!device || !encoder || !srcView) return false;

		wgpu::RenderPipeline pipeline = GetOrCreateFxaaPipeline(*m_Impl, *m_FxaaShader, dstFormat, quality);
		if (!pipeline) return false;

		wgpu::BindGroup bindGroup = GetSourceBinding(*m_Impl, srcView, false);
		if (!bindGroup) return false;

		wgpu::RenderPassColorAttachment colorAtt{};
		colorAtt.view       = dstView;
		colorAtt.loadOp     = finalTarget ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
		colorAtt.storeOp    = wgpu::StoreOp::Store;
		colorAtt.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 0.0 };
		colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "postprocess-fxaa";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAtt;
		GpuPassTrace passTrace(encoder, passDesc);

		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		if (finalTarget) WebGPUBackend::ApplyCachedViewportToPass(pass);
		pass.SetPipeline(pipeline);
		pass.SetBindGroup(0, bindGroup);
		pass.Draw(3, 1, 0, 0);
		pass.End();
		passTrace.Resolve();
		return true;
	}

	void PostProcessor::Run(const Framebuffer& src,
		wgpu::TextureView dstView,
		wgpu::TextureFormat dstFormat,
		uint32_t dstWidth,
		uint32_t dstHeight,
		const PostProcessing2DComponent* settings,
		PostProcessingQualityLevel quality,
		bool clearDestination,
		const PostProcessScene* scene)
	{
		if (!IsInitialized()) {
			FNK_CORE_WARN_TAG("PostProcessor", "Run called before Initialize()");
			return;
		}
		if (!src.IsValid() || !dstView || dstWidth == 0 || dstHeight == 0) {
			return;
		}

		// No component on the camera â†’ passthrough.
		if (!settings) {
			Blit(src, dstView, dstFormat, dstWidth, dstHeight);
			return;
		}
		if (clearDestination) ClearViewTransparent(dstView);

		// Effect order: Bloom (needs HDR signal) â†’ ColorGrading â†’ GaussianBlur â†’ Lens â†’ CA â†’ Vignette â†’ Grain â†’ Pixelated â†’ custom slots.
		// Neighbouring per-pixel effects (everything but the blur, Pixelated and custom effects) run as one
		// composite pass, so a typical Bloom + Color Grading + Vignette stack is a single full-screen pass.
		struct Step {
			enum class Kind : uint8_t { Composite, GaussianBlur, Pixelated, Custom };
			Kind Type = Kind::Composite;
			CompositeEffects Effects{};
			size_t CustomSlot = 0;
		};
		std::array<Step, 5 + PostProcessing2DComponent::MaxCustomEffects> steps{};
		size_t stepCount = 0;
		auto composite = [&]() -> CompositeEffects& {
			if (stepCount == 0 || steps[stepCount - 1].Type != Step::Kind::Composite) {
				steps[stepCount++] = Step{ Step::Kind::Composite };
			}
			return steps[stepCount - 1].Effects;
		};
		// The first composite pass turns an HDR scene into display colour, which every later effect expects.
		const float hdrToneMapping = scene ? scene->HdrToneMapping : 0.0f;
		if (hdrToneMapping > 0.0f)                 composite();
		if (settings->Bloom.IsEffective())         composite().Bloom = true;
		if (settings->ColorGrading.Enabled)        composite().ColorGrading = true;
		if (settings->GaussianBlur.Enabled)        steps[stepCount++] = Step{ Step::Kind::GaussianBlur };
		if (settings->LensDistortion.Enabled)      composite().LensDistortion = true;
		if (settings->ChromaticAberration.Enabled && settings->ChromaticAberration.Intensity != 0.0f) composite().Chromatic = true;
		if (settings->Vignette.Enabled)            composite().Vignette = true;
		if (settings->Grain.Enabled && settings->Grain.Intensity != 0.0f) composite().Grain = true;
		if (settings->Pixelated.Enabled)           steps[stepCount++] = Step{ Step::Kind::Pixelated };

		struct CustomEffect {
			uint64_t MaterialGuid = 0;
			const Material* Material = nullptr;
			const CustomShaderProgram* Program = nullptr;
		};
		std::array<CustomEffect, PostProcessing2DComponent::MaxCustomEffects> customEffects{};
		if (m_Impl->CustomBindings.IsInitialized()) {
			for (size_t slot = 0, count = settings->EffectCount(); slot < count; ++slot) {
				if (settings->DisabledEffects & (1u << slot)) continue;
				const uint64_t guid = settings->CustomEffects[slot];
				const Material* material = guid != 0 ? MaterialLibrary::Get(guid) : nullptr;
				if (!material || material->Shader == 0) continue;
				const CustomShaderProgram* program = CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::PostProcess);
				if (!program) continue;
				customEffects[slot] = { guid, material, program };
				Step step{ Step::Kind::Custom };
				step.CustomSlot = slot;
				steps[stepCount++] = step;
			}
#if defined(FNK_PLATFORM_WEB)
			// Walk backwards so the last usable pass always targets the final image format.
			bool finalTarget = true;
			for (size_t i = stepCount; i > 0 && steps[i - 1].Type == Step::Kind::Custom; --i) {
				auto& effect = customEffects[steps[i - 1].CustomSlot];
				const auto format = finalTarget ? dstFormat : wgpu::TextureFormat::RGBA16Float;
				if (effect.Program->IsFallback || !GetCustomEffectPipeline(*m_Impl, *effect.Program, format)) {
					effect.Program = nullptr;
					std::move(steps.begin() + i, steps.begin() + stepCount, steps.begin() + i - 1);
					--stepCount;
				}
				else finalTarget = false;
			}
#endif
			if (std::any_of(customEffects.begin(), customEffects.end(), [](const CustomEffect& e) { return e.Program != nullptr; })) {
				if (m_Impl->SceneSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
				glm::mat4 absoluteView = scene ? scene->View : glm::mat4(1.0f);
                if (scene) absoluteView[3] = glm::vec4(glm::dvec3(scene->View[3]) - glm::dmat3(scene->View) * glm::dvec3(scene->WorldOrigin), 1.0f);
                m_Impl->CustomBindings.WriteGlobals(CustomMaterialBindings::MakeGlobals(absoluteView,
                    scene ? scene->Projection : glm::mat4(1.0f), scene ? scene->Position + scene->WorldOrigin : glm::vec3(0.0f), dstWidth, dstHeight));
				PostSceneUniforms uniforms;
				if (scene) {
					uniforms.LightViewProjection = scene->LightViewProjection;
                    uniforms.InverseRelativeViewProjection = glm::inverse(scene->Projection * scene->View);
                    uniforms.WorldOrigin = glm::vec4(scene->WorldOrigin, 0.0f);
                    uniforms.RelativeCameraPosition = glm::vec4(scene->Position, 0.0f);
					uniforms.SunDirection = scene->SunDirection;
					uniforms.SunRadiance = scene->SunRadiance;
					uniforms.ShadowParams = scene->ShadowParams;
					uniforms.ShadowMatrices = scene->ShadowMatrices;
					uniforms.CascadeRects = scene->CascadeRects;
					uniforms.CascadeParams = scene->CascadeParams;
					uniforms.Flags = glm::vec4(scene->Depth ? 1.0f : 0.0f, static_cast<float>(scene->Samples),
						scene->Shadow && scene->SunDirection.w > 0.0f ? 1.0f : 0.0f, 0.0f);
				}
				WebGPUBackend::GetQueue().WriteBuffer(m_Impl->SceneUniformBuffer, 0, &uniforms, sizeof(uniforms));
				wgpu::BindGroupEntry entries[5]{};
				for (uint32_t i = 0; i < 5; ++i) entries[i].binding = i;
				entries[0].buffer = m_Impl->SceneUniformBuffer;
				entries[0].size = sizeof(uniforms);
				entries[1].textureView = scene && scene->Depth && scene->Samples == 1 ? scene->Depth : m_Impl->DummyDepthView;
				entries[2].textureView = scene && scene->Depth && scene->Samples > 1 ? scene->Depth : m_Impl->DummyDepthMsaaView;
				entries[3].textureView = scene && scene->Shadow ? scene->Shadow : m_Impl->DummyDepthView;
				entries[4].sampler = m_Impl->ShadowSampler;
				wgpu::BindGroupDescriptor desc{};
				desc.label = "postprocess-scene";
				desc.layout = m_Impl->SceneLayout;
				desc.entries = entries;
				desc.entryCount = 5;
				const std::array views{ entries[1].textureView, entries[2].textureView, entries[3].textureView };
				m_Impl->SceneGroup = nullptr;
				for (const auto& binding : m_Impl->SceneBindings) {
					if (binding.Group && std::equal(views.begin(), views.end(), binding.Views.begin(),
						[](const auto& a, const auto& b) { return a.Get() == b.Get(); })) {
						m_Impl->SceneGroup = binding.Group;
						break;
					}
				}
				if (!m_Impl->SceneGroup) {
					auto& binding = m_Impl->SceneBindings[m_Impl->NextSceneBinding];
					m_Impl->NextSceneBinding = (m_Impl->NextSceneBinding + 1) % m_Impl->SceneBindings.size();
					binding.Group = WebGPUBackend::GetDevice().CreateBindGroup(&desc);
					binding.Views = views;
					m_Impl->SceneGroup = binding.Group;
				}
			}
		}

		if (stepCount == 0) {
			Blit(src, dstView, dstFormat, dstWidth, dstHeight);
			return;
		}

		std::array<const Framebuffer*, 2> pingPong{};
		if (stepCount > 1) {
			const FramebufferDescription description{ static_cast<int>(dstWidth), static_cast<int>(dstHeight) };
			pingPong[0] = m_Impl->PingPongA.Acquire(description);
			if (stepCount > 2) pingPong[1] = m_Impl->PingPongB.Acquire(description);
		}
		if (stepCount > 1 && (!pingPong[0] || (stepCount > 2 && !pingPong[1]))) {
			FNK_CORE_WARN_TAG("PostProcessor",
				"EnsurePingPongFbos failed at {}x{} â€” falling back to Blit",
				dstWidth, dstHeight);
			Blit(src, dstView, dstFormat, dstWidth, dstHeight);
			return;
		}

		const float currentTime = Time::GetRealtimeSinceStartup();
		const int maximumTaps = quality == PostProcessingQualityLevel::Low
			? 11
			: quality == PostProcessingQualityLevel::Medium ? 33 : 500;

		const wgpu::TextureFormat ppFormat = wgpu::TextureFormat::RGBA16Float;

		wgpu::TextureView curSrcView = ViewOf(src);
		if (!curSrcView) {
			FNK_CORE_WARN_TAG("PostProcessor", "Source FBO has no color view");
			return;
		}

		int pp = 0;
		size_t compositeIndex = 0;
		for (size_t i = 0; i < stepCount; ++i) {
			const bool isLast = (i + 1 == stepCount);
			wgpu::TextureView passDstView = dstView;
			wgpu::TextureFormat passDstFormat = dstFormat;
			if (!isLast) {
				passDstView = ViewOf(*pingPong[pp]);
				passDstFormat = ppFormat;
				if (!passDstView) {
					FNK_CORE_WARN_TAG("PostProcessor",
						"Ping-pong FBO {} has no color view at pass {}", pp, i);
					return;
				}
			}
			// Intermediates start transparent each frame (cleared by the pass itself); the destination keeps
			// what the caller drew or cleared.
			const bool clearTarget = !isLast;

			if (curSrcView.Get() == passDstView.Get()) {
				FNK_CORE_ERROR_TAG("PostProcessor", "Post-processing pass {} aliases its source", i);
				return;
			}
			const Step& step = steps[i];
			switch (step.Type) {
				case Step::Kind::Composite:
					RunCompositeStep(*m_Impl, *m_BloomThresholdShader, *m_BloomBlurShader, *m_BloomResampleShader, *m_CompositeShader,
						curSrcView, passDstView, passDstFormat, dstWidth, dstHeight, *settings, step.Effects,
						maximumTaps, currentTime, m_Impl->CompositeUniformBuffers[std::min<size_t>(compositeIndex, 1)],
						clearTarget, compositeIndex == 0 ? hdrToneMapping : 0.0f);
					++compositeIndex;
					break;
				case Step::Kind::GaussianBlur:
					RunGaussianBlurPass(*m_Impl, *m_BloomBlurShader,
						curSrcView, passDstView, passDstFormat, dstWidth, dstHeight, settings->GaussianBlur, maximumTaps,
						clearTarget);
					break;
				case Step::Kind::Pixelated:
					RunPixelatedPass(*m_Impl, *m_PixelatedShader,
						curSrcView, passDstView, passDstFormat, dstWidth, dstHeight, settings->Pixelated, clearTarget);
					break;
				case Step::Kind::Custom: {
					const CustomEffect& effect = customEffects[step.CustomSlot];
					RunCustomEffectPass(*m_Impl, effect.MaterialGuid, effect.Material, effect.Program,
						curSrcView, passDstView, passDstFormat, clearTarget);
					break;
				}
			}

			if (!isLast) {
				curSrcView = passDstView;
				pp = 1 - pp;
			}
		}
	}
} // namespace Funke

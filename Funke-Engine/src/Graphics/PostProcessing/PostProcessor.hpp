#pragma once

#include "Core/Export.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Graphics/Shader.hpp"

#include <webgpu/webgpu_cpp.h>

#include <array>
#include <memory>
#include <glm/glm.hpp>

// PostProcessor: sits between Renderer2D and present; reads an RGBA16F FBO and writes caller-supplied swap-chain or editor-panel view. This header pulls in <webgpu/webgpu_cpp.h> because the dst TextureView cannot be round-tripped through a raw pointer.

namespace Funke {

	class Framebuffer;
	struct PostProcessing2DComponent;

	// Optional 3D inputs. A separate bind group keeps existing 2D post effects compatible.
	struct PostProcessScene {
		glm::mat4 View{1.0f}, Projection{1.0f}, LightViewProjection{1.0f};
		glm::vec3 Position{0.0f};
        glm::vec3 WorldOrigin{0.0f}; // View/Position are relative; custom shader world APIs retain absolute coordinates.
		glm::vec4 SunDirection{0.0f}, SunRadiance{0.0f}, ShadowParams{0.0f};
		// Shadow cascades of the sun, as in Renderer3D's frame uniforms.
		std::array<glm::mat4, 4> ShadowMatrices{};
		std::array<glm::vec4, 4> CascadeRects{};
		std::array<glm::vec4, 4> CascadeParams{};
		wgpu::TextureView Depth, Shadow;
		uint32_t Samples = 1;
		// 10 + ToneMappingMode when src keeps light brighter than display white (GraphicsSettings::HdrSceneColor), else 0.
		float HdrToneMapping = 0.0f;
	};

	class FUNKE_API PostProcessor {
	public:
		PostProcessor();
		~PostProcessor();
		PostProcessor(const PostProcessor&) = delete;
		PostProcessor& operator=(const PostProcessor&) = delete;

		bool Initialize();

		// Release Dawn handles. Idempotent.
		void Shutdown();

		bool IsInitialized() const;

		// Opens a RenderPass with LoadOp::Load so a prior clear on dstView is preserved; dst view comes straight from BeginRenderToCurrentTarget (swap chain or editor FBO).
		void Blit(const Framebuffer& src,
			wgpu::TextureView dstView,
			wgpu::TextureFormat dstFormat,
			uint32_t dstWidth,
			uint32_t dstHeight,
			UpscaleFilterMode filter = UpscaleFilterMode::Linear);

		// Dispatches to the enabled effect pass or falls through to Blit. settings == nullptr (no PostProcessing2DComponent on camera) is a valid passthrough case.
		void Run(const Framebuffer& src,
			wgpu::TextureView dstView,
			wgpu::TextureFormat dstFormat,
			uint32_t dstWidth,
			uint32_t dstHeight,
			const PostProcessing2DComponent* settings,
			PostProcessingQualityLevel quality = PostProcessingQualityLevel::High,
			bool clearDestination = false,
			const PostProcessScene* scene = nullptr);

		// FXAA reading src at its own resolution. finalTarget: draws like Blit (cached viewport, composited over the
		// destination), which must then match src's size; otherwise dstView is a src-sized intermediate it clears.
		// False when it did not run (no shader or pipeline), so the caller keeps using src.
		bool RunAntiAliasing(const Framebuffer& src,
			wgpu::TextureView dstView,
			wgpu::TextureFormat dstFormat,
			AntiAliasingQualityLevel quality,
			bool finalTarget);

		// Public so the pipeline builders in PostProcessorPasses.cpp can take Impl&.
		struct Impl;

	private:
		std::unique_ptr<Impl> m_Impl;

		// Owned here (not in pImpl) so Shader dtor runs after pImpl pipelines are destroyed â€” pImpl pipelines captured the ShaderModule by value at creation time.
		std::unique_ptr<Shader> m_BlitShader;
		std::unique_ptr<Shader> m_BloomThresholdShader;
		std::unique_ptr<Shader> m_BloomBlurShader;
		std::unique_ptr<Shader> m_BloomResampleShader;
		// Bloom composite, color grading, lens distortion, chromatic aberration, vignette and grain in one pass.
		std::unique_ptr<Shader> m_CompositeShader;
		std::unique_ptr<Shader> m_PixelatedShader;
		// Optional: without it anti-aliasing is skipped and the effects still run.
		std::unique_ptr<Shader> m_FxaaShader;
	};

} // namespace Funke

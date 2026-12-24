#pragma once
#include "TextureHandle.hpp"
#include "Instance44.hpp"
#include "Collections/AABB.hpp"
#include "Core/Export.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/FramebufferCache.hpp"
#include "Graphics/IRenderer.hpp"
#include "Graphics/RenderViewOptions.hpp"
#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Scene/EntityHandle.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>
#include <functional>

namespace Funke {
	class Scene;
	class Camera2DComponent;
	class TextRenderer;
#ifdef FUNKE_PROFILER_ENABLED
	class GpuTimer;
#endif

	class FUNKE_API Renderer2D : public IRenderer {
	public:
		using SceneProvider = std::function<void(const std::function<void(Scene&)>&)>;
		Renderer2D();
		~Renderer2D() override;
		Renderer2D(const Renderer2D&) = delete;
		Renderer2D& operator=(const Renderer2D&) = delete;

		void Initialize() override;
		void BeginFrame() override;
		void ResetViewFrame();
		void EndFrame() override;
		void Shutdown() override;

		// MUST call after SwapBuffers: GpuTimer needs MapAsync deferred past the Submit to avoid 'used in submit while mapped'.
		void OnAfterPresent();
		static void ClearSceneCache(const Scene* scene);
		void SetEnabled(bool enabled) { m_IsEnabled = enabled; }
		bool IsEnabled() const { return m_IsEnabled; }

		// Master gate for the post-processing chain (anti-aliasing included). The editor
		// flips this off while rendering the Editor View so scene editing isn't tinted by
		// bloom / vignette / etc.; Game View and the runtime leave it on. Restored to true
		// after the Editor-View pass each frame.
		void SetPostProcessingEnabled(bool enabled) { m_PostProcessingEnabled = enabled; }
		bool IsPostProcessingEnabled() const { return m_PostProcessingEnabled; }
		void SetViewOptions(const RenderViewOptions& options) { m_ViewOptions = options; }
		const RenderViewOptions& GetViewOptions() const { return m_ViewOptions; }
		bool IsInitialized() const override { return m_IsInitialized; }
		void SetGraphicsSettings(const GraphicsSettings& settings) {
			m_GraphicsSettings = ClampGraphicsSettings(settings);
		}
		const GraphicsSettings& GetGraphicsSettings() const { return m_GraphicsSettings; }

		void SetOutputTarget(unsigned int fboId, int width, int height) {
			m_OutputFboId = fboId;
			m_OutputWidth = width;
			m_OutputHeight = height;
		}

		void RenderSceneWithVP(Scene& scene, const glm::mat4& vp, const AABB& viewportAABB);
		void RenderScenesWithVP(const SceneProvider& scenes, const glm::mat4& vp, const AABB& viewportAABB,
			Camera2DComponent* camera = nullptr);

		void SetSkipBeginFrameRender(bool skip) { m_SkipBeginFrameRender = skip; }
		bool SkipsBeginFrameRender() const { return m_SkipBeginFrameRender; }
		// Set when 3D content already sits in the target: BeginFrame skips its clear and the
		// post-process intermediate starts transparent so the blit composites instead of overwriting.
		void SetComposeOverTarget(bool compose) { m_ComposeOverTarget = compose; }
		bool IsComposingOverTarget() const { return m_ComposeOverTarget; }

		size_t GetRenderedInstancesCount() const { return m_RenderedInstancesCount; }
		// Running total of drawn sprite and particle quads since startup (see CaptureRenderGeometryTotals).
		uint64_t GetRenderedInstancesTotal() const { return m_RenderedInstancesTotal; }
		size_t GetDrawCallsCount() const { return m_DrawCallsCount; }
		float GetRenderLoopDuration() const { return m_RenderLoopDuration; }

		void SetSceneProvider(SceneProvider provider) { m_SceneProvider = std::move(provider); }

		using InstanceContributor = std::function<void(const Scene& scene, const AABB& viewportAABB, std::vector<Instance44>& outInstances)>;
		// Returns a token for later removal. Tokens are non-zero on success.
		static uint32_t RegisterInstanceContributor(InstanceContributor contributor);
		// No-op on an unknown / already-removed token.
		static void UnregisterInstanceContributor(uint32_t token);
		// For an instance contributor while it runs: what to store in Instance44::TextureMask. Views with masks upload
		// twice as much per sprite.
		static uint32_t AddTextureMask(const SpriteTextureMask& mask);

		// What a scene effect reads. Emission and Groups are the surface targets (SceneSurface2D) of this view, null
		// unless an active effect's WantsSurface returned true; they match Color in size.
		struct SceneEffectInput {
			const Framebuffer& Color;
			const Framebuffer* Emission = nullptr;
			const Framebuffer* Groups = nullptr;
			// Null unless an active effect's WantsNormals returned true.
			const Framebuffer* Normals = nullptr;
		};
		struct SceneEffect {
			std::function<bool(const SceneProvider&)> IsActive;
			// Set Render or RenderInput; RenderInput wins when both are set.
			std::function<const Framebuffer*(const SceneProvider&, const glm::mat4&, const AABB&, const Framebuffer&)> Render;
			std::function<void()> Shutdown;
			// Optional: true makes the scene pass write the surface targets (two extra render targets for this view).
			std::function<bool(const SceneProvider&)> WantsSurface;
			std::function<const Framebuffer*(const SceneProvider&, const glm::mat4&, const AABB&, const SceneEffectInput&)> RenderInput;
			// Optional: true adds the normals target (and the surface targets) to the scene pass.
			std::function<bool(const SceneProvider&)> WantsNormals;
		};
		// Runs on world sprites/text before FXAA/post effects; screen-space UI is drawn afterwards.
		static uint32_t RegisterSceneEffect(SceneEffect effect);
		static void UnregisterSceneEffect(uint32_t token);

		// Where world instances get their surface tag: the entity's component of this entt type, read by Read.
		// Entities without it get tag 0. The latest registration is used.
		struct SurfaceTagSource {
			uint32_t ComponentType = 0;
			uint32_t (*Read)(const void* component) = nullptr;
			// Optional: a normal map for the entity's sprites and particles. Called on worker threads, so Prepare, which
			// runs on the main thread before each collection, loads the textures.
			TextureHandle (*ReadNormalMap)(const void* component) = nullptr;
			void (*Prepare)(Scene& scene) = nullptr;
		};
		static uint32_t RegisterSurfaceTagSource(SurfaceTagSource source);
		static void UnregisterSurfaceTagSource(uint32_t token);
		// For instance contributors: the tag the entity's instances should carry (Instance44::SurfaceTag).
		static uint32_t GetSurfaceTag(const Scene& scene, EntityHandle entity);

	private:
		size_t m_RenderedInstancesCount = 0;
		uint64_t m_RenderedInstancesTotal = 0;
		size_t m_DrawCallsCount = 0;
		float m_RenderLoopDuration = 0.0f;
		bool m_IsInitialized = false;
		bool m_IsEnabled = true;
		bool m_PostProcessingEnabled = true;
		bool m_SkipBeginFrameRender = false;
		bool m_ComposeOverTarget = false;
		GraphicsSettings m_GraphicsSettings{};
		RenderViewOptions m_ViewOptions;

		std::vector<Instance44> m_Instances;

		unsigned int m_OutputFboId = 0;
		int m_OutputWidth = 0;
		int m_OutputHeight = 0;

		// Text passes are layered on top of sprites within the same frame
		// — owned here so Renderer2D's frame lifecycle drives them and
		// callers don't need to thread TextRenderer through their own code.
		std::unique_ptr<TextRenderer> m_TextRenderer;

		FramebufferCache<> m_SceneTargets;
		// Surface targets (SceneSurface2D) for effects that ask for them.
		FramebufferCache<> m_SurfaceEmissionTargets;
		FramebufferCache<> m_SurfaceGroupTargets;
		FramebufferCache<> m_SurfaceNormalTargets;
		FramebufferCache<> m_PostProcessTargets;
		// FXAA result when effects or upscaling still follow it.
		FramebufferCache<> m_AntiAliasTargets;
		PostProcessor  m_PostProcessor;

		SceneProvider m_SceneProvider;

#ifdef FUNKE_PROFILER_ENABLED
		// GPU-side frame timer. Owned by unique_ptr so the .hpp doesn't
		// need to pull in GpuTimer.hpp's GLuint dependency. nullptr when
		// the profiler is stripped (the whole field is removed via #ifdef).
		std::unique_ptr<GpuTimer> m_GpuTimer;
#endif
	};
}

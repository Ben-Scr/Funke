#include "pch.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Graphics/Renderer2DCollection.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Collections/Viewport.hpp"
#include "Core/Log.hpp"
#include "Core/Window.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/CustomSpriteDrawer.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/Mesh2DRenderer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/SceneSurface2D.hpp"
#include "Graphics/ParticleQualityPolicy.hpp"
#include "Graphics/SpriteResources.hpp"
#include "Graphics/SpriteDrawBundle.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Scene/Scene.hpp"
#include "Profiling/Profiler.hpp"
#include "Jobs/JobSystem.hpp"
#include "Jobs/ParallelFor.hpp"
#ifdef FUNKE_PROFILER_ENABLED
#include "Profiling/GpuTimer.hpp"
#endif
#include <webgpu/webgpu_cpp.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory_resource>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Renderer2D: persistent instance VBO (geometric growth), persistent UBO (64B viewProj), bind groups cached by texture pool ID
// and evicted via TextureManager::DestroyListener BEFORE GPU teardown; render pass uses LoadOp::Load to preserve prior Clear results.

namespace Funke {
	namespace {
		using WebGPUSpriteResources::PlainSpriteInstance;
		using WebGPUSpriteResources::SpriteInstance;
		using WebGPUSpriteResources::SpriteStream;

		// What splits a batch, per uploaded instance in raw form; the draw loop compares these instead of
		// dereferencing every Instance44, and only resolves handles where they differ.
		struct BatchKey {
			uint32_t Texture;
			uint32_t Mask;
			uint64_t Material;
			uint32_t Mesh2DDraw;
			uint32_t Unused;
			bool operator==(const BatchKey&) const = default;
		};
		// What a sprite samples besides its texture.
		TextureHandle SecondTexture(const Instance44& instance) {
			if (const SpriteTextureMask* mask = WebGPUSpriteResources::FindWorldTextureMask(instance)) return mask->Texture;
			return instance.HasNormalMap ? instance.MaskTextureHandle : TextureHandle{};
		}

		std::unique_ptr<BatchKey[]> g_BatchKeys;
		size_t g_BatchKeyCapacity = 0;
		std::vector<const Instance44*>   g_DrawList;
		// Encoded instances, plain or full. Raw storage: a std::vector would zero it on growth only for the encoder to
		// overwrite it.
		std::unique_ptr<std::byte[]> g_GpuInstanceScratch;
		size_t g_GpuInstanceBytes = 0;
		// Retain the last encoded window for exact comparison. Only the vertex bytes
		// are reusable. Texture, mask and material batch keys are rebuilt every draw.
		constexpr size_t k_MaxCachedBytes = 4 * 1024 * 1024;
		std::unique_ptr<std::byte[]> g_LastUpload;
		size_t g_LastUploadBytes = 0;
		std::vector<SpriteDrawBundle::Draw> g_SpriteDraws;
		std::array<SpriteDrawBundle, 16> g_SpriteDrawBundles;
		size_t g_SpriteDrawBundleIndex = 0;

		void ClearSpriteDrawBundles() {
			g_SpriteDraws.clear();
			for (auto& bundle : g_SpriteDrawBundles) bundle.Reset();
			g_SpriteDrawBundleIndex = 0;
		}

		std::vector<std::pair<uint32_t, Renderer2D::SceneEffect>> g_SceneEffects;
		uint32_t g_NextSceneEffectToken = 1;

		// Persistent GPU resources — survive across RenderSceneWithVP calls
		// inside a frame and across frames. Reset on Shutdown.
		wgpu::Buffer g_InstanceBuffer;
		uint64_t     g_InstanceBufferBytes = 0;

		wgpu::Buffer g_UniformBuffer;
		uint64_t g_InstanceSubmitSerial = UINT64_MAX;

		// Bind groups are immutable in WebGPU — cache sampler+view alongside the group so SetFilter/hot-reload can detect staleness and rebuild.
		struct BindGroupKey {
			uint64_t TexturePoolId = 0;
			uint64_t MaskPoolId = 0;

			bool operator==(const BindGroupKey& other) const {
				return TexturePoolId == other.TexturePoolId
					&& MaskPoolId == other.MaskPoolId;
			}
		};

		struct BindGroupKeyHash {
			size_t operator()(const BindGroupKey& key) const noexcept {
				const uint64_t mixed = key.TexturePoolId
					^ (key.MaskPoolId + 0x9e3779b97f4a7c15ull
						+ (key.TexturePoolId << 6)
						+ (key.TexturePoolId >> 2));
				return static_cast<size_t>(mixed);
			}
		};

		struct CachedBindGroup {
			wgpu::BindGroup     Group;
			wgpu::Sampler       Sampler;
			wgpu::TextureView   View;
			wgpu::Sampler       MaskSampler;
			wgpu::TextureView   MaskView;
		};
		std::unordered_map<BindGroupKey, CachedBindGroup, BindGroupKeyHash> g_BindGroupCache;

		// Token returned from TextureManager::AddDestroyListener so
		// Shutdown can unregister cleanly. 0 = no listener installed.
		uint32_t g_TextureDestroyListenerToken = 0;

		// Sprites drawn through a material's Sprite2D shader.
		std::unique_ptr<CustomSpriteDrawer> g_CustomSprites;

		// Emission starts empty and groups start as every group, so the background stays a default surface.
		bool ClearSurfaceTargets(const Framebuffer& emission, const Framebuffer& groups, const Framebuffer* normals) {
			const auto emissionTarget = WebGPUBackend::LookupFramebufferByFboId(emission.GetBackendId());
			const auto groupTarget = WebGPUBackend::LookupFramebufferByFboId(groups.GetBackendId());
			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!emissionTarget.Valid || !groupTarget.Valid || !encoder) return false;
			wgpu::RenderPassColorAttachment attachments[3]{};
			attachments[0].view = emissionTarget.ColorView;
			attachments[0].clearValue = { 0.0, 0.0, 0.0, 0.0 };
			attachments[1].view = groupTarget.ColorView;
			attachments[1].clearValue = { 1.0, 1.0, 0.0, 0.0 };
			if (normals) attachments[2].view = WebGPUBackend::LookupFramebufferByFboId(normals->GetBackendId()).ColorView;
			if (normals && !attachments[2].view) return false;
			for (auto& attachment : attachments) {
				attachment.loadOp = wgpu::LoadOp::Clear;
				attachment.storeOp = wgpu::StoreOp::Store;
				attachment.depthSlice = wgpu::kDepthSliceUndefined;
			}
			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label = "renderer2d-surface-clear";
			passDesc.colorAttachmentCount = normals ? 3 : 2;
			passDesc.colorAttachments = attachments;
			encoder.BeginRenderPass(&passDesc).End();
			return true;
		}

		bool EnsureUniformBuffer(wgpu::Device device) {
			if (g_UniformBuffer) return true;
			wgpu::BufferDescriptor desc{};
			desc.size  = 64;  // mat4x4<f32>
			desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
			desc.label = "renderer2d-viewproj-ubo";
			g_UniformBuffer = device.CreateBuffer(&desc);
			if (!g_UniformBuffer) {
				FNK_CORE_ERROR_TAG("Renderer2D", "Failed to create uniform buffer");
				return false;
			}
			return true;
		}

		uint32_t InstanceWindowLimit() {
			uint64_t limit = std::min<uint64_t>(WebGPUBackend::GetMaxBufferSize() / sizeof(SpriteInstance), UINT32_MAX);
			if (const char* text = std::getenv("FUNKE_TEST_SPRITE_BUFFER_INSTANCES")) {
				uint64_t requested = 0;
				const char* end = text + std::strlen(text);
				const auto parsed = std::from_chars(text, end, requested);
				if (parsed.ec == std::errc{} && parsed.ptr == end && requested != 0) limit = std::min(limit, requested);
			}
			return static_cast<uint32_t>(limit);
		}

		bool EnsureInstanceBuffer(wgpu::Device device, uint64_t neededBytes, uint64_t maxBytes) {
			if (g_InstanceBufferBytes >= neededBytes && g_InstanceBufferBytes <= maxBytes && g_InstanceBuffer) return true;

			// Over maxBufferSize Dawn returns an error buffer (never null); caching it as the capacity would
			// blank all sprites permanently. Refuse instead, and never grow past the limit.
			if (neededBytes > maxBytes) {
				static bool s_LoggedOverLimit = false;
				if (!s_LoggedOverLimit) {
					s_LoggedOverLimit = true;
					FNK_CORE_ERROR_TAG("Renderer2D",
						"Sprite window of {} bytes exceeds the GPU buffer limit ({})",
						neededBytes, maxBytes);
				}
				return false;
			}

			uint64_t newBytes = g_InstanceBufferBytes > 0 ? g_InstanceBufferBytes : 256 * sizeof(SpriteInstance);
			while (newBytes < neededBytes) newBytes *= 2;
			newBytes = std::min(newBytes, maxBytes);

			wgpu::BufferDescriptor desc{};
			desc.size  = newBytes;
			desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
			desc.label = "renderer2d-instance-vbo";
			wgpu::Buffer buf = device.CreateBuffer(&desc);
			if (!buf) {
				FNK_CORE_ERROR_TAG("Renderer2D",
					"Failed to create instance buffer ({} bytes)", newBytes);
				return false;
			}
			g_InstanceBuffer         = std::move(buf);
			g_LastUploadBytes = 0;
			g_InstanceBufferBytes = newBytes;
			return true;
		}

		wgpu::BindGroup ResolveBindGroup(wgpu::Device device,
			TextureHandle handle,
			TextureHandle maskHandle)
		{
			Texture2D* tex = TextureManager::GetTexture(handle);
			Texture2D* maskTex = TextureManager::GetTexture(maskHandle);
			if (!tex || !tex->IsValid() || !maskTex || !maskTex->IsValid()) return nullptr;
			const uint64_t poolId = tex->GetHandle();
			const uint64_t maskPoolId = maskTex->GetHandle();

			const auto lookup = WebGPUBackend::LookupTexture2D(poolId);
			const auto maskLookup = WebGPUBackend::LookupTexture2D(maskPoolId);
			if (!lookup.Valid || !lookup.View || !lookup.SceneSampler
				|| !maskLookup.Valid || !maskLookup.View || !maskLookup.Sampler) {
				return nullptr;
			}

			const BindGroupKey key{ poolId, maskPoolId };
			auto cacheIt = g_BindGroupCache.find(key);
			if (cacheIt != g_BindGroupCache.end()) {
				const CachedBindGroup& cached = cacheIt->second;
				if (cached.Sampler.Get() == lookup.SceneSampler.Get()
					&& cached.View.Get() == lookup.View.Get()
					&& cached.MaskSampler.Get() == maskLookup.Sampler.Get()
					&& cached.MaskView.Get() == maskLookup.View.Get()) {
					return cached.Group;
				}
				// Sampler or view rebuilt under us (filter change, texture
				// quality setting, hot reload) — drop the stale group so we
				// recreate one against the current handles.
				g_BindGroupCache.erase(cacheIt);
			}

			wgpu::BindGroupEntry entries[5] = {};
			entries[0].binding = 0;
			entries[0].buffer  = g_UniformBuffer;
			entries[0].offset  = 0;
			entries[0].size    = 64;
			entries[1].binding     = 1;
			entries[1].textureView = lookup.View;
			entries[2].binding = 2;
			entries[2].sampler = lookup.SceneSampler;
			entries[3].binding     = 3;
			entries[3].textureView = maskLookup.View;
			entries[4].binding = 4;
			entries[4].sampler = maskLookup.Sampler;

			wgpu::BindGroupDescriptor desc{};
			desc.layout     = WebGPUSpriteResources::GetBindGroupLayout();
			desc.entryCount = 5;
			desc.entries    = entries;
			desc.label      = "renderer2d-sprite-bindgroup";

			wgpu::BindGroup bg = device.CreateBindGroup(&desc);
			if (!bg) return nullptr;
			g_BindGroupCache.emplace(key, CachedBindGroup{
				bg, lookup.SceneSampler, lookup.View, maskLookup.Sampler, maskLookup.View });
			return bg;
		}
	}

	Renderer2D::Renderer2D() = default;
	Renderer2D::~Renderer2D() = default;

	void Renderer2D::Initialize() {
		Profiler::Register("Renderer2D.DrawBundle");
		WebGPUSpriteResources::Acquire();
		// Evict cache entry before GPU teardown — stale group holding freed TextureView causes use-after-free on next draw.
		if (g_TextureDestroyListenerToken == 0) {
			g_TextureDestroyListenerToken = TextureManager::AddDestroyListener(
				[](TextureHandle handle) {
					Texture2D* tex = TextureManager::GetTexture(handle);
					if (!tex) return;
					g_BindGroupCache.clear();
					ClearSpriteDrawBundles();
				});
		}

#ifdef FUNKE_PROFILER_ENABLED
		m_GpuTimer = std::make_unique<GpuTimer>();
		m_GpuTimer->Initialize();
#endif

		if (!m_PostProcessor.Initialize()) {
			FNK_CORE_WARN_TAG("Renderer2D",
				"PostProcessor::Initialize failed — scene will render direct to caller (no PP)");
		}

		g_CustomSprites = std::make_unique<CustomSpriteDrawer>();
		if (!g_CustomSprites->Initialize("renderer2d-custom", true, true)) {
			FNK_CORE_WARN_TAG("Renderer2D", "Custom shader resources unavailable; sprite materials draw with the standard shader");
			g_CustomSprites.reset();
		}

		m_TextRenderer = std::make_unique<TextRenderer>();
		m_TextRenderer->Initialize();
		if (!m_TextRenderer->IsInitialized()) {
			FNK_CORE_WARN_TAG("Renderer2D",
				"World text renderer failed to initialize — TextRenderer on Transform2D entities will not draw");
			m_TextRenderer.reset();
		}

		m_IsInitialized = true;
	}

	void Renderer2D::Shutdown() {
		for (const auto& [token, effect] : g_SceneEffects) {
			if (effect.Shutdown) effect.Shutdown();
		}
		if (!m_IsInitialized) return;
		ClearSpriteDrawBundles();
		WebGPUSpriteResources::Release();

		if (g_TextureDestroyListenerToken != 0) {
			TextureManager::RemoveDestroyListener(g_TextureDestroyListenerToken);
			g_TextureDestroyListenerToken = 0;
		}

#ifdef FUNKE_PROFILER_ENABLED
		// MUST shut down before WebGPUApi::Shutdown — QuerySet + readback buffers hold Dawn handles.
		if (m_GpuTimer) {
			m_GpuTimer->Shutdown();
			m_GpuTimer.reset();
		}
#endif

		// MUST precede WebGPUApi::Shutdown — FBO and pipelines hold Dawn handles.
		if (m_TextRenderer) {
			m_TextRenderer->Shutdown();
			m_TextRenderer.reset();
		}
		m_SceneTargets.Clear();
		m_SurfaceEmissionTargets.Clear();
		m_SurfaceGroupTargets.Clear();
		m_SurfaceNormalTargets.Clear();
		m_PostProcessTargets.Clear();
		m_AntiAliasTargets.Clear();
		m_PostProcessor.Shutdown();

		g_BindGroupCache.clear();
		g_CustomSprites.reset();
		Mesh2DRenderer::Shutdown();
		CustomShaderLibrary::Clear();
		Renderer2DDetail::ClearCollectionCache(nullptr);
		g_InstanceBuffer         = nullptr;
		g_InstanceBufferBytes = 0;
		g_LastUploadBytes = 0;
		g_LastUpload.reset();
		g_GpuInstanceScratch.reset();
		g_BatchKeys.reset();
		g_GpuInstanceBytes = g_BatchKeyCapacity = 0;
		g_UniformBuffer          = nullptr;
		g_InstanceSubmitSerial = UINT64_MAX;

		m_IsInitialized = false;
	}

	void Renderer2D::ClearSceneCache(const Scene* scene) {
		ClearSpriteDrawBundles();
		Renderer2DDetail::ClearCollectionCache(scene);
	}

	void Renderer2D::ResetViewFrame() {
		for (size_t i = g_SpriteDrawBundleIndex; i < g_SpriteDrawBundles.size(); ++i) g_SpriteDrawBundles[i].Reset();
		g_SpriteDrawBundleIndex = 0;
		m_DrawCallsCount = 0;
		// Preserve while enabled: the throttled Game View would otherwise flicker the overlay to 0 between renders.
		m_RenderLoopDuration = 0.0f;
		if (!m_IsInitialized || !m_IsEnabled) {
			m_RenderedInstancesCount = 0;
		}
		// GpuTimer::OnFrameStart (deferred MapAsync) MUST NOT run here — Layer.OnPreRender calls RenderSceneWithVP before BeginFrame; MapAsync here would race the same-frame Submit.
	}

	void Renderer2D::BeginFrame() {
		ResetViewFrame();
		if (m_SkipBeginFrameRender) return;
		if (!m_SceneProvider) return;

		Camera2DComponent* cam = Camera2DComponent::GetMain();
		if (!cam || !cam->IsValid()) return;

		RenderApi::BindDefaultFramebuffer();

		// Clear swap chain to BLACK for aspect-locked letterbox bars before the sub-rect blit; restore camera clear color immediately after.
		Viewport* mainViewport = Window::GetMainViewport();
		const bool hasLetterbox = mainViewport && mainViewport->HasLetterbox();
		if (m_ComposeOverTarget) {
			// Renderer3D already cleared and drew this frame.
		}
		else if (hasLetterbox) {
			RenderApi::SetClearColor(Color{ 0.0f, 0.0f, 0.0f, 1.0f });
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			// Restore camera clear color so the scene FBO (not just the letterbox bars) uses it.
			RenderApi::SetClearColor(cam->GetClearColor());
		} else {
			// Standard path: clear swap chain to camera color.
			RenderApi::SetClearColor(cam->GetClearColor());
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
		}

		if (!m_IsInitialized || !m_IsEnabled) return;

		cam->UpdateViewport();

		const glm::mat4 vp = cam->GetViewProjectionMatrix();
		const AABB viewAABB = cam->GetViewportAABB();
		RenderScenesWithVP(m_SceneProvider, vp, viewAABB);
	}

	void Renderer2D::EndFrame() {
		FUNKE_PROFILE_VALUE("Batches", static_cast<float>(m_DrawCallsCount));
		FUNKE_PROFILE_VALUE("Rendered Sprites", static_cast<float>(m_RenderedInstancesCount));

#ifdef FUNKE_PROFILER_ENABLED
		if (m_GpuTimer) {
			m_GpuTimer->PollAndPublish();
		}
#endif
	}

	void Renderer2D::OnAfterPresent() {
#ifdef FUNKE_PROFILER_ENABLED
		// MUST run here (post-Present): MapAsync earlier races the same-frame CopyBufferToBuffer; Dawn rejects the command buffer.
		if (m_GpuTimer) {
			m_GpuTimer->OnFrameStart();
		}
#endif
	}

	void Renderer2D::RenderSceneWithVP(Scene& scene,
		const glm::mat4& vp, const AABB& viewportAABB)
	{
		RenderScenesWithVP([&](const auto& render) { render(scene); }, vp, viewportAABB);
	}

	void Renderer2D::RenderScenesWithVP(const SceneProvider& scenes,
		const glm::mat4& vp, const AABB& viewportAABB, Camera2DComponent* camera)
	{
		if (!m_IsInitialized || !m_IsEnabled || !scenes) return;
		if (!WebGPUSpriteResources::IsReady()) return;

		const auto renderStart = std::chrono::steady_clock::now();
        Diagnostics::DebugStats::Scope debugTiming(Diagnostics::DebugStats::Timing::RenderCpu);
		auto finishTiming = [&]() {
			m_RenderLoopDuration = std::chrono::duration<float, std::milli>(
				std::chrono::steady_clock::now() - renderStart).count();
			Profiler::PushSample("Rendering", m_RenderLoopDuration);
			};

		g_DrawList.clear();
		WebGPUSpriteResources::WorldTextureMasks().clear();
		Mesh2DRenderer::BeginCollect();
		struct SceneDraw {
			Scene* Value;
			size_t End;
			bool HasText;
		};
		// Most views contain only a few scenes. Keep their ranges on the stack.
		alignas(SceneDraw) std::byte sceneScratch[16 * sizeof(SceneDraw)];
		std::pmr::monotonic_buffer_resource sceneMemory(sceneScratch, sizeof(sceneScratch));
		std::pmr::vector<SceneDraw> sceneDraws(&sceneMemory);
		sceneDraws.reserve(16);
		size_t sceneIndex = 0;
		scenes([&](Scene& scene) {
			Renderer2DDetail::AppendSceneInstances(scene, viewportAABB, sceneIndex++,
				m_ViewOptions.Particles ? m_GraphicsSettings.ParticleQuality : ParticleQualityLevel::Off, g_DrawList);
			bool hasText = false;
			if (m_TextRenderer) {
				auto text = scene.GetRegistry().view<TextRendererComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
				hasText = text.begin() != text.end();
			}
			FUNKE_PROFILE_VALUE("Renderer2D.SceneDrawGrowths", sceneDraws.size() == sceneDraws.capacity() ? 1.0f : 0.0f);
			sceneDraws.push_back({ &scene, g_DrawList.size(), hasText });
		});
		const size_t n = g_DrawList.size();
		m_RenderedInstancesCount = n;

		const auto callerSnap = WebGPUBackend::SaveBoundTarget();
		const auto callerInfo = WebGPUBackend::BeginRenderToCurrentTarget();
		if (!callerInfo.Valid) {
			finishTiming();
			return;
		}

		const PostProcessing2DComponent* ppSettings = nullptr;
		if (m_PostProcessor.IsInitialized() && m_PostProcessingEnabled && m_GraphicsSettings.PostProcessingEnabled) {
			if (Camera2DComponent* mainCam = camera ? camera : Camera2DComponent::GetMain()) {
				if (mainCam->IsPostProcessingEnabled()) {
					if (Scene* camScene = mainCam->GetOwnerScene()) {
						const EntityHandle camEntity = mainCam->GetOwnerEntity();
						if (camEntity != entt::null) {
							ppSettings = camScene->GetRegistry().try_get<PostProcessing2DComponent>(camEntity);
						}
					}
				}
			}
		}
		const bool hasEnabledEffect = ppSettings && ppSettings->HasEnabledEffect();
		Viewport* mvp = Window::GetMainViewport();
		const bool aspectLocked = callerInfo.IsSwapChain && mvp && mvp->HasLetterbox()
			&& m_PostProcessor.IsInitialized();
		const int targetWidth = aspectLocked
			? mvp->GetWidth()
			: static_cast<int>(callerInfo.Width);
		const int targetHeight = aspectLocked
			? mvp->GetHeight()
			: static_cast<int>(callerInfo.Height);
		const bool scaled = m_PostProcessor.IsInitialized() && m_GraphicsSettings.RenderScale < 1.0f;
		const int fboWidth = scaled
			? std::max(1, static_cast<int>(std::lround(targetWidth * m_GraphicsSettings.RenderScale)))
			: targetWidth;
		const int fboHeight = scaled
			? std::max(1, static_cast<int>(std::lround(targetHeight * m_GraphicsSettings.RenderScale)))
			: targetHeight;
		const bool hasWorldText = std::any_of(sceneDraws.begin(), sceneDraws.end(), [](const auto& draw) { return draw.HasText; });

		// Nothing drawn (a UI-only screen) means no edges: skip the two full-screen passes.
		// MSAA4x is for 3D geometry only; sprites keep their edges as with Off.
		const bool antiAlias = m_PostProcessor.IsInitialized() && m_PostProcessingEnabled
			&& m_GraphicsSettings.AntiAliasing == AntiAliasingMode::FXAA && (n > 0 || hasWorldText);
		std::vector<SceneEffect> sceneEffects;
		if (m_ViewOptions.SceneEffects && m_PostProcessor.IsInitialized() && RenderApi::GetPolygonMode() != PolygonMode::Wireframe) {
			for (const auto& [token, effect] : g_SceneEffects) {
				if (effect.IsActive(scenes)) sceneEffects.push_back(effect);
			}
		}
		bool wantsSurface = std::any_of(sceneEffects.begin(), sceneEffects.end(),
			[&](const SceneEffect& effect) { return effect.WantsSurface && effect.WantsSurface(scenes); });
		const bool wantsNormals = std::any_of(sceneEffects.begin(), sceneEffects.end(),
			[&](const SceneEffect& effect) { return effect.WantsNormals && effect.WantsNormals(scenes); });
		bool usePostProcess = hasEnabledEffect || aspectLocked || scaled || antiAlias || !sceneEffects.empty();

		Framebuffer* sceneFbo = nullptr;
		if (usePostProcess) {
			sceneFbo = m_SceneTargets.Acquire({ fboWidth, fboHeight, TextureFormat::RGBA16F, 1, true });
			if (!sceneFbo) {
				usePostProcess = false;
			}
		}
		const Framebuffer* surfaceEmission = nullptr;
		const Framebuffer* surfaceGroups = nullptr;
		const Framebuffer* surfaceNormals = nullptr;
		if (usePostProcess && (wantsSurface || wantsNormals)) {
			surfaceEmission = m_SurfaceEmissionTargets.Acquire({ fboWidth, fboHeight, SceneSurface2D::k_EmissionFormat });
			surfaceGroups = m_SurfaceGroupTargets.Acquire({ fboWidth, fboHeight, SceneSurface2D::k_GroupsFormat });
			if (wantsNormals) surfaceNormals = m_SurfaceNormalTargets.Acquire({ fboWidth, fboHeight, SceneSurface2D::k_NormalFormat });
			if (!surfaceEmission || !surfaceGroups || !ClearSurfaceTargets(*surfaceEmission, *surfaceGroups, surfaceNormals)) {
				surfaceEmission = surfaceGroups = surfaceNormals = nullptr;
			}
		}
		const auto surface = !surfaceEmission ? SceneSurface2D::Targets::None
			: surfaceNormals ? SceneSurface2D::Targets::TagsAndNormals : SceneSurface2D::Targets::Tags;
		wgpu::TextureView surfaceViews[3];
		if (surfaceEmission) {
			surfaceViews[0] = WebGPUBackend::LookupFramebufferByFboId(surfaceEmission->GetBackendId()).ColorView;
			surfaceViews[1] = WebGPUBackend::LookupFramebufferByFboId(surfaceGroups->GetBackendId()).ColorView;
			if (surfaceNormals) surfaceViews[2] = WebGPUBackend::LookupFramebufferByFboId(surfaceNormals->GetBackendId()).ColorView;
		}

		// Composing over 3D with nothing to draw: an empty intermediate would only add a blit.
		if (n == 0 && !hasWorldText && (!usePostProcess || m_ComposeOverTarget)) {
			finishTiming();
			return;
		}

		if (usePostProcess) {
			RenderApi::BindFramebuffer(*sceneFbo);
			RenderApi::SetViewport(0, 0, fboWidth, fboHeight);
			if (RenderApi::GetPolygonMode() == PolygonMode::Wireframe || m_ComposeOverTarget) {
				const Color savedClear = RenderApi::GetClearColor();
				RenderApi::SetClearColor(Color{ 0.0f, 0.0f, 0.0f, 0.0f });
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				RenderApi::SetClearColor(savedClear);
			} else {
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			}
		}

		// Sprite pass — only when there are sprites to draw. When n == 0
		// with PP enabled we fall through to the PostProcessor below so
		// effects still apply to the cleared intermediate background.
		const size_t windowLimit = InstanceWindowLimit();
		size_t uploadedBegin = n, uploadedEnd = n;
		bool spritePassFailed = false;
		size_t drawScene = 0;
		auto renderSpriteWindow = [&](size_t firstInstance, size_t endInstance) {
			if (firstInstance == endInstance) return;
			auto target = WebGPUBackend::BeginRenderToCurrentTarget();
			if (!target.Valid) {
				spritePassFailed = true;
				return;
			}
			auto abortSpritePass = [&]() {
				spritePassFailed = true;
			};

			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue  queue  = WebGPUBackend::GetQueue();
			if (!device || !queue) {
				abortSpritePass();
				return;
			}

			const bool wireframePass = RenderApi::GetPolygonMode() == PolygonMode::Wireframe;
			const auto pipelineMode = wireframePass
				? WebGPUSpriteResources::SpritePipelineMode::Wireframe
				: WebGPUSpriteResources::SpritePipelineMode::Filled;
			// Wireframe never runs scene effects, so it never draws a surface pass.
			const auto surfacePass = wireframePass ? SceneSurface2D::Targets::None : surface;
			const SpriteStream stream = WebGPUSpriteResources::WorldSpriteStream(surfacePass);
			const size_t stride = stream == SpriteStream::Plain ? sizeof(PlainSpriteInstance) : sizeof(SpriteInstance);
			wgpu::RenderPipeline pipeline = WebGPUSpriteResources::GetSpritePipeline(
				target.ColorFormat, target.HasDepth, pipelineMode, false, 1, surfacePass, stream);
			if (!pipeline) {
				FNK_CORE_WARN_TAG("Renderer2D",
					"No pipeline for color-format {} (hasDepth={}) — skipping submit",
					static_cast<int>(target.ColorFormat), target.HasDepth);
				abortSpritePass();
				return;
			}

			if (firstInstance < uploadedBegin || endInstance > uploadedEnd) {
				FUNKE_PROFILE_SCOPE("Renderer2D.Upload");
				{
					FUNKE_PROFILE_SCOPE("Renderer2D.UploadSetup");
					if (g_InstanceSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
					if (!EnsureUniformBuffer(device)) {
						abortSpritePass();
						return;
					}
					queue.WriteBuffer(g_UniformBuffer, 0, glm::value_ptr(vp), 64);
				}
				const size_t windowBegin = firstInstance / windowLimit * windowLimit;
				const size_t windowEnd = windowBegin + std::min(windowLimit, n - windowBegin);
				const size_t windowCount = windowEnd - windowBegin;
				const size_t byteCount = windowCount * stride;
				if (!EnsureInstanceBuffer(device, byteCount, uint64_t(windowLimit) * sizeof(SpriteInstance))) {
					abortSpritePass();
					return;
				}
				if (g_BatchKeyCapacity < windowCount) {
					g_BatchKeyCapacity = std::max(windowCount, g_BatchKeyCapacity * 2);
					g_BatchKeys.reset(new BatchKey[g_BatchKeyCapacity]);
				}
				if (g_GpuInstanceBytes < byteCount) {
					g_GpuInstanceBytes = std::max(byteCount, g_GpuInstanceBytes * 2);
					g_GpuInstanceScratch.reset(new std::byte[g_GpuInstanceBytes]);
					g_LastUploadBytes = 0;
					g_LastUpload.reset(g_GpuInstanceBytes <= k_MaxCachedBytes ? new std::byte[g_GpuInstanceBytes] : nullptr);
				}
				std::byte* gpu = g_GpuInstanceScratch.get();
				BatchKey* batchKeys = g_BatchKeys.get();
				const Instance44* const* drawList = g_DrawList.data() + windowBegin;
				auto encodeAs = [batchKeys, drawList](auto* out, size_t lo, size_t hi) {
					for (size_t k = lo; k < hi; ++k) {
						const Instance44& instance = *drawList[k];
						WebGPUSpriteResources::EncodeInstance44(instance, out[k]);
						const TextureHandle mask = SecondTexture(instance);
						batchKeys[k] = { uint32_t(instance.TextureHandle.index) | uint32_t(instance.TextureHandle.generation) << 16,
							uint32_t(mask.index) | uint32_t(mask.generation) << 16, instance.Material, instance.Mesh2DDraw, 0 };
					}
				};
				auto encodeRange = [&](size_t lo, size_t hi) {
					if (stream == SpriteStream::Plain) encodeAs(reinterpret_cast<PlainSpriteInstance*>(gpu), lo, hi);
					else encodeAs(reinterpret_cast<SpriteInstance*>(gpu), lo, hi);
				};
				{
					FUNKE_PROFILE_SCOPE("Renderer2D.Encode");
					// Keep medium windows on the caller. Waiting for workers can take longer than encoding.
					constexpr size_t k_EncodeGrain = 8192;
					if (windowCount > k_EncodeGrain && JobSystem::IsInitialized()
						&& JobSystem::CanParallelize(ParallelWorkload::Rendering2D)) {
						ParallelFor(0, windowCount, encodeRange, k_EncodeGrain);
					} else {
						encodeRange(0, windowCount);
					}
				}
				[[maybe_unused]] size_t bytesWritten = 0;
				{
					FUNKE_PROFILE_SCOPE("Renderer2D.WriteBuffer");
					if (!g_LastUpload || g_LastUploadBytes != byteCount || std::memcmp(g_LastUpload.get(), gpu, byteCount) != 0) {
						g_LastUploadBytes = 0;
						// Uploads in chunks under Dawn's 4 MiB staging ring: one larger write made it create (and destroy) a
						// dedicated D3D12 staging buffer every frame, ~5 % of a frame with 100k sprites.
						constexpr size_t k_UploadChunkBytes = size_t(1) << 20;
						for (size_t offset = 0; offset < byteCount; offset += k_UploadChunkBytes)
							queue.WriteBuffer(g_InstanceBuffer, offset, gpu + offset, std::min(k_UploadChunkBytes, byteCount - offset));
						bytesWritten = byteCount;
						if (g_LastUpload) {
							g_LastUpload.swap(g_GpuInstanceScratch);
							g_LastUploadBytes = byteCount;
						}
					}
				}
				FUNKE_PROFILE_VALUE("Renderer2D.UploadBytes", float(bytesWritten));
				uploadedBegin = windowBegin;
				uploadedEnd = windowEnd;
			}

			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) {
				abortSpritePass();
				return;
			}

			FUNKE_PROFILE_SCOPE("Renderer2D.Submit");
			wgpu::RenderPassColorAttachment colorAtt{};
			colorAtt.view       = target.ColorView;
			colorAtt.loadOp     = wgpu::LoadOp::Load;
			colorAtt.storeOp    = wgpu::StoreOp::Store;
			colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

			wgpu::RenderPassDepthStencilAttachment depthAtt{};
			if (target.HasDepth) {
				depthAtt.view              = target.DepthView;
				depthAtt.depthLoadOp       = wgpu::LoadOp::Load;
				// Ignored for Load, but browsers reject the non-finite default.
				depthAtt.depthClearValue   = 1.0f;
				depthAtt.depthStoreOp      = wgpu::StoreOp::Store;
				depthAtt.stencilLoadOp     = wgpu::LoadOp::Load;
				depthAtt.stencilStoreOp    = wgpu::StoreOp::Store;
			}

			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label                  = "renderer2d-sprites";
			wgpu::RenderPassColorAttachment colorAtts[SceneSurface2D::k_MaxColorTargets] = { colorAtt, colorAtt, colorAtt, colorAtt };
			colorAtts[1].view = surfaceViews[0];
			colorAtts[2].view = surfaceViews[1];
			colorAtts[3].view = surfaceViews[2];
			passDesc.colorAttachmentCount   = SceneSurface2D::ColorTargetCount(surfacePass);
			passDesc.colorAttachments       = colorAtts;
			passDesc.depthStencilAttachment = target.HasDepth ? &depthAtt : nullptr;

#ifdef FUNKE_PROFILER_ENABLED
			GpuTimer::FrameSlots gpuTimerSlots;
			wgpu::PassTimestampWrites tsWrites{};
			if (m_GpuTimer) {
				gpuTimerSlots = m_GpuTimer->BeginFrameWrites();
				if (gpuTimerSlots.Valid) {
					tsWrites.querySet                  = gpuTimerSlots.QuerySet;
					tsWrites.beginningOfPassWriteIndex = gpuTimerSlots.BeginningOfPassWriteIndex;
					tsWrites.endOfPassWriteIndex       = gpuTimerSlots.EndOfPassWriteIndex;
					passDesc.timestampWrites = &tsWrites;
				}
			}
#endif

			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
			WebGPUBackend::ApplyCachedViewportToPass(pass);

			pass.SetPipeline(pipeline);
			wgpu::RenderPipeline boundPipeline = pipeline;
			pass.SetVertexBuffer(0, WebGPUSpriteResources::GetQuadVertexBuffer());
			pass.SetVertexBuffer(1, g_InstanceBuffer);
			const wgpu::Buffer unmasked = stream == SpriteStream::Plain ? WebGPUSpriteResources::GetUnmaskedBuffer() : nullptr;
			if (unmasked) pass.SetVertexBuffer(2, unmasked);
			pass.SetIndexBuffer(WebGPUSpriteResources::GetQuadIndexBuffer(pipelineMode),
				wgpu::IndexFormat::Uint16);

			// When HasBindlessTextures() becomes true, replace this loop with a single DrawIndexed(n) — see WebGPUBackend::HasBindlessTextures().
			if (WebGPUBackend::HasBindlessTextures()) {
				// Bindless path is not yet implemented — fallback warning below.
				FNK_CORE_WARN_TAG("Renderer2D",
					"HasBindlessTextures returned true but the bindless submit "
					"path is not implemented. Falling back to per-texture-run.");
			}
			const TextureHandle defaultTexture = TextureManager::GetDefaultTexture(DefaultTexture::Square);
			auto resolveHandle = [&](TextureHandle h) {
				return TextureManager::IsValid(h) ? h : defaultTexture;
			};
			auto resolveMaskHandle = [&](const Instance44& inst) {
				return resolveHandle(SecondTexture(inst));
			};
			const std::uint32_t indexCount = WebGPUSpriteResources::GetQuadIndexCount(pipelineMode);
			// Wireframe debug view keeps the standard pipeline for every sprite.
			const BatchKey* runKeys = g_BatchKeys.get() + (firstInstance - uploadedBegin);
			const size_t runKeyCount = endInstance - firstInstance;
			const bool anyCustom = m_ViewOptions.CustomShaders && !wireframePass && g_CustomSprites
				&& std::any_of(runKeys, runKeys + runKeyCount, [](const BatchKey& key) { return key.Material != 0; });
			if (anyCustom) {
				g_CustomSprites->WriteGlobals(CustomMaterialBindings::MakeGlobals(glm::mat4(1.0f), vp, glm::vec3(0.0f), target.Width, target.Height));
			}

			static const bool cacheMaterials = [] {
				const char* disabled = std::getenv("FUNKE_DISABLE_SPRITE_PASS_CACHE");
				return !disabled || std::strcmp(disabled, "1") != 0;
			}();
			// Materials cannot mutate inside this pass; discard resolved GPU state before the next view or frame.
			std::array<std::byte, 4096> materialScratch;
			std::pmr::monotonic_buffer_resource materialMemory(materialScratch.data(), materialScratch.size());
			std::pmr::unordered_map<uint64_t, CustomSpriteDrawer::Draw> resolvedMaterials{ &materialMemory };
			static const bool referenceSubmit = [] {
				const char* value = std::getenv("FUNKE_REFERENCE_SPRITE_SUBMIT");
				return value && std::strcmp(value, "1") == 0;
			}();
			g_SpriteDraws.clear();
			wgpu::BindGroup previousGroup;
			TextureHandle previousTexture{}, previousMask{};
			// 2D meshes switch vertex buffers mid-pass, which the cached sprite bundles can't express.
			const bool anyMesh = Mesh2DRenderer::HasDraws()
				&& std::any_of(runKeys, runKeys + runKeyCount, [](const BatchKey& key) { return key.Mesh2DDraw != 0; });
			bool directSubmit = referenceSubmit || anyMesh;
			bool quadBuffersBound = true;
			size_t i = firstInstance;
			while (i < endInstance) {
				// Adjacent scenes share attachments, but retain their own draw ranges and ordering.
				while (sceneDraws[drawScene].End <= i) ++drawScene;
				const size_t sceneEnd = std::min(endInstance, sceneDraws[drawScene].End);
				const Instance44& first = *g_DrawList[i];
				const TextureHandle runRaw = first.TextureHandle;
				const TextureHandle runHandle = resolveHandle(runRaw);
				const TextureHandle runMaskHandle = resolveMaskHandle(first);
				const uint64_t runMaterial = anyCustom ? first.Material : 0;
				const uint32_t meshDraw = first.Mesh2DDraw;
				size_t runEnd = i + 1;
				const BatchKey& runKey = runKeys[i - firstInstance];
				while (meshDraw != 0 && runEnd < sceneEnd) {
					// The marker of the first mesh supplies the surface tag of the whole run.
					const Instance44& next = *g_DrawList[runEnd];
					if (next.Mesh2DDraw == 0 || next.TextureHandle != runRaw || next.SurfaceTag != first.SurfaceTag) break;
					++runEnd;
				}
				while (meshDraw == 0 && runEnd < sceneEnd) {
					// Identical raw state batches without looking at the instance.
					if (runKeys[runEnd - firstInstance] == runKey) {
						++runEnd;
						continue;
					}
					const Instance44& next = *g_DrawList[runEnd];
					if (next.Mesh2DDraw != 0 || (anyCustom && next.Material != runMaterial)) break;
					// The same raw handle resolves the same way: skip the validity lookups in the common case.
					if (next.TextureHandle != runRaw) {
						const TextureHandle h = resolveHandle(next.TextureHandle);
						if (h.index != runHandle.index || h.generation != runHandle.generation) break;
					}
					if (next.HasNormalMap || first.HasNormalMap || next.TextureMask != first.TextureMask) {
						const TextureHandle m = resolveMaskHandle(next);
						if (m.index != runMaskHandle.index || m.generation != runMaskHandle.generation) break;
					}
					++runEnd;
				}
				const uint32_t count = static_cast<uint32_t>(runEnd - i);
				if (i == firstInstance && runEnd == endInstance) directSubmit = true;

				wgpu::BindGroup bg = !referenceSubmit && previousGroup
					&& previousTexture == runHandle && previousMask == runMaskHandle
					? previousGroup : ResolveBindGroup(device, runHandle, runMaskHandle);
				if (!bg) {
					i = runEnd;
					continue;
				}
				if (!referenceSubmit) {
					previousGroup = bg;
					previousTexture = runHandle;
					previousMask = runMaskHandle;
				}
				CustomSpriteDrawer::Draw custom;
				const Material* material = runMaterial != 0 && !m_ViewOptions.DisabledShaders.empty()
					? MaterialLibrary::Get(runMaterial) : nullptr;
				if (runMaterial != 0 && (!material || m_ViewOptions.AllowsShader(material->Shader))) {
					if (cacheMaterials && (i != firstInstance || runEnd != endInstance)) {
						auto [resolved, inserted] = resolvedMaterials.try_emplace(runMaterial);
						if (inserted) resolved->second = g_CustomSprites->Resolve(
							runMaterial, ShaderTarget::Sprite2D, target.ColorFormat, target.HasDepth, false, 1, surfacePass);
						custom = resolved->second;
					} else {
						custom = g_CustomSprites->Resolve(runMaterial, ShaderTarget::Sprite2D, target.ColorFormat, target.HasDepth,
							false, 1, surfacePass);
					}
				}
				if (meshDraw != 0) {
					wgpu::RenderPipeline meshPipeline = Mesh2DRenderer::GetPipeline(target.ColorFormat, target.HasDepth, wireframePass, surfacePass);
					if (meshPipeline) {
						if (meshPipeline.Get() != boundPipeline.Get()) {
							pass.SetPipeline(meshPipeline);
							boundPipeline = meshPipeline;
						}
						pass.SetBindGroup(0, bg);
						Mesh2DRenderer::Draw(pass, meshDraw - 1, g_DrawList[runEnd - 1]->Mesh2DDraw - 1, static_cast<uint32_t>(i - uploadedBegin));
						quadBuffersBound = false;
						++m_DrawCallsCount;
					}
					i = runEnd;
					continue;
				}
				if (!quadBuffersBound) {
					pass.SetVertexBuffer(0, WebGPUSpriteResources::GetQuadVertexBuffer());
					pass.SetIndexBuffer(WebGPUSpriteResources::GetQuadIndexBuffer(pipelineMode), wgpu::IndexFormat::Uint16);
					quadBuffersBound = true;
				}
				wgpu::RenderPipeline runPipeline = custom.Pipeline ? custom.Pipeline : pipeline;
				if (directSubmit) {
					if (runPipeline.Get() != boundPipeline.Get()) {
						pass.SetPipeline(runPipeline);
						boundPipeline = runPipeline;
					}
					if (custom.Pipeline) pass.SetBindGroup(1, custom.Group);
					pass.SetBindGroup(0, bg);
					pass.DrawIndexed(indexCount, count, 0, 0, static_cast<uint32_t>(i - uploadedBegin));
				} else {
					g_SpriteDraws.push_back({ runPipeline, bg, custom.Pipeline ? custom.Group : nullptr,
						count, static_cast<uint32_t>(i - uploadedBegin) });
				}
				++m_DrawCallsCount;
				// The editor's wireframe overlay redraws the same sprites as lines.
				if (!wireframePass) m_RenderedInstancesTotal += count;

				i = runEnd;
			}

			if (!referenceSubmit) {
				const SpriteDrawBundle::PassKey key{ WebGPUSpriteResources::GetQuadVertexBuffer(), g_InstanceBuffer,
					WebGPUSpriteResources::GetQuadIndexBuffer(pipelineMode), unmasked, indexCount, target.ColorFormat,
					target.HasDepth ? wgpu::TextureFormat::Depth24PlusStencil8 : wgpu::TextureFormat::Undefined, target.SampleCount,
					surfacePass };
				bool reused = false;
				if (g_SpriteDrawBundleIndex < g_SpriteDrawBundles.size()) {
					reused = g_SpriteDrawBundles[g_SpriteDrawBundleIndex++].Submit(device, pass, key, g_SpriteDraws);
				} else {
					SpriteDrawBundle::Encode(pass, key, g_SpriteDraws);
				}
				FUNKE_PROFILE_VALUE("Renderer2D.DrawBundle", reused ? 1.0f : 0.0f);
				g_SpriteDraws.clear();
			}
			pass.End();
			g_InstanceSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();

#ifdef FUNKE_PROFILER_ENABLED
			if (m_GpuTimer && gpuTimerSlots.Valid) {
				m_GpuTimer->ResolveCurrentFrame(encoder);
			}
#endif
		};

		if (Mesh2DRenderer::HasDraws()) {
			Mesh2DRenderer::Upload(WebGPUBackend::GetDevice(), WebGPUBackend::GetQueue(),
				RenderApi::GetPolygonMode() == PolygonMode::Wireframe, g_DrawList);
		}
		// World text must follow its scene's sprites and precede the next scene.
		// Otherwise a single pass can span every scene in the current buffer window.
		size_t begin = 0;
		for (size_t s = 0; s < sceneDraws.size(); ++s) {
			const auto& draw = sceneDraws[s];
			if (!draw.HasText && s + 1 < sceneDraws.size()) continue;
			if (windowLimit == 0 && begin != draw.End) {
				FNK_CORE_ERROR_TAG("Renderer2D", "GPU buffer limit cannot hold one sprite instance");
				spritePassFailed = true;
			}
			while (begin < draw.End && !spritePassFailed) {
				const size_t count = std::min(windowLimit - begin % windowLimit, draw.End - begin);
				renderSpriteWindow(begin, begin + count);
				begin += count;
			}
			if (spritePassFailed) {
				if (usePostProcess) WebGPUBackend::RestoreBoundTarget(callerSnap);
				finishTiming();
				return;
			}
			if (draw.HasText) {
				FUNKE_PROFILE_SCOPE("Renderer2D.WorldText");
				m_TextRenderer->RenderScene(*draw.Value, vp, viewportAABB, surfaceEmission, surfaceGroups, surfaceNormals);
			}
		}

		if (usePostProcess) {
			// MUST set viewport to sub-rect BEFORE Run so Blit clips to the letterbox sub-rect and leaves the surrounding bars black.
			uint32_t dstW = static_cast<uint32_t>(targetWidth);
			uint32_t dstH = static_cast<uint32_t>(targetHeight);
			if (aspectLocked) {
				RenderApi::SetViewport(
					mvp->GetOffsetX(), mvp->GetOffsetY(),
					mvp->GetWidth(),   mvp->GetHeight());
			}
			else {
				RenderApi::SetViewport(0, 0, targetWidth, targetHeight);
			}

			// Aspect-locked + effects: RunEffectPass does NOT apply the cached viewport, so route through a sub-rect FBO then Blit (which does).
			// HasEnabledEffect MUST mirror PostProcessor::Run's effect set — add new effects here or they smear in aspect-locked standalone builds.
			const bool needsEffectFbo = (aspectLocked || scaled) && hasEnabledEffect;

			// FXAA reads the scene at render resolution: straight into the target when nothing follows it,
			// otherwise into an intermediate the rest of the chain reads instead of the scene.
			const Framebuffer* sceneSource = sceneFbo;
			for (const auto& effect : sceneEffects) {
				const Framebuffer* result = effect.RenderInput
					? effect.RenderInput(scenes, vp, viewportAABB, SceneEffectInput{ *sceneSource, surfaceEmission, surfaceGroups, surfaceNormals })
					: effect.Render(scenes, vp, viewportAABB, *sceneSource);
				if (result && result->IsValid() && result->GetWidth() == fboWidth && result->GetHeight() == fboHeight) {
					sceneSource = result;
				}
			}
			bool antiAliasedToTarget = false;
			if (antiAlias) {
				const AntiAliasingQualityLevel aaQuality = m_GraphicsSettings.AntiAliasingQuality;
				if (!hasEnabledEffect && !scaled) {
					antiAliasedToTarget = m_PostProcessor.RunAntiAliasing(*sceneSource,
						callerInfo.ColorView, callerInfo.ColorFormat, aaQuality, true);
				}
				else if (const Framebuffer* antiAliasFbo = m_AntiAliasTargets.Acquire({ fboWidth, fboHeight })) {
					const auto aaLook = WebGPUBackend::LookupFramebufferByFboId(antiAliasFbo->GetBackendId());
					if (aaLook.Valid && m_PostProcessor.RunAntiAliasing(*sceneSource,
						aaLook.ColorView, aaLook.ColorFormat, aaQuality, false)) {
						sceneSource = antiAliasFbo;
					}
				}
			}

			const Framebuffer* effectFbo = needsEffectFbo ? m_PostProcessTargets.Acquire({ fboWidth, fboHeight }) : nullptr;

			if (antiAliasedToTarget) {
				// Done: FXAA wrote the target.
			}
			else if (effectFbo) {
				const auto outLook = WebGPUBackend::LookupFramebufferByFboId(
					effectFbo->GetBackendId());
				if (outLook.Valid) {
					uint32_t viewportX = 0, viewportY = 0, viewportWidth = callerInfo.Width, viewportHeight = callerInfo.Height;
					WebGPUBackend::GetCachedViewport(viewportX, viewportY, viewportWidth, viewportHeight);
					RenderApi::SetViewport(0, 0, fboWidth, fboHeight);
					m_PostProcessor.Run(*sceneSource,
						outLook.ColorView,
						outLook.ColorFormat,
						static_cast<uint32_t>(fboWidth), static_cast<uint32_t>(fboHeight),
						ppSettings,
						m_GraphicsSettings.PostProcessingQuality,
						true);
					RenderApi::SetViewport(viewportX, viewportY, viewportWidth, viewportHeight);
					m_PostProcessor.Blit(*effectFbo,
						callerInfo.ColorView,
						callerInfo.ColorFormat,
						callerInfo.Width,
						callerInfo.Height,
						m_GraphicsSettings.UpscaleFilter);
				}
				else {
					m_PostProcessor.Blit(*sceneSource,
						callerInfo.ColorView,
						callerInfo.ColorFormat,
						callerInfo.Width, callerInfo.Height,
						m_GraphicsSettings.UpscaleFilter);
				}
			}
			else if (needsEffectFbo) {
				m_PostProcessor.Blit(*sceneSource,
					callerInfo.ColorView,
					callerInfo.ColorFormat,
					callerInfo.Width, callerInfo.Height,
					m_GraphicsSettings.UpscaleFilter);
			}
			else if (hasEnabledEffect) {
				m_PostProcessor.Run(*sceneSource,
					callerInfo.ColorView,
					callerInfo.ColorFormat,
					dstW, dstH,
					ppSettings,
					m_GraphicsSettings.PostProcessingQuality);
			}
			else {
				m_PostProcessor.Blit(*sceneSource,
					callerInfo.ColorView,
					callerInfo.ColorFormat,
					callerInfo.Width, callerInfo.Height,
					m_GraphicsSettings.UpscaleFilter);
			}
			WebGPUBackend::RestoreBoundTarget(callerSnap);
		}

		// Use callerInfo (NOT target): after PP redirect, target is the intermediate FBO, not the swap chain.
		if (callerInfo.IsSwapChain) {
			WebGPUBackend::MarkSwapChainRendered();
		}
		finishTiming();
	}

	uint32_t Renderer2D::RegisterSceneEffect(SceneEffect effect) {
		if (!effect.IsActive || (!effect.Render && !effect.RenderInput)) return 0;
		const uint32_t token = g_NextSceneEffectToken++;
		if (g_NextSceneEffectToken == 0) g_NextSceneEffectToken = 1;
		g_SceneEffects.emplace_back(token, std::move(effect));
		return token;
	}

	void Renderer2D::UnregisterSceneEffect(uint32_t token) {
		std::erase_if(g_SceneEffects, [token](const auto& entry) { return entry.first == token; });
	}
} // namespace Funke

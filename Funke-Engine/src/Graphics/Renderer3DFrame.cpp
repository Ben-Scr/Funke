#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/FramebufferCache.hpp"
#include "Graphics/GizmoRenderer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/SkyAmbient.hpp"
#include "Graphics/TextureManager.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <optional>

namespace Funke {
	using namespace Renderer3DDetail;

	namespace Renderer3DDetail {
		// The first enabled DirectionalLight of the scenes is the main light: its ambient is the flat ambient, it alone casts directional
		// shadows. Point/spot lights carry their opt-in shadow settings for the local shadow budget.
		SceneLighting CollectLights(std::span<Scene* const> scenes, const glm::vec3& cameraPosition,
			const FrustumPlanes& cameraFrustum, int maxLights, const glm::vec3& origin) {
			std::vector<Lighting3D::LightCandidate> candidates;
			SceneLighting result;
			bool anyLight = false;

			for (Scene* scene : scenes) {
				const entt::registry& registry = scene->GetRegistry();
				const auto directional = registry.view<const DirectionalLightComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
				for (EntityHandle entity : directional) {
					const auto& light = directional.get<const DirectionalLightComponent>(entity);
					const auto& transform = directional.get<const Transform3DComponent>(entity);
					Lighting3D::LightCandidate candidate;
					candidate.Type = Lighting3D::LightType::Directional;
					const glm::vec3 forward = -glm::vec3(transform.WorldMatrix[2]);
					candidate.Direction = glm::dot(forward, forward) > 1e-8f ? glm::normalize(forward) : glm::vec3(0.0f, -1.0f, 0.0f);
					candidate.Radiance = Lighting3D::SrgbToLinear(light.Color) * std::max(light.Intensity, 0.0f);
					if (!anyLight) {
						result.FlatAmbient = Lighting3D::SrgbToLinear(light.Ambient);
						candidate.CastsShadows = light.CastShadows;
						candidate.AngularSize = light.AngularSize;
					}
					anyLight = true;
					candidates.push_back(candidate);
				}
			}

			for (Scene* scene : scenes) {
				const entt::registry& registry = scene->GetRegistry();
				const auto points = registry.view<const PointLightComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
				for (EntityHandle entity : points) {
					const auto& light = points.get<const PointLightComponent>(entity);
					const auto position = glm::vec3(glm::dvec3(Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, entity)[3]) - glm::dvec3(origin));
					anyLight = true;
					if (light.Intensity <= 0.0f || light.Range <= 0.0f
						|| !IntersectsFrustumSphere(cameraFrustum, position, light.Range)) continue;
					Lighting3D::LightCandidate candidate;
					candidate.Type = Lighting3D::LightType::Point;
					candidate.Position = position;
					candidate.Radiance = Lighting3D::SrgbToLinear(light.Color) * std::max(light.Intensity, 0.0f);
					candidate.Range = light.Range;
					candidate.CastsShadows = light.CastShadows;
					candidate.ShadowBias = light.ShadowBias;
					candidate.ShadowNearPlane = light.ShadowNearPlane;
					candidates.push_back(candidate);
				}

				const auto spots = registry.view<const SpotLightComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
				for (EntityHandle entity : spots) {
					const auto& light = spots.get<const SpotLightComponent>(entity);
					const auto& transform = spots.get<const Transform3DComponent>(entity);
					anyLight = true;
					if (light.Intensity <= 0.0f || light.Range <= 0.0f
						|| !IntersectsFrustumSphere(cameraFrustum, glm::vec3(glm::dvec3(Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, entity)[3]) - glm::dvec3(origin)), light.Range)) continue;
					Lighting3D::LightCandidate candidate;
					candidate.Type = Lighting3D::LightType::Spot;
					candidate.Position = glm::vec3(glm::dvec3(Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, entity)[3]) - glm::dvec3(origin));
					const glm::vec3 forward = -glm::vec3(transform.WorldMatrix[2]);
					candidate.Direction = glm::dot(forward, forward) > 1e-8f ? glm::normalize(forward) : glm::vec3(0.0f, 0.0f, -1.0f);
					candidate.Radiance = Lighting3D::SrgbToLinear(light.Color) * std::max(light.Intensity, 0.0f);
					candidate.Range = light.Range;
					Lighting3D::SpotAnglesToCosines(light.InnerAngle, light.OuterAngle, candidate.CosInner, candidate.CosOuter);
					candidate.CastsShadows = light.CastShadows;
					candidate.ShadowBias = light.ShadowBias;
					candidate.ShadowNearPlane = light.ShadowNearPlane;
					candidates.push_back(candidate);
				}
			}

			// Without any light the meshes still show shaded instead of black.
			if (!anyLight) {
				Lighting3D::LightCandidate fallback;
				fallback.Direction = glm::normalize(glm::vec3(-0.35f, -1.0f, -0.45f));
				fallback.Radiance = glm::vec3(0.8f);
				result.FlatAmbient = Lighting3D::SrgbToLinear(DirectionalLightComponent{}.Ambient);
				candidates.push_back(fallback);
			}

			result.Selected = Lighting3D::SelectLights(candidates, cameraPosition, maxLights);
			for (size_t i = 0; i < result.Selected.size(); ++i) {
				if (result.Selected[i].Type == Lighting3D::LightType::Directional && result.Selected[i].CastsShadows) {
					result.ShadowedLight = static_cast<int>(i);
					break;
				}
			}
			return result;
		}
	}

	namespace {
		// Formats a multisampled Framebuffer can take so it resolves straight into the target; others go through RGBA16F.
		std::optional<TextureFormat> ToFramebufferFormat(wgpu::TextureFormat format) {
			switch (format) {
				case wgpu::TextureFormat::RGBA8Unorm: return TextureFormat::RGBA8;
				case wgpu::TextureFormat::BGRA8Unorm: return TextureFormat::BGRA8;
				case wgpu::TextureFormat::RGBA16Float: return TextureFormat::RGBA16F;
				default: return std::nullopt;
			}
		}

		// Use the main directional light for the sun disc when available.
		bool FindMainDirectionalLight(std::span<Scene* const> scenes, glm::vec3& outDirection, Color& outColor) {
			for (const Scene* scene : scenes) {
				const entt::registry& registry = scene->GetRegistry();
				const auto view = registry.view<const DirectionalLightComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
				for (EntityHandle entity : view) {
					const glm::vec3 forward = -glm::vec3(Transform3DHierarchySystem::ComputeWorldMatrix(registry, entity)[2]);
					if (glm::dot(forward, forward) <= 1e-8f) return false;
					outDirection = glm::normalize(forward);
					outColor = view.get<const DirectionalLightComponent>(entity).Color;
					return true;
				}
			}
			return false;
		}
	}

	Camera3DEnvironment Camera3DEnvironment::FromCamera(const Camera3DComponent& camera) {
		Camera3DEnvironment environment;
		environment.Background = camera.Background;
		environment.ClearColor = camera.ClearColor;
		environment.SkyTop = camera.SkyTopColor;
		environment.SkyHorizon = camera.SkyHorizonColor;
		environment.SkyGround = camera.SkyGroundColor;
		environment.SunSize = camera.SunSize;
		environment.SkyAmbient = camera.SkyAmbient;
		environment.SkyboxMaterial = camera.SkyboxMaterial;
		environment.FogEnabled = camera.FogEnabled;
		environment.FogColor = camera.FogColor;
		environment.FogStart = camera.FogStart;
		environment.FogEnd = camera.FogEnd;
		environment.EnvironmentLighting = camera.EnvironmentLighting;
		environment.EnvironmentMap = camera.EnvironmentMap;
		environment.EnvironmentIntensity = camera.EnvironmentIntensity;
		environment.EnvironmentRotation = camera.EnvironmentRotation;
		environment.EnvironmentRefreshInterval = camera.EnvironmentRefreshInterval;
		environment.VolumetricFog = camera.VolumetricFog;
		environment.VolumetricFogColor = camera.VolumetricFogColor;
		environment.VolumetricDensity = camera.VolumetricDensity;
		environment.VolumetricHeight = camera.VolumetricHeight;
		environment.VolumetricHeightFalloff = camera.VolumetricHeightFalloff;
		environment.VolumetricAnisotropy = camera.VolumetricAnisotropy;
		environment.VolumetricLightIntensity = camera.VolumetricLightIntensity;
		environment.VolumetricAmbient = camera.VolumetricAmbient;
		environment.VolumetricDistance = camera.VolumetricDistance;
		if (camera.AmbientFromSkybox && camera.SkyboxMaterial != 0) {
			if (const auto derived = SkyAmbient::FromMaterial(camera.SkyboxMaterial)) {
				environment.SkyTop = derived->Top;
				environment.SkyHorizon = derived->Horizon;
				environment.SkyGround = derived->Ground;
			}
		}
		return environment;
	}

	Camera3DView Renderer3D::MakeView(const glm::mat4& cameraWorld, const Camera3DComponent& camera, float aspect) {
		Camera3DView view;
		view.View = Camera3DComponent::ViewFromWorld(cameraWorld);
		view.Projection = camera.GetProjectionMatrix(aspect);
		view.Position = glm::vec3(cameraWorld[3]);
		view.Environment = Camera3DEnvironment::FromCamera(camera);
		return view;
	}

    Camera3DView Renderer3D::MakePreciseView(const glm::dmat4& cameraWorld, const Camera3DComponent& camera, float aspect) {
        Camera3DView view = MakeView(glm::mat4(cameraWorld), camera, aspect);
        view.PositionRemainder = glm::dvec3(cameraWorld[3]) - glm::dvec3(view.Position);
        return view;
    }

	float Renderer3D::GetCurrentTargetAspect() {
		uint32_t x = 0, y = 0, width = 0, height = 0;
		if (WebGPUBackend::GetCachedViewport(x, y, width, height) && width > 0 && height > 0) {
			return static_cast<float>(width) / static_cast<float>(height);
		}
		const auto target = WebGPUBackend::BeginRenderToCurrentTarget(true);
		if (target.Valid && target.Height > 0) {
			return static_cast<float>(target.Width) / static_cast<float>(target.Height);
		}
		return 1.0f;
	}

	bool Renderer3D::BeginPostProcess(const PostProcessing2DComponent* settings, const Color& clearColor, const Camera3DEnvironment* environment) {
		if (!m_IsInitialized) return false;
		const bool effects = m_PostProcessingEnabled && settings && m_Settings.PostProcessingEnabled && settings->HasEnabledEffect();
		const bool fxaa = m_PostProcessingEnabled && m_Settings.AntiAliasing == AntiAliasingMode::FXAA;
		const bool msaa = m_PostProcessingEnabled && GetMultisampleCount(m_Settings.AntiAliasing) > 1;
		const bool scaled = m_Settings.RenderScale < 1.0f;
		// Screen-space reflections read a copy of the drawn colour, which the swap chain cannot give.
		const bool ssr = m_PostProcessingEnabled && m_Settings.ScreenSpaceReflections != ScreenSpaceReflectionsQualityLevel::Off;
		// So does indirect light, for its history.
		const bool indirect = m_PostProcessingEnabled && m_Settings.IndirectDiffuse != IndirectDiffuseQualityLevel::Off;
		// Fog is traced over the drawn depth and laid over the finished image.
		const bool fog = m_PostProcessingEnabled && m_ViewOptions.Fog && environment && environment->VolumetricFog && environment->VolumetricDensity > 0.0f
			&& m_Settings.VolumetricFog != VolumetricFogQualityLevel::Off;
		if (!effects && !fxaa && !msaa && !scaled && !ssr && !indirect && !fog) return false;
		if (!m_PostProcess) m_PostProcess = std::make_unique<PostProcessState>();
		PostProcessState& state = *m_PostProcess;
		if (state.Active) return false;
		const auto caller = WebGPUBackend::BeginRenderToCurrentTarget();
		if (!caller.Valid || caller.Width == 0 || caller.Height == 0 || caller.SampleCount > 1) return false;
		state.ViewportX = state.ViewportY = 0;
		state.ViewportWidth = caller.Width;
		state.ViewportHeight = caller.Height;
		WebGPUBackend::GetCachedViewport(state.ViewportX, state.ViewportY, state.ViewportWidth, state.ViewportHeight);
		state.ViewportX = std::min(state.ViewportX, caller.Width - 1);
		state.ViewportY = std::min(state.ViewportY, caller.Height - 1);
		state.ViewportWidth = std::clamp(state.ViewportWidth, 1u, caller.Width - state.ViewportX);
		state.ViewportHeight = std::clamp(state.ViewportHeight, 1u, caller.Height - state.ViewportY);

		// MSAA alone resolves straight into the caller: going through the RGBA16F intermediate would round pixel-art
		// texels differently than drawing without anti-aliasing.
		const std::optional<TextureFormat> callerFormat = ToFramebufferFormat(caller.ColorFormat);
		// Only post-processing, reflections and indirect light read what is brighter than white.
		const bool hdr = m_Settings.HdrSceneColor && (effects || ssr || indirect || fog);
		const bool intermediate = effects || fxaa || scaled || !callerFormat || ((ssr || indirect) && !msaa) || hdr || fog;
		const int width = intermediate ? std::max(1, static_cast<int>(std::lround(state.ViewportWidth * m_Settings.RenderScale)))
			: static_cast<int>(caller.Width);
		const int height = intermediate ? std::max(1, static_cast<int>(std::lround(state.ViewportHeight * m_Settings.RenderScale)))
			: static_cast<int>(caller.Height);
		if (intermediate) {
			if (!state.Processor.IsInitialized()) {
				if (state.InitFailed) return false;
				if (!state.Processor.Initialize()) {
					state.InitFailed = true;
					FNK_CORE_WARN_TAG("Renderer3D", "PostProcessor unavailable; 3D cameras render without post-processing");
					return false;
				}
			}
			state.SceneFbo = state.SceneTargets.Acquire({ width, height, TextureFormat::RGBA16F, 1, !msaa });
			if (!state.SceneFbo) return false;
		}
		Framebuffer* msaaTarget = msaa
			? state.AcquireMsaaTarget(width, height, intermediate ? TextureFormat::RGBA16F : *callerFormat) : nullptr;
		if (msaa && !msaaTarget) return false;
		if (!intermediate && !msaaTarget) return false;

		state.Caller = WebGPUBackend::SaveBoundTarget();
		state.CallerTarget = caller;
		state.Settings = effects ? settings : nullptr;
		state.SceneInputs = {};
		state.SceneInputs.HdrToneMapping = hdr ? 10.0f + static_cast<float>(m_Settings.ToneMapping) : 0.0f;
		state.AntiAlias = fxaa;
		state.Fog.Wanted = fog;
		state.Fog.Traced = false;
		state.Msaa = msaaTarget;
		state.Intermediate = intermediate;
		state.Active = true;
		RenderApi::BindFramebuffer(msaaTarget ? *msaaTarget : *state.SceneFbo);
		// A direct resolve keeps the caller's viewport (letterbox) so the image lands where it would without MSAA.
		if (intermediate) RenderApi::SetViewport(0, 0, width, height);
		if (msaaTarget) state.ScenePass.Begin(WebGPUBackend::BeginRenderToCurrentTarget(true), clearColor, [this] { DrawQueuedSky(); });
		else {
			const Color savedClear = RenderApi::GetClearColor();
			RenderApi::SetClearColor(clearColor);
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			RenderApi::SetClearColor(savedClear);
		}
		m_OwnDepthNeedsClear = true;
		return true;
	}

	MultisampledScenePass* Renderer3D::QueuedScenePass(const WebGPUBackend::CurrentTargetInfo& target) const {
		return m_PostProcess && m_PostProcess->Active && m_PostProcess->ScenePass.Covers(target) ? &m_PostProcess->ScenePass : nullptr;
	}

	void Renderer3D::EndPostProcess() {
        Diagnostics::DebugStats::Scope debugTiming(Diagnostics::DebugStats::Timing::RenderCpu);
		if (!m_PostProcess || !m_PostProcess->Active) return;
		PostProcessState& state = *m_PostProcess;
		DrawQueuedSky();
		state.Active = false;
		const WebGPUBackend::CurrentTargetInfo target = state.CallerTarget;
		if (state.Intermediate) {
			const Framebuffer& depthSource = state.Msaa ? *state.Msaa : *state.SceneFbo;
			state.SceneInputs.Depth = WebGPUBackend::LookupFramebufferDepthSampleView(depthSource.GetBackendId());
			state.SceneInputs.Samples = depthSource.GetSampleCount();
		}
		if (state.Msaa) {
			const wgpu::TextureView destination = state.Intermediate
				? WebGPUBackend::LookupFramebufferByFboId(state.SceneFbo->GetBackendId()).ColorView : target.ColorView;
			// The fog and custom effects sample the multisampled depth.
			state.ScenePass.Resolve(destination, state.Intermediate
				&& (state.Fog.Traced || (state.Settings && state.Settings->HasCustomEffect())));
			state.Msaa = nullptr;
		}
		if (state.Intermediate) {
			const Framebuffer* sceneSource = CompositeVolumetricFog(*state.SceneFbo);
			const int width = sceneSource->GetWidth(), height = sceneSource->GetHeight();
			const bool upscale = width != state.ViewportWidth || height != state.ViewportHeight;
			const bool subrect = state.ViewportX != 0 || state.ViewportY != 0
				|| state.ViewportWidth != target.Width || state.ViewportHeight != target.Height;
			RenderApi::SetViewport(state.ViewportX, state.ViewportY, state.ViewportWidth, state.ViewportHeight);
			bool antiAliasedToTarget = false;
			if (state.AntiAlias) {
				const AntiAliasingQualityLevel aaQuality = m_Settings.AntiAliasingQuality;
				if (!state.Settings && !upscale) {
					antiAliasedToTarget = state.Processor.RunAntiAliasing(*sceneSource, target.ColorView, target.ColorFormat,
						aaQuality, true);
				}
				else if (const Framebuffer* antiAlias = state.AntiAliasTargets.Acquire({ width, height })) {
					const auto aaLook = WebGPUBackend::LookupFramebufferByFboId(antiAlias->GetBackendId());
					if (aaLook.Valid && state.Processor.RunAntiAliasing(*sceneSource, aaLook.ColorView, aaLook.ColorFormat,
						aaQuality, false)) {
						sceneSource = antiAlias;
					}
				}
			}
			if (!antiAliasedToTarget) {
				if (state.Settings && (upscale || subrect)) {
					if (const Framebuffer* effect = state.EffectTargets.Acquire({ width, height })) {
						const auto output = WebGPUBackend::LookupFramebufferByFboId(effect->GetBackendId());
						RenderApi::SetViewport(0, 0, width, height);
						state.Processor.Run(*sceneSource, output.ColorView, output.ColorFormat, width, height,
							state.Settings, m_Settings.PostProcessingQuality, true, &state.SceneInputs);
						RenderApi::SetViewport(state.ViewportX, state.ViewportY, state.ViewportWidth, state.ViewportHeight);
						sceneSource = effect;
					}
				}
				else if (state.Settings) {
					state.Processor.Run(*sceneSource, target.ColorView, target.ColorFormat, target.Width, target.Height,
						state.Settings, m_Settings.PostProcessingQuality, true, &state.SceneInputs);
					sceneSource = nullptr;
				}
				if (sceneSource) state.Processor.Blit(*sceneSource, target.ColorView, target.ColorFormat,
					target.Width, target.Height, m_Settings.UpscaleFilter);
			}
		}
		WebGPUBackend::RestoreBoundTarget(state.Caller);
		RenderApi::SetViewport(state.ViewportX, state.ViewportY, state.ViewportWidth, state.ViewportHeight);
		state.Settings = nullptr;
		state.CallerTarget = {};
		// The caller's depth no longer matches what was drawn; meshes drawn after this clear their own depth again.
		m_OwnDepthNeedsClear = true;
		if (target.IsSwapChain) WebGPUBackend::MarkSwapChainRendered();
	}

	void Renderer3D::RenderWorldUI(Scene& scene, const Camera3DView& view) {
        Diagnostics::DebugStats::Scope debugTiming(Diagnostics::DebugStats::Timing::RenderCpu);
		if (!m_IsInitialized || !m_Gpu) return;
		auto* gui = Application::GetInstance()->GetGuiRenderer();
		if (!gui) return;
		const auto target = WebGPUBackend::BeginRenderToCurrentTarget(true);
		if (!target.Valid) return;
		const auto saved = WebGPUBackend::SaveBoundTarget();
		if (!target.HasDepth) {
			auto withDepth = saved;
			withDepth.ColorView = target.ColorView;
			withDepth.ColorFormat = target.ColorFormat;
			withDepth.Width = target.Width;
			withDepth.Height = target.Height;
			withDepth.SampleCount = target.SampleCount;
			withDepth.IsSwapChain = false;
			withDepth.DepthView = m_Gpu->EnsureOwnDepth(WebGPUBackend::GetDevice(), target.Width, target.Height);
			if (!withDepth.DepthView) return;
			if (m_OwnDepthNeedsClear) {
				wgpu::RenderPassDepthStencilAttachment depth{};
				depth.view = withDepth.DepthView;
				depth.depthLoadOp = wgpu::LoadOp::Clear;
				depth.depthStoreOp = wgpu::StoreOp::Store;
				depth.depthClearValue = 1.0f;
				depth.stencilLoadOp = wgpu::LoadOp::Clear;
				depth.stencilStoreOp = wgpu::StoreOp::Store;
				wgpu::RenderPassDescriptor desc{};
				desc.depthStencilAttachment = &depth;
				auto pass = WebGPUBackend::GetFrameEncoder().BeginRenderPass(&desc);
				pass.End();
				m_OwnDepthNeedsClear = false;
			}
			WebGPUBackend::RestoreBoundTarget(withDepth);
		}
		gui->RenderWorldScene(scene, view.Projection * view.View);
		if (!target.HasDepth) {
			WebGPUBackend::RestoreBoundTarget(saved);
			if (target.IsSwapChain) WebGPUBackend::MarkSwapChainRendered();
		}
	}

	void Renderer3D::ResetViewFrame(bool explicitViews) {
		m_RenderedThisFrame = explicitViews;
		m_DrawCalls = 0;
		m_RenderedMeshes = 0;
		m_LightCount = 0;
		m_RenderedParticles = 0;
	}

	bool Renderer3D::BeginFrame() {
		ResetViewFrame(false);
		if (!m_IsInitialized || m_SkipBeginFrameRender || !m_SceneProvider) return false;

		Scene* cameraScene = nullptr;
		EntityHandle cameraEntity = entt::null;
		m_SceneProvider([&](Scene& scene) {
			if (cameraScene) return;
			const EntityHandle found = Camera3DComponent::FindMain(scene);
			if (found != entt::null) {
				cameraScene = &scene;
				cameraEntity = found;
			}
		});
		if (!cameraScene) return false;

		const auto& registry = cameraScene->GetRegistry();
		const auto& camera = registry.get<Camera3DComponent>(cameraEntity);
		const glm::dmat4 cameraWorld = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, cameraEntity);

		RenderApi::BindDefaultFramebuffer();
		RenderApi::SetClearColor(camera.ClearColor);
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
		m_OwnDepthNeedsClear = true;

		Camera3DView view = MakePreciseView(cameraWorld, camera, GetCurrentTargetAspect());
		view.LodViewId = cameraScene->GetEntityPersistentID(cameraEntity);
		const auto* postProcessing = camera.PostProcessingEnabled
			? registry.try_get<PostProcessing2DComponent>(cameraEntity) : nullptr;
		const bool postProcess = BeginPostProcess(postProcessing, camera.ClearColor, &view.Environment);
		BeginView(m_SceneProvider, cameraScene);
		RenderSky(view, cameraScene);
		RenderScenes(view);
		EndView();
		if (!Application::IsEditor()) {
			if (Gizmo::GetShowInRuntime()) QueueGizmos(view, GizmoLayerMask::Shared | GizmoLayerMask::Debug);
			FlushLines(view, true);
		}
		m_SceneProvider([&](Scene& scene) { RenderWorldUI(scene, view); });
		if (postProcess) EndPostProcess();
		m_RenderedThisFrame = true;
		return true;
	}

	void Renderer3D::BeginView(const SceneProvider& scenes, Scene* cameraScene) {
		EndView();
		if (!scenes) return;
		scenes([&](Scene& scene) { m_ViewScenes.push_back(&scene); });
		const auto camera = std::find(m_ViewScenes.begin(), m_ViewScenes.end(), cameraScene);
		if (camera != m_ViewScenes.end()) std::rotate(m_ViewScenes.begin(), camera, camera + 1);
		// The first scene drawn already reads the others' lights and casters.
		if (m_ViewScenes.size() > 1) for (Scene* scene : m_ViewScenes) Transform3DHierarchySystem::Propagate(*scene);
	}

	void Renderer3D::EndView() {
		DrawQueuedSky();
		m_ViewScenes.clear();
		m_SoloScene = nullptr;
	}

	std::span<Scene* const> Renderer3D::GetLightScenes(Scene& scene) {
		if (std::find(m_ViewScenes.begin(), m_ViewScenes.end(), &scene) != m_ViewScenes.end()) return m_ViewScenes;
		m_SoloScene = &scene;
		return { &m_SoloScene, 1 };
	}

	void Renderer3D::RenderSky(const Camera3DView& view, Scene* lightScene) {
        Diagnostics::DebugStats::Scope debugTiming(Diagnostics::DebugStats::Timing::RenderCpu);
		if (!m_IsInitialized || !m_Gpu || !m_ViewOptions.Skybox || view.Environment.Background != CameraBackground::Skybox) return;
		if (QueuedScenePass(WebGPUBackend::BeginRenderToCurrentTarget(true))) m_PostProcess->Sky = { view, lightScene };
		else DrawSky(view, lightScene);
	}

	void Renderer3D::DrawQueuedSky() {
		if (!m_PostProcess || !m_PostProcess->Sky) return;
		const PostProcessState::QueuedSky sky = *std::exchange(m_PostProcess->Sky, std::nullopt);
		DrawSky(sky.View, sky.LightScene);
	}

	void Renderer3D::DrawSky(const Camera3DView& view, Scene* lightScene) {
		FUNKE_PROFILE_SCOPE("Renderer3D.Sky");
		GpuState& gpu = *m_Gpu;
		if (gpu.SkySubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();

		const auto target = WebGPUBackend::BeginRenderToCurrentTarget(true);
		if (!target.Valid) return;
		MultisampledScenePass* const queued = QueuedScenePass(target);
		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::Queue queue = WebGPUBackend::GetQueue();
		if (!device || !queue) return;
		const Camera3DEnvironment& environment = view.Environment;

		// A Skybox material replaces the gradient; one that cannot draw falls back to the magenta sky, then the gradient.
		wgpu::RenderPipeline pipeline;
		wgpu::BindGroup customGroup;
		if (environment.SkyboxMaterial != 0) {
			const Material* material = MaterialLibrary::Get(environment.SkyboxMaterial);
			const CustomShaderProgram* program = material && material->Shader != 0 && m_ViewOptions.AllowsShader(material->Shader)
				? CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::Skybox) : nullptr;
			for (int attempt = 0; attempt < 2 && program && gpu.CustomBindings.IsInitialized(); ++attempt) {
				pipeline = gpu.GetCustomSkyPipeline(target.ColorFormat, target.SampleCount, *program, queued && target.HasDepth);
				customGroup = pipeline ? gpu.CustomBindings.GetGroup(environment.SkyboxMaterial, material, *program) : nullptr;
				if (pipeline && customGroup) break;
				pipeline = nullptr;
				program = program->IsFallback ? nullptr : CustomShaderGpu::GetFallback(ShaderTarget::Skybox);
			}
			if (pipeline) {
				const ShaderGlobals globals = CustomMaterialBindings::MakeGlobals(view.View, view.Projection, view.Position,
					target.Width, target.Height);
				gpu.CustomBindings.FlushForGlobals(globals);
				gpu.CustomBindings.WriteGlobals(globals);
			}
		}
		if (!pipeline) {
			customGroup = nullptr;
			pipeline = gpu.GetSkyPipeline(device, target.ColorFormat, target.SampleCount, queued && target.HasDepth);
		}
		if (!pipeline) return;

		SkyUniforms sky{};
		sky.InverseViewProjection = glm::inverse(view.Projection * glm::mat4(glm::mat3(view.View)));
		sky.Top = ToVec4(environment.SkyTop);
		sky.Horizon = ToVec4(environment.SkyHorizon);
		sky.Ground = ToVec4(environment.SkyGround);
		glm::vec3 lightDirection(0.0f, -1.0f, 0.0f);
		Color lightColor(1.0f, 1.0f, 1.0f, 1.0f);
		bool hasSun = false;
		if (lightScene && environment.SunSize > 0.0f) {
			hasSun = FindMainDirectionalLight(GetLightScenes(*lightScene), lightDirection, lightColor);
		}
		const float sunRadius = glm::radians(std::clamp(environment.SunSize, 0.0f, 45.0f));
		sky.SunDirection = glm::vec4(-lightDirection, std::cos(sunRadius));
		// The disc reads as a light source, so it is pulled towards white.
		const glm::vec3 sunColor = glm::mix(glm::vec3(lightColor.r, lightColor.g, lightColor.b), glm::vec3(1.0f), 0.6f);
		// A probe leaves the disc out, like the captured sky: the light's own highlight already stands for it.
		sky.SunColor = glm::vec4(sunColor, hasSun && !gpu.ProbeCaptureActive ? 1.0f : 0.0f);
		sky.Params = glm::vec4(IsSrgbFormat(target.ColorFormat) || gpu.ProbeCaptureActive ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
		queue.WriteBuffer(gpu.SkyUniformBuffer, 0, &sky, sizeof(sky));

		const auto drawSky = [pipeline, skyGroup = gpu.SkyBindGroup, customGroup](const wgpu::RenderPassEncoder& pass) {
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, skyGroup);
			if (customGroup) pass.SetBindGroup(k_CustomShaderGroup, customGroup);
			pass.Draw(3);
		};
		++m_DrawCalls;
		if (queued) {
			queued->Add("renderer3d-sky", drawSky);
			gpu.SkySubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
			return;
		}

		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!encoder) return;
		wgpu::RenderPassColorAttachment colorAttachment{};
		colorAttachment.view = target.ColorView;
		colorAttachment.loadOp = wgpu::LoadOp::Load;
		colorAttachment.storeOp = wgpu::StoreOp::Store;
		colorAttachment.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = gpu.ProbeCaptureActive ? "renderer3d-probe-sky" : gpu.MirrorPassActive ? "renderer3d-reflection-sky" : "renderer3d-sky";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAttachment;
		GpuPassTrace passTrace(encoder, passDesc);

		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		drawSky(pass);
		pass.End();
		passTrace.Resolve();

		gpu.SkySubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
		if (target.IsSwapChain) {
			WebGPUBackend::MarkSwapChainRendered();
		}
	}

	void Renderer3D::RenderScenes(const Camera3DView& view) {
		if (!m_ViewScenes.empty()) DrawScenes(m_ViewScenes, view);
	}

	void Renderer3D::RenderScene(Scene& scene, const Camera3DView& view) {
		Scene* const scenes[] = { &scene };
		DrawScenes(scenes, view);
	}

	void Renderer3D::DrawScenes(std::span<Scene* const> scenes, const Camera3DView& view) {
        Diagnostics::DebugStats::Scope debugTiming(Diagnostics::DebugStats::Timing::RenderCpu);
		if (!m_IsInitialized || !m_Gpu) return;
		if (m_PostProcess && m_PostProcess->Active) {
			// Empty/sky-only scenes still need the real camera for depth reconstruction.
			m_PostProcess->SceneInputs.View = view.RelativeView(view.RenderOrigin());
			m_PostProcess->SceneInputs.Projection = view.Projection;
			m_PostProcess->SceneInputs.Position = view.RelativePosition(view.RenderOrigin());
            m_PostProcess->SceneInputs.WorldOrigin = view.RenderOrigin();
		}
		FUNKE_PROFILE_SCOPE("Renderer3D.RenderScene");
		for (Scene* scene : scenes) {
			Transform3DHierarchySystem::Propagate(*scene);
			if (!m_Prewarms.empty()) RunPrewarms(*scene);
		}
		// Before any mesh pass of this view (a planar reflection's too): may capture and filter the sky.
		m_Gpu->PrepareEnvironment(view.Environment, GetLightScenes(*scenes.front()), m_ViewOptions);
		// Before the reflection probes, whose captures show its light.
		UpdateLightProbeVolumes(scenes, view);
		UpdateReflectionProbes(scenes, view);
		RenderPlanarReflections(scenes, view);
		DrawQueuedSky();
		RenderMeshes(scenes, view);
		// Particle billboards would cover the edges.
		if (m_ViewOptions.Particles && RenderApi::GetPolygonMode() != PolygonMode::Wireframe) RenderParticles(scenes, view);
		m_Gpu->ClearReflections();
	}
} // namespace Funke

#include "pch.hpp"
#include "Graphics/GameViewsInternal.hpp"

#include "Components/Graphics/CameraOutput.hpp"
#include "Components/Tags.hpp"
#include "Core/Window.hpp"
#include "Core/EngineModules.hpp"
#include "Scene/SceneManager.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/GizmoRenderer.hpp"
#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Graphics/RenderApi.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Scene/Scene.hpp"
#if FUNKE_WITH_2D
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Graphics/Renderer2D.hpp"
#include <glm/gtc/matrix_transform.hpp>
#endif
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#endif
#include <algorithm>
#include <array>
#include <memory>
#include <tuple>

namespace Funke::GameViews {
	namespace {
		struct Target {
			Framebuffer Buffer;
			uint64_t SceneId = 0;
			EntityHandle Camera = entt::null;
		};

		struct Resources {
			PostProcessor Compositor;
			std::array<Target, k_MaxViews> Targets;
		};
		std::unique_ptr<Resources> s_Resources;
		const OutputMapping* s_Output = nullptr;

		std::vector<View> Collect(const Scenes& scenes, bool include2D, bool include3D) {
			std::vector<View> views;
			scenes([&](Scene& scene) {
				auto collect = [&]<class Camera, class Transform>(bool is3D) {
					auto cameras = scene.GetRegistry().view<Camera, Transform>(entt::exclude<DisabledTag>);
					for (auto entity : cameras) {
						const auto& output = cameras.template get<Camera>(entity).Output;
						if (output.Target == CameraTarget::Automatic) continue;
						views.push_back({ &scene, entity, output, is3D, static_cast<uint64_t>(scene.GetSceneId()),
							static_cast<uint64_t>(scene.GetEntityPersistentID(entity)) });
					}
				};
#if FUNKE_WITH_2D
				if (include2D) collect.operator()<Camera2DComponent, Transform2DComponent>(false);
#endif
#if FUNKE_WITH_3D
				if (include3D) collect.operator()<Camera3DComponent, Transform3DComponent>(true);
#endif
			});
			std::sort(views.begin(), views.end(), [](const View& a, const View& b) {
				return std::tie(a.Output.Order, a.SceneId, a.CameraId, a.Is3D) < std::tie(b.Output.Order, b.SceneId, b.CameraId, b.Is3D);
			});
			return views;
		}

#if FUNKE_WITH_2D
		void DrawSprites(const Scenes& scenes, Renderer2D& renderer, const View& view, float aspect) {
			auto& camera = view.Owner->GetComponent<Camera2DComponent>(view.Entity);
			camera.UpdateViewport();
			const auto& transform = view.Owner->GetComponent<Transform2DComponent>(view.Entity);
			const auto p = transform.Position;
			const float angle = transform.Rotation;
			const float h = camera.GetOrthographicSize() * camera.GetZoom();
			const float w = h * aspect;
			const auto rotation = glm::rotate(glm::mat4(1), -angle, glm::vec3(0, 0, 1));
			const auto vp = glm::ortho(-w, w, -h, h, -1.0f, 1.0f) * glm::translate(rotation, glm::vec3(-p.x, -p.y, 0));
			renderer.RenderScenesWithVP(scenes, vp, SpriteBounds(view, aspect), &camera);
			if (Gizmo::GetShowInRuntime()) GizmoRenderer2D::RenderWithVP(vp, GizmoLayerMask::Shared | GizmoLayerMask::Debug);
		}
#endif
#if FUNKE_WITH_3D
		void DrawMeshes(const Scenes& scenes, Renderer3D& renderer, const View& view, float aspect, Color clear) {
			auto& registry = view.Owner->GetRegistry();
			const auto& camera = registry.get<Camera3DComponent>(view.Entity);
			auto eye = Renderer3D::MakePreciseView(Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, view.Entity), camera, aspect);
			eye.LodViewId = view.CameraId;
			const auto* effects = camera.PostProcessingEnabled ? registry.try_get<PostProcessing2DComponent>(view.Entity) : nullptr;
			const bool post = renderer.BeginPostProcess(effects, clear);
			if (view.Output.Clear == CameraClear::Background) renderer.RenderSky(eye, view.Owner);
			scenes([&](Scene& scene) { renderer.RenderScene(scene, eye); });
			if (Gizmo::GetShowInRuntime()) {
				renderer.QueueGizmos(eye, GizmoLayerMask::Shared | GizmoLayerMask::Debug);
				renderer.FlushLines(eye, true);
			}
			scenes([&](Scene& scene) { renderer.RenderWorldUI(scene, eye); });
			if (post) renderer.EndPostProcess();
		}
#endif
	}

	const OutputMapping* CurrentOutput() { return s_Output; }

	const Framebuffer* GetTarget(const Scene& scene, EntityHandle camera) {
		if (s_Resources && camera != entt::null) {
			for (const auto& target : s_Resources->Targets)
				if (target.SceneId == static_cast<uint64_t>(scene.GetSceneId()) && target.Camera == camera)
					return &target.Buffer;
		}
		return nullptr;
	}

	bool HasOutputs() { return s_Resources != nullptr; }
	void Shutdown() { s_Resources.reset(); }

	std::vector<View> CollectForScene(Scene& scene) {
		return Collect([&](const auto& render) {
			if (scene.IsDetached()) render(scene);
			else SceneManager::ForeachLoadedScene(render);
		}, EngineModules::IsActive(EngineModule::TwoD), EngineModules::IsActive(EngineModule::ThreeD));
	}

#if FUNKE_WITH_2D
	AABB SpriteBounds(const View& view, float aspect) {
		const auto& camera = view.Owner->GetComponent<Camera2DComponent>(view.Entity);
		const auto& transform = view.Owner->GetComponent<Transform2DComponent>(view.Entity);
		const float h = camera.GetOrthographicSize() * camera.GetZoom();
		const float w = h * aspect;
		const float c = std::abs(std::cos(transform.Rotation)), s = std::abs(std::sin(transform.Rotation));
		return AABB::Create(transform.Position, Vec2(c * w + s * h, s * w + c * h));
	}
#endif

	PointerView FindCamera(Scene& scene, int width, int height, Vec2 pixel, bool want3D, Scene*& owner, EntityHandle& entity) {
		owner = nullptr;
		entity = entt::null;
		const auto views = CollectForScene(scene);
		if (views.empty()) return PointerView::Automatic;
		const View* hit = nullptr;
		size_t used = 0;
		for (const auto& view : views) {
			const auto rect = view.Output.Pixels(width, height);
			if (!rect.Width || !rect.Height) continue;
			if (used++ == k_MaxViews) break;
			if (view.Output.Target != CameraTarget::Screen || !rect.Contains(pixel.x, pixel.y)) continue;
			if (view.Is3D == want3D) hit = &view;
			else if (view.Output.Clear == CameraClear::Background) hit = nullptr;
		}
		if (!hit) return PointerView::Miss;
		owner = hit->Owner;
		entity = hit->Entity;
		return PointerView::Projected;
	}

	PointerView WorldPointer(Scene& scene, int width, int height, Vec2 pixel, glm::mat4& vp, Vec2& ndc) {
		Scene* owner;
		EntityHandle entity;
		const auto result = FindCamera(scene, width, height, pixel, true, owner, entity);
#if FUNKE_WITH_3D
		if (result == PointerView::Projected) {
			const auto& registry = owner->GetRegistry();
			const auto& camera = registry.get<Camera3DComponent>(entity);
			const auto rect = camera.Output.Pixels(width, height);
			auto eye = Renderer3D::MakeView(Transform3DHierarchySystem::ComputeWorldMatrix(registry, entity),
				camera, static_cast<float>(rect.Width) / rect.Height);
			vp = eye.Projection * eye.View;
			ndc = { (pixel.x - rect.X) * 2 / rect.Width - 1, 1 - (pixel.y - rect.Y) * 2 / rect.Height };
		}
#endif
		return result;
	}

	bool Render(const Scenes& scenes, Renderer2D* sprites, Renderer3D* meshes, GuiRenderer* ui, Framebuffer* destination) {
		const auto views = Collect(scenes, sprites != nullptr, meshes != nullptr);
		if (views.empty()) {
			Shutdown();
			return false;
		}
		if (!s_Resources) s_Resources = std::make_unique<Resources>();
		auto& resources = *s_Resources;
		if (!resources.Compositor.IsInitialized() && !resources.Compositor.Initialize()) return false;
		if (destination) RenderApi::BindFramebuffer(*destination);
		else RenderApi::BindDefaultFramebuffer();
		const auto caller = WebGPUBackend::SaveBoundTarget();
		const auto surface = WebGPUBackend::BeginRenderToCurrentTarget();
		if (!surface.Valid) return false;
		const auto* viewport = destination ? nullptr : Window::GetMainViewport();
		const int width = viewport ? viewport->GetWidth() : static_cast<int>(surface.Width);
		const int height = viewport ? viewport->GetHeight() : static_cast<int>(surface.Height);
		const int x = viewport ? viewport->GetOffsetX() : 0;
		const int y = viewport ? viewport->GetOffsetY() : 0;
		const Color previousClear = RenderApi::GetClearColor();
		RenderApi::SetViewport(0, 0, surface.Width, surface.Height);
		RenderApi::SetClearColor(Color::Black());
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
#if FUNKE_WITH_2D
		const bool compose = sprites && sprites->IsComposingOverTarget();
		if (sprites) {
			if (!destination) sprites->ResetViewFrame();
			sprites->SetComposeOverTarget(false);
		}
#endif
#if FUNKE_WITH_3D
		if (meshes && !destination) meshes->ResetViewFrame(true);
#endif
		size_t used = 0;
		for (auto& target : resources.Targets) target.Camera = entt::null;
		for (const auto& view : views) {
			const auto rect = view.Output.Pixels(width, height);
			if (!rect.Width || !rect.Height) continue;
			if (used == resources.Targets.size()) {
				FNK_CORE_WARN_TAG("GameViews", "Only the first {} ordered camera views can render", used);
				break;
			}
			auto& target = resources.Targets[used++];
			auto& buffer = target.Buffer;
			if ((!buffer.IsValid() || buffer.GetWidth() != rect.Width || buffer.GetHeight() != rect.Height)
				&& !buffer.Recreate(rect.Width, rect.Height)) continue;
			Color clear(0, 0, 0, 0);
			if (view.Output.Clear == CameraClear::Background) {
#if FUNKE_WITH_2D
				if (!view.Is3D) clear = view.Owner->GetComponent<Camera2DComponent>(view.Entity).GetClearColor();
#endif
#if FUNKE_WITH_3D
				if (view.Is3D) clear = view.Owner->GetComponent<Camera3DComponent>(view.Entity).ClearColor;
#endif
				clear.a = 1;
			}
			RenderApi::BindFramebuffer(buffer);
			RenderApi::SetViewport(0, 0, rect.Width, rect.Height);
			RenderApi::SetClearColor(clear);
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			const float aspect = static_cast<float>(rect.Width) / rect.Height;
#if FUNKE_WITH_2D
			if (!view.Is3D) DrawSprites(scenes, *sprites, view, aspect);
#endif
#if FUNKE_WITH_3D
			if (view.Is3D) {
				const OutputMapping mapping{ view.CameraId, destination || view.Output.Target == CameraTarget::Texture
					? CameraPixels{} : CameraPixels{ x + rect.X, y + rect.Y, rect.Width, rect.Height } };
				struct RestoreOutput {
					const OutputMapping* Previous;
					~RestoreOutput() { s_Output = Previous; }
				} restore{ std::exchange(s_Output, &mapping) };
				DrawMeshes(scenes, *meshes, view, aspect, clear);
			}
#endif
			// Submit before another camera can rewrite shared uniforms, shadow maps or effect intermediates.
			WebGPUBackend::RestoreBoundTarget(caller);
			if (view.Output.Target == CameraTarget::Texture) {
				target.SceneId = view.SceneId;
				target.Camera = view.Entity;
			} else {
				RenderApi::SetViewport(x + rect.X, y + rect.Y, rect.Width, rect.Height);
				resources.Compositor.Blit(buffer, surface.ColorView, surface.ColorFormat, rect.Width, rect.Height);
			}
		}
		for (; used < resources.Targets.size(); ++used) resources.Targets[used].Buffer.Destroy();
#if FUNKE_WITH_2D
		if (sprites) sprites->SetComposeOverTarget(compose);
#endif
		RenderApi::SetClearColor(previousClear);
		RenderApi::SetViewport(x, y, width, height);
		if (ui) scenes([&](Scene& scene) { ui->RenderScene(scene, false); });
		return true;
	}
}

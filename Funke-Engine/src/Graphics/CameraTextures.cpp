#include "pch.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Graphics/RenderViewOptions.hpp"
#if FUNKE_WITH_2D
#include "Graphics/Renderer2D.hpp"
#endif
#if FUNKE_WITH_3D
#include "Graphics/Renderer3D.hpp"
#endif

#include "Core/EngineModules.hpp"
#include "Core/Window.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#if FUNKE_WITH_RENDER
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/GameViewsInternal.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/GuiRenderer.hpp"
#endif
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace Funke::CameraTextures {
	namespace {
		constexpr int k_MaxSize = 4096;
		constexpr int k_MaxPreviewSize = 16384; // EditorBridge::ParseSize

		struct Entry {
			uint64_t SceneId = 0;
			EntityHandle Camera = entt::null;
			// A detached preview is outside SceneManager. Entity holds a weak scene lifetime.
			Entity DetachedCamera = Entity::Null;
			bool Is3D = false;
			Framebuffer Buffer;
			uint64_t Texture = 0;
			int Width = 0, Height = 0;          // the texture's
			int RequestWidth = 0, RequestHeight = 0;
			UpdateMode Mode = UpdateMode::EveryFrame;
			bool Acquired = false, Preview = false;
			std::optional<uint64_t> EditorOverlay;
			bool Pending = true;
			bool ScreenUI = false;
			bool HideEditorHidden = false;
			GameViews::Overlays Overlays;
			std::optional<RenderViewOptions> Options;
			uint64_t RenderCount = 0;
			RenderGeometryStats Geometry;
		};
		std::vector<std::unique_ptr<Entry>> s_Entries;
#if FUNKE_WITH_RENDER
		// Its own renderer: the screen's keeps per-frame GPU state, and these passes must not reach the OS overlays.
		std::unique_ptr<GuiRenderer> s_ScreenUI;

		// Into the bound camera target: layout at the surface size, the ortho projection scales it onto the texture.
		void DrawScreenUI(const GameViews::Scenes& scenes, const Framebuffer& buffer, int width, int height) {
			if (!s_ScreenUI) {
				s_ScreenUI = std::make_unique<GuiRenderer>();
				s_ScreenUI->Initialize();
				s_ScreenUI->SetPresentsOverlays(false);
			}
			RenderApi::BindFramebuffer(buffer);
			RenderApi::SetViewport(0, 0, width, height);
			scenes([&](Scene& scene) { s_ScreenUI->RenderScene(scene, false); });
		}
#endif

		uint64_t SceneKey(const Scene& scene) { return static_cast<uint64_t>(scene.GetSceneId()); }

		Entry* Find(uint64_t sceneId, EntityHandle camera, bool is3D) {
			for (auto& entry : s_Entries)
				if (entry->SceneId == sceneId && entry->Camera == camera && entry->Is3D == is3D) return entry.get();
			return nullptr;
		}

		CameraOutput* OutputOf(Scene& scene, EntityHandle camera, bool is3D) {
			if (!scene.IsValid(camera)) return nullptr;
#if FUNKE_WITH_2D
			if (!is3D)
				if (auto* c = scene.GetRegistry().try_get<Camera2DComponent>(camera)) return &c->Output;
#endif
#if FUNKE_WITH_3D
			if (is3D)
				if (auto* c = scene.GetRegistry().try_get<Camera3DComponent>(camera)) return &c->Output;
#endif
			(void)is3D;
			return nullptr;
		}

		void SurfaceSize(int& width, int& height) {
			const auto region = Window::GetUIRegion();
			const auto* viewport = Window::GetMainViewport();
			width = region.IsActive() ? region.Width : viewport ? viewport->GetWidth() : 0;
			height = region.IsActive() ? region.Height : viewport ? viewport->GetHeight() : 0;
		}

		// Requested size, else the output rectangle's share of the game surface.
		void TargetSize(const Entry& entry, const CameraOutput& output, int& width, int& height) {
			if (entry.RequestWidth > 0 && entry.RequestHeight > 0) {
				width = entry.RequestWidth;
				height = entry.RequestHeight;
			}
			else {
				int surfaceWidth, surfaceHeight;
				SurfaceSize(surfaceWidth, surfaceHeight);
				const auto rect = output.Pixels(surfaceWidth, surfaceHeight);
				width = rect.Width;
				height = rect.Height;
			}
			const int limit = entry.Preview ? k_MaxPreviewSize : k_MaxSize;
			width = std::clamp(width, 0, limit);
			height = std::clamp(height, 0, limit);
		}

		void Destroy(Entry& entry) {
#if FUNKE_WITH_RENDER
			if (entry.Texture) TextureManager::DestroyRuntimeTexture(entry.Texture);
#endif
			entry.Texture = 0;
			entry.Buffer.Destroy();
		}

		void Erase(Entry* target) {
			auto it = std::find_if(s_Entries.begin(), s_Entries.end(), [&](const auto& e) { return e.get() == target; });
			if (it == s_Entries.end()) return;
			Destroy(**it);
			s_Entries.erase(it);
		}

		bool EnsureTexture(Entry& entry, int width, int height) {
#if FUNKE_WITH_RENDER
			if (width <= 0 || height <= 0) return false;
			if (entry.Texture && TextureManager::GetRuntimeTextureHandle(entry.Texture).IsValid()) {
				if (entry.Width == width && entry.Height == height) return true;
				if (!TextureManager::ResizeRuntimeTexture(entry.Texture, width, height)) return false;
			}
			else {
				const std::vector<uint8_t> cleared(static_cast<size_t>(width) * height * 4u, 0);
				entry.Texture = TextureManager::CreateRuntimeTexture(width, height, cleared.data(), Filter::Bilinear);
				if (!entry.Texture) return false;
			}
			entry.Width = width;
			entry.Height = height;
			entry.Pending = true;
			return true;
#else
			(void)entry; (void)width; (void)height;
			return false;
#endif
		}
	}

	static uint64_t AcquireTarget(Scene& scene, EntityHandle camera, bool is3D, int width, int height, UpdateMode mode, bool preview, const Scene* editorOverlay = nullptr) {
		CameraOutput* output = OutputOf(scene, camera, is3D);
		if (!output || width < 0 || height < 0) return 0;
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) {
			s_Entries.push_back(std::make_unique<Entry>());
			entry = s_Entries.back().get();
			entry->SceneId = SceneKey(scene);
			entry->Camera = camera;
			entry->Is3D = is3D;
		}
		entry->Acquired = true;
		if (scene.IsDetached()) entry->DetachedCamera = scene.GetEntity(camera);
		entry->Mode = mode;
		entry->EditorOverlay = editorOverlay ? std::optional{ SceneKey(*editorOverlay) } : std::nullopt;
		entry->RequestWidth = width;
		entry->RequestHeight = height;
		entry->Pending = true;
		entry->Preview = preview;
		if (!preview) output->Target = CameraTarget::Texture;
		int w, h;
		TargetSize(*entry, *output, w, h);
		// Without a surface yet (size 0) the texture comes with the first frame that has one.
		EnsureTexture(*entry, std::max(w, 1), std::max(h, 1));
		return entry->Texture;
	}

	uint64_t Acquire(Scene& scene, EntityHandle camera, bool is3D, int width, int height, UpdateMode mode) {
		return AcquireTarget(scene, camera, is3D, width, height, mode, false);
	}

	uint64_t AcquirePreview(Scene& scene, EntityHandle camera, bool is3D, int width, int height, const Scene* editorOverlay) {
		return AcquireTarget(scene, camera, is3D, width, height, UpdateMode::EveryFrame, true, editorOverlay);
	}

	bool IsPreview(const Scene& scene, EntityHandle camera, bool is3D) {
		const auto* entry = Find(SceneKey(scene), camera, is3D);
		return entry && entry->Preview;
	}

	RenderGeometryStats GetGeometry(const Scene& scene, EntityHandle camera, bool is3D) {
		const Entry* entry = Find(SceneKey(scene), camera, is3D);
		return entry ? entry->Geometry : RenderGeometryStats{};
	}

	bool GetInfo(const Scene& scene, EntityHandle camera, bool is3D, Info& info) {
		const Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		info.Texture = entry->Texture;
		info.Width = entry->Width;
		info.Height = entry->Height;
		info.Mode = entry->Mode;
		info.Acquired = entry->Acquired;
		info.ScreenUI = entry->ScreenUI;
		info.RenderCount = entry->RenderCount;
		return true;
	}

	bool SetUpdateMode(const Scene& scene, EntityHandle camera, bool is3D, UpdateMode mode) {
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		entry->Mode = mode;
		return true;
	}

	void RequestRender(const Scene& scene, EntityHandle camera, bool is3D) {
		if (Entry* entry = Find(SceneKey(scene), camera, is3D)) entry->Pending = true;
	}

	bool SetScreenUI(const Scene& scene, EntityHandle camera, bool is3D, bool include) {
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		if (entry->ScreenUI != include) entry->Pending = true;
		entry->ScreenUI = include;
		return true;
	}

	bool SetViewOptions(const Scene& scene, EntityHandle camera, bool is3D, const RenderViewOptions& options, bool showUI) {
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		if (entry->Options != options || entry->Overlays.ShowWorldUI != showUI) {
			entry->Options = options;
			entry->Overlays.ShowWorldUI = showUI;
			entry->Pending = true;
		}
		return true;
	}

	bool SetDrawMode(const Scene& scene, EntityHandle camera, bool is3D, DrawMode mode) {
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		if (entry->Overlays.Mode != mode) entry->Pending = true;
		entry->Overlays.Mode = mode;
		return true;
	}

	bool SetEditorPlane(const Scene& scene, EntityHandle camera, bool is3D, std::function<void(const glm::mat4&)> draw) {
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		entry->Overlays.EditorPlane = std::move(draw);
		entry->Pending = true;
		return true;
	}

	bool SetEditorGizmos2D(const Scene& scene, EntityHandle camera, bool include) {
		Entry* entry = Find(SceneKey(scene), camera, false);
		if (!entry) return false;
		entry->Overlays.EditorGizmos2D = include;
		return true;
	}

	bool SetOutline3D(const Scene& scene, EntityHandle camera, std::function<void(MeshOutline3D&)> outline) {
		Entry* entry = Find(SceneKey(scene), camera, true);
		if (!entry) return false;
		entry->Overlays.Outline3D = std::move(outline);
		entry->Pending = true;
		return true;
	}

	bool SetOverlay3D(const Scene& scene, EntityHandle camera, std::function<void(Renderer3D&)> overlay) {
		Entry* entry = Find(SceneKey(scene), camera, true);
		if (!entry) return false;
		entry->Overlays.Draw3D = std::move(overlay);
		return true;
	}

	bool SetHideEditorHidden(const Scene& scene, EntityHandle camera, bool is3D, bool hide) {
		Entry* entry = Find(SceneKey(scene), camera, is3D);
		if (!entry) return false;
		entry->HideEditorHidden = hide;
		return true;
	}

	void Release(Scene& scene, EntityHandle camera, bool is3D) {
		auto* entry = Find(SceneKey(scene), camera, is3D);
		if (CameraOutput* output = OutputOf(scene, camera, is3D); output && output->Target == CameraTarget::Texture && !(entry && entry->Preview))
			output->Target = CameraTarget::Automatic;
		Erase(entry);
	}

	const Framebuffer* GetFramebuffer(const Scene& scene, EntityHandle camera) {
		for (const auto& entry : s_Entries)
			if (entry->SceneId == SceneKey(scene) && entry->Camera == camera && entry->Buffer.IsValid()) return &entry->Buffer;
		return nullptr;
	}

	bool ViewPoint(Scene& scene, EntityHandle camera, bool is3D, float u, float v, float* out) {
		if (!out || !std::isfinite(u) || !std::isfinite(v)) return false;
		const CameraOutput* output = OutputOf(scene, camera, is3D);
		if (!output) return false;
		int width = 0, height = 0;
		if (const Entry* entry = Find(SceneKey(scene), camera, is3D); entry && entry->Width > 0) {
			width = entry->Width;
			height = entry->Height;
		}
		else {
			Entry probe;
			TargetSize(probe, *output, width, height);
		}
		if (width <= 0 || height <= 0) return false;
		const float aspect = static_cast<float>(width) / static_cast<float>(height);
#if FUNKE_WITH_2D
		if (!is3D) {
			auto& registry = scene.GetRegistry();
			const auto* cam = registry.try_get<Camera2DComponent>(camera);
			const auto* transform = registry.try_get<Transform2DComponent>(camera);
			if (!cam || !transform) return false;
			// Inverse of GameViews' sprite view-projection.
			const float h = cam->GetOrthographicSize() * cam->GetZoom(), w = h * aspect;
			const float x = (u * 2 - 1) * w, y = (1 - v * 2) * h;
			const float c = std::cos(transform->Rotation), s = std::sin(transform->Rotation);
			out[0] = transform->Position.x + c * x - s * y;
			out[1] = transform->Position.y + s * x + c * y;
			return true;
		}
#endif
#if FUNKE_WITH_3D
		if (is3D) {
			auto& registry = scene.GetRegistry();
			const auto* cam = registry.try_get<Camera3DComponent>(camera);
			if (!cam) return false;
			const auto world = Transform3DHierarchySystem::ComputeWorldMatrix(registry, camera);
			const glm::vec2 size(static_cast<float>(width), static_cast<float>(height));
			const auto ray = Camera3DComponent::ScreenPointToRay(world, *cam, { u * size.x, v * size.y }, size);
			out[0] = ray.Origin.x; out[1] = ray.Origin.y; out[2] = ray.Origin.z;
			out[3] = ray.Direction.x; out[4] = ray.Direction.y; out[5] = ray.Direction.z;
			return true;
		}
#endif
		(void)aspect;
		return false;
	}

	size_t GetCount() { return s_Entries.size(); }

	void Render(Renderer2D* sprites, Renderer3D* meshes, const GameViews::Scenes* provider) {
#if FUNKE_WITH_RENDER && (FUNKE_WITH_2D || FUNKE_WITH_3D)
		const GameViews::Scenes scenes = provider ? *provider
			: GameViews::Scenes([](const auto& render) { SceneManager::ForeachLoadedScene(render); });
		// Headless: scripts still get their textures at the right size and see them "rendered", only the picture is missing.
		const bool headless = RenderApi::IsHeadless();
		const bool with2D = (sprites || headless) && EngineModules::IsActive(EngineModule::TwoD);
		const bool with3D = (meshes || headless) && EngineModules::IsActive(EngineModule::ThreeD);
		auto views = GameViews::CollectTextureViews(scenes, with2D, with3D);
		// Keep explicitly acquired detached cameras isolated from both gameplay and each other.
		if (!provider) {
			std::vector<Scene*> detached;
			for (auto& entry : s_Entries) {
				Scene* owner = entry->DetachedCamera.GetScene();
				if (!owner || std::find(detached.begin(), detached.end(), owner) != detached.end()) continue;
				detached.push_back(owner);
				const auto local = GameViews::CollectTextureViews([owner](const auto& render) { render(*owner); }, with2D, with3D);
				for (const auto& view : local)
					if (Find(view.SceneId, view.Entity, view.Is3D)) views.push_back(view);
			}
		}

		// Drop entries whose camera or scene is gone; implicit ones also when the camera no longer renders to a texture.
		std::vector<Entry*> dead;
		for (auto& entry : s_Entries) {
			bool alive = !provider && entry->DetachedCamera.IsValid()
				&& OutputOf(*entry->DetachedCamera.GetScene(), entry->Camera, entry->Is3D);
			bool listed = false;
			scenes([&](Scene& scene) {
				if (SceneKey(scene) == entry->SceneId && OutputOf(scene, entry->Camera, entry->Is3D)) alive = true;
			});
			for (const auto& view : views)
				listed |= view.SceneId == entry->SceneId && view.Entity == entry->Camera && view.Is3D == entry->Is3D;
			if (!alive || (!entry->Acquired && !listed)) dead.push_back(entry.get());
		}
		for (Entry* entry : dead) Erase(entry);
		if (views.empty()) return;

		const auto caller = WebGPUBackend::SaveBoundTarget();
		uint32_t vx = 0, vy = 0, vw = 0, vh = 0;
		const bool hadViewport = WebGPUBackend::GetCachedViewport(vx, vy, vw, vh);
		const Color previousClear = RenderApi::GetClearColor();
		auto encoderReady = false;
		for (const auto& view : views) {
			Entry* entry = Find(view.SceneId, view.Entity, view.Is3D);
			if (!entry) {
				s_Entries.push_back(std::make_unique<Entry>());
				entry = s_Entries.back().get();
				entry->SceneId = view.SceneId;
				entry->Camera = view.Entity;
				entry->Is3D = view.Is3D;
			}
			int width, height;
			TargetSize(*entry, view.Output, width, height);
			if (!EnsureTexture(*entry, width, height)) continue;
			if (entry->Mode == UpdateMode::OnDemand && !entry->Pending) continue;
			if (headless) {
				entry->Pending = false;
				++entry->RenderCount;
				continue;
			}
			auto& buffer = entry->Buffer;
			if ((!buffer.IsValid() || buffer.GetWidth() != width || buffer.GetHeight() != height)
				&& !buffer.Recreate(width, height)) continue;

			const Color clear = GameViews::ClearColor(view);
			RenderApi::BindFramebuffer(buffer);
			RenderApi::SetViewport(0, 0, width, height);
			RenderApi::SetClearColor(clear);
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			const auto before = CaptureRenderGeometryTotals();
			const GameViews::Scenes isolated = [&](const auto& render) { render(*view.Owner); };
			const auto& visible = !provider && view.Owner->IsDetached() ? isolated : scenes;
			{
				const EditorVisibility::FilterScope hidden(entry->HideEditorHidden);
				// A 3D editor camera can also draw 2D content on its editor plane.
#if FUNKE_WITH_2D
				struct RestoreSprites {
					Renderer2D* Target;
					RenderViewOptions Before;
					~RestoreSprites() { if (Target) Target->SetViewOptions(Before); }
				} restoreSprites{ entry->Options ? sprites : nullptr, sprites && entry->Options ? sprites->GetViewOptions() : RenderViewOptions{} };
				if (restoreSprites.Target) sprites->SetViewOptions(*entry->Options);
#endif
#if FUNKE_WITH_3D
				struct RestoreMeshes {
					Renderer3D* Target;
					RenderViewOptions Before;
					~RestoreMeshes() { if (Target) Target->SetViewOptions(Before); }
				} restoreMeshes{ entry->Options ? meshes : nullptr, meshes && entry->Options ? meshes->GetViewOptions() : RenderViewOptions{} };
				if (restoreMeshes.Target) meshes->SetViewOptions(*entry->Options);
#endif
				GameViews::DrawView(visible, sprites, meshes, view, static_cast<float>(width) / static_cast<float>(height), clear, entry->Overlays);
			}
			const auto geometry = CaptureRenderGeometryTotals() - before;
			// Before the copy below: images of this texture in the UI still sample the previous frame.
			if (entry->Preview) {
				// The editor itself has a screen canvas in another scene. Never feed that canvas back into its own image.
				struct RestoreRegion {
					Window::UIRegion Saved = Window::GetUIRegion();
					~RestoreRegion() { Window::SetUIRegion(Saved); }
				} restore;
				Window::SetUIRegion(0, 0, width, height);
				DrawScreenUI([&](const auto& render) {
					if (!entry->EditorOverlay) return render(*view.Owner);
					visible([&](Scene& scene) {
						if (SceneKey(scene) != *entry->EditorOverlay) render(scene);
					});
				}, buffer, width, height);
			} else if (entry->ScreenUI) DrawScreenUI(visible, buffer, width, height);
			// Submits, so the next camera cannot rewrite this one's uniforms, shadow maps or effect targets.
			WebGPUBackend::RestoreBoundTarget(caller);

			if (!buffer.CopyToRuntimeTexture(entry->Texture)) continue;
			encoderReady = true;
			entry->Pending = false;
			entry->Geometry = geometry;
			++entry->RenderCount;
		}
		if (encoderReady) WebGPUBackend::FlushCommands();
		WebGPUBackend::RestoreBoundTarget(caller);
		RenderApi::SetClearColor(previousClear);
		if (hadViewport) RenderApi::SetViewport(static_cast<int>(vx), static_cast<int>(vy), static_cast<int>(vw), static_cast<int>(vh));
#else
		(void)sprites; (void)meshes; (void)provider;
#endif
	}

	void Shutdown() {
		for (auto& entry : s_Entries) Destroy(*entry);
		s_Entries.clear();
#if FUNKE_WITH_RENDER
		if (s_ScreenUI) s_ScreenUI->Shutdown();
		s_ScreenUI.reset();
#endif
	}
}

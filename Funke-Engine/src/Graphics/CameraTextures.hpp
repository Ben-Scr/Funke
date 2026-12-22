#pragma once
#include "Core/Export.hpp"
#include "Graphics/GameViews.hpp"
#include "Graphics/RenderStatistics.hpp"
#include "Scene/EntityHandle.hpp"

#include <cstddef>
#include <functional>
#include <cstdint>

namespace Funke {
	struct RenderViewOptions;
	class Framebuffer;
	class Renderer2D;
	class Renderer3D;
	struct MeshOutline3D;
	class Scene;

	// Cameras whose output target is Texture render into a runtime texture (TextureManager UUID) instead of the
	// screen; UI images and sprites show it like any texture. The UUID stays the same when the size changes.
	namespace CameraTextures {
		enum class UpdateMode : uint8_t { EveryFrame, OnDemand };
		enum class DrawMode : uint8_t { Default, Triangle, Mixed };

		struct Info {
			uint64_t Texture = 0;
			int Width = 0, Height = 0;
			UpdateMode Mode = UpdateMode::EveryFrame;
			// Requested through Acquire; implicit entries follow the output rectangle and die with the camera's output.
			bool Acquired = false;
			bool ScreenUI = false;
			uint64_t RenderCount = 0;
		};

		// Switches the camera to a Texture output of this size (0: the output rectangle's share of the game surface)
		// and returns the texture UUID, 0 without a GPU or camera. is3D picks Camera3D over Camera2D.
		FUNKE_API uint64_t Acquire(Scene& scene, EntityHandle camera, bool is3D, int width, int height,
			UpdateMode mode = UpdateMode::EveryFrame);
		// Game View mirrors a screen camera and its scene UI without changing the authored target or main-camera lookup.
		// With an editor overlay, include the other loaded scenes' canvases and exclude the editor itself.
		FUNKE_API uint64_t AcquirePreview(Scene& scene, EntityHandle camera, bool is3D, int width, int height,
			const Scene* editorOverlay = nullptr);
		bool IsPreview(const Scene& scene, EntityHandle camera, bool is3D);
		FUNKE_API bool GetInfo(const Scene& scene, EntityHandle camera, bool is3D, Info& info);
		// Geometry in the last frame copied to this camera's texture, excluding other cameras and screen UI.
		FUNKE_API RenderGeometryStats GetGeometry(const Scene& scene, EntityHandle camera, bool is3D);
		// A view nobody sees can stop rendering without giving up its texture. Back to EveryFrame draws the next frame.
		FUNKE_API bool SetUpdateMode(const Scene& scene, EntityHandle camera, bool is3D, UpdateMode mode);
		// OnDemand cameras render once at the next frame.
		FUNKE_API void RequestRender(const Scene& scene, EntityHandle camera, bool is3D);
		// Draws the screen UI of the rendered scenes over the camera's picture, laid out at the game surface's size and
		// scaled to the texture, so the texture shows what the screen does. UI images of camera textures show their
		// previous frame, so a view of its own texture repeats instead of recursing. False without a texture.
		FUNKE_API bool SetScreenUI(const Scene& scene, EntityHandle camera, bool is3D, bool include);
		// Draw shaded geometry, triangle edges, or both on this camera only.
		FUNKE_API bool SetViewOptions(const Scene& scene, EntityHandle camera, bool is3D, const RenderViewOptions& options, bool showUI);
		FUNKE_API bool SetDrawMode(const Scene& scene, EntityHandle camera, bool is3D, DrawMode mode);
		// Draw the editor's XY content through this camera after geometry, before editor gizmos.
		FUNKE_API bool SetEditorPlane(const Scene& scene, EntityHandle camera, bool is3D, std::function<void(const glm::mat4&)> draw);
		// Include the EditorOnly layer of world-space gizmos on this 2D camera.
		FUNKE_API bool SetEditorGizmos2D(const Scene& scene, EntityHandle camera, bool include);
		// Supply the current mesh selection before this camera submits geometry. The callback
		// lives until replaced or the texture is released, just like SetOverlay3D.
		FUNKE_API bool SetOutline3D(const Scene& scene, EntityHandle camera, std::function<void(MeshOutline3D&)> outline);
		// Queue world-space lines for this camera only. The callback lives until replaced or the texture is released.
		FUNKE_API bool SetOverlay3D(const Scene& scene, EntityHandle camera, std::function<void(Renderer3D&)> overlay);
		// An editor view: entities with EditorHiddenTag (the hierarchy's eye) are left out of this camera's picture.
		FUNKE_API bool SetHideEditorHidden(const Scene& scene, EntityHandle camera, bool is3D, bool hide);
		// Frees the texture; the camera's output returns to Automatic.
		FUNKE_API void Release(Scene& scene, EntityHandle camera, bool is3D);
		// Borrowed until the next Render or Release.
		FUNKE_API const Framebuffer* GetFramebuffer(const Scene& scene, EntityHandle camera);
		// A texture point (0..1, top-left origin) as a 2D world point (out[0..1]) or a 3D ray (origin out[0..2],
		// direction out[3..5]) of the camera at the texture's aspect.
		FUNKE_API bool ViewPoint(Scene& scene, EntityHandle camera, bool is3D, float u, float v, float* out);
		FUNKE_API size_t GetCount();

		// Once per frame before any view draws (game views, editor panels); main thread. Scenes default to the loaded ones.
		FUNKE_API void Render(Renderer2D* sprites, Renderer3D* meshes, const GameViews::Scenes* scenes = nullptr);
		void Shutdown();
	}
}

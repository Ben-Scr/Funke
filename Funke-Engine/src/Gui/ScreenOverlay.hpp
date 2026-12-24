#pragma once
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"
#include <glm/mat4x4.hpp>
#include <cstdint>
#include <span>
#include <vector>

namespace Funke {
	class Scene;
	struct GuiInstance;
	struct TextDrawCmd;
	struct ScreenOverlay;

	// One entry per visible output pass, back to front. The viewport uses window pixels.
	struct OverlayPresentation {
		ScreenOverlay* Layer;
		glm::mat4 CanvasToClip;
		uint64_t Camera;
		int X, Y, Width, Height;
	};

	struct ScreenInput {
		float Width, Height, X, Y, Wheel, Seconds;
		bool Enabled, Down, Held, Up;
		bool Next, Previous, Left, Right, Activate, Cancel;
	};

	// Resolved widget geometry in top-left canvas pixels, independent of the UI package.
	struct OverlayItem {
		uint64_t Id = 0;
		float X = 0, Y = 0, Width = 0, Height = 0;
	};

	// Main thread. The owner detaches before scene destruction or package unload.
	// A scene holds any number of screen overlays (layers) and one overlay per world UI root.
	struct ScreenOverlay {
		using PresentationCallback = void (*)(std::span<const OverlayPresentation>);
		FUNKE_API static void SetPresentationCallback(PresentationCallback callback);
		// Fails only for a second overlay on the same world root.
		FUNKE_API static bool Attach(const Scene& scene, ScreenOverlay& overlay);
		FUNKE_API static void Detach(const Scene& scene, ScreenOverlay& overlay);
		// The frontmost overlay on the root.
		FUNKE_API static ScreenOverlay* Find(const Scene& scene, EntityHandle root = entt::null);
		// Front to back: screen layers by descending Order (newest first among equals), then world canvases.
		FUNKE_API static std::span<ScreenOverlay* const> All(const Scene& scene);
		// Moves an attached overlay to its place for the new order; it goes in front of overlays with the same order.
		FUNKE_API static void SetOrder(const Scene& scene, ScreenOverlay& overlay, int order);
		FUNKE_API static bool Project(Scene& scene, EntityHandle root, float width, float height, float& x, float& y);

		EntityHandle WorldRoot = entt::null;
		int Order = 0;
		bool PointerCaptured = false;
		bool NavigationCaptured = false;
		virtual EntityHandle DesignOwner() const { return entt::null; }
		virtual bool DesignSize(float&, float&) { return false; }
		// Id zero picks the frontmost visible item under the cursor.
		virtual bool DesignItem(float, float, OverlayItem&) { return false; }
		virtual bool CapturesTouch(int64_t) const { return false; }
		virtual void Update(const ScreenInput& input) = 0;
		// A value that stays the same as long as Paint would append exactly the same draws for this size; zero when that
		// is unknown. The renderer then draws the canvas from its last frame's buffers and skips Paint.
		virtual uint64_t PaintToken(float, float) { return 0; }
		// Append in paint order above the scene. Text views must survive the render pass.
		virtual void Paint(float width, float height, std::vector<GuiInstance>& images,
			std::vector<TextDrawCmd>& labels) = 0;
	protected:
		~ScreenOverlay() = default;
	};
}

#pragma once
#include "Core/Export.hpp"
#include "Graphics/Instance44.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Gui/UICanvasDrawOrder.hpp"
#include "Scene/EntityHandle.hpp"

#include <glm/mat4x4.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Funke {
	class Scene;
	class SceneManager;

	class FUNKE_API GuiRenderer {
	public:
		GuiRenderer() = default;
		void Initialize();
		void Shutdown();

		void BeginFrame();
		void EndFrame();

		void RenderScene(const Scene& scene, bool renderWorld = true);
		void RenderScene(const Scene& scene, const glm::mat4& worldVP, float pixelToWorldScale, bool renderWorld = true);
		void RenderWorldScene(const Scene& scene, const glm::mat4& vp);
		static float ComputeWorldUIPixelScale();
		void SetSkipBeginFrameRender(bool skip) { m_SkipBeginFrameRender = skip; }
		// Limits BeginFrame to some loaded scenes. The editor draws only its own document into the window;
		// the edited scenes' screen UI reaches its camera textures instead.
		void SetFrameSceneFilter(std::function<bool(const Scene&)> filter) { m_FrameSceneFilter = std::move(filter); }
		// Off for offscreen copies of the screen UI (camera textures): their passes are not where the OS sees the UI.
		void SetPresentsOverlays(bool present) { m_PresentsOverlays = present; }

	private:
		void CollectAndDraw(const Scene& scene, const glm::mat4& mvp,
			float halfW, float halfH, EntityHandle worldRoot,
			const std::vector<std::pair<EntityHandle, int>>& drawOrder);
		void DrawCanvases(const Scene& scene, const glm::mat4& screenMVP,
			const glm::mat4* worldVP, float halfW, float halfH);

		// Owned text renderer so UI can render labels in screen-space
		// without going through Renderer2D's world-space text pass.
		std::unique_ptr<TextRenderer> m_TextRenderer;

		// Reused across frames so RenderScene doesn't heap-allocate per frame.
		std::vector<GuiInstance> m_InstancesScratch;
		std::vector<TextDrawCmd> m_TextScratch;
		UIDrawOrder::CanvasOrders m_CanvasOrders;
		std::function<bool(const Scene&)> m_FrameSceneFilter;

		bool m_IsInitialized = false;
		bool m_SkipBeginFrameRender = false;
		bool m_PresentsOverlays = true;
	};
}

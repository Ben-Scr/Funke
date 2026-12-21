#pragma once
#include "Collections/Color.hpp"
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"
#include "Core/KeyCode.hpp"
#include "Core/Window.hpp"
#include "DevTools/ScreenCapture.hpp"

#include <climits>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace Funke {
	class Scene;
	namespace WebGPUBackend { struct ViewportSurface; }

	struct UIWindowSpec {
		static constexpr int k_Centered = INT_MIN;
		std::string Title = "Funke";
		// Client size in display-independent units; the window is that times its display's content scale.
		int Width = 800, Height = 600;
		int MinWidth = 320, MinHeight = 200;
		// Screen position of the client area's top left in desktop coordinates; k_Centered centers it on the main window.
		int X = k_Centered, Y = k_Centered;
		bool Resizable = true;
		// No OS frame or title bar: the document draws its own. SetHitTest marks where it drags and resizes the window.
		bool Borderless = false;
		// Kept above the main window and minimized with it.
		bool Owned = true;
		// Fill behind the window's screen layers.
		Color ClearColor{ 0.12f, 0.12f, 0.13f, 1.0f };
	};

	// What a point of a borderless window does, as the OS asks while the pointer moves.
	enum class UIWindowHit : uint8_t {
		Normal, Drag, ResizeTopLeft, ResizeTop, ResizeTopRight, ResizeRight, ResizeBottomRight, ResizeBottom, ResizeBottomLeft, ResizeLeft
	};

	// A secondary OS window that shows screen UI (Funke.UI documents, screen overlays) of its own detached scene, on
	// its own surface of the engine's GPU device. The engine feeds the window's mouse, keyboard, text and wheel to the
	// overlays of that scene only, renders them every frame and presents them. Desktop only: Open returns null where
	// the platform has a single window (Android, iOS, Web) or nothing renders. Main thread.
	class FUNKE_API UIWindow {
	public:
		static bool IsSupported();
		// Null when unsupported or when the window or its surface could not be made (logged).
		static UIWindow* Open(const UIWindowSpec& spec);
		// Destroys the window, its surface and its scene with everything mounted on it. Safe with null.
		static void Close(UIWindow* window);
		static void CloseAll();
		// The window whose scene this is; null for other scenes.
		static UIWindow* FromScene(const Scene& scene);
		static std::span<UIWindow* const> All();

		Scene& GetScene() { return *m_Scene; }
		uint32_t GetId() const { return m_Id; }
		SDL_Window* GetNativeWindow() const { return m_Window; }

		// Set by the close button, Alt+F4 or the taskbar; the owner decides whether to Close.
		bool IsCloseRequested() const { return m_CloseRequested; }
		bool TakeCloseRequest() { const bool requested = m_CloseRequested; m_CloseRequested = false; return requested; }

		void SetTitle(const std::string& title);
		std::string GetTitle() const;
		// Client size and position in desktop coordinates (SDL window units).
		Vec2Int GetSize() const;
		Vec2Int GetPosition() const;
		void SetSize(Vec2Int size);
		void SetPosition(Vec2Int position);
		void SetMinSize(Vec2Int size);
		// The surface size in pixels.
		Vec2Int GetPixelSize() const { return { m_PixelWidth, m_PixelHeight }; }
		// Content scale of the window's display (1 = 96 DPI on Windows).
		float GetDisplayScale() const;
		bool IsFocused() const { return m_Focused; }
		bool IsHovered() const { return m_Hovered; }
		bool IsMinimized() const;
		bool IsMaximized() const;
		void Focus();
		void Minimize();
		void ToggleMaximize();
		void SetClearColor(Color color) { m_ClearColor = color; }
		// Shown over the client area while the pointer is there.
		void SetCursor(SystemCursor shape);
		// Borderless windows: asked with a point in pixels whenever the OS hit-tests the client area. Without one the
		// edges resize (when Resizable) and the rest is Normal.
		void SetHitTest(std::function<UIWindowHit(float x, float y)> hitTest) { m_HitTest = std::move(hitTest); }
		// Width in pixels of the resize band at the edges of a borderless window.
		void SetResizeBorder(float pixels) { m_ResizeBorder = pixels; }

		// Input of this frame, in pixels of the surface. Keys use the engine's KeyCode, buttons MouseButton.
		Vec2 GetMousePosition() const { return m_Mouse; }
		// False while the pointer is outside the window and no button holds it.
		bool HasMouse() const { return m_Hovered || m_MouseCaptured; }
		bool GetMouse(int button) const { return button >= 0 && button < k_Buttons && m_Buttons[button]; }
		bool GetMouseDown(int button) const { return button >= 0 && button < k_Buttons && m_ButtonsDown[button]; }
		bool GetMouseUp(int button) const { return button >= 0 && button < k_Buttons && m_ButtonsUp[button]; }
		float GetWheel() const { return m_Wheel; }
		bool GetKey(KeyCode key) const { return Index(key) >= 0 && m_Keys[Index(key)]; }
		bool GetKeyDown(KeyCode key) const { return Index(key) >= 0 && m_KeysDown[Index(key)]; }
		bool GetKeyUp(KeyCode key) const { return Index(key) >= 0 && m_KeysUp[Index(key)]; }
		std::string_view GetTypedText() const { return m_Typed; }
		// The IME's latest preedit this frame, as Window::GetTextComposition.
		bool GetTextComposition(std::string_view& text, int& start, int& length) const;
		// Where the focused field is, in surface pixels, so the IME places its candidates there.
		void BeginTextEditing(const Window::TextEditRequest& request, const void* owner);
		void EndTextEditing(const void* owner);

		// Saves the next presented frame of this window as a PNG (ScreenCapture::ResolvePath rules).
		void RequestCapture(const std::string& path);
		std::shared_ptr<const ScreenCapture::Frame> RequestFrame();
		bool HasPendingCapture() const { return !m_CapturePath.empty(); }

		// Engine frame hooks (Application): edges before the SDL poll, overlays fed after it, drawn before present.
		static void BeginInput();
		static void UpdateAll(float deltaSeconds);
		static void RenderAll();
		static void Shutdown();

		// What the OS hit test sees at a pixel of the client area.
		UIWindowHit HitTestAt(float x, float y) const;

		~UIWindow();
		UIWindow(const UIWindow&) = delete;
		UIWindow& operator=(const UIWindow&) = delete;

	private:
		UIWindow() = default;
		enum : int { k_Keys = 512, k_Buttons = 8 };
		static int Index(KeyCode key) { const int i = int(key); return i >= 0 && i < k_Keys ? i : -1; }
		static void HandleEvent(const union SDL_Event& event);
		void OnEvent(const union SDL_Event& event);
		void Render();
		void SyncPixelSize();
		void ApplyCursor() const;
		void ClearEdges();

		SDL_Window* m_Window = nullptr;
		uint32_t m_Id = 0;
		WebGPUBackend::ViewportSurface* m_Surface = nullptr;
		std::unique_ptr<Scene> m_Scene;
		int m_PixelWidth = 0, m_PixelHeight = 0;
		bool m_Resizable = true, m_Borderless = false;
		bool m_CloseRequested = false, m_Focused = false, m_Hovered = false, m_MouseCaptured = false;
		Color m_ClearColor;
		SystemCursor m_Cursor = SystemCursor::None;
		std::function<UIWindowHit(float, float)> m_HitTest;
		float m_ResizeBorder = 6;

		Vec2 m_Mouse{ -1.0f, -1.0f };
		float m_Wheel = 0;
		bool m_Buttons[k_Buttons] = {}, m_ButtonsDown[k_Buttons] = {}, m_ButtonsUp[k_Buttons] = {};
		bool m_Keys[k_Keys] = {}, m_KeysDown[k_Keys] = {}, m_KeysUp[k_Keys] = {};
		std::string m_Typed, m_Preedit;
		int m_PreeditStart = 0, m_PreeditLength = 0;
		bool m_PreeditChanged = false;
		const void* m_TextEditOwner = nullptr;
		int m_TextEditArea[4] = {};
		std::string m_CapturePath;
		std::weak_ptr<ScreenCapture::Frame> m_FrameRequest;
	};
}

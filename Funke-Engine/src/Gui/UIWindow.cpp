#include "pch.hpp"
#include "Gui/UIWindow.hpp"

#include "Core/Application.hpp"
#include "Core/Exceptions.hpp"
#include "Core/Log.hpp"
#include "Core/Platform/SDLInputMapping.hpp"
#include "DevTools/RunAutomation.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/RenderApi.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Scene/Scene.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <vector>

#if defined(FNK_PLATFORM_WINDOWS)
#include <Windows.h>
#include <dwmapi.h>
#endif

namespace Funke {
	namespace {
		std::vector<UIWindow*> s_Windows;
		// Closed while a frame drew them; deleted at the next BeginInput.
		std::vector<UIWindow*> s_Closing;
		std::unique_ptr<GuiRenderer> s_Renderer;
		int s_HookId = -1;
		uint32_t s_NextId = 1;
		bool s_Rendering = false;
		SDL_Cursor* s_Cursors[size_t(SystemCursor::Count)] = {};

		SDL_HitTestResult SDLCALL HitTestCallback(SDL_Window* window, const SDL_Point* area, void* data) {
			auto* self = static_cast<UIWindow*>(data);
			if (!self || !area) return SDL_HITTEST_NORMAL;
			const float density = std::max(SDL_GetWindowPixelDensity(window), 1e-3f);
			return static_cast<SDL_HitTestResult>(self->HitTestAt(area->x * density, area->y * density));
		}

#if defined(FNK_PLATFORM_WINDOWS)
		// Win11 frames: a dark caption on decorated windows, rounded corners and the system shadow on borderless ones.
		void ApplyChrome(SDL_Window* window, bool borderless, bool dark) {
			HWND hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
			if (!hwnd) return;
			const BOOL useDark = dark ? TRUE : FALSE;
			::DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &useDark, sizeof(useDark));
			if (borderless) {
				const int round = 2; // DWMWCP_ROUND
				::DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
				const MARGINS shadow{ 0, 0, 1, 0 };
				::DwmExtendFrameIntoClientArea(hwnd, &shadow);
			}
		}
#endif
	}

	bool UIWindow::IsSupported() {
#if FNK_PLATFORM_DESKTOP && !defined(FNK_PLATFORM_WEB)
		return Window::IsInitialized() && Application::GetWindow() && WebGPUBackend::IsInitialized();
#else
		return false;
#endif
	}

	UIWindow* UIWindow::Open(const UIWindowSpec& spec) {
		if (!IsSupported()) {
			FNK_CORE_WARN_TAG("UIWindow", "Secondary windows are not available on this platform; '{}' not opened", spec.Title);
			return nullptr;
		}
		Window* main = Application::GetWindow();
		SDL_Window* parent = main->GetNativeWindow();

		SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
		if (spec.Resizable) flags |= SDL_WINDOW_RESIZABLE;
		if (spec.Borderless) flags |= SDL_WINDOW_BORDERLESS;
		SDL_Window* sdl = SDL_CreateWindow(spec.Title.c_str(), std::max(spec.Width, 1), std::max(spec.Height, 1), flags);
		if (!sdl) {
			FNK_CORE_ERROR_TAG("UIWindow", "SDL_CreateWindow failed for '{}': {}", spec.Title, SDL_GetError());
			return nullptr;
		}

		// Sizes are display-independent units on the display of the main window (or of the requested point).
		int mainX = 0, mainY = 0, mainW = 0, mainH = 0;
		SDL_GetWindowPosition(parent, &mainX, &mainY);
		SDL_GetWindowSize(parent, &mainW, &mainH);
		const bool centered = spec.X == UIWindowSpec::k_Centered || spec.Y == UIWindowSpec::k_Centered;
		const SDL_Point anchor = centered ? SDL_Point{ mainX + mainW / 2, mainY + mainH / 2 } : SDL_Point{ spec.X, spec.Y };
		SDL_DisplayID display = SDL_GetDisplayForPoint(&anchor);
		if (!display) display = SDL_GetDisplayForWindow(parent);
		const float content = std::max(display ? SDL_GetDisplayContentScale(display) : 1.0f, 0.25f);
		SDL_Rect usable{};
		const bool hasUsable = display && SDL_GetDisplayUsableBounds(display, &usable) && usable.w > 0 && usable.h > 0;
		int width = static_cast<int>(std::lround(std::max(spec.Width, 1) * content));
		int height = static_cast<int>(std::lround(std::max(spec.Height, 1) * content));
		if (hasUsable) {
			width = std::min(width, usable.w);
			height = std::min(height, usable.h);
		}
		int x = centered ? anchor.x - width / 2 : spec.X;
		int y = centered ? anchor.y - height / 2 : spec.Y;
		if (hasUsable) {
			x = std::clamp(x, usable.x, usable.x + usable.w - width);
			y = std::clamp(y, usable.y, usable.y + usable.h - height);
		}
		SDL_SetWindowSize(sdl, width, height);
		SDL_SetWindowPosition(sdl, x, y);
		SDL_SetWindowMinimumSize(sdl, static_cast<int>(std::max(spec.MinWidth, 0) * content), static_cast<int>(std::max(spec.MinHeight, 0) * content));
		if (spec.Owned) SDL_SetWindowParent(sdl, parent);

		auto* window = new UIWindow();
		window->m_Window = sdl;
		window->m_Id = s_NextId++;
		window->m_Resizable = spec.Resizable;
		window->m_Borderless = spec.Borderless;
		window->m_ClearColor = spec.ClearColor;
		window->m_ResizeBorder = std::round(6.0f * content);
		if (spec.Borderless) SDL_SetWindowHitTest(sdl, &HitTestCallback, window);
#if defined(FNK_PLATFORM_WINDOWS)
		const float luma = spec.ClearColor.r * 0.3f + spec.ClearColor.g * 0.59f + spec.ClearColor.b * 0.11f;
		ApplyChrome(sdl, spec.Borderless, luma < 0.5f);
#endif

		int pixelW = 0, pixelH = 0;
		SDL_GetWindowSizeInPixels(sdl, &pixelW, &pixelH);
		window->m_PixelWidth = std::max(pixelW, 1);
		window->m_PixelHeight = std::max(pixelH, 1);
		window->m_Surface = WebGPUBackend::CreateViewportSurface(sdl, uint32_t(window->m_PixelWidth), uint32_t(window->m_PixelHeight));
		if (!window->m_Surface) {
			FNK_CORE_ERROR_TAG("UIWindow", "No GPU surface for '{}'", spec.Title);
			SDL_DestroyWindow(sdl);
			window->m_Window = nullptr;
			delete window;
			return nullptr;
		}
		window->m_Scene = Scene::CreateDetachedScene("UI Window: " + spec.Title);

		if (s_HookId < 0) s_HookId = Window::AddNativeEventHook([](const SDL_Event& event) { HandleEvent(event); });
		s_Windows.push_back(window);

		// Automated runs and an app in the background must not have a window jump in front of the user's work.
		const bool quiet = RunAutomation::IsBackground() || !Window::IsAppForeground();
		if (quiet) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
#if defined(FNK_PLATFORM_WINDOWS)
		if (RunAutomation::IsBackground()) {
			if (HWND hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(sdl), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)))
				::SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
#endif
		SDL_ShowWindow(sdl);
		if (quiet) SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
		SDL_SyncWindow(sdl);
		SDL_StartTextInput(sdl);
		window->SyncPixelSize();
		window->m_Hovered = SDL_GetMouseFocus() == sdl;
		window->m_Focused = (SDL_GetWindowFlags(sdl) & SDL_WINDOW_INPUT_FOCUS) != 0;
		FNK_CORE_INFO_TAG("UIWindow", "Opened '{}' ({}x{} px, display scale {:.2f})", spec.Title,
			window->m_PixelWidth, window->m_PixelHeight, window->GetDisplayScale());
		return window;
	}

	void UIWindow::Close(UIWindow* window) {
		if (!window) return;
		auto it = std::find(s_Windows.begin(), s_Windows.end(), window);
		if (it == s_Windows.end()) return;
		s_Windows.erase(it);
		if (s_Rendering) {
			if (window->m_Window) SDL_HideWindow(window->m_Window);
			s_Closing.push_back(window);
			return;
		}
		delete window;
		FNK_CORE_INFO_TAG("UIWindow", "Closed a window ({} open)", s_Windows.size());
	}

	void UIWindow::CloseAll() {
		while (!s_Windows.empty()) Close(s_Windows.back());
		for (UIWindow* window : s_Closing) delete window;
		s_Closing.clear();
	}

	UIWindow::~UIWindow() {
		const bool hovered = m_Hovered;
		// The hit test reads documents of the scene; the OS may still ask while the window goes.
		if (m_Window && m_Borderless) SDL_SetWindowHitTest(m_Window, nullptr, nullptr);
		m_HitTest = nullptr;
		// The scene first: documents mounted on it end their text editing through this window.
		m_Scene.reset();
		if (m_Surface) WebGPUBackend::DestroyViewportSurface(m_Surface);
		m_Surface = nullptr;
		if (m_Window) {
			SDL_StopTextInput(m_Window);
			SDL_DestroyWindow(m_Window);
		}
		m_Window = nullptr;
		if (hovered)
			if (Window* main = Application::GetWindow()) main->RefreshCursor();
	}

	UIWindow* UIWindow::FromScene(const Scene& scene) {
		for (UIWindow* window : s_Windows)
			if (window->m_Scene.get() == &scene) return window;
		return nullptr;
	}

	std::span<UIWindow* const> UIWindow::All() { return s_Windows; }

	void UIWindow::SetTitle(const std::string& title) { if (m_Window) SDL_SetWindowTitle(m_Window, title.c_str()); }
	std::string UIWindow::GetTitle() const {
		const char* title = m_Window ? SDL_GetWindowTitle(m_Window) : nullptr;
		return title ? title : "";
	}
	Vec2Int UIWindow::GetSize() const {
		int w = 0, h = 0;
		if (m_Window) SDL_GetWindowSize(m_Window, &w, &h);
		return { w, h };
	}
	Vec2Int UIWindow::GetPosition() const {
		int x = 0, y = 0;
		if (m_Window) SDL_GetWindowPosition(m_Window, &x, &y);
		return { x, y };
	}
	void UIWindow::SetSize(Vec2Int size) { if (m_Window) SDL_SetWindowSize(m_Window, std::max(size.x, 1), std::max(size.y, 1)); }
	void UIWindow::SetPosition(Vec2Int position) { if (m_Window) SDL_SetWindowPosition(m_Window, position.x, position.y); }
	void UIWindow::SetMinSize(Vec2Int size) { if (m_Window) SDL_SetWindowMinimumSize(m_Window, std::max(size.x, 0), std::max(size.y, 0)); }
	float UIWindow::GetDisplayScale() const {
		const float scale = m_Window ? SDL_GetWindowDisplayScale(m_Window) : 0.0f;
		return scale > 0.0f ? scale : 1.0f;
	}
	bool UIWindow::IsMinimized() const { return m_Window && (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_MINIMIZED) != 0; }
	bool UIWindow::IsMaximized() const { return m_Window && (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_MAXIMIZED) != 0; }
	void UIWindow::Focus() { if (m_Window && !RunAutomation::IsBackground()) SDL_RaiseWindow(m_Window); }
	void UIWindow::Minimize() { if (m_Window) SDL_MinimizeWindow(m_Window); }
	void UIWindow::ToggleMaximize() {
		if (!m_Window) return;
		if (IsMaximized()) SDL_RestoreWindow(m_Window);
		else SDL_MaximizeWindow(m_Window);
	}

	void UIWindow::SetCursor(SystemCursor shape) {
		if (shape == m_Cursor) return;
		m_Cursor = shape;
		if (m_Hovered) ApplyCursor();
	}

	// SDL keeps one cursor for the app; whichever window the pointer is over sets it.
	void UIWindow::ApplyCursor() const {
		SDL_SystemCursor id = SDL_SYSTEM_CURSOR_DEFAULT;
		switch (m_Cursor) {
		case SystemCursor::Text: id = SDL_SYSTEM_CURSOR_TEXT; break;
		case SystemCursor::Pointer: id = SDL_SYSTEM_CURSOR_POINTER; break;
		case SystemCursor::ResizeHorizontal: id = SDL_SYSTEM_CURSOR_EW_RESIZE; break;
		case SystemCursor::ResizeVertical: id = SDL_SYSTEM_CURSOR_NS_RESIZE; break;
		case SystemCursor::ResizeDiagonal: id = SDL_SYSTEM_CURSOR_NWSE_RESIZE; break;
		case SystemCursor::ResizeAntiDiagonal: id = SDL_SYSTEM_CURSOR_NESW_RESIZE; break;
		case SystemCursor::Move: id = SDL_SYSTEM_CURSOR_MOVE; break;
		case SystemCursor::NotAllowed: id = SDL_SYSTEM_CURSOR_NOT_ALLOWED; break;
		default: break;
		}
		SDL_Cursor*& cursor = s_Cursors[size_t(m_Cursor)];
		if (!cursor) cursor = SDL_CreateSystemCursor(id);
		SDL_SetCursor(cursor ? cursor : SDL_GetDefaultCursor());
	}

	UIWindowHit UIWindow::HitTestAt(float x, float y) const {
		if (m_Resizable && !IsMaximized()) {
			const float b = m_ResizeBorder;
			const bool left = x < b, right = x >= m_PixelWidth - b, top = y < b, bottom = y >= m_PixelHeight - b;
			if (top && left) return UIWindowHit::ResizeTopLeft;
			if (top && right) return UIWindowHit::ResizeTopRight;
			if (bottom && left) return UIWindowHit::ResizeBottomLeft;
			if (bottom && right) return UIWindowHit::ResizeBottomRight;
			if (top) return UIWindowHit::ResizeTop;
			if (bottom) return UIWindowHit::ResizeBottom;
			if (left) return UIWindowHit::ResizeLeft;
			if (right) return UIWindowHit::ResizeRight;
		}
		return m_HitTest ? m_HitTest(x, y) : UIWindowHit::Normal;
	}

	bool UIWindow::GetTextComposition(std::string_view& text, int& start, int& length) const {
		if (!m_PreeditChanged) return false;
		text = m_Preedit;
		start = m_PreeditStart;
		length = m_PreeditLength;
		return true;
	}

	void UIWindow::BeginTextEditing(const Window::TextEditRequest& request, const void* owner) {
		if (!m_Window || !owner) return;
		const float density = std::max(SDL_GetWindowPixelDensity(m_Window), 1e-3f);
		const SDL_Rect area{ int(request.Left / density), int(request.Top / density),
			int(std::ceil(request.Width / density)), int(std::ceil(request.Height / density)) };
		if (owner != m_TextEditOwner || area.x != m_TextEditArea[0] || area.y != m_TextEditArea[1]
			|| area.w != m_TextEditArea[2] || area.h != m_TextEditArea[3]) {
			SDL_SetTextInputArea(m_Window, &area, 0);
			m_TextEditArea[0] = area.x; m_TextEditArea[1] = area.y; m_TextEditArea[2] = area.w; m_TextEditArea[3] = area.h;
		}
		m_TextEditOwner = owner;
	}

	void UIWindow::EndTextEditing(const void* owner) {
		if (!m_Window || !owner || owner != m_TextEditOwner) return;
		SDL_ClearComposition(m_Window);
		SDL_SetTextInputArea(m_Window, nullptr, 0);
		m_TextEditOwner = nullptr;
		m_TextEditArea[0] = m_TextEditArea[1] = m_TextEditArea[2] = m_TextEditArea[3] = 0;
	}

	std::shared_ptr<const ScreenCapture::Frame> UIWindow::RequestFrame() {
		auto frame = m_FrameRequest.lock();
		if (!frame) m_FrameRequest = frame = std::make_shared<ScreenCapture::Frame>();
		return frame;
	}

	void UIWindow::RequestCapture(const std::string& path) { m_CapturePath = ScreenCapture::ResolvePath(path); }

	void UIWindow::SyncPixelSize() {
		int w = 0, h = 0;
		if (!m_Window || !SDL_GetWindowSizeInPixels(m_Window, &w, &h) || w <= 0 || h <= 0) return;
		if (w == m_PixelWidth && h == m_PixelHeight) return;
		m_PixelWidth = w;
		m_PixelHeight = h;
		WebGPUBackend::ResizeViewportSurface(m_Surface, uint32_t(w), uint32_t(h));
	}

	void UIWindow::ClearEdges() {
		std::fill(std::begin(m_KeysDown), std::end(m_KeysDown), false);
		std::fill(std::begin(m_KeysUp), std::end(m_KeysUp), false);
		std::fill(std::begin(m_ButtonsDown), std::end(m_ButtonsDown), false);
		std::fill(std::begin(m_ButtonsUp), std::end(m_ButtonsUp), false);
		m_Wheel = 0;
		m_Typed.clear();
		m_PreeditChanged = false;
	}

	void UIWindow::HandleEvent(const SDL_Event& event) {
		if (s_Windows.empty()) return;
		SDL_Window* target = SDL_GetWindowFromEvent(&event);
		if (!target) return;
		for (UIWindow* window : s_Windows) {
			if (window->m_Window != target) continue;
			window->OnEvent(event);
			return;
		}
	}

	void UIWindow::OnEvent(const SDL_Event& event) {
		const float density = std::max(SDL_GetWindowPixelDensity(m_Window), 1e-3f);
		switch (event.type) {
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED: m_CloseRequested = true; break;
		case SDL_EVENT_WINDOW_FOCUS_GAINED: m_Focused = true; break;
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			m_Focused = false;
			// Keys released elsewhere never reach this window.
			for (int i = 0; i < k_Keys; ++i) if (m_Keys[i]) { m_Keys[i] = false; m_KeysUp[i] = true; }
			m_Preedit.clear();
			m_PreeditChanged = true;
			break;
		case SDL_EVENT_WINDOW_MOUSE_ENTER:
			m_Hovered = true;
			ApplyCursor();
			break;
		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
			m_Hovered = false;
			if (!m_MouseCaptured) m_Mouse = { -1.0f, -1.0f };
			if (Window* main = Application::GetWindow()) main->RefreshCursor();
			break;
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
			SyncPixelSize();
			break;
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP: {
			const int key = SDLInputMapping::KeyCodeFromScancode(static_cast<int>(event.key.scancode));
			if (key < 0 || key >= k_Keys) break;
			if (event.type == SDL_EVENT_KEY_DOWN) {
				if (!event.key.repeat && !m_Keys[key]) m_KeysDown[key] = true;
				m_Keys[key] = true;
			} else {
				m_Keys[key] = false;
				m_KeysUp[key] = true;
			}
			break;
		}
		case SDL_EVENT_TEXT_EDITING:
			m_Preedit = event.edit.text ? event.edit.text : "";
			m_PreeditStart = event.edit.start;
			m_PreeditLength = event.edit.length;
			m_PreeditChanged = true;
			break;
		case SDL_EVENT_TEXT_INPUT:
			if (m_PreeditChanged) m_Preedit.clear();
			if (event.text.text) m_Typed += event.text.text;
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP: {
			const int button = SDLInputMapping::MouseButtonFromSDL(event.button.button);
			m_Mouse = { event.button.x * density, event.button.y * density };
			if (button < 0 || button >= k_Buttons) break;
			const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
			(down ? m_ButtonsDown : m_ButtonsUp)[button] = true;
			m_Buttons[button] = down;
			m_MouseCaptured = std::any_of(std::begin(m_Buttons), std::end(m_Buttons), [](bool held) { return held; });
			if (!m_MouseCaptured && !m_Hovered) m_Mouse = { -1.0f, -1.0f };
			break;
		}
		case SDL_EVENT_MOUSE_MOTION:
			m_Mouse = { event.motion.x * density, event.motion.y * density };
			if (!m_Hovered && !m_MouseCaptured) m_Hovered = true;
			break;
		case SDL_EVENT_MOUSE_WHEEL: {
			const float sign = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
			m_Wheel += event.wheel.y * sign;
			break;
		}
		default: break;
		}
	}

	void UIWindow::BeginInput() {
		for (UIWindow* window : s_Closing) delete window;
		s_Closing.clear();
		for (UIWindow* window : s_Windows) window->ClearEdges();
	}

	// As a game's UIFocusSystem feeds screen layers: front to back, captured pointer and navigation stop at the taker.
	void UIWindow::UpdateAll(float deltaSeconds) {
		const std::vector<UIWindow*> windows = s_Windows;
		for (UIWindow* window : windows) {
			if (std::find(s_Windows.begin(), s_Windows.end(), window) == s_Windows.end()) continue;
			window->SyncPixelSize();
			const bool shift = window->GetKey(KeyCode::LeftShift) || window->GetKey(KeyCode::RightShift);
			const bool tab = window->GetKeyDown(KeyCode::Tab);
			const bool mouse = window->HasMouse();
			ScreenInput frame{ float(window->m_PixelWidth), float(window->m_PixelHeight),
				mouse ? window->m_Mouse.x : -1.0f, mouse ? window->m_Mouse.y : -1.0f, window->m_Wheel, deltaSeconds, true,
				window->GetMouseDown(0), window->GetMouse(0), window->GetMouseUp(0),
				tab && !shift, tab && shift, window->GetKeyDown(KeyCode::Left), window->GetKeyDown(KeyCode::Right),
				window->GetKeyDown(KeyCode::Enter) || window->GetKeyDown(KeyCode::KpEnter), window->GetKeyDown(KeyCode::Esc) };
			const std::vector<ScreenOverlay*> layers(ScreenOverlay::All(*window->m_Scene).begin(), ScreenOverlay::All(*window->m_Scene).end());
			for (ScreenOverlay* overlay : layers) {
				overlay->Update(frame);
				if (overlay->PointerCaptured) {
					frame.X = frame.Y = -1;
					frame.Down = false;
					frame.Wheel = 0;
				}
				if (overlay->NavigationCaptured)
					frame.Next = frame.Previous = frame.Left = frame.Right = frame.Activate = frame.Cancel = false;
			}
		}
	}

	void UIWindow::Render() {
		if (!m_Surface || !m_Window || IsMinimized() || (SDL_GetWindowFlags(m_Window) & SDL_WINDOW_HIDDEN)) return;
		SyncPixelSize();
		const uint32_t width = uint32_t(m_PixelWidth), height = uint32_t(m_PixelHeight);
		const wgpu::TextureView view = WebGPUBackend::AcquireViewportSurfaceView(m_Surface);
		if (!view) return;
		if (!s_Renderer) {
			s_Renderer = std::make_unique<GuiRenderer>();
			s_Renderer->Initialize();
			s_Renderer->SetPresentsOverlays(false);
		}

		const auto caller = WebGPUBackend::SaveBoundTarget();
		uint32_t vx = 0, vy = 0, vw = 0, vh = 0;
		const bool hadViewport = WebGPUBackend::GetCachedViewport(vx, vy, vw, vh);
		const Color previousClear = RenderApi::GetClearColor();
		const Window::UIRegion previousRegion = Window::GetUIRegion();

		WebGPUBackend::BoundTargetSnapshot target;
		target.ColorView = view;
		target.ColorFormat = WebGPUBackend::GetViewportSurfaceFormat();
		target.Width = width;
		target.Height = height;
		target.IsSwapChain = false;
		target.ColorTexture = WebGPUBackend::GetViewportSurfaceCopyTexture(m_Surface);
		WebGPUBackend::RestoreBoundTarget(target);
		RenderApi::SetViewport(0, 0, int(width), int(height));
		RenderApi::SetClearColor(m_ClearColor);
		RenderApi::Clear(ClearFlags::Color);
		// Screen UI lays out at the canvas size the UI region gives; here that is this window's surface.
		Window::SetUIRegion(0, 0, int(width), int(height));
		FUNKE_TRY_CATCH_LOG(s_Renderer->RenderScene(*m_Scene, false));
		Window::SetUIRegion(previousRegion);
		WebGPUBackend::RestoreBoundTarget(caller);
		RenderApi::SetClearColor(previousClear);
		if (hadViewport) RenderApi::SetViewport(int(vx), int(vy), int(vw), int(vh));

		auto frame = m_FrameRequest.lock();
		if (frame || !m_CapturePath.empty()) {
			m_FrameRequest.reset();
			if (!frame) frame = std::make_shared<ScreenCapture::Frame>();
			const bool read = target.ColorTexture && WebGPUBackend::ReadTextureRGBA8(target.ColorTexture, target.ColorFormat, width, height, frame->RGBA);
			if (read) { frame->Width = width; frame->Height = height; }
			if (!m_CapturePath.empty()) {
				const std::string path = std::exchange(m_CapturePath, {});
				if (read && ScreenCapture::WritePng(path, width, height, frame->RGBA))
					FNK_CORE_INFO_TAG("Screenshot", "Saved {} ({}x{}, window '{}')", path, width, height, GetTitle());
				else FNK_CORE_WARN_TAG("Screenshot", "Window '{}' could not be captured to {}", GetTitle(), path);
			}
		}
		WebGPUBackend::PresentViewportSurface(m_Surface);
	}

	void UIWindow::RenderAll() {
		if (s_Windows.empty() || s_Rendering) return;
		s_Rendering = true;
		const std::vector<UIWindow*> windows = s_Windows;
		for (UIWindow* window : windows) window->Render();
		s_Rendering = false;
	}

	void UIWindow::Shutdown() {
		CloseAll();
		if (s_HookId >= 0) Window::RemoveNativeEventHook(s_HookId);
		s_HookId = -1;
		if (s_Renderer) s_Renderer->Shutdown();
		s_Renderer.reset();
		if (std::any_of(std::begin(s_Cursors), std::end(s_Cursors), [](SDL_Cursor* cursor) { return cursor == SDL_GetCursor(); }))
			if (Window* main = Application::GetWindow()) main->RefreshCursor();
		for (SDL_Cursor*& cursor : s_Cursors) {
			if (cursor && cursor == SDL_GetCursor()) SDL_SetCursor(SDL_GetDefaultCursor());
			if (cursor) SDL_DestroyCursor(cursor);
			cursor = nullptr;
		}
	}
}

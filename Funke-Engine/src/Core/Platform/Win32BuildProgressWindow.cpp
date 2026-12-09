#include "pch.hpp"
#include "Win32BuildProgressWindow.hpp"
#include "Utils/ElapsedTime.hpp"

#ifdef FNK_PLATFORM_WINDOWS

#include "Core/Window.hpp"


#include <dwmapi.h>
#include <algorithm>

namespace Funke::Win32BuildProgressWindow {

    namespace {

        // Logical (96-DPI) CLIENT size. The OS caption + border are added on
        // top via AdjustWindowRectExForDpi; the WndProc DPI-scales the content.
        constexpr int k_LogicalWidth  = 360;
        constexpr int k_LogicalHeight = 92;
        constexpr UINT_PTR k_ElapsedTimer = 1;

        constexpr COLORREF k_ColBackground = RGB(28, 28, 28);
        constexpr COLORREF k_ColStage      = RGB(150, 150, 150);
        constexpr COLORREF k_ColBarTrack   = RGB(45, 45, 45);
        constexpr COLORREF k_ColBarFill    = RGB(64, 192, 87); // green

        const wchar_t* const k_ClassName = L"Funke.BuildProgressWindow";

        struct State {
            HWND Hwnd = nullptr;
            ATOM ClassAtom = 0;
            float Progress = 0.0f;
            std::wstring Stage;
            std::wstring Title; // always set by Show() before the window appears
            std::chrono::steady_clock::time_point StartedAt{};
        };

        State& Get() {
            static State s_State;
            return s_State;
        }

        UINT QueryDpi(HWND hwnd) {
            HMODULE user32 = GetModuleHandleW(L"user32.dll");
            if (user32) {
                using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
                auto fn = reinterpret_cast<GetDpiForWindowFn>(
                    GetProcAddress(user32, "GetDpiForWindow"));
                if (fn) return fn(hwnd);
            }
            HDC hdc = GetDC(nullptr);
            UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX)) : 96u;
            if (hdc) ReleaseDC(nullptr, hdc);
            return dpi == 0 ? 96u : dpi;
        }

        int Scale(int logical, UINT dpi) {
            return MulDiv(logical, static_cast<int>(dpi), 96);
        }

        // Grows a client RECT to the full window RECT for the given style, DPI-
        // aware where available so the caption height is right on hi-DPI monitors.
        void AdjustForDpi(RECT* rc, DWORD style, DWORD exStyle, UINT dpi) {
            if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
                using Fn = BOOL (WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
                if (auto fn = reinterpret_cast<Fn>(
                        GetProcAddress(user32, "AdjustWindowRectExForDpi"))) {
                    fn(rc, style, FALSE, exStyle, dpi);
                    return;
                }
            }
            AdjustWindowRectEx(rc, style, FALSE, exStyle);
        }

        std::wstring Widen(const std::string& s) {
            if (s.empty()) return {};
            const int needed = MultiByteToWideChar(CP_UTF8, 0,
                s.c_str(), static_cast<int>(s.size()), nullptr, 0);
            std::wstring out(static_cast<size_t>(needed), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                out.data(), needed);
            return out;
        }

        void PaintWindow(HWND hwnd) {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return;

            RECT client;
            GetClientRect(hwnd, &client);
            const int w = client.right - client.left;
            const int h = client.bottom - client.top;
            const UINT dpi = QueryDpi(hwnd);

            // Double-buffer through a memory DC so the WM_ERASEBKGND skip
            // doesn't flash the previous frame's content between fills.
            HDC memDc = CreateCompatibleDC(hdc);
            HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

            // Client background only — the OS draws the caption + border now
            // (this is a real secondary window, not a borderless popup).
            HBRUSH bgBrush = CreateSolidBrush(k_ColBackground);
            FillRect(memDc, &client, bgBrush);
            DeleteObject(bgBrush);

            SetBkMode(memDc, TRANSPARENT);

            const int padX     = Scale(16, dpi);
            const int padTop   = Scale(16, dpi);
            const int gap      = Scale(10, dpi);
            const int barH     = Scale(10, dpi);
            const int stageH   = Scale(16, dpi);
            const int stageFs  = Scale(12, dpi);
            const State& st = Get();

            // Progress-bar track + fill. The title is shown in the OS caption.
            const int barY = padTop;
            RECT barTrack{ padX, barY, w - padX, barY + barH };
            const int barW = barTrack.right - barTrack.left;
            const float progress = std::clamp(st.Progress, 0.0f, 1.0f);
            if (barW > 0 && barH > 0) {
                // GDI has no anti-aliased shapes: draw the pills at 4x and let a HALFTONE shrink smooth the ends.
                constexpr int k_Supersample = 4;
                const int bigW = barW * k_Supersample;
                const int bigH = barH * k_Supersample;
                HDC barDc = CreateCompatibleDC(hdc);
                HBITMAP barBmp = CreateCompatibleBitmap(hdc, bigW, bigH);
                HGDIOBJ oldBarBmp = SelectObject(barDc, barBmp);
                const RECT bigRect{ 0, 0, bigW, bigH };
                HBRUSH barBgBrush = CreateSolidBrush(k_ColBackground);
                FillRect(barDc, &bigRect, barBgBrush);
                DeleteObject(barBgBrush);

                HGDIOBJ oldPen = SelectObject(barDc, GetStockObject(NULL_PEN));
                const auto pill = [&](int width, COLORREF color) {
                    HBRUSH brush = CreateSolidBrush(color);
                    HGDIOBJ oldBrush = SelectObject(barDc, brush);
                    // +1: with a null pen GDI stops one pixel short of the right and bottom edge.
                    RoundRect(barDc, 0, 0, width + 1, bigH + 1, bigH, bigH);
                    SelectObject(barDc, oldBrush);
                    DeleteObject(brush);
                };
                pill(bigW, k_ColBarTrack);
                // Never narrower than its height, so a small fill stays a round dot instead of a sliver.
                if (progress > 0.0f) pill(std::max(bigH, static_cast<int>(bigW * progress)), k_ColBarFill);
                SelectObject(barDc, oldPen);

                SetStretchBltMode(memDc, HALFTONE);
                SetBrushOrgEx(memDc, 0, 0, nullptr);
                StretchBlt(memDc, barTrack.left, barTrack.top, barW, barH, barDc, 0, 0, bigW, bigH, SRCCOPY);
                SelectObject(barDc, oldBarBmp);
                DeleteObject(barBmp);
                DeleteDC(barDc);
            }

            // Stage text under the bar.
            HFONT stageFont = CreateFontW(
                -stageFs, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            HGDIOBJ oldFont = SelectObject(memDc, stageFont);
            SetTextColor(memDc, k_ColStage);
            RECT stageRect{ padX, barY + barH + gap, w - padX,
                            barY + barH + gap + stageH };
            const wchar_t* stageText = st.Stage.empty() ? L"Working..." : st.Stage.c_str();
            DrawTextW(memDc, stageText, -1, &stageRect,
                DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            const std::wstring elapsed = Widen("Elapsed: " + FormatElapsedTime(st.StartedAt));
            RECT elapsedRect{ padX, stageRect.bottom + Scale(6, dpi), w - padX,
                              stageRect.bottom + Scale(6, dpi) + stageH };
            DrawTextW(memDc, elapsed.c_str(), -1, &elapsedRect,
                DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(memDc, oldFont);
            DeleteObject(stageFont);

            BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);

            SelectObject(memDc, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDc);
            EndPaint(hwnd, &ps);
        }

        LRESULT CALLBACK BuildProgressWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
            switch (msg) {
                case WM_ERASEBKGND:
                    // Custom WM_PAINT paints every pixel — suppress the
                    // default erase to avoid flicker between frames.
                    return 1;
                case WM_PAINT:
                    PaintWindow(hwnd);
                    return 0;
                case WM_TIMER:
                    if (wparam == k_ElapsedTimer) {
                        // Refresh even while progress and stage remain unchanged.
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    break;
                case WM_CLOSE:
                    // Ignore Alt+F4 / system-menu close — the build worker
                    // owns the popup lifetime; users can't cancel a build
                    // by closing the progress window. Hide() will tear it
                    // down when the worker finishes.
                    return 0;
                case WM_DESTROY:
                    KillTimer(hwnd, k_ElapsedTimer);
                    Get().Hwnd = nullptr;
                    return 0;
                default:
                    break;
            }
            return DefWindowProcW(hwnd, msg, wparam, lparam);
        }

        bool EnsureClassRegistered() {
            State& st = Get();
            if (st.ClassAtom != 0) return true;
            WNDCLASSEXW wc{};
            wc.cbSize        = sizeof(wc);
            wc.style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
            wc.lpfnWndProc   = BuildProgressWndProc;
            wc.hInstance     = GetModuleHandleW(nullptr);
            wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = nullptr; // handled by WM_PAINT
            wc.lpszClassName = k_ClassName;
            st.ClassAtom = RegisterClassExW(&wc);
            return st.ClassAtom != 0;
        }

        void ComputeCenteredRect(int width, int height, int& outX, int& outY) {
            Window* w = Window::GetActiveWindow();
            HWND parent = w ? static_cast<HWND>(w->GetPlatformHandle()) : nullptr;
            RECT area{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            HMONITOR mon = parent
                ? MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST)
                : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
            MONITORINFO mi{ sizeof(mi) };
            if (GetMonitorInfoW(mon, &mi)) {
                area = mi.rcWork;
            }
            outX = area.left + ((area.right - area.left) - width) / 2;
            outY = area.top  + ((area.bottom - area.top) - height) / 2;
        }

    } // namespace

    void Show(const std::string& title) {
        State& st = Get();
        std::wstring wtitle = Widen(title);
        const bool titleChanged = wtitle != st.Title;
        st.Title = std::move(wtitle);
        if (!st.Hwnd || titleChanged) {
            st.StartedAt = std::chrono::steady_clock::now();
            st.Progress = 0.0f;
            st.Stage.clear();
        }

        if (st.Hwnd) {
            // Already shown — just retitle and re-invalidate if the caller
            // switched contexts (e.g. build popup → script recompile).
            if (titleChanged) {
                SetWindowTextW(st.Hwnd, st.Title.c_str());
                InvalidateRect(st.Hwnd, nullptr, FALSE);
            }
            ShowWindow(st.Hwnd, SW_SHOWNA);
            return;
        }
        if (!EnsureClassRegistered()) {
            return;
        }

        // Owner = main window → behaves as a secondary window of the app
        // (stays above its owner, no taskbar button) and hides with it.
        Window* activeWindow = Window::GetActiveWindow();
        HWND parent = activeWindow ? static_cast<HWND>(activeWindow->GetPlatformHandle()) : nullptr;

        // Standard OS chrome: caption + border, fixed size (no resize/min/max).
        // No WS_SYSMENU → no dead close button on a build that can't be cancelled.
        constexpr DWORD k_Style   = WS_CAPTION;
        constexpr DWORD k_ExStyle = 0;

        auto windowSize = [&](UINT dpi, int& outW, int& outH) {
            RECT rc{ 0, 0, Scale(k_LogicalWidth, dpi), Scale(k_LogicalHeight, dpi) };
            AdjustForDpi(&rc, k_Style, k_ExStyle, dpi);
            outW = rc.right - rc.left;
            outH = rc.bottom - rc.top;
        };

        const UINT seedDpi = QueryDpi(parent);
        int width = 0, height = 0;
        windowSize(seedDpi, width, height);
        int x, y;
        ComputeCenteredRect(width, height, x, y);

        st.Hwnd = CreateWindowExW(
            k_ExStyle,
            k_ClassName,
            st.Title.c_str(),
            k_Style,
            x, y, width, height,
            parent,
            nullptr,
            GetModuleHandleW(nullptr),
            nullptr);

        if (!st.Hwnd) {
            return;
        }

        // Re-fit once the real per-monitor DPI is known (caption scales too).
        const UINT realDpi = QueryDpi(st.Hwnd);
        if (realDpi != seedDpi) {
            windowSize(realDpi, width, height);
            ComputeCenteredRect(width, height, x, y);
            SetWindowPos(st.Hwnd, HWND_TOP, x, y, width, height,
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }

        BOOL dark = TRUE;
        DwmSetWindowAttribute(st.Hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */,
            &dark, sizeof(dark));

        SetTimer(st.Hwnd, k_ElapsedTimer, 250, nullptr);
        ShowWindow(st.Hwnd, SW_SHOWNA);
        UpdateWindow(st.Hwnd);
    }

    void Update(float progress, const std::string& stage) {
        State& st = Get();
        if (!st.Hwnd) return;

        std::wstring newStage = Widen(stage);
        const float clamped = std::clamp(progress, 0.0f, 1.0f);
        const bool changed = std::abs(clamped - st.Progress) > 0.0005f
            || newStage != st.Stage;
        if (!changed) return;

        st.Progress = clamped;
        st.Stage = std::move(newStage);
        InvalidateRect(st.Hwnd, nullptr, FALSE);
        UpdateWindow(st.Hwnd); // flush WM_PAINT immediately; the event pump would deliver it eventually but UpdateWindow keeps the bar smooth during long builds
    }

    void Hide() {
        State& st = Get();
        if (!st.Hwnd) return;
        DestroyWindow(st.Hwnd);
        st.Hwnd = nullptr;
        st.Progress = 0.0f;
        st.Stage.clear();
    }

    bool IsVisible() {
        return Get().Hwnd != nullptr;
    }

}

#else

#include <mutex>

namespace Funke::Win32BuildProgressWindow {

    namespace {
        std::mutex s_Mutex;
        State s_State;
    }

    void Show(const std::string& title) {
        std::lock_guard lock(s_Mutex);
        if (!s_State.Visible || s_State.Title != title) {
            s_State.StartedAt = std::chrono::steady_clock::now();
            s_State.Progress = 0.0f;
            s_State.Stage.clear();
        }
        s_State.Visible = true;
        s_State.Title = title;
    }

    void Update(float progress, const std::string& stage) {
        std::lock_guard lock(s_Mutex);
        s_State.Progress = progress;
        s_State.Stage = stage;
    }

    void Hide() {
        std::lock_guard lock(s_Mutex);
        s_State = {};
    }

    bool IsVisible() {
        std::lock_guard lock(s_Mutex);
        return s_State.Visible;
    }

    State GetState() {
        std::lock_guard lock(s_Mutex);
        return s_State;
    }

}

#endif // FNK_PLATFORM_WINDOWS

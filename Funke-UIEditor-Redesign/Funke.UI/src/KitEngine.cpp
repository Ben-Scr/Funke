// The engine side of the kit's keyboard: only built with the engine, not in the headless tests.
#define FUNKE_UI_BUILD
#include "FunkeUIKit.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "FunkeUI.hpp"
#include "Gui/UIWindow.hpp"
#include <cmath>

namespace Funke::UI::Kit {
	PropertyGrid::ColorSampler PropertyGrid::CaptureWindowColors(Document& document) {
		auto* window = UI::GetWindow(document);
		auto frame = window ? window->RequestFrame() : ScreenCapture::RequestFrame();
		return [frame, scale = UI::GetScale(document)](float x, float y, int dx, int dy) -> uint32_t {
			x = std::floor(x * scale) + dx;
			y = std::floor(y * scale) + dy;
			if (!(x >= 0 && y >= 0 && x < frame->Width && y < frame->Height)) return 0;
			const size_t offset = (size_t(y) * frame->Width + size_t(x)) * 4;
			const auto* rgb = frame->RGBA.data() + offset;
			return uint32_t(rgb[0]) << 24 | uint32_t(rgb[1]) << 16 | uint32_t(rgb[2]) << 8 | 255u;
		};
	}

	void ReadEngineKeys(Keys& keys) {
		keys.Held.reset();
		keys.Pressed.reset();
		// Kit key codes share the engine's values, up to RightSuper.
		for (int i = int(KeyCode::Space); i <= int(KeyCode::RightSuper); ++i) {
			const auto code = static_cast<Funke::KeyCode>(i);
			if (Funke::Input::GetKey(code)) keys.Held.set(size_t(i));
			if (Funke::Input::GetKeyDownForUI(code)) keys.Pressed.set(size_t(i));
		}
	}

	void ReadEngineKeys(Keys& keys, const Document& document) {
		const Funke::UIWindow* window = UI::GetWindow(document);
		if (!window) {
			ReadEngineKeys(keys);
			return;
		}
		keys.Held.reset();
		keys.Pressed.reset();
		for (int i = int(KeyCode::Space); i <= int(KeyCode::RightSuper); ++i) {
			const auto code = static_cast<Funke::KeyCode>(i);
			if (window->GetKey(code)) keys.Held.set(size_t(i));
			if (window->GetKeyDown(code)) keys.Pressed.set(size_t(i));
		}
	}
}

#include "pch.hpp"
#include "Core/Window.hpp"
#include "Core/Application.hpp"
#include "Core/Platform/SDLInputMapping.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace Funke {
	 namespace {
		struct VirtualPad {
			SDL_Joystick* Joystick = nullptr;
			SDL_JoystickID Id = 0;
		};
		// Same name and IDs for every device on purpose: they share a GUID like two identical physical pads.
		std::array<VirtualPad, Input::k_MaxGamepads> s_Pads{};

		VirtualPad* Pad(int device) {
			return device >= 0 && device < Input::k_MaxGamepads ? &s_Pads[static_cast<size_t>(device)] : nullptr;
		}
	}

	int Window::ConnectAutomationGamepad(int device) {
		auto* app = Application::GetInstance();
		VirtualPad* pad = Pad(device);
		if (!app || !pad) return -1;
		if (!pad->Joystick) {
			bool free = false;
			for (const auto& slot : app->m_Input.m_Gamepads) if (!slot.Handle) free = true;
			if (!free) return -1;
			SDL_VirtualJoystickDesc desc{};
			SDL_INIT_INTERFACE(&desc);
			desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
			desc.name = "Funke Automation";
			desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
			desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
			desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
			desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
			pad->Id = SDL_AttachVirtualJoystick(&desc);
			if (!pad->Id) return -1;
			pad->Joystick = SDL_OpenJoystick(pad->Id);
			if (!pad->Joystick) { SDL_DetachVirtualJoystick(pad->Id); pad->Id = 0; return -1; }
			SDL_SetJoystickVirtualAxis(pad->Joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
			SDL_SetJoystickVirtualAxis(pad->Joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
			SDL_UpdateJoysticks();
			app->m_Input.OnGamepadAdded(pad->Id);
		}
		for (int i = 0; i < Input::k_MaxGamepads; ++i) if (app->m_Input.m_Gamepads[i].JoystickId == pad->Id) return i;
		DisconnectAutomationGamepad(device);
		return -1;
	}

	bool Window::InjectGamepadButton(int button, bool pressed, int device) {
		const VirtualPad* pad = Pad(device);
		const int mapped = SDLInputMapping::SDLGamepadButtonFromIndex(button);
		return pad && pad->Joystick && mapped >= 0 && SDL_SetJoystickVirtualButton(pad->Joystick, mapped, pressed);
	}

	bool Window::InjectGamepadAxis(int axis, float value, int device) {
		const VirtualPad* pad = Pad(device);
		if (!pad || !pad->Joystick || axis < 0 || axis >= SDL_GAMEPAD_AXIS_COUNT || !std::isfinite(value) || value < -1 || value > 1) return false;
		return SDL_SetJoystickVirtualAxis(pad->Joystick, axis, value == -1 ? -32768 : static_cast<Sint16>(std::lround(value * 32767)));
	}

	void Window::RefreshAutomationGamepad() {
		if (std::none_of(s_Pads.begin(), s_Pads.end(), [](const VirtualPad& pad) { return pad.Joystick != nullptr; })) return;
		SDL_UpdateJoysticks();
		if (auto* app = Application::GetInstance()) app->m_Input.PollGamepads(false);
	}

	void Window::DisconnectAutomationGamepad(int device) {
		if (device < 0) {
			for (int i = 0; i < Input::k_MaxGamepads; ++i) DisconnectAutomationGamepad(i);
			return;
		}
		VirtualPad* pad = Pad(device);
		if (!pad || !pad->Id) return;
		if (auto* app = Application::GetInstance()) app->m_Input.OnGamepadRemoved(pad->Id);
		if (pad->Joystick) SDL_CloseJoystick(pad->Joystick);
		SDL_DetachVirtualJoystick(pad->Id);
		*pad = VirtualPad{};
	}
}

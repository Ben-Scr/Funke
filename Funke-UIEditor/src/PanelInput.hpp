#pragma once

#include "Core/Input.hpp"
#include "Gui/UIWindow.hpp"
#include "FunkeUI.hpp"

namespace Funke::UIEditor {
	// Panels share the scene, but each native document owns its keyboard, pointer and DPI.
	struct PanelInput {
		static inline thread_local UI::Document* Document = nullptr;
		static inline thread_local UIWindow* Window = nullptr;

		struct Scope {
			UI::Document* Previous = Document;
			UIWindow* PreviousWindow = Window;

			explicit Scope(UI::Document* document) {
				Document = document;
				Window = document ? UI::GetWindow(*document) : nullptr;
			}
			~Scope() { Document = Previous; Window = PreviousWindow; }
		};

		static Vec2 GetMousePosition() {
			if (!Window) return Input::GetMousePosition();
			return Window->HasMouse() ? Window->GetMousePosition() : Vec2(-1, -1);
		}
		static float ScrollValue() { return Window ? Window->GetWheel() : Input::ScrollValue(); }
		static bool GetMouse(MouseButton b) { return Window ? Window->GetMouse(int(b)) : Input::GetMouse(b); }
		static bool GetMouseDown(MouseButton b) { return Window ? Window->GetMouseDown(int(b)) : Input::GetMouseDown(b); }
		static bool GetMouseUp(MouseButton b) { return Window ? Window->GetMouseUp(int(b)) : Input::GetMouseUp(b); }
		static bool GetKey(KeyCode k) { return Window ? Window->GetKey(k) : Input::GetKey(k); }
		static bool GetKeyDown(KeyCode k) { return Window ? Window->GetKeyDown(k) : Input::GetKeyDown(k); }
	};
}

#pragma once
#include "Panels.hpp"

namespace Funke::UIEditor {
	// Shared controls for the dockable tools. A width of zero shares the available space.
	struct ToolWidgets {
		UI::WidgetTree& Tree;
		const Kit::Palette& Colors;

		void Workspace(Key viewport, Key root, Key parent) {
			auto scroll = MakeWidget(viewport, parent, UI::Kind::Scroll);
			scroll.Options = UI::Horizontal;
			Tree.Add(scroll);
			auto body = MakeWidget(root, viewport, UI::Kind::Column);
			body.WidthPercent = 100;
			body.MinWidth = 640;
			body.Padding = 12;
			body.Gap = 10;
			body.Options = UI::ClipChildren;
			Tree.Add(body);
		}

		void Group(Key id, Key parent, UI::Kind kind, float height = 0, float gap = 8, float padding = 0, float width = 0) {
			auto w = MakeWidget(id, parent, kind);
			w.Height = height;
			w.Width = width;
			w.Gap = gap;
			w.Padding = padding;
			w.Options = UI::ClipChildren;
			Tree.Add(w);
		}

		void Label(Key id, Key parent, std::string_view text, uint32_t color, float width = 0, float size = 14, bool wrap = false) {
			auto w = MakeLabel(id, parent, color, size);
			w.Width = width;
			if (wrap) w.Overflow = UI::TextOverflow::Wrap;
			Tree.Add(w, text);
		}

		void Button(Key id, Key parent, std::string_view title, float width, std::string_view tip, bool enabled = true, bool primary = false, uint32_t ink = 0) {
			auto w = MakeWidget(id, parent, UI::Kind::Button);
			w.Width = width;
			w.Height = 26;
			w.AlignY = .5f;
			w.FontSize = 14;
			w.Radius = Colors.IsPill() ? 13.f : 4.f;
			w.BorderWidth = -1;
			w.Background = primary ? Colors.Accent : Colors.Surface;
			w.Foreground = ink ? ink : primary ? Colors.OnAccent : Colors.Text;
			if (!enabled) w.Options = UI::Disabled;
			Tree.Add(w, title, {}, tip);
		}

		void Field(Key id, Key parent, std::string_view value, std::string_view hint, float width = 0, bool multiline = false, bool number = false) {
			auto w = MakeWidget(id, parent, UI::Kind::TextField);
			w.Height = multiline ? 0.f : 26.f;
			w.Width = width;
			w.AlignY = .5f;
			w.FontSize = 14;
			w.Padding = 7;
			w.Radius = Colors.IsPill() && !multiline ? 13.f : 4.f;
			w.Background = Colors.FieldFill();
			w.Foreground = Colors.Text;
			w.BorderWidth = Colors.IsPill() ? -1.f : 1.f;
			w.BorderColor = Colors.Line;
			if (multiline) w.Options = UI::Multiline;
			if (number) { w.Input = UI::InputType::Number; w.MaxLength = 5; }
			Tree.Add(w, value, hint, hint);
		}

		void Check(Key id, Key parent, std::string_view title, bool checked, float width, std::string_view tip) {
			auto w = MakeWidget(id, parent, UI::Kind::Checkbox);
			w.Width = width;
			w.Height = 22;
			w.AlignY = .5f;
			w.FontSize = 14;
			w.Value = checked ? 1.f : 0.f;
			w.Foreground = Colors.Text;
			w.Accent = Colors.Accent;
			Tree.Add(w, title, {}, tip);
		}
	};
}

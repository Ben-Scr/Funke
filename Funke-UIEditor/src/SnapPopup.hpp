#pragma once

#include "Panels.hpp"
#include "Preferences.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace Funke::UIEditor {
	class SnapPopup {
		static constexpr Key Box = k_EditorViewFirst + 100, Enabled = Box + 1, Link = Box + 2,
			Rotation = Box + 3, Scale = Box + 4, Guides = Box + 5, Number = Box + 6, Label = Box + 11;
		static constexpr float Width = 260, Height = 234;
		struct Field {
			const char* Name;
			float Preferences::Values::*Value;
			float Increment;
			int Decimals;
		};
		static constexpr Field Fields[] = {
			{ "X", &Preferences::Values::GridSizeX, .05f, 3 },
			{ "Y", &Preferences::Values::GridSizeY, .05f, 3 },
			{ "Snap rotation", &Preferences::Values::RotationSnapDegrees, .5f, 1 },
			{ "Snap scale", &Preferences::Values::ScaleSnap, .01f, 3 },
			{ "UI alignment guides", &Preferences::Values::AlignmentSnapThreshold, .5f, 0 },
		};

		static std::string Format(int index) {
			const auto& field = Fields[index];
			const float value = Preferences::Get().*field.Value;
			const int decimals = value < .001f ? 4 : value < .1f ? 3 : index == 4 && value != std::round(value) ? 1 : field.Decimals;
			return std::format("{:.{}f}{}", value, decimals, index == 4 ? " px" : "");
		}

		void Set(UI::Document& document, int index, float value) {
			auto& prefs = Preferences::Get();
			if (index == 1 && prefs.GridSnapLinkXY) return;
			prefs.*Fields[index].Value = value;
			Preferences::Changed();
			document.SetText(Number + index, Format(index));
			if (index == 0 && prefs.GridSnapLinkXY) document.SetText(Number + 1, Format(1));
		}

		void Submit(UI::Document& document, Key id) {
			if (id < Number || id >= Number + std::size(Fields)) return;
			const int index = int(id - Number);
			std::string_view text;
			if (!document.GetText(id, text)) return;
			if (index == 4 && text.ends_with("px")) text.remove_suffix(2);
			while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
			while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
			float value = 0;
			const auto end = text.data() + text.size();
			auto parsed = std::from_chars(text.data(), end, value);
			if (parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value)) Set(document, index, value);
			else document.SetText(id, Format(index));
		}

		UI::Rect m_Anchor{};
		Key m_Scrub = 0;
		float m_Start = 0, m_X = 0;

	public:
		bool Open = false;

		void Toggle(UI::Document& document, Key arrow) {
			Open = !Open && document.GetBounds(arrow, m_Anchor);
			m_Scrub = 0;
		}

		void Build(UI::WidgetTree& tree, Key overlay, UI::Document& document, const UI::Kit::Palette& p, bool enabled) {
			using namespace UI;
			if (!Open) return;
			const auto& v = Preferences::Get();
			Rect screen;
			if (!document.GetBounds(overlay, screen)) return;
			auto box = MakeWidget(Box, overlay, Kind::Column);
			box.Options = Popover;
			box.ZIndex = 60;
			box.Width = Width;
			box.Height = Height;
			box.X = std::clamp(m_Anchor.X + m_Anchor.Width - Width, 0.f, std::max(0.f, screen.Width - Width));
			const float below = m_Anchor.Y + m_Anchor.Height + 7;
			box.Y = below + Height <= screen.Height ? below : std::max(0.f, m_Anchor.Y - Height - 7);
			box.Padding = 12;
			box.Gap = 6;
			box.Background = p.Popup;
			box.BorderColor = p.Border;
			box.BorderWidth = 1;
			box.Radius = p.IsPill() ? 16.f : 7.f;
			box.ShadowColor = p.Shadow;
			box.ShadowBlur = 18;
			box.ShadowY = 5;
			if (p.IsGlass()) { box.BackdropBlur = p.Glass * 1.6f; box.Refraction = p.GlassRefraction; }
			tree.Add(box, {}, "Grid snapping settings");

			Key next = Box + 20;
			auto row = [&] {
				auto w = MakeWidget(next++, Box, Kind::Row);
				w.Height = 29;
				w.Gap = 7;
				w.AlignY = .5f;
				tree.Add(w);
				return w.Id;
			};
			auto line = [&] {
				auto w = MakeWidget(next++, Box, Kind::Box);
				w.Height = 1;
				w.Background = p.Line;
				tree.Add(w);
			};
			auto check = [&](Key parent, Key id, bool on, const char* text) {
				auto w = MakeWidget(id, parent, id == Enabled ? Kind::Toggle : Kind::Checkbox);
				w.Width = id == Enabled ? 32.f : 23.f;
				w.Height = id == Enabled ? 18.f : 23.f;
				w.AlignY = .5f;
				w.Value = on ? 1.f : 0.f;
				w.Accent = p.Accent;
				tree.Add(w, {}, text);
			};
			auto number = [&](Key parent, int i) {
				const bool linked = i == 1 && v.GridSnapLinkXY;
				auto label = MakeLabel(Label + i, parent, linked ? p.MutedText : p.Text, 14);
				label.AlignY = .5f;
				label.Height = 29;
				if (!linked) label.Options |= PointerEvents | ScrubHorizontal;
				if (i >= 2) tree.Add(label, Fields[i].Name);
				auto w = MakeWidget(Number + i, parent, Kind::TextField);
				w.Width = 70;
				w.Height = 29;
				w.FontSize = 14;
				w.Align = TextAlign::Center;
				w.AlignY = .5f;
				w.Radius = p.IsPill() ? 14.f : 5.f;
				w.Padding = 4;
				w.Background = p.Surface;
				w.Foreground = linked ? p.MutedText : p.Text;
				w.Input = InputType::Decimal;
				if (linked) w.Options |= Disabled;
				std::string_view draft;
				const auto formatted = Format(i);
				if (document.FocusedField() != w.Id || !document.GetText(w.Id, draft)) draft = formatted;
				tree.Add(w, draft, Fields[i].Name);
				if (i < 2) tree.Add(label, Fields[i].Name);
			};

			const Key toggle = row();
			check(toggle, Enabled, enabled, "Snap to grid");
			tree.Add(MakeLabel(next++, toggle, p.Text, 14), "Snap to grid");
			auto heading = MakeLabel(next++, Box, p.Text, 14);
			heading.Height = 20;
			tree.Add(heading, "Grid Size");
			const Key grid = row();
			auto link = MakeWidget(Link, grid, Kind::Button);
			link.Width = link.Height = 29;
			link.Padding = 0;
			link.BorderWidth = -1;
			link.Radius = p.IsPill() ? 14.f : 5.f;
			link.Background = v.GridSnapLinkXY ? p.Highlight : p.Surface;
			Kit::AddTip(tree, link, {}, "Link X and Y", "Link X and Y so they share one grid size");
			Kit::AddIcon(tree, next++, Link, EditorIcons::Get("link", 16, Kit::Icons::Link), 16, v.GridSnapLinkXY ? p.Text : p.MutedText);
			number(grid, 0);
			number(grid, 1);
			line();
			const Key rot = row();
			check(rot, Rotation, v.RotationSnapEnabled, Fields[2].Name);
			number(rot, 2);
			const Key scale = row();
			check(scale, Scale, v.ScaleSnapEnabled, Fields[3].Name);
			number(scale, 3);
			line();
			const Key guides = row();
			check(guides, Guides, v.AlignmentGuidesEnabled, Fields[4].Name);
			number(guides, 4);
		}

		bool Handle(UI::Document& document, const UI::Event& e, bool& enabled) {
			using namespace UI;
			if (!Open || e.Id < Box || e.Id >= Box + 40) return false;
			auto& v = Preferences::Get();
			if (e.Type == UI::EventType::Cancel) {
				if (e.Id == Box) Submit(document, document.FocusedField());
				m_Scrub = 0;
				Open = false;
			} else if (e.Id == Link && e.Type == UI::EventType::Click) {
				v.GridSnapLinkXY = !v.GridSnapLinkXY;
				Preferences::Changed();
			} else if (e.Type == UI::EventType::Change) {
				const bool on = e.Value > .5f;
				if (e.Id == Enabled) enabled = on;
				if (e.Id == Rotation) v.RotationSnapEnabled = on;
				if (e.Id == Scale) v.ScaleSnapEnabled = on;
				if (e.Id == Guides) v.AlignmentGuidesEnabled = on;
				Preferences::Changed();
			} else if (e.Type == UI::EventType::Submitted || e.Type == UI::EventType::Blur) {
				Submit(document, e.Id);
				if (e.Type == UI::EventType::Submitted) document.SetFocus(0);
			} else if (e.Id >= Label && e.Id < Label + std::size(Fields)) {
				const int i = int(e.Id - Label);
				if (e.Type == UI::EventType::PointerDown) {
					document.ClaimPointer(e.Id);
					m_Scrub = e.Id;
					m_X = e.X;
					m_Start = v.*Fields[i].Value;
				} else if (m_Scrub == e.Id && e.Type == UI::EventType::PointerMove)
					Set(document, i, m_Start + (e.X - m_X) * Fields[i].Increment);
				else if (e.Type == UI::EventType::PointerUp) m_Scrub = 0;
			}
			return true;
		}

		void ListParts(std::vector<std::pair<std::string, Key>>& parts) const {
			if (!Open) return;
			parts.emplace_back("snap.popup", Box);
			parts.emplace_back("snap.enabled", Enabled);
			parts.emplace_back("snap.link", Link);
			parts.emplace_back("snap.rotation", Rotation);
			parts.emplace_back("snap.scale", Scale);
			parts.emplace_back("snap.guides", Guides);
			for (int i = 0; i < int(std::size(Fields)); ++i) parts.emplace_back(std::string("snap.field.") + Fields[i].Name, Number + i);
		}
	};
}

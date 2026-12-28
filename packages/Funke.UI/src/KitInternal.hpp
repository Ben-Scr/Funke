#pragma once
// Helpers shared by the Kit*.cpp controls; not part of the public kit.
#ifndef FUNKE_UI_BUILD
#define FUNKE_UI_BUILD
#endif
#include "FunkeUIKit.hpp"
#include "Utils/CharConv.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Funke::UI::Kit::Detail {
	// Each candidate index appears once. Only the selection from before the gesture
	// needs a membership check, and its original order stays in the control's vector.
	class SelectionFlags {
	public:
		SelectionFlags(size_t count, const std::vector<int>& selected) {
			if (selected.size() == 1) m_Single = selected.front();
			if (selected.size() < 2) return;
			m_Flags.resize(count);
			for (int index : selected) if (size_t(index) < count) m_Flags[size_t(index)] = true;
		}
		bool Contains(int index) const {
			return index == m_Single || (size_t(index) < m_Flags.size() && m_Flags[size_t(index)]);
		}
	private:
		int m_Single = -1;
		std::vector<bool> m_Flags;
	};

	inline Widget Make(Key id, Kind type, Key parent = 0) {
		Widget w;
		w.Id = id;
		w.Parent = parent;
		w.Type = type;
		return w;
	}
	// An icon widget of the given box (Fit Contain) without position; add it with tree.Add(w, IconText(icon)).
	inline Widget MakeIcon(Key id, Key parent, Icon icon, float size, uint32_t color, float stroke = 2) {
		Widget w = Make(id, icon.Texture ? Kind::Image : Kind::Path, parent);
		w.Width = w.Height = size;
		w.Fit = ImageFit::Contain;
		w.Options = ExcludeSemantics;
		if (icon.Texture) {
			w.Texture = icon.Texture;
			w.Style |= PixelSnapImage;
			// Colored images keep their own colors; only the alpha of the color fades them.
			w.Background = icon.Colored ? 0xffffff00u | (color ? color & 0xffu : 0xffu) : color ? color : 0xebecefff;
		} else if (icon.Filled) w.Background = color ? color : 0xebecefff;
		else {
			w.BorderWidth = stroke;
			w.BorderColor = color;
		}
		return w;
	}
	inline std::string_view IconText(Icon icon) { return icon.Texture ? std::string_view() : icon.Path; }
	// A transparent but set background: buttons keep their hover tint without a body.
	inline constexpr uint32_t k_Clear = 0x00000001;
	// A transparent accent: no native hover tint or drag ghost.
	inline constexpr uint32_t k_Quiet = 0xffffff00;

	inline char Lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
	inline size_t FindNoCase(std::string_view text, std::string_view part) {
		if (part.empty()) return 0;
		if (part.size() > text.size()) return std::string_view::npos;
		for (size_t i = 0; i + part.size() <= text.size(); ++i) {
			size_t j = 0;
			while (j < part.size() && Lower(text[i + j]) == Lower(part[j])) ++j;
			if (j == part.size()) return i;
		}
		return std::string_view::npos;
	}
	inline void AppendLower(std::string& out, std::string_view text) {
		for (char c : text) out.push_back(Lower(c));
	}
	// Rich text markup with the literal characters escaped.
	inline void AppendEscaped(std::string& out, std::string_view text) {
		for (char c : text) {
			if (c == '<') out += "&lt;";
			else if (c == '>') out += "&gt;";
			else if (c == '&') out += "&amp;";
			else out.push_back(c);
		}
	}
	inline void AppendHex(std::string& out, uint32_t color) {
		static constexpr char k_Digits[] = "0123456789abcdef";
		out.push_back('#');
		for (int shift = 28; shift >= 0; shift -= 4) out.push_back(k_Digits[(color >> shift) & 15]);
	}
	// Up to `decimals` digits after the point, trailing zeros dropped; locale independent.
	inline void AppendNumber(std::string& out, double value, int decimals = 3) {
		if (!std::isfinite(value)) value = 0;
		const double scale = std::pow(10.0, decimals);
		value = std::round(value * scale) / scale;
		if (value == 0) value = 0;
		char buffer[64];
		auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed, decimals);
		if (error != std::errc{}) { out += '0'; return; }
		std::string_view text(buffer, size_t(end - buffer));
		if (text.find('.') != std::string_view::npos) {
			while (text.back() == '0') text.remove_suffix(1);
			if (text.back() == '.') text.remove_suffix(1);
		}
		out += text;
	}
	inline void AppendPathPoint(std::string& out, char command, float x, float y) {
		out += command;
		AppendNumber(out, x, 2);
		out += ' ';
		AppendNumber(out, y, 2);
	}

	// How a tab strip deals with too little room. The unchosen tabs first lose their close buttons, then share the room
	// with shortened titles, then show only their icons. Tabs that still do not fit go behind the overflow button.
	struct TabFit {
		// Only the chosen tab keeps its close button.
		bool Compact = false;
		// The unchosen tabs share the free room up to their own width.
		bool Squeezed = false;
		// The unchosen tabs that have an icon show nothing else.
		bool IconsOnly = false;
		// The chosen tab: 0 keeps its own width, above 0 is a fixed width, below 0 takes the room the others leave.
		float Chosen = 0;
		bool operator==(const TabFit&) const = default;
		// Whether the tabs use up the strip, so the space after them must not take a share.
		bool Fills() const { return Squeezed || Chosen < 0; }
	};
	// Width has the close button in it, Close is what dropping that button saves. Icon is the width without a title, 0 for
	// tabs without an icon.
	struct TabSize {
		float Width = 0, Close = 0, Icon = 0;
		bool operator==(const TabSize&) const = default;
	};
	inline float OverflowWidth(float fontSize, size_t tabs) { return fontSize * (tabs > 10 ? 3.5f : 2.9f); }
	// Keeps the overflow button off the strip's end.
	inline constexpr float k_OverflowEnd = 2;
	inline TabFit FitTabs(std::span<const TabSize> tabs, int chosen, float room, float gap, float fontSize, std::vector<int>& hidden) {
		hidden.clear();
		TabFit fit;
		const float readable = fontSize * 6, own = tabs[size_t(chosen)].Width + gap;
		const float shortened = std::min(own, fontSize * 9 + gap);
		auto natural = [&](const TabSize& t) { return (fit.IconsOnly && t.Icon > 0 ? t.Icon : t.Width - t.Close) + gap; };
		auto least = [&](const TabSize& t) { return std::min(natural(t), readable + gap); };
		float total = own, wanted = 0, needed = 0;
		auto sum = [&] {
			wanted = needed = 0;
			for (int i = 0; i < int(tabs.size()); ++i) {
				if (i == chosen) continue;
				wanted += natural(tabs[size_t(i)]);
				needed += least(tabs[size_t(i)]);
			}
		};
		for (int i = 0; i < int(tabs.size()); ++i) if (i != chosen) total += tabs[size_t(i)].Width + gap;
		if (total <= room) return fit;
		fit.Compact = true;
		sum();
		if (shortened + needed > room) {
			fit.IconsOnly = true;
			sum();
		}
		if (shortened + needed > room && tabs.size() > 1) {
			room -= OverflowWidth(fontSize, tabs.size()) + k_OverflowEnd + 2 * gap;
			wanted = needed = 0;
			for (int i = 0; i < int(tabs.size()); ++i) {
				if (i == chosen) continue;
				const auto& t = tabs[size_t(i)];
				if (shortened + needed + least(t) > room) { hidden.push_back(i); continue; }
				wanted += natural(t);
				needed += least(t);
			}
		}
		if (own + wanted <= room) return fit;
		if (shortened + wanted <= room || wanted <= needed) fit.Chosen = -1;
		else {
			fit.Squeezed = true;
			if (own + needed > room) fit.Chosen = shortened - gap;
		}
		return fit;
	}
	// The width of a tab button under a fit; MaxWidth stops shared room at the tab's own width.
	inline void SizeTab(Widget& tab, const TabFit& fit, const TabSize& size, bool chosen) {
		if (chosen ? fit.Chosen < 0 : fit.Squeezed && !(fit.IconsOnly && size.Icon > 0)) {
			tab.Width = 0;
			tab.MaxWidth = chosen ? size.Width : size.Width - size.Close;
		} else tab.Width = chosen && fit.Chosen > 0 ? fit.Chosen : -1;
	}
	// Lists every tab: the number of hidden ones and a chevron, `drop` below the middle of the strip. Takes the keys id, row, count, arrow and end.
	inline void AddTabOverflow(WidgetTree& tree, Key id, Key row, Key count, Key arrow, Key end, Key parent, size_t hidden, size_t tabs,
		float height, float drop, float radius, float fontSize, uint32_t color, std::string_view name) {
		Widget button = Make(id, Kind::Button, parent);
		button.Width = OverflowWidth(fontSize, tabs);
		button.Height = height;
		button.AlignY = .5f;
		button.Y = drop;
		button.Padding = 0;
		button.Radius = radius;
		button.Background = (color & 0xffffff00u) | 0x24;
		button.BorderWidth = -1;
		tree.Add(button, {}, name, name);
		Widget line = Make(row, Kind::Row, id);
		line.Width = -1;
		line.AlignX = .5f;
		line.Gap = 4;
		line.Options = ExcludeSemantics;
		tree.Add(line);
		Widget text = Make(count, Kind::Text, row);
		text.Width = -1;
		text.AlignY = .5f;
		text.FontSize = fontSize * .9f;
		text.Foreground = color;
		text.Options = ExcludeSemantics;
		tree.Add(text, "+" + std::to_string(hidden));
		AddIcon(tree, arrow, row, Icons::ChevronDown, fontSize * .75f, color, 2);
		Widget space = Make(end, Kind::Spacer, parent);
		space.Width = k_OverflowEnd;
		tree.Add(space);
	}

	inline std::string Number(double value, int decimals = 3) { std::string s; AppendNumber(s, value, decimals); return s; }
	inline bool ParseNumber(std::string_view text, float& value) {
		while (!text.empty() && (text.front() == ' ' || text.front() == '+')) text.remove_prefix(1);
		while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
		if (text.empty()) return false;
		double parsed = 0;
		auto [end, error] = CharConv::ParseFloat(text.data(), text.data() + text.size(), parsed);
		if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(parsed)) return false;
		value = float(parsed);
		return true;
	}
	inline uint32_t Mix(uint32_t a, uint32_t b, float t) {
		uint32_t out = 0;
		for (int shift = 0; shift < 32; shift += 8) {
			const float x = float((a >> shift) & 255), y = float((b >> shift) & 255);
			out |= uint32_t(std::lround(x + (y - x) * t)) << shift;
		}
		return out;
	}
}

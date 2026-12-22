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
#include <string>
#include <string_view>

namespace Funke::UI::Kit::Detail {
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

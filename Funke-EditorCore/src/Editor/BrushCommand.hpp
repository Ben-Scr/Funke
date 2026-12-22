#pragma once

#include "Assets/AssetRegistry.hpp"
#include "DevTools/DevConsole.hpp"
#include "Scene/EditorTool.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>

namespace Funke::BrushCommand {
	inline constexpr const char* Name = "editor.brush";
	inline constexpr const char* Usage = "editor.brush <status | on | off | mode paint|erase|rect | texture <guid|asset path|0> | color <r> <g> <b> [a] | stroke <x> <y> [<x> <y> ...]>";
	inline constexpr const char* Description = "Editor brush on the selected entity's tilemap-like component; a stroke is one undo step (world coordinates).";

	inline bool ParseFloat(const std::string& text, float& out) {
		char* end = nullptr;
		out = std::strtof(text.c_str(), &end);
		return std::isfinite(out) && end && *end == '\0' && end != text.c_str();
	}

	inline bool ParseMode(const std::string& text, EditorBrushMode& out) {
		if (text == "paint") out = EditorBrushMode::Paint;
		else if (text == "erase") out = EditorBrushMode::Erase;
		else if (text == "rect" || text == "rectangle") out = EditorBrushMode::Rectangle;
		else return false;
		return true;
	}

	template<class Stroke>
	DevCommandResult Run(const std::vector<std::string>& args, EditorBrush& brush, bool& enabled, Stroke stroke) {
		if (args.empty() || args[0] == "status") {
			return DevCommandResult::Ok(std::string("mode ") + EditorTools::GetModeLabel(brush.Mode)
				+ ", texture " + std::to_string(brush.Texture)
				+ ", enabled " + (enabled ? "yes" : "no"));
		}
		const std::string& verb = args[0];
		if (verb == "on" || verb == "off") {
			enabled = verb == "on";
			return DevCommandResult::Ok(std::string("brush ") + verb);
		}
		if (verb == "mode") {
			if (args.size() != 2 || !ParseMode(args[1], brush.Mode)) return DevCommandResult::Error("mode needs paint, erase or rect");
			return DevCommandResult::Ok(std::string("mode ") + EditorTools::GetModeLabel(brush.Mode));
		}
		if (verb == "texture") {
			if (args.size() != 2) return DevCommandResult::Error("texture needs a GUID, an asset path or 0");
			uint64_t guid = 0;
			const std::string& text = args[1];
			const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), guid);
			if (error != std::errc() || end != text.data() + text.size()) guid = AssetRegistry::GetGUID(text);
			if (guid == 0 ? text != "0" : AssetRegistry::GetKind(guid) != AssetKind::Texture) return DevCommandResult::Error("'" + text + "' is not a texture asset");
			brush.Texture = guid;
			return DevCommandResult::Ok("texture " + std::to_string(guid));
		}
		if (verb == "color") {
			if (args.size() != 4 && args.size() != 5) return DevCommandResult::Error("color needs r g b [a] in 0..1");
			float c[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			for (std::size_t i = 1; i < args.size(); ++i) {
				if (!ParseFloat(args[i], c[i - 1])) return DevCommandResult::Error("'" + args[i] + "' is not a number");
			}
			brush.Tint = Color{ c[0], c[1], c[2], c[3] };
			return DevCommandResult::Ok("color set");
		}
		if (verb != "stroke") return DevCommandResult::Error("unknown brush command '" + verb + "'");
		if (args.size() < 3 || (args.size() - 1) % 2 != 0) return DevCommandResult::Error("stroke needs x y pairs");
		std::vector<Vec2> points;
		for (std::size_t i = 1; i + 1 < args.size(); i += 2) {
			Vec2 point;
			if (!ParseFloat(args[i], point.x) || !ParseFloat(args[i + 1], point.y)) return DevCommandResult::Error("stroke coordinates must be numbers");
			points.push_back(point);
		}
		return stroke(points);
	}
}

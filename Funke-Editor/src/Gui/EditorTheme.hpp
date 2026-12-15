#pragma once
#include "Gui/NavigationIcon.hpp"
#include <imgui.h>
#include <string_view>

namespace Funke::EditorTheme {

	// Semantic colors follow the active canvas, including custom palettes.
	inline bool IsDark() {
		const ImVec4 bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
		return (0.2126f * bg.x + 0.7152f * bg.y + 0.0722f * bg.z) < 0.5f;
	}

	inline bool IsTranslucent() {
		return ImGui::GetStyleColorVec4(ImGuiCol_WindowBg).w < 0.99f;
	}

	// Keep package and registry identifiers stable while using line art in compact component rows.
	inline std::string_view ComponentGlyph(std::string_view name) {
		if (name == "camera") return "ui_camera";
		if (name == "audio_source") return "ui_audio";
		return name;
	}

	namespace Colors {

		inline ImVec4 Gray(int level) {
			const float value = level / 255.0f;
			return ImVec4(value, value, value, 1.0f);
		}

		// Thin marks need more contrast than the selected surface behind them.
		inline ImVec4 AccentFor(bool dark) { return Gray(dark ? 156 : 84); }
		inline ImVec4 Accent() { return AccentFor(IsDark()); }

		inline ImVec4 HighlightFor(bool dark) {
			return ImGui::ColorConvertU32ToFloat4(NavigationColors::ForTheme(dark).SelectedText);
		}
		inline ImVec4 Highlight() { return HighlightFor(IsDark()); }

		inline ImVec4 Primary() { return Gray(IsDark() ? 94 : 68); }
		inline ImVec4 SwitchTrack() { return Gray(IsDark() ? 128 : 84); }

		// Tint only line glyphs. Illustrated and package assets supply their own colours.
		inline ImVec4 ComponentIcon(std::string_view name, bool muted = false) {
			ImVec4 tint(1, 1, 1, 1);
			if (name == "move" || name == "bounding_box" || name == "post_processing" || name == "ui_audio")
				tint = IsDark() ? ImVec4(0.8f, 0.68f, 1, 1) : ImVec4(0.42f, 0.23f, 0.72f, 1);
			else if (name == "text" || name == "caret" || name == "sprite_layers" || name == "image" || name == "ui_camera")
				tint = IsDark() ? ImVec4(0.46f, 0.8f, 1, 1) : ImVec4(0.04f, 0.36f, 0.61f, 1);
			else if (name == "grid" || name == "link" || name == "terrain" || name == "mesh_2d")
				tint = IsDark() ? ImVec4(0.46f, 0.86f, 0.76f, 1) : ImVec4(0.02f, 0.40f, 0.35f, 1);
			else if (name == "entity")
				tint = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
			if (muted) tint.w *= ImGui::GetStyle().DisabledAlpha;
			return tint;
		}

		// Semantic status colours (text strength). Panels use these instead of literal reds/greens/yellows.
		inline ImVec4 Success() { return IsDark() ? ImVec4(0.482f, 0.788f, 0.435f, 1.00f) : ImVec4(0.212f, 0.533f, 0.188f, 1.00f); }
		inline ImVec4 Warning() { return IsDark() ? ImVec4(0.973f, 0.749f, 0.333f, 1.00f) : ImVec4(0.690f, 0.447f, 0.020f, 1.00f); }
		inline ImVec4 Error()   { return IsDark() ? ImVec4(0.949f, 0.420f, 0.400f, 1.00f) : ImVec4(0.769f, 0.200f, 0.220f, 1.00f); }
		inline ImVec4 Info()    { return IsDark() ? ImVec4(0.420f, 0.660f, 0.950f, 1.00f) : ImVec4(0.120f, 0.420f, 0.780f, 1.00f); }

		// Prefab instance whose source GUID resolves in the AssetRegistry. Blue to match the prefab glyph.
		inline ImVec4 PrefabInstance() {
			return IsDark() ? ImVec4(0.42f, 0.66f, 0.95f, 1.00f) : ImVec4(0.12f, 0.42f, 0.78f, 1.00f);
		}

		// Unresolvable source GUID (deleted file/missing metadata); apply/revert unavailable.
		inline ImVec4 PrefabOrphan() {
			return IsDark() ? ImVec4(0.949f, 0.420f, 0.400f, 1.00f) : ImVec4(0.769f, 0.200f, 0.220f, 1.00f);
		}

		// Marker next to a component header when any field differs from the source prefab.
		inline ImVec4 OverrideMarker() { return Highlight(); }

		inline ImVec4 RowSelection(bool pressed = false) {
			if (pressed) return ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
			return ImGui::ColorConvertU32ToFloat4(NavigationColors::ForTheme(IsDark()).SelectedBg);
		}

		inline ImVec4 AssetTileSelectionBorder() {
			const ImVec4 a = Accent();
			return ImVec4(a.x, a.y, a.z, 0.70f);
		}
	}
}

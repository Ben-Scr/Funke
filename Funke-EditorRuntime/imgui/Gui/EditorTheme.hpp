#pragma once
#include "Gui/NavigationIcon.hpp"
#include "Gui/ComponentIcons.hpp"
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
		// Funke's blue accent (#5B8DEF / #2F6BDB): for active controls and hierarchy drop targets.
		inline ImVec4 BlueAccent() {
			return IsDark() ? ImVec4(0.357f, 0.553f, 0.937f, 1.0f) : ImVec4(0.184f, 0.420f, 0.859f, 1.0f);
		}
		inline ImVec4 PlayModeAccent() { return BlueAccent(); }
		inline ImVec4 SwitchTrack() { return Gray(IsDark() ? 128 : 84); }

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

		inline ImVec4 ComponentIcon(std::string_view glyph, bool muted = false, bool missingPrefab = false) {
			const uint32_t rgba = ComponentIcons::Tint(glyph, IsDark(), 0);
			ImVec4 tint = rgba ? ImVec4((rgba >> 24) / 255.f, ((rgba >> 16) & 255) / 255.f,
				((rgba >> 8) & 255) / 255.f, (rgba & 255) / 255.f) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
			if (missingPrefab) tint = PrefabOrphan();
			if (muted) tint.w *= ImGui::GetStyle().DisabledAlpha;
			return tint;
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

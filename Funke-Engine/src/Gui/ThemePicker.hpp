#pragma once

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

// The theme dropdown shared by Editor and Launcher.
namespace Funke::ThemePicker {
	// Custom has no entry in the list: it only shows as the preview while a palette set through the API is active.
	enum class Mode { Light, Dark, System, Custom };

	namespace Detail {
		template <typename IconLoader>
		inline void DrawRow(ImDrawList* drawList, const ImVec2& pos, float rowHeight, Mode mode, const char* label, IconLoader& loadIcon) {
			constexpr const char* k_Icons[] = { "theme_light", "theme_dark", "monitor", "pen" };
			const float font = ImGui::GetFontSize();
			const float iconSize = std::round(font);
			const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
			const ImVec2 iconMin(pos.x, pos.y + std::floor((rowHeight - iconSize) * 0.5f));
			if (const auto texture = loadIcon(k_Icons[static_cast<int>(mode)], static_cast<int>(iconSize))) {
				drawList->AddImage(static_cast<ImTextureID>(texture), iconMin,
					ImVec2(iconMin.x + iconSize, iconMin.y + iconSize), ImVec2(0, 1), ImVec2(1, 0), text);
			}
			drawList->AddText(ImVec2(pos.x + iconSize + font * 0.5f, pos.y + std::floor((rowHeight - font) * 0.5f)), text, label);
		}
	}

	// labels: Light, Dark, System, Custom. loadIcon(name, pixelSize) returns a texture id or 0.
	template <typename IconLoader>
	inline Mode Dropdown(const char* id, Mode current, IconLoader loadIcon, const char* const (&labels)[4]) {
		constexpr Mode k_Choices[] = { Mode::Light, Mode::Dark, Mode::System };
		const ImGuiStyle& style = ImGui::GetStyle();
		ImDrawList* fieldDrawList = ImGui::GetWindowDrawList();
		const ImVec2 fieldPos = ImGui::GetCursorScreenPos();
		const float frameHeight = ImGui::GetFrameHeight();
		Mode chosen = current;
		// Empty preview: the icon and label are drawn over the frame below.
		if (ImGui::BeginCombo(id, "")) {
			for (Mode mode : k_Choices) {
				ImGui::PushID(static_cast<int>(mode));
				const ImVec2 rowPos = ImGui::GetCursorScreenPos();
				const float rowHeight = ImGui::GetTextLineHeight() + style.FramePadding.y;
				if (ImGui::Selectable("##Theme", mode == current, 0, ImVec2(0.0f, rowHeight))) chosen = mode;
				if (mode == current) ImGui::SetItemDefaultFocus();
				Detail::DrawRow(ImGui::GetWindowDrawList(), ImVec2(rowPos.x + style.FramePadding.x * 0.5f, rowPos.y), rowHeight,
					mode, labels[static_cast<int>(mode)], loadIcon);
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		Detail::DrawRow(fieldDrawList, ImVec2(fieldPos.x + style.FramePadding.x, fieldPos.y), frameHeight,
			current, labels[static_cast<int>(current)], loadIcon);
		return chosen;
	}
}

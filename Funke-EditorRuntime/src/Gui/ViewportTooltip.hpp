#pragma once
#include <imgui.h>
#include <string_view>

namespace Funke::EditorRuntime {
	// A tooltip extending past the window can create a native window and a WebGPU
	// surface just for the hover. Let ImGui place short hints inside the host.
	inline void ShowTooltip(std::string_view text) {
		const ImGuiViewport* host = ImGui::GetWindowViewport();
		if (host && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) && !ImGui::GetDragDropPayload()) {
			const auto& style = ImGui::GetStyle();
			const ImVec2 size = ImGui::CalcTextSize(text.data(), text.data() + text.size());
			const float width = size.x + 2.0f * (style.WindowPadding.x + style.DisplaySafeAreaPadding.x);
			const float height = size.y + 2.0f * (style.WindowPadding.y + style.DisplaySafeAreaPadding.y);
			// Leave room above or below the pointer. Oversized hints retain monitor placement.
			if (width <= host->Size.x && height + 2.0f * ImGui::GetFontSize() <= host->Size.y * 0.5f)
				ImGui::SetNextWindowViewport(host->ID);
		}
		ImGui::SetTooltip("%.*s", static_cast<int>(text.size()), text.data());
	}
}

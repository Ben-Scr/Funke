#pragma once

#include <imgui.h>
#include <string>

namespace Funke::LauncherUI {

	// An empty result means the original text fits. Keep the longest complete UTF-8 suffix.
	inline std::string FitTail(const std::string& text, float maxWidth) {
		const char* start = text.c_str();
		const char* end = start + text.size();
		if (ImGui::CalcTextSize(start, end).x <= maxWidth) return {};
		const float dots = ImGui::CalcTextSize("...").x;
		auto boundary = [&](size_t offset) {
			while (offset < text.size() && (static_cast<unsigned char>(text[offset]) & 0xC0) == 0x80) ++offset;
			return offset;
		};
		size_t lo = 0;
		size_t hi = text.size();
		while (lo < hi) {
			const auto mid = lo + (hi - lo) / 2;
			if (ImGui::CalcTextSize(start + boundary(mid), end).x + dots <= maxWidth) hi = mid;
			else lo = mid + 1;
		}
		return "..." + text.substr(boundary(lo));
	}

}

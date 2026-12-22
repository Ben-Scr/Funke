#include <doctest/doctest.h>

#include "../../../Funke-Launcher/src/Gui/TailEllipsis.hpp"

#include <imgui.h>

#include <string>

using namespace Funke;

TEST_CASE("Launcher path ellipsis keeps the longest fitting UTF-8 suffix") {
	ImGuiContext* context = ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	io.DisplaySize = ImVec2(800.0f, 600.0f);
	ImGui::NewFrame();
	ImGui::Begin("Path widths");
	const std::string path = "C:/Projects/\xE6\x97\xA5\xE6\x9C\xAC/\xF0\x9F\x8E\xAE/Game.funke";
	const float full = ImGui::CalcTextSize(path.c_str()).x;
	const float dots = ImGui::CalcTextSize("...").x;
	CHECK(LauncherUI::FitTail(path, full).empty());
	CHECK(LauncherUI::FitTail("", 0.0f).empty());
	for (float width = 0; width < full; width += 1.0f) {
		std::string expected = "...";
		for (size_t i = 1; i < path.size(); ++i) {
			if ((static_cast<unsigned char>(path[i]) & 0xC0) == 0x80) continue;
			if (ImGui::CalcTextSize(path.c_str() + i).x + dots <= width) {
				expected += path.substr(i);
				break;
			}
		}
		CHECK(LauncherUI::FitTail(path, width) == expected);
	}
	ImGui::End();
	ImGui::EndFrame();
	ImGui::DestroyContext(context);
}

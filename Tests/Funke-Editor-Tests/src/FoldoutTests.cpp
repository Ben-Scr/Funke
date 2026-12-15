#include <doctest/doctest.h>

#include "Gui/Foldout.hpp"

using namespace Funke;

TEST_CASE("Foldout animates a grouped body, reverses in place and preserves search state") {
	ImGuiContext* context = ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	io.DisplaySize = ImVec2(800, 600);
	io.DeltaTime = 1.0f / 60.0f;
	ImGui::GetStyle().ChevronArrows = true;
	auto frame = [&](bool search = false) {
		ImGui::NewFrame();
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoTitleBar);
		auto* window = ImGui::GetCurrentWindow();
		const float clipBottom = window->ClipRect.Max.y;
		const int depth = window->DC.TreeDepth;
		ImGui::BeginGroup();
		if (search) {
			ImGui::SetNextItemStorageID(ImGui::GetID("##search"));
			ImGui::SetNextItemOpen(true);
		}
		const auto header = EditorUI::DrawFoldoutHeader("Asset Browser",
			ImGuiTreeNodeFlags_CollapsingHeader | ImGuiTreeNodeFlags_DefaultOpen, search);
		if (header.BeginBody()) {
			if (header.Fraction < 1.0f) {
				CHECK(window->ClipRect.Max.y < clipBottom);
				CHECK((context->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0);
			}
			if (EditorUI::BeginFoldout("Nested", ImGuiTreeNodeFlags_DefaultOpen)) {
				ImGui::Dummy(ImVec2(100, 100));
				EditorUI::EndFoldout();
			}
			EditorUI::EndFoldout();
		}
		ImGui::EndGroup();
		const float next = ImGui::GetCursorPosY();
		CHECK(window->ClipRect.Max.y == clipBottom);
		CHECK(window->DC.TreeDepth == depth);
		CHECK((context->CurrentItemFlags & ImGuiItemFlags_Disabled) == 0);
		CHECK(window->DC.CursorMaxPos.y <= ImGui::GetCursorScreenPos().y);
		CHECK(EditorUI::FoldoutDetail::g_Bodies.empty());
		ImGui::End();
		ImGui::Render();
		return next;
	};
	auto click = [&] {
		io.AddMouseButtonEvent(0, true);
		frame();
		io.AddMouseButtonEvent(0, false);
		return frame();
	};
	io.AddMousePosEvent(17, 16);
	const float expanded = frame();
	CHECK(frame() == expanded);
	CHECK(click() < expanded);
	const float closing = frame();
	const float reversed = click();
	CHECK(reversed > closing);
	CHECK(reversed < expanded);
	for (int i = 0; i < 12; ++i) frame();
	CHECK(frame() == expanded);
	float previous = click();
	for (int i = 0; i < 12; ++i) {
		const float next = frame();
		CHECK(next <= previous);
		previous = next;
	}
	const float collapsed = previous;
	CHECK(expanded - collapsed > 100.0f);
	CHECK(frame(true) == expanded);
	CHECK(frame() == collapsed);
	const float opening = click();
	CHECK(opening > collapsed);
	CHECK(opening < expanded);
	ImGui::DestroyContext(context);
}

TEST_CASE("Foldout keeps closing tree IDs stable and siblings independent") {
	ImGuiContext* context = ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	io.DisplaySize = ImVec2(800, 600);
	io.DeltaTime = 1.0f / 60.0f;
	ImGuiID childId = 0;
	float previous = 0;
	for (int frame = 0; frame < 14; ++frame) {
		ImGui::NewFrame();
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("Inspector");
		ImGui::PushID(1);
		ImGui::SetNextItemOpen(frame == 0);
		const auto header = EditorUI::DrawFoldoutHeader("Component", ImGuiTreeNodeFlags_Framed);
		const float top = ImGui::GetCursorPosY();
		if (header.BeginBody()) {
			if (frame == 0) childId = ImGui::GetID("Value");
			CHECK(ImGui::GetID("Value") == childId);
			// A clipped table can stop submitting its rows before the animation finishes.
			if (frame == 0) ImGui::Dummy(ImVec2(120, 200));
			EditorUI::EndFoldout();
		}
		const float height = ImGui::GetCursorPosY() - top;
		if (frame > 0) CHECK(height <= previous);
		if (frame == 5) CHECK(height > 60);
		if (frame == 13) CHECK(height == 0);
		previous = height;
		ImGui::PopID();
		ImGui::PushID(2);
		const auto sibling = EditorUI::DrawFoldoutHeader("Component", ImGuiTreeNodeFlags_DefaultOpen);
		CHECK(sibling.Fraction == 1.0f);
		if (sibling.BeginBody()) EditorUI::EndFoldout();
		ImGui::PopID();
		CHECK(ImGui::GetCurrentWindow()->DC.TreeDepth == 0);
		ImGui::End();
		ImGui::Render();
	}
	ImGui::DestroyContext(context);
}

#include <doctest/doctest.h>
#include "Gui/ReorderUI.hpp"
#include <string>

TEST_CASE("Reorder handles use the system pointer until dragging and release the move cursor on mouse up") {
	ImGuiContext* context = ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	io.DisplaySize = ImVec2(640, 480);

	for (const char* type : { "LIST_ITEM_REORDER", "COMPONENT_REF", "SCENE_LIST_ITEM" }) {
		CAPTURE(type);
		auto frame = [&](bool drawHandle = true) {
			ImGui::NewFrame();
			ImGui::SetNextWindowPos(ImVec2(0, 0));
			ImGui::SetNextWindowSize(io.DisplaySize);
			ImGui::Begin("Reorder", nullptr, ImGuiWindowFlags_NoTitleBar);
			if (drawHandle) {
				Funke::ReorderUI::DragHandle("##grip", ImVec2(32, 32));
				if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
					const int index = 1;
					ImGui::SetDragDropPayload(type, &index, sizeof(index));
					ImGui::EndDragDropSource();
				}
			}
			ImGui::End();
			Funke::ReorderUI::ApplyDragCursor();
			const auto cursor = ImGui::GetMouseCursor();
			ImGui::Render();
			return cursor;
		};
		io.AddMousePosEvent(20, 20);
		frame();
		CHECK(frame() == ImGuiMouseCursor_Hand);
		io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
		CHECK(frame() == ImGuiMouseCursor_Hand);
		io.AddMousePosEvent(150, 100);
		CHECK(frame() == ImGuiMouseCursor_ResizeAll);
		CHECK(frame(false) == ImGuiMouseCursor_ResizeAll);
		io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
		CHECK(frame() == ImGuiMouseCursor_Arrow);
		CHECK((io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) == 0);
	}
	ImGui::DestroyContext(context);
}

TEST_CASE("Reorder insertion gaps preserve the previewed position in both directions") {
	const auto move = [](int source, int slot) {
		std::string order = "ABCDE";
		const int destination = Funke::ReorderUI::DestinationIndex(source, slot, static_cast<int>(order.size()));
		if (destination >= 0) {
			const char item = order[source];
			order.erase(source, 1);
			order.insert(order.begin() + destination, item);
		}
		return order;
	};
	CHECK(move(1, 0) == "BACDE");  // before first
	CHECK(move(1, 3) == "ACBDE");  // below C when moving down
	CHECK(move(3, 1) == "ADBCE");  // above B when moving up
	CHECK(move(1, 5) == "ACDEB");  // after last / empty tail
	CHECK(move(1, 1) == "ABCDE");  // own leading gap
	CHECK(move(1, 2) == "ABCDE");  // own trailing gap
}

TEST_CASE("Reorder insertion rejects stale indices and handles single rows") {
	using Funke::ReorderUI::DestinationIndex;
	CHECK(DestinationIndex(-1, 0, 3) == -1);
	CHECK(DestinationIndex(3, 0, 3) == -1);
	CHECK(DestinationIndex(0, -1, 3) == -1);
	CHECK(DestinationIndex(0, 4, 3) == -1);
	CHECK(DestinationIndex(0, 0, 0) == -1);
	CHECK(DestinationIndex(0, 0, 1) == 0);
	CHECK(DestinationIndex(0, 1, 1) == 0);
}

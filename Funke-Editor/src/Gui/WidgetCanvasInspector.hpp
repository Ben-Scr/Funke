#pragma once
#include "Gui/EditorUI.hpp"
#include "Gui/Foldout.hpp"
#include "Serialization/Json.hpp"
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Funke::WidgetCanvasInspector {
	using Json::Value;
	inline constexpr const char* k_Kinds[] = { "Stack", "Row", "Column", "Scroll", "Box", "Text",
		"Image", "Button", "Toggle", "Slider", "Progress", "Spacer", "Rich text", "Text field" };

	inline uint64_t Number(const Value& row, const char* name) {
		const auto* field = row.FindMember(name);
		return field ? field->AsUInt64Or(0) : 0;
	}
	inline std::string Title(const Value& row) {
		const auto type = Number(row, "kind");
		const std::string name = type < std::size(k_Kinds) ? k_Kinds[type] : "Widget";
		return name + "  #" + std::to_string(Number(row, "id"));
	}
	inline bool EditLabel(const char* label, std::string& text, bool multiline, ImVec2 size = {}) {
		auto resize = [](ImGuiInputTextCallbackData* data) {
			auto& value = *static_cast<std::string*>(data->UserData);
			value.resize(data->BufTextLen);
			data->Buf = value.data();
			return 0;
		};
		constexpr auto flags = ImGuiInputTextFlags_CallbackResize;
		return multiline ? ImGui::InputTextMultiline(label, text.data(), text.capacity() + 1, size, flags, resize, &text)
			: ImGui::InputText(label, text.data(), text.capacity() + 1, flags, resize, &text);
	}
	inline bool Draw(Value& data, uint64_t& keyId, bool& edit, bool playing) {
		auto* list = data.FindMember("widgets");
		if (!list || !list->IsArray()) return false;
		auto& rows = list->GetArray();
		auto* storage = ImGui::GetStateStorage();
		int selected = 0;
		for (int i = 0; i < int(rows.size()); ++i)
			if (Number(rows[i], "id") == keyId) selected = i;
		bool changed = false;
		auto drag = [&](Value& row, const char* field, const char* label, float min, float max, float step) {
			auto* v = row.FindMember(field);
			if (!v) return;
			float value = float(v->AsDoubleOr(0));
			if (ImGui::DragFloat(label, &value, step, min, max, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
				if (value < 0) value = -1;
				*v = Value(double(value));
				changed = true;
			}
		};
		if (EditorUI::BeginFoldout("World canvas dimensions")) {
			drag(data, "width", "Width", 1, 100000, 1);
			drag(data, "height", "Height", 1, 100000, 1);
			EditorUI::EndFoldout();
		}
		if (!playing && EditorUI::ToggleButton("Edit in Game View", edit)) edit = !edit;
		if (edit && !playing) ImGui::TextWrapped("Drag to move. Drag the corner to resize. Double-click to edit text.");
		std::unordered_map<uint64_t, int> depth;
		uint64_t next = 1;
		if (ImGui::BeginListBox("##Widgets", ImVec2(-1, ImGui::GetTextLineHeightWithSpacing() * 7))) {
			for (int i = 0; i < int(rows.size()); ++i) {
				auto& row = rows[i];
				const auto parent = Number(row, "parent"), id = Number(row, "id");
				const int level = depth[id] = parent ? depth[parent] + 1 : 0;
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::min(level, 12) * ImGui::GetFontSize() * .75f);
				if (ImGui::Selectable(Title(row).c_str(), i == selected)) selected = i;
			}
			ImGui::EndListBox();
		}
		for (auto& row : rows) next = std::max(next, Number(row, "id") + 1);
		keyId = rows.empty() ? 0 : Number(rows[selected], "id");
		const auto childKey = ImGui::GetID("##as-child");
		if (EditorUI::Button("Add root")) { storage->SetBool(childKey, false); ImGui::OpenPopup("Add widget"); }
		if (!rows.empty()) {
			ImGui::SameLine();
			if (EditorUI::Button("Add child")) { storage->SetBool(childKey, true); ImGui::OpenPopup("Add widget"); }
		}
		if (ImGui::BeginPopup("Add widget")) {
			for (int i = 0; i < int(std::size(k_Kinds)); ++i) {
				if (!ImGui::MenuItem(k_Kinds[i])) continue;
				Value row = Value::MakeObject();
				row.AddMember("id", Value(next));
				row.AddMember("kind", Value(i));
				const bool child = !rows.empty() && storage->GetBool(childKey);
				row.AddMember("parent", Value(child ? Number(rows[selected], "id") : uint64_t(0)));
				if (i >= 4) {
					row.AddMember("Height", Value(44));
					if (!child) row.AddMember("Width", Value(220));
					if (i == 5 || i == 7 || i >= 12) row.AddMember("text", Value(k_Kinds[i]));
					if (i == 4) row.AddMember("background", Value(uint64_t(0x263244ff)));
				}
				keyId = next;
				rows.push_back(std::move(row));
				ImGui::EndPopup();
				return true;
			}
			ImGui::EndPopup();
		}
		if (rows.empty()) return changed;
		auto& row = rows[selected];
		const auto id = Number(row, "id"), parent = Number(row, "parent");
		std::string parentLabel = parent ? "#" + std::to_string(parent) : "Root";
		if (ImGui::BeginCombo("Parent", parentLabel.c_str())) {
			for (int i = -1; i < selected; ++i) {
				const uint64_t target = i < 0 ? 0 : Number(rows[i], "id");
				if (ImGui::Selectable(i < 0 ? "Root" : Title(rows[i]).c_str(), parent == target)) {
					row.AddMember("parent", Value(target));
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		const int kind = int(Number(row, "kind"));
		if (auto* field = row.FindMember("text")) {
			auto text = field->AsStringOr();
			const bool multiline = kind == 13 && (Number(row, "options") & 32);
			if (EditLabel("Label", text, multiline, { -1, ImGui::GetTextLineHeight() * 5 })) {
				*field = Value(text.c_str());
				changed = true;
			}
		}
		drag(row, "Width", "Width", -1, 100000, 1);
		drag(row, "Height", "Height", -1, 100000, 1);
		EditorUI::Tooltip("Use 0 to fill or -1 to fit content.");
		drag(row, "X", "Offset X", -100000, 100000, 1);
		drag(row, "Y", "Offset Y", -100000, 100000, 1);
		drag(row, "AlignX", "Align X", 0, 1, .01f);
		drag(row, "AlignY", "Align Y", 0, 1, .01f);
		drag(row, "Weight", "Weight", .01f, 10000, .1f);
		drag(row, "Padding", "Padding", 0, 10000, 1);
		drag(row, "Gap", "Gap", 0, 10000, 1);
		drag(row, "FontSize", "Font size", 0, 4096, .5f);
		if (kind >= 8 && kind <= 10) {
			drag(row, "Value", "Value", 0, 1, .01f);
			drag(row, "Duration", "Duration", 0, 3600, .01f);
		}
		for (auto key : { "background", "foreground", "accent" }) {
			const auto rgba = Number(row, key);
			float color[4];
			for (int i = 0; i < 4; ++i) color[i] = ((rgba >> (24 - 8 * i)) & 255) / 255.f;
			if (ImGui::ColorEdit4(key, color, ImGuiColorEditFlags_AlphaBar)) {
				uint64_t packed = 0;
				for (float v : color) packed = (packed << 8) | uint32_t(std::clamp(v, 0.f, 1.f) * 255 + .5f);
				row.AddMember(key, Value(packed));
				changed = true;
			}
		}
		for (auto key : { "texture", "material" }) {
			if (kind != 6 && key[0] == 't') continue;
			auto asset = Number(row, key);
			if (ImGui::InputScalar(key, ImGuiDataType_U64, &asset)) {
				row.AddMember(key, Value(asset));
				changed = true;
			}
		}
		unsigned flags = unsigned(Number(row, "options"));
		const char* labels[] = { "Disabled", "Safe area", "Block pointer", "Hidden", "Read only", "Multiline" };
		for (unsigned i = 0; i < std::size(labels); ++i) {
			if (i >= 4 && kind != 13) continue;
			if (ImGui::CheckboxFlags(labels[i], &flags, 1u << i)) {
				row.AddMember("options", Value(uint64_t(flags)));
				changed = true;
			}
		}
		for (int delta : { -1, 1 }) {
			int dest = selected + delta;
			const bool canMove = dest >= 0 && dest < int(rows.size()) &&
				(delta < 0 ? parent != Number(rows[dest], "id") : id != Number(rows[dest], "parent"));
			ImGui::BeginDisabled(!canMove);
			const bool move = EditorUI::Button(delta < 0 ? "Earlier" : "Later");
			ImGui::EndDisabled();
			if (move && canMove) {
				std::swap(row, rows[dest]);
				keyId = id;
				return true;
			}
			ImGui::SameLine();
		}
		if (EditorUI::Button("Remove subtree")) {
			std::unordered_set<uint64_t> removed{ id };
			for (const auto& item : rows)
				if (removed.contains(Number(item, "parent"))) removed.insert(Number(item, "id"));
			std::erase_if(rows, [&](const auto& item) { return removed.contains(Number(item, "id")); });
			return true;
		}
		return changed;
	}
}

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
		"Image", "Button", "Toggle", "Slider", "Progress", "Spacer", "Rich text", "Text field", "Wrap", "Grid", "Dropdown",
		"Checkbox", "Radio", "Segmented", "Tabs", "Spinner", "Link", "Split", "Line", "Path" };
	// Dropdown, Segmented and Tabs keep their choices one per line in the label.
	inline bool HasChoices(int kind) { return kind == 16 || kind == 19 || kind == 20; }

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
		auto editColor = [&](Value& row, const char* key) {
			const auto rgba = Number(row, key);
			float color[4];
			for (int i = 0; i < 4; ++i) color[i] = ((rgba >> (24 - 8 * i)) & 255) / 255.f;
			if (ImGui::ColorEdit4(key, color, ImGuiColorEditFlags_AlphaBar)) {
				uint64_t packed = 0;
				for (float v : color) packed = (packed << 8) | uint32_t(std::clamp(v, 0.f, 1.f) * 255 + .5f);
				row.AddMember(key, Value(packed));
				changed = true;
			}
		};
		if (auto* theme = data.FindMember("theme"); theme && EditorUI::BeginFoldout("Canvas theme")) {
			ImGui::PushID("theme");
			for (auto key : { "surface", "foreground", "accent", "hover", "pressed", "focus", "border", "scrim", "link", "scrollbar", "scrollbarHover" })
				editColor(*theme, key);
			drag(*theme, "fontSize", "Font size", 1, 4096, .5f);
			drag(*theme, "radius", "Corner radius", 0, 10000, .5f);
			drag(*theme, "borderWidth", "Border width", 0, 10000, .25f);
			drag(*theme, "transition", "Transition (s)", 0, 10, .01f);
			EditorUI::Tooltip("Enter, exit and move time of Animated widgets. 0 also turns off hover fades.");
			drag(*theme, "scrollbarWidth", "Scrollbar width", 0, 64, .25f);
			ImGui::PopID();
			EditorUI::EndFoldout();
		}
		if (auto* scaling = data.FindMember("scaling"); scaling && EditorUI::BeginFoldout("Screen scaling")) {
			ImGui::PushID("scaling");
			static constexpr const char* k_Modes[] = { "Project", "Display", "Fixed" };
			const auto* mode = scaling->FindMember("mode");
			const std::string current = mode ? mode->AsStringOr("Project") : "Project";
			if (ImGui::BeginCombo("Mode", current.c_str())) {
				for (auto name : k_Modes) {
					if (ImGui::Selectable(name, current == name) && current != name) {
						scaling->AddMember("mode", Value(name));
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			EditorUI::Tooltip("Project: the project's UI reference resolution (Project Settings). "
				"Display: the monitor's content scale. Fixed: the factor alone; 1 is window pixels.");
			if (auto* factor = scaling->FindMember("factor")) {
				float value = float(factor->AsDoubleOr(1));
				if (ImGui::DragFloat("Factor", &value, .01f, .05f, 100.f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
					*factor = Value(double(value));
					changed = true;
				}
			}
			ImGui::PopID();
			EditorUI::EndFoldout();
		}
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
				if (i == 14 || i == 15) {
					row.AddMember("Height", Value(-1));
					row.AddMember("Gap", Value(8));
					if (i == 15) row.AddMember("columns", Value(3));
				} else if (HasChoices(i)) {
					row.AddMember("Height", Value(40));
					if (!child && i != 16) row.AddMember("Width", Value(300));
					row.AddMember("text", Value("Low\nMedium\nHigh"));
				} else if (i == 24) {
					// A star on a 24-unit frame, scaled into the box.
					row.AddMember("Width", Value(48));
					row.AddMember("Height", Value(48));
					row.AddMember("fit", Value(uint64_t(1)));
					row.AddMember("background", Value(uint64_t(0xffce65ff)));
					row.AddMember("text", Value("M0 0M24 24M12 2L15 9H22L16.5 13.5L18.5 21L12 16.5L5.5 21L7.5 13.5L2 9H9Z"));
				} else if (i == 21) {
					row.AddMember("Width", Value(40));
					row.AddMember("Height", Value(40));
				} else if (i >= 4) {
					row.AddMember("Height", Value(44));
					if (!child) row.AddMember("Width", Value(220));
					// Splits and lines draw no label.
					if (i == 5 || i == 7 || (i >= 12 && i < 23)) row.AddMember("text", Value(k_Kinds[i]));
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
			const bool multiline = HasChoices(kind) || (kind == 13 && (Number(row, "options") & 32));
			if (EditLabel(HasChoices(kind) ? "Options (one per line)" : kind == 24 ? "Path data (SVG)" : "Label", text, multiline || kind == 24, { -1, ImGui::GetTextLineHeight() * 5 })) {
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
		drag(row, "Radius", "Corner radius", -1, 10000, .5f);
		drag(row, "BorderWidth", "Border width", -1, 10000, .25f);
		EditorUI::Tooltip("0 uses the canvas theme on controls; -1 turns it off.");
		editColor(row, "borderColor");
		auto choose = [&](const char* key, const char* label, std::initializer_list<const char*> names) {
			int value = int(Number(row, key));
			if (!ImGui::BeginCombo(label, value < int(names.size()) ? names.begin()[value] : "?")) return;
			for (int i = 0; i < int(names.size()); ++i) {
				if (ImGui::Selectable(names.begin()[i], i == value) && i != value) {
					row.AddMember(key, Value(uint64_t(i)));
					changed = true;
				}
			}
			ImGui::EndCombo();
		};
		auto number = [&](const char* key, const char* label) {
			auto value = Number(row, key);
			if (ImGui::InputScalar(label, ImGuiDataType_U64, &value)) { row.AddMember(key, Value(value)); changed = true; }
		};
		if (EditorUI::BeginFoldout("Fill and shadow")) {
			editColor(row, "backgroundEnd");
			EditorUI::Tooltip("Nonzero turns the background into a gradient from background to this color.");
			drag(row, "GradientAngle", "Gradient angle", -360, 360, 1);
			editColor(row, "shadowColor");
			drag(row, "ShadowBlur", "Shadow blur", 0, 1000, .5f);
			drag(row, "ShadowX", "Shadow X", -1000, 1000, .5f);
			drag(row, "ShadowY", "Shadow Y", -1000, 1000, .5f);
			unsigned shape = unsigned(Number(row, "style"));
			if (kind != 5 && kind != 12 && (ImGui::CheckboxFlags("Radial gradient", &shape, 4u) | (kind == 24 && ImGui::CheckboxFlags("Even-odd fill", &shape, 8u)))) {
				row.AddMember("style", Value(uint64_t(shape)));
				changed = true;
			}
			drag(row, "BackdropBlur", "Glass blur", 0, 1000, .5f);
			EditorUI::Tooltip("Blurs what is behind the widget's rounded box; Background tints the glass.");
			drag(row, "Refraction", "Glass refraction", 0, 1000, .5f);
			EditorUI::Tooltip("Bends what is behind near the edges like a lens, in canvas units.");
			EditorUI::EndFoldout();
		}
		if (EditorUI::BeginFoldout("Text")) {
			number("font", "Font asset");
			choose("align", "Align", { "Auto", "Left", "Center", "Right" });
			choose("overflow", "Overflow", { "Clip", "Ellipsis", "Wrap" });
			unsigned style = unsigned(Number(row, "style"));
			if (ImGui::CheckboxFlags("Bold", &style, 1u) | ImGui::CheckboxFlags("Italic", &style, 2u)) {
				row.AddMember("style", Value(uint64_t(style)));
				changed = true;
			}
			if (kind == 13) {
				if (auto* field = row.FindMember("hint")) {
					auto hint = field->AsStringOr();
					if (EditLabel("Placeholder", hint, false)) { *field = Value(hint.c_str()); changed = true; }
				}
				choose("input", "Keyboard", { "Text", "Number", "Decimal", "Email", "URL", "Phone" });
				number("maxLength", "Max length");
				editColor(row, "caretColor");
				EditorUI::Tooltip("Zero uses the text color.");
				drag(row, "CaretBlink", "Caret blink (s)", -1, 10, .05f);
				EditorUI::Tooltip("Seconds per blink cycle. 0 is one second; negative keeps the caret steady.");
			}
			EditorUI::EndFoldout();
		}
		if ((kind == 6 || kind == 24) && EditorUI::BeginFoldout(kind == 24 ? "Shape" : "Image")) {
			if (kind == 6) drag(row, "Slice", "9-slice border (px)", 0, 10000, 1);
			choose("fit", "Fit", { "Stretch", "Contain", "Cover" });
			EditorUI::EndFoldout();
		}
		if (EditorUI::BeginFoldout("Size limits and order")) {
			drag(row, "WidthPercent", "Width %", 0, 1000, .5f);
			drag(row, "HeightPercent", "Height %", 0, 1000, .5f);
			drag(row, "MinWidth", "Min width", 0, 100000, 1);
			drag(row, "MaxWidth", "Max width", 0, 100000, 1);
			drag(row, "MinHeight", "Min height", 0, 100000, 1);
			drag(row, "MaxHeight", "Max height", 0, 100000, 1);
			drag(row, "Aspect", "Aspect (w/h)", 0, 100, .01f);
			if (auto* z = row.FindMember("zIndex")) {
				int value = int(z->AsDoubleOr(0));
				if (ImGui::DragInt("Z index", &value)) { *z = Value(double(value)); changed = true; }
			}
			EditorUI::EndFoldout();
		}
		if (auto* field = row.FindMember("accessibleName")) {
			auto name = field->AsStringOr();
			if (EditLabel("Accessible name", name, false)) { *field = Value(name.c_str()); changed = true; }
		}
		if (kind == 15) {
			int columns = int(Number(row, "columns"));
			if (ImGui::DragInt("Columns", &columns, 1, 1, 1024, "%d", ImGuiSliderFlags_AlwaysClamp)) {
				row.AddMember("columns", Value(columns));
				changed = true;
			}
			drag(row, "RowHeight", "Row height", 0, 100000, 1);
		}
		if (HasChoices(kind)) {
			const auto* choices = row.FindMember("text");
			const auto text = choices ? choices->AsStringOr() : std::string{};
			const int last = int(std::count(text.begin(), text.end(), '\n'));
			const auto* selectedValue = row.FindMember("Value");
			int index = selectedValue ? int(std::clamp(selectedValue->AsDoubleOr(0), 0.0, double(last))) : 0;
			if (ImGui::InputInt("Selected index", &index)) {
				row.AddMember("Value", Value(std::clamp(index, 0, last)));
				changed = true;
			}
		}
		if ((kind >= 8 && kind <= 10) || kind == 17 || kind == 18) {
			drag(row, "Value", "Value", 0, 1, .01f);
			drag(row, "Duration", "Duration", 0, 3600, .01f);
		}
		for (auto key : { "background", "foreground", "accent" }) editColor(row, key);
		for (auto key : { "texture", "material" }) {
			if (kind != 6 && key[0] == 't') continue;
			auto asset = Number(row, key);
			if (ImGui::InputScalar(key, ImGuiDataType_U64, &asset)) {
				row.AddMember(key, Value(asset));
				changed = true;
			}
		}
		unsigned flags = unsigned(Number(row, "options"));
		const char* labels[] = { "Disabled", "Safe area", "Block pointer", "Hidden", "Read only", "Multiline", "Horizontal",
			"Draggable", "Drop target", "Exclude from semantics", "Animated (enter, exit, move)", "Password",
			"Pointer events", "Clip children to corners", "Selected", "Modal (dims, takes input)", "Popover (closes on outside tap)",
			"Right to left" };
		for (unsigned i = 0; i < std::size(labels); ++i) {
			if (i == 4 && kind != 8 && kind != 9 && kind != 13 && kind != 16) continue;
			if (i == 5 && kind != 13) continue;
			if (i == 6 && kind != 3 && kind != 23) continue;
			if (i == 11 && kind != 13) continue;
			if (ImGui::CheckboxFlags(labels[i], &flags, 1u << i)) {
				row.AddMember("options", Value(uint64_t(flags)));
				changed = true;
			}
		}
		if (flags & (128 | 256)) {
			uint32_t group = uint32_t(Number(row, "dragGroup"));
			if (ImGui::InputScalar("Drag group", ImGuiDataType_U32, &group)) {
				row.AddMember("dragGroup", Value(uint64_t(group)));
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

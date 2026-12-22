#pragma once
#include "Serialization/Json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_set>

namespace Funke::WidgetCanvasData {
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

	inline constexpr const char* k_Options[] = { "Disabled", "Safe area", "Block pointer", "Hidden", "Read only", "Multiline", "Horizontal",
			"Draggable", "Drop target", "Exclude from semantics", "Animated (enter, exit, move)", "Password",
			"Pointer events", "Clip children to corners", "Selected", "Modal (dims, takes input)", "Popover (closes on outside tap)",
			"Right to left" };
	inline bool HasOption(int kind, unsigned i) {
		if (i == 4) return kind == 8 || kind == 9 || kind == 13 || kind == 16;
		if (i == 5 || i == 11) return kind == 13;
		if (i == 6) return kind == 3 || kind == 23;
		return true;
	}

	inline constexpr int k_Path = 25;

	inline uint64_t NextId(const Value::Array& rows) {
		uint64_t next = 1;
		for (const auto& row : rows) next = std::max(next, Number(row, "id") + 1);
		return next;
	}

	inline Value Create(int i, uint64_t next, uint64_t parent) {
		const bool child = parent != 0;
		Value row = Value::MakeObject();
		row.AddMember("id", Value(next));
		row.AddMember("kind", Value(i));
		row.AddMember("parent", Value(parent));
		if (i == 14 || i == 15) {
			row.AddMember("Height", Value(-1));
			row.AddMember("Gap", Value(8));
			if (i == 15) row.AddMember("columns", Value(3));
		} else if (HasChoices(i)) {
			row.AddMember("Height", Value(40));
			if (!child && i != 16) row.AddMember("Width", Value(300));
			row.AddMember("text", Value("Low\nMedium\nHigh"));
		} else if (i == k_Path) {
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
		return row;
	}

	// Parents precede children in the serialized array, including after a reorder.
	inline bool CanMove(const Value::Array& rows, size_t index, int delta) {
		if (index >= rows.size()) return false;
		if (delta == -1) return index && Number(rows[index], "parent") != Number(rows[index - 1], "id");
		return delta == 1 && index + 1 < rows.size() && Number(rows[index + 1], "parent") != Number(rows[index], "id");
	}

	inline void RemoveSubtree(Value::Array& rows, uint64_t id) {
		std::unordered_set<uint64_t> removed{ id };
		for (const auto& item : rows)
			if (removed.contains(Number(item, "parent"))) removed.insert(Number(item, "id"));
		std::erase_if(rows, [&](const auto& item) { return removed.contains(Number(item, "id")); });
	}

	inline void Transform(Value& row, bool resize, float dx, float dy, float width, float height) {
		auto axis = [&](const char* offset, const char* align, const char* size, float delta, float original) {
			if (!delta) return;
			const auto get = [&](const char* name) {
				const auto* field = row.FindMember(name);
				return field ? field->AsDoubleOr(0) : 0.;
			};
			const double extent = std::clamp(double(original) + delta, 1., 1e7);
			const double shift = resize ? (extent - original) * get(align) : delta;
			row.AddMember(offset, Value(std::clamp(get(offset) + shift, -1e7, 1e7)));
			if (resize) row.AddMember(size, Value(extent));
		};
		axis("X", "AlignX", "Width", dx, width);
		axis("Y", "AlignY", "Height", dy, height);
	}
}

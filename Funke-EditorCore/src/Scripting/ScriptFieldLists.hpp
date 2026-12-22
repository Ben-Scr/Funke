#pragma once

#include "Inspector/PropertyDescriptor.hpp"
#include "Scripting/NativeScriptField.hpp"

namespace Funke::ScriptFieldLists {
	using ListItemSchema = std::vector<PropertyMetadata::ListItemField>;

	inline std::string JoinListString(const std::vector<std::string>& parts) {
		std::string out;
		for (const auto& part : parts) NativeFields::detail::Append(out, part);
		return out;
	}

	inline std::vector<std::string> SplitListString(const std::string& text) {
		return NativeFields::detail::Split(text);
	}

	// schema empty => scalar/reference list (each element is itemType).
	// schema non-empty => inline object list (each element's ListValue holds the
	// sub-field PropertyValues, in schema order; itemType is unused).
	inline std::string EncodeScriptList(const std::vector<PropertyValue>& items, const ListItemSchema& schema) {
		std::vector<std::string> parts;
		parts.reserve(items.size());
		if (schema.empty()) {
			for (const PropertyValue& item : items) parts.push_back(item.ToString());
		}
		else {
			for (const PropertyValue& item : items) {
				std::vector<std::string> fieldStrs;
				fieldStrs.reserve(schema.size());
				for (std::size_t k = 0; k < schema.size(); ++k) {
					if (k < item.ListValue.size()) {
						fieldStrs.push_back(item.ListValue[k].ToString());
					}
					else {
						PropertyValue blank; blank.Type = schema[k].Type;
						fieldStrs.push_back(blank.ToString());
					}
				}
				parts.push_back(JoinListString(fieldStrs));
			}
		}
		return JoinListString(parts);
	}

	inline std::vector<PropertyValue> DecodeScriptList(const std::string& text, PropertyType itemType, const ListItemSchema& schema) {
		std::vector<PropertyValue> items;
		const std::vector<std::string> parts = SplitListString(text);
		items.reserve(parts.size());
		if (schema.empty()) {
			for (const std::string& p : parts) items.push_back(PropertyValue::FromString(itemType, p));
		}
		else {
			for (const std::string& slotStr : parts) {
				const std::vector<std::string> fieldStrs = SplitListString(slotStr);
				PropertyValue element;
				element.Type = PropertyType::List;  // object element: sub-fields live in ListValue
				element.ListValue.reserve(schema.size());
				for (std::size_t k = 0; k < schema.size(); ++k) {
					const std::string fs = (k < fieldStrs.size()) ? fieldStrs[k] : std::string();
					element.ListValue.push_back(PropertyValue::FromString(schema[k].Type, fs));
				}
				items.push_back(std::move(element));
			}
		}
		return items;
	}

	inline PropertyValue MakeListPropertyValue(const std::string& encoded, PropertyType itemType, const ListItemSchema& schema) {
		PropertyValue v;
		v.Type = PropertyType::List;
		v.ListValue = DecodeScriptList(encoded, itemType, schema);
		return v;
	}
}

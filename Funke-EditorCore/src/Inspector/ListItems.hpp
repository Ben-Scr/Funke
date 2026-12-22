#pragma once
#include "Inspector/PropertyDescriptor.hpp"
#include <algorithm>
#include <set>
#include <string>
#include <vector>

// Entries of a list property as values of their own, for inspectors that show each entry as a row.
namespace Funke::ListItems {
	inline bool IsList(PropertyType type) { return type == PropertyType::List || type == PropertyType::StringList; }

	inline size_t Count(const PropertyValue& list) {
		return list.Type == PropertyType::StringList ? list.StringListValue.size() : list.ListValue.size();
	}

	// An entry with every field its type declares: older saves can hold fewer.
	inline void Complete(PropertyValue& item, const PropertyMetadata& meta) {
		if (meta.ListItemFields.empty()) {
			if (item.Type == PropertyType::None) item.Type = meta.ListItemType;
			return;
		}
		item.Type = PropertyType::List;
		while (item.ListValue.size() < meta.ListItemFields.size()) {
			const auto type = meta.ListItemFields[item.ListValue.size()].Type;
			item.ListValue.emplace_back().Type = type;
		}
	}

	// field picks a member of an object entry; -1 is the entry itself.
	inline PropertyValue Get(const PropertyValue& list, const PropertyMetadata& meta, size_t index, int field) {
		PropertyValue value;
		if (list.Type == PropertyType::StringList) {
			value.Type = PropertyType::String;
			if (index < list.StringListValue.size()) value.StringValue = list.StringListValue[index];
			return value;
		}
		if (index < list.ListValue.size()) value = list.ListValue[index];
		Complete(value, meta);
		return field >= 0 && size_t(field) < value.ListValue.size() ? PropertyValue(value.ListValue[size_t(field)]) : value;
	}

	inline bool Put(PropertyValue& list, const PropertyMetadata& meta, size_t index, int field, const PropertyValue& value) {
		if (index >= Count(list)) return false;
		if (list.Type == PropertyType::StringList) { list.StringListValue[index] = value.StringValue; return true; }
		auto& item = list.ListValue[index];
		if (field < 0) { item = value; return true; }
		Complete(item, meta);
		if (size_t(field) >= item.ListValue.size()) return false;
		item.ListValue[size_t(field)] = value;
		return true;
	}

	inline void Add(PropertyValue& list, const PropertyMetadata& meta) {
		if (list.Type == PropertyType::StringList) list.StringListValue.emplace_back();
		else Complete(list.ListValue.emplace_back(), meta);
	}

	// The entry takes the place of `to`; the ones between move up or down.
	inline bool Move(PropertyValue& list, size_t from, size_t to) {
		const auto rotate = [&](auto& items) {
			if (from == to || from >= items.size() || to >= items.size()) return false;
			const auto first = items.begin();
			if (from < to) std::rotate(first + from, first + from + 1, first + to + 1);
			else std::rotate(first + to, first + from, first + from + 1);
			return true;
		};
		return list.Type == PropertyType::StringList ? rotate(list.StringListValue) : rotate(list.ListValue);
	}

	inline bool Duplicate(PropertyValue& list, size_t index) {
		const auto copy = [&](auto& items) {
			if (index >= items.size()) return false;
			auto item = items[index];
			items.insert(items.begin() + index + 1, std::move(item));
			return true;
		};
		return list.Type == PropertyType::StringList ? copy(list.StringListValue) : copy(list.ListValue);
	}

	inline bool Remove(PropertyValue& list, const std::set<size_t>& indices) {
		bool removed = false;
		const auto erase = [&](auto& items) {
			for (auto it = indices.rbegin(); it != indices.rend(); ++it)
				if (*it < items.size()) { items.erase(items.begin() + *it); removed = true; }
		};
		if (list.Type == PropertyType::StringList) erase(list.StringListValue);
		else erase(list.ListValue);
		return removed;
	}

	// Entries can be pasted between lists with the same signature: the same types and reference filters.
	inline std::string Signature(const PropertyDescriptor& list) {
		std::string text;
		const auto add = [&](PropertyType type, const std::string& component, AssetKind kind, const std::shared_ptr<EnumDescriptor>& choices) {
			text += std::to_string(int(type)) + "#" + component + "@" + std::to_string(int(kind));
			if (choices) for (const auto& option : choices->Options) text += "|" + option.Name;
			text += ',';
		};
		const auto& meta = list.Metadata;
		if (list.Type == PropertyType::StringList) add(PropertyType::String, {}, AssetKind::Unknown, {});
		else if (meta.ListItemFields.empty()) add(meta.ListItemType, meta.ComponentTypeName, meta.AssetKindFilter, meta.Enum);
		else for (const auto& f : meta.ListItemFields) add(f.Type, f.ComponentTypeName, f.AssetKindFilter, f.Enum);
		return (meta.ListItemFields.empty() ? "value:" : "object:") + text;
	}

	// The row of one entry or member. The caller supplies Get and Set.
	inline PropertyDescriptor Describe(const PropertyDescriptor& list, size_t index, int field) {
		PropertyDescriptor d;
		const auto& meta = list.Metadata;
		d.Name = list.Name + "[" + std::to_string(index) + "]";
		d.Metadata.SuppressTextureSlices = meta.SuppressTextureSlices;
		if (field >= 0) {
			const auto& f = meta.ListItemFields[size_t(field)];
			d.Name += "." + f.Name;
			d.DisplayName = f.DisplayName.empty() ? f.Name : f.DisplayName;
			d.Type = f.Type;
			d.Metadata.Enum = f.Enum;
			d.Metadata.ComponentTypeName = f.ComponentTypeName;
			d.Metadata.AssetKindFilter = f.AssetKindFilter;
			return d;
		}
		d.DisplayName = std::to_string(index);
		d.Type = list.Type == PropertyType::StringList ? PropertyType::String : meta.ListItemType;
		d.Metadata.Enum = meta.Enum;
		d.Metadata.ComponentTypeName = meta.ComponentTypeName;
		d.Metadata.AssetKindFilter = meta.AssetKindFilter;
		return d;
	}
}

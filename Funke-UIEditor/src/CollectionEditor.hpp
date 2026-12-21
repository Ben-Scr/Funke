#pragma once
#include "Panels.hpp"
#include "SettingsWindow.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Inspector/ScriptCollectionValue.hpp"

namespace Funke::UIEditor {
	// Menu callbacks may outlive the grid row. Hold a snapshot and recheck the binding before writing.
	struct CollectionEditor : std::enable_shared_from_this<CollectionEditor> {
		using Item = UI::Kit::MenuItem;
		using Menu = std::vector<Item>;
		using Type = Funke::PropertyType;
		ShellHost& Host;
		PropertyValue Value;
		PropertyMetadata Meta;
		std::function<bool()> Valid;
		std::function<void(const PropertyValue&)> Commit;
		Json::Value Root;

		CollectionEditor(ShellHost& host, const PropertyValue& value, const PropertyMetadata& meta)
			: Host(host), Value(value), Meta(meta) {}

		void Save() {
			if (!Valid()) return;
			if (!Root.IsNull()) {
				Json::Value checked;
				std::string error;
				Value.StringValue = ScriptCollectionValue::Encode(Root);
				if (!ScriptCollectionValue::Decode(Value.Type, Value.StringValue, Meta.ListItemType, checked, error)) {
					Host.ShowStatus(error, StatusTone::Warning);
					return;
				}
			}
			Commit(Value);
		}

		template<class F> void Action(Menu& menu, std::string label, F change) {
			menu.emplace_back(std::move(label), [self = shared_from_this(), change] {
				if (self->Valid()) { change(); self->Save(); }
			});
		}

		template<class F> void Text(Menu& menu, std::string label, std::string initial, F change) {
			menu.emplace_back(label + "  " + initial, [self = shared_from_this(), label, initial, change] {
				if (self->Valid()) self->Host.AskText(label, "Enter a new value", initial, [self, change](const std::string& value) {
					if (self->Valid()) { change(value); self->Save(); }
				});
			});
		}

		template<class V> void Reorder(Menu& menu, V& list, size_t i, bool duplicate = true) {
			if (i) Action(menu, "Move Up", [&list, i] { std::swap(list[i], list[i - 1]); });
			if (i + 1 < list.size()) Action(menu, "Move Down", [&list, i] { std::swap(list[i], list[i + 1]); });
			if (duplicate) Action(menu, "Duplicate", [&list, i] { auto copy = list[i]; list.insert(list.begin() + i + 1, std::move(copy)); });
			Action(menu, "Remove", [&list, i] { list.erase(list.begin() + i); });
		}

		void Leaf(Menu& menu, std::string label, PropertyValue& value, AssetKind filter, std::shared_ptr<EnumDescriptor> choices) {
			if (choices && (value.Type == Type::Enum || value.Type == Type::FlagEnum)) {
				auto& options = menu.emplace_back(label).Items;
				for (const auto& option : choices->Options) {
					const auto mask = option.Value;
					const bool flag = value.Type == Type::FlagEnum && mask;
					const bool set = flag ? (value.IntValue & mask) == mask : value.IntValue == mask;
					Action(options, option.Name, [&value, mask, flag, set] {
						value.IntValue = flag ? (set ? value.IntValue & ~mask : value.IntValue | mask) : mask;
					});
					options.back().Checkable = true;
					options.back().Checked = set;
				}
				return;
			}
			switch (value.Type) {
			case Type::TextureRef: filter = AssetKind::Texture; break;
			case Type::PrefabRef: filter = AssetKind::Prefab; break;
			case Type::AudioRef: filter = AssetKind::Audio; break;
			case Type::FontRef: filter = AssetKind::Font; break;
			case Type::SceneRef: filter = AssetKind::Scene; break;
			case Type::AssetRef: break;
			default:
				Text(menu, label, value.ToString(), [&value](const std::string& input) {
					value = PropertyValue::FromString(value.Type, input);
				});
				return;
			}
			menu.emplace_back(label + "...", [self = shared_from_this(), &value, filter] {
				SettingsWindows::AssetRequest picker{ filter, value.UIntValue, self->Valid };
				picker.Choose = [self, &value](uint64_t id) { value.UIntValue = id; value.StringValue.clear(); self->Save(); };
				if (value.Type == Type::TextureRef && !self->Meta.SuppressTextureSlices) {
					picker.CurrentSlice = value.StringValue;
					picker.ChooseSlice = [self, &value](uint64_t id, const std::string& slice) {
						value.UIntValue = id;
						value.StringValue = slice;
						self->Save();
					};
				}
				SettingsWindows::OpenAssetPicker(std::move(picker));
			});
		}

		void Structured(Menu& menu) {
			std::string error;
			if (!ScriptCollectionValue::Decode(Value.Type, Value.StringValue, Meta.ListItemType, Root, error)) {
				Host.ShowStatus(error, StatusTone::Warning);
				return;
			}
			auto& items = *Root.FindMember("items");
			auto nullable = [this](Menu& menu, Json::Value& list) {
				Action(menu, list.IsNull() ? "Create List" : "Set Null", [&list] {
					list = list.IsNull() ? Json::Value::MakeArray() : Json::Value{};
				});
			};
			auto scalar = [this](Menu& menu, Json::Value& item) {
				Text(menu, "Value", item.AsStringOr(), [&item](const std::string& text) { item = text; });
				if (Meta.ListItemType == Type::String && !item.IsNull())
					Action(menu, "Set Value Null", [&item] { item = Json::Value{}; });
			};
			if (items.IsNull()) { nullable(menu, items); return; }
			PropertyValue empty;
			empty.Type = Meta.ListItemType;
			const bool dictionary = Value.Type == Type::Dictionary;
			Action(menu, dictionary ? "Add Entry" : "Add List", [&items, dictionary, empty] {
				auto row = Json::Value::MakeArray();
				if (dictionary) {
					std::string key = "Key";
					for (int n = 1; std::any_of(items.GetArray().begin(), items.GetArray().end(),
						[&](const auto& entry) { return entry.GetArray()[0].AsStringOr() == key; }); ++n) key = "Key " + std::to_string(n);
					row.Append(key);
					row.Append(empty.ToString());
				}
				items.Append(std::move(row));
			});
			auto& rows = items.GetArray();
			for (size_t i = 0; i < rows.size(); ++i) {
				auto& row = rows[i];
				auto& sub = menu.emplace_back(dictionary ? row.GetArray()[0].AsStringOr() + " = " + row.GetArray()[1].AsStringOr()
					: "List " + std::to_string(i) + (row.IsNull() ? " (null)" : "")).Items;
				if (dictionary) {
					Text(sub, "Key", row.GetArray()[0].AsStringOr(), [&row](const std::string& key) { row.GetArray()[0] = key; });
					scalar(sub, row.GetArray()[1]);
					Action(sub, "Remove", [&rows, i] { rows.erase(rows.begin() + i); });
				} else {
					if (!row.IsNull()) {
						Action(sub, "Add Item", [&row, empty] { row.Append(empty.ToString()); });
						auto& inner = row.GetArray();
						for (size_t j = 0; j < inner.size(); ++j) {
							auto& leaf = sub.emplace_back(std::to_string(j) + "  " + inner[j].AsStringOr()).Items;
							scalar(leaf, inner[j]);
							Reorder(leaf, inner, j);
						}
					}
					nullable(sub, row);
					Reorder(sub, rows, i);
				}
			}
			nullable(menu, items);
		}

		// Native flyouts have a fixed row height. Keep every item within reach on long lists and 64-bit masks.
		static void GroupLongMenus(Menu& menu) {
			for (auto& item : menu) if (!item.Items.empty()) GroupLongMenus(item.Items);
			constexpr size_t page = 15;
			while (menu.size() > page) {
				Menu groups;
				for (size_t first = 0; first < menu.size(); first += page) {
					auto end = std::min(first + page, menu.size());
					auto& group = groups.emplace_back(menu[first].Text.substr(0, 22) + " ... " + menu[end - 1].Text.substr(0, 22));
					for (size_t i = first; i < end; ++i) group.Items.push_back(std::move(menu[i]));
				}
				menu = std::move(groups);
			}
		}

		void Open(float x, float y) {
			Menu menu;
			if (Value.Type == Type::Dictionary || Value.Type == Type::NestedList) Structured(menu);
			else if (Value.Type == Type::StringList) {
				auto& list = Value.StringListValue;
				Text(menu, "Add Item", "", [&list](const std::string& value) { list.push_back(value); });
				for (size_t i = 0; i < list.size(); ++i) {
					auto& sub = menu.emplace_back(std::to_string(i) + "  " + list[i]).Items;
					Text(sub, "Value", list[i], [&list, i](const std::string& value) { list[i] = value; });
					Reorder(sub, list, i);
				}
			} else {
				auto& list = Value.ListValue;
				auto init = [this](PropertyValue& item) {
					if (Meta.ListItemFields.empty()) { item.Type = Meta.ListItemType; return; }
					item.Type = Type::List;
					while (item.ListValue.size() < Meta.ListItemFields.size()) {
						const auto type = Meta.ListItemFields[item.ListValue.size()].Type;
						item.ListValue.emplace_back().Type = type;
					}
				};
				Action(menu, "Add Item", [&list, init] { init(list.emplace_back()); });
				for (size_t i = 0; i < list.size(); ++i) {
					auto& item = list[i];
					init(item);
					auto& sub = menu.emplace_back(std::to_string(i) + "  " + item.ToString()).Items;
					if (Meta.ListItemFields.empty()) Leaf(sub, "Value", item, Meta.AssetKindFilter, Meta.Enum);
					for (size_t j = 0; j < Meta.ListItemFields.size(); ++j) {
						const auto& field = Meta.ListItemFields[j];
						Leaf(sub, field.DisplayName.empty() ? field.Name : field.DisplayName, item.ListValue[j], field.AssetKindFilter, field.Enum);
					}
					Reorder(sub, list, i);
				}
			}
			GroupLongMenus(menu);
			if (!menu.empty()) Host.OpenContextMenu(std::move(menu), x, y);
		}
	};
}

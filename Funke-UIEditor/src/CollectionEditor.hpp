#pragma once
#include "Panels.hpp"
#include "SettingsWindow.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Inspector/ScriptCollectionValue.hpp"
#include "Serialization/Path.hpp"
#include <deque>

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
		// Opens the scene's entity picker; unset where scene references cannot be stored (assets).
		std::function<void(const std::string& component, uint64_t current, std::function<void(uint64_t)> choose)> PickEntity;
		std::function<std::string(uint64_t)> EntityLabel;
		Json::Value Root;
		// Typed copies of the text values in Root while their menus are open.
		std::deque<PropertyValue> Typed;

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

		std::string Describe(const PropertyValue& value, const std::shared_ptr<EnumDescriptor>& choices) const {
			switch (value.Type) {
			case Type::Enum: case Type::FlagEnum: {
				if (!choices) break;
				std::string names;
				for (const auto& option : choices->Options) {
					if (value.Type == Type::Enum ? value.IntValue != option.Value : !option.Value || (value.IntValue & option.Value) != option.Value) continue;
					names += (names.empty() ? "" : ", ") + option.Name;
				}
				return names.empty() ? value.ToString() : names;
			}
			case Type::EntityRef: case Type::ComponentRef:
				if (value.UIntValue && value.StringValue != "prefab") {
					const auto name = EntityLabel ? EntityLabel(value.UIntValue) : std::string();
					return name.empty() ? "Missing" : name;
				}
				[[fallthrough]];
			case Type::TextureRef: case Type::PrefabRef: case Type::AudioRef: case Type::FontRef: case Type::SceneRef: case Type::AssetRef: {
				if (!value.UIntValue) return "None";
				const auto path = AssetRegistry::ResolvePath(value.UIntValue);
				return path.empty() ? "Missing" : Path::ToUtf8(Path::FromUtf8(path).filename());
			}
			case Type::List: {
				std::string text;
				for (size_t i = 0; i < std::min(size_t(3), value.ListValue.size()); ++i)
					text += (i ? ", " : "") + Describe(value.ListValue[i], i < Meta.ListItemFields.size() ? Meta.ListItemFields[i].Enum : choices);
				return text;
			}
			default: break;
			}
			return value.ToString();
		}

		// store runs before every save, for values kept in another form (the text entries of Root).
		void Leaf(Menu& menu, std::string label, PropertyValue& value, AssetKind filter, std::shared_ptr<EnumDescriptor> choices,
			const std::string& component, std::function<void()> store = [] {}) {
			if (choices && (value.Type == Type::Enum || value.Type == Type::FlagEnum)) {
				auto& options = menu.emplace_back(label).Items;
				for (const auto& option : choices->Options) {
					const auto mask = option.Value;
					const bool flag = value.Type == Type::FlagEnum && mask;
					const bool set = flag ? (value.IntValue & mask) == mask : value.IntValue == mask;
					Action(options, option.Name, [&value, mask, flag, set, store] {
						value.IntValue = flag ? (set ? value.IntValue & ~mask : value.IntValue | mask) : mask;
						store();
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
			case Type::EntityRef: case Type::ComponentRef: {
				const bool entity = value.Type == Type::EntityRef;
				if (PickEntity) menu.emplace_back(label + (entity ? " (Entity)..." : "..."), [self = shared_from_this(), &value, component, store, entity] {
					if (!self->Valid()) return;
					self->PickEntity(component, value.StringValue == "prefab" ? 0 : value.UIntValue, [self, &value, component, store, entity](uint64_t id) {
						if (!self->Valid()) return;
						value.UIntValue = id;
						value.StringValue = entity || !id ? std::string() : component;
						store();
						self->Save();
					});
				});
				if (!entity) return;
				filter = AssetKind::Prefab;
				label += " (Prefab)";
				break;
			}
			default:
				Text(menu, label, value.ToString(), [&value, store](const std::string& input) {
					value = PropertyValue::FromString(value.Type, input);
					store();
				});
				return;
			}
			menu.emplace_back(label + "...", [self = shared_from_this(), &value, filter, store] {
				SettingsWindows::AssetRequest picker{ filter, value.UIntValue, self->Valid };
				picker.Choose = [self, &value, store](uint64_t id) {
					value.UIntValue = id;
					value.StringValue = value.Type == Type::EntityRef && id ? "prefab" : "";
					store();
					self->Save();
				};
				if (value.Type == Type::TextureRef && !self->Meta.SuppressTextureSlices) {
					picker.CurrentSlice = value.StringValue;
					picker.ChooseSlice = [self, &value, store](uint64_t id, const std::string& slice) {
						value.UIntValue = id;
						value.StringValue = slice;
						store();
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
				if (Meta.ListItemType == Type::String)
					Text(menu, "Value", item.AsStringOr(), [&item](const std::string& text) { item = text; });
				else {
					auto& typed = Typed.emplace_back(PropertyValue::FromString(Meta.ListItemType, item.AsStringOr()));
					Leaf(menu, "Value", typed, Meta.AssetKindFilter, Meta.Enum, Meta.ComponentTypeName, [&item, &typed] { item = typed.ToString(); });
				}
				if (Meta.ListItemType == Type::String && !item.IsNull())
					Action(menu, "Set Value Null", [&item] { item = Json::Value{}; });
			};
			if (items.IsNull()) { nullable(menu, items); return; }
			PropertyValue empty;
			empty.Type = Meta.ListItemType;
			const bool dictionary = Value.Type == Type::Dictionary;
			auto shown = [this](const Json::Value& item) {
				return Describe(PropertyValue::FromString(Meta.ListItemType, item.AsStringOr()), Meta.Enum);
			};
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
				auto& sub = menu.emplace_back(dictionary ? row.GetArray()[0].AsStringOr() + " = " + shown(row.GetArray()[1])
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
							auto& leaf = sub.emplace_back(std::to_string(j) + "  " + shown(inner[j])).Items;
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
					auto& sub = menu.emplace_back(std::to_string(i) + "  " + Describe(item, Meta.Enum)).Items;
					if (Meta.ListItemFields.empty()) Leaf(sub, "Value", item, Meta.AssetKindFilter, Meta.Enum, Meta.ComponentTypeName);
					for (size_t j = 0; j < Meta.ListItemFields.size(); ++j) {
						const auto& field = Meta.ListItemFields[j];
						Leaf(sub, field.DisplayName.empty() ? field.Name : field.DisplayName, item.ListValue[j], field.AssetKindFilter, field.Enum, field.ComponentTypeName);
					}
					Reorder(sub, list, i);
				}
			}
			GroupLongMenus(menu);
			if (!menu.empty()) Host.OpenContextMenu(std::move(menu), x, y);
		}
	};
}

#pragma once
#include "WidgetCanvasEdit.hpp"
#include <charconv>

namespace Funke::UIEditor::CanvasEdit {
	static_assert(int(UI::Kind::Path) == k_Path);
	static_assert(int(UI::Kind::Line) == 24);

	class Properties {
		using Type = Kit::PropertyType;
		using Field = Kit::Property;
		using Handler = std::function<void(const Field&, UI::Rect)>;
		std::vector<Handler> m_Handlers;
		enum Page { Layout, Appearance, Text, Size, Interaction, Settings, Theme };
		Page m_Page = Layout;

	public:
		int Section = -1;
		bool Pending = false;

		void Invoke(int row, const Field& field, UI::Rect anchor = {}) {
			if (size_t(row) < m_Handlers.size() && m_Handlers[row]) m_Handlers[row](field, anchor);
		}

		void Build(ShellHost& host, Scene& scene, Entity entity, const ComponentInfo& info, Kit::PropertySection& section, int sectionIndex) {
			Section = sectionIndex;
			Pending = false;
			m_Handlers.clear();
			m_Handlers.resize(section.Rows.size());
			auto add = [&](std::string name, Type type, Handler handler = {}) -> Field& {
				m_Handlers.push_back(std::move(handler));
				auto& p = section.Rows.emplace_back();
				p.Name = std::move(name);
				p.Type = type;
				return p;
			};
			if (host.Context().GetSelectedEntities().size() != 1 || host.Context().IsPlaying()) {
				add("Widgets", Type::Label).Text = host.Context().IsPlaying() ? "Stop play to edit" : "Select one canvas";
				return;
			}
			const auto data = info.serialize(entity);
			const auto* list = data.FindMember("widgets");
			if (!list || !list->IsArray()) return;
			const auto& rows = list->GetArray();
			auto& edit = host.WidgetEdit;
			const auto sceneId = uint64_t(scene.GetSceneId());
			const auto owner = entity.GetHandle();
			size_t index = 0;
			std::vector<uint64_t> ids;
			std::string titles;
			std::unordered_map<uint64_t, size_t> depth;
			for (size_t i = 0; i < rows.size(); ++i) {
				ids.push_back(Number(rows[i], "id"));
				if (edit.SceneId == sceneId && edit.Owner == owner && edit.Key == ids.back()) index = i;
				if (i) titles += '\n';
				const auto parent = Number(rows[i], "parent");
				const size_t level = parent ? depth[parent] + 1 : 0;
				depth[ids.back()] = level;
				if (level) {
					titles.append(std::min<size_t>(level - 1, 11) * 3, ' ');
					titles += "> ";
				}
				titles += Title(rows[i]);
			}
			const Target target{ sceneId, owner, rows.empty() ? 0 : ids[index] };
			edit.Select(sceneId, owner, target.Key);
			auto action = [&](std::string label, Handler handler, bool enabled = true) {
				auto& p = add({}, Type::Label, std::move(handler));
				p.ActionLabel = std::move(label);
				p.ReadOnly = !enabled;
			};
			action(edit.Enabled ? "Finish editing in Game View" : "Edit in Game View", [&host](const Field&, UI::Rect) {
				host.RunCommand("game.editui");
				if (host.WidgetEdit.Enabled) host.FocusPanel("GameView");
			});
			if (!rows.empty()) {
				auto& widget = add("Widget", Type::Enum, [&host, ids, target](const Field& p, UI::Rect) {
					const auto i = size_t(p.Values[0]);
					if (i < ids.size()) host.WidgetEdit.Select(target.SceneId, target.Owner, ids[i]);
					host.Invalidate();
				});
				widget.Values[0] = float(index);
				widget.Choices = std::move(titles);
			}
			auto addMenu = [this, &host, target](bool child, UI::Rect anchor) {
				std::vector<Kit::MenuItem> menu;
				for (int kind = 0; kind < int(std::size(k_Kinds)); ++kind) {
					menu.emplace_back(k_Kinds[kind], [this, &host, target, child, kind] {
						uint64_t id = 0;
						if (Change(host, target, [&](Value&, auto& items, size_t) {
							id = NextId(items);
							items.push_back(Create(kind, id, child ? target.Key : 0));
							return true;
						})) {
							m_Page = Layout;
							host.WidgetEdit.Select(target.SceneId, target.Owner, id);
						}
					});
				}
				host.OpenContextMenu(std::move(menu), anchor.X, anchor.Y + anchor.Height);
			};
			action("Add root widget", [addMenu](const Field&, UI::Rect b) { addMenu(false, b); });
			if (!rows.empty()) action("Add child widget", [addMenu](const Field&, UI::Rect b) { addMenu(true, b); });
			if (rows.empty() && m_Page < Settings) m_Page = Settings;
			const int firstPage = rows.empty() ? Settings : Layout;
			auto& page = add("Properties", Type::Enum, [this, &host, firstPage](const Field& p, UI::Rect) {
				m_Page = Page(firstPage + int(p.Values[0]));
				host.Invalidate();
			});
			page.Choices = rows.empty() ? "Canvas settings\nCanvas theme" : "Layout\nAppearance\nText\nSize and order\nInteraction\nCanvas settings\nCanvas theme";
			page.Values[0] = float(m_Page - firstPage);
			const Value* source = rows.empty() ? nullptr : &rows[index];
			const int kind = source ? int(Number(*source, "kind")) : -1;
			const char* group = nullptr;
			// A null group addresses the widget, an empty group the canvas itself.
			auto field = [&](const char* key, const char* label, Type type, unsigned mask = 0) -> Field& {
				const auto* value = source->FindMember(key);
				auto& p = add(label, type, [&host, target, group, key, mask](const Field& field, UI::Rect) {
					Change(host, target, [&](Value& canvas, auto& items, size_t i) {
						Value* row = !group ? &items[i] : *group ? canvas.FindMember(group) : &canvas;
						if (!row) return false;
						const double number = field.Values[0];
						Value result(number);
						if (mask) {
							auto flags = Number(*row, key);
							result = Value(number ? flags | mask : flags & ~uint64_t(mask));
						} else if (field.Type == Type::Color) {
							uint64_t rgba = 0;
							for (int c = 0; c < 4; ++c) rgba = (rgba << 8) | uint64_t(std::round(std::clamp(field.Values[c], 0.f, 1.f) * 255));
							result = Value(rgba);
						} else if (field.Type == Type::String) {
							if (std::string_view(key) == "hint" || std::string_view(key) == "accessibleName") result = Value(field.Text);
							else {
								uint64_t id = 0;
								const auto* end = field.Text.data() + field.Text.size();
								auto [ptr, error] = std::from_chars(field.Text.data(), end, id);
								const bool small = std::string_view(key) == "maxLength" || std::string_view(key) == "dragGroup";
								if (error != std::errc{} || ptr != end || (small && id > UINT32_MAX)) {
									host.ShowStatus(small ? "Enter a number from 0 to 4294967295" : "Enter a valid unsigned integer", StatusTone::Warning);
									return false;
								}
								result = Value(id);
							}
						} else if (field.Type == Type::Enum) {
							if (std::string_view(key) == "mode") result = Value(number == 2 ? "Fixed" : number == 1 ? "Display" : "Project");
							else result = Value(uint64_t(number));
						} else if (field.Max > field.Min) {
							result = Value(field.Min == -1 && number < 0 ? -1. : std::clamp(number, double(field.Min), double(field.Max)));
						}
						row->AddMember(key, std::move(result));
						return true;
					});
				});
				if (mask) p.Values[0] = (Number(*source, key) & mask) ? 1.f : 0.f;
				else if (type == Type::Color) {
					const auto color = Number(*source, key);
					for (int c = 0; c < 4; ++c) p.Values[c] = float((color >> (24 - 8 * c)) & 255) / 255.f;
				} else if (type == Type::String) p.Text = value && value->IsString() ? value->AsStringOr() : std::to_string(Number(*source, key));
				else if (value) p.Values[0] = float(value->AsDoubleOr(0));
				return p;
			};
			auto number = [&](const char* key, const char* label, float min, float max, float step = 1, Type type = Type::Float) -> Field& {
				auto& p = field(key, label, type);
				p.Min = min;
				p.Max = max;
				p.Step = step;
				return p;
			};
			auto color = [&](const char* key, const char* label) { field(key, label, Type::Color); };
			if (m_Page == Settings) {
				group = "";
				source = &data;
				number("width", "Width", 1, 100000);
				number("height", "Height", 1, 100000);
				group = "scaling";
				source = data.FindMember(group);
				if (!source) return;
				auto& mode = field("mode", "Scale mode", Type::Enum);
				mode.Choices = "Project\nDisplay\nFixed";
				const auto* scale = source->FindMember("mode");
				if (scale) mode.Values[0] = scale->AsStringOr() == "Fixed" ? 2.f : scale->AsStringOr() == "Display" ? 1.f : 0.f;
				mode.Tooltip = "Project uses the reference resolution. Display uses the monitor scale. Fixed uses the factor alone.";
				number("factor", "Factor", .05f, 100, .01f);
				return;
			}
			if (m_Page == Theme) {
				group = "theme";
				source = data.FindMember(group);
				if (!source) return;
				color("surface", "Surface");
				color("foreground", "Foreground");
				color("accent", "Accent");
				color("hover", "Hover");
				color("pressed", "Pressed");
				color("focus", "Focus");
				color("border", "Border");
				color("scrim", "Scrim");
				color("link", "Link");
				color("scrollbar", "Scrollbar");
				color("scrollbarHover", "Scrollbar hover");
				number("fontSize", "Font size", 1, 4096, .5f);
				number("radius", "Corner radius", 0, 10000, .5f);
				number("borderWidth", "Border width", 0, 10000, .25f);
				number("transition", "Transition (s)", 0, 10, .01f);
				number("scrollbarWidth", "Scrollbar width", 0, 64, .25f);
				return;
			}
			if (!source) return;
			if (m_Page == Layout || m_Page == Text) {
				const auto* text = source->FindMember("text");
				auto& label = add(HasChoices(kind) ? "Options" : kind == k_Path ? "SVG path" : "Label", Type::Label,
					[&host, target](const Field&, UI::Rect) { EditText(host, target); });
				if (text) label.Text = text->AsStringOr();
				label.Tooltip = label.Text;
				label.Text = label.Text.substr(0, label.Text.find('\n'));
				label.ActionLabel = "Edit";
			}
			if (m_Page == Layout) {
				ids.resize(index);
				ids.insert(ids.begin(), 0);
				auto& parent = add("Parent", Type::Enum, [&host, target, ids](const Field& p, UI::Rect) {
					Change(host, target, [&](Value&, auto& items, size_t i) {
						const size_t selected = size_t(p.Values[0]);
						if (selected >= ids.size()) return false;
						items[i].AddMember("parent", Value(ids[selected]));
						return true;
					});
				});
				parent.Choices = "Root";
				for (size_t i = 0; i < index; ++i) {
					parent.Choices += "\n" + Title(rows[i]);
					if (ids[i + 1] == Number(*source, "parent")) parent.Values[0] = float(i + 1);
				}
				if (HasChoices(kind)) {
					const auto* choices = source->FindMember("text");
					const auto text = choices ? choices->AsStringOr() : std::string{};
					const float last = float(std::count(text.begin(), text.end(), '\n'));
					number("Value", "Selected index", 0, last, 1, Type::Int).ReadOnly = last == 0;
				}
				if ((kind >= 8 && kind <= 10) || kind == 17 || kind == 18) {
					number("Value", "Value", 0, 1, .01f);
					number("Duration", "Duration", 0, 3600, .01f);
				}
				for (auto key : { "Width", "Height" }) number(key, key, -1, 100000).Tooltip = "-1 fits content, 0 fills available space";
				number("X", "Offset X", -100000, 100000);
				number("Y", "Offset Y", -100000, 100000);
				number("AlignX", "Align X", 0, 1, .01f);
				number("AlignY", "Align Y", 0, 1, .01f);
				number("Padding", "Padding", 0, 10000);
				number("Gap", "Gap", 0, 10000);
				number("Weight", "Weight", .01f, 10000, .1f);
				if (kind == 15) {
					number("columns", "Columns", 1, 1024, 1, Type::Int);
					number("RowHeight", "Row height", 0, 100000);
				}
				for (int delta : { -1, 1 }) {
					action(delta < 0 ? "Move earlier" : "Move later", [&host, target, delta](const Field&, UI::Rect) {
						Change(host, target, [&](Value&, auto& items, size_t i) {
							if (!CanMove(items, i, delta)) return false;
							std::swap(items[i], items[i + delta]);
							return true;
						});
					}, CanMove(rows, index, delta));
				}
				action("Remove widget and children", [&host, target](const Field&, UI::Rect) {
					Change(host, target, [&](Value&, auto& items, size_t) {
						RemoveSubtree(items, target.Key);
						return true;
					});
				});
			} else if (m_Page == Appearance) {
				color("background", "Background");
				color("foreground", "Foreground");
				color("accent", "Accent");
				number("Radius", "Corner radius", -1, 10000, .5f);
				number("BorderWidth", "Border width", -1, 10000, .25f);
				color("borderColor", "Border color");
				color("backgroundEnd", "Gradient end");
				number("GradientAngle", "Gradient angle", -360, 360);
				if (kind != 5 && kind != 12) field("style", "Radial gradient", Type::Bool, 4);
				if (kind == k_Path) field("style", "Even-odd fill", Type::Bool, 8);
				if (kind == 6 || kind == k_Path) field("fit", "Fit", Type::Enum).Choices = "Stretch\nContain\nCover";
				if (kind == 6) {
					field("texture", "Texture", Type::String);
					number("Slice", "9-slice border", 0, 10000);
				}
				field("material", "Material", Type::String);
				color("shadowColor", "Shadow color");
				number("ShadowBlur", "Shadow blur", 0, 1000, .5f);
				number("ShadowX", "Shadow X", -1000, 1000, .5f);
				number("ShadowY", "Shadow Y", -1000, 1000, .5f);
				number("BackdropBlur", "Glass blur", 0, 1000, .5f);
				number("Refraction", "Glass refraction", 0, 1000, .5f);
			} else if (m_Page == Text) {
				field("align", "Align", Type::Enum).Choices = "Auto\nLeft\nCenter\nRight";
				field("overflow", "Overflow", Type::Enum).Choices = "Clip\nEllipsis\nWrap";
				number("FontSize", "Font size", 0, 4096, .5f);
				field("font", "Font asset", Type::String);
				field("style", "Bold", Type::Bool, 1);
				field("style", "Italic", Type::Bool, 2);
				field("accessibleName", "Accessible name", Type::String);
				if (kind == 13) {
					field("hint", "Placeholder", Type::String);
					field("input", "Keyboard", Type::Enum).Choices = "Text\nNumber\nDecimal\nEmail\nURL\nPhone";
					field("maxLength", "Max length", Type::String);
					color("caretColor", "Caret color");
					number("CaretBlink", "Caret blink (s)", -1, 10, .05f);
				}
			} else if (m_Page == Size) {
				number("WidthPercent", "Width %", 0, 1000, .5f);
				number("HeightPercent", "Height %", 0, 1000, .5f);
				number("MinWidth", "Min width", 0, 100000);
				number("MaxWidth", "Max width", 0, 100000);
				number("MinHeight", "Min height", 0, 100000);
				number("MaxHeight", "Max height", 0, 100000);
				number("Aspect", "Aspect (w/h)", 0, 100, .01f);
				number("zIndex", "Z index", -2147483648.f, 2147483520.f, 1, Type::Int);
			} else if (m_Page == Interaction) {
				for (unsigned i = 0; i < std::size(k_Options); ++i)
					if (HasOption(kind, i)) field("options", k_Options[i], Type::Bool, 1u << i);
				if (Number(*source, "options") & (128 | 256)) field("dragGroup", "Drag group", Type::String);
			}
		}
	};
}

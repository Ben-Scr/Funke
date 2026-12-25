#pragma once

#include "PanelInput.hpp"
#include "Panels.hpp"
#include "Core/Application.hpp"
#include "Utils/ExpressionEvaluator.hpp"
#include "Core/Input.hpp"
#include "Editor/ScriptWindowTypes.hpp"
#include "Scripting/ScriptEditorGui.hpp"
#include "Scripting/ScriptEngine.hpp"
#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace Funke::UIEditor {
	// EditorGUI calls return immediately. Retain the last document event until the script
	// draws the same control again, then consume it once and discard unmatched events.
	class ScriptWindowPanel final : public Panel {
		using Row = Kit::Property;
		using Type = Kit::PropertyType;
		inline static thread_local ScriptWindowPanel* s_Current = nullptr;
		// How a row without a value looks. The grid draws every other row.
		enum class Look : uint8_t { Property, Text, Muted, Wrapped, Button, Selectable, Separator };
		struct RowStyle {
			Look Kind = Look::Property;
			bool Joined = false, Selected = false;
			uint8_t Indent = 0;
			bool operator==(const RowStyle&) const = default;
		};
		using Styles = std::unordered_map<uint64_t, RowStyle>;
		Kit::PropertyGrid m_Grid;
		Styles m_Styles, m_NextStyles;
		std::string m_Type, m_Title, m_Key;
		std::function<bool()> m_Open, m_Focused;
		bool m_Drawn = false, m_HasPointer = false, m_Hovered = false;
		float m_Width = 320;
		Vec2 m_Mouse{}, m_Delta{};
		std::vector<Kit::PropertySection> m_Next;
		std::unordered_map<uint64_t, Row> m_Events;
		std::unordered_map<std::string, unsigned> m_Occurrence;
		std::vector<std::string> m_Ids;
		std::vector<bool> m_Disabled;
		unsigned m_Indent = 0;
		bool m_SameLine = false;
		Row m_Overflow;

		static void Section(const std::string& title) {
			auto& self = *s_Current;
			if (self.m_Next.size() >= 250) return;
			auto& section = self.m_Next.emplace_back();
			section.Title = title;
			section.Menu = false;
			const auto i = self.m_Next.size() - 1;
			const auto& old = self.m_Grid.Sections;
			if (i < old.size() && old[i].Title == title) section.Expanded = old[i].Expanded;
		}

		static Row& Add(const char* label, Type type, Look look = Look::Property, bool selected = false) {
			auto& self = *s_Current;
			const bool sameLine = std::exchange(self.m_SameLine, false);
			if (self.m_Next.empty() || self.m_Next.back().Rows.size() == 120) Section(self.m_Title);
			auto& section = self.m_Next.back();
			if (section.Rows.size() >= 120) { self.m_Overflow = {}; return self.m_Overflow; }
			auto& row = section.Rows.emplace_back();
			row.Type = type;
			row.ReadOnly = !self.m_Disabled.empty() && self.m_Disabled.back();
			const std::string text = label ? label : "";
			row.Name = std::string(2 * self.m_Indent, ' ') + text.substr(0, text.find("##"));
			std::string path = section.Title + "\n";
			for (const auto& id : self.m_Ids) path += id + "\n";
			path += std::to_string(int(type)) + ":" + text;
			row.Tag = std::hash<std::string>{}(path + "\n" + std::to_string(self.m_Occurrence[path]++));
			if (look != Look::Property) {
				auto& style = self.m_NextStyles[row.Tag];
				style = { look, false, selected, uint8_t(self.m_Indent) };
				// Only buttons and text share a line; a value field keeps the grid's own row.
				if (sameLine && section.Rows.size() > 1 && Inline(look)) {
					const auto previous = self.m_NextStyles.find(section.Rows[section.Rows.size() - 2].Tag);
					style.Joined = previous != self.m_NextStyles.end() && Inline(previous->second.Kind);
				}
			}
			return row;
		}

		static bool Inline(Look look) { return look == Look::Button || look == Look::Text || look == Look::Muted; }

		const RowStyle* StyleOf(int s, int r) const {
			const auto& rows = m_Grid.Sections[size_t(s)].Rows;
			if (size_t(r) >= rows.size()) return nullptr;
			const auto found = m_Styles.find(rows[size_t(r)].Tag);
			return found == m_Styles.end() ? nullptr : &found->second;
		}

		void BuildItem(UI::WidgetTree& tree, Key parent, int s, int r, const RowStyle& style, bool shared) {
			const Row& row = m_Grid.Sections[size_t(s)].Rows[size_t(r)];
			const bool button = style.Kind == Look::Button || style.Kind == Look::Selectable;
			UI::Widget item;
			item.Id = button ? m_Grid.ActionKey(s, r) : m_Grid.RowKey(s, r);
			item.Parent = parent;
			item.Type = button ? UI::Kind::Button : UI::Kind::Text;
			item.FontSize = m_Grid.FontSize;
			item.AlignY = .5f;
			item.Foreground = row.ReadOnly || style.Kind == Look::Muted ? m_Grid.MutedTextColor : m_Grid.TextColor;
			item.Overflow = style.Kind == Look::Wrapped || (style.Kind == Look::Muted && !shared) ? UI::TextOverflow::Wrap : UI::TextOverflow::Ellipsis;
			item.Align = style.Kind == Look::Button ? UI::TextAlign::Center : UI::TextAlign::Left;
			item.Height = item.Overflow == UI::TextOverflow::Wrap ? -1.f : style.Kind == Look::Selectable ? m_Grid.RowHeight - 8 : m_Grid.RowHeight - 2;
			if (shared) {
				item.Width = -1;
				item.MaxWidth = std::max(40.f, m_Width - 48);
			}
			if (button) {
				item.Padding = style.Kind == Look::Selectable ? 8.f : 4.f;
				item.Radius = 4;
				item.BorderWidth = -1;
				item.Options = row.ReadOnly ? uint32_t(UI::Disabled) : 0u;
				item.Background = style.Kind == Look::Button ? m_Grid.FieldColor
					: style.Selected ? (m_Grid.AccentColor & 0xffffff00u) | 0x60u : m_Grid.FieldColor & 0xffffff00u;
			}
			tree.Add(item, button ? row.ActionLabel : row.Text, {}, button ? row.ActionLabel : row.Text);
		}

		// Returns true for rows the grid draws.
		bool BuildRow(UI::WidgetTree& tree, Key parent, int s, int r) {
			const RowStyle* style = StyleOf(s, r);
			if (!style || style->Kind == Look::Property) return true;
			if (style->Joined) return false;
			if (style->Kind == Look::Separator) {
				UI::Widget space, line;
				space.Id = m_Grid.RowKey(s, r) + 30;
				space.Parent = parent;
				space.Height = 13;
				tree.Add(space);
				line.Id = m_Grid.RowKey(s, r) + 31;
				line.Parent = space.Id;
				line.Type = UI::Kind::Box;
				line.Height = 1;
				line.AlignY = .5f;
				line.Background = m_Grid.LineColor;
				tree.Add(line);
				return false;
			}
			const RowStyle* next = StyleOf(s, r + 1);
			const bool shared = style->Kind == Look::Button || (next && next->Joined);
			UI::Widget line;
			line.Id = m_Grid.RowKey(s, r) + 30;
			line.Parent = parent;
			line.Type = UI::Kind::Row;
			line.Height = -1;
			tree.Add(line);
			UI::Widget indent;
			indent.Id = m_Grid.RowKey(s, r) + 31;
			indent.Parent = line.Id;
			indent.Type = UI::Kind::Spacer;
			indent.Width = m_Grid.Indent + 18.f * style->Indent + (style->Kind == Look::Selectable ? 0.f : 8.f);
			tree.Add(indent);
			UI::Widget items;
			items.Id = m_Grid.RowKey(s, r) + 27;
			items.Parent = line.Id;
			items.Type = shared ? UI::Kind::Wrap : UI::Kind::Column;
			items.Height = -1;
			items.Gap = 6;
			tree.Add(items);
			BuildItem(tree, items.Id, s, r, *style, shared);
			for (int other = r + 1; next && next->Joined; next = StyleOf(s, ++other)) BuildItem(tree, items.Id, s, other, *next, true);
			return false;
		}

		static const Row* Event(const Row& row) {
			auto& events = s_Current->m_Events;
			const auto found = events.find(row.Tag);
			return row.ReadOnly || found == events.end() ? nullptr : &found->second;
		}

		static void Text(const char* text, int style) {
			if (style == int(EditorGuiTextStyle::Heading)) { Section(text ? text : ""); return; }
			auto& row = Add("", Type::Label, style == int(EditorGuiTextStyle::Disabled) ? Look::Muted
				: style == int(EditorGuiTextStyle::Wrapped) ? Look::Wrapped : Look::Text);
			row.Text = row.Tooltip = text ? text : "";
			row.ReadOnly |= style == int(EditorGuiTextStyle::Disabled);
		}

		static int Action(const char* label, Look look, bool selected = false) {
			auto& row = Add(label, Type::Label, look, selected);
			const std::string text = label ? label : "";
			row.ActionLabel = text.substr(0, text.find("##"));
			row.Name.clear();
			return Event(row) != nullptr;
		}

		static int Button(const char* label, float, float) {
			return Action(label, Look::Button);
		}

		static int Selectable(const char* label, int selected) {
			return Action(label, Look::Selectable, selected != 0);
		}

		static float Value(Row& row, float value) {
			if (const auto* event = Event(row)) value = event->Values[0];
			return row.Values[0] = value;
		}

		static int Toggle(const char* label, int value) { return Value(Add(label, Type::Bool), float(value)) != 0; }

		static float Slider(const char* label, float value, float lo, float hi, const char*) {
			auto& row = Add(label, Type::Slider);
			row.Min = lo;
			row.Max = hi;
			return Value(row, value);
		}

		static float Vertical(const char* label, float, float, float value, float lo, float hi, const char* format) {
			return Slider(label, value, lo, hi, format);
		}

		static float Number(const char* label, float value, float speed) {
			auto& row = Add(label, Type::Float);
			row.Step = speed > 0 ? speed : .1f;
			return Value(row, value);
		}

		static int Edit(const char* label, char* buffer, int capacity) {
			auto& row = Add(label, Type::String);
			const auto* event = Event(row);
			if (event && capacity > 0) {
				const auto count = std::min(event->Text.size(), size_t(capacity - 1));
				std::memcpy(buffer, event->Text.data(), count);
				buffer[count] = 0;
			}
			row.Text = buffer;
			return event != nullptr;
		}

		static void Progress(float fraction, float, float, const char* text) {
			auto& row = Add(text && *text ? text : "Progress", Type::Slider);
			row.ReadOnly = true;
			row.Max = 1;
			row.Values[0] = std::clamp(fraction, 0.f, 1.f);
		}

		static int Popup(const char* label, int selected, const char* choices, int bytes) {
			auto& row = Add(label, Type::Enum);
			for (int i = 0; choices && i < bytes; ++i) {
				if (choices[i]) row.Choices += choices[i];
				else if (i + 1 < bytes) row.Choices += '\n';
			}
			return int(Value(row, float(selected)));
		}

		static void PushId(const char* id) { s_Current->m_Ids.emplace_back(id ? id : ""); }

		static void Layout(int op, float value) {
			auto& self = *s_Current;
			switch (EditorGuiLayoutOp(op)) {
			case EditorGuiLayoutOp::PopId: if (!self.m_Ids.empty()) self.m_Ids.pop_back(); break;
			case EditorGuiLayoutOp::BeginDisabled:
				self.m_Disabled.push_back(value != 0 || (!self.m_Disabled.empty() && self.m_Disabled.back()));
				break;
			case EditorGuiLayoutOp::EndDisabled: if (!self.m_Disabled.empty()) self.m_Disabled.pop_back(); break;
			case EditorGuiLayoutOp::Indent: if (self.m_Indent < 24) ++self.m_Indent; break;
			case EditorGuiLayoutOp::Unindent: if (self.m_Indent) --self.m_Indent; break;
			case EditorGuiLayoutOp::SameLine: self.m_SameLine = true; break;
			case EditorGuiLayoutOp::Separator: Add("", Type::Label, Look::Separator); break;
			case EditorGuiLayoutOp::Spacing: Text("", 0); break;
			default: break;
			}
		}

		static float Query(int what) {
			auto& self = *s_Current;
			const bool focus = self.m_Focused();
			const bool over = focus && self.m_Hovered;
			const int arg = what & 0xffff;
			switch (EditorGuiInputQuery(what & int(EditorGuiInputQuery::KindMask))) {
			case EditorGuiInputQuery::Key: return focus && PanelInput::GetKey(KeyCode(arg));
			case EditorGuiInputQuery::MouseButton: return focus && PanelInput::GetMouse(MouseButton(arg));
			case EditorGuiInputQuery::GamepadConnected: return Input::IsGamepadConnected(arg);
			case EditorGuiInputQuery::GamepadButton: return focus && Input::GetGamepadButton(GamepadButton(arg & 255), arg >> 8);
			case EditorGuiInputQuery::GamepadAxis: return focus ? Input::GetGamepadAxis(GamepadAxis(arg & 255), arg >> 8) : 0;
			default: break;
			}
			switch (EditorGuiQuery(what)) {
			case EditorGuiQuery::IsPlaying: return Application::GetIsPlaying();
			case EditorGuiQuery::AvailableWidth: return self.m_Width;
			case EditorGuiQuery::LineHeight: return 31;
			case EditorGuiQuery::WindowFocused: return focus;
			case EditorGuiQuery::MouseDeltaX: return over ? self.m_Delta.x : 0;
			case EditorGuiQuery::MouseDeltaY: return over ? self.m_Delta.y : 0;
			case EditorGuiQuery::MouseWheel: return over ? PanelInput::ScrollValue() : 0;
			default: return 0;
			}
		}

		bool Changed() const {
			if (m_Next.size() != m_Grid.Sections.size()) return true;
			for (size_t s = 0; s < m_Next.size(); ++s) {
				const auto& a = m_Grid.Sections[s];
				const auto& b = m_Next[s];
				if (a.Title != b.Title || a.Rows.size() != b.Rows.size()) return true;
				for (size_t r = 0; r < a.Rows.size(); ++r) {
					const auto& x = a.Rows[r];
					const auto& y = b.Rows[r];
					if (x.Tag != y.Tag || x.Text != y.Text || x.Values[0] != y.Values[0] || x.Min != y.Min || x.Max != y.Max
						|| x.Choices != y.Choices || x.ReadOnly != y.ReadOnly || x.ActionLabel != y.ActionLabel || x.Name != y.Name
						|| x.Step != y.Step) return true;
					const auto before = m_Styles.find(x.Tag), after = m_NextStyles.find(y.Tag);
					if ((before == m_Styles.end() ? RowStyle{} : before->second) != (after == m_NextStyles.end() ? RowStyle{} : after->second)) return true;
				}
			}
			return false;
		}

		void Queue(int s, int r) {
			if (size_t(s) >= m_Grid.Sections.size() || size_t(r) >= m_Grid.Sections[s].Rows.size()) return;
			const Row& row = m_Grid.Sections[s].Rows[r];
			if (!row.ReadOnly) m_Events[row.Tag] = row;
		}

		void Close() {
			if (m_Drawn) ScriptEngine::CloseEditorWindow(m_Type.c_str());
			m_Drawn = false;
			m_Events.clear();
			m_Grid.Sections.clear();
			m_Styles.clear();
		}

	public:
		ScriptWindowPanel(ShellHost& host, Key first, const ScriptWindowType& script, std::string key,
			std::function<bool()> open, std::function<bool()> focused)
			: Panel(host), m_Grid(first), m_Type(script.Type), m_Title(script.Title), m_Key(std::move(key)),
			m_Open(std::move(open)), m_Focused(std::move(focused)) {
			m_Grid.Changed = [this] { m_Host.Invalidate(); };
			m_Grid.ValueChanged = [this](int s, int r, int) { Queue(s, r); };
			m_Grid.Evaluate = ExpressionEvaluator::Evaluate;
			m_Grid.ActionRequested = [this](int s, int r) { Queue(s, r); };
		}

		~ScriptWindowPanel() override { Close(); }
		void Apply(const Kit::Palette& palette) override { m_Grid.Apply(palette); }
		void Build(UI::WidgetTree& tree, Key content) override {
			m_Grid.Build(tree, content, {}, [this](UI::WidgetTree& target, Key parent, int s, int r) { return BuildRow(target, parent, s, r); });
		}
		void BuildPopup(UI::WidgetTree& tree, Key overlay) override { m_Grid.BuildPopup(tree, overlay); }
		bool HandleEvent(UI::Document& doc, const UI::Event& event) override { return m_Grid.HandleEvent(doc, event); }
		void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
			for (int s = 0; s < int(m_Grid.Sections.size()); ++s) {
				const auto& rows = m_Grid.Sections[s].Rows;
				for (int r = 0; r < int(rows.size()); ++r) {
					auto& row = rows[r];
					if (!row.ActionLabel.empty()) parts.emplace_back("script:" + row.ActionLabel, m_Grid.ActionKey(s, r));
					else parts.emplace_back("script:" + (row.Name.empty() ? row.Text : row.Name), m_Grid.RowKey(s, r));
				}
			}
		}

		void Update(UI::Document& doc, float dt) override {
			if (!m_Open()) { if (m_Drawn) Close(); return; }
			if (!m_Host.IsPanelShown(m_Key)) { m_HasPointer = false; return; }
			m_Grid.Update(doc, dt);
			const auto mouse = PanelInput::GetMousePosition() / m_Host.Context().GetUIScale();
			m_Delta = m_HasPointer ? mouse - m_Mouse : Vec2{};
			m_Mouse = mouse;
			m_HasPointer = true;
			UI::Rect box{};
			m_Hovered = doc.GetBounds(m_Grid.First(), box) && box.Contains(mouse.x, mouse.y);
			m_Width = std::max(1.f, box.Width);
			m_Occurrence.clear();
			m_Ids.clear();
			m_Disabled.clear();
			m_Next.clear();
			m_NextStyles.clear();
			m_Indent = 0;
			m_SameLine = false;
			static const EditorGuiBackend backend{ Text, Button, Toggle, Slider, Vertical, Number, Edit, Progress, Layout, PushId, Query, Popup, Selectable };
			struct Scope {
				const EditorGuiBackend* previous = ScriptEditorGui::GetBackend();
				~Scope() { ScriptEditorGui::SetBackend(previous); s_Current = nullptr; }
			} scope;
			s_Current = this;
			ScriptEditorGui::SetBackend(&backend);
			m_Drawn = true;
			const int result = ScriptEngine::DrawEditorWindow(m_Type.c_str());
			if (result <= 0) Text(result ? "OnGUI failed. See Log." : "Window unavailable. Recompile scripts.", 1);
			m_Events.clear();
			if (Changed()) {
				m_Grid.Sections.swap(m_Next);
				m_Styles.swap(m_NextStyles);
				m_Host.Invalidate();
			}
		}
	};
}

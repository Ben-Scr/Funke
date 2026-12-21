#include "UILauncher.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"

#include <algorithm>
#include <cmath>

namespace Funke {
	namespace Glyph = UI::Kit::Icons;

	UI::Widget& UILauncher::Add(Key id, Key parent, Kind type, std::string_view text, std::string_view name, std::string_view hint) {
		m_Tree.Add({ .Id = id ? id : ++m_Next, .Parent = parent, .Type = type }, text, name, hint);
		return m_Tree.MutableNodes().back();
	}

	UILauncher::Key UILauncher::Group(Key parent, Kind kind, float height, float gap, float padding, float width, Key id, std::string_view tip) {
		auto& w = Add(id, parent, kind, {}, {}, tip);
		w.Height = height;
		w.Width = width;
		w.Gap = gap;
		w.Padding = padding;
		return w.Id;
	}

	UILauncher::Key UILauncher::Scroll(Key parent, Key id, float gap) {
		Add(id, parent, Kind::Scroll);
		const Key body = Group(id, Kind::Column, -1, gap, 4);
		m_Tree.MutableNodes().back().WidthPercent = 100;
		return body;
	}

	void UILauncher::Text(Key parent, std::string_view label, float size, uint32_t color, float height, bool wrap, UI::TextAlign align) {
		auto& w = Add(0, parent, Kind::Text, label);
		w.Height = wrap ? -1 : height;
		w.FontSize = size;
		w.Foreground = color ? color : m_Colors.Text;
		w.Align = align;
		w.Overflow = wrap ? UI::TextOverflow::Wrap : UI::TextOverflow::Ellipsis;
	}

	void UILauncher::Note(Key parent, std::string_view label, uint32_t color) {
		if (!label.empty()) Text(parent, label, 14, color ? color : m_Colors.Muted, 0, true);
	}

	void UILauncher::Header(Key parent, const std::string& title, const std::string& subtitle) {
		const auto col = Group(parent, Kind::Column, 52);
		Text(col, title, 25, 0, 30);
		Text(col, subtitle, 15, m_Colors.Muted, 22);
	}

	void UILauncher::Chip(Key parent, std::string_view label) {
		if (label.empty()) return;
		const auto chip = Group(parent, Kind::Row, 19, 0, 0, -1);
		auto& box = m_Tree.MutableNodes().back();
		box.Background = m_LastAppliedDarkTheme.value_or(true) ? 0xffffff10 : 0x0000000c;
		box.Radius = 9.5f;
		box.AlignY = .5f;
		Group(chip, Kind::Spacer, 0, 0, 0, 7);
		Text(chip, label, 13.5f, m_Colors.Muted);
		m_Tree.MutableNodes().back().Width = -1;
		Group(chip, Kind::Spacer, 0, 0, 0, 7);
	}

	UI::Widget& UILauncher::Button(Key parent, Key id, std::string_view label, Action click, float width, Tone tone,
		Icon icon, bool enabled, std::string_view tip, float height) {
		const auto index = m_Tree.Count();
		const bool primary = tone == Tone::Primary || tone == Tone::Danger;
		auto& w = Add(id, parent, Kind::Button, icon.Empty() ? label : std::string_view{}, label.empty() ? tip : label, tip);
		w.Width = width;
		w.Height = height;
		w.AlignY = .5f;
		w.Background = tone == Tone::Primary ? m_Colors.Primary : tone == Tone::Danger ? 0xb3292aff :
			tone == Tone::Selected ? m_Colors.Tint : tone == Tone::Quiet ? 0x00000001 : m_Colors.Surface;
		const uint32_t ink = primary ? 0xffffffff : m_Colors.Text;
		w.Foreground = ink;
		w.BorderWidth = -1;
		w.Radius = 6;
		w.Overflow = UI::TextOverflow::Ellipsis;
		w.Options = UI::ClipChildren;
		if (tone == Tone::Selected) {
			w.Options |= UI::Selected;
			w.Style = UI::CustomSelection;
		}
		if (!enabled) w.Options |= UI::Disabled;
		if (!icon.Empty()) {
			Key box = id;
			const bool centered = tone == Tone::Normal || tone == Tone::Primary;
			if (!label.empty()) {
				box = Group(id, Kind::Row, 0, height < 30 ? 6.f : 8.f, height < 30 ? 4.f : 8.f, centered ? -1.f : 0.f);
				auto& row = m_Tree.MutableNodes().back();
				row.AlignX = .5f;
				if (width > 0) row.MaxWidth = width;
			}
			UI::Kit::AddIcon(m_Tree, ++m_Next, box, icon, height < 30 ? 15.f : 18.f, ink, 1.8f);
			if (!label.empty()) {
				Text(box, label, 15, ink);
				if (centered) m_Tree.MutableNodes().back().Width = -1;
			}
		}
		if (enabled) m_Handlers[id] = [click = std::move(click)](const UI::Event& e) {
			if (e.Type == UI::EventType::Click) click();
		};
		return m_Tree.MutableNodes()[index];
	}

	void UILauncher::Field(Key parent, Key id, std::string_view value, std::string_view hint,
		std::function<void(std::string)> change, Action commit, float height) {
		auto& w = Add(id, parent, Kind::TextField, value, hint, hint);
		w.Height = height;
		w.AlignY = .5f;
		w.Padding = 9;
		w.Background = m_Colors.Surface;
		w.Foreground = m_Colors.Text;
		m_Handlers[id] = [this, change = std::move(change), commit = std::move(commit)](const UI::Event& e) {
			std::string_view text;
			if (e.Type == UI::EventType::Edited && m_Document->GetText(e.Id, text)) change(std::string(text));
			if (commit && (e.Type == UI::EventType::Blur || e.Type == UI::EventType::Submitted)) commit();
		};
	}

	void UILauncher::Search(Key parent, Key id, std::string& value, const std::string& hint, float height) {
		const auto row = Group(parent, Kind::Row, height, 3, 0);
		auto& box = m_Tree.MutableNodes().back();
		box.Background = m_Colors.Surface;
		box.Radius = 6;
		box.Style = UI::FieldFrame;
		Group(row, Kind::Spacer, 0, 0, 0, 6);
		UI::Kit::AddIcon(m_Tree, ++m_Next, row, Glyph::Search, 17, m_Colors.Muted);
		Field(row, id, value, hint, [&value](std::string text) { value = std::move(text); }, {}, height);
		if (!value.empty()) Button(row, id + 1, {}, [&value] { value.clear(); }, height, Tone::Quiet, Glyph::Close, true, "Clear search", height);
	}

	void UILauncher::Dropdown(Key parent, Key id, const std::vector<std::string>& choices, int current,
		std::function<void(int)> changed, float width, std::string_view name) {
		std::string labels;
		for (auto label : choices) {
			std::replace(label.begin(), label.end(), '\n', ' ');
			if (!labels.empty()) labels += '\n';
			labels += label;
		}
		auto& w = Add(id, parent, Kind::Dropdown, labels, name);
		w.Value = float(current);
		w.Height = 34;
		w.Width = width;
		w.Padding = 10;
		w.AlignY = .5f;
		w.Background = m_Colors.Surface;
		w.Foreground = m_Colors.Text;
		m_Handlers[id] = [changed = std::move(changed), count = int(choices.size())](const UI::Event& e) {
			if (e.Type == UI::EventType::Change && e.Value >= 0 && e.Value < count) changed(int(e.Value));
		};
	}

	void UILauncher::Context(float x, float y, Choices actions, std::initializer_list<Icon> icons) {
		m_Context.Items.clear();
		auto glyph = icons.begin();
		for (auto& [label, action] : actions) {
			if (label.empty()) m_Context.Items.push_back(UI::Kit::MenuItem::Sep());
			else {
				auto& item = m_Context.Items.emplace_back(std::move(label), std::move(action));
				if (glyph != icons.end()) item.Glyph = *glyph++;
			}
		}
		auto& menu = m_Context.Menu();
		menu.MenuWidth = std::min(252.f, m_Width);
		menu.RowHeight = std::clamp((m_Height - 47) / 10.f, 19.f, 32.f);
		menu.FontSize = 15;
		m_Context.Open(x, y);
	}

	void UILauncher::ProjectChoices(Key owner, Choices actions) {
		float x = 0, y = 0;
		if (actions.empty()) return;
		UI::Rect r;
		if (m_Document->GetBounds(owner, r)) { x = r.X; y = r.Y + r.Height; }
		std::string items;
		for (auto& [name, action] : actions) {
			if (!items.empty()) items += '\n';
			std::replace(name.begin(), name.end(), '\n', ' ');
			items += name;
		}
		if (m_Document->OpenMenu(owner, x, y, items)) {
			m_MenuOwner = owner;
			m_Menu = std::move(actions);
		}
	}

	void UILauncher::Card(Key parent, Key id, std::string_view name, bool selected, Action choose, Action open, Action more) {
		auto& w = Add(id, parent, Kind::Button, {}, name);
		w.Radius = 9;
		w.BorderWidth = 1;
		w.BorderColor = selected ? m_Colors.Accent : m_Colors.Border;
		w.Background = selected ? m_Colors.Canvas : m_Colors.Card;
		w.Style = UI::CustomSelection;
		w.Options = UI::ClipChildren | (selected ? UI::Selected : 0);
		m_Handlers[id] = [this, choose, open, more](const UI::Event& e) {
			if (e.Type == UI::EventType::ContextMenu && more) { choose(); more(); }
			if (e.Type != UI::EventType::Click) return;
			choose();
			if (Input::GetKeyDown(KeyCode::Enter) || Input::GetKeyDown(KeyCode::KpEnter) ||
				(m_LastClick == e.Id && m_Clock - m_ClickAt < .45)) {
				open();
				m_LastClick = 0;
			} else {
				m_LastClick = e.Id;
				m_ClickAt = m_Clock;
			}
		};
	}

	void UILauncher::Picture(Key parent, std::string_view name, uint64_t texture, float width, float height) {
		const auto frame = Group(parent, Kind::Stack, height, 0, 0, width);
		auto& box = m_Tree.MutableNodes().back();
		box.Radius = 6;
		box.Options = UI::ClipChildren;
		box.AlignY = .5f;
		if (texture) {
			auto& image = Add(0, frame, Kind::Image);
			image.Texture = texture;
			image.Fit = UI::ImageFit::Cover;
		} else {
			constexpr uint32_t colors[] = { 0x7f77ddff, 0x1d9e75ff, 0xd85a30ff, 0xd4537eff,
				0x378addff, 0x639922ff, 0xba7517ff, 0x534ab7ff };
			box.Background = colors[std::hash<std::string_view>{}(name) % std::size(colors)];
			Text(frame, LauncherUI::ProjectInitials(name), height > 80 ? 32.f : 22.f, 0xffffffff, 0, false, UI::TextAlign::Center);
		}
	}
}

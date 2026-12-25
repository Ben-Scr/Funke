#include "KitInternal.hpp"

namespace Funke::UI::Kit {
	using namespace Detail;

	namespace {
		constexpr int k_MaxMenus = 32, k_MaxItems = 400;
	}

	CommandPalette::CommandPalette(Key first) : Control(first, k_Range), m_Search(first + 4) {
		m_Search.Height = 29;
		m_Search.FontSize = 14.5f;
		m_Search.Placeholder = Kit::Text("commands.hint", "Type a command...");
		m_Search.TextChanged = [this](const std::string&) { Filter(); };
		Apply(Palette::Dark());
	}

	void CommandPalette::Apply(const Palette& palette) {
		m_Palette = palette;
		m_Search.Apply(palette);
		m_Search.OutlineColor = palette.IsGlass() ? palette.MutedText : palette.Border;
		ApplyGlass(palette);
		Notify();
	}

	void CommandPalette::Open(std::vector<MenuItem> commands) {
		m_Commands = std::move(commands);
		m_Open = true;
		m_Search.Text.clear();
		Filter();
	}

	void CommandPalette::Close() {
		if (!m_Open) return;
		m_Open = false;
		m_Commands.clear();
		m_Matches.clear();
		Notify();
	}

	void CommandPalette::Filter() {
		m_Matches.clear();
		m_Selected = -1;
		for (size_t i = 0; i < m_Commands.size() && ItemKey(i) < m_First + k_Range; ++i) {
			const auto& item = m_Commands[i];
			if (item.Separator) continue;
			std::string_view query = m_Search.Text;
			while (!query.empty()) {
				const size_t end = query.find(' ');
				const auto word = query.substr(0, end);
				if (FindNoCase(item.Text, word) == std::string_view::npos && FindNoCase(item.Shortcut, word) == std::string_view::npos) break;
				query.remove_prefix(end == std::string_view::npos ? query.size() : end + 1);
			}
			if (!query.empty()) continue;
			if (m_Selected < 0 && item.Enabled && item.Invoked) m_Selected = int(m_Matches.size());
			m_Matches.push_back(i);
		}
		m_Reveal = true;
		Notify();
	}

	void CommandPalette::Invoke(Document& document, size_t index) {
		if (index >= m_Commands.size() || !m_Commands[index].Enabled || !m_Commands[index].Invoked) return;
		auto action = std::move(m_Commands[index].Invoked);
		document.SetFocus(0);
		Close();
		action();
	}

	bool CommandPalette::HandleKeys(Document& document, const Keys& keys) {
		if (!m_Open) return false;
		if (keys.WasPressed(KeyCode::Escape)) { Close(); return true; }
		const int step = int(keys.WasPressed(KeyCode::Down)) - int(keys.WasPressed(KeyCode::Up));
		if (step && m_Selected >= 0) {
			const int count = int(m_Matches.size());
			do {
				m_Selected = (m_Selected + count + step) % count;
				const auto& item = m_Commands[m_Matches[size_t(m_Selected)]];
				if (item.Enabled && item.Invoked) break;
			} while (true);
			document.SetFocus(FieldKey());
			m_Reveal = true;
			Notify();
		}
		return true;
	}

	bool CommandPalette::HandleEvent(Document& document, const Event& e) {
		if (!m_Open) return false;
		if (e.Id == m_First && e.Type == EventType::Cancel) Close();
		else if (e.Id == FieldKey() && e.Type == EventType::Submitted) {
			if (m_Selected >= 0) Invoke(document, m_Matches[size_t(m_Selected)]);
		} else if (e.Type == EventType::Click && Owns(e.Id) && e.Id >= ItemKey(0)) {
			Invoke(document, size_t((e.Id - ItemKey(0)) / 4));
		} else m_Search.HandleEvent(document, e);
		return true;
	}

	void CommandPalette::Update(Document& document, float) {
		Rect screen;
		if (!m_Overlay || !document.GetBounds(m_Overlay, screen)) return;
		if (screen.Width != m_Width || screen.Height != m_Height) {
			m_Width = screen.Width;
			m_Height = screen.Height;
			if (m_Open) { m_Reveal = true; Notify(); }
		}
		if (!m_Open || !document.GetBounds(m_First, screen)) return;
		// Moving the pointer chooses a row. A stationary pointer must not override arrow keys or a new filter.
		float x, y;
		if (document.GetPointer(x, y) && (x != m_LastX || y != m_LastY)) {
			m_LastX = x;
			m_LastY = y;
			const Key hover = document.Hovered();
			if (!m_Reveal && Owns(hover) && hover >= ItemKey(0)) {
				const size_t index = size_t((hover - ItemKey(0)) / 4);
				auto it = std::find(m_Matches.begin(), m_Matches.end(), index);
				if (it != m_Matches.end() && m_Commands[index].Enabled && m_Commands[index].Invoked) {
					const int pos = int(it - m_Matches.begin());
					if (pos != m_Selected) { m_Selected = pos; Notify(); }
				}
			}
		}
		if (!document.Focused() || m_Reveal) document.SetFocus(FieldKey());
		if (m_Reveal && m_Selected >= 0) document.ScrollIntoView(ItemKey(m_Matches[size_t(m_Selected)]));
		m_Reveal = false;
	}

	void CommandPalette::BuildPopup(WidgetTree& tree, Key overlay) {
		m_Overlay = overlay;
		if (!m_Open) return;
		// A short list near the top: the scene stays in view, and typing narrows the rest.
		constexpr float rowHeight = 26, inset = 8, gap = 6;
		constexpr size_t shownRows = 14;
		const float top = std::clamp(m_Height * .09f, 8.f, 96.f);
		Widget popup = Make(m_First, Kind::Column, overlay);
		popup.AlignX = .5f;
		popup.Y = top;
		popup.Width = std::clamp(m_Width - 16, 1.f, 560.f);
		popup.Height = std::min(std::max(1.f, m_Height - top - 8), 2 * inset + m_Search.Height + gap + rowHeight * float(std::clamp<size_t>(m_Matches.size(), 1, shownRows)));
		popup.Padding = inset;
		popup.Gap = gap;
		popup.Options = Popover | BlockPointer;
		popup.Background = m_Palette.Popup;
		popup.BorderWidth = 1;
		popup.BorderColor = m_Palette.Border;
		popup.Radius = 6 * m_Round;
		popup.ShadowColor = m_Palette.Shadow;
		popup.ShadowBlur = 22;
		popup.ShadowY = 6;
		popup.ZIndex = 4000;
		MakeGlass(popup, 1.6f);
		tree.Add(popup, {}, Kit::Text("commands.name", "Search commands"));

		Widget field = Make(m_First + 1, Kind::Stack, m_First);
		field.Width = std::max(1.f, popup.Width - 2 * inset);
		field.AlignX = .5f;
		field.Height = m_Search.Height;
		field.Background = m_Palette.FieldFill();
		field.Radius = 4 * m_Round;
		tree.Add(field);
		m_Search.Build(tree, field.Id);

		if (m_Matches.empty()) {
			Widget empty = Make(m_First + 3, Kind::Text, m_First);
			empty.FontSize = m_Search.FontSize;
			empty.Foreground = m_Palette.MutedText;
			empty.Align = TextAlign::Center;
			tree.Add(empty, Kit::Text("commands.empty", "No matching commands"));
			return;
		}
		Widget list = Make(m_First + 3, Kind::Scroll, m_First);
		tree.Add(list);
		for (size_t pos = 0; pos < m_Matches.size(); ++pos) {
			const size_t index = m_Matches[pos];
			const auto& item = m_Commands[index];
			const bool selected = int(pos) == m_Selected;
			Widget button = Make(ItemKey(index), Kind::Button, list.Id);
			button.Height = rowHeight;
			button.Radius = 4 * m_Round;
			button.BorderWidth = -1;
			button.Background = k_Clear;
			if (selected) { button.Options = Selected; button.Style = CustomSelection; }
			if (!item.Enabled || !item.Invoked) button.Options |= Disabled;
			tree.Add(button, {}, item.Text, item.Tooltip);
			Widget row = Make(button.Id + 1, Kind::Row, button.Id);
			// Draw one shared pointer and keyboard highlight above the button's built-in hover tint.
			// On glass a filled row would become a pane of its own, with a rim around every command.
			row.Background = selected ? m_Palette.Highlight : m_Palette.IsGlass() ? 0u : m_Palette.Popup;
			row.Radius = button.Radius;
			row.Padding = 5;
			row.Gap = 8;
			tree.Add(row);
			Widget label = Make(button.Id + 2, Kind::Text, row.Id);
			label.Foreground = m_Palette.Text;
			label.FontSize = m_Search.FontSize;
			label.Align = TextAlign::Left;
			label.AlignY = .5f;
			label.Overflow = TextOverflow::Ellipsis;
			label.Options = ExcludeSemantics;
			tree.Add(label, item.Text);
			if (!item.Shortcut.empty()) {
				label.Id = button.Id + 3;
				label.Foreground = m_Palette.MutedText;
				label.Width = -1;
				label.Align = TextAlign::Right;
				tree.Add(label, item.Shortcut);
			}
		}
	}

	MenuBar::MenuBar(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void MenuBar::Apply(const Palette& p) {
		// Clear on glass: the titles float over the backdrop, and the open one is a glass pill.
		Background = p.PanelFill();
		MenuBackground = p.Popup;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		BorderColor = p.Border;
		LineColor = p.Line;
		HighlightColor = p.Highlight;
		ApplyGlass(p);
		Notify();
	}

	void MenuBar::Close() {
		if (m_Path.empty()) return;
		m_Path.clear();
		m_Context = nullptr;
		m_KeyRow = -1;
		Notify();
	}

	void MenuBar::Open(int menu) {
		if (menu < 0 || menu >= std::min(int(Menus.size()), k_MaxMenus)) return;
		m_Path.assign(1, menu);
		m_Context = nullptr;
		m_KeyRow = -1;
		Notify();
	}

	void MenuBar::OpenAt(std::vector<MenuItem>* items, float x, float y) {
		if (!items) return;
		m_Context = items;
		m_ContextX = x;
		m_ContextY = y;
		m_Path.assign(1, -1);
		m_KeyRow = -1;
		Notify();
	}

	void MenuBar::BindShortcuts(Shortcuts& shortcuts) {
		std::function<void(std::vector<MenuItem>&)> walk = [&](std::vector<MenuItem>& items) {
			for (auto& item : items) {
				if (!item.Items.empty()) { walk(item.Items); continue; }
				KeyChord chord;
				if (item.Separator || item.Shortcut.empty() || !KeyChord::TryParse(item.Shortcut, chord)) continue;
				MenuItem* target = &item;
				shortcuts.Add(chord, [this, target] { if (m_Enabled && target->Enabled) Run(*target); }, item.Text);
			}
		};
		for (auto& menu : Menus) walk(menu.Items);
	}

	void MenuBar::Run(MenuItem& item, bool keepOpen) {
		if (m_ReadOnly) return;
		if (item.Checkable) item.Checked = !item.Checked;
		if (!keepOpen) {
			m_Path.clear();
			m_Context = nullptr;
			m_KeyRow = -1;
		}
		// The action may rebuild the menus, and with them this item.
		MenuItem chosen = item;
		if (chosen.Invoked) chosen.Invoked();
		if (Chosen) Chosen(chosen);
		Notify();
	}

	std::vector<MenuItem>* MenuBar::RootItems() {
		if (m_Path.empty()) return nullptr;
		if (m_Path[0] == -1) return m_Context;
		return m_Path[0] < int(Menus.size()) ? &Menus[size_t(m_Path[0])].Items : nullptr;
	}

	std::vector<MenuItem>* MenuBar::ItemsAt(int depth) {
		auto* items = RootItems();
		for (int d = 1; d <= depth && items; ++d) {
			if (d >= int(m_Path.size()) || m_Path[size_t(d)] < 0 || m_Path[size_t(d)] >= int(items->size())) return nullptr;
			items = &(*items)[size_t(m_Path[size_t(d)])].Items;
		}
		return items;
	}

	void MenuBar::Build(WidgetTree& tree, Key parent) {
		Widget bar = Make(Bar(), Kind::Row, parent);
		bar.Height = Height;
		bar.Padding = 4;
		bar.Gap = 0;
		bar.AlignY = .5f;
		bar.Background = Background;
		bar.Options = RootOptions();
		MakeGlass(bar, 1, false);
		tree.Add(bar, {}, Kit::Text("menuBar.name", "Menu bar"));
		if (!Logo.Empty()) {
			Widget lead = Make(m_First + 4, Kind::Row, Bar());
			lead.Width = LogoSize + 16;
			lead.Height = Height - 8;
			lead.AlignY = .5f;
			tree.Add(lead);
			Widget logo = MakeIcon(m_First + 5, m_First + 4, Logo, LogoSize, Logo.Colored ? 0xffffffffu : TextColor);
			logo.AlignX = logo.AlignY = .5f;
			tree.Add(logo, IconText(Logo));
		}
		const int count = std::min(int(Menus.size()), k_MaxMenus);
		for (int i = 0; i < count; ++i) {
			const bool open = !m_Path.empty() && m_Path[0] == i;
			Widget title = Make(TitleKey(i), Kind::Button, Bar());
			title.Width = -1;
			title.Height = Height - 8;
			title.Padding = 0;
			title.FontSize = FontSize;
			title.Radius = m_Round >= 1.5f ? (Height - 8) * .5f : 4 * m_Round;
			title.BorderWidth = -1;
			title.Background = open ? HighlightColor : k_Clear;
			title.Foreground = TextColor;
			title.Options = Menus[size_t(i)].Enabled ? 0u : uint32_t(Disabled);
			tree.Add(title, Menus[size_t(i)].Text, Menus[size_t(i)].Text);
		}
	}

	static float MenuPanelHeight(const MenuBar& bar, const std::vector<MenuItem>& items) {
		float height = 12;
		for (size_t i = 0; i < std::min<size_t>(items.size(), k_MaxItems); ++i) height += items[i].Separator ? 9.f : bar.RowHeight;
		return height;
	}

	void MenuBar::BuildPopup(WidgetTree& tree, Key overlay) {
		auto* items = RootItems();
		if (!items) return;
		const bool context = m_Path[0] == -1;
		// One popover holds every open menu, so moving between them keeps the input inside.
		Widget layer = Make(Layer(), Kind::Stack, overlay);
		layer.Options = Popover;
		layer.ZIndex = 3000;
		tree.Add(layer, {}, Kit::Text("menuBar.menus", "Menus"));
		// A clear surface under the menus: a press beside them closes them.
		Widget catcher = Make(Catcher(), Kind::Stack, Layer());
		catcher.Options = PointerEvents | ExcludeSemantics;
		tree.Add(catcher);
		const int count = context ? 0 : std::min(int(Menus.size()), k_MaxMenus);
		for (int i = 0; i < count; ++i) {
			// An invisible pointer surface over the title, not a button: a button's hover fill would cover the title text.
			Widget proxy = Make(TitleProxy(i), Kind::Box, Layer());
			proxy.X = m_TitleX[i];
			proxy.Y = m_BarBottom - Height + 4;
			proxy.Width = std::max(1.f, m_TitleWidth[i]);
			proxy.Height = Height - 8;
			proxy.Options = Menus[size_t(i)].Enabled ? uint32_t(PointerEvents) : uint32_t(Disabled);
			tree.Add(proxy, {}, Menus[size_t(i)].Text);
		}
		float x = context ? m_ContextX - m_OverlayX : m_TitleX[m_Path[0]];
		float y = context ? m_ContextY - m_OverlayY : m_BarBottom + 4;
		x = std::clamp(x, 0.f, std::max(0.f, m_OverlayWidth - MenuWidth));
		float direction = 1;
		for (int depth = 0; depth < int(m_Path.size()); ++depth) {
			const float height = MenuPanelHeight(*this, *items);
			y = std::clamp(y, 0.f, std::max(0.f, m_OverlayHeight - height));
			if (depth >= int(m_Path.size()) - k_VisiblePanels) BuildPanel(tree, depth, *items, x, y);
			if (depth + 1 >= int(m_Path.size())) break;
			const int open = m_Path[size_t(depth + 1)];
			if (open < 0 || open >= int(items->size()) || (*items)[size_t(open)].Items.empty()) break;
			// The submenu's top lines up with its item.
			float offset = 6;
			for (int i = 0; i < open; ++i) offset += RowOf((*items)[size_t(i)]);
			y += offset - 6;
			// Keep opening to the left after reaching the right edge, so ancestors stay accessible.
			if (x + (direction + 1) * MenuWidth > m_OverlayWidth) direction = -1;
			else if (x + direction * MenuWidth < 0) direction = 1;
			x = std::clamp(x + direction * MenuWidth, 0.f, std::max(0.f, m_OverlayWidth - MenuWidth));
			items = &(*items)[size_t(open)].Items;
		}
	}

	void MenuBar::BuildPanel(WidgetTree& tree, int depth, std::vector<MenuItem>& items, float x, float y) {
		const Key panel = Panel(depth);
		Widget column = Make(panel, Kind::Column, Layer());
		column.X = x;
		column.Y = y;
		column.Width = MenuWidth;
		column.Height = -1;
		column.Padding = 6;
		column.Radius = (m_Round >= 1.5f ? 12 : 5) * m_Round;
		column.Background = MenuBackground;
		column.BorderWidth = 1;
		column.BorderColor = BorderColor;
		column.ShadowColor = 0x00000060;
		column.ShadowBlur = 16;
		column.ShadowY = 4;
		column.ZIndex = 10 + depth;
		// Menus frost more than the bar so their rows stay readable over busy content.
		MakeGlass(column, 1.6f);
		// Menus fade and rise in, fade out when closed, and slide when the open one moves to another title.
		column.Options |= Animated;
		tree.Add(column, {}, depth > 0 ? Kit::Text("menuBar.submenu", "Submenu")
			: m_Path[0] >= 0 ? std::string_view(Menus[size_t(m_Path[0])].Text) : Kit::Text("menuBar.menu", "Menu"));
		const int open = depth + 1 < int(m_Path.size()) ? m_Path[size_t(depth + 1)] : -1;
		const bool deepest = depth + 1 == int(m_Path.size());
		for (int i = 0; i < std::min(int(items.size()), k_MaxItems); ++i) {
			const MenuItem& item = items[size_t(i)];
			const Key row = EntryKey(depth, i);
			if (item.Separator) {
				Widget gap = Make(row, Kind::Stack, panel);
				gap.Height = 9;
				tree.Add(gap);
				Widget line = Make(row + 1, Kind::Box, row);
				line.Height = 1;
				line.AlignY = .5f;
				line.X = 8;
				line.Width = MenuWidth - 28;
				line.Background = LineColor;
				tree.Add(line);
				continue;
			}
			const bool submenu = !item.Items.empty();
			const bool lit = i == open || (deepest && i == m_KeyRow);
			const uint32_t ink = item.Enabled ? TextColor : MutedTextColor;
			Widget button = Make(row, Kind::Button, panel);
			button.Height = RowHeight;
			button.Padding = 0;
			button.Radius = m_Round >= 1.5f ? RowHeight * .5f : 3 * m_Round;
			button.BorderWidth = -1;
			button.Background = lit ? HighlightColor : k_Clear;
			// Disabled items stay hit targets, so a click on one keeps the menu open instead of closing it.
			button.Accent = item.Enabled ? 0u : k_Quiet;
			tree.Add(button, {}, item.Text, item.Tooltip);
			if (!item.Glyph.Empty()) {
				Widget icon = MakeIcon(row + 1, row, item.Glyph, 15, item.Enabled ? Mix(MutedTextColor, TextColor, .5f) : Fade(MutedTextColor, 0x90));
				icon.X = 9;
				icon.AlignY = .5f;
				tree.Add(icon, IconText(item.Glyph));
			}
			Widget text = Make(row + 2, Kind::Text, row);
			text.X = 34;
			text.Width = MenuWidth - 34 - 12 - (item.Shortcut.empty() || item.Checked ? 24.f : 74.f);
			text.Height = RowHeight;
			text.AlignY = .5f;
			text.FontSize = FontSize;
			text.Foreground = ink;
			text.Align = TextAlign::Left;
			text.Overflow = TextOverflow::Ellipsis;
			text.Options = ExcludeSemantics;
			tree.Add(text, item.Text);
			if (submenu) {
				Widget arrow = Make(row + 3, Kind::Path, row);
				arrow.Width = arrow.Height = 10;
				arrow.AlignX = 1;
				arrow.AlignY = .5f;
				arrow.X = -12;
				arrow.Fit = ImageFit::Contain;
				arrow.BorderWidth = 2;
				arrow.BorderColor = MutedTextColor;
				arrow.Options = ExcludeSemantics;
				tree.Add(arrow, "M0 0M10 10M3 1L7 5L3 9");
			} else if (item.Checked) {
				// The tick sits at the right end, as in desktop editors; the icon keeps its place on the left.
				Widget check = Make(row + 3, Kind::Path, row);
				check.Width = check.Height = 14;
				check.AlignX = 1;
				check.AlignY = .5f;
				check.X = -12;
				check.Fit = ImageFit::Contain;
				check.BorderWidth = 2.2f;
				check.BorderColor = ink;
				check.Options = ExcludeSemantics;
				tree.Add(check, "M0 0M14 14M2 7.5L5.5 11L12 3.5");
			} else if (!item.Shortcut.empty()) {
				Widget keys = Make(row + 3, Kind::Text, row);
				keys.Width = 70;
				keys.Height = RowHeight;
				keys.AlignX = 1;
				keys.AlignY = .5f;
				keys.X = -12;
				keys.FontSize = FontSize * .9f;
				keys.Foreground = MutedTextColor;
				keys.Align = TextAlign::Right;
				keys.Options = ExcludeSemantics;
				tree.Add(keys, item.Shortcut);
			}
		}
	}

	bool MenuBar::Locate(Key id, int& depth, int& index) const {
		depth = index = -1;
		if (id < EntryKey(0, 0) || id >= m_First + k_Range) return false;
		const int first = std::max(0, int(m_Path.size()) - k_VisiblePanels);
		for (depth = first; depth < int(m_Path.size()); ++depth) {
			const Key start = EntryKey(depth, 0);
			if (id < start || id >= EntryKey(depth, k_MaxItems)) continue;
			index = int((id - start) / 4);
			return id == EntryKey(depth, index);
		}
		return false;
	}

	void MenuBar::Update(Document& document, float dt) {
		m_Clock += dt;
		const bool moved = Measure(document);
		if (m_Path.empty()) { m_LastHover = 0; if (moved) Notify(); return; }
		const Key hover = document.Hovered();
		if (hover == m_LastHover && !moved) return;
		m_LastHover = hover;
		bool changed = moved;
		const int count = m_Path[0] == -1 ? 0 : std::min(int(Menus.size()), k_MaxMenus);
		int depth, index;
		if (hover >= TitleProxy(0) && hover < TitleProxy(count)) {
			const int menu = int(hover - TitleProxy(0));
			if (m_Path[0] != menu && Menus[size_t(menu)].Enabled) {
				m_Path.assign(1, menu);
				m_KeyRow = -1;
				changed = true;
				m_HoverSwitched = m_Clock;
			}
		} else if (Locate(hover, depth, index)) {
			auto* items = ItemsAt(depth);
			if (items && index < int(items->size()) && !(*items)[size_t(index)].Separator) {
				// Over an item: its submenu opens, deeper ones close.
				const size_t keep = size_t(depth + 1);
				const MenuItem& item = (*items)[size_t(index)];
				const bool opens = !item.Items.empty() && item.Enabled;
				if (m_Path.size() > keep && (!opens || m_Path[keep] != index)) { m_Path.resize(keep); changed = true; }
				if (opens && m_Path.size() == keep) { m_Path.push_back(index); changed = true; }
				if (m_KeyRow != -1) { m_KeyRow = -1; changed = true; }
			}
		}
		if (changed) Notify();
	}

	bool MenuBar::Measure(Document& document) {
		bool changed = false;
		const float oldBottom = m_BarBottom;
		Rect area;
		if (!m_Path.empty() && document.GetBounds(Layer(), area)) {
			changed |= area.X != m_OverlayX || area.Y != m_OverlayY || area.Width != m_OverlayWidth || area.Height != m_OverlayHeight;
			m_OverlayX = area.X; m_OverlayY = area.Y; m_OverlayWidth = area.Width; m_OverlayHeight = area.Height;
		}
		Rect bar;
		if (document.GetBounds(Bar(), bar)) m_BarBottom = bar.Y + bar.Height - m_OverlayY;
		changed |= m_BarBottom != oldBottom;
		const int count = std::min(int(Menus.size()), k_MaxMenus);
		for (int i = 0; i < count; ++i) {
			Rect title;
			if (!document.GetBounds(TitleKey(i), title)) continue;
			const float x = title.X - m_OverlayX;
			changed |= x != m_TitleX[i] || title.Width != m_TitleWidth[i];
			m_TitleX[i] = x;
			m_TitleWidth[i] = title.Width;
		}
		return changed && !m_Path.empty();
	}

	bool MenuBar::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		const int count = std::min(int(Menus.size()), k_MaxMenus);
		if ((e.Type == EventType::Cancel && e.Id == Layer()) || (e.Type == EventType::PointerDown && e.Id == Catcher())) { Close(); return true; }
		// Title proxies are pointer surfaces: their release stands for a click.
		const bool proxy = e.Id >= TitleProxy(0) && e.Id < TitleProxy(count);
		if (e.Type != EventType::Click && !(proxy && e.Type == EventType::PointerUp)) return true;
		if ((e.Id >= TitleKey(0) && e.Id < TitleKey(count)) || proxy) {
			const int menu = int(e.Id >= TitleProxy(0) ? e.Id - TitleProxy(0) : e.Id - TitleKey(0));
			Measure(document);
			// The click that follows a hover switch keeps the menu open.
			const bool justSwitched = m_Clock - m_HoverSwitched < .6;
			m_HoverSwitched = -1;
			if (m_Path.empty() || m_Path[0] != menu) Open(menu);
			else if (!justSwitched) Close();
			return true;
		}
		int depth, index;
		if (!Locate(e.Id, depth, index)) return true;
		auto* items = ItemsAt(depth);
		if (!items || index >= int(items->size())) return true;
		MenuItem& item = (*items)[size_t(index)];
		if (!item.Enabled || item.Separator) return true;
		if (!item.Items.empty()) {
			// Clicks open submenus too, for touch screens.
			m_Path.resize(size_t(depth + 1));
			m_Path.push_back(index);
			Notify();
			return true;
		}
		// A switch stays open so several can be flipped in a row, as in desktop menus with check marks.
		Run(item, item.Checkable);
		return true;
	}

	bool MenuBar::HandleKeys(Document&, const Keys& keys) {
		if (m_Path.empty() || !m_Enabled) return false;
		if (keys.WasPressed(KeyCode::Escape)) {
			if (m_Path.size() > 1) { m_Path.pop_back(); m_KeyRow = -1; Notify(); }
			else Close();
			return true;
		}
		const int depth = int(m_Path.size()) - 1;
		auto* items = ItemsAt(depth);
		if (!items || items->empty()) return false;
		const int count = std::min(int(items->size()), k_MaxItems);
		auto selectable = [](const MenuItem& item) { return !item.Separator && item.Enabled; };
		auto step = [&](int direction) {
			int row = m_KeyRow;
			for (int tries = 0; tries < count; ++tries) {
				row = row < 0 ? (direction > 0 ? 0 : count - 1) : (row + direction + count) % count;
				if (selectable((*items)[size_t(row)])) { m_KeyRow = row; break; }
			}
			Notify();
		};
		auto enter = [&](const MenuItem& item) {
			m_Path.push_back(m_KeyRow);
			const auto first = std::find_if(item.Items.begin(), item.Items.end(), selectable);
			m_KeyRow = first == item.Items.end() ? -1 : int(first - item.Items.begin());
			Notify();
		};
		if (keys.WasPressed(KeyCode::Down)) { step(1); return true; }
		if (keys.WasPressed(KeyCode::Up)) { step(-1); return true; }
		if (keys.WasPressed(KeyCode::Right) && m_KeyRow >= 0 && m_KeyRow < count && !(*items)[size_t(m_KeyRow)].Items.empty()
			&& selectable((*items)[size_t(m_KeyRow)])) {
			enter((*items)[size_t(m_KeyRow)]);
			return true;
		}
		if (keys.WasPressed(KeyCode::Left) && m_Path.size() > 1) {
			m_KeyRow = m_Path.back();
			m_Path.pop_back();
			Notify();
			return true;
		}
		if ((keys.WasPressed(KeyCode::Enter) || keys.WasPressed(KeyCode::KpEnter)) && m_KeyRow >= 0 && m_KeyRow < count) {
			MenuItem& item = (*items)[size_t(m_KeyRow)];
			if (!selectable(item)) return true;
			if (!item.Items.empty()) enter(item);
			else Run(item, item.Checkable);
			return true;
		}
		return false;
	}

	ContextMenu::ContextMenu(Key first) : Control(first, k_Range), m_Menu(first) {
		m_Menu.Changed = [this] { Notify(); };
		m_Menu.Chosen = [this](MenuItem& item) { if (Chosen) Chosen(item); };
	}

	void ContextMenu::Open(float x, float y) { m_Menu.OpenAt(&Items, x, y); }
}

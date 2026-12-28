#include "KitInternal.hpp"

namespace Funke::UI::Kit {
	using namespace Detail;

	namespace {
		constexpr double k_DoubleClick = .4;
		constexpr size_t k_MaxLogRows = size_t(1) << 20;

		void AppendClock(std::string& out, double seconds) {
			if (!(seconds >= 0)) seconds = 0;
			const auto total = uint64_t(seconds);
			const unsigned h = unsigned(total / 3600 % 24), m = unsigned(total / 60 % 60), s = unsigned(total % 60);
			char buffer[16];
			buffer[0] = char('0' + h / 10); buffer[1] = char('0' + h % 10); buffer[2] = ':';
			buffer[3] = char('0' + m / 10); buffer[4] = char('0' + m % 10); buffer[5] = ':';
			buffer[6] = char('0' + s / 10); buffer[7] = char('0' + s % 10);
			out.append(buffer, 8);
		}
	}

	// ---- log ----

	LogList::LogList(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void LogList::Apply(const Palette& p) {
		ApplyGlass(p);
		Background = p.PanelFill();
		AltRowColor = p.IsDark ? 0xffffff06 : 0x00000008;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		SelectionColor = Fade(p.Accent, 0x38);
		InfoColor = p.Text;
		WarningColor = p.Warning;
		ErrorColor = p.Error;
		LineColor = p.Line;
		FieldColor = p.FieldFill();
		Notify();
	}

	bool LogList::Passes(size_t entry) const {
		const LogEntry& e = m_Entries[entry];
		if (!EditorLayout && Collapse && e.Count == 0) return false;
		if ((e.Level == LogLevel::Info && !ShowInfo) || (e.Level == LogLevel::Warning && !ShowWarnings) || (e.Level == LogLevel::Error && !ShowErrors)) return false;
		return m_Filter.empty() || FindNoCase(e.Message, m_Filter) != std::string_view::npos || FindNoCase(e.Source, m_Filter) != std::string_view::npos;
	}

	void LogList::AppendVisible(size_t index) {
		if (!Passes(index) || m_Visible.size() >= k_MaxLogRows) return;
		if (EditorLayout) {
			m_Matches.push_back(index);
			auto& e = m_Entries[index];
			e.Count = 1;
			if (Collapse && !m_Visible.empty()) {
				auto& last = m_Entries[m_Visible.back()];
				if (last.Level == e.Level && last.Source == e.Source && last.Message == e.Message
					&& last.SourceFile == e.SourceFile && last.SourceLine == e.SourceLine) {
					++last.Count;
					e.Count = 0;
					return;
				}
			}
		}
		m_Visible.push_back(index);
	}

	void LogList::Refilter() {
		m_Visible.clear();
		m_Matches.clear();
		for (size_t i = 0; i < m_Entries.size(); ++i) AppendVisible(i);
		m_FirstShown = -1;
		Notify();
	}

	void LogList::Fold(LogEntry& entry, size_t index) {
		m_KeyScratch.clear();
		m_KeyScratch += char('0' + int(entry.Level));
		m_KeyScratch += entry.Source;
		m_KeyScratch += '\x1f';
		m_KeyScratch += entry.SourceFile;
		m_KeyScratch += ':';
		m_KeyScratch += std::to_string(entry.SourceLine);
		m_KeyScratch += '\x1f';
		m_KeyScratch += entry.Message;
		const auto [it, added] = m_Folded.try_emplace(m_KeyScratch, index);
		entry.Count = added ? 1 : 0;
		if (!added) ++m_Entries[it->second].Count;
	}

	void LogList::Add(LogLevel level, std::string_view message, std::string_view source, double time,
		std::string_view sourceFile, int sourceLine) {
		LogEntry entry{ level, std::string(message), std::string(source), time, 1, std::string(sourceFile), sourceLine };
		const size_t index = m_Entries.size();
		if (!EditorLayout) Fold(entry, index);
		m_Entries.push_back(std::move(entry));
		++m_Counts[size_t(level)];
		AppendVisible(index);
		if (m_Entries.size() > std::max<size_t>(MaxEntries, 16)) Trim();
		Notify();
	}

	void LogList::Trim() {
		// Drops the oldest tenth at once, so trimming stays rare.
		const size_t drop = m_Entries.size() - MaxEntries * 9 / 10;
		m_Entries.erase(m_Entries.begin(), m_Entries.begin() + ptrdiff_t(drop));
		m_SelectedEntry = m_SelectedEntry >= int(drop) ? m_SelectedEntry - int(drop) : -1;
		m_LastClickEntry = -1;
		m_Folded.clear();
		m_Counts[0] = m_Counts[1] = m_Counts[2] = 0;
		for (size_t i = 0; i < m_Entries.size(); ++i) {
			LogEntry& e = m_Entries[i];
			++m_Counts[size_t(e.Level)];
			if (!EditorLayout) Fold(e, i);
		}
		Refilter();
	}

	void LogList::Clear() {
		m_Entries.clear();
		m_Visible.clear();
		m_Matches.clear();
		m_Reveal = false;
		m_LastClickEntry = -1;
		m_Folded.clear();
		m_Counts[0] = m_Counts[1] = m_Counts[2] = 0;
		m_SelectedEntry = -1;
		m_Offset = 0;
		m_AtBottom = true;
		m_ScrollPending = true;
		Notify();
	}

	void LogList::SetFilter(std::string_view filter) {
		if (m_Filter == filter) return;
		m_Filter = filter;
		Refilter();
	}

	void LogList::SetAutoScroll(bool follow) {
		AutoScroll = follow;
		if (follow) m_AtBottom = true;
		Notify();
	}

	void LogList::RevealSelection() {
		m_Reveal = true;
		Notify();
	}

	void LogList::SetCollapse(bool collapse) {
		if (Collapse == collapse) return;
		Collapse = collapse;
		Refilter();
	}

	void LogList::SetLevelShown(LogLevel level, bool shown) {
		bool& flag = level == LogLevel::Info ? ShowInfo : level == LogLevel::Warning ? ShowWarnings : ShowErrors;
		if (flag == shown) return;
		flag = shown;
		Refilter();
	}

	void LogList::Build(WidgetTree& tree, Key parent) {
		Widget root = Make(m_First, Kind::Column, parent);
		root.Background = Background;
		root.Options = RootOptions();
		tree.Add(root, {}, Kit::Text("log.name", "Log"));
		if (EditorLayout) BuildEditorToolbar(tree);
		else {
		Widget bar = Make(m_First + 2, Kind::Row, m_First);
		bar.Height = ToolbarHeight;
		bar.Padding = 6;
		bar.Gap = 6;
		bar.AlignY = .5f;
		tree.Add(bar);
		auto button = [&](Key key, std::string_view text, bool on, std::string_view tip) {
			Widget b = Make(key, Kind::Button, m_First + 2);
			b.Width = -1;
			b.Height = ToolbarHeight - 10;
			b.AlignY = .5f;
			b.Padding = std::min(12.f, ToolbarHeight * .25f);
			b.Radius = m_Round >= 1.5f ? (ToolbarHeight - 10) * .5f : 8 * m_Round;
			b.FontSize = FontSize;
			b.BorderWidth = -1;
			b.Background = on ? Fade(AccentColor, 0x52) : FieldColor;
			b.Foreground = TextColor;
			tree.Add(b, text, {}, tip);
		};
		button(ClearKey(), Kit::Text("log.clear", "Clear"), false, Kit::Text("log.clearTip", "Clear messages"));
		button(CollapseKey(), Kit::Text("log.collapse", "Collapse"), Collapse, Kit::Text("log.collapseTip", "Show identical messages once"));
		Widget filter = Make(FilterKey(), Kind::TextField, m_First + 2);
		filter.MinWidth = 60;
		filter.Height = ToolbarHeight - 10;
		filter.AlignY = .5f;
		filter.FontSize = FontSize;
		filter.Padding = 10;
		filter.Radius = m_Round >= 1.5f ? (ToolbarHeight - 10) * .5f : 8 * m_Round;
		filter.Background = FieldColor;
		filter.Foreground = TextColor;
		filter.BorderWidth = -1;
		filter.MaxLength = 256;
		tree.Add(filter, m_Filter, Kit::Text("log.filter", "Filter"), Kit::Text("log.filterHint", "Filter..."));
		static constexpr LogLevel k_Levels[] = { LogLevel::Info, LogLevel::Warning, LogLevel::Error };
		for (LogLevel level : k_Levels) {
			const bool shown = level == LogLevel::Info ? ShowInfo : level == LogLevel::Warning ? ShowWarnings : ShowErrors;
			const Key key = LevelKey(level);
			Widget b = Make(key, Kind::Button, m_First + 2);
			b.Width = -1;
			b.Height = ToolbarHeight - 10;
			b.AlignY = .5f;
			b.Padding = 0;
			b.Radius = m_Round >= 1.5f ? (ToolbarHeight - 10) * .5f : 8 * m_Round;
			b.BorderWidth = -1;
			b.Background = shown ? Fade(AccentColor, 0x42) : FieldColor;
			const std::string_view name = level == LogLevel::Info ? Kit::Text("log.info", "Messages") : level == LogLevel::Warning
				? Kit::Text("log.warnings", "Warnings") : Kit::Text("log.errors", "Errors");
			tree.Add(b, {}, name, name);
			Widget row = Make(key + 1, Kind::Row, key);
			row.Width = -1;
			row.Gap = 4;
			row.AlignY = .5f;
			row.Height = ToolbarHeight - 10;
			tree.Add(row);
			Widget pad = Make(key + 3, Kind::Spacer, key + 1);
			pad.Width = std::min(10.f, ToolbarHeight * .2f);
			tree.Add(pad);
			const uint32_t color = level == LogLevel::Error ? ErrorColor : level == LogLevel::Warning ? WarningColor : InfoColor;
			const Icon glyph = LevelIcons[size_t(level)];
			// A colored icon keeps its colors and only fades when the level is hidden.
			AddIcon(tree, key + 2, key + 1, glyph, std::min(20.f, ToolbarHeight - 18), glyph.Colored ? (shown ? 0xffffffffu : 0xffffff59u) : shown ? color : MutedTextColor);
			Widget count = Make(m_First + 40 + Key(level), Kind::Text, key + 1);
			count.Width = -1;
			count.AlignY = .5f;
			count.FontSize = FontSize;
			count.Foreground = shown ? TextColor : MutedTextColor;
			count.Options = ExcludeSemantics;
			const size_t n = m_Counts[size_t(level)];
			tree.Add(count, n > 999 ? std::string("999+") : std::to_string(n));
			Widget tail = Make(m_First + 44 + Key(level), Kind::Spacer, key + 1);
			tail.Width = std::min(10.f, ToolbarHeight * .2f);
			tree.Add(tail);
		}
		}
		Widget line = Make(m_First + 3, Kind::Box, m_First);
		line.Height = 1;
		line.Background = LineColor;
		tree.Add(line);
		Widget body = Make(m_First + 5, Kind::Stack, m_First);
		tree.Add(body);
		if (EditorLayout) {
			// The footer is added after the body, so it stays at the bottom of the column.
			Widget foot = Make(m_First + 52, Kind::Row, m_First);
			foot.Height = std::round(FontSize * 1.7f);
			foot.Padding = 2;
			foot.Gap = 6;
			foot.AlignY = .5f;
			foot.ZIndex = 1;
			tree.Add(foot);
			Widget footLead = Make(m_First + 59, Kind::Spacer, m_First + 52);
			footLead.Width = 2;
			tree.Add(footLead);
			Widget count = Make(m_First + 53, Kind::Text, m_First + 52);
			count.AlignY = .5f;
			count.FontSize = FontSize * .92f;
			count.Align = TextAlign::Left;
			count.Foreground = MutedTextColor;
			m_KeyScratch = std::to_string(m_Matches.size());
			m_KeyScratch += m_Matches.size() == 1 ? " message" : " messages";
			if (Collapse) m_KeyScratch += " / " + std::to_string(m_Visible.size()) + (m_Visible.size() == 1 ? " row" : " rows");
			tree.Add(count, m_KeyScratch);
		}
		if (m_Visible.empty()) {
			Widget empty = Make(m_First + 6, Kind::Text, m_First + 5);
			empty.Width = empty.Height = -1;
			empty.AlignX = .5f;
			empty.Y = 16;
			empty.FontSize = FontSize;
			empty.Foreground = MutedTextColor;
			tree.Add(empty, m_Entries.empty() ? Kit::Text("log.empty", "No messages") : Kit::Text("log.noMatch", "No messages match the filter"));
			return;
		}
		const size_t count = m_Visible.size();
		// The list shows whole rows: a viewport cut to a row multiple keeps the top row whole while following the end.
		const float view = m_Viewport < RowHeight ? m_Viewport : std::floor(m_Viewport / RowHeight) * RowHeight;
		const float limit = std::max(0.f, float(count) * RowHeight - view);
		if (AutoScroll && m_AtBottom) { m_Offset = limit; m_ScrollPending = true; }
		if (m_Reveal && m_SelectedEntry >= 0) {
			const auto it = std::upper_bound(m_Visible.begin(), m_Visible.end(), size_t(m_SelectedEntry));
			if (it != m_Visible.begin()) {
				const float top = float(it - m_Visible.begin() - 1) * RowHeight;
				m_Offset = std::clamp(m_Offset, top + std::min(RowHeight, view) - view, top);
				m_ScrollPending = true;
			}
			m_Reveal = false;
		}
		m_Offset = std::clamp(m_Offset, 0.f, limit);
		m_FirstShown = int(m_Offset / RowHeight);
		Widget scroll = Make(ScrollKey(), Kind::Scroll, m_First + 5);
		scroll.Height = view;
		tree.VirtualList(scroll, m_First + 4, RowKey(0), uint32_t(count), RowHeight, m_Offset, [&](WidgetTree& ui, uint32_t i, Widget row) {
			const size_t index = m_Visible[i];
			const LogEntry& e = m_Entries[index];
			const bool chosen = int(index) == m_SelectedEntry;
			row.Type = Kind::Button;
			row.Padding = 0;
			row.BorderWidth = -1;
			row.Radius = -1;
			row.Background = chosen ? SelectionColor : (i % 2) && !EditorLayout ? AltRowColor : k_Clear;
			row.Options = chosen ? uint32_t(Selected) : 0u;
			std::string_view hint = EditorLayout ? std::string_view(e.Message) : std::string_view{};
			if (hint.size() > 2048) {
				size_t end = 2048;
				while (end > 0 && (uint8_t(hint[end]) & 0xc0) == 0x80) --end;
				hint = hint.substr(0, end);
			}
			ui.Add(row, {}, e.Message, hint);
			const Key line = PartKey(i, 0);
			Widget content = Make(line, Kind::Row, row.Id);
			content.WidthPercent = content.HeightPercent = 100;
			content.Gap = 8;
			content.Padding = EditorLayout ? 3.f : 6.f;
			ui.Add(content);
			const uint32_t color = e.Level == LogLevel::Error ? ErrorColor : e.Level == LogLevel::Warning ? WarningColor : InfoColor;
			Widget lead = Make(PartKey(i, 7), Kind::Spacer, line);
			lead.Width = 4;
			ui.Add(lead);
			if (EditorLayout) {
				const Icon glyph = LevelIcons[size_t(e.Level)];
				Widget icon = MakeIcon(PartKey(i, 1), line, glyph, std::min(RowHeight - 5, std::round(FontSize * 1.7f)), e.Level == LogLevel::Info ? MutedTextColor : color);
				icon.Height = FontSize * 1.3f + 6;
				icon.AlignY = 0;
				icon.Fit = ImageFit::Contain;
				ui.Add(icon, IconText(glyph));
			} else AddIcon(ui, PartKey(i, 1), line, LevelIcons[size_t(e.Level)], std::min(20.f, FontSize + 2),
				e.Level == LogLevel::Info ? MutedTextColor : color);
			Widget message = Make(PartKey(i, 2), Kind::Text, line);
			message.Height = EditorLayout ? RowHeight - 4 : RowHeight - 12;
			message.AlignY = .5f;
			message.FontSize = FontSize;
			// Rows too short for two lines show one, cut with an ellipsis (the full text is the row's name and tooltip).
			message.Overflow = RowHeight < FontSize * 2.6f ? TextOverflow::Ellipsis : TextOverflow::Wrap;
			message.Align = TextAlign::Left;
			// The icon carries the level; colored paragraphs are hard to read.
			message.Foreground = EditorLayout || e.Level == LogLevel::Info ? TextColor : color;
			message.Options = ExcludeSemantics;
			ui.Add(message, e.Message);
			if (Collapse && e.Count > 1) {
				Widget badge = Make(PartKey(i, 3), Kind::Text, line);
				badge.Width = -1;
				badge.MinWidth = 30;
				badge.Height = 24;
				badge.AlignY = .5f;
				badge.Padding = 8;
				badge.Radius = 12;
				badge.FontSize = FontSize * .9f;
				badge.Align = TextAlign::Center;
				badge.Background = FieldColor;
				badge.Foreground = TextColor;
				badge.Options = ExcludeSemantics;
				ui.Add(badge, e.Count > 9999 ? std::string("9999+") : std::to_string(e.Count));
			}
			Widget source = Make(PartKey(i, 4), Kind::Text, line);
			source.Width = 96;
			source.AlignY = .5f;
			if (EditorLayout) {
				// Source and time sit on the message's first line, the source right-aligned against the time.
				source.Width = -1;
				source.MaxWidth = 140;
				source.Height = FontSize * 1.3f + 6;
				source.AlignY = 0;
				source.Align = TextAlign::Right;
			}
			source.FontSize = FontSize * .92f;
			source.Overflow = TextOverflow::Ellipsis;
			source.Align = TextAlign::Left;
			source.Foreground = MutedTextColor;
			source.Options = ExcludeSemantics;
			// In a narrow panel the message needs the room; the entry's details name the source.
			if (!EditorLayout || !m_ShortToolbar) ui.Add(source, e.Source);
			Widget time = Make(PartKey(i, 5), Kind::Text, line);
			time.Width = EditorLayout ? 58.f : 70.f;
			time.AlignY = .5f;
			if (EditorLayout) {
				time.Height = FontSize * 1.3f + 6;
				time.AlignY = 0;
			}
			time.FontSize = FontSize * .92f;
			time.Align = TextAlign::Right;
			time.Foreground = MutedTextColor;
			time.Options = ExcludeSemantics;
			m_KeyScratch.clear();
			AppendClock(m_KeyScratch, e.Time);
			ui.Add(time, m_KeyScratch);
			Widget tail = Make(PartKey(i, 6), Kind::Spacer, line);
			tail.Width = 4;
			ui.Add(tail);
		});
	}

	void LogList::Update(Document& document, float dt) {
		m_Clock += dt;
		Rect body;
		if (document.GetBounds(m_First + 5, body) && body.Height > 0) {
			// The More menu also offers the level filters and both toggles.
			const bool compact = EditorLayout && MoreRequested && body.Width < 42 * FontSize;
			const bool minimal = compact && body.Width < 22 * FontSize;
			if (std::abs(body.Height - m_Viewport) > .5f || compact != m_ShortToolbar || minimal != m_MinimalToolbar) {
				m_ShortToolbar = compact;
				m_MinimalToolbar = minimal;
				m_Viewport = body.Height;
				Notify();
			}
		}
		Rect scroll;
		if (m_ScrollPending && document.GetBounds(ScrollKey(), scroll)) {
			m_ScrollPending = false;
			document.SetScroll(ScrollKey(), m_Offset);
		}
	}

	bool LogList::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		if (e.Type == EventType::ContextMenu) {
			size_t row = m_Visible.size();
			if (e.Id >= RowKey(0) && e.Id < RowKey(m_Visible.size())) row = size_t(e.Id - RowKey(0));
			else if (e.Id >= PartKey(0, 0) && e.Id < PartKey(m_Visible.size(), 0)) row = size_t((e.Id - PartKey(0, 0)) / 8);
			if (row < m_Visible.size()) {
				m_LastClickEntry = -1;
				m_SelectedEntry = int(m_Visible[row]);
				Notify();
				if (EntryContextMenu) EntryContextMenu(m_Visible[row], e.X, e.Y);
			}
			return true;
		}
		if (e.Type == EventType::Click) {
			if (e.Id == ClearKey()) { Clear(); return true; }
			if (e.Id == CollapseKey()) { SetCollapse(!Collapse); return true; }
			if (e.Id == AutoScrollKey()) {
				SetAutoScroll(!AutoScroll);
				return true;
			}
			if (e.Id == MoreKey()) {
				Rect b;
				if (MoreRequested && document.GetBounds(e.Id, b)) MoreRequested(b.X, b.Y + b.Height);
				return true;
			}
			for (LogLevel level : { LogLevel::Info, LogLevel::Warning, LogLevel::Error })
				if (e.Id == LevelKey(level)) {
					const bool shown = level == LogLevel::Info ? ShowInfo : level == LogLevel::Warning ? ShowWarnings : ShowErrors;
					SetLevelShown(level, !shown);
					return true;
				}
			if (e.Id >= RowKey(0) && e.Id < RowKey(m_Visible.size())) {
				const int row = int(e.Id - RowKey(0));
				const size_t entry = m_Visible[size_t(row)];
				const bool twice = m_LastClickEntry == int(entry) && m_Clock - m_LastClickTime < k_DoubleClick;
				m_LastClickEntry = twice ? -1 : int(entry);
				m_LastClickTime = m_Clock;
				m_SelectedEntry = int(entry);
				if (EditorLayout && size_t(row + 1) < m_Visible.size()) AutoScroll = false;
				if (EntrySelected) EntrySelected(entry);
				if (twice && EntryActivated) EntryActivated(entry);
				Notify();
			}
			return true;
		}
		if (e.Id == FilterKey() && e.Type == EventType::Edited) {
			std::string_view text;
			if (document.GetText(e.Id, text)) SetFilter(text);
			return true;
		}
		if (e.Id == ScrollKey() && e.Type == EventType::Scroll) {
			m_Offset = e.Value;
			ScrollMetrics metrics;
			if (document.GetScroll(ScrollKey(), metrics)) {
				m_AtBottom = m_Offset >= metrics.Limit - 1;
				if (EditorLayout && AutoScroll && !m_AtBottom) SetAutoScroll(false);
			}
			if (int(m_Offset / RowHeight) != m_FirstShown) Notify();
			return true;
		}
		return true;
	}

	void LogList::BuildEditorToolbar(WidgetTree& tree) {
		const float h = ToolbarHeight - 10;
		const float radius = m_Round >= 1.5f ? h * .5f : 4 * m_Round;
		Widget bar = Make(m_First + 2, Kind::Row, m_First);
		bar.Height = ToolbarHeight;
		bar.Padding = 5;
		bar.Gap = 2;
		bar.AlignY = .5f;
		tree.Add(bar);
		// The filter: a field with a magnifier laid over its left end.
		// The filter gives way first in a narrow panel, so the toggles stay whole.
		Widget box = Make(m_First + 51, Kind::Row, m_First + 2);
		box.Style = FieldFrame;
		box.MaxWidth = FilterWidth;
		box.MinWidth = 80;
		box.Height = h;
		box.AlignY = .5f;
		box.Gap = 2;
		box.Radius = radius;
		box.Background = FieldColor;
		if (m_Round < 1.5f) { box.BorderWidth = 1; box.BorderColor = LineColor; }
		tree.Add(box);
		Widget lead = Make(m_First + 58, Kind::Spacer, m_First + 51);
		lead.Width = 8;
		tree.Add(lead);
		Widget glass = MakeIcon(m_First + 54, m_First + 51, SearchIcon, FontSize * .95f, MutedTextColor, 2);
		glass.AlignY = .5f;
		tree.Add(glass, IconText(SearchIcon));
		Widget filter = Make(FilterKey(), Kind::TextField, m_First + 51);
		filter.Height = h;
		filter.AlignY = .5f;
		filter.FontSize = FontSize;
		filter.Padding = 4;
		filter.Background = k_Clear;
		filter.Foreground = TextColor;
		filter.BorderWidth = -1;
		filter.MaxLength = 256;
		tree.Add(filter, m_Filter, Kit::Text("log.filter", "Filter"), Kit::Text("log.filterMessages", "Filter messages..."));
		if (!m_MinimalToolbar) {
			Widget gap = Make(m_First + 55, Kind::Spacer, m_First + 2);
			gap.Width = 8;
			tree.Add(gap);
			static constexpr LogLevel k_Levels[] = { LogLevel::Info, LogLevel::Warning, LogLevel::Error };
			for (LogLevel level : k_Levels) {
				const bool shown = level == LogLevel::Info ? ShowInfo : level == LogLevel::Warning ? ShowWarnings : ShowErrors;
				const Key key = LevelKey(level);
				Widget b = Make(key, Kind::Button, m_First + 2);
				b.Width = -1;
				b.Height = h;
				b.AlignY = .5f;
				b.Padding = 0;
				b.Radius = radius;
				b.BorderWidth = -1;
				b.Background = k_Clear;
				const std::string_view name = level == LogLevel::Info ? Kit::Text("log.info", "Messages") : level == LogLevel::Warning
					? Kit::Text("log.warnings", "Warnings") : Kit::Text("log.errors", "Errors");
				tree.Add(b, {}, name, name);
				Widget row = Make(key + 1, Kind::Row, key);
				row.Width = -1;
				row.Gap = m_ShortToolbar ? 2.f : 6.f;
				row.AlignY = .5f;
				row.Height = h;
				tree.Add(row);
				Widget pad = Make(key + 3, Kind::Spacer, key + 1);
				pad.Width = m_ShortToolbar ? 2.f : 6.f;
				tree.Add(pad);
				const uint32_t color = level == LogLevel::Error ? ErrorColor : level == LogLevel::Warning ? WarningColor : InfoColor;
				const Icon glyph = LevelIcons[size_t(level)];
				const bool any = shown && m_Counts[size_t(level)];
				AddIcon(tree, key + 2, key + 1, glyph, FontSize + 2, glyph.Colored ? (any ? 0xffffffffu : 0xffffff59u) : any ? color : MutedTextColor);
				Widget count = Make(m_First + 40 + Key(level), Kind::Text, key + 1);
				count.Width = -1;
				count.AlignY = .5f;
				count.FontSize = FontSize * .92f;
				count.Foreground = any ? TextColor : MutedTextColor;
				count.Options = ExcludeSemantics;
				const size_t n = m_Counts[size_t(level)];
				tree.Add(count, n > 999 ? std::string("999+") : std::to_string(n));
				Widget tail = Make(m_First + 44 + Key(level), Kind::Spacer, key + 1);
				tail.Width = m_ShortToolbar ? 2.f : 8.f;
				tree.Add(tail);
			}
			Widget sep = Make(m_First + 50, Kind::Box, m_First + 2);
			sep.Width = 1;
			sep.Height = h - 8;
			sep.AlignY = .5f;
			sep.Background = LineColor;
			tree.Add(sep);
		}
		auto text = [&](Key key, std::string_view label, bool on, std::string_view tip) {
			Widget b = Make(key, Kind::Button, m_First + 2);
			b.Width = -1;
			b.Height = h;
			b.AlignY = .5f;
			b.Padding = 8;
			b.Radius = radius;
			b.FontSize = FontSize * .92f;
			b.BorderWidth = -1;
			b.Background = on ? Fade(AccentColor, 0x40) : k_Clear;
			b.Foreground = TextColor;
			tree.Add(b, label, {}, tip);
		};
		if (!m_ShortToolbar) text(CollapseKey(), Kit::Text("log.collapse", "Collapse"), Collapse, Kit::Text("log.collapseTip", "Show identical messages once"));
		if (!m_ShortToolbar) text(AutoScrollKey(), Kit::Text("log.autoScroll", "Auto-scroll"), AutoScroll, Kit::Text("log.autoScrollTip", "Follow new messages"));
		auto icon = [&](Key key, Key glyphKey, Icon glyph, std::string_view tip) {
			Widget b = Make(key, Kind::Button, m_First + 2);
			b.Width = b.Height = h;
			b.AlignY = .5f;
			b.Padding = 0;
			b.Radius = radius;
			b.BorderWidth = -1;
			b.Background = k_Clear;
			tree.Add(b, {}, tip, tip);
			AddIcon(tree, glyphKey, key, glyph, FontSize, TextColor, 2);
		};
		icon(ClearKey(), m_First + 56, ClearIcon, Kit::Text("log.clearTip", "Clear messages"));
		icon(MoreKey(), m_First + 57, Icons::More, Kit::Text("log.more", "Console options"));
	}

	// ---- asset grid ----

	AssetGrid::AssetGrid(Key first) : Control(first, k_Range), m_Folders(first + (Key(1) << 25)) {
		m_Folders.Changed = [this] { Notify(); };
		m_Folders.AllowDragging = false;
		m_Folders.MultiSelect = false;
		m_Folders.AllowRename = false;
		m_Folders.SelectionChanged = [this] {
			const std::string& path = m_Folders.Selected();
			if (path.empty() || path == m_Path) return;
			SetPath(path);
			if (PathChanged) PathChanged(m_Path);
		};
		Apply(Palette::Dark());
	}

	void AssetGrid::Apply(const Palette& p) {
		ApplyGlass(p);
		Background = p.PanelFill();
		TileColor = k_Clear;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		SelectionColor = Fade(p.Accent, p.IsDark ? 0x38 : 0x2e);
		SelectedNameColor = Mix(p.Accent, 0x000000ff, p.IsDark ? .25f : .08f);
		SelectedNameTextColor = p.OnAccent;
		FieldColor = p.FieldFill();
		LineColor = p.Line;
		m_Folders.Apply(p);
		Notify();
	}

	void AssetGrid::SetPath(std::string_view path) {
		if (m_Path != path) {
			m_Crumbs.clear();
			m_Path = path;
			m_RevealItem = -1;
			m_Selection.clear();
			m_Anchor = -1;
			m_Offset = 0;
			m_FirstShown = -1;
		}
		if (m_Folders.Find(m_Path) && m_Folders.Selected() != m_Path) {
			m_Folders.Reveal(m_Path);
			m_Folders.Select(m_Path);
		}
		Notify();
	}

	bool AssetGrid::IsSelected(int item) const { return std::find(m_Selection.begin(), m_Selection.end(), item) != m_Selection.end(); }

	void AssetGrid::Select(int item, bool add) {
		if (item < 0 || item >= int(Items.size())) return;
		if (!add) m_Selection.clear();
		if (!IsSelected(item)) m_Selection.push_back(item);
		m_Anchor = item;
		if (SelectionChanged) SelectionChanged();
		Notify();
	}

	void AssetGrid::SetSearch(std::string_view text) {
		if (m_Search == text) return;
		m_Search = text;
		Refilter();
		m_Offset = 0;
		if (SearchChanged) SearchChanged(m_Search);
		Notify();
	}

	void AssetGrid::Reveal(int item) {
		if (item < 0 || item >= int(Items.size())) return;
		if (!m_Search.empty() && FindNoCase(Items[size_t(item)].Name, m_Search) == std::string_view::npos) SetSearch({});
		m_RevealItem = item;
		m_RevealPlaced = false;
		Select(item);
	}

	void AssetGrid::ClearSelection() {
		m_Anchor = m_LastClick = -1;
		if (m_Selection.empty()) return;
		m_Selection.clear();
		if (SelectionChanged) SelectionChanged();
		Notify();
	}

	void AssetGrid::Refilter() {
		m_Shown.clear();
		for (int i = 0; i < int(Items.size()); ++i)
			if (m_Search.empty() || FindNoCase(Items[size_t(i)].Name, m_Search) != std::string_view::npos) m_Shown.push_back(i);
		std::erase_if(m_Selection, [&](int item) { return item >= int(Items.size()); });
	}

	void AssetGrid::BuildEditorHeader(WidgetTree& tree) {
		const float h = HeaderHeight - 10;
		const float radius = m_Round >= 1.5f ? h * .5f : 4 * m_Round;
		// The search field spans the grid.
		Widget top = Make(m_First + 36, Kind::Row, m_First + 2);
		top.Height = HeaderHeight;
		top.Padding = 5;
		top.Gap = 4;
		top.AlignY = .5f;
		tree.Add(top);
		Widget box = Make(m_First + 39, Kind::Row, m_First + 36);
		box.Style = FieldFrame;
		box.Height = h;
		box.AlignY = .5f;
		box.Gap = 2;
		box.Radius = radius;
		box.Background = FieldColor;
		if (m_Round < 1.5f) { box.BorderWidth = 1; box.BorderColor = LineColor; }
		tree.Add(box);
		Widget lead = Make(m_First + 40, Kind::Spacer, m_First + 39);
		lead.Width = 8;
		tree.Add(lead);
		Widget glass = MakeIcon(m_First + 35, m_First + 39, SearchIcon, FontSize, MutedTextColor, 1.6f);
		glass.AlignY = .5f;
		tree.Add(glass, IconText(SearchIcon));
		Widget search = Make(SearchKey(), Kind::TextField, m_First + 39);
		search.Height = h;
		search.AlignY = .5f;
		search.FontSize = FontSize;
		search.Padding = 4;
		search.Background = k_Clear;
		search.Foreground = TextColor;
		search.BorderWidth = -1;
		search.MaxLength = 256;
		tree.Add(search, m_Search, Kit::Text("assets.search", "Search assets"), Kit::Text("assets.searchHint", "Search assets..."));
		Widget refresh = Make(RefreshKey(), Kind::Button, m_First + 36);
		refresh.Width = refresh.Height = h;
		refresh.AlignY = .5f;
		refresh.Padding = 0;
		refresh.Radius = radius;
		refresh.BorderWidth = -1;
		refresh.Background = k_Clear;
		const auto refreshTip = Kit::Text("assets.refresh", "Scan the folder again");
		tree.Add(refresh, {}, refreshTip, refreshTip);
		AddIcon(tree, m_First + 45, refresh.Id, RefreshIcon, FontSize, MutedTextColor, 1.6f);
	}

	// The folder trail, in the footer beside the tile size: one row for "where am I and how big".
	void AssetGrid::BuildEditorTrail(WidgetTree& tree, Key parent, float width) {
		const float h = HeaderHeight - 12;
		const float radius = m_Round >= 1.5f ? h * .5f : 3 * m_Round;
		Widget header = Make(m_First + 3, Kind::Row, parent);
		header.Height = h;
		header.AlignY = .5f;
		header.Gap = 1;
		header.Options = ClipChildren;
		tree.Add(header);
		m_Crumbs.clear();
		std::string_view rest = m_Path;
		while (!rest.empty() && m_Crumbs.size() < 64) {
			const size_t slash = rest.find('/');
			if (slash != 0) m_Crumbs.push_back(rest.substr(0, slash));
			if (slash == std::string_view::npos) break;
			rest.remove_prefix(slash + 1);
		}
		const int count = int(m_Crumbs.size());
		float room = width;
		if (count > 1) {
			Widget back = Make(BackKey(), Kind::Button, header.Id);
			back.Width = back.Height = h;
			back.Radius = radius;
			back.BorderWidth = -1;
			back.Background = k_Clear;
			back.Padding = 0;
			const auto tip = Kit::Text("assets.back", "Up one folder");
			tree.Add(back, {}, tip, tip);
			AddIcon(tree, m_First + 41, back.Id, Icons::ChevronLeft, FontSize, MutedTextColor, 1.6f);
			room -= h + header.Gap;
		}
		// If the trail has to lose ancestors, retain the leading chevron for sibling navigation.
		const float arrowWidth = std::min(h, FontSize + 6);
		const float separator = arrowWidth + 2 * header.Gap;
		const float perFolder = 3.f * FontSize + separator;
		const int first = room + separator >= count * perFolder ? 0 : std::max(0, count - std::max(1, int(room / perFolder)));
		// Share spare width by name length, so short names leave space for longer neighbours.
		const float labelRoom = room - (count - first) * separator + (first == 0 ? separator : header.Gap);
		const float minimum = std::min(3.f * FontSize, labelRoom / std::max(1, count - first));
		const float extra = labelRoom - minimum * (count - first);
		auto weight = [&](int i) { return std::clamp(float(m_Crumbs[size_t(i)].size()) - 4, 1.f, 32.f); };
		float total = 0;
		for (int i = first; i < count; ++i) total += weight(i);
		for (int i = first; i < count; ++i) {
			if (i > 0) {
				Widget arrow = Make(CrumbArrowKey(i), Kind::Button, header.Id);
				arrow.Width = arrowWidth;
				arrow.Height = h;
				arrow.Padding = 0;
				arrow.Radius = radius;
				arrow.FontSize = FontSize;
				arrow.Foreground = TextColor;
				arrow.Background = k_Clear;
				arrow.BorderWidth = -1;
				const std::string tip = std::string(Kit::Text("assets.foldersIn", "Folders in ")) + std::string(m_Crumbs[size_t(i - 1)]);
				tree.Add(arrow, {}, tip, tip);
				AddIcon(tree, m_First + 256 + Key(i), arrow.Id, Icons::ChevronRight, FontSize * .8f, MutedTextColor, 2.25f);
			}
			Widget crumb = Make(CrumbKey(i), Kind::Button, header.Id);
			crumb.Width = -1;
			crumb.MaxWidth = std::max(1.f, minimum + extra * weight(i) / total);
			crumb.Height = h;
			crumb.AlignY = .5f;
			crumb.Padding = 4;
			crumb.Radius = radius;
			crumb.FontSize = FontSize;
			crumb.BorderWidth = -1;
			crumb.Background = k_Clear;
			crumb.Foreground = i + 1 == count ? TextColor : MutedTextColor;
			const auto name = m_Crumbs[size_t(i)];
			tree.Add(crumb, {}, name, name);
			Widget label = Make(m_First + 192 + Key(i), Kind::Text, crumb.Id);
			label.FontSize = FontSize;
			label.Foreground = crumb.Foreground;
			label.Overflow = TextOverflow::Ellipsis;
			label.AlignY = .5f;
			label.Options = ExcludeSemantics;
			tree.Add(label, name);
		}
	}

	void AssetGrid::BuildEditorFooter(WidgetTree& tree) {
		Widget line = Make(m_First + 6, Kind::Box, m_First + 2);
		line.Height = 1;
		line.Background = LineColor;
		tree.Add(line);
		const float h = HeaderHeight - 12;
		Widget footer = Make(m_First + 37, Kind::Row, m_First + 2);
		footer.Height = h + 4;
		footer.Padding = 2;
		footer.Gap = 6;
		tree.Add(footer);
		const float slider = std::clamp(m_PanelWidth * .24f, 48.f, 104.f);
		BuildEditorTrail(tree, footer.Id, std::max(1.f, m_PanelWidth - slider - 24));
		Widget zoom = Make(ZoomKey(), Kind::Slider, footer.Id);
		zoom.Width = slider;
		zoom.Height = std::min(14.f, FontSize);
		zoom.AlignY = .5f;
		zoom.Accent = MutedTextColor;
		zoom.Value = MaxTile > MinTile ? std::clamp((TileSize - MinTile) / (MaxTile - MinTile), 0.f, 1.f) : 0.f;
		const std::string size = std::string(Kit::Text("assets.zoomTip", "Thumbnail size")) + " (" + std::to_string(int(std::lround(TileSize))) + " px)";
		tree.Add(zoom, {}, Kit::Text("assets.zoom", "Tile size"), size);
		Widget tail = Make(m_First + 5, Kind::Spacer, footer.Id);
		tail.Width = 4;
		tree.Add(tail);
	}

	// Keep the zoom preference when the last available column is narrower than one tile.
	float AssetGrid::TileWidth() const {
		return std::min(TileSize, std::max(1.f, m_GridWidth));
	}

	float AssetGrid::LabelHeight() const {
		return (EditorLayout ? FontSize * 1.5f : FontSize * 2.6f) + 2;
	}

	float AssetGrid::RowStep() const {
		// Leave room for the filename in short panes. Use the width before scrollbar reservation here
		// so showing a scrollbar cannot shrink the row enough to remove the scrollbar again.
		const float extra = LabelHeight() + 6 + Gap;
		return std::min(std::min(TileSize, m_PanelWidth) + extra, std::max(MinTile + extra, m_Viewport));
	}

	void AssetGrid::SetZoom(float tile) {
		TileSize = std::clamp(std::round(tile), MinTile, MaxTile);
		Notify();
	}

	// Every tile the box touches joins the selection the box started with. Tiles are laid out from the scroll
	// area's top left in rows of RowStep, so this works for rows the virtual list has not built.
	void AssetGrid::UpdateBox() {
		const float x0 = std::min(m_BoxX0, m_BoxX1), x1 = std::max(m_BoxX0, m_BoxX1);
		// The start point stays where it was in the content when the grid scrolls under the box.
		const float startY = m_BoxY0 - (m_Offset - m_BoxStartOffset);
		const float y0 = std::min(startY, m_BoxY1), y1 = std::max(startY, m_BoxY1);
		const int columns = Columns();
		const float step = RowStep(), width = TileWidth();
		std::vector<int> selection = m_BoxBase;
		const auto selected = SelectionFlags(Items.size(), m_BoxBase);
		for (size_t v = 0; v < m_Shown.size(); ++v) {
			const float tx = m_BodyX + float(int(v) % columns) * (width + Gap);
			const float ty = m_BodyY + float(int(v) / columns) * step - m_Offset;
			if (tx > x1 || tx + width < x0 || ty > y1 || ty + step - Gap < y0) continue;
			if (!selected.Contains(m_Shown[v])) selection.push_back(m_Shown[v]);
		}
		if (selection != m_Selection) {
			m_Selection = std::move(selection);
			if (SelectionChanged) SelectionChanged();
		}
		Notify();
	}

	bool AssetGrid::OverTile(float x, float y) const {
		const int columns = Columns();
		const float step = RowStep();
		const float cx = x - m_BodyX, cy = y - m_BodyY + m_Offset;
		if (cx < 0 || cy < 0) return false;
		const float width = TileWidth();
		const int column = int(cx / (width + Gap)), row = int(cy / step);
		if (column >= columns || cx - float(column) * (width + Gap) > width || cy - float(row) * step > step - Gap) return false;
		return size_t(row) * size_t(columns) + size_t(column) < m_Shown.size();
	}

	int AssetGrid::Columns() const {
		return std::max(1, int((m_GridWidth + Gap) / (TileWidth() + Gap)));
	}

	int AssetGrid::TileOf(Key id) const {
		if (id < TileKey(0) || id >= TileKey(m_Shown.size())) return -1;
		const Key offset = id - TileKey(0);
		return offset % 4 == 0 ? int(offset / 4) : -1;
	}

	void AssetGrid::Activate(int item) {
		if (item < 0 || item >= int(Items.size())) return;
		if (ItemActivated) ItemActivated(item);
		if (item < int(Items.size()) && Items[size_t(item)].Folder && OpenFolders) {
			const std::string path = Items[size_t(item)].Path;
			SetPath(path);
			if (PathChanged) PathChanged(m_Path);
		}
	}

	void AssetGrid::Build(WidgetTree& tree, Key parent) {
		Refilter();
		Widget split = Make(m_First, Kind::Split, parent);
		split.Options = RootOptions(UI::Horizontal);
		split.Gap = m_Round >= 1.5f ? 4.f : 1.f;
		split.BorderColor = LineColor;
		split.Background = Background;
		tree.Add(split, {}, Kit::Text("assets.name", "Project"));
		Widget left = Make(m_First + 1, Kind::Stack, m_First);
		left.Weight = TreeWidth;
		left.MinWidth = 100;
		tree.Add(left);
		// The folder tree follows the grid's text size, so a compact grid gets compact rows.
		m_Folders.FontSize = FontSize;
		m_Folders.RowHeight = std::round(FontSize * 1.72f);
		m_Folders.IconSize = FontSize + 1;
		m_Folders.Indent = std::round(FontSize * .86f);
		m_Folders.Build(tree, m_First + 1);
		Widget right = Make(m_First + 2, Kind::Column, m_First);
		right.Weight = std::max(200.f, m_PanelWidth);
		tree.Add(right);
		if (EditorLayout) BuildEditorHeader(tree);
		else {
		Widget header = Make(m_First + 3, Kind::Row, m_First + 2);
		header.Height = HeaderHeight;
		header.Padding = 6;
		header.Gap = 4;
		header.AlignY = .5f;
		tree.Add(header);
		// Breadcrumbs: one button a path segment.
		m_Crumbs.clear();
		std::string_view rest = m_Path;
		while (!rest.empty() && m_Crumbs.size() < 64) {
			const size_t slash = rest.find('/');
			if (slash != 0) m_Crumbs.push_back(rest.substr(0, slash));
			if (slash == std::string_view::npos) break;
			rest.remove_prefix(slash + 1);
		}
		for (int i = 0; i < int(m_Crumbs.size()); ++i) {
			if (i) AddIcon(tree, m_First + 256 + Key(i), m_First + 3, Icons::ChevronRight, 12, MutedTextColor, 2);
			const bool last = i + 1 == int(m_Crumbs.size());
			Widget crumb = Make(CrumbKey(i), Kind::Button, m_First + 3);
			crumb.Width = -1;
			crumb.Height = HeaderHeight - 10;
			crumb.AlignY = .5f;
			crumb.Padding = 10;
			crumb.Radius = m_Round >= 1.5f ? (HeaderHeight - 10) * .5f : 8 * m_Round;
			crumb.FontSize = FontSize + 1;
			crumb.BorderWidth = -1;
			crumb.Background = k_Clear;
			crumb.Foreground = last ? TextColor : MutedTextColor;
			tree.Add(crumb, m_Crumbs[size_t(i)], {}, m_Crumbs[size_t(i)]);
		}
		Widget fill = Make(m_First + 5, Kind::Spacer, m_First + 3);
		tree.Add(fill);
		Widget search = Make(SearchKey(), Kind::TextField, m_First + 3);
		// Shrinks in a narrow panel instead of pushing the zoom slider out.
		search.Width = 0;
		search.MinWidth = 80;
		search.MaxWidth = 220;
		search.Height = HeaderHeight - 10;
		search.AlignY = .5f;
		search.FontSize = FontSize + 1;
		search.Padding = 10;
		search.Radius = m_Round >= 1.5f ? (HeaderHeight - 10) * .5f : 8 * m_Round;
		search.Background = FieldColor;
		search.Foreground = TextColor;
		search.BorderWidth = -1;
		search.MaxLength = 256;
		tree.Add(search, m_Search, Kit::Text("assets.search", "Search assets"), Kit::Text("assets.searchHint", "Search assets..."));
		Widget zoom = Make(ZoomKey(), Kind::Slider, m_First + 3);
		zoom.Width = 96;
		zoom.Height = std::min(24.f, FontSize + 4);
		zoom.AlignY = .5f;
		zoom.Accent = AccentColor;
		zoom.Value = MaxTile > MinTile ? std::clamp((TileSize - MinTile) / (MaxTile - MinTile), 0.f, 1.f) : 0.f;
		tree.Add(zoom, {}, Kit::Text("assets.zoom", "Tile size"), Kit::Text("assets.zoomTip", "Thumbnail size"));
		Widget line = Make(m_First + 6, Kind::Box, m_First + 2);
		line.Height = 1;
		line.Background = LineColor;
		tree.Add(line);
		}
		Widget body = Make(m_First + 4, Kind::Stack, m_First + 2);
		// The body takes the pointer around the tiles: box selection and the folder's own context menu.
		body.Options = ClipChildren | PointerEvents;
		tree.Add(body);
		if (EditorLayout) BuildEditorFooter(tree);
		if (m_Boxing && m_BoxMoved) {
			const float x = std::min(m_BoxX0, m_BoxX1), y = std::min(m_BoxY0, m_BoxY1);
			Widget box = Make(BoxKey(), Kind::Box, m_First + 4);
			box.X = x - m_BodyX;
			box.Y = y - m_BodyY;
			box.Width = std::max(1.f, std::abs(m_BoxX1 - m_BoxX0));
			box.Height = std::max(1.f, std::abs(m_BoxY1 - m_BoxY0));
			box.Background = Fade(TextColor, 0x22);
			box.BorderWidth = 1;
			box.BorderColor = Fade(TextColor, 0xd0);
			box.ZIndex = 50;
			box.Options = ExcludeSemantics;
			tree.Add(box);
		}
		if (m_Shown.empty()) {
			Widget empty = Make(m_First + 7, Kind::Text, m_First + 4);
			empty.Width = empty.Height = -1;
			empty.AlignX = .5f;
			empty.Y = 24;
			empty.FontSize = FontSize + 1;
			empty.Foreground = MutedTextColor;
			tree.Add(empty, m_Search.empty() ? Kit::Text("assets.empty", "This folder is empty") : Kit::Text("assets.noMatch", "No assets match the search"));
			return;
		}
		const int columns = Columns();
		const float rowHeight = RowStep(), width = TileWidth();
		const float artHeight = rowHeight - Gap - LabelHeight() - 6;
		const float side = std::min(width, artHeight);
		const float plateSize = std::max(1.f, side - 6);
		const float art = std::min(plateSize, side * ArtShare);
		const float artY = (artHeight - art) * .5f;
		const uint32_t rows = uint32_t((m_Shown.size() + size_t(columns) - 1) / size_t(columns));
		const float limit = std::max(0.f, float(rows) * rowHeight - m_Viewport);
		if (m_RevealItem >= 0) {
			const auto found = std::find(m_Shown.begin(), m_Shown.end(), m_RevealItem);
			if (found != m_Shown.end()) {
				const float top = float((found - m_Shown.begin()) / columns) * rowHeight;
				m_Offset = std::clamp(m_Offset, top + std::min(rowHeight, m_Viewport) - m_Viewport, top);
				m_RevealPlaced = true;
			}
		}
		m_Offset = std::clamp(m_Offset, 0.f, limit);
		m_FirstShown = int(m_Offset / rowHeight);
		Widget scroll = Make(ScrollKey(), Kind::Scroll, m_First + 4);
		scroll.Height = m_Viewport;
		tree.VirtualList(scroll, m_First + 8, m_First + (Key(1) << 20), rows, rowHeight, m_Offset, [&](WidgetTree& ui, uint32_t r, Widget row) {
			row.Type = Kind::Row;
			row.Gap = Gap;
			row.Padding = 0;
			ui.Add(row);
			for (int c = 0; c < columns; ++c) {
				const size_t v = size_t(r) * size_t(columns) + size_t(c);
				if (v >= m_Shown.size()) break;
				const int index = m_Shown[v];
				const AssetItem& item = Items[size_t(index)];
				const bool chosen = IsSelected(index);
				const Key key = TileKey(v);
				Widget tile = Make(key, Kind::Button, row.Id);
				tile.Width = width;
				tile.Height = rowHeight - Gap;
				tile.Padding = 0;
				tile.Radius = 4 * m_Round;
				tile.BorderWidth = -1;
				tile.Background = TileColor;
				tile.Style = CustomSelection;
				tile.Options = (chosen ? uint32_t(Selected) : 0u) | (AllowDragging && !m_ReadOnly ? uint32_t(Draggable) : 0u);
				tile.DragGroup = DragGroup;
				tile.Accent = AccentColor & 0xffffff00u;
				ui.Add(tile, {}, item.Name, item.Tooltip.empty() ? item.Name : item.Tooltip);
				// Separate the thumbnail tint from the name so selection is clear even on a full-color image.
				if (chosen) {
					Widget plate = Make(key + 3, Kind::Box, key);
					plate.Width = plate.Height = plateSize;
					plate.AlignX = .5f;
					plate.Y = (artHeight - plateSize) * .5f;
					plate.Radius = 4 * m_Round;
					plate.Background = SelectionColor;
					plate.Options = ExcludeSemantics;
					ui.Add(plate);
				}
				if (item.Texture) {
					Widget image = Make(key + 1, Kind::Image, key);
					image.Texture = item.Texture;
					image.Width = image.Height = art;
					image.AlignX = .5f;
					image.Y = artY;
					image.Fit = ImageFit::Contain;
					image.Options = ExcludeSemantics;
					ui.Add(image);
				} else {
					const Icon glyph = !item.Glyph.Empty() ? item.Glyph : item.Folder ? Icons::Folder : Icons::File;
					const uint32_t color = item.IconColor ? item.IconColor : MutedTextColor;
					Widget icon = MakeIcon(key + 1, key, glyph, art, color, std::max(1.4f, art / 24));
					icon.AlignX = .5f;
					icon.Y = artY;
					ui.Add(icon, IconText(glyph));
				}
				if (!item.Note.empty()) {
					Widget note = Make(NoteKey(v), Kind::Text, key);
					note.Width = 0;
					note.MaxWidth = std::max(1.f, width - 6);
					note.Height = FontSize + 5;
					note.AlignX = .5f;
					note.Y = std::max(0.f, artHeight - note.Height);
					note.FontSize = FontSize - 1;
					note.Align = TextAlign::Center;
					note.Overflow = TextOverflow::Ellipsis;
					note.Foreground = item.NoteColor ? item.NoteColor : MutedTextColor;
					// The picture below can have any color.
					note.Background = 0x000000C0;
					note.Radius = 3;
					note.Options = ExcludeSemantics;
					ui.Add(note, item.Note);
				}
				Widget label = Make(key + 2, Kind::Text, key);
				label.Width = EditorLayout ? -1.f : 0.f;
				label.MaxWidth = std::max(1.f, width - 6);
				label.Padding = EditorLayout ? 4.f : 0.f;
				label.Height = LabelHeight();
				label.Radius = std::min(3.f * m_Round, label.Height * .5f);
				if (chosen) label.Background = SelectedNameColor;
				label.AlignX = .5f;
				label.AlignY = 1;
				label.Y = -3;
				label.FontSize = FontSize;
				label.Align = TextAlign::Center;
				label.Overflow = EditorLayout ? TextOverflow::Ellipsis : TextOverflow::Wrap;
				label.Foreground = chosen ? SelectedNameTextColor : TextColor;
				label.Options = ExcludeSemantics;
				ui.Add(label, item.Name);
			}
		});
	}

	void AssetGrid::BuildPopup(WidgetTree& tree, Key overlay) {
		m_PreviewLayer = overlay;
		if (size_t(m_Dragged) >= Items.size()) return;
		const auto& item = Items[size_t(m_Dragged)];
		Widget card = Make(m_First + 46, Kind::Row, overlay);
		card.X = m_PreviewX;
		card.Y = m_PreviewY;
		card.Width = -1;
		card.Height = 54;
		card.Gap = 9;
		card.Padding = 8;
		card.Radius = 10 * m_Round;
		card.Background = Fade(FieldColor, 0xf5);
		card.BorderColor = Fade(AccentColor, 0x99);
		card.BorderWidth = 1;
		card.ShadowBlur = 12;
		card.ShadowY = 4;
		card.ShadowColor = 0x00000060;
		card.Options = ExcludeSemantics;
		tree.Add(card);

		const Icon glyph = !item.Glyph.Empty() ? item.Glyph : item.Folder ? Icons::Folder : Icons::File;
		const auto color = item.IconColor ? item.IconColor : MutedTextColor;
		Widget art = item.Texture ? Make(card.Id + 1, Kind::Image, card.Id) : MakeIcon(card.Id + 1, card.Id, glyph, 38, color, 2);
		if (item.Texture) {
			art.Texture = item.Texture;
			art.Fit = ImageFit::Contain;
		}
		art.Width = art.Height = 38;
		art.AlignY = .5f;
		art.Options |= ExcludeSemantics;
		tree.Add(art, item.Texture ? std::string_view{} : IconText(glyph));

		Widget name = Make(card.Id + 2, Kind::Text, card.Id);
		name.Width = -1;
		name.MaxWidth = 190;
		name.AlignY = .5f;
		name.FontSize = FontSize;
		name.Foreground = TextColor;
		name.Overflow = TextOverflow::Ellipsis;
		name.Options = ExcludeSemantics;
		tree.Add(name, item.Name);
		if (m_Selection.size() > 1) {
			Widget count = name;
			count.Id = card.Id + 3;
			count.Height = 24;
			count.Width = std::max(24.f, 12.f + FontSize * float(std::to_string(m_Selection.size()).size()));
			count.Align = TextAlign::Center;
			count.Overflow = TextOverflow::Clip;
			count.Radius = 12;
			count.Background = AccentColor;
			count.Foreground = SelectedNameTextColor;
			tree.Add(count, std::to_string(m_Selection.size()));
		}
	}

	void AssetGrid::Update(Document& document, float dt) {
		m_Clock += dt;
		if (m_Dragged >= 0) {
			const auto drag = document.GetDrag();
			Rect layer, card;
			if (!drag.Source) {
				// A rescan can remove the source widget before the release event.
				const int item = m_Dragged;
				m_Dragged = -1;
				if (DragEnded) DragEnded(item, false);
				Notify();
			} else if (document.GetBounds(m_PreviewLayer, layer) && document.GetBounds(m_First + 46, card)) {
				const float x = drag.X - layer.X, y = drag.Y - layer.Y;
				m_PreviewX = std::max(0.f, x + 16 + card.Width <= layer.Width ? x + 16 : x - card.Width - 16);
				m_PreviewY = std::max(0.f, y + 18 + card.Height <= layer.Height ? y + 18 : y - card.Height - 12);
				document.SetGeometry(m_First + 46, { m_PreviewX, m_PreviewY, -1, card.Height });
			}
		}
		m_Folders.Update(document, dt);
		Rect body;
		if (document.GetBounds(m_First + 4, body) && body.Height > 0) {
			const int columns = Columns();
			const float width = TileWidth(), step = RowStep();
			bool changed = std::abs(body.Height - m_Viewport) > .5f;
			m_Viewport = body.Height;
			Rect content;
			changed |= EditorLayout && std::abs(m_PanelWidth - body.Width) > .5f;
			m_PanelWidth = body.Width;
			m_GridWidth = document.GetBounds(m_First + 8, content) ? content.Width : body.Width;
			changed |= Columns() != columns || TileWidth() != width || RowStep() != step;
			// A newly opened Project tab can take another layout pass to measure its columns.
			// The offset is only known once the revealed item's folder was built.
			if (m_RevealItem >= 0 && m_RevealPlaced && !changed && document.SetScroll(ScrollKey(), m_Offset)) m_RevealItem = -1;
			if (changed) Notify();
		}
	}

	int AssetGrid::ItemOfKey(Key id) const {
		const int tile = TileOf(id);
		return tile >= 0 && size_t(tile) < m_Shown.size() ? m_Shown[size_t(tile)] : -1;
	}

	void AssetGrid::OpenFolderMenu(Document& document, int segment) {
		const auto previous = m_Crumbs[size_t(segment - 1)];
		const std::string_view parentPath(m_Path.data(), size_t(previous.data() + previous.size() - m_Path.data()));
		const auto* parent = m_Folders.Find(parentPath);
		Rect bounds;
		const Key arrow = CrumbArrowKey(segment);
		if (!parent || !document.GetBounds(arrow, bounds)) return;

		// Keep paths, not node pointers or live child indices. A rescan can reorder the tree while the menu is open.
		m_MenuFolders.clear();
		std::string labels;
		std::vector<uint64_t> icons;
		int selected = -1;
		for (const auto* folder : parent->Children) {
			if (folder->Label.empty()) continue;
			if (folder->Key == m_Path || m_Path.starts_with(folder->Key + "/")) selected = int(m_MenuFolders.size());
			if (!labels.empty()) labels += '\n';
			labels += folder->Label;
			m_MenuFolders.push_back(folder->Key);
			icons.push_back(folder->Glyph.Texture);
		}
		document.OpenMenu(arrow, bounds.X, bounds.Y + bounds.Height, labels, selected, icons);
	}

	bool AssetGrid::HandleEvent(Document& document, const Event& e) {
		if (m_Folders.Owns(e.Id)) return m_Folders.HandleEvent(document, e);
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		if (e.Id == m_First && e.Type == EventType::Change) {
			float shares[2];
			if (document.GetSplitShares(m_First, shares) == 2) {
				Rect all;
				if (document.GetBounds(m_First, all)) TreeWidth = std::max(1.f, shares[0] * all.Width);
			}
			return true;
		}
		if (EditorLayout && e.Id > CrumbArrowKey(0) && e.Id < CrumbArrowKey(64)) {
			const int segment = int(e.Id - CrumbArrowKey(0));
			if (e.Type == EventType::Click && segment < int(m_Crumbs.size())) OpenFolderMenu(document, segment);
			if (e.Type == EventType::Select && size_t(e.Value) < m_MenuFolders.size()) {
				const std::string path = m_MenuFolders[size_t(e.Value)];
				if (path != m_Path && m_Folders.Find(path)) {
					SetPath(path);
					if (PathChanged) PathChanged(m_Path);
				}
			}
			if (e.Type == EventType::Closed) m_MenuFolders.clear();
			return true;
		}
		if (e.Id == SearchKey() && e.Type == EventType::Edited) {
			std::string_view text;
			if (document.GetText(e.Id, text)) SetSearch(text);
			return true;
		}
		if (e.Id == ZoomKey() && e.Type == EventType::Change) {
			SetZoom(MinTile + std::clamp(e.Value, 0.f, 1.f) * (MaxTile - MinTile));
			return true;
		}
		if (e.Id == ScrollKey() && e.Type == EventType::Scroll) {
			m_Offset = e.Value;
			if (int(m_Offset / RowStep()) != m_FirstShown) Notify();
			if (m_Boxing) UpdateBox();
			return true;
		}
		if (e.Id == BackgroundKey()) {
			if (e.Type == EventType::ContextMenu) {
				if (EmptyContextMenu) EmptyContextMenu(e.X, e.Y);
			} else if (e.Type == EventType::PointerDown && BoxSelect && !m_ReadOnly) {
				Rect body;
				if (document.GetBounds(m_First + 4, body)) { m_BodyX = body.X; m_BodyY = body.Y; }
				// Presses on a tile are the tile's (select, drag); the body sees them too as their ancestor.
				if (OverTile(e.X, e.Y)) return true;
				document.ClaimPointer(e.Id);
				m_Boxing = true;
				m_BoxMoved = false;
				m_BoxX0 = m_BoxX1 = e.X;
				m_BoxY0 = m_BoxY1 = e.Y;
				m_BoxStartOffset = m_Offset;
				m_BoxBase = m_Ctrl || m_Shift ? m_Selection : std::vector<int>{};
			} else if (e.Type == EventType::PointerMove && m_Boxing) {
				m_BoxX1 = e.X;
				m_BoxY1 = e.Y;
				if (!m_BoxMoved && std::abs(m_BoxX1 - m_BoxX0) + std::abs(m_BoxY1 - m_BoxY0) < 4) return true;
				m_BoxMoved = true;
				UpdateBox();
			} else if (e.Type == EventType::PointerUp && m_Boxing) {
				m_Boxing = false;
				// A click on empty space (no drag) clears the selection unless a modifier keeps it.
				if (!m_BoxMoved && !m_Ctrl && !m_Shift && !m_Selection.empty()) {
					m_Selection.clear();
					if (SelectionChanged) SelectionChanged();
				}
				Notify();
			}
			return true;
		}
		if (e.Type == EventType::Click) {
			if (e.Id == BackKey()) {
				const size_t slash = m_Path.rfind('/');
				if (slash != std::string::npos) {
					SetPath(m_Path.substr(0, slash));
					if (PathChanged) PathChanged(m_Path);
				}
				return true;
			}
			if (e.Id == RefreshKey()) { if (RefreshRequested) RefreshRequested(); return true; }
		}
		if (e.Id >= CrumbKey(0) && e.Id < CrumbKey(int(m_Crumbs.size())) && e.Type == EventType::Click) {
			const int segment = int(e.Id - CrumbKey(0));
			const std::string_view last = m_Crumbs[size_t(segment)];
			// The crumbs view the path, so the prefix ends where the segment ends.
			const std::string path(m_Path.data(), size_t(last.data() + last.size() - m_Path.data()));
			if (path != m_Path) {
				SetPath(path);
				if (PathChanged) PathChanged(m_Path);
			}
			return true;
		}
		const int tile = TileOf(e.Id);
		if (tile < 0) return true;
		const int item = m_Shown[size_t(tile)];
		if (e.Type == EventType::DragStart) {
			m_Dragged = item;
			m_LastClick = -1;
			m_PreviewX = m_PreviewY = 0;
			if (!IsSelected(item)) Select(item);
			else {
				// A search can hide selected tiles. A folder drop must only move the visible selection.
				if (!m_Search.empty() && std::erase_if(m_Selection, [&](int i) {
					return !std::binary_search(m_Shown.begin(), m_Shown.end(), i);
				}) && SelectionChanged) SelectionChanged();
				Notify();
			}
			if (DragStarted) DragStarted(item);
			return true;
		}
		if (e.Type == EventType::DragEnd || e.Type == EventType::DragCancel) {
			const int dragged = m_Dragged;
			m_Dragged = -1;
			if (DragEnded && dragged >= 0) DragEnded(dragged, e.Type == EventType::DragEnd);
			Notify();
			return true;
		}
		if (e.Type == EventType::Click) {
			const bool twice = m_LastClick == item && m_Clock - m_LastClickTime < k_DoubleClick;
			m_LastClick = twice ? -1 : item;
			m_LastClickTime = m_Clock;
			if (twice) { Activate(item); return true; }
			if (m_Shift && m_Anchor >= 0) {
				const auto anchor = std::find(m_Shown.begin(), m_Shown.end(), m_Anchor);
				if (anchor != m_Shown.end()) {
					const int a = int(anchor - m_Shown.begin());
					if (!m_Ctrl) m_Selection.clear();
					const auto selected = SelectionFlags(Items.size(), m_Selection);
					for (int i = std::min(a, tile); i <= std::max(a, tile); ++i) {
						const int index = m_Shown[size_t(i)];
						if (!selected.Contains(index)) m_Selection.push_back(index);
					}
					if (SelectionChanged) SelectionChanged();
					Notify();
					return true;
				}
			}
			if (m_Ctrl) {
				if (IsSelected(item)) {
					std::erase(m_Selection, item);
					m_Anchor = item;
					if (SelectionChanged) SelectionChanged();
					Notify();
				} else Select(item, true);
				return true;
			}
			Select(item);
		} else if (e.Type == EventType::ContextMenu) {
			if (!IsSelected(item)) Select(item);
			if (ItemContextMenu) ItemContextMenu(item, e.X, e.Y);
		}
		return true;
	}

	bool AssetGrid::HandleKeys(Document& document, const Keys& keys) {
		m_Ctrl = keys.Ctrl();
		m_Shift = keys.Shift();
		if (m_Folders.HandleKeys(document, keys)) return true;
		const int focused = TileOf(document.Focused());
		if (focused < 0 || !keys.Any() || m_Shown.empty()) return false;
		const int columns = Columns(), last = int(m_Shown.size()) - 1;
		int to = -1;
		if (keys.WasPressed(KeyCode::Right)) to = focused + 1;
		else if (keys.WasPressed(KeyCode::Left)) to = focused - 1;
		else if (keys.WasPressed(KeyCode::Down)) to = focused + columns;
		else if (keys.WasPressed(KeyCode::Up)) to = focused - columns;
		else if (keys.WasPressed(KeyCode::Enter) || keys.WasPressed(KeyCode::KpEnter)) { Activate(m_Shown[size_t(focused)]); return true; }
		if (to < 0 && !keys.WasPressed(KeyCode::Left) && !keys.WasPressed(KeyCode::Up)) return false;
		to = std::clamp(to, 0, last);
		Select(m_Shown[size_t(to)]);
		document.SetFocus(TileKey(size_t(to)));
		return true;
	}
	// ---- navigation list ----

	NavigationList::NavigationList(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void NavigationList::Apply(const Palette& p) {
		ApplyGlass(p);
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		SelectedColor = p.IsGlass() ? p.Surface : Mix(p.Panel, p.Accent, p.IsDark ? .28f : .18f);
		AccentTint = p.Accent;
		SelectedTextColor = p.Text;
		IconTint = p.MutedText;
		m_Round = p.Roundness > 0 ? p.Roundness : 1.f;
		Notify();
	}

	void NavigationList::Select(int index) {
		index = Items.empty() ? 0 : std::clamp(index, 0, int(Items.size()) - 1);
		if (index == Selected) return;
		Selected = index;
		Notify();
	}

	void NavigationList::Choose(int index) {
		if (index < 0 || index >= int(Items.size())) return;
		const bool changed = index != Selected;
		Selected = index;
		if (Chosen) Chosen(index);
		if (changed) Notify();
	}

	void NavigationList::Build(WidgetTree& tree, Key parent) {
		Widget column = Make(m_First, Kind::Column, parent);
		column.Width = Width;
		column.Height = -1;
		column.Gap = Gap;
		column.Options = RootOptions();
		tree.Add(column, {}, Kit::Text("navigation.name", "Categories"));
		const int count = int(std::min<size_t>(Items.size(), 250));
		for (int i = 0; i < count; ++i) {
			const NavigationItem& item = Items[size_t(i)];
			const bool selected = i == Selected;
			const Key key = RowKey(i);
			Widget row = Make(key, Kind::Button, m_First);
			row.Height = RowHeight;
			row.Padding = 0;
			row.BorderWidth = -1;
			row.Radius = (m_Round >= 1.5f ? RowHeight * .5f : 4.f * m_Round);
			row.Background = !selected ? k_Clear : m_Round >= 1.5f ? SelectedColor : Fade(AccentTint, 1);
			row.Options = selected ? uint32_t(UI::Selected) : 0u;
			tree.Add(row, {}, item.Title, item.Tooltip);
			Widget inner = Make(key + 1, Kind::Row, key);
			inner.Height = RowHeight;
			inner.Gap = 8;
			inner.AlignY = .5f;
			tree.Add(inner);
			Widget lead = Make(key + 2, Kind::Spacer, key + 1);
			lead.Width = 1;
			tree.Add(lead);
			if (!item.Glyph.Empty()) {
				Widget icon = MakeIcon(key + 3, key + 1, item.Glyph, IconSize, item.IconColor ? item.IconColor : selected ? SelectedTextColor : IconTint);
				icon.AlignY = .5f;
				tree.Add(icon, IconText(item.Glyph));
			}
			Widget text = Make(key + 4, Kind::Text, key + 1);
			text.AlignY = .5f;
			text.FontSize = FontSize;
			text.Foreground = selected ? SelectedTextColor : TextColor;
			text.Align = TextAlign::Left;
			text.Overflow = TextOverflow::Ellipsis;
			text.Options = ExcludeSemantics;
			tree.Add(text, item.Title);
		}
	}

	bool NavigationList::HandleEvent(Document&, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled || e.Type != EventType::Click) return true;
		const Key offset = e.Id - RowKey(0);
		if (e.Id >= RowKey(0) && offset % 8 == 0) Choose(int(offset / 8));
		return true;
	}

	bool NavigationList::HandleKeys(Document& document, const Keys& keys) {
		if (!m_Enabled || Items.empty()) return false;
		const Key focus = document.Focused();
		if (focus < RowKey(0) || !Owns(focus) || (focus - RowKey(0)) % 8) return false;
		int to = -1;
		const int last = int(std::min<size_t>(Items.size(), 250)) - 1;
		if (keys.WasPressed(KeyCode::Up)) to = std::max(0, Selected - 1);
		else if (keys.WasPressed(KeyCode::Down)) to = std::min(last, Selected + 1);
		else if (keys.WasPressed(KeyCode::Home)) to = 0;
		else if (keys.WasPressed(KeyCode::End)) to = last;
		if (to < 0) return false;
		Choose(to);
		document.SetFocus(RowKey(to));
		return true;
	}
}

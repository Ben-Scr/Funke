#include "KitInternal.hpp"

#include <limits>
#include <numeric>

namespace Funke::UI::Kit {
	using namespace Detail;

	namespace {
		constexpr double k_DoubleClick = .4;
		constexpr float k_MinPixelsPerSecond = 10, k_MaxPixelsPerSecond = 8000;
		// Coincident keys of one row count as one time (as AnimationCurve::SetKey does).
		constexpr float k_SameTime = .0005f;

		// The first step of 1, 2, 5 (and a quarter) per decade at least minUnits apart.
		float NiceStep(float unitsPerValue, float minUnits) {
			static constexpr float k_Steps[] = { .001f, .002f, .005f, .01f, .02f, .05f, .1f, .2f, .25f, .5f, 1, 2, 5, 10, 20, 50, 100, 200, 500,
				1000, 2000, 5000, 10000 };
			for (float step : k_Steps) if (step * unitsPerValue >= minUnits) return step;
			for (float decade = 10000; decade < 1e30f; decade *= 10)
				for (float step : { decade * 2, decade * 5, decade * 10 }) if (step * unitsPerValue >= minUnits) return step;
			return 1e30f;
		}

		// Digits after the point that show multiples of the step exactly.
		int StepDecimals(float step) { return step < .01f ? 3 : step < .1f || step == .25f ? 2 : step < 1 ? 1 : 0; }

		void Point(std::string& out, char command, float x, float y) {
			out += command;
			AppendNumber(out, x, 2);
			out += ' ';
			AppendNumber(out, y, 2);
		}
		void Diamond(std::string& out, float x, float y, float r) {
			Point(out, 'M', x, y - r);
			Point(out, 'L', x + r, y);
			Point(out, 'L', x, y + r);
			Point(out, 'L', x - r, y);
			out += 'Z';
		}
		void Square(std::string& out, float x, float y, float r) {
			Point(out, 'M', x - r, y - r);
			Point(out, 'L', x + r, y - r);
			Point(out, 'L', x + r, y + r);
			Point(out, 'L', x - r, y + r);
			out += 'Z';
		}
		void Circle(std::string& out, float x, float y, float r) {
			Point(out, 'M', x - r, y);
			out += 'A';
			AppendNumber(out, r, 2);
			out += ' ';
			AppendNumber(out, r, 2);
			out += " 0 1 0";
			Point(out, ' ', x + r, y);
			out += 'A';
			AppendNumber(out, r, 2);
			out += ' ';
			AppendNumber(out, r, 2);
			out += " 0 1 0";
			Point(out, ' ', x - r, y);
			out += 'Z';
		}
		Widget Label(Key id, Key parent, uint32_t color, float size) {
			Widget w = Make(id, Kind::Text, parent);
			w.Width = -1;
			w.Height = -1;
			w.Foreground = color;
			w.FontSize = size;
			w.Overflow = TextOverflow::Ellipsis;
			w.Align = TextAlign::Left;
			w.Options = ExcludeSemantics;
			return w;
		}
		bool Contains(const std::vector<KeyRef>& keys, KeyRef ref) { return std::find(keys.begin(), keys.end(), ref) != keys.end(); }

		// Track only selected rows. Indices may refer to an earlier version of the tracks.
		class KeySelection {
		public:
			template<class Tracks>
			KeySelection(const Tracks& tracks, const std::vector<KeyRef>& keys) {
				if (keys.size() == 1) m_Single = keys.front();
				if (keys.size() < 2) return;
				m_Rows.resize(tracks.size());
				for (const KeyRef& ref : keys) {
					const size_t row = size_t(ref.Row), key = size_t(ref.Key);
					if (row >= tracks.size() || key >= tracks[row].Keys.size()) continue;
					if (m_Rows[row].empty()) m_Rows[row].resize(tracks[row].Keys.size());
					m_Rows[row][key] = true;
				}
			}
			bool Has(size_t row, size_t key) const {
				return (size_t(m_Single.Row) == row && size_t(m_Single.Key) == key)
					|| (row < m_Rows.size() && key < m_Rows[row].size() && m_Rows[row][key]);
			}
		private:
			KeyRef m_Single;
			std::vector<std::vector<bool>> m_Rows;
		};
	}

	float EvaluateCurve(std::span<const CurveKey> keys, float time) {
		if (keys.empty()) return 0;
		if (keys.size() == 1 || time <= keys.front().Time) return keys.front().Value;
		if (time >= keys.back().Time) return keys.back().Value;
		const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float t, const CurveKey& k) { return t < k.Time; });
		const CurveKey& k1 = *next;
		const CurveKey& k0 = *(next - 1);
		const float span = k1.Time - k0.Time;
		if (span <= 0) return k1.Value;
		const float t = (time - k0.Time) / span;
		switch (k0.Interpolation) {
		case CurveInterpolation::Step: return k0.Value;
		case CurveInterpolation::Bezier: {
			const float t2 = t * t, t3 = t2 * t;
			return (2 * t3 - 3 * t2 + 1) * k0.Value + (t3 - 2 * t2 + t) * span * k0.OutTangent + (-2 * t3 + 3 * t2) * k1.Value
				+ (t3 - t2) * span * k1.InTangent;
		}
		default: return k0.Value + (k1.Value - k0.Value) * t;
		}
	}

	// ---- dopesheet ----

	Dopesheet::Dopesheet(Funke::UI::Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void Dopesheet::Apply(const Palette& p) {
		ApplyGlass(p);
		Background = p.PanelFill();
		RulerColor = p.IsDark ? 0xffffff08 : 0x0000000a;
		GroupColor = p.IsDark ? 0xffffff0c : 0x0000000c;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		KeyColor = p.IsDark ? 0xc4cad4ff : 0x59606cff;
		SelectedKeyColor = p.Accent;
		SelectionColor = Fade(p.Accent, 0x30);
		LineColor = p.Line;
		PlayheadColor = p.Accent;
		WarningColor = p.Warning;
		BoxColor = Fade(p.Accent, 0x26);
		Notify();
	}

	bool Dopesheet::IsSelected(int row, int key) const { return Contains(m_Selection, { row, key }); }
	bool Dopesheet::IsRowSelected(int row) const { return std::find(m_SelectedRows.begin(), m_SelectedRows.end(), row) != m_SelectedRows.end(); }
	void Dopesheet::SetSelection(std::vector<KeyRef> keys) { m_Selection = std::move(keys); Notify(); }
	void Dopesheet::ClearSelection() { if (!m_Selection.empty()) { m_Selection.clear(); Notify(); } }
	void Dopesheet::SetSelectedRows(std::vector<int> rows) { m_SelectedRows = std::move(rows); Notify(); }

	float Dopesheet::SnapTime(float time) const {
		if (!Snap || m_Shift || SampleRate <= 0) return std::max(time, 0.f);
		return std::max(std::round(time * SampleRate) / SampleRate, 0.f);
	}

	void Dopesheet::FrameAll(float end) {
		end = std::max(end, .1f);
		if (m_LaneWidth < 50) { m_PendingFrame = end; return; }
		m_PendingFrame = -1;
		PixelsPerSecond = std::clamp((m_LaneWidth - 24) / end, k_MinPixelsPerSecond, k_MaxPixelsPerSecond);
		ViewStart = -12 / PixelsPerSecond;
		Notify();
	}

	void Dopesheet::ZoomAt(float factor, float canvasX) {
		if (!(factor > 0)) return;
		const float local = canvasX - m_LaneX;
		const float anchor = XToTime(local);
		PixelsPerSecond = std::clamp(PixelsPerSecond * factor, k_MinPixelsPerSecond, k_MaxPixelsPerSecond);
		ViewStart = anchor - local / PixelsPerSecond;
		Notify();
	}

	void Dopesheet::Pan(float dx) {
		ViewStart -= dx / PixelsPerSecond;
		Notify();
	}

	bool Dopesheet::OverTimeline(const Document& document, float x, float y) const {
		Rect ruler, body;
		if (!document.GetBounds(RulerKey(), ruler) || !document.GetBounds(m_First + 9, body)) return false;
		return x >= ruler.X && x < ruler.X + ruler.Width && y >= ruler.Y && y < body.Y + body.Height;
	}

	bool Dopesheet::KeyPosition(const Document& document, int row, int key, float& x, float& y) const {
		Rect lanes;
		if (row < 0 || row >= int(Rows.size()) || key < 0 || key >= int(Rows[size_t(row)].Keys.size())) return false;
		if (!document.GetBounds(Lanes ? LanesHostKey() : LanesKey(), lanes)) return false;
		x = lanes.X + TimeToX(Rows[size_t(row)].Keys[size_t(key)]);
		y = lanes.Y + (float(row) + .5f) * RowHeight;
		return true;
	}

	bool Dopesheet::KeyAt(float x, float y, int& row, int& key) const {
		row = int(std::floor(y / RowHeight));
		key = -1;
		if (row < 0 || row >= int(Rows.size()) || Rows[size_t(row)].Group) return false;
		const auto& keys = Rows[size_t(row)].Keys;
		float best = KeyRadius() + 2;
		for (size_t k = 0; k < keys.size(); ++k) {
			const float d = std::abs(TimeToX(keys[k]) - x);
			if (d <= best) { best = d; key = int(k); }
		}
		return key >= 0;
	}

	void Dopesheet::Select(int row, int key, bool add) {
		const KeyRef ref{ row, key };
		const auto it = std::find(m_Selection.begin(), m_Selection.end(), ref);
		if (add) {
			if (it != m_Selection.end()) m_Selection.erase(it);
			else m_Selection.push_back(ref);
		} else if (it == m_Selection.end()) m_Selection = { ref };
		if (SelectionChanged) SelectionChanged();
		Notify();
	}

	void Dopesheet::Scrub(float x) {
		const float time = SnapTime(XToTime(x));
		if (std::abs(time - Time) < 1e-6f) return;
		Time = time;
		if (TimeChanged) TimeChanged(Time);
		Notify();
	}

	void Dopesheet::BuildRuler(WidgetTree& tree) {
		const Funke::UI::Key ruler = RulerKey();
		const float width = std::max(m_LaneWidth, 1.f), height = RulerHeight;
		const float major = NiceStep(PixelsPerSecond, FontSize * 4.5f), minor = major / 5;
		std::string ticks;
		const float first = std::floor(XToTime(0) / minor) * minor, last = XToTime(width);
		int labels = 0;
		const int decimals = StepDecimals(major);
		for (float t = first; t <= last && labels < 64; t += minor) {
			const float x = TimeToX(t);
			const bool isMajor = std::abs(std::remainder(t, major)) < minor * .25f;
			Point(ticks, 'M', x, height - (isMajor ? height * .42f : height * .2f));
			Point(ticks, 'L', x, height);
			if (isMajor && t >= -1e-4f) {
				Widget text = Label(m_First + 64 + Funke::UI::Key(labels++), ruler, MutedTextColor, FontSize - 2);
				text.X = x + 3;
				text.Y = 2;
				tree.Add(text, Number(std::abs(t) < 1e-4f ? 0 : t, decimals));
			}
		}
		const float end = TimeToX(Length);
		if (end < width) {
			Widget dim = Make(m_First + 6, Kind::Box, ruler);
			dim.X = std::max(end, 0.f);
			dim.Width = std::max(width - dim.X, 1.f);
			dim.Background = 0x00000022;
			dim.Options = ExcludeSemantics;
			tree.Add(dim);
		}
		Widget path = Make(m_First + 4, Kind::Path, ruler);
		path.BorderWidth = 1;
		path.BorderColor = MutedTextColor;
		path.Options = ExcludeSemantics;
		tree.Add(path, ticks);
		const float px = TimeToX(Time);
		std::string head;
		Point(head, 'M', px - 5, 0);
		Point(head, 'L', px + 5, 0);
		Point(head, 'L', px + 1, 7);
		Point(head, 'L', px + 1, height);
		Point(head, 'L', px - 1, height);
		Point(head, 'L', px - 1, 7);
		head += 'Z';
		Widget playhead = Make(m_First + 5, Kind::Path, ruler);
		playhead.Background = PlayheadColor;
		playhead.Options = ExcludeSemantics;
		tree.Add(playhead, head);
	}

	void Dopesheet::BuildLanes(WidgetTree& tree, float height) {
		const Funke::UI::Key lanes = LanesKey();
		const float width = std::max(m_LaneWidth, 1.f);
		Widget stack = Make(lanes, Kind::Stack, m_First + 11);
		stack.Height = height;
		stack.Options = PointerEvents | ClipChildren;
		tree.Add(stack, {}, "Keys");
		Widget bands = Make(m_First + 16, Kind::Column, lanes);
		bands.Options = ExcludeSemantics;
		tree.Add(bands);
		for (size_t r = 0; r < Rows.size(); ++r) {
			Widget band = Make(LabelKey(int(r)) + 5, Kind::Box, m_First + 16);
			band.Height = RowHeight;
			band.Background = Rows[r].Group ? GroupColor : IsRowSelected(int(r)) ? Fade(SelectionColor, 0x20) : 0u;
			band.Options = ExcludeSemantics;
			tree.Add(band);
		}
		std::string grid;
		const float major = NiceStep(PixelsPerSecond, FontSize * 4.5f);
		for (float t = std::floor(XToTime(0) / major) * major; t <= XToTime(width); t += major) {
			Point(grid, 'M', TimeToX(t), 0);
			Point(grid, 'L', TimeToX(t), height);
		}
		Widget gridPath = Make(m_First + 14, Kind::Path, lanes);
		gridPath.BorderWidth = 1;
		gridPath.BorderColor = LineColor;
		gridPath.Options = ExcludeSemantics;
		tree.Add(gridPath, grid);
		const float end = TimeToX(Length);
		if (end < width) {
			Widget dim = Make(m_First + 15, Kind::Box, lanes);
			dim.X = std::max(end, 0.f);
			dim.Width = std::max(width - dim.X, 1.f);
			dim.Background = 0x00000026;
			dim.Options = ExcludeSemantics;
			tree.Add(dim);
		}
		const float r = KeyRadius();
		std::string keys, chosen, summary;
		const KeySelection selected(Rows, m_Selection);
		for (size_t row = 0; row < Rows.size(); ++row) {
			const DopesheetRow& data = Rows[row];
			const float y = (float(row) + .5f) * RowHeight;
			if (data.Group) {
				// One mark per distinct key time of the tracks under the group.
				std::vector<float> times;
				for (size_t next = row + 1; next < Rows.size() && !Rows[next].Group; ++next)
					times.insert(times.end(), Rows[next].Keys.begin(), Rows[next].Keys.end());
				std::sort(times.begin(), times.end());
				times.erase(std::unique(times.begin(), times.end(), [](float a, float b) { return std::abs(a - b) < k_SameTime; }), times.end());
				for (float t : times) if (const float x = TimeToX(t); x > -r && x < width + r) Diamond(summary, x, y, r * .75f);
				continue;
			}
			for (size_t k = 0; k < data.Keys.size(); ++k) {
				const float x = TimeToX(data.Keys[k]);
				if (x < -r || x > width + r) continue;
				std::string& out = selected.Has(row, k) ? chosen : keys;
				if (data.Discrete) Square(out, x, y, r * .75f);
				else Diamond(out, x, y, r);
			}
		}
		const uint32_t outline = Background ? Background : 0x00000060;
		auto addKeys = [&](Funke::UI::Key id, const std::string& data, uint32_t fill) {
			Widget path = Make(id, Kind::Path, lanes);
			path.Background = fill;
			path.BorderWidth = 1;
			path.BorderColor = outline;
			path.Options = ExcludeSemantics;
			tree.Add(path, data);
		};
		addKeys(m_First + 21, summary, Fade(MutedTextColor, 0xa0));
		addKeys(m_First + 22, keys, KeyColor);
		addKeys(m_First + 23, chosen, SelectedKeyColor);
		Widget playhead = Make(m_First + 17, Kind::Box, lanes);
		playhead.X = TimeToX(Time) - 1;
		playhead.Width = 2;
		playhead.Background = PlayheadColor;
		playhead.Options = ExcludeSemantics;
		tree.Add(playhead);
		if (m_Mode == Mode::Box && m_Moved) {
			Widget box = Make(m_First + 18, Kind::Box, lanes);
			box.X = std::min(m_DownX, m_BoxX);
			box.Y = std::min(m_DownY, m_BoxY);
			box.Width = std::max(std::abs(m_BoxX - m_DownX), 1.f);
			box.Height = std::max(std::abs(m_BoxY - m_DownY), 1.f);
			box.Background = BoxColor;
			box.BorderWidth = 1;
			box.BorderColor = SelectedKeyColor;
			box.Options = ExcludeSemantics;
			tree.Add(box);
		}
		if (Rows.empty() && !EmptyText.empty()) {
			Widget text = Label(m_First + 19, lanes, MutedTextColor, FontSize);
			text.AlignX = .5f;
			text.AlignY = .3f;
			tree.Add(text, EmptyText);
		}
	}

	void Dopesheet::Build(WidgetTree& tree, Funke::UI::Key parent) {
		Widget root = Make(m_First, Kind::Column, parent);
		root.Background = Background;
		root.Options = RootOptions(ClipChildren);
		tree.Add(root, {}, Kit::Text("dopesheet.name", "Dopesheet"));
		Widget top = Make(m_First + 1, Kind::Row, m_First);
		top.Height = RulerHeight;
		tree.Add(top);
		Widget head = Make(m_First + 2, Kind::Row, m_First + 1);
		head.Width = LabelWidth;
		head.AlignY = .5f;
		head.Padding = 2;
		head.Gap = 4;
		tree.Add(head);
		if (Header) Header(tree, m_First + 2);
		Widget divider = Make(m_First + 7, Kind::Box, m_First + 1);
		divider.Width = 1;
		divider.Background = LineColor;
		divider.Options = ExcludeSemantics;
		tree.Add(divider);
		Widget ruler = Make(RulerKey(), Kind::Stack, m_First + 1);
		ruler.Background = RulerColor;
		ruler.Options = PointerEvents | ClipChildren;
		tree.Add(ruler, {}, Kit::Text("dopesheet.ruler", "Time ruler"));
		BuildRuler(tree);
		Widget rule = Make(m_First + 8, Kind::Box, m_First);
		rule.Height = 1;
		rule.Background = LineColor;
		rule.Options = ExcludeSemantics;
		tree.Add(rule);

		const float height = std::max(float(Rows.size()) * RowHeight, m_ViewHeight);
		Widget body = Make(m_First + 9, Kind::Row, m_First);
		tree.Add(body);
		Widget scroll = Make(ScrollKey(), Kind::Scroll, m_First + 9);
		if (Lanes) scroll.Width = LabelWidth;
		tree.Add(scroll);
		Widget inner = Make(m_First + 11, Kind::Row, ScrollKey());
		inner.Height = height;
		tree.Add(inner);
		Widget labels = Make(m_First + 12, Kind::Column, m_First + 11);
		labels.Width = LabelWidth;
		labels.Height = height;
		tree.Add(labels);
		for (size_t r = 0; r < Rows.size(); ++r) {
			const DopesheetRow& row = Rows[r];
			const Funke::UI::Key key = LabelKey(int(r));
			Widget box = Make(key, Kind::Row, m_First + 12);
			box.Height = RowHeight;
			box.AlignY = .5f;
			box.Gap = 6;
			box.Options = PointerEvents;
			box.Background = row.Group ? GroupColor : IsRowSelected(int(r)) ? SelectionColor : 0u;
			tree.Add(box, {}, row.Label, row.Tooltip);
			Widget indent = Make(key + 1, Kind::Box, key);
			indent.Width = row.Group ? 2.f : 12.f;
			indent.Options = ExcludeSemantics;
			tree.Add(indent);
			if (row.Color && !row.Group) {
				Widget dot = Make(key + 2, Kind::Box, key);
				dot.Width = dot.Height = 6;
				dot.Radius = 3;
				dot.AlignY = .5f;
				dot.Background = row.Color;
				dot.Options = ExcludeSemantics;
				tree.Add(dot);
			}
			Widget text = Label(key + 3, key, row.Warning ? WarningColor : row.Group ? MutedTextColor : TextColor, FontSize);
			text.Width = 0;
			text.AlignY = .5f;
			if (row.Group) text.Style = Bold;
			tree.Add(text, row.Label);
			if (!row.Detail.empty()) {
				Widget detail = Label(key + 4, key, MutedTextColor, FontSize - 1);
				detail.AlignY = .5f;
				tree.Add(detail, row.Detail);
			}
			Widget pad = Make(key + 6, Kind::Box, key);
			pad.Width = 4;
			pad.Options = ExcludeSemantics;
			tree.Add(pad);
		}
		Widget line = Make(m_First + 24, Kind::Box, m_First + 11);
		line.Width = 1;
		line.Height = height;
		line.Background = LineColor;
		line.Options = ExcludeSemantics;
		tree.Add(line);
		if (Lanes) {
			Widget hostLine = Make(m_First + 25, Kind::Box, m_First + 9);
			hostLine.Width = 1;
			hostLine.Background = LineColor;
			hostLine.Options = ExcludeSemantics;
			tree.Add(hostLine);
			Widget host = Make(LanesHostKey(), Kind::Stack, m_First + 9);
			host.Options = ClipChildren;
			tree.Add(host);
			Lanes(tree, LanesHostKey());
		} else BuildLanes(tree, height);
	}

	void Dopesheet::Update(Document& document, float dt) {
		m_Clock += dt;
		Rect r;
		if (document.GetBounds(RulerKey(), r)) {
			m_LaneX = r.X;
			if (std::abs(r.Width - m_LaneWidth) > .5f) { m_LaneWidth = r.Width; Notify(); }
		}
		if (document.GetBounds(ScrollKey(), r) && std::abs(r.Height - m_ViewHeight) > .5f) { m_ViewHeight = r.Height; Notify(); }
		if (m_PendingFrame > 0 && m_LaneWidth >= 50) FrameAll(m_PendingFrame);
	}

	bool Dopesheet::HandleKeys(Document&, const Keys& keys) {
		m_Ctrl = keys.Ctrl();
		m_Shift = keys.Shift();
		return false;
	}

	bool Dopesheet::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		if (e.Id == RulerKey()) {
			Rect b;
			if (!document.GetBounds(RulerKey(), b)) return true;
			if (e.Type == EventType::PointerDown) {
				document.ClaimPointer(e.Id);
				m_Mode = Mode::Scrub;
				Scrub(e.X - b.X);
			} else if (e.Type == EventType::PointerMove && m_Mode == Mode::Scrub) Scrub(e.X - b.X);
			else if (e.Type == EventType::PointerUp && m_Mode == Mode::Scrub) m_Mode = Mode::None;
			return true;
		}
		if (e.Id >= LabelKey(0) && e.Id < LabelKey(0) + Funke::UI::Key(Rows.size()) * 8 && (e.Id - LabelKey(0)) % 8 == 0) {
			const int row = int((e.Id - LabelKey(0)) / 8);
			if (e.Type == EventType::PointerDown && !Rows[size_t(row)].Group) {
				if (m_Ctrl) {
					if (IsRowSelected(row)) std::erase(m_SelectedRows, row);
					else m_SelectedRows.push_back(row);
				} else m_SelectedRows = { row };
				if (RowSelectionChanged) RowSelectionChanged();
				Notify();
			} else if (e.Type == EventType::ContextMenu && RowContextMenu) RowContextMenu(row, e.X, e.Y);
			return true;
		}
		if (e.Id != LanesKey()) return true;
		Rect b;
		if (!document.GetBounds(LanesKey(), b)) return true;
		const float x = e.X - b.X, y = e.Y - b.Y;
		int row = -1, key = -1;
		switch (e.Type) {
		case EventType::PointerDown: {
			document.ClaimPointer(e.Id);
			const bool twice = m_Clock - m_LastDown < k_DoubleClick && std::abs(e.X - m_LastDownX) < 5 && std::abs(e.Y - m_LastDownY) < 5;
			m_LastDown = twice ? -1 : m_Clock;
			m_LastDownX = e.X;
			m_LastDownY = e.Y;
			m_DownX = m_BoxX = x;
			m_DownY = m_BoxY = y;
			m_Moved = false;
			m_Delta = 0;
			const bool hit = KeyAt(x, y, row, key);
			if (twice && !hit) {
				m_Mode = Mode::None;
				row = int(std::floor(y / RowHeight));
				if (row >= 0 && row < int(Rows.size()) && !Rows[size_t(row)].Group && KeyRequested && !m_ReadOnly) KeyRequested(row, SnapTime(XToTime(x)));
				return true;
			}
			if (hit) {
				Select(row, key, m_Ctrl);
				if (!IsSelected(row, key) || m_ReadOnly) { m_Mode = Mode::None; return true; }
				m_Mode = Mode::Keys;
				m_Origins.clear();
				for (const KeyRef& ref : m_Selection) m_Origins.push_back(Rows[size_t(ref.Row)].Keys[size_t(ref.Key)]);
			} else {
				if (!m_Ctrl && !m_Selection.empty()) {
					m_Selection.clear();
					if (SelectionChanged) SelectionChanged();
					Notify();
				}
				m_Mode = Mode::Box;
			}
			return true;
		}
		case EventType::PointerMove:
			if (m_Mode == Mode::Keys) {
				if (!m_Moved && std::abs(x - m_DownX) < 3) return true;
				float delta = XToTime(x) - XToTime(m_DownX);
				if (Snap && !m_Shift && SampleRate > 0) delta = std::round(delta * SampleRate) / SampleRate;
				float earliest = 0;
				for (size_t i = 0; i < m_Origins.size(); ++i) earliest = i == 0 ? m_Origins[i] : std::min(earliest, m_Origins[i]);
				delta = std::max(delta, -earliest);
				if (!m_Moved) { m_Moved = true; if (MoveBegan) MoveBegan(); }
				if (std::abs(delta - m_Delta) < 1e-6f) return true;
				m_Delta = delta;
				for (size_t i = 0; i < m_Selection.size() && i < m_Origins.size(); ++i)
					Rows[size_t(m_Selection[i].Row)].Keys[size_t(m_Selection[i].Key)] = m_Origins[i] + delta;
				if (KeysMoved) KeysMoved(delta);
				Notify();
			} else if (m_Mode == Mode::Box) {
				m_BoxX = x;
				m_BoxY = y;
				if (!m_Moved && std::abs(x - m_DownX) + std::abs(y - m_DownY) < 4) return true;
				m_Moved = true;
				Notify();
			}
			return true;
		case EventType::PointerUp:
			if (m_Mode == Mode::Keys && m_Moved && MoveEnded) MoveEnded(m_Delta);
			else if (m_Mode == Mode::Box) {
				if (m_Moved) {
					const float x0 = std::min(m_DownX, m_BoxX), x1 = std::max(m_DownX, m_BoxX);
					const float y0 = std::min(m_DownY, m_BoxY), y1 = std::max(m_DownY, m_BoxY);
					const KeySelection selected(Rows, m_Selection);
					for (size_t r = 0; r < Rows.size(); ++r) {
						const float yc = (float(r) + .5f) * RowHeight;
						if (Rows[r].Group || yc < y0 || yc > y1) continue;
						for (size_t k = 0; k < Rows[r].Keys.size(); ++k) {
							const float kx = TimeToX(Rows[r].Keys[k]);
							if (kx >= x0 && kx <= x1 && !selected.Has(r, k)) m_Selection.push_back({ int(r), int(k) });
						}
					}
					if (SelectionChanged) SelectionChanged();
				} else if (!m_Ctrl) Scrub(x);
			}
			m_Mode = Mode::None;
			m_Moved = false;
			Notify();
			return true;
		case EventType::ContextMenu:
			if (KeyAt(x, y, row, key)) {
				if (!IsSelected(row, key)) Select(row, key, false);
				if (KeyContextMenu) KeyContextMenu(row, key, e.X, e.Y);
			} else {
				row = int(std::floor(y / RowHeight));
				if (row >= 0 && row < int(Rows.size()) && RowContextMenu) RowContextMenu(row, e.X, e.Y);
			}
			return true;
		default: return true;
		}
	}

	// ---- curve editor ----

	CurveEditor::CurveEditor(Funke::UI::Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void CurveEditor::Apply(const Palette& p) {
		ApplyGlass(p);
		Background = p.IsDark ? 0x00000026 : 0xffffff60;
		GridColor = p.Line;
		AxisColor = p.IsDark ? 0xffffff30 : 0x00000030;
		MutedTextColor = p.MutedText;
		SelectedKeyColor = p.Accent;
		HandleColor = p.Warning;
		PlayheadColor = p.Accent;
		DimColor = 0x00000026;
		Notify();
	}

	bool CurveEditor::IsSelected(int curve, int key) const { return Contains(m_Selection, { curve, key }); }
	void CurveEditor::SetSelection(std::vector<KeyRef> keys) { m_Selection = std::move(keys); Notify(); }
	void CurveEditor::ClearSelection() { if (!m_Selection.empty()) { m_Selection.clear(); Notify(); } }

	float CurveEditor::ValueToY(float value) const {
		const float span = std::max(ValueMax - ValueMin, 1e-5f);
		return m_Height - (value - ValueMin) / span * m_Height;
	}
	float CurveEditor::YToValue(float y) const {
		const float span = std::max(ValueMax - ValueMin, 1e-5f);
		return ValueMin + (m_Height - y) / std::max(m_Height, 1.f) * span;
	}

	float CurveEditor::Sample(int curve, float time) const {
		if (Sampler) return Sampler(curve, time);
		return EvaluateCurve(Curves[size_t(curve)].Keys, time);
	}

	void CurveEditor::FrameAll(bool values) {
		if (m_Width < 50 || m_Height < 20) { m_PendingFrame = true; m_PendingValues = values; return; }
		m_PendingFrame = false;
		float end = std::max(Length, .1f);
		for (const CurveTrack& c : Curves) if (!c.Keys.empty()) end = std::max(end, c.Keys.back().Time);
		PixelsPerSecond = std::clamp((m_Width - 24) / end, k_MinPixelsPerSecond, k_MaxPixelsPerSecond);
		ViewStart = -12 / PixelsPerSecond;
		if (values) {
			float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
			for (int c = 0; c < int(Curves.size()); ++c) {
				if (Curves[size_t(c)].Keys.empty()) continue;
				for (int i = 0; i <= 64; ++i) {
					const float v = Sample(c, end * float(i) / 64);
					lo = std::min(lo, v);
					hi = std::max(hi, v);
				}
				for (const CurveKey& k : Curves[size_t(c)].Keys) { lo = std::min(lo, k.Value); hi = std::max(hi, k.Value); }
			}
			if (lo > hi) { lo = -1; hi = 1; }
			if (hi - lo < 1e-3f) { lo -= .5f; hi += .5f; }
			const float pad = (hi - lo) * .12f;
			ValueMin = lo - pad;
			ValueMax = hi + pad;
		}
		Notify();
	}

	void CurveEditor::ZoomAt(float factor, float canvasX, float canvasY, bool values) {
		if (!(factor > 0)) return;
		if (values) {
			const float anchor = YToValue(canvasY - m_Y);
			ValueMin = anchor - (anchor - ValueMin) / factor;
			ValueMax = anchor + (ValueMax - anchor) / factor;
		} else {
			const float local = canvasX - m_X;
			const float anchor = XToTime(local);
			PixelsPerSecond = std::clamp(PixelsPerSecond * factor, k_MinPixelsPerSecond, k_MaxPixelsPerSecond);
			ViewStart = anchor - local / PixelsPerSecond;
		}
		Notify();
	}

	void CurveEditor::Pan(float dx, float dy) {
		ViewStart -= dx / PixelsPerSecond;
		const float dv = dy / std::max(m_Height, 1.f) * (ValueMax - ValueMin);
		ValueMin += dv;
		ValueMax += dv;
		Notify();
	}

	bool CurveEditor::KeyPosition(const Document& document, int curve, int key, float& x, float& y) const {
		Rect b;
		if (curve < 0 || curve >= int(Curves.size()) || key < 0 || key >= int(Curves[size_t(curve)].Keys.size()) || !document.GetBounds(m_First, b)) return false;
		const CurveKey& k = Curves[size_t(curve)].Keys[size_t(key)];
		x = b.X + TimeToX(k.Time);
		y = b.Y + ValueToY(k.Value);
		return true;
	}

	bool CurveEditor::HandleOffset(int side, float& dx, float& dy) const {
		if (m_Selection.size() != 1) return false;
		const KeyRef ref = m_Selection.front();
		if (ref.Row < 0 || ref.Row >= int(Curves.size())) return false;
		const auto& keys = Curves[size_t(ref.Row)].Keys;
		if (ref.Key < 0 || ref.Key >= int(keys.size())) return false;
		const CurveKey& k = keys[size_t(ref.Key)];
		// The out handle shapes the segment after a Bezier key, the in handle the one before it after a Bezier key.
		if (side > 0 && (k.Interpolation != CurveInterpolation::Bezier || ref.Key + 1 >= int(keys.size()))) return false;
		if (side < 0 && (ref.Key == 0 || keys[size_t(ref.Key - 1)].Interpolation != CurveInterpolation::Bezier)) return false;
		const float slope = side > 0 ? k.OutTangent : k.InTangent;
		const float ppv = m_Height / std::max(ValueMax - ValueMin, 1e-5f);
		float x = PixelsPerSecond * float(side), y = -slope * ppv * float(side);
		const float length = std::sqrt(x * x + y * y);
		dx = length > 0 ? x / length * HandleLength : HandleLength * float(side);
		dy = length > 0 ? y / length * HandleLength : 0;
		return true;
	}

	bool CurveEditor::HandlePosition(const Document& document, int side, float& x, float& y) const {
		float dx = 0, dy = 0;
		Rect b;
		if (!HandleOffset(side, dx, dy) || !document.GetBounds(m_First, b)) return false;
		const CurveKey& k = Curves[size_t(m_Selection.front().Row)].Keys[size_t(m_Selection.front().Key)];
		x = b.X + TimeToX(k.Time) + dx;
		y = b.Y + ValueToY(k.Value) + dy;
		return true;
	}

	bool CurveEditor::KeyAt(float x, float y, int& curve, int& key) const {
		float best = KeyRadius + 4;
		curve = key = -1;
		for (size_t c = 0; c < Curves.size(); ++c)
			for (size_t k = 0; k < Curves[c].Keys.size(); ++k) {
				const CurveKey& data = Curves[c].Keys[k];
				const float d = std::max(std::abs(TimeToX(data.Time) - x), std::abs(ValueToY(data.Value) - y));
				if (d <= best) { best = d; curve = int(c); key = int(k); }
			}
		return key >= 0;
	}

	void CurveEditor::Select(int curve, int key, bool add) {
		const KeyRef ref{ curve, key };
		const auto it = std::find(m_Selection.begin(), m_Selection.end(), ref);
		if (add) {
			if (it != m_Selection.end()) m_Selection.erase(it);
			else m_Selection.push_back(ref);
		} else if (it == m_Selection.end()) m_Selection = { ref };
		if (SelectionChanged) SelectionChanged();
		Notify();
	}

	void CurveEditor::SortKeys() {
		std::vector<KeyRef> remapped;
		const KeySelection selected(Curves, m_Selection);
		for (size_t c = 0; c < Curves.size(); ++c) {
			auto& keys = Curves[c].Keys;
			std::vector<size_t> order(keys.size());
			std::iota(order.begin(), order.end(), size_t(0));
			std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return keys[a].Time < keys[b].Time; });
			std::vector<CurveKey> sorted;
			sorted.reserve(keys.size());
			for (size_t i = 0; i < order.size(); ++i) {
				sorted.push_back(keys[order[i]]);
				if (selected.Has(c, order[i])) remapped.push_back({ int(c), int(i) });
			}
			keys = std::move(sorted);
		}
		m_Selection = std::move(remapped);
	}

	void CurveEditor::Build(WidgetTree& tree, Funke::UI::Key parent) {
		Widget canvas = Make(m_First, Kind::Stack, parent);
		canvas.Background = Background;
		canvas.Options = RootOptions(PointerEvents | ClipChildren);
		tree.Add(canvas, {}, Kit::Text("curveEditor.name", "Curve editor"));
		const float width = std::max(m_Width, 1.f), height = std::max(m_Height, 1.f);
		std::string grid, axis;
		const float timeStep = NiceStep(PixelsPerSecond, FontSize * 6);
		for (float t = std::floor(XToTime(0) / timeStep) * timeStep; t <= XToTime(width); t += timeStep) {
			Point(grid, 'M', TimeToX(t), 0);
			Point(grid, 'L', TimeToX(t), height);
		}
		const float ppv = height / std::max(ValueMax - ValueMin, 1e-5f);
		constexpr int k_MaxLabels = 32;
		// Tall views take a wider step, so the labels reach the top.
		const float valueStep = NiceStep(ppv, std::max(FontSize * 2.6f, height / (k_MaxLabels - 2)));
		int labels = 0;
		const int decimals = StepDecimals(valueStep);
		for (float v = std::floor(ValueMin / valueStep) * valueStep; v <= ValueMax && labels < k_MaxLabels; v += valueStep) {
			const float y = ValueToY(v);
			const bool zero = std::abs(v) < valueStep * .01f;
			Point(zero ? axis : grid, 'M', 0, y);
			Point(zero ? axis : grid, 'L', width, y);
			Widget text = Label(m_First + 16 + Funke::UI::Key(labels++), m_First, MutedTextColor, FontSize);
			text.X = 4;
			text.Y = y - FontSize - 2;
			tree.Add(text, Number(zero ? 0 : v, decimals));
		}
		Widget gridPath = Make(m_First + 1, Kind::Path, m_First);
		gridPath.BorderWidth = 1;
		gridPath.BorderColor = GridColor;
		gridPath.Options = ExcludeSemantics;
		tree.Add(gridPath, grid);
		Widget axisPath = Make(m_First + 8, Kind::Path, m_First);
		axisPath.BorderWidth = 1;
		axisPath.BorderColor = AxisColor;
		axisPath.Options = ExcludeSemantics;
		tree.Add(axisPath, axis);
		if (Length > 0 && TimeToX(Length) < width) {
			Widget dim = Make(m_First + 2, Kind::Box, m_First);
			dim.X = std::max(TimeToX(Length), 0.f);
			dim.Width = std::max(width - dim.X, 1.f);
			dim.Background = DimColor;
			dim.Options = ExcludeSemantics;
			tree.Add(dim);
		}
		const int curves = std::min(int(Curves.size()), 500);
		std::string chosen;
		const KeySelection selected(Curves, m_Selection);
		for (int c = 0; c < curves; ++c) {
			const CurveTrack& track = Curves[size_t(c)];
			const uint32_t color = track.Color ? track.Color : SelectedKeyColor;
			std::string line, dots;
			if (!track.Keys.empty()) {
				for (float x = 0; x <= width + 3; x += 3) Point(line, x == 0 ? 'M' : 'L', x, ValueToY(Sample(c, XToTime(x))));
			}
			for (size_t k = 0; k < track.Keys.size(); ++k) {
				const float x = TimeToX(track.Keys[k].Time), y = ValueToY(track.Keys[k].Value);
				if (x < -KeyRadius || x > width + KeyRadius) continue;
				if (selected.Has(size_t(c), k)) Circle(chosen, x, y, KeyRadius + 1);
				else Circle(dots, x, y, KeyRadius);
			}
			Widget curve = Make(m_First + 256 + Funke::UI::Key(c) * 2, Kind::Path, m_First);
			curve.BorderWidth = LineWidth;
			curve.BorderColor = color;
			curve.Options = ExcludeSemantics;
			tree.Add(curve, line);
			Widget keys = Make(m_First + 257 + Funke::UI::Key(c) * 2, Kind::Path, m_First);
			keys.Background = color;
			keys.BorderWidth = 1;
			keys.BorderColor = 0x00000080;
			keys.Options = ExcludeSemantics;
			tree.Add(keys, dots);
		}
		Widget chosenKeys = Make(m_First + 3, Kind::Path, m_First);
		chosenKeys.Background = SelectedKeyColor;
		chosenKeys.BorderWidth = 1.5f;
		chosenKeys.BorderColor = 0xffffffd0;
		chosenKeys.Options = ExcludeSemantics;
		tree.Add(chosenKeys, chosen);
		std::string handleLines, handleDots;
		for (int side : { -1, 1 }) {
			float dx = 0, dy = 0;
			if (!HandleOffset(side, dx, dy)) continue;
			const CurveKey& k = Curves[size_t(m_Selection.front().Row)].Keys[size_t(m_Selection.front().Key)];
			const float x = TimeToX(k.Time), y = ValueToY(k.Value);
			Point(handleLines, 'M', x, y);
			Point(handleLines, 'L', x + dx, y + dy);
			Circle(handleDots, x + dx, y + dy, 3.5f);
		}
		Widget lines = Make(m_First + 4, Kind::Path, m_First);
		lines.BorderWidth = 1.2f;
		lines.BorderColor = HandleColor;
		lines.Options = ExcludeSemantics;
		tree.Add(lines, handleLines);
		Widget dots = Make(m_First + 5, Kind::Path, m_First);
		dots.Background = HandleColor;
		dots.Options = ExcludeSemantics;
		tree.Add(dots, handleDots);
		Widget playhead = Make(m_First + 6, Kind::Box, m_First);
		playhead.X = TimeToX(Time) - 1;
		playhead.Width = 2;
		playhead.Background = PlayheadColor;
		playhead.Options = ExcludeSemantics;
		tree.Add(playhead);
		if (Curves.empty() && !EmptyText.empty()) {
			Widget text = Label(m_First + 7, m_First, MutedTextColor, FontSize + 2);
			text.AlignX = text.AlignY = .5f;
			tree.Add(text, EmptyText);
		}
	}

	void CurveEditor::Update(Document& document, float) {
		Rect b;
		if (!document.GetBounds(m_First, b)) return;
		m_X = b.X;
		m_Y = b.Y;
		if (std::abs(b.Width - m_Width) > .5f || std::abs(b.Height - m_Height) > .5f) {
			m_Width = b.Width;
			m_Height = b.Height;
			Notify();
		}
		if (m_PendingFrame && m_Width >= 50 && m_Height >= 20) FrameAll(m_PendingValues);
	}

	bool CurveEditor::HandleKeys(Document&, const Keys& keys) {
		m_Ctrl = keys.Ctrl();
		m_Shift = keys.Shift();
		return false;
	}

	bool CurveEditor::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled || e.Id != m_First) return true;
		Rect b;
		if (!document.GetBounds(m_First, b)) return true;
		const float x = e.X - b.X, y = e.Y - b.Y;
		switch (e.Type) {
		case EventType::PointerDown: {
			document.ClaimPointer(e.Id);
			m_DownX = x;
			m_DownY = y;
			m_Started = false;
			m_Mode = Mode::None;
			for (int side : { -1, 1 }) {
				float dx = 0, dy = 0;
				if (m_ReadOnly || !HandleOffset(side, dx, dy)) continue;
				const CurveKey& k = Curves[size_t(m_Selection.front().Row)].Keys[size_t(m_Selection.front().Key)];
				if (std::abs(TimeToX(k.Time) + dx - x) <= 6 && std::abs(ValueToY(k.Value) + dy - y) <= 6) {
					m_Mode = side < 0 ? Mode::InTangent : Mode::OutTangent;
					return true;
				}
			}
			int curve = -1, key = -1;
			if (KeyAt(x, y, curve, key)) {
				Select(curve, key, m_Ctrl);
				if (!IsSelected(curve, key) || m_ReadOnly) return true;
				m_Mode = Mode::Keys;
				m_OriginTimes.clear();
				m_OriginValues.clear();
				for (const KeyRef& ref : m_Selection) {
					const CurveKey& k = Curves[size_t(ref.Row)].Keys[size_t(ref.Key)];
					m_OriginTimes.push_back(k.Time);
					m_OriginValues.push_back(k.Value);
				}
				return true;
			}
			if (!m_Ctrl && !m_Selection.empty()) {
				m_Selection.clear();
				if (SelectionChanged) SelectionChanged();
			}
			float time = std::max(XToTime(x), 0.f);
			if (SnapStep > 0 && !m_Shift) time = std::round(time / SnapStep) * SnapStep;
			Time = time;
			if (TimeChanged) TimeChanged(Time);
			Notify();
			return true;
		}
		case EventType::PointerMove: {
			if (m_Mode == Mode::None) return true;
			if (!m_Started && std::abs(x - m_DownX) < 2 && std::abs(y - m_DownY) < 2) return true;
			if (!m_Started) { m_Started = true; if (EditBegan) EditBegan(); }
			const float ppv = std::max(m_Height, 1.f) / std::max(ValueMax - ValueMin, 1e-5f);
			if (m_Mode == Mode::Keys) {
				float dt = XToTime(x) - XToTime(m_DownX);
				if (SnapStep > 0 && !m_Shift) dt = std::round(dt / SnapStep) * SnapStep;
				// The keys keep their distances: the earliest one stops all of them at 0.
				for (float origin : m_OriginTimes) dt = std::max(dt, -origin);
				const float dv = (m_DownY - y) / ppv;
				for (size_t i = 0; i < m_Selection.size() && i < m_OriginTimes.size(); ++i) {
					CurveKey& k = Curves[size_t(m_Selection[i].Row)].Keys[size_t(m_Selection[i].Key)];
					k.Time = std::max(m_OriginTimes[i] + dt, 0.f);
					k.Value = m_OriginValues[i] + dv;
				}
			} else {
				CurveKey& k = Curves[size_t(m_Selection.front().Row)].Keys[size_t(m_Selection.front().Key)];
				const bool out = m_Mode == Mode::OutTangent;
				float dx = (x - TimeToX(k.Time)) / PixelsPerSecond;
				const float dy = (ValueToY(k.Value) - y) / ppv;
				// The handle stays on its side of the key.
				dx = out ? std::max(dx, 1e-4f) : std::min(dx, -1e-4f);
				const float slope = dy / dx;
				if (out) k.OutTangent = slope;
				else k.InTangent = slope;
				if (!m_Ctrl) k.InTangent = k.OutTangent = slope;
			}
			if (Edited) Edited();
			Notify();
			return true;
		}
		case EventType::PointerUp:
			if (m_Started) {
				if (m_Mode == Mode::Keys) SortKeys();
				if (EditEnded) EditEnded();
			}
			m_Mode = Mode::None;
			m_Started = false;
			Notify();
			return true;
		case EventType::ContextMenu: {
			int curve = -1, key = -1;
			if (KeyAt(x, y, curve, key)) {
				if (!IsSelected(curve, key)) Select(curve, key, false);
				if (KeyContextMenu) KeyContextMenu(curve, key, e.X, e.Y);
			}
			return true;
		}
		default: return true;
		}
	}
}

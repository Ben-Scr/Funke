#include "KitInternal.hpp"
#include <cctype>
#include <cstdio>
#include <unordered_set>

namespace Funke::UI::Kit {
	using namespace Detail;

	// ---- palette ----

	Palette Palette::Dark() { return {}; }

	Palette Palette::Light() {
		Palette p;
		p.Background = 0xf4f6faff; p.Panel = 0xffffffff; p.Surface = 0xe9edf3ff;
		p.Text = 0x1b2330ff; p.MutedText = 0x5f6b7dff; p.Accent = 0x16967cff; p.OnAccent = 0xffffffff;
		p.Border = 0xc9d1dcff; p.Line = 0x0000001a; p.IsDark = false;
		p.Highlight = 0xe3e9f1ff; p.Popup = 0xffffffff; p.Shadow = 0x1b233040;
		p.Success = 0x16967cff; p.Warning = 0xb7860bff; p.Error = 0xc93c3cff; p.Info = 0x1f6fd1ff;
		p.AxisX = 0xc93c3cff; p.AxisY = 0x2f9a4fff; p.AxisZ = 0x1f6fd1ff; p.AxisW = 0x7a5cc8ff;
		return p;
	}

	// The ImGui theme's colors (ImGuiContextLayer ApplyFunkeThemeColors): chrome for menu and tab bars, bg for
	// panels, surface for fields and headers, surfaceHi/surfaceAct for hover and press, popup, text, accent and tones.
	Palette Palette::FunkeEditorDark() {
		Palette p;
		// Active tabs share the panel fill. Keep the strip darker and preserve field contrast.
		p.Background = 0x17181aff; p.Panel = 0x1f2023ff; p.Surface = 0x2b2d31ff;
		p.Text = 0xdcdee3ff; p.MutedText = 0x8f929bff; p.Accent = 0x5b8defff; p.OnAccent = 0xffffffff;
		p.Border = 0x37393eff; p.Line = 0xffffff12; p.IsDark = true;
		p.Highlight = 0x2f3136ff; p.Popup = 0x25262aff; p.Shadow = 0x00000080;
		p.Success = 0x79b56fff; p.Warning = 0xdca94bff; p.Error = 0xe2655eff; p.Info = 0x6fa3e0ff;
		p.AxisX = 0xe0685aff; p.AxisY = 0x7fb974ff; p.AxisZ = 0x6fa3e0ff; p.AxisW = 0xa893e0ff;
		p.Hover = 0x303237ff; p.Pressed = 0x3a3c42ff; p.Link = 0x6fa3e0ff; p.Focus = 0x7aa3f2ff;
		p.Field = 0x17181aff; p.Seam = 0x0e0f10ff;
		return p;
	}

	Palette Palette::FunkeEditorLight() {
		Palette p;
		p.Background = 0xe4e5e8ff; p.Panel = 0xf4f5f6ff; p.Surface = 0xe6e7eaff;
		p.Text = 0x212327ff; p.MutedText = 0x676b74ff; p.Accent = 0x2f6bdbff; p.OnAccent = 0xffffffff;
		p.Border = 0xcccfd5ff; p.Line = 0x1a24381f; p.IsDark = false;
		p.Highlight = 0xe2e4e8ff; p.Popup = 0xffffffff; p.Shadow = 0x1f263340;
		p.Field = 0xffffffff; p.Seam = 0xc6c9cfff;
		p.Success = 0x368830ff; p.Warning = 0xb07205ff; p.Error = 0xc43338ff; p.Info = 0x1f6bc7ff;
		p.AxisX = 0xc43426ff; p.AxisY = 0x3a8c2eff; p.AxisZ = 0x2868baff; p.AxisW = 0x7a5cc8ff;
		p.Hover = 0xd7dae0ff; p.Pressed = 0xc9cdd5ff; p.Link = 0x1f6bc7ff; p.Focus = 0x2f6bdbff;
		return p;
	}

	// The editor's Liquid Glass theme, in Funke.UI's own glass style (the showcase's Liquid glass screen): clear, frosted
	// panels with the renderer's light rim and no outlines, white-tinted liquid controls, white text, over a deep
	// plain dark background like the editor's own: no colored scene behind the glass.
	Palette Palette::FunkeEditorLiquid() {
		Palette p = FunkeEditorDark();
		p.BackdropEnd = 0;
		p.Field = p.Seam = 0;
		p.Background = 0x0f0f0fff;
		p.Panel = 0xffffff12; p.Surface = 0xffffff1c;
		p.Text = 0xffffffff; p.MutedText = 0xc4cbdcff; p.Accent = 0x5fa2ffff; p.OnAccent = 0xffffffff;
		p.Border = 0xffffff2e; p.Line = 0xffffff1f;
		p.Highlight = 0xffffff26; p.Popup = 0x1c1d20c8; p.Shadow = 0x00000060;
		p.Hover = 0xffffff30; p.Pressed = 0xffffff42; p.Link = 0x8cc4ffff; p.Focus = 0xcfe1ffff;
		p.Glass = 18; p.GlassRefraction = 18; p.GlassEdge = 0; p.Roundness = 1.7f;
		for (uint32_t& light : p.Backdrop) light = 0;
		return p;
	}

	void AddBackdrop(WidgetTree& tree, Key first, Key parent, const Palette& palette) {
		Widget base = Make(first, Kind::Stack, parent);
		base.Background = palette.Background;
		if (palette.BackdropEnd) {
			base.BackgroundEnd = palette.BackdropEnd;
			base.Style |= RadialGradient;
		}
		base.Options = ExcludeSemantics | ClipChildren;
		tree.Add(base);
		// Where each light sits (fractions of the area) and how large it is (fraction of the shorter side): spread
		// so every panel of a usual layout has some color behind it.
		struct Light { float X, Y, Size; };
		static constexpr Light k_Lights[5] = { { .08f, .12f, .9f }, { .92f, .18f, .8f }, { .3f, .95f, .85f }, { .75f, .82f, .75f }, { .55f, .4f, .5f } };
		for (int i = 0; i < 5; ++i) {
			const uint32_t color = palette.Backdrop[i];
			if (!(color & 255)) continue;
			// A blurred shadow of an empty round box is a soft blob of light; shadows are drawn analytically, so they cost
			// no blur pass.
			Widget light = Make(first + 1 + Key(i), Kind::Box, first);
			light.AlignX = k_Lights[i].X;
			light.AlignY = k_Lights[i].Y;
			light.WidthPercent = 60 * k_Lights[i].Size;
			light.HeightPercent = 75 * k_Lights[i].Size;
			light.Radius = 4000;
			light.ShadowColor = Fade(color, std::min(255u, (color & 255) * 3 / 4));
			light.ShadowBlur = 220;
			light.Options = ExcludeSemantics;
			tree.Add(light);
		}
	}

	void Liquefy(WidgetTree& tree, const Palette& palette) {
		if (!palette.IsGlass()) return;
		// The showcase's liquid controls, but clear: what is behind them is the panels' glass, already frosted, so a
		// second blur would change little and cost two passes per run of controls. They bend it with the light rim.
		const float blur = 0, bend = palette.GlassRefraction * .7f + 4;
		auto tone = [&](uint32_t c) {
			return c && (c == palette.Surface || c == palette.Highlight || c == palette.Hover || c == palette.Pressed);
		};
		// Pills made glass here, and plain layout inside them: a field inside a glass pill (a search box) is part of that
		// glass rather than a second lens stacked on it.
		std::unordered_set<Key> pills;
		for (Widget& w : tree.MutableNodes()) {
			const bool inPill = w.Parent && pills.contains(w.Parent);
			if (inPill && !w.Background && (w.Type == Kind::Row || w.Type == Kind::Column || w.Type == Kind::Stack)) pills.insert(w.Id);
			if (w.BackdropBlur > 0 || w.Refraction > 0 || (w.Options & Headless) || (w.Style & AlphaPreview)) continue;
			switch (w.Type) {
			case Kind::Button: case Kind::TextField: case Kind::Dropdown:
				// Nearly clear buttons (icon buttons, menu rows) stay clear: a lens on every one would be noise.
				if (w.Background && (w.Background & 255) < 8) continue;
				if (inPill) {
					if (!w.Background || tone(w.Background)) w.Background = k_Clear;
					if (w.BorderWidth == 0) w.BorderWidth = -1;
					continue;
				}
				break;
			case Kind::Toggle: case Kind::Slider: case Kind::Segmented: case Kind::Checkbox: case Kind::Radio: case Kind::Progress:
				break;
			case Kind::Box: case Kind::Row: case Kind::Column: case Kind::Stack:
				// Bars and cards in the popup tint (such as toolbars floating over a view) are frosted like the panels:
				// they often sit on sharp content.
				if (w.Background == palette.Popup && !inPill) {
					w.BackdropBlur = palette.Glass;
					w.Refraction = palette.GlassRefraction;
					// The modal scrim already separates the dialog from the scene. Keep enough detail for the rim to bend.
					if (w.Options & Modal) {
						w.Background = Fade(w.Background, (w.Background & 255) * 2 / 5);
						w.ShadowColor = Fade(w.ShadowColor, (w.ShadowColor & 255) / 2);
						w.BackdropBlur *= .15f;
						w.Refraction *= 1.5f;
					}
					if (w.BorderWidth == 0) w.BorderWidth = -1;
					continue;
				}
				if (!tone(w.Background) || inPill) continue;
				pills.insert(w.Id);
				break;
			default:
				continue;
			}
			w.BackdropBlur = blur;
			w.Refraction = bend;
			if (w.BorderWidth == 0) w.BorderWidth = -1;
		}
	}

	Theme Palette::ToTheme() const {
		Theme t;
		t.Surface = Surface;
		t.Foreground = Text;
		t.Accent = Accent;
		t.Border = Border;
		t.Hover = Hover ? Hover : IsDark ? 0x2e3e5aff : 0xdfe5eeff;
		t.Pressed = Pressed ? Pressed : IsDark ? 0x141b26ff : 0xcbd3dfff;
		t.Link = Link ? Link : IsDark ? 0x6cb4ffff : 0x1f6fd1ff;
		if (Focus) t.Focus = Focus;
		t.Scrim = IsDark && !IsGlass() ? 0x0000008c : 0x0000005a;
		// Muted text over the panel reads like the editor's thumb; hovered it comes up to the text color.
		t.Scrollbar = (MutedText & ~255u) | (IsDark ? 0x80u : 0x99u);
		t.ScrollbarHover = (Text & ~255u) | (IsDark ? 0x99u : 0x80u);
		t.Radius = Roundness > 1 ? 6 * Roundness : Field ? 4.f : 0.f;
		return t;
	}

	// ---- strings ----

	static Translator s_Translator = nullptr;
	void SetTranslator(Translator translator) { s_Translator = translator; }
	std::string_view Text(std::string_view key, std::string_view english) {
		return s_Translator ? s_Translator(key, english) : english;
	}

	void AddIcon(WidgetTree& tree, Key id, Key parent, Icon icon, float size, uint32_t color, float stroke) {
		if (icon.Empty()) return;
		Widget w = MakeIcon(id, parent, icon, size, color, stroke);
		// Centred both ways: alone in a button it sits in the middle; in a row the flow still places it.
		w.AlignX = w.AlignY = .5f;
		tree.Add(w, IconText(icon));
	}

	static void AddMoveHandle(WidgetTree& tree, Key parent, Key first, uint32_t mutedText, float height = 0) {
		Widget handle = Make(first, Kind::Stack, parent);
		handle.Height = height;
		handle.Options = PointerEvents;
		tree.Add(handle, {}, Kit::Text("popup.move", "Move window"));
		Widget grip = Make(first + 1, Kind::Box, first);
		grip.Width = 40;
		grip.Height = 4;
		grip.Radius = 2;
		grip.AlignX = .5f;
		grip.Y = height > 0 ? (height - grip.Height) * .5f : 6;
		grip.Background = Fade(mutedText, 0x99);
		grip.Options = ExcludeSemantics;
		tree.Add(grip);
	}

	void PopupWindow::Place(float x, float y) {
		m_X = x;
		m_Y = y;
		m_Moving = false;
	}

	Key PopupWindow::Build(WidgetTree& tree, Widget box, Key first, std::string_view name, uint32_t mutedText) {
		m_Box = box.Id;
		m_Overlay = box.Parent;
		m_Handle = first;
		box.X = m_X;
		box.Y = m_Y;
		box.Options |= Popover;
		if (!Movable) {
			tree.Add(box, {}, name);
			return box.Id;
		}
		if (m_MaxWidth > 0 && box.Width > 0) box.Width = std::min(box.Width, m_MaxWidth);
		if (m_MaxHeight > 0 && box.Height > 0) box.Height = std::min(box.Height, m_MaxHeight);
		Widget content = Make(first + 2, Kind::Column, box.Id);
		content.Padding = box.Padding;
		content.Gap = box.Gap;
		content.Y = std::max(0.f, 16 - box.Padding);
		content.Height = box.Height > 0 ? std::max(1.f, box.Height - content.Y) : -1;
		box.Type = Kind::Stack;
		box.Padding = box.Gap = 0;
		tree.Add(box, {}, name);

		// Behind the content so controls and scrollbars keep their own pointer gestures.
		AddMoveHandle(tree, box.Id, first, mutedText);
		tree.Add(content);
		return content.Id;
	}

	bool PopupWindow::Move(Document& document, float x, float y) {
		Rect screen, box;
		if (!document.GetBounds(m_Overlay, screen)) return false;
		// A newly opened window can be fully clipped. Bring its origin into view to measure it.
		if (!document.GetBounds(m_Box, box)) box = { 0, 0, 16, 16 };
		x = std::clamp(x, 0.f, std::max(0.f, screen.Width - box.Width));
		y = std::clamp(y, 0.f, std::max(0.f, screen.Height - box.Height));
		const bool changed = x != m_X || y != m_Y || screen.Width != m_MaxWidth || screen.Height != m_MaxHeight;
		m_X = x;
		m_Y = y;
		m_MaxWidth = screen.Width;
		m_MaxHeight = screen.Height;
		return changed;
	}

	bool PopupWindow::HandleEvent(Document& document, const Event& e) {
		if (!Movable || e.Id != m_Handle) return false;
		if (e.Type == EventType::PointerDown) {
			document.ClaimPointer(e.Id);
			m_Moving = true;
			m_GrabX = e.X - m_X;
			m_GrabY = e.Y - m_Y;
		} else if (m_Moving && (e.Type == EventType::PointerMove || e.Type == EventType::PointerUp)) {
			if (e.Type == EventType::PointerUp) m_Moving = false;
			return Move(document, e.X - m_GrabX, e.Y - m_GrabY);
		}
		return false;
	}

	bool PopupWindow::Update(Document& document) {
		if (!m_Box) return false;
		if (Movable) document.SetCursor(m_Handle, Cursor::Move);
		return Move(document, m_X, m_Y);
	}

	// ---- folding ----

	std::string_view ChevronPath(float degrees, char (&buffer)[128]) {
		const float turn = degrees * 3.14159265f / 180, c = std::cos(turn), s = std::sin(turn);
		float p[6] = { 3, 1, 7, 5, 3, 9 };
		for (int i = 0; i < 6; i += 2) {
			const float x = p[i] - 5, y = p[i + 1] - 5;
			p[i] = 5 + x * c - y * s;
			p[i + 1] = 5 + x * s + y * c;
		}
		// The two moves frame the box, so every angle maps onto the same 10 x 10 units.
		const int n = std::snprintf(buffer, sizeof buffer, "M0 0M10 10M%.2f %.2fL%.2f %.2fL%.2f %.2f", p[0], p[1], p[2], p[3], p[4], p[5]);
		return { buffer, size_t(std::clamp(n, 0, int(sizeof buffer) - 1)) };
	}

	const FoldTracker::Item* FoldTracker::Find(Key content) const {
		for (const Item& item : m_Items) if (item.Content == content) return &item;
		return nullptr;
	}

	void FoldTracker::Toggle(Key content, Key chevron, bool open) {
		// A fold reversed midway turns its chevron back from where it is.
		const float from = Angle(content, !open);
		std::erase_if(m_Items, [&](const Item& item) { return item.Content == content; });
		m_Items.push_back({ content, chevron, 0, open, from });
	}

	uint32_t FoldTracker::ContentOptions(Key content) const {
		const Item* item = Find(content);
		return item ? uint32_t(Fold) | (item->Open ? 0u : uint32_t(Hidden)) : 0u;
	}

	bool FoldTracker::Closing(Key content) const {
		const Item* item = Find(content);
		return item && !item->Open;
	}

	float FoldTracker::Angle(Key content, bool open) const {
		const Item* item = Find(content);
		if (!item) return open ? 90.f : 0.f;
		const float t = m_Seconds > 0 ? std::clamp(item->Time / m_Seconds, 0.f, 1.f) : 1.f;
		const float eased = 1 - (1 - t) * (1 - t) * (1 - t);
		return std::lerp(item->From, item->Open ? 90.f : 0.f, eased);
	}

	bool FoldTracker::Update(Document& document, float dt) {
		m_Seconds = std::min(document.GetTransition(), .2f);
		bool ended = false;
		char buffer[128];
		for (size_t i = 0; i < m_Items.size();) {
			Item& item = m_Items[i];
			item.Time += dt;
			if (item.Chevron) document.SetText(item.Chevron, ChevronPath(Angle(item.Content, item.Open), buffer));
			// A little past the document's fold, so a closed content is hidden before the rebuild drops it.
			if (item.Time >= m_Seconds + .05f) {
				m_Items.erase(m_Items.begin() + std::ptrdiff_t(i));
				ended = true;
			} else ++i;
		}
		return ended;
	}

	// ---- keys ----

	static bool KeyOf(std::string_view name, KeyCode& key) {
		if (name.size() == 1) {
			const char c = char(std::toupper(static_cast<unsigned char>(name[0])));
			if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) { key = KeyCode(c); return true; }
			switch (c) {
			case '=': case '+': key = KeyCode::Equal; return true;
			case '-': key = KeyCode::Minus; return true;
			case ',': key = KeyCode::Comma; return true;
			case '.': key = KeyCode::Period; return true;
			case '/': key = KeyCode::Slash; return true;
			case ';': key = KeyCode::Semicolon; return true;
			case '[': key = KeyCode::LeftBracket; return true;
			case ']': key = KeyCode::RightBracket; return true;
			case '\\': key = KeyCode::Backslash; return true;
			case '`': key = KeyCode::GraveAccent; return true;
			case '\'': key = KeyCode::Apostrophe; return true;
			default: return false;
			}
		}
		std::string lower;
		AppendLower(lower, name);
		if (lower.size() >= 2 && lower[0] == 'f' && lower.size() <= 3) {
			int n = 0;
			auto [end, error] = std::from_chars(lower.data() + 1, lower.data() + lower.size(), n);
			if (error == std::errc{} && end == lower.data() + lower.size() && n >= 1 && n <= 12) { key = KeyCode(int(KeyCode::F1) + n - 1); return true; }
		}
		static constexpr std::pair<std::string_view, KeyCode> k_Names[] = {
			{ "esc", KeyCode::Escape }, { "escape", KeyCode::Escape }, { "del", KeyCode::Delete }, { "delete", KeyCode::Delete },
			{ "ins", KeyCode::Insert }, { "insert", KeyCode::Insert }, { "enter", KeyCode::Enter }, { "return", KeyCode::Enter },
			{ "tab", KeyCode::Tab }, { "space", KeyCode::Space }, { "backspace", KeyCode::Backspace }, { "home", KeyCode::Home },
			{ "end", KeyCode::End }, { "pgup", KeyCode::PageUp }, { "pageup", KeyCode::PageUp }, { "pgdn", KeyCode::PageDown },
			{ "pgdown", KeyCode::PageDown }, { "pagedown", KeyCode::PageDown }, { "left", KeyCode::Left }, { "right", KeyCode::Right },
			{ "up", KeyCode::Up }, { "down", KeyCode::Down }, { "plus", KeyCode::Equal }, { "minus", KeyCode::Minus },
		};
		for (const auto& [text, code] : k_Names)
			if (lower == text) { key = code; return true; }
		return false;
	}

	bool KeyChord::TryParse(std::string_view text, KeyChord& chord) {
		while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
		while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
		if (text.empty()) return false;
		KeyChord out;
		bool haveKey = false;
		// "Ctrl++" ends in the plus key itself.
		const bool plusKey = text.size() >= 2 && text.ends_with("++");
		std::string_view rest = plusKey ? text.substr(0, text.size() - 1) : text;
		size_t start = 0;
		while (start <= rest.size()) {
			size_t end = rest.find('+', start);
			if (end == std::string_view::npos) end = rest.size();
			std::string_view part = rest.substr(start, end - start);
			while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
			while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
			start = end + 1;
			if (part.empty()) { if (end == rest.size()) break; continue; }
			std::string lower;
			AppendLower(lower, part);
			if (lower == "ctrl" || lower == "control" || lower == "cmd" || lower == "command" || lower == "meta" || lower == "super") { out.Ctrl = true; continue; }
			if (lower == "shift") { out.Shift = true; continue; }
			if (lower == "alt" || lower == "option") { out.Alt = true; continue; }
			KeyCode key;
			if (haveKey || !KeyOf(part, key)) return false;
			out.Key = key;
			haveKey = true;
		}
		if (plusKey) {
			if (haveKey) return false;
			out.Key = KeyCode::Equal;
			haveKey = true;
		}
		if (!haveKey) return false;
		chord = out;
		return true;
	}

	std::string KeyChord::ToString() const {
		std::string text;
		if (Ctrl) (text += Kit::Text("key.ctrl", "Ctrl")) += '+';
		if (Shift) (text += Kit::Text("key.shift", "Shift")) += '+';
		if (Alt) (text += Kit::Text("key.alt", "Alt")) += '+';
		const int k = int(Key);
		if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9')) text += char(k);
		else if (k >= int(KeyCode::F1) && k <= int(KeyCode::F12)) { text += 'F'; text += std::to_string(k - int(KeyCode::F1) + 1); }
		else {
			switch (Key) {
			case KeyCode::Equal: text += '='; break;
			case KeyCode::Minus: text += '-'; break;
			case KeyCode::Comma: text += ','; break;
			case KeyCode::Period: text += '.'; break;
			case KeyCode::Slash: text += '/'; break;
			case KeyCode::Semicolon: text += ';'; break;
			case KeyCode::LeftBracket: text += '['; break;
			case KeyCode::RightBracket: text += ']'; break;
			case KeyCode::Backslash: text += '\\'; break;
			case KeyCode::GraveAccent: text += '`'; break;
			case KeyCode::Apostrophe: text += '\''; break;
			case KeyCode::Escape: text += "Esc"; break;
			case KeyCode::Delete: text += "Delete"; break;
			case KeyCode::Insert: text += "Insert"; break;
			case KeyCode::Enter: text += "Enter"; break;
			case KeyCode::Tab: text += "Tab"; break;
			case KeyCode::Space: text += "Space"; break;
			case KeyCode::Backspace: text += "Backspace"; break;
			case KeyCode::Home: text += "Home"; break;
			case KeyCode::End: text += "End"; break;
			case KeyCode::PageUp: text += "PageUp"; break;
			case KeyCode::PageDown: text += "PageDown"; break;
			case KeyCode::Left: text += "Left"; break;
			case KeyCode::Right: text += "Right"; break;
			case KeyCode::Up: text += "Up"; break;
			case KeyCode::Down: text += "Down"; break;
			default: text += std::to_string(k); break;
			}
		}
		return text;
	}

	bool KeyChord::EditingKey() const {
		const auto k = Key;
		if (!Ctrl && !Alt) return !(k >= KeyCode::F1 && k <= KeyCode::F12) && k != KeyCode::Escape;
		return Ctrl && !Alt && (k == KeyCode::A || k == KeyCode::C || k == KeyCode::V || k == KeyCode::X || k == KeyCode::Z
			|| k == KeyCode::Y || k == KeyCode::B || k == KeyCode::I || k == KeyCode::U || k == KeyCode::Left || k == KeyCode::Right
			|| k == KeyCode::Up || k == KeyCode::Down || k == KeyCode::Home || k == KeyCode::End || k == KeyCode::Backspace
			|| k == KeyCode::Delete);
	}

	bool Shortcuts::Add(std::string_view chord, std::function<void()> action, std::string_view name) {
		KeyChord parsed;
		if (!KeyChord::TryParse(chord, parsed)) return false;
		Add(parsed, std::move(action), name);
		return true;
	}

	void Shortcuts::Add(const KeyChord& chord, std::function<void()> action, std::string_view name) {
		std::erase_if(m_Bindings, [&](const Binding& b) { return b.Chord == chord; });
		m_Bindings.push_back({ chord, std::move(action), std::string(name) });
	}

	bool Shortcuts::Remove(std::string_view chord) {
		KeyChord parsed;
		return KeyChord::TryParse(chord, parsed) && std::erase_if(m_Bindings, [&](const Binding& b) { return b.Chord == parsed; }) > 0;
	}

	bool Shortcuts::Handle(const KeyChord& chord, bool editing) {
		if (!Enabled || (editing && chord.EditingKey())) return false;
		for (size_t i = 0; i < m_Bindings.size(); ++i) {
			if (m_Bindings[i].Chord != chord) continue;
			// Copies: the action may change the bindings.
			auto action = m_Bindings[i].Action;
			const std::string name = m_Bindings[i].Name;
			if (action) action();
			if (Ran) Ran(chord, name);
			return true;
		}
		return false;
	}

	bool Shortcuts::Update(const Document& document, const Keys& keys) {
		if (!Enabled || m_Bindings.empty() || !keys.Any()) return false;
		const bool ctrl = keys.Ctrl(), shift = keys.Shift(), alt = keys.Alt(), editing = document.FocusedField() != 0;
		for (size_t i = 0; i < m_Bindings.size(); ++i) {
			const KeyChord c = m_Bindings[i].Chord;
			if (c.Ctrl != ctrl || c.Shift != shift || c.Alt != alt || !keys.WasPressed(c.Key)) continue;
			if (Handle(c, editing)) return true;
		}
		return false;
	}

	// ---- control base ----

	Control::Control(Key first, Key range) : m_First(first), m_Range(range) {
		if (!first || first > UINT64_MAX - range) throw std::invalid_argument("Funke.UI.Kit: the control's key range does not fit");
	}
	void Control::SetEnabled(bool enabled) { if (m_Enabled != enabled) { m_Enabled = enabled; Notify(); } }
	void Control::SetReadOnly(bool readOnly) { if (m_ReadOnly != readOnly) { m_ReadOnly = readOnly; Notify(); } }
	void Control::MakeGlass(Widget& w, float strength, bool rim) const {
		// Bars across the window stay a plain tint: glass edges would outline the window, and a full-width bar has
		// little sharp content behind it to frost.
		if (m_Glass <= 0 || !rim) return;
		w.BackdropBlur = m_Glass * strength;
		w.Refraction = m_Refraction;
		if (!(m_GlassEdge & 255)) return;
		// The rim catches light at the top left and fades toward the bottom right.
		w.BorderWidth = 1;
		w.BorderColor = m_GlassEdge;
		w.BorderColorEnd = Fade(m_GlassEdge, (m_GlassEdge & 255) / 5);
		w.GradientAngle = 60;
	}

	// ---- toolbar ----

	Toolbar::Toolbar(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void Toolbar::Apply(const Palette& p) {
		GripColor = p.MutedText;
		// Clear on glass: a toolbar usually sits on a panel's glass. Give it a Background to make it glass of its own.
		Background = p.PanelFill();
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		HighlightColor = p.Accent;
		ButtonColor = p.Surface;
		ActiveColor = Fade(p.Accent, 0x38);
		LineColor = p.Line;
		GroupColor = p.Border;
		GroupActiveColor = Mix(p.Surface, p.Accent, p.IsDark ? .45f : .3f);
		ApplyGlass(p);
		Notify();
	}

	int Toolbar::ItemOf(Key id) const {
		if (id < ItemKey(0)) return -1;
		const Key offset = id - ItemKey(0);
		const int item = int(offset / 8);
		return offset % 8 == 0 && item < int(std::min<size_t>(Items.size(), 250)) ? item : -1;
	}

	void Toolbar::Build(WidgetTree& tree, Key parent) {
		Widget bar = Make(m_First, Kind::Row, parent);
		bar.Height = Height;
		bar.Padding = 5;
		bar.Gap = Gap;
		bar.AlignY = .5f;
		bar.Background = Background;
		bar.Options = RootOptions();
		bar.Width = Width;
		bar.X = X;
		bar.Y = Y;
		bar.AlignX = AlignX;
		if (Radius > 0) bar.Radius = Radius * m_Round;
		if (Floating) {
			bar.Padding = 3;
			bar.Gap = 2;
			bar.AlignY = 0;
			bar.ZIndex = 20;
			bar.ShadowColor = 0x00000040;
			bar.ShadowBlur = 6;
			bar.ShadowY = 1;
			bar.BorderWidth = 1;
			bar.BorderColor = LineColor;
			MakeGlass(bar);
		}
		// Only a toolbar with a fill of its own turns glass: one on a panel's glass already shows through.
		else if (Background & 255) MakeGlass(bar, 1, false);
		if (Floating && ShowGrip) {
			// The grip sits at the leading end, so the bar stays one row high.
			Widget items = Make(m_First + 3, Kind::Row, m_First);
			items.Width = Width;
			items.Height = Height;
			items.Gap = bar.Gap;
			items.Padding = bar.Padding;
			bar.Padding = bar.Gap = 0;
			tree.Add(bar, {}, Kit::Text("toolbar.name", "Toolbar"));
			Widget handle = Make(GripKey(), Kind::Stack, m_First);
			handle.Width = 11;
			handle.Height = Height;
			handle.Options = PointerEvents;
			tree.Add(handle, {}, Kit::Text("popup.move", "Move window"));
			Widget grip = MakeIcon(GripKey() + 1, GripKey(), Icons::Grip, 12, Fade(GripColor, 0xb0), 2.4f);
			grip.AlignY = .5f;
			grip.X = 2;
			tree.Add(grip, IconText(Icons::Grip));
			tree.Add(items);
			bar = items;
		} else tree.Add(bar, {}, Kit::Text("toolbar.name", "Toolbar"));
		const int count = int(std::min<size_t>(Items.size(), 250));
		int groups = 0;
		Key groupKey = 0;
		for (int i = 0; i < count; ++i) {
			const ToolItem& item = Items[size_t(i)];
			if (item.Type == ToolKind::Hidden) continue;
			const Key key = ItemKey(i);
			Key host = bar.Id;
			// A segmented group: filled segments in one pill, rounded only at its ends.
			const bool grouped = item.Group != 0;
			if (grouped) {
				if (i == 0 || Items[size_t(i - 1)].Type == ToolKind::Hidden || Items[size_t(i - 1)].Group != item.Group) {
					groupKey = m_First + 2048 + Key(groups++);
					Widget pill = Make(groupKey, Kind::Row, bar.Id);
					pill.Width = -1;
					pill.Height = ButtonSize;
					pill.Gap = 1;
					pill.Radius = m_Round >= 1.5f ? ButtonSize * .5f : 5 * m_Round;
					if (m_Round < 1.5f) {
						// The outline and the hairlines between the keys are the pill's own fill showing through.
						pill.Background = GroupColor;
						pill.Padding = 1;
					}
					pill.AlignY = .5f;
					pill.Options = ClipChildren;
					tree.Add(pill);
				}
				host = groupKey;
			}
			const bool usable = item.Enabled && m_Enabled;
			const uint32_t disabled = usable ? 0u : uint32_t(Disabled);
			const uint32_t ink = item.IconColor ? item.IconColor : (item.On && item.Type == ToolKind::Toggle) ? HighlightColor : TextColor;
			switch (item.Type) {
			case ToolKind::Separator: {
				Widget line = Make(key, Kind::Box, host);
				line.Width = 1;
				line.Height = ButtonSize - 10;
				line.AlignY = .5f;
				line.Background = LineColor;
				line.Options = ExcludeSemantics;
				tree.Add(line);
				break;
			}
			case ToolKind::Spacer: {
				Widget space = Make(key, Kind::Spacer, host);
				tree.Add(space);
				break;
			}
			case ToolKind::Label: {
				Widget text = Make(key, Kind::Text, host);
				text.Width = -1;
				text.AlignY = .5f;
				text.FontSize = FontSize;
				text.Foreground = MutedTextColor;
				tree.Add(text, item.Text, {}, item.Tooltip);
				break;
			}
			case ToolKind::Switch: {
				Widget row = Make(key + 4, Kind::Row, host);
				row.Width = -1;
				row.Gap = 8;
				row.AlignY = .5f;
				row.Height = ButtonSize;
				tree.Add(row, {}, {}, item.Tooltip);
				Widget label = Make(key + 3, Kind::Text, key + 4);
				label.Width = -1;
				label.AlignY = .5f;
				label.FontSize = FontSize;
				label.Foreground = usable ? TextColor : MutedTextColor;
				label.Options = ExcludeSemantics;
				tree.Add(label, item.Text);
				Widget toggle = Make(key, Kind::Toggle, key + 4);
				toggle.Height = std::min(26.f, ButtonSize - 8);
				toggle.Width = toggle.Height * 1.77f;
				toggle.AlignY = .5f;
				toggle.Value = item.On ? 1.f : 0.f;
				toggle.Accent = AccentColor;
				toggle.Duration = .2f;
				toggle.Options = disabled | (m_ReadOnly ? uint32_t(UI::ReadOnly) : 0u);
				tree.Add(toggle, {}, item.Text, item.Tooltip);
				break;
			}
			default: {
				const bool labelled = !item.Text.empty() || item.Type == ToolKind::Dropdown;
				Widget button = Make(key, Kind::Button, host);
				button.Width = labelled ? -1 : ButtonWidth > 0 ? ButtonWidth : ButtonSize;
				button.Height = ButtonSize;
				button.AlignY = .5f;
				button.Padding = 0;
				button.Radius = grouped ? 2.f : m_Round >= 1.5f ? ButtonSize * .5f : 4 * m_Round;
				if (grouped) {
					// Round at the group's outer ends: 4 inside the flat outline, a full pill on glass.
					const auto joined = [&](int j) { return j >= 0 && j < count && Items[size_t(j)].Group == item.Group && Items[size_t(j)].Type != ToolKind::Hidden; };
					const bool pill = m_Round >= 1.5f;
					const float outer = pill ? ButtonSize * .5f : 4.f, inner = pill ? 3.f : -1.f;
					if (!pill) button.Height = ButtonSize - 2;
					button.RadiusTopLeft = button.RadiusBottomLeft = joined(i - 1) ? inner : outer;
					button.RadiusTopRight = button.RadiusBottomRight = joined(i + 1) ? inner : outer;
				}
				if (FilledButtons && !grouped) {
					// A run of filled keys reads as one row: round at its outer ends, slightly round where keys meet.
					const auto key = [&](int j) {
						if (j < 0 || j >= count) return false;
						const ToolItem& other = Items[size_t(j)];
						return other.Group == 0 && (other.Type == ToolKind::Button || other.Type == ToolKind::Toggle);
					};
					const float outer = button.Radius, inner = std::min(outer, 2.5f);
					button.RadiusTopLeft = button.RadiusBottomLeft = key(i - 1) ? inner : outer;
					button.RadiusTopRight = button.RadiusBottomRight = key(i + 1) ? inner : outer;
				}
				button.BorderWidth = -1;
				button.Background = item.On && item.Type == ToolKind::Toggle ? (grouped && m_Round < 1.5f ? GroupActiveColor : ActiveColor)
					: grouped || FilledButtons ? ButtonColor : k_Clear;
				button.Options = disabled;
				std::string_view name = !item.Tooltip.empty() ? std::string_view(item.Tooltip) : std::string_view(item.Text);
				tree.Add(button, {}, name, item.Tooltip);
				Widget row = Make(key + 1, Kind::Row, key);
				row.Width = -1;
				row.Gap = 6;
				row.AlignX = .5f;
				row.AlignY = .5f;
				row.Height = ButtonSize;
				tree.Add(row);
				if (labelled) { Widget pad = Make(key + 5, Kind::Spacer, key + 1); pad.Width = 8; tree.Add(pad); }
				const bool choiceIcon = item.Type == ToolKind::Dropdown && size_t(item.Selected) < item.ChoiceTextures.size()
					&& item.ChoiceTextures[item.Selected];
				AddIcon(tree, key + 2, key + 1, choiceIcon ? Icon::Image(item.ChoiceTextures[item.Selected]) : item.Glyph,
					IconSize, usable ? ink : MutedTextColor);
				if (labelled) {
					std::string_view text = item.Text;
					if (text.empty() && item.Type == ToolKind::Dropdown) {
						// The chosen line of the choices.
						std::string_view choices = item.Choices;
						for (int c = 0; c < item.Selected && !choices.empty(); ++c) {
							const size_t nl = choices.find('\n');
							choices = nl == std::string_view::npos ? std::string_view{} : choices.substr(nl + 1);
						}
						text = choices.substr(0, choices.find('\n'));
					}
					Widget label = Make(key + 3, Kind::Text, key + 1);
					label.Width = -1;
					label.AlignY = .5f;
					label.FontSize = FontSize;
					label.Foreground = usable ? TextColor : MutedTextColor;
					label.Options = ExcludeSemantics;
					tree.Add(label, text);
				}
				if (item.Type == ToolKind::Dropdown) AddIcon(tree, key + 6, key + 1, Icons::ChevronDown, 11, MutedTextColor, 1.6f);
				if (labelled) { Widget pad = Make(key + 7, Kind::Spacer, key + 1); pad.Width = 8; tree.Add(pad); }
				break;
			}
			}
		}
	}

	bool Toolbar::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		const int i = ItemOf(e.Id);
		if (i < 0) return true;
		ToolItem& item = Items[size_t(i)];
		if (item.Type == ToolKind::Hidden || !item.Enabled) return true;
		if (e.Type == EventType::Click) {
			if (item.Type == ToolKind::Toggle) {
				if (m_ReadOnly) return true;
				item.On = !item.On;
				if (Toggled) Toggled(i, item.On);
				Notify();
			} else if (item.Type == ToolKind::Dropdown) {
				Rect b;
				if (!m_ReadOnly && document.GetBounds(e.Id, b)) document.OpenMenu(e.Id, b.X, b.Y + b.Height, item.Choices, item.Selected, item.ChoiceTextures);
			} else if (Clicked) Clicked(i);
		} else if (e.Type == EventType::Change && item.Type == ToolKind::Switch) {
			item.On = e.Value >= .5f;
			if (Toggled) Toggled(i, item.On);
			Notify();
		} else if (e.Type == EventType::Select && item.Type == ToolKind::Dropdown && e.Value >= 0) {
			item.Selected = int(e.Value);
			if (Chosen) Chosen(i, item.Selected);
			Notify();
		}
		return true;
	}

	// ---- tab bar ----

	TabBar::TabBar(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void TabBar::Apply(const Palette& p) {
		Background = p.Background;
		TabColor = k_Clear;
		ActiveTabColor = p.Panel;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		HighlightColor = p.Accent;
		ApplyGlass(p);
		// On glass the bar is clear: the tabs float as pills on the surface under them.
		if (p.IsGlass()) { Background = 0; ActiveTabColor = p.Highlight; }
		Notify();
	}

	void TabBar::Choose(int tab) {
		if (tab < 0 || tab >= int(Tabs.size())) return;
		if (Active != tab) {
			Active = tab;
			if (ActiveChanged) ActiveChanged(tab);
		}
		Notify();
	}

	void TabBar::Build(WidgetTree& tree, Key parent) {
		const int count = int(std::min<size_t>(Tabs.size(), 200));
		Active = std::clamp(Active, 0, std::max(0, count - 1));
		Widget bar = Make(m_First, Kind::Row, parent);
		bar.Height = Height;
		bar.Gap = 3;
		bar.Background = Background;
		bar.Options = RootOptions(ClipChildren);
		tree.Add(bar, {}, Kit::Text("tabBar.name", "Tabs"));
		Widget lead = Make(m_First + 1, Kind::Spacer, m_First);
		lead.Width = 2;
		tree.Add(lead);
		const TabFit fit{ m_Compact, m_Squeezed, m_IconsOnly, m_Chosen };
		for (int i = 0; i < count; ++i) {
			if (std::find(m_Hidden.begin(), m_Hidden.end(), i) != m_Hidden.end()) continue;
			const Tab& t = Tabs[size_t(i)];
			const bool active = i == Active;
			const Key key = TabKey(i);
			Widget tab = Make(key, Kind::Button, m_First);
			if (size_t(i) < m_Sizes.size()) SizeTab(tab, fit, { m_Sizes[size_t(i)].Width, m_Sizes[size_t(i)].Close, m_Sizes[size_t(i)].Icon }, active);
			else tab.Width = -1;
			const bool narrow = tab.Width >= 0;
			const bool iconOnly = fit.IconsOnly && !active && !t.Glyph.Empty();
			const bool pill = m_Round >= 1.5f;
			tab.Height = pill ? Height - 10 : Height - 4;
			tab.AlignY = pill ? .5f : 1.f;
			tab.Padding = 0;
			tab.Radius = pill ? tab.Height * .5f : 4.f;
			if (!pill) tab.Options = ClipChildren;
			tab.RadiusBottomLeft = tab.RadiusBottomRight = pill ? 0.f : -1.f;
			tab.BorderWidth = -1;
			tab.Background = active ? ActiveTabColor : TabColor;
			tree.Add(tab, {}, t.Title, (narrow || iconOnly) && t.Tooltip.empty() ? t.Title : t.Tooltip);
			Widget row = Make(key + 2, Kind::Row, key);
			row.Width = narrow ? 0.f : -1.f;
			row.Gap = 7;
			row.AlignY = .5f;
			row.Height = tab.Height;
			tree.Add(row);
			Widget pad = Make(key + 6, Kind::Spacer, key + 2);
			pad.Width = 7;
			tree.Add(pad);
			AddIcon(tree, key + 4, key + 2, t.Glyph, FontSize, t.IconColor ? t.IconColor : active ? TextColor : MutedTextColor);
			if (!iconOnly) {
				Widget title = Make(key + 3, Kind::Text, key + 2);
				title.Width = narrow ? 0.f : -1.f;
				title.MaxWidth = MaxTitleWidth;
				title.AlignY = .5f;
				title.FontSize = FontSize;
				title.Overflow = TextOverflow::Ellipsis;
				title.Foreground = active ? TextColor : MutedTextColor;
				title.Options = ExcludeSemantics;
				tree.Add(title, t.Title);
			}
			if (t.Dirty) {
				Widget star = Make(key + 7, Kind::Text, key + 2);
				star.Width = -1;
				star.AlignY = .5f;
				star.FontSize = FontSize;
				star.Foreground = HighlightColor;
				star.Options = ExcludeSemantics;
				tree.Add(star, "*");
			}
			const bool closer = t.Closable && !m_ReadOnly && (active || !m_Compact);
			if (closer) {
				Widget close = Make(key + 1, Kind::Button, key + 2);
				close.Width = close.Height = 30;
				close.AlignY = .5f;
				close.Radius = 8;
				close.Padding = 0;
				close.BorderWidth = -1;
				close.Background = k_Clear;
				m_MenuText.assign(Kit::Text("tabBar.close", "Close"));
				(m_MenuText += ' ') += t.Title;
				tree.Add(close, {}, m_MenuText);
				Widget glyph = Make(key + 5, Kind::Path, key + 1);
				glyph.Width = glyph.Height = 12;
				glyph.AlignX = glyph.AlignY = .5f;
				glyph.Fit = ImageFit::Contain;
				glyph.BorderWidth = 2;
				glyph.BorderColor = active ? MutedTextColor : Fade(MutedTextColor, 0xaa);
				glyph.Options = ExcludeSemantics;
				tree.Add(glyph, "M0 0M12 12M2 2L10 10M10 2L2 10");
			}
			Widget tail = Make(key + 8, Kind::Spacer, key + 2);
			tail.Width = closer ? 3.f : 7.f;
			tree.Add(tail);
			if (active) {
				Widget line = Make(key + 9, Kind::Box, key);
				line.Height = 2;
				line.AlignY = 0;
				line.AlignX = .5f;
				line.WidthPercent = pill ? 70.f : 100.f;
				line.Radius = pill ? 1.f : -1.f;
				line.Background = HighlightColor;
				line.Options = ExcludeSemantics;
				tree.Add(line);
			}
		}
		Widget fill = Make(m_First + 2, Kind::Spacer, m_First);
		if (fit.Fills()) fill.Width = 1;
		tree.Add(fill);
		if (!m_Hidden.empty()) {
			AddTabOverflow(tree, OverflowKey(), m_First + 9, m_First + 10, m_First + 11, m_First + 12, m_First, m_Hidden.size(), size_t(count),
				Height - 10, m_Round >= 1.5f ? 0.f : 2.5f, m_Round >= 1.5f ? (Height - 10) * .5f : 7 * m_Round, FontSize, TextColor, Kit::Text("tabBar.all", "All tabs"));
		}
	}

	void TabBar::Update(Document& document, float) {
		Rect bar;
		const int count = int(std::min<size_t>(Tabs.size(), 200));
		if (count == 0 && !m_Hidden.empty()) { m_Hidden.clear(); Notify(); }
		if (!document.GetBounds(m_First, bar) || count == 0) return;
		constexpr float gap = 3, spacing = 7;
		std::vector<TabSize> sizes(static_cast<size_t>(count));
		bool resized = m_Sizes.size() != size_t(count);
		m_Sizes.resize(size_t(count));
		for (int i = 0; i < count; ++i) {
			const Tab& t = Tabs[size_t(i)];
			TabSize& size = sizes[size_t(i)];
			size.Width = std::min(MaxTitleWidth, document.MeasureText(t.Title, FontSize)) + 4 * spacing + (t.Glyph.Empty() ? 0 : FontSize + spacing);
			if (!t.Glyph.Empty()) size.Icon = FontSize + 4 * spacing;
			if (t.Dirty) {
				const float mark = document.MeasureText("*", FontSize) + spacing;
				size.Width += mark;
				if (size.Icon > 0) size.Icon += mark;
			}
			// The close button and its gap, less the wider end of a tab without one.
			if (t.Closable && !m_ReadOnly) size.Close = 30 + spacing - 4;
			size.Width += size.Close;
			auto& last = m_Sizes[size_t(i)];
			resized |= std::abs(last.Width - size.Width) > .5f || last.Close != size.Close || last.Icon != size.Icon;
			last = { size.Width, size.Close, size.Icon };
		}
		const TabFit fit = FitTabs(sizes, std::clamp(Active, 0, count - 1), bar.Width - 2 - gap - 1 - 4, gap, FontSize, m_NextHidden);
		if (fit != TabFit{ m_Compact, m_Squeezed, m_IconsOnly, m_Chosen } || m_NextHidden != m_Hidden || (resized && fit.Fills())) {
			m_Compact = fit.Compact;
			m_Squeezed = fit.Squeezed;
			m_IconsOnly = fit.IconsOnly;
			m_Chosen = fit.Chosen;
			m_Hidden = m_NextHidden;
			Notify();
		}
	}

	bool TabBar::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		const int count = int(std::min<size_t>(Tabs.size(), 200));
		if (e.Id == OverflowKey()) {
			if (e.Type == EventType::Click) {
				m_MenuText.clear();
				for (int i = 0; i < count; ++i) {
					if (i) m_MenuText += '\n';
					m_MenuText += Tabs[size_t(i)].Title;
				}
				Rect b;
				if (document.GetBounds(e.Id, b)) document.OpenMenu(e.Id, b.X, b.Y + b.Height, m_MenuText, Active);
			} else if (e.Type == EventType::Select && e.Value >= 0) Choose(int(e.Value));
			return true;
		}
		if (e.Id < TabKey(0) || e.Type != EventType::Click) return true;
		const Key offset = e.Id - TabKey(0);
		const int tab = int(offset / 16);
		if (tab >= count) return true;
		if (offset % 16 == 0) Choose(tab);
		else if (offset % 16 == 1 && CloseRequested && !m_ReadOnly) CloseRequested(tab);
		return true;
	}

	// ---- search field ----

	SearchField::SearchField(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void SearchField::Apply(const Palette& p) {
		FieldColor = p.FieldFill();
		LineColor = p.Line;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		Notify();
	}

	void SearchField::SetText(std::string_view text) {
		if (Text == text) return;
		Text = text;
		if (TextChanged) TextChanged(Text);
		Notify();
	}

	void SearchField::Build(WidgetTree& tree, Key parent) {
		if (OutlineColor) {
			Widget frame = Make(m_First + 2, Kind::Stack, parent);
			frame.Width = Width;
			frame.Height = Height;
			frame.AlignY = .5f;
			tree.Add(frame);
			parent = frame.Id;
		}
		Widget row = Make(m_First, Kind::Row, parent);
		row.Width = Width;
		row.Height = Height;
		row.Radius = m_Round >= 1.5f && !OutlineColor ? Height * .5f : 4.f;
		if (!OutlineColor && m_Round < 1.5f) { row.BorderWidth = 1; row.BorderColor = LineColor; }
		if (!OutlineColor) row.Style |= FieldFrame;
		row.Gap = 6;
		row.AlignY = .5f;
		row.Background = FieldColor;
		row.Options = RootOptions(ClipChildren);
		tree.Add(row);
		Widget pad = Make(m_First + 5, Kind::Spacer, m_First);
		pad.Width = 3;
		tree.Add(pad);
		AddIcon(tree, m_First + 4, m_First, Icons::Search, FontSize, MutedTextColor, 1.6f);
		Widget field = Make(FieldKey(), Kind::TextField, m_First);
		field.Height = Height;
		field.FontSize = FontSize;
		field.Background = OutlineColor ? FieldColor : k_Clear;
		field.Foreground = TextColor;
		field.BorderWidth = -1;
		field.Padding = 4;
		field.MaxLength = 256;
		if (OutlineColor) field.Style |= CustomFocus;
		field.Accent = k_Quiet;
		field.Options = m_ReadOnly ? uint32_t(UI::ReadOnly) : 0u;
		const std::string_view hint = Placeholder.empty() ? Kit::Text("search.hint", "Search...") : std::string_view(Placeholder);
		tree.Add(field, Text, hint, hint);
		if (!Text.empty() && !m_ReadOnly) {
			Widget clear = Make(ClearKey(), Kind::Button, m_First);
			clear.Width = clear.Height = Height - 10;
			clear.AlignY = .5f;
			clear.Radius = 8;
			clear.Padding = 0;
			clear.BorderWidth = -1;
			clear.Background = k_Clear;
			tree.Add(clear, {}, Kit::Text("search.clear", "Clear search"));
			Widget glyph = Make(m_First + 6, Kind::Path, ClearKey());
			glyph.Width = glyph.Height = 12;
			glyph.AlignX = glyph.AlignY = .5f;
			glyph.Fit = ImageFit::Contain;
			glyph.BorderWidth = 2;
			glyph.BorderColor = MutedTextColor;
			glyph.Options = ExcludeSemantics;
			tree.Add(glyph, "M0 0M12 12M2 2L10 10M10 2L2 10");
		}
		if (OutlineColor) {
			Widget outline = Make(m_First + 7, Kind::Box, parent);
			outline.Width = Width;
			outline.Height = Height;
			outline.AlignY = .5f;
			outline.Radius = row.Radius;
			outline.BorderWidth = 1;
			outline.BorderColor = OutlineColor;
			outline.Options = ExcludeSemantics;
			tree.Add(outline);
		}
	}

	bool SearchField::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		if (e.Id == FieldKey()) {
			std::string_view now;
			if (e.Type == EventType::Edited && document.GetText(e.Id, now)) {
				const bool shown = !Text.empty(), showing = !now.empty();
				Text = now;
				if (TextChanged) TextChanged(Text);
				// The clear button comes and goes.
				if (shown != showing) Notify();
			} else if (e.Type == EventType::Submitted && Submitted) Submitted(Text);
		} else if (e.Id == ClearKey() && e.Type == EventType::Click && !m_ReadOnly) {
			document.SetText(FieldKey(), {});
			SetText({});
		}
		return true;
	}

	// ---- dropdown ----

	Dropdown::Dropdown(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void Dropdown::Apply(const Palette& p) {
		FieldColor = p.FieldFill();
		TextColor = p.Text;
		Notify();
	}

	void Dropdown::Build(WidgetTree& tree, Key parent) {
		m_Text.clear();
		for (size_t i = 0; i < Choices.size(); ++i) {
			if (i) m_Text += '\n';
			m_Text += Choices[i];
		}
		Widget w = Make(m_First, Kind::Dropdown, parent);
		w.Width = Width;
		w.Height = Height;
		w.FontSize = FontSize;
		w.Background = FieldColor;
		w.Foreground = TextColor;
		w.Radius = 12;
		w.Padding = 12;
		w.Value = float(std::clamp(Selected, 0, std::max(0, int(Choices.size()) - 1)));
		w.Options = RootOptions(m_ReadOnly ? uint32_t(UI::ReadOnly) : 0u);
		tree.Add(w, m_Text, Name);
	}

	bool Dropdown::HandleEvent(Document&, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (e.Type == EventType::Change && m_Enabled && !m_ReadOnly) {
			const int chosen = int(e.Value);
			if (chosen != Selected) {
				Selected = chosen;
				if (SelectionChanged) SelectionChanged(chosen);
			}
		}
		return true;
	}

	// ---- snackbar ----

	Snackbar::Snackbar(Key first) : Control(first, 3) { Apply(Palette::Dark()); }

	void Snackbar::Apply(const Palette& p) {
		ApplyGlass(p);
		m_Background = Fade(p.Popup, p.IsGlass() ? 0x86 : 0xeb);
		m_Line = p.Line;
		m_Ink = p.Text;
		Notify();
	}

	void Snackbar::Show(std::string_view message, Icon glyph) {
		m_Text = message;
		m_Glyph = glyph;
		m_Elapsed = 0;
		m_Starting = true;
		Notify();
	}

	void Snackbar::Dismiss() {
		if (!Visible()) return;
		m_Text.clear();
		Notify();
	}

	void Snackbar::Build(WidgetTree& tree, Key parent) {
		if (!Visible()) return;
		Widget bar = Make(m_First, Kind::Row, parent);
		bar.Width = -1;
		bar.MaxWidth = MaxWidth;
		bar.Height = 38;
		bar.AlignX = .5f;
		bar.Y = Y;
		bar.Padding = 9;
		bar.Gap = 8;
		bar.Radius = m_Glass > 0 ? bar.Height * .5f : 6.f;
		bar.Background = m_Background;
		bar.BorderWidth = m_Glass > 0 ? -1.f : 1.f;
		bar.BorderColor = m_Line;
		bar.ZIndex = 100;
		bar.Options = ClipChildren;
		MakeGlass(bar);
		tree.Add(bar);
		AddIcon(tree, m_First + 1, m_First, m_Glyph, 20, m_Ink);
		Widget text = Make(m_First + 2, Kind::Text, m_First);
		text.Width = text.Height = -1;
		text.AlignY = .5f;
		text.Foreground = m_Ink;
		text.FontSize = 14.5f;
		text.Overflow = TextOverflow::Ellipsis;
		text.Align = TextAlign::Left;
		if (MaxWidth > 0) text.MaxWidth = std::max(1.f, MaxWidth - (m_Glyph.Empty() ? 18 : 46));
		tree.Add(text, m_Text);
	}

	void Snackbar::Update(Document& document, float dt) {
		if (!Visible()) return;
		constexpr float fadeIn = .15f, hold = 1.3f, end = fadeIn + hold + .5f;
		const bool animate = document.GetTransition() > 0;
		if (m_Starting) {
			// A new command also replaces an outgoing message and its animation tracks.
			const Pose start{ .Y = animate && m_Glass > 0 ? -9.f : 0.f, .Opacity = animate ? 0.f : 1.f };
			if (!document.Animate(m_First, { .To = start, .Duration = 0, .Channels = ChannelY | ChannelOpacity })) return;
			m_Starting = false;
			if (animate) {
				document.Animate(m_First, { .Duration = fadeIn, .Easing = Curve::Linear, .Channels = ChannelOpacity });
				if (m_Glass > 0) document.Animate(m_First, { .Duration = .32f, .Easing = Curve::BackOut, .Channels = ChannelY });
			}
			return;
		}
		const float before = m_Elapsed;
		m_Elapsed += dt;
		if (m_Elapsed >= end) Dismiss();
		else if (animate && before < fadeIn + hold && m_Elapsed >= fadeIn + hold) {
			document.Animate(m_First, { .To = { .Y = m_Glass > 0 ? -7.f : 0.f, .Opacity = 0 },
				.Duration = end - m_Elapsed, .Easing = m_Glass > 0 ? Curve::Smooth : Curve::Linear, .Channels = ChannelY | ChannelOpacity });
		}
	}

	// ---- status bar ----

	StatusBar::StatusBar(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void StatusBar::Apply(const Palette& p) {
		// Clear on glass, like the menu bar: the items sit on the backdrop under the floating panels.
		Background = p.PanelFill();
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		LineColor = p.Line;
		ApplyGlass(p);
		Notify();
	}

	void StatusBar::Build(WidgetTree& tree, Key parent) {
		// The bar is a column: the hairline on top, then the row of items. (A line inside the row took half its free
		// space, which pushed the right items to the middle.)
		Widget bar = Make(m_First, Kind::Column, parent);
		bar.Height = Height;
		bar.Background = Background;
		bar.Options = RootOptions();
		MakeGlass(bar, 1, false);
		tree.Add(bar, {}, Kit::Text("statusBar.name", "Status bar"));
		Widget line = Make(m_First + 1, Kind::Box, m_First);
		line.Height = 1;
		line.Background = LineColor;
		tree.Add(line);
		const Key items = m_First + 5;
		Widget row = Make(items, Kind::Row, m_First);
		row.Gap = 12;
		row.AlignY = .5f;
		tree.Add(row);
		Widget lead = Make(m_First + 2, Kind::Spacer, items);
		lead.Width = 2;
		tree.Add(lead);
		auto add = [&](const StatusItem& item, bool right, int index) {
			const Key key = ItemKey(right, index);
			Widget host = Make(key, item.Clickable ? Kind::Button : Kind::Row, items);
			host.Width = -1;
			host.Height = Height - 6;
			host.AlignY = .5f;
			host.Padding = 0;
			host.Gap = 5;
			host.Radius = 3 * m_Round;
			host.BorderWidth = -1;
			host.Background = item.Clickable ? k_Clear : 0u;
			tree.Add(host, {}, item.Text, item.Tooltip);
			Key inner = key;
			if (item.Clickable) {
				inner = key + 768;
				Widget row = Make(inner, Kind::Row, key);
				row.Width = -1;
				row.Gap = 5;
				row.AlignY = .5f;
				row.Height = Height - 2;
				tree.Add(row);
			}
			AddIcon(tree, key + 256, inner, item.Glyph, FontSize + 1, item.IconColor ? item.IconColor : TextColor);
			Widget text = Make(key + 512, Kind::Text, inner);
			text.Width = -1;
			text.AlignY = .5f;
			text.FontSize = FontSize;
			text.Foreground = MutedTextColor;
			text.Options = ExcludeSemantics;
			tree.Add(text, item.Text);
		};
		for (int i = 0; i < int(std::min<size_t>(Left.size(), 120)); ++i) add(Left[size_t(i)], false, i);
		Widget fill = Make(m_First + 3, Kind::Spacer, items);
		tree.Add(fill);
		for (int i = 0; i < int(std::min<size_t>(Right.size(), 120)); ++i) add(Right[size_t(i)], true, i);
		Widget tail = Make(m_First + 4, Kind::Spacer, items);
		tail.Width = 2;
		tree.Add(tail);
	}

	bool StatusBar::HandleEvent(Document&, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (e.Type == EventType::Click && m_Enabled && Clicked) {
			const Key offset = e.Id - m_First;
			if (offset >= 8 && offset < 128) Clicked(int(offset - 8));
			else if (offset >= 128 && offset < 248) Clicked(-1 - int(offset - 128));
		}
		return true;
	}

	// ---- splitter ----

	Splitter::Splitter(Key first, bool horizontal, int panes)
		: Control(first, k_Range), Horizontal(horizontal), Weights(size_t(std::clamp(panes, 1, 60)), 1.f),
		MinSizes(size_t(std::clamp(panes, 1, 60)), 0.f) {}

	void Splitter::Build(WidgetTree& tree, Key parent) {
		Widget split = Make(SplitKey(), Kind::Split, parent);
		split.Gap = Gap;
		split.Options = RootOptions((Horizontal ? uint32_t(UI::Horizontal) : 0u) | (m_ReadOnly ? uint32_t(UI::ReadOnly) : 0u));
		tree.Add(split);
		const int panes = int(std::min<size_t>(Weights.size(), 60));
		for (int i = 0; i < panes; ++i) {
			Widget pane = Make(Pane(i), Kind::Stack, SplitKey());
			pane.Weight = std::max(Weights[size_t(i)], 1e-3f);
			if (size_t(i) < MinSizes.size()) (Horizontal ? pane.MinWidth : pane.MinHeight) = MinSizes[size_t(i)];
			tree.Add(pane);
		}
	}

	bool Splitter::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (e.Id == SplitKey() && e.Type == EventType::Change) {
			float shares[60];
			const size_t count = document.GetSplitShares(SplitKey(), shares);
			if (count == Weights.size())
				for (size_t i = 0; i < count; ++i) Weights[i] = shares[i];
			if (Resized) Resized();
		}
		return true;
	}
}

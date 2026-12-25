#include "KitInternal.hpp"
#include <limits>

namespace Funke::UI::Kit {
	using namespace Detail;

	namespace {
		constexpr int k_MaxSections = 250;
		constexpr std::string_view k_Mixed = "\xe2\x80\x94";
		constexpr float k_PopupWidth = 300, k_PopupInner = 268, k_SvHeight = 180, k_BarHeight = 18;
		constexpr int k_LensRadius = 6;
		constexpr float k_Cell = 8, k_Inset = 6, k_LensSize = (2 * k_LensRadius + 1) * k_Cell;
		constexpr float k_LensWidth = k_LensSize + 2 * k_Inset, k_LensHeight = k_LensSize + k_Inset + 28;
		constexpr std::string_view k_Axes[4] = { "X", "Y", "Z", "W" };

		int Components(PropertyType type) {
			switch (type) {
			case PropertyType::Vector2: return 2;
			case PropertyType::Vector3: return 3;
			case PropertyType::Vector4: return 4;
			case PropertyType::Color: return 4;
			default: return 1;
			}
		}
		bool Numeric(PropertyType type) {
			return type == PropertyType::Float || type == PropertyType::Int || type == PropertyType::Slider
				|| type == PropertyType::Vector2 || type == PropertyType::Vector3 || type == PropertyType::Vector4;
		}
		uint32_t ToColor(const float v[4]) {
			auto c = [](float x) { return uint32_t(std::lround(std::clamp(x, 0.f, 1.f) * 255)); };
			return c(v[0]) << 24 | c(v[1]) << 16 | c(v[2]) << 8 | c(v[3]);
		}
		float Rounded(const ExactNumber& number) {
			return std::visit([](auto v) {
				if constexpr (std::is_same_v<decltype(v), std::monostate>) return 0.f;
				else return float(v);
			}, number);
		}
		bool IsExact(const ExactNumber& number) { return !std::holds_alternative<std::monostate>(number); }
		// Rounds and saturates: 1e30 becomes the largest integer, -5 becomes 0 for an unsigned one.
		template<typename T> T ToInteger(double value) {
			value = std::round(value);
			if (value <= double(std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
			if (value >= double(std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
			return T(value);
		}
		ExactNumber Converted(double value, const ExactNumber& like) {
			if (std::holds_alternative<int64_t>(like)) return ToInteger<int64_t>(value);
			if (std::holds_alternative<uint64_t>(like)) return ToInteger<uint64_t>(value);
			return value;
		}
		// Parses text as the kind of number `like` holds.
		bool ParseExact(std::string_view text, const ExactNumber& like, ExactNumber& out) {
			while (!text.empty() && (text.front() == ' ' || text.front() == '+')) text.remove_prefix(1);
			while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
			const char* end = text.data() + text.size();
			const auto whole = [&]<typename T>(T value) {
				const auto result = std::from_chars(text.data(), end, value);
				if (result.ec != std::errc{} || result.ptr != end) return false;
				out = value;
				return true;
			};
			if (std::holds_alternative<int64_t>(like) && whole(int64_t{})) return true;
			if (std::holds_alternative<uint64_t>(like) && whole(uint64_t{})) return true;
			double value = 0;
			const auto result = CharConv::ParseFloat(text.data(), end, value);
			if (text.empty() || result.ec != std::errc{} || result.ptr != end || !std::isfinite(value)) return false;
			out = Converted(value, like);
			return true;
		}
		// Adds a drag distance without passing integers through a floating point type.
		ExactNumber Moved(const ExactNumber& start, double delta) {
			if (const auto* value = std::get_if<double>(&start)) return *value + delta;
			const int64_t step = ToInteger<int64_t>(delta);
			if (const auto* value = std::get_if<int64_t>(&start)) {
				if (step > 0 && *value > std::numeric_limits<int64_t>::max() - step) return std::numeric_limits<int64_t>::max();
				if (step < 0 && *value < std::numeric_limits<int64_t>::min() - step) return std::numeric_limits<int64_t>::min();
				return *value + step;
			}
			const uint64_t value = std::get<uint64_t>(start);
			if (step < 0) { const uint64_t down = uint64_t(0) - uint64_t(step); return value > down ? value - down : uint64_t(0); }
			return value > std::numeric_limits<uint64_t>::max() - uint64_t(step) ? std::numeric_limits<uint64_t>::max() : value + uint64_t(step);
		}
		ExactNumber Clamped(const ExactNumber& number, float min, float max) {
			if (max <= min) return number;
			return std::visit([&](auto v) -> ExactNumber {
				using T = decltype(v);
				if constexpr (std::is_same_v<T, std::monostate>) return v;
				else if constexpr (std::is_same_v<T, double>) return std::clamp(v, double(min), double(max));
				else return double(v) < double(min) ? ToInteger<T>(min) : double(v) > double(max) ? ToInteger<T>(max) : v;
			}, number);
		}
		void ToHsv(const float rgb[3], float& h, float& s, float& v) {
			const float mx = std::max({ rgb[0], rgb[1], rgb[2] }), mn = std::min({ rgb[0], rgb[1], rgb[2] }), d = mx - mn;
			v = mx;
			s = mx > 0 ? d / mx : 0;
			if (d <= 0) return; // keeps the hue of greys
			if (mx == rgb[0]) h = std::fmod((rgb[1] - rgb[2]) / d + 6, 6.f) / 6;
			else if (mx == rgb[1]) h = ((rgb[2] - rgb[0]) / d + 2) / 6;
			else h = ((rgb[0] - rgb[1]) / d + 4) / 6;
		}
		void FromHsv(float h, float s, float v, float rgb[3]) {
			const float f = h * 6 - std::floor(h * 6), p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
			switch (int(std::floor(h * 6)) % 6) {
			case 0: rgb[0] = v; rgb[1] = t; rgb[2] = p; break;
			case 1: rgb[0] = q; rgb[1] = v; rgb[2] = p; break;
			case 2: rgb[0] = p; rgb[1] = v; rgb[2] = t; break;
			case 3: rgb[0] = p; rgb[1] = q; rgb[2] = v; break;
			case 4: rgb[0] = t; rgb[1] = p; rgb[2] = v; break;
			default: rgb[0] = v; rgb[1] = p; rgb[2] = q; break;
			}
		}
		bool ParseHex(std::string_view text, float out[4]) {
			if (!text.empty() && text[0] == '#') text.remove_prefix(1);
			if (text.size() != 6 && text.size() != 8) return false;
			uint32_t value = 0;
			auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
			if (error != std::errc{} || end != text.data() + text.size()) return false;
			if (text.size() == 6) value = value << 8 | 255;
			for (int i = 0; i < 4; ++i) out[i] = float((value >> (24 - 8 * i)) & 255) / 255;
			return true;
		}
	}

	PropertyGrid::PropertyGrid(Key first) : PropertyGrid(first, Capacity::Standard) {}
	PropertyGrid::PropertyGrid(Key first, Capacity capacity)
		: Control(first, capacity == Capacity::Large ? k_LargeRange : k_Range) { Apply(Palette::Dark()); }

	void PropertyGrid::Apply(const Palette& p) {
		ApplyGlass(p);
		Background = p.PanelFill();
		HeaderColor = p.Band();
		FieldColor = p.FieldFill();
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		LineColor = p.Line;
		PopupColor = p.Popup;
		ButtonColor = p.Surface;
		BorderColor = p.Border;
		AxisColors[0] = p.AxisX;
		AxisColors[1] = p.AxisY;
		AxisColors[2] = p.AxisZ;
		AxisColors[3] = p.AxisW;
		Notify();
	}

	// Fields round with the row: a quarter of its height (at most 10), pills on round palettes.
	float PropertyGrid::FieldRadius() const {
		return m_Round >= 1.5f ? (RowHeight - 2) * .5f : 3.f * m_Round;
	}

	// Typed values sit in outlined wells; glass draws its own rim.
	void PropertyGrid::Outline(Widget& field) const {
		if (m_Round >= 1.5f) { field.BorderWidth = -1; return; }
		field.BorderWidth = 1;
		field.BorderColor = LineColor;
	}

	Property* PropertyGrid::At(int s, int r) {
		if (s < 0 || s >= int(Sections.size()) || r < 0 || r >= int(Sections[size_t(s)].Rows.size())) return nullptr;
		return &Sections[size_t(s)].Rows[size_t(r)];
	}

	bool PropertyGrid::Locate(Key id, int& section, int& row, Key& part) const {
		section = row = -1;
		part = 0;
		if (id < HeaderKey(0) || id >= HeaderKey(k_MaxSections)) return false;
		const Key offset = id - HeaderKey(0);
		section = int(offset / SectionStride());
		const Key inner = offset % SectionStride();
		if (section >= int(Sections.size())) return false;
		if (inner < 64) { part = inner; return true; }
		row = int((inner - 64) / 32);
		part = (inner - 64) % 32;
		return row < int(Sections[size_t(section)].Rows.size());
	}

	std::string PropertyGrid::Format(const Property& p, int component) const {
		if (p.Mixed & (1u << component)) return std::string(k_Mixed);
		if (const auto* value = std::get_if<int64_t>(&p.Exact[size_t(component)])) return std::to_string(*value);
		if (const auto* value = std::get_if<uint64_t>(&p.Exact[size_t(component)])) return std::to_string(*value);
		if (const auto* value = std::get_if<double>(&p.Exact[size_t(component)])) {
			if (std::abs(*value) < 1e15) return Number(*value, 3);
			char text[32];
			return { text, std::to_chars(text, text + sizeof text, *value).ptr };
		}
		return Number(p.Values[component], p.Type == PropertyType::Int ? 0 : 3);
	}

	void PropertyGrid::Build(WidgetTree& tree, Key parent) {
		Build(tree, parent, {});
	}

	void PropertyGrid::Build(WidgetTree& tree, Key parent, Icon reorderIcon) {
		Build(tree, parent, reorderIcon, {});
	}

	void PropertyGrid::Build(WidgetTree& tree, Key parent, Icon reorderIcon, const BeforeRow& beforeRow) {
		Widget scroll = Make(m_First, Kind::Scroll, parent);
		scroll.Background = Background;
		const int sections = std::min(int(Sections.size()), k_MaxSections);
		const bool dragging = m_DragSection >= 0 && m_DragSection < sections;
		// A drop anywhere on the grid lands the dragged section where it shows.
		scroll.Options = RootOptions(dragging ? DropTarget : 0u);
		scroll.DragGroup = SectionDragGroup;
		scroll.Accent = AccentColor & 0xffffff00u;
		tree.Add(scroll, {}, Kit::Text("inspector.name", "Inspector"));
		Widget column = Make(m_First + 1, Kind::Column, m_First);
		column.Height = -1;
		tree.Add(column);
		// While a section is dragged it takes the place it would land at and the others close up around it.
		m_Order.clear();
		for (int s = 0; s < sections; ++s) m_Order.push_back(s);
		if (dragging && m_DropSection >= 0 && m_DropSection < sections && m_DropSection != m_DragSection) {
			m_Order.erase(m_Order.begin() + m_DragSection);
			m_Order.insert(m_Order.begin() + m_DropSection, m_DragSection);
		}
		for (const int s : m_Order) {
			const PropertySection& section = Sections[size_t(s)];
			const Key h = HeaderKey(s);
			Widget box = Make(SectionKey(s), Kind::Column, m_First + 1);
			box.Height = -1;
			if (dragging && s == m_DragSection) {
				// Lifted: in front, shadowed, offset from its slot to under the pointer (Update moves it each frame).
				box.Y = m_LiftY;
				box.ZIndex = 10;
				box.Background = PopupColor;
				box.Radius = 8;
				box.ShadowColor = 0x00000070;
				box.ShadowBlur = 18;
				box.ShadowY = 6;
				box.Options = ClipChildren;
			} else if (dragging || m_Settle > 0) box.Options = Animated;
			// Sliding back after a cancel it stays opaque and in front of the sections it passes.
			if (!dragging && m_Settle > 0 && s == m_SettleSection) {
				box.ZIndex = 10;
				box.Background = PopupColor;
				box.Radius = 8;
				box.Options |= ClipChildren;
			}
			tree.Add(box);
			Widget line = Make(h + 9, Kind::Box, box.Id);
			line.Height = 1.f;
			line.Background = LineColor;
			tree.Add(line);
			Widget header = Make(h, Kind::Button, box.Id);
			header.Height = HeaderHeight;
			header.Padding = 0;
			header.Radius = -1;
			header.BorderWidth = -1;
			header.Background = HeaderColor;
			// Dragged by its grip a section takes another's place; dragged by its header it goes to the host's targets.
			if (section.DragGroup && !dragging && !m_ReadOnly) { header.Options = Draggable; header.DragGroup = section.DragGroup; header.Accent = AccentColor & 0xffffff00u; }
			else if (section.Movable && !m_ReadOnly) { header.Options = DropTarget; header.DragGroup = SectionDragGroup; header.Accent = AccentColor & 0xffffff00u; }
			tree.Add(header, {}, section.Title);
			Widget row = Make(h + 1, Kind::Row, h);
			row.Gap = 8;
			row.AlignY = .5f;
			tree.Add(row);
			Widget pad = Make(h + 10, Kind::Spacer, h + 1);
			pad.Width = .01f;
			tree.Add(pad);
			Widget arrow = Make(h + 2, Kind::Path, h + 1);
			arrow.Width = arrow.Height = 9;
			arrow.AlignY = .5f;
			arrow.Fit = ImageFit::Contain;
			arrow.BorderWidth = 1.5f;
			arrow.BorderColor = MutedTextColor;
			arrow.Options = ExcludeSemantics;
			char chevron[128];
			tree.Add(arrow, ChevronPath(m_Folds.Angle(h + 12, section.Expanded), chevron));
			if (section.Toggle) {
				Widget check = Make(h + 3, Kind::Checkbox, h + 1);
				check.Width = check.Height = std::min(16.f, HeaderHeight - 10);
				check.AlignY = .5f;
				check.Value = section.Enabled ? 1.f : 0.f;
				check.Accent = AccentColor;
				check.Options = m_ReadOnly ? uint32_t(Disabled) : 0u;
				std::string name(Kit::Text("inspector.enabled", "Enabled"));
				(name += ' ') += section.Title;
				tree.Add(check, {}, name, name);
			}
			AddIcon(tree, h + 4, h + 1, section.Glyph, std::min(20.f, FontSize + 1), section.IconColor ? section.IconColor : TextColor);
			Widget title = Make(h + 5, Kind::Text, h + 1);
			title.AlignY = .5f;
			title.FontSize = FontSize;
			title.Style = BoldHeaders ? Bold : 0u;
			title.Overflow = TextOverflow::Ellipsis;
			title.Align = TextAlign::Left;
			title.Foreground = section.Toggle && !section.Enabled ? MutedTextColor : TextColor;
			title.Options = ExcludeSemantics;
			tree.Add(title, section.Title);
			if (section.Movable && !m_ReadOnly) {
				Widget grip = Make(GripKey(s), Kind::Button, h + 1);
				grip.Width = grip.Height = HeaderHeight - 8;
				grip.AlignY = .5f;
				grip.Radius = 3;
				grip.Padding = 0;
				grip.BorderWidth = -1;
				grip.Background = k_Clear;
				grip.Options = Draggable;
				grip.DragGroup = SectionDragGroup;
				grip.Accent = AccentColor & 0xffffff00u;
				tree.Add(grip, {}, Kit::Text("inspector.reorder", "Drag to reorder"), Kit::Text("inspector.reorder", "Drag to reorder"));
				// Always the dotted grip: a move cross here reads as the Transform's own icon.
				(void)reorderIcon;
				AddIcon(tree, h + 14, GripKey(s), Icons::Grip, 14, m_DragSection == s ? AccentColor : Fade(MutedTextColor, 0xa0), 2.4f);
			}
			if (section.Menu) {
				Widget more = Make(h + 7, Kind::Button, h + 1);
				more.Width = more.Height = HeaderHeight - 8;
				more.AlignY = .5f;
				more.Radius = 3;
				more.Padding = 0;
				more.BorderWidth = -1;
				more.Background = k_Clear;
				tree.Add(more, {}, Kit::Text("inspector.componentOptions", "Component options"), Kit::Text("inspector.componentOptions", "Component options"));
				AddIcon(tree, h + 8, h + 7, Icons::More, 15, MutedTextColor, 2.6f);
			}
			Widget tail = Make(h + 11, Kind::Spacer, h + 1);
			tail.Width = 2;
			tree.Add(tail);
			// A section the user just closed stays built while it folds shut.
			if (!section.Expanded && !m_Folds.Closing(h + 12)) continue;
			Widget body = Make(h + 12, Kind::Column, box.Id);
			body.Height = -1;
			body.Padding = 9;
			body.Gap = 4;
			body.Options = m_Folds.ContentOptions(h + 12);
			tree.Add(body);
			const int rows = std::min(int(section.Rows.size()), RowLimit());
			for (int r = 0; r < rows; ++r) {
				if (!beforeRow || beforeRow(tree, h + 12, s, r)) BuildRow(tree, s, r, h + 12);
			}
		}
		if (Footer) {
			Widget footer = Make(FooterKey(), Kind::Column, m_First + 1);
			footer.Height = -1;
			tree.Add(footer);
			Footer(tree, FooterKey());
		}
	}

	void PropertyGrid::BuildNumber(WidgetTree& tree, Key handle, Key field, Key parent, const Property& p, int component, float weight,
		std::string_view letter, uint32_t letterColor) {
		const bool editable = !p.ReadOnly && !m_ReadOnly;
		Key host = parent;
		if (!letter.empty()) {
			// An axis: a colored letter that scrubs, then the field.
			host = field + 1;
			Widget group = Make(host, Kind::Row, parent);
			group.Weight = weight;
			group.Height = RowHeight - 2;
			group.AlignY = .5f;
			group.Background = FieldColor;
			group.Radius = FieldRadius();
			group.Style = FieldFrame;
			group.Options = ClipChildren;
			Outline(group);
			tree.Add(group);
			Widget axis = Make(handle, Kind::Text, host);
			// Only the letter carries the axis color.
			axis.Width = 16;
			axis.Height = RowHeight - 2;
			axis.FontSize = FontSize * .85f;
			axis.Style = Bold;
			axis.Align = TextAlign::Center;
			axis.AlignY = .5f;
			axis.Foreground = editable ? letterColor : MutedTextColor;
			axis.Options = editable ? uint32_t(PointerEvents | ScrubHorizontal) : 0u;
			tree.Add(axis, letter, {}, editable ? Kit::Text("inspector.scrub", "Drag to change") : std::string_view{});
		}
		Widget box = Make(field, Kind::TextField, host);
		box.Weight = letter.empty() ? weight : 1.f;
		box.Height = RowHeight - 2;
		box.AlignY = .5f;
		box.FontSize = FontSize;
		box.Padding = letter.empty() ? 7.f : 1.f;
		box.Radius = letter.empty() ? FieldRadius() : -1.f;
		box.Background = letter.empty() ? FieldColor : k_Clear;
		box.Foreground = !editable || (p.Mixed & (1u << component)) ? MutedTextColor : TextColor;
		box.BorderWidth = -1;
		if (letter.empty()) Outline(box);
		box.Input = p.Type == PropertyType::Int ? InputType::Number : InputType::Decimal;
		box.MaxLength = 64;
		box.Options = editable ? 0u : uint32_t(UI::ReadOnly);
		if (field == m_TypingField) tree.Add(box, m_TypedText, p.Name);
		else {
			m_Scratch = Format(p, component);
			tree.Add(box, m_Scratch, p.Name);
		}
	}

	void PropertyGrid::BuildRow(WidgetTree& tree, int s, int r, Key parent) {
		const Property& p = Sections[size_t(s)].Rows[size_t(r)];
		const Key k = RowKey(s, r);
		const bool editable = !p.ReadOnly && !m_ReadOnly && p.Type != PropertyType::Label;
		const bool vector = p.Type == PropertyType::Vector2 || p.Type == PropertyType::Vector3 || p.Type == PropertyType::Vector4;
		const bool stacked = vector && m_ContentWidth > 0 && m_ContentWidth < (p.NameWidth > 0 ? p.NameWidth : std::min(m_ContentWidth * .34f, LabelWidth)) + 30 + Components(p.Type) * (18 + FontSize * 2.6f);
		const float fieldHeight = p.Type == PropertyType::Graph ? RowHeight * 2.5f : RowHeight;
		const float labelHeight = stacked ? FontSize * 1.4f : RowHeight;
		Widget row = Make(k, stacked ? Kind::Column : Kind::Row, parent);
		row.Height = stacked ? labelHeight + fieldHeight + 2 : fieldHeight;
		row.Gap = stacked ? 2.f : 8.f;
		row.AlignY = .5f;
		tree.Add(row);
		// The label scrubs scalar numbers when dragged sideways.
		const bool scalar = p.Type == PropertyType::Float || p.Type == PropertyType::Int;
		Widget label = Make(k + 2, Kind::Text, k);
		if (p.NameWidth > 0) label.Width = stacked ? 0.f : p.NameWidth;
		else if (!stacked) {
			label.WidthPercent = 34;
			label.MaxWidth = LabelWidth - Indent;
		}
		label.Height = labelHeight;
		label.AlignY = .5f;
		label.FontSize = FontSize;
		label.Overflow = TextOverflow::Ellipsis;
		label.Align = TextAlign::Left;
		label.Foreground = p.ReadOnly || m_ReadOnly ? MutedTextColor : Mix(MutedTextColor, TextColor, .55f);
		label.Options = scalar && editable ? uint32_t(PointerEvents | ScrubHorizontal) : 0u;
		tree.Add(label, p.Name, {}, p.Tooltip);
		Widget editor = Make(k + 3, Kind::Row, k);
		editor.Height = fieldHeight;
		editor.Gap = 4;
		editor.AlignY = .5f;
		tree.Add(editor, {}, {}, p.Tooltip);
		// Keep text selectable and references revealable. Controls whose only action is editing
		// use Disabled so the renderer also mutes their marks, tracks, icons and hover feedback.
		const uint32_t readOnly = editable ? 0u : uint32_t(UI::ReadOnly);
		const uint32_t disabled = editable ? 0u : uint32_t(Disabled);
		switch (p.Type) {
		case PropertyType::Float:
		case PropertyType::Int:
			BuildNumber(tree, k + 2, FieldKey(s, r, 0), k + 3, p, 0, 1, {}, 0);
			break;
		case PropertyType::Vector2:
		case PropertyType::Vector3:
		case PropertyType::Vector4:
			for (int c = 0; c < Components(p.Type); ++c)
				BuildNumber(tree, ScrubKey(s, r, c), FieldKey(s, r, c), k + 3, p, c, 1, k_Axes[c], AxisColors[c]);
			break;
		case PropertyType::Bool: {
			Widget check = Make(k + 5, Kind::Checkbox, k + 3);
			check.Width = check.Height = std::min(16.f, RowHeight - 6);
			check.AlignY = .5f;
			check.Value = p.Values[0] >= .5f ? 1.f : 0.f;
			check.Accent = AccentColor;
			check.Options = disabled;
			tree.Add(check, {}, p.Name);
			if (p.Mixed & 1) {
				Widget mixed = Make(k + 24, Kind::Text, k + 3);
				mixed.Width = -1;
				mixed.AlignY = .5f;
				mixed.FontSize = FontSize;
				mixed.Foreground = MutedTextColor;
				tree.Add(mixed, k_Mixed);
			}
			break;
		}
		case PropertyType::String: {
			Widget field = Make(FieldKey(s, r, 0), Kind::TextField, k + 3);
			field.Height = RowHeight - 2;
			field.AlignY = .5f;
			field.FontSize = FontSize;
			field.Padding = 7;
			field.Radius = FieldRadius();
			field.Background = FieldColor;
			field.Foreground = !editable || (p.Mixed & 1) ? MutedTextColor : TextColor;
			Outline(field);
			field.MaxLength = 4096;
			field.Options = readOnly;
			const bool typing = FieldKey(s, r, 0) == m_TypingField;
			tree.Add(field, typing ? std::string_view(m_TypedText) : (p.Mixed & 1) ? k_Mixed : std::string_view(p.Text), p.Name);
			break;
		}
		case PropertyType::Color: {
			Widget swatch = Make(k + 5, Kind::Button, k + 3);
			swatch.Height = RowHeight - 4;
			swatch.AlignY = .5f;
			swatch.Radius = FieldRadius();
			const bool locked = !editable || !m_Enabled;
			swatch.Padding = locked ? 6.f : 0.f;
			swatch.BorderWidth = 1;
			swatch.BorderColor = BorderColor;
			swatch.Background = (p.Mixed & 15) ? FieldColor : ToColor(p.Values);
			if (!(p.Mixed & 15)) swatch.Style |= AlphaPreview;
			swatch.Options = disabled;
			// A dimmed swatch alone looks like a different color. Keep the true alpha for the checkerboard.
			if (locked && !(p.Mixed & 15))
				swatch.Background = Fade(Mix(swatch.Background, FieldColor, .35f), swatch.Background & 255u);
			m_Scratch.clear();
			if (p.Mixed & 15) m_Scratch = k_Mixed;
			else AppendHex(m_Scratch, ToColor(p.Values));
			tree.Add(swatch, (p.Mixed & 15) ? std::string_view(m_Scratch) : std::string_view{}, p.Name, m_Scratch);
			if (locked) {
				Widget lock = MakeIcon(k + 7, swatch.Id, Icons::Lock, std::min(16.f, FontSize + 2), TextColor);
				lock.AlignX = 1;
				lock.AlignY = .5f;
				tree.Add(lock, IconText(Icons::Lock));
			}
			break;
		}
		case PropertyType::Enum: {
			if (!p.ChoiceIcons.empty()) {
				// A button showing the chosen entry's icon and text with a chevron; it opens the kit's own list.
				const int chosen = int(std::max(0.f, std::floor(p.Values[0])));
				std::string_view choice = p.Choices;
				for (int i = 0; i < chosen && !choice.empty(); ++i) {
					const size_t end = choice.find('\n');
					choice = end == std::string_view::npos ? std::string_view() : choice.substr(end + 1);
				}
				choice = choice.substr(0, choice.find('\n'));
				Widget field = Make(k + 5, Kind::Button, k + 3);
				field.Height = RowHeight - 2;
				field.AlignY = .5f;
				field.Padding = 0;
				field.Radius = FieldRadius();
				field.BorderWidth = -1;
				field.Background = ButtonColor;
				field.Options = disabled;
				tree.Add(field, {}, p.Name, p.Tooltip);
				Widget inner = Make(k + 6, Kind::Row, k + 5);
				inner.Gap = 8;
				inner.AlignY = .5f;
				inner.Options = ExcludeSemantics;
				tree.Add(inner);
				Widget lead = Make(k + 26, Kind::Spacer, k + 6);
				lead.Width = 4;
				tree.Add(lead);
				const float icon = std::min(18.f, FontSize + 1);
				if (size_t(chosen) < p.ChoiceIcons.size()) AddIcon(tree, k + 7, k + 6, p.ChoiceIcons[size_t(chosen)], icon, TextColor, 1.6f);
				Widget name = Make(k + 24, Kind::Text, k + 6);
				name.AlignY = .5f;
				name.FontSize = FontSize;
				name.Overflow = TextOverflow::Ellipsis;
				name.Align = TextAlign::Left;
				name.Foreground = (p.Mixed & 1) ? MutedTextColor : TextColor;
				tree.Add(name, (p.Mixed & 1) ? k_Mixed : choice);
				AddIcon(tree, k + 25, k + 6, Icons::ChevronDown, icon * .85f, TextColor, 2);
				Widget tail = Make(k + 27, Kind::Spacer, k + 6);
				tail.Width = 2;
				tree.Add(tail);
				break;
			}
			Widget drop = Make(k + 5, Kind::Dropdown, k + 3);
			drop.Height = RowHeight - 2;
			drop.AlignY = .5f;
			drop.FontSize = FontSize;
			drop.Padding = 6;
			drop.Radius = FieldRadius();
			drop.Accent = AccentColor;
			drop.Background = ButtonColor;
			drop.BorderWidth = -1;
			drop.Foreground = TextColor;
			drop.Value = std::max(0.f, std::floor(p.Values[0]));
			drop.Options = disabled;
			tree.Add(drop, p.Choices, p.Name);
			break;
		}
		case PropertyType::Asset:
		case PropertyType::Entity: {
			if (p.PlainPicker) {
				Widget pick = Make(PickKey(s, r), Kind::Button, k + 3);
				pick.Height = RowHeight - 2;
				pick.AlignY = .5f;
				pick.Radius = FieldRadius();
				pick.Padding = 0;
				pick.BorderWidth = -1;
				pick.Background = ButtonColor;
				pick.Options = disabled;
				tree.Add(pick, {}, p.Name, p.Tooltip);
				Widget text = Make(k + 24, Kind::Text, pick.Id);
				text.Align = TextAlign::Left;
				text.Padding = 7;
				text.AlignY = .5f;
				text.FontSize = FontSize;
				text.Foreground = TextColor;
				text.Overflow = TextOverflow::Ellipsis;
				text.Options = ExcludeSemantics;
				tree.Add(text, (p.Mixed & 1) ? k_Mixed : p.Text.empty() ? Kit::Text("inspector.none", "None") : std::string_view(p.Text));
				break;
			}
			Widget box = Make(k + 6, Kind::Row, k + 3);
			box.Height = RowHeight - 2;
			const bool asset = p.Type == PropertyType::Asset;
			box.Gap = asset && editable ? 0 : 6;
			box.Radius = FieldRadius();
			box.AlignY = .5f;
			box.Background = FieldColor;
			Outline(box);
			box.Options = DropTarget | PointerEvents | readOnly;
			box.DragGroup = AssetDragGroup;
			tree.Add(box, {}, p.Name);
			// Sibling buttons keep a reveal click separate from the picker, including keyboard activation.
			Key content = box.Id;
			if (asset && editable) {
				Widget field = Make(PickKey(s, r), Kind::Button, box.Id);
				field.Padding = 0;
				field.BorderWidth = -1;
				field.Radius = FieldRadius();
				field.Background = k_Clear;
				tree.Add(field, {}, p.Name, p.Tooltip);
				Widget inner = Make(k + 27, Kind::Row, field.Id);
				inner.Gap = 6;
				tree.Add(inner);
				content = inner.Id;
			}
			Widget lead = Make(k + 26, Kind::Spacer, content);
			lead.Width = asset && editable ? 1.f : 2.f;
			tree.Add(lead);
			AddIcon(tree, k + 7, content, asset ? AssetIcon : EntityIcon, FontSize, MutedTextColor);
			Widget name = Make(k + 24, Kind::Text, content);
			name.AlignY = .5f;
			name.FontSize = FontSize;
			name.Overflow = TextOverflow::Ellipsis;
			name.Align = TextAlign::Left;
			name.Foreground = !editable || p.Text.empty() || (p.Mixed & 1) ? MutedTextColor : TextColor;
			name.Options = ExcludeSemantics;
			tree.Add(name, (p.Mixed & 1) ? k_Mixed : p.Text.empty() ? Kit::Text("inspector.none", "None") : std::string_view(p.Text));
			if (editable) {
				Widget pick = Make(asset ? RevealKey(s, r) : PickKey(s, r), Kind::Button, box.Id);
				pick.Width = pick.Height = RowHeight - 4;
				pick.AlignY = .5f;
				pick.Radius = FieldRadius();
				pick.Padding = 0;
				pick.BorderWidth = -1;
				pick.Background = k_Clear;
				const auto label = asset ? Kit::Text("inspector.reveal", "Show in Project") : Kit::Text("inspector.pick", "Pick");
				tree.Add(pick, {}, label, label);
				AddIcon(tree, k + 25, pick.Id, PickIcon, FontSize, MutedTextColor);
			}
			break;
		}
		case PropertyType::Slider: {
			Widget slider = Make(k + 5, Kind::Slider, k + 3);
			// The knob is as tall as the slider: about the text's height, not the row's.
			slider.Height = std::min(RowHeight - 6, FontSize + 2);
			slider.AlignY = .5f;
			slider.Accent = AccentColor;
			const float span = p.Max - p.Min;
			slider.Value = span > 0 ? std::clamp((p.Values[0] - p.Min) / span, 0.f, 1.f) : 0.f;
			slider.Options = disabled;
			tree.Add(slider, {}, p.Name);
			Widget field = Make(FieldKey(s, r, 0), Kind::TextField, k + 3);
			field.Width = 58;
			field.Height = RowHeight - 2;
			field.AlignY = .5f;
			field.FontSize = FontSize;
			field.Padding = 7;
			field.Radius = FieldRadius();
			field.Background = FieldColor;
			field.Foreground = editable ? TextColor : MutedTextColor;
			Outline(field);
			field.Input = InputType::Decimal;
			field.MaxLength = 32;
			field.Options = readOnly;
			if (FieldKey(s, r, 0) == m_TypingField) tree.Add(field, m_TypedText, p.Name);
			else { m_Scratch = Format(p, 0); tree.Add(field, m_Scratch, p.Name); }
			break;
		}
		case PropertyType::Graph: {
			Widget canvas = Make(FieldKey(s, r), Kind::Stack, editor.Id);
			canvas.Height = fieldHeight - 2;
			canvas.AlignY = .5f;
			canvas.Background = FieldColor;
			canvas.Radius = FieldRadius();
			canvas.Options = ClipChildren | PointerEvents | disabled;
			tree.Add(canvas, {}, p.Name, p.Tooltip);
			Widget curve = Make(GraphPathKey(s, r), Kind::Path, canvas.Id);
			curve.Options = ExcludeSemantics;
			curve.BorderWidth = 2;
			curve.BorderColor = editable ? AccentColor : MutedTextColor;
			tree.Add(curve, p.Text);
			break;
		}
		case PropertyType::Label: {
			if (p.Text.empty() && !p.ActionLabel.empty()) break;
			Widget text = Make(k + 5, Kind::Text, k + 3);
			text.AlignY = .5f;
			text.FontSize = FontSize;
			text.Overflow = TextOverflow::Ellipsis;
			text.Align = TextAlign::Left;
			text.Foreground = MutedTextColor;
			tree.Add(text, p.Text);
			break;
		}
		}
		if (!p.ActionLabel.empty()) {
			Widget action = Make(ActionKey(s, r), Kind::Button, editor.Id);
			const bool fullWidth = p.Type == PropertyType::Label && p.Text.empty();
			action.Width = fullWidth ? 0.f : -1.f;
			action.Overflow = TextOverflow::Ellipsis;
			action.Height = RowHeight - 2;
			action.AlignY = .5f;
			action.FontSize = FontSize;
			action.Padding = fullWidth ? 7.f : 10.f;
			if (fullWidth) action.Align = TextAlign::Left;
			action.Radius = FieldRadius();
			action.BorderWidth = -1;
			action.Background = ButtonColor;
			action.Foreground = TextColor;
			action.Options = m_ReadOnly || (fullWidth && p.ReadOnly) ? uint32_t(Disabled) : 0u;
			tree.Add(action, p.ActionLabel, {}, p.ActionTooltip);
		}
	}

	void PropertyGrid::BuildMagnifier(WidgetTree& tree, Key target) {
		Widget lens = Make(target + 1, Kind::Stack, target);
		lens.X = m_LensX;
		lens.Y = m_LensY;
		lens.Width = k_LensWidth;
		lens.Height = k_LensHeight;
		lens.Background = PopupColor;
		lens.BorderColor = BorderColor;
		lens.BorderWidth = 1;
		lens.Radius = 9 * m_Round;
		lens.ShadowColor = 0x00000090;
		lens.ShadowBlur = 14;
		lens.ShadowY = 4;
		lens.Options = ExcludeSemantics;
		tree.Add(lens);

		// Merge adjacent pixels of the same color. Flat UI surfaces need only one box per scanline.
		constexpr int side = 2 * k_LensRadius + 1;
		for (int row = 0; row < side; ++row) {
			int start = 0;
			uint32_t color = 0;
			for (int col = 0; col <= side; ++col) {
				const uint32_t next = col < side ? m_Sampler(m_SampleX, m_SampleY, col - k_LensRadius, row - k_LensRadius) : 0;
				if (color == next) continue;
				if (color) {
					Widget run = Make(target + 16 + Key(row * side + start), Kind::Box, lens.Id);
					run.X = k_Inset + start * k_Cell;
					run.Y = k_Inset + row * k_Cell;
					run.Width = (col - start) * k_Cell;
					run.Height = k_Cell;
					run.Background = color;
					run.Style = AlphaPreview;
					run.Radius = -1;
					run.Options = ExcludeSemantics;
					tree.Add(run);
				}
				start = col;
				color = next;
			}
		}

		// Keep the entire center pixel visible against both bright and dark neighbors.
		for (int i = 0; i < 2; ++i) {
			Widget ring = Make(target + 2 + Key(i), Kind::Box, lens.Id);
			const float outset = 2.f - i;
			ring.X = ring.Y = k_Inset + k_LensRadius * k_Cell - outset;
			ring.Width = ring.Height = k_Cell + 2 * outset;
			ring.BorderWidth = 1;
			ring.BorderColor = i ? 0xffffffff : 0x000000ff;
			ring.Radius = -1;
			ring.Options = ExcludeSemantics;
			tree.Add(ring);
		}
		Widget chip = Make(target + 4, Kind::Box, lens.Id);
		chip.X = 12;
		chip.Y = k_Inset + k_LensSize + 6;
		chip.Width = chip.Height = 16;
		chip.Background = m_Sample;
		chip.Style = AlphaPreview;
		chip.BorderColor = 0xffffff55;
		chip.BorderWidth = 1;
		chip.Radius = 4;
		chip.Options = ExcludeSemantics;
		tree.Add(chip);
		Widget label = Make(target + 5, Kind::Text, lens.Id);
		label.X = 36;
		label.Y = k_Inset + k_LensSize;
		label.Width = k_LensWidth - label.X;
		label.Height = 28;
		label.FontSize = 14;
		label.Foreground = TextColor;
		label.Align = TextAlign::Left;
		label.Options = ExcludeSemantics;
		m_Scratch.clear();
		AppendHex(m_Scratch, m_Sample);
		m_Scratch.resize(7);
		tree.Add(label, m_Scratch);
	}

	void PropertyGrid::BuildPopup(WidgetTree& tree, Key overlay) {
		m_Overlay = overlay;
		Property* p = At(m_PopupSection, m_PopupRow);
		if (!p) return;
		if (m_Sampler) {
			const Key target = PopupKey() + 14;
			Widget catcher = Make(target, Kind::Stack, overlay);
			catcher.Options = Popover | PointerEvents | BlockPointer;
			catcher.ZIndex = 3000;
			tree.Add(catcher, {}, Kit::Text("colorPicker.sample", "Pick a color. Escape cancels."));
			if (m_Sample) BuildMagnifier(tree, target);
			return;
		}
		if (m_ChoicePopup) { BuildChoicePopup(tree, overlay, *p); return; }
		const Key q = PopupKey();
		Widget popup = Make(q, Kind::Column, overlay);
		popup.Width = k_PopupWidth;
		popup.Height = -1;
		popup.Radius = 16 * m_Round;
		popup.Background = PopupColor;
		popup.BorderWidth = 1;
		popup.BorderColor = BorderColor;
		popup.ShadowColor = 0x00000090;
		popup.ShadowBlur = 24;
		MakeGlass(popup, 1.6f);
		popup.ShadowY = 8;
		popup.ZIndex = 3000;
		popup.Padding = 16;
		popup.Gap = 12;
		const Key fields = m_Popup.Build(tree, popup, q + 20, Kit::Text("colorPicker.name", "Color picker"), MutedTextColor);
		float hue[3];
		FromHsv(m_Hue, 1, 1, hue);
		const float hueColor[4] = { hue[0], hue[1], hue[2], 1 };
		// Saturation runs left to right over the hue, value top to bottom.
		Widget sv = Make(q + 1, Kind::Stack, fields);
		sv.Width = k_PopupInner;
		sv.Height = k_SvHeight;
		sv.Radius = 10;
		sv.Background = ToColor(hueColor);
		sv.Options = ClipChildren;
		tree.Add(sv);
		Widget white = Make(q + 2, Kind::Box, q + 1);
		white.Background = 0xffffffff;
		white.BackgroundEnd = 0xffffff00;
		tree.Add(white);
		Widget black = Make(q + 3, Kind::Box, q + 1);
		black.Background = 0x00000001;
		black.BackgroundEnd = 0x000000ff;
		black.GradientAngle = 90;
		tree.Add(black);
		Widget svTouch = Make(q + 4, Kind::Box, q + 1);
		svTouch.Options = PointerEvents;
		tree.Add(svTouch, {}, Kit::Text("colorPicker.sv", "Saturation and brightness"));
		Widget svMark = Make(q + 5, Kind::Box, q + 1);
		svMark.Width = svMark.Height = 16;
		svMark.X = m_Sat * k_PopupInner - 8;
		svMark.Y = (1 - m_Val) * k_SvHeight - 8;
		svMark.Radius = 8;
		svMark.BorderWidth = 2;
		svMark.BorderColor = 0xffffffff;
		svMark.Options = ExcludeSemantics;
		tree.Add(svMark);
		Widget hueBar = Make(q + 6, Kind::Stack, fields);
		hueBar.Width = k_PopupInner;
		hueBar.Height = k_BarHeight;
		hueBar.Radius = 10;
		hueBar.Background = 0xff0000ff;
		hueBar.BackgroundEnd = 0xff0000ff;
		hueBar.Options = PointerEvents | ClipChildren;
		tree.Add(hueBar, {}, Kit::Text("colorPicker.hue", "Hue"), "0.1667 #ffff00, 0.3333 #00ff00, 0.5 #00ffff, 0.6667 #0000ff, 0.8333 #ff00ff");
		Widget hueMark = Make(q + 8, Kind::Box, q + 6);
		hueMark.Width = 6;
		hueMark.X = m_Hue * k_PopupInner - 3;
		hueMark.BorderWidth = 1.5f;
		hueMark.BorderColor = 0xffffffff;
		hueMark.Radius = 1;
		hueMark.Options = ExcludeSemantics;
		tree.Add(hueMark);
		const uint32_t color = ToColor(p->Values);
		Widget alpha = Make(q + 9, Kind::Stack, fields);
		alpha.Width = k_PopupInner;
		alpha.Height = k_BarHeight;
		alpha.Radius = 10;
		alpha.Style |= AlphaPreview;
		alpha.Background = color & 0xffffff00u;
		alpha.BackgroundEnd = color | 255u;
		alpha.Options = PointerEvents | ClipChildren;
		alpha.BorderWidth = 1;
		alpha.BorderColor = BorderColor;
		tree.Add(alpha, {}, Kit::Text("colorPicker.alpha", "Opacity"));
		Widget alphaMark = Make(q + 10, Kind::Box, q + 9);
		alphaMark.Width = 6;
		alphaMark.X = p->Values[3] * k_PopupInner - 3;
		alphaMark.BorderWidth = 1.5f;
		alphaMark.BorderColor = 0xffffffff;
		alphaMark.Radius = 1;
		alphaMark.Options = ExcludeSemantics;
		tree.Add(alphaMark);
		Widget row = Make(q + 12, Kind::Row, fields);
		row.Height = RowHeight;
		row.Gap = 8;
		tree.Add(row);
		Widget hex = Make(q + 11, Kind::TextField, row.Id);
		hex.Height = RowHeight;
		hex.FontSize = FontSize;
		hex.Padding = 10;
		hex.Radius = 10;
		hex.Background = FieldColor;
		hex.Foreground = TextColor;
		hex.BorderWidth = -1;
		hex.MaxLength = 9;
		m_Scratch.clear();
		AppendHex(m_Scratch, color);
		tree.Add(hex, m_TypingField == q + 11 ? std::string_view(m_TypedText) : std::string_view(m_Scratch), Kit::Text("colorPicker.hex", "Hex color"));
		if (CaptureColors) {
			Widget pick = Make(q + 13, Kind::Button, row.Id);
			pick.Width = PipetteIcon.Empty() ? 82.f : RowHeight + 8;
			pick.Padding = 0;
			pick.FontSize = FontSize;
			pick.Foreground = TextColor;
			pick.Background = FieldColor;
			pick.Radius = FieldRadius();
			pick.BorderWidth = -1;
			const auto label = Kit::Text("colorPicker.pick", "Pick");
			tree.Add(pick, PipetteIcon.Empty() ? label : std::string_view{}, label, Kit::Text("colorPicker.tip", "Pick a color from this window (Esc to cancel)"));
			AddIcon(tree, q + 18, pick.Id, PipetteIcon, 20, TextColor);
		}
	}

	// An Enum row's list: each entry's icon and text, the chosen one checked at the right, under the field.
	void PropertyGrid::BuildChoicePopup(WidgetTree& tree, Key overlay, const Property& p) {
		const Key q = PopupKey();
		Widget popup = Make(q, Kind::Column, overlay);
		popup.Width = m_ChoiceWidth;
		popup.Height = -1;
		popup.Padding = 4;
		popup.Gap = 0;
		popup.Radius = FieldRadius() + 2;
		popup.Background = PopupColor;
		popup.BorderWidth = 1;
		popup.BorderColor = BorderColor;
		popup.ShadowColor = 0x00000080;
		popup.ShadowBlur = 16;
		popup.ShadowY = 4;
		MakeGlass(popup, 1.6f);
		popup.ZIndex = 3000;
		m_Popup.Build(tree, popup, q + 20, p.Name, MutedTextColor);
		const int chosen = int(std::max(0.f, std::floor(p.Values[0])));
		const float icon = std::min(18.f, FontSize + 1);
		std::string_view rest = p.Choices;
		for (int i = 0; i < 120; ++i) {
			const size_t end = rest.find('\n');
			const std::string_view text = rest.substr(0, end);
			rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
			const Key c = ChoiceKey(i);
			Widget entry = Make(c, Kind::Button, q);
			entry.Height = RowHeight;
			entry.Padding = 0;
			entry.Radius = FieldRadius();
			entry.BorderWidth = -1;
			entry.Background = k_Clear;
			tree.Add(entry, {}, text);
			Widget inner = Make(c + 1, Kind::Row, c);
			inner.Gap = 8;
			inner.AlignY = .5f;
			inner.Options = ExcludeSemantics;
			tree.Add(inner);
			Widget marker = Make(c + 6, Kind::Box, c + 1);
			marker.Width = 4;
			marker.Height = RowHeight * .5f;
			marker.AlignY = .5f;
			marker.Radius = 2;
			marker.Background = i == chosen && !(p.Mixed & 1) ? AccentColor : k_Clear;
			tree.Add(marker);
			if (size_t(i) < p.ChoiceIcons.size()) AddIcon(tree, c + 2, c + 1, p.ChoiceIcons[size_t(i)], icon, TextColor, 1.6f);
			Widget name = Make(c + 3, Kind::Text, c + 1);
			name.AlignY = .5f;
			name.FontSize = FontSize;
			name.Overflow = TextOverflow::Ellipsis;
			name.Align = TextAlign::Left;
			name.Foreground = TextColor;
			tree.Add(name, text);
			if (i == chosen && !(p.Mixed & 1)) AddIcon(tree, c + 4, c + 1, Icons::Check, icon * .9f, TextColor, 2.2f);
			Widget tail = Make(c + 5, Kind::Spacer, c + 1);
			tail.Width = 4;
			tree.Add(tail);
			if (end == std::string_view::npos) break;
		}
	}

	void PropertyGrid::FinishEdit(bool closePopup) {
		End(m_EditSection, m_EditRow);
		m_PopupDrag = 0;
		if (closePopup && PopupOpen()) {
			m_Sampler = {};
			m_PopupSection = m_PopupRow = -1;
			m_ChoicePopup = false;
			if (m_TypingField == PopupKey() + 11) m_TypingField = 0;
			Notify();
		}
	}

	void PropertyGrid::Begin(int s, int r) {
		if (m_EditSection == s && m_EditRow == r) return;
		if (m_EditSection >= 0) End(m_EditSection, m_EditRow);
		m_EditSection = s;
		m_EditRow = r;
		if (EditBegan) EditBegan(s, r);
	}

	void PropertyGrid::End(int s, int r) {
		if (m_EditSection != s || m_EditRow != r || s < 0) return;
		m_EditSection = m_EditRow = -1;
		m_Scrubbing = false;
		if (EditEnded) EditEnded(s, r);
	}

	void PropertyGrid::Set(Document& document, int s, int r, int component, float value) {
		Property* p = At(s, r);
		if (!p) return;
		if (p->Type == PropertyType::Int) value = std::round(value);
		if (p->Max > p->Min) value = std::clamp(value, p->Min, p->Max);
		if (p->Values[component] == value && !(p->Mixed & (1u << component))) return;
		p->Values[component] = value;
		p->Mixed &= uint8_t(~(1u << component));
		if (Numeric(p->Type)) {
			const Key field = FieldKey(s, r, component);
			if (field != m_TypingField) document.SetText(field, Format(*p, component));
		}
		if (p->Type == PropertyType::Slider) {
			const float span = p->Max - p->Min;
			if (span > 0) document.SetValue(RowKey(s, r) + 5, std::clamp((value - p->Min) / span, 0.f, 1.f));
		}
		if (ValueChanged) ValueChanged(s, r, component);
	}

	void PropertyGrid::SetExact(Document& document, int s, int r, int component, ExactNumber value) {
		Property* p = At(s, r);
		if (!p || (p->Exact[size_t(component)] == value && !(p->Mixed & (1u << component)))) return;
		p->Values[component] = Rounded(value);
		p->Exact[size_t(component)] = value;
		p->Mixed &= uint8_t(~(1u << component));
		// The host may limit the value, so its answer is what the field shows.
		if (ValueChanged) ValueChanged(s, r, component);
		p = At(s, r);
		if (!p) return;
		const Key field = FieldKey(s, r, component);
		if (field != m_TypingField) document.SetText(field, Format(*p, component));
		if (p->Type == PropertyType::Slider && p->Max > p->Min)
			document.SetValue(RowKey(s, r) + 5, std::clamp((p->Values[component] - p->Min) / (p->Max - p->Min), 0.f, 1.f));
	}

	void PropertyGrid::CommitField(Document& document, int s, int r, int component) {
		Property* p = At(s, r);
		const Key field = FieldKey(s, r, component);
		std::string_view text;
		if (!document.GetText(field, text)) text = m_TypedText;
		const std::string typed(text);
		if (m_TypingField != field) return;
		m_TypingField = 0;
		m_TypedText.clear();
		// A focus change alone must not round a value to its display precision or clear mixed strings.
		if (!p || !m_FieldEdited) { Notify(); return; }
		if (p->Type == PropertyType::String) {
			if (typed != p->Text || (p->Mixed & 1)) {
				Begin(s, r);
				p->Text = typed;
				p->Mixed &= uint8_t(0xfe);
				if (ValueChanged) ValueChanged(s, r, 0);
				End(s, r);
			}
			Notify();
			return;
		}
		float value;
		ExactNumber exact = p->Exact[size_t(component)];
		// Mixed values have no common number to continue from.
		const auto evaluate = [&](double& result) {
			const bool mixed = p->Mixed & (1u << component);
			const double current = mixed ? 0 : IsExact(exact) ? std::visit([](auto v) {
				if constexpr (std::is_same_v<decltype(v), std::monostate>) return 0.0;
				else return double(v);
			}, exact) : double(p->Values[component]);
			return Evaluate && Evaluate(typed, current, result) && std::isfinite(result);
		};
		double result = 0;
		if (IsExact(exact)) {
			bool parsed = ParseExact(typed, exact, exact);
			if (!parsed && evaluate(result)) { exact = Converted(result, exact); parsed = true; }
			if (parsed) {
				Begin(s, r);
				SetExact(document, s, r, component, exact);
				End(s, r);
			}
		}
		else if (ParseNumber(typed, value) || (evaluate(result) && std::isfinite(value = float(result)))) {
			Begin(s, r);
			Set(document, s, r, component, value);
			End(s, r);
		}
		// Shows the stored value again (rejected input, rounding, limits). The callbacks may have rebuilt the rows.
		if ((p = At(s, r))) document.SetText(field, Format(*p, component));
		Notify();
	}

	void PropertyGrid::SetColor(int s, int r, const float (&rgba)[4]) {
		Property* p = At(s, r);
		if (!p || p->Type != PropertyType::Color || p->ReadOnly || m_ReadOnly) return;
		Begin(s, r);
		std::copy(rgba, rgba + 4, p->Values);
		p->Mixed = 0;
		if (PopupOpen() && m_PopupSection == s && m_PopupRow == r) ToHsv(p->Values, m_Hue, m_Sat, m_Val);
		if (ValueChanged) ValueChanged(s, r, 0);
		End(s, r);
		Notify();
	}

	void PropertyGrid::PickColor(Document& document, const Event& e) {
		Property* p = At(m_PopupSection, m_PopupRow);
		if (!p) return;
		Rect b;
		if (!document.GetBounds(e.Id, b) || b.Width <= 0) return;
		const float x = std::clamp((e.X - b.X) / b.Width, 0.f, 1.f), y = std::clamp((e.Y - b.Y) / std::max(1.f, b.Height), 0.f, 1.f);
		Begin(m_PopupSection, m_PopupRow);
		if (m_PopupDrag == 3) {
			p->Values[3] = x;
			p->Mixed &= 7;
		} else {
			if (m_PopupDrag == 1) { m_Sat = x; m_Val = 1 - y; }
			else m_Hue = std::min(x, .9999f);
			FromHsv(m_Hue, m_Sat, m_Val, p->Values);
			p->Mixed &= 8;
		}
		if (ValueChanged) ValueChanged(m_PopupSection, m_PopupRow, 0);
		Notify();
	}

	bool PropertyGrid::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		const Key q = PopupKey();
		if (e.Id >= q && e.Id < q + 1024) {
			Property* p = At(m_PopupSection, m_PopupRow);
			if (!p || p->ReadOnly || m_ReadOnly) return true;
			if (m_Sampler) {
				if (e.Type == EventType::PointerDown) document.ClaimPointer(e.Id);
				if (e.Type == EventType::PointerUp || e.Type == EventType::Cancel || e.Type == EventType::ContextMenu) {
					const uint32_t color = e.Type == EventType::PointerUp ? m_Sampler(e.X, e.Y, 0, 0) : 0;
					m_Sampler = {};
					m_Sample = 0;
					if (color && p && p->Type == PropertyType::Color && !p->ReadOnly && !m_ReadOnly) {
						Begin(m_PopupSection, m_PopupRow);
						for (int c = 0; c < 3; ++c) p->Values[c] = float((color >> (24 - 8 * c)) & 255) / 255;
						p->Mixed &= 8;
						ToHsv(p->Values, m_Hue, m_Sat, m_Val);
						if (ValueChanged) ValueChanged(m_PopupSection, m_PopupRow, 0);
						End(m_PopupSection, m_PopupRow);
					}
					Notify();
				}
				return true;
			}
			if (m_Popup.HandleEvent(document, e)) { Notify(); return true; }
			if (e.Id == q + 13 && e.Type == EventType::Click && CaptureColors && p) {
				m_Sampler = CaptureColors(document);
				Notify();
				return true;
			}
			if (m_ChoicePopup && e.Id >= ChoiceKey(0) && e.Type == EventType::Click) {
				const int s = m_PopupSection, r = m_PopupRow;
				const int choice = int((e.Id - ChoiceKey(0)) / 8);
				m_PopupSection = m_PopupRow = -1;
				m_ChoicePopup = false;
				if (p && !p->ReadOnly && (p->Values[0] != float(choice) || (p->Mixed & 1))) {
					Begin(s, r);
					p->Values[0] = float(choice);
					p->Mixed = 0;
					if (ValueChanged) ValueChanged(s, r, 0);
					End(s, r);
				}
				Notify();
				return true;
			}
			if (e.Id == q && e.Type == EventType::Cancel) {
				const int s = m_PopupSection, r = m_PopupRow;
				m_PopupSection = m_PopupRow = -1;
				m_ChoicePopup = false;
				if (m_TypingField == q + 11) m_TypingField = 0;
				End(s, r);
				Notify();
			} else if (e.Type == EventType::PointerDown && p) {
				m_PopupDrag = e.Id == q + 4 ? 1 : e.Id == q + 6 ? 2 : e.Id == q + 9 ? 3 : 0;
				if (m_PopupDrag) {
					document.ClaimPointer(e.Id);
					PickColor(document, e);
				}
			} else if (e.Type == EventType::PointerMove && m_PopupDrag && p) PickColor(document, e);
			else if (e.Type == EventType::PointerUp && m_PopupDrag) FinishEdit();
			else if (e.Id == q + 11 && p) {
				std::string_view text;
				if (e.Type == EventType::Edited && document.GetText(e.Id, text)) { m_TypingField = e.Id; m_TypedText = text; }
				else if ((e.Type == EventType::Submitted || e.Type == EventType::Blur) && m_TypingField == e.Id) {
					float value[4];
					m_TypingField = 0;
					if (ParseHex(m_TypedText, value)) {
						Begin(m_PopupSection, m_PopupRow);
						std::copy(value, value + 4, p->Values);
						p->Mixed = 0;
						ToHsv(value, m_Hue, m_Sat, m_Val);
						if (ValueChanged) ValueChanged(m_PopupSection, m_PopupRow, 0);
						End(m_PopupSection, m_PopupRow);
					}
					m_TypedText.clear();
					Notify();
				}
			}
			return true;
		}
		// A dragged section lands where it shows, wherever on the grid it is released.
		if (e.Type == EventType::Drop && m_DragSection >= 0 && e.Related == GripKey(m_DragSection)) {
			const int from = m_DragSection, to = m_DropSection;
			m_DragSection = m_DropSection = -1;
			m_LiftY = 0;
			if (to >= 0 && to != from && size_t(from) < Sections.size() && size_t(to) < Sections.size() && Sections[size_t(from)].Movable && Sections[size_t(to)].Movable && SectionMoved)
				SectionMoved(from, to);
			Notify();
			return true;
		}
		int s, r;
		Key part;
		if (!Locate(e.Id, s, r, part)) return true;
		PropertySection& section = Sections[size_t(s)];
		if (r < 0) {
			if (e.Type == EventType::ContextMenu) {
				if (SectionMenu) SectionMenu(s, e.X, e.Y);
				return true;
			}
			if (part == 13 && e.Type == EventType::DragStart && section.Movable && !m_ReadOnly) {
				m_DragSection = s;
				m_DropSection = s;
				m_LiftY = 0;
				m_GrabPending = true;
				Notify();
				return true;
			}
			if (e.Type == EventType::Drop) return true;
			if (e.Type == EventType::DragEnd || e.Type == EventType::DragCancel) {
				// Cancelled (Escape, or released off the grid): the boxes slide back to their places.
				if (m_DragSection >= 0) { m_SettleSection = m_DragSection; m_DragSection = m_DropSection = -1; m_LiftY = 0; m_Settle = .3f; Notify(); }
				return true;
			}
			if (part == 0 && e.Type == EventType::Click) {
				section.Expanded = !section.Expanded;
				m_Folds.Toggle(HeaderKey(s) + 12, HeaderKey(s) + 2, section.Expanded);
				if (SectionExpanded) SectionExpanded(s, section.Expanded);
				Notify();
			} else if (part == 3 && e.Type == EventType::Change && !m_ReadOnly) {
				section.Enabled = e.Value >= .5f;
				if (SectionToggled) SectionToggled(s, section.Enabled);
				Notify();
			} else if (part == 7 && e.Type == EventType::Click && SectionMenu) {
				Rect b;
				document.GetBounds(e.Id, b);
				SectionMenu(s, b.X, b.Y + b.Height);
			}
			return true;
		}
		Property& p = section.Rows[size_t(r)];
		if (e.Id == ActionKey(s, r)) {
			if (e.Type == EventType::Click && !m_ReadOnly && !p.ActionLabel.empty() && ActionRequested
				&& !(p.Type == PropertyType::Label && p.Text.empty() && p.ReadOnly)) ActionRequested(s, r);
			return true;
		}
		const bool editable = !p.ReadOnly && !m_ReadOnly && p.Type != PropertyType::Label;
		if (e.Type == EventType::ContextMenu && part >= 4 && (p.Type == PropertyType::Asset || p.Type == PropertyType::Entity)) {
			if (editable && ReferenceMenu) ReferenceMenu(s, r, e.X, e.Y);
			return true;
		}
		if (e.Type == EventType::ContextMenu && part == 5 && p.Type == PropertyType::Color) {
			if (ColorMenu) ColorMenu(s, r, e.X, e.Y);
			return true;
		}
		if (e.Type == EventType::Drop && part == 6 && (p.Type == PropertyType::Asset || p.Type == PropertyType::Entity)) {
			if (editable && AssetDropped) AssetDropped(s, r, e.Related);
			return true;
		}
		if (p.Type == PropertyType::Asset && !p.PlainPicker &&
			((e.Type == EventType::Click && e.Id == RevealKey(s, r)) || (!editable && e.Type == EventType::PointerDown && part == 6))) {
			if (!p.Mixed && !p.Text.empty() && ReferenceClicked) ReferenceClicked(s, r);
			return true;
		}
		if (e.Type == EventType::PointerDown && part == 6 && p.Type == PropertyType::Entity) {
			// The field also hears presses on its picker button, which only picks.
			Rect pick;
			const bool onPicker = document.GetBounds(PickKey(s, r), pick) && pick.Contains(e.X, e.Y);
			if (!onPicker && ReferenceClicked) ReferenceClicked(s, r);
			return true;
		}
		// Scrub handles: the label of scalars, the axis letters of vectors.
		int scrub = -1;
		if (part == 2 && (p.Type == PropertyType::Float || p.Type == PropertyType::Int)) scrub = 0;
		else if (part >= 8 && part < 24 && (part - 8) % 4 == 0) scrub = int((part - 8) / 4);
		int field = -1;
		if (part >= 9 && part < 24 && (part - 9) % 4 == 0) field = int((part - 9) / 4);
		if (p.Type == PropertyType::Graph) return true;
		if (scrub >= 0 && editable) {
			if (e.Type == EventType::PointerDown) {
				document.ClaimPointer(e.Id);
				Begin(s, r);
				m_Scrubbing = true;
				m_EditComponent = scrub;
				m_ScrubX = e.X;
				m_ScrubStart = (p.Mixed & (1u << scrub)) ? 0.f : p.Values[scrub];
				m_ScrubExact = p.Exact[size_t(scrub)];
				if (p.Mixed & (1u << scrub)) std::visit([&](auto v) { m_ScrubExact = decltype(v){}; }, ExactNumber(m_ScrubExact));
			} else if (e.Type == EventType::PointerMove && m_Scrubbing && m_EditSection == s && m_EditRow == r && m_EditComponent == scrub) {
				const float step = p.Type == PropertyType::Int ? std::max(p.Step, .1f) : p.Step;
				if (IsExact(m_ScrubExact))
					SetExact(document, s, r, scrub, Clamped(Moved(m_ScrubExact, double(e.X - m_ScrubX) * step), p.Min, p.Max));
				else Set(document, s, r, scrub, m_ScrubStart + (e.X - m_ScrubX) * step);
			} else if (e.Type == EventType::PointerUp && m_Scrubbing) {
				m_Scrubbing = false;
				m_EditComponent = -1;
				End(s, r);
			}
			return true;
		}
		if (field >= 0) {
			std::string_view text;
			if (e.Type == EventType::Focus && editable) {
				m_TypingField = e.Id;
				m_FieldEdited = false;
				m_TypedText = document.GetText(e.Id, text) ? std::string(text) : std::string();
				// A mixed value starts empty.
				if (m_TypedText == k_Mixed) { m_TypedText.clear(); document.SetText(e.Id, {}); }
			} else if (e.Type == EventType::Edited && document.GetText(e.Id, text)) {
				m_TypingField = e.Id;
				m_FieldEdited = true;
				m_TypedText = text;
			} else if (e.Type == EventType::Submitted || e.Type == EventType::Blur) CommitField(document, s, r, field);
			return true;
		}
		if (!editable) return true;
		if (part == 5) {
			if (p.Type == PropertyType::Bool && e.Type == EventType::Change) {
				Begin(s, r);
				p.Values[0] = e.Value >= .5f ? 1.f : 0.f;
				p.Mixed = 0;
				if (ValueChanged) ValueChanged(s, r, 0);
				End(s, r);
				Notify();
			} else if (p.Type == PropertyType::Enum && e.Type == EventType::Change) {
				Begin(s, r);
				p.Values[0] = std::floor(e.Value);
				p.Mixed = 0;
				if (ValueChanged) ValueChanged(s, r, 0);
				End(s, r);
			} else if (p.Type == PropertyType::Slider && e.Type == EventType::Change) {
				// The final value may arrive on release, even when the slider keeps keyboard focus.
				Begin(s, r);
				const float value = p.Min + std::clamp(e.Value, 0.f, 1.f) * (p.Max - p.Min);
				p.Values[0] = value;
				if (IsExact(p.Exact[0])) {
					p.Exact[0] = Converted(value, p.Exact[0]);
					p.Values[0] = Rounded(p.Exact[0]);
				}
				p.Mixed = 0;
				document.SetText(FieldKey(s, r, 0), Format(p, 0));
				if (ValueChanged) ValueChanged(s, r, 0);
				if (!document.IsPressed(e.Id)) End(s, r);
			} else if (p.Type == PropertyType::Slider && e.Type == EventType::Blur) End(s, r);
			else if (p.Type == PropertyType::Enum && !p.ChoiceIcons.empty() && e.Type == EventType::Click) {
				// Toggles the list under the field, as wide as the field.
				Rect b;
				document.GetBounds(e.Id, b);
				const bool reopen = !(m_PopupSection == s && m_PopupRow == r && m_ChoicePopup);
				m_PopupSection = reopen ? s : -1;
				m_PopupRow = reopen ? r : -1;
				m_ChoicePopup = reopen;
				m_Popup.Movable = false;
				m_Popup.Place(b.X, b.Y + b.Height + 2);
				m_ChoiceWidth = std::max(b.Width, 120.f);
				Notify();
			}
			else if (p.Type == PropertyType::Color && e.Type == EventType::Click) {
				m_ChoicePopup = false;
				Rect b;
				document.GetBounds(e.Id, b);
				m_PopupSection = s;
				m_PopupRow = r;
				m_Popup.Movable = true;
				// Keep the neighboring fields visible on either side of a docked inspector.
				constexpr float gap = 8;
				Rect grid, screen;
				document.GetBounds(m_Overlay, screen);
				float x = std::max(0.f, b.X + b.Width - screen.X - k_PopupWidth);
				float y = b.Y - screen.Y + b.Height + gap;
				if (document.GetBounds(m_First, grid)) {
					const float left = grid.X - screen.X, right = screen.Width - left - grid.Width;
					if (std::max(left, right) >= k_PopupWidth + gap) {
						x = left >= right ? left - gap - k_PopupWidth : left + grid.Width + gap;
						y = b.Y - screen.Y;
					}
				}
				m_Popup.Place(x, y);
				ToHsv(p.Values, m_Hue, m_Sat, m_Val);
				Notify();
			}
			return true;
		}
		if (e.Id == PickKey(s, r) && e.Type == EventType::Click && PickRequested) PickRequested(s, r);
		return true;
	}

	void PropertyGrid::Update(Document& document, float dt) {
		// A dependency can lock the property while its picker is on the overlay.
		if (PopupOpen()) {
			const auto* p = At(m_PopupSection, m_PopupRow);
			if (!m_Enabled || m_ReadOnly || !p || p->ReadOnly) FinishEdit(true);
		}
		// Releasing at the last sampled position produces no Change event.
		if (m_EditSection >= 0) {
			const auto* p = At(m_EditSection, m_EditRow);
			if (p && p->Type == PropertyType::Slider && !document.IsPressed(RowKey(m_EditSection, m_EditRow) + 5))
				End(m_EditSection, m_EditRow);
		}
		Rect content;
		if (document.GetBounds(m_First + 1, content) && std::abs(content.Width - m_ContentWidth) > .5f) {
			m_ContentWidth = content.Width;
			Notify();
		}
		Rect screen;
		if (PopupOpen() && m_Overlay && document.GetBounds(m_Overlay, screen)) {
			if (m_Sampler) {
				float x, y;
				if (document.GetPointer(x, y)) {
					const uint32_t sample = m_Sampler(x, y, 0, 0);
					auto place = [](float pos, float extent, float size) {
						constexpr float gap = 16;
						const float offset = pos + gap + size <= extent ? pos + gap : pos - gap - size;
						return std::clamp(offset, 0.f, std::max(0.f, extent - size));
					};
					const float left = place(x - screen.X, screen.Width, k_LensWidth);
					const float top = place(y - screen.Y, screen.Height, k_LensHeight);
					if (sample != m_Sample || x != m_SampleX || y != m_SampleY || left != m_LensX || top != m_LensY) {
						m_Sample = sample;
						m_SampleX = x;
						m_SampleY = y;
						m_LensX = left;
						m_LensY = top;
						Notify();
					}
				} else if (m_Sample) {
					m_Sample = 0;
					Notify();
				}
			} else if (m_Popup.Update(document)) Notify();
		}
		if (m_Folds.Active() && m_Folds.Update(document, dt)) Notify();
		// After a cancelled drag the boxes stay Animated until they have slid back.
		if (m_Settle > 0 && (m_Settle -= dt) <= 0) { m_Settle = 0; Notify(); }
		const int sections = std::min(int(Sections.size()), k_MaxSections);
		// The drag's end is reported by its section, which can be gone by then.
		if (m_DragSection >= 0 && !document.GetDrag().Source) { m_DragSection = m_DropSection = -1; m_LiftY = 0; Notify(); }
		const int d = m_DragSection;
		if (d < 0 || d >= sections) return;
		const DragState drag = document.GetDrag();
		Rect column, box;
		if (!drag.Source || !document.GetBounds(m_First + 1, column)) return;
		// Box heights from the layout; ones scrolled out of view keep their last height.
		if (m_Heights.size() < size_t(sections)) m_Heights.resize(size_t(sections), HeaderHeight);
		for (int s = 0; s < sections; ++s)
			if (document.GetBounds(SectionKey(s), box)) m_Heights[size_t(s)] = box.Height;
		if (m_GrabPending) {
			// Held by its grip: the drag starts only after the pointer has moved, so the press point is gone.
			Rect grip;
			if (!document.GetBounds(SectionKey(d), box) || !document.GetBounds(GripKey(d), grip)) return;
			m_Grab = grip.Y + grip.Height * .5f - (box.Y - m_LiftY);
			m_GrabPending = false;
		}
		// The pointer passing the middle of another section's box as it shows now (the gap included) moves the landing
		// place past it, within the run of movable sections around it (pinned ones such as Transform keep their place).
		int first = d, last = d;
		while (first > 0 && Sections[size_t(first - 1)].Movable) --first;
		while (last + 1 < sections && Sections[size_t(last + 1)].Movable) ++last;
		const int current = m_DropSection >= 0 ? m_DropSection : d;
		const float pointer = drag.Y - column.Y;
		float y = 0;
		int landing = 0, other = 0;
		for (int s = 0; s < sections; ++s) {
			if (s == d) continue;
			const float top = y + (other++ >= current ? m_Heights[size_t(d)] : 0.f);
			if (top + m_Heights[size_t(s)] * .5f < pointer) ++landing;
			y += m_Heights[size_t(s)];
		}
		landing = std::clamp(landing, first, last);
		if (landing != m_DropSection) { m_DropSection = landing; Notify(); }
		// Its slot is below the boxes before it in the new order; the lift keeps it under the pointer.
		float slot = 0;
		for (int s = 0, shown = 0; s < sections && shown < landing; ++s)
			if (s != d) { slot += m_Heights[size_t(s)]; ++shown; }
		const float lift = drag.Y - m_Grab - column.Y - slot;
		if (lift != m_LiftY) {
			m_LiftY = lift;
			document.SetGeometry(SectionKey(d), { 0, lift, 0, -1 });
		}
	}
}

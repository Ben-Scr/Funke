#define FUNKE_UI_BUILD
#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke::UI {
	namespace {
		constexpr uint32_t k_None = UINT32_MAX;
		constexpr size_t k_MaxWidgets = 1u << 20;
		constexpr uint32_t k_MaxDepth = 128;

		float Unit(float x) { return std::clamp(x, 0.f, 1.f); }
		bool Control(Kind type) {
			return type == Kind::Button || type == Kind::Slider || type == Kind::Toggle || type == Kind::TextField || type == Kind::Dropdown;
		}
		bool Valid(const Widget& w, size_t bytes) {
			auto size = [](float x) { return x == -1 || (x >= 0 && x <= 1e7f); };
			return w.Id && w.Type <= Kind::Dropdown && !(w.Options & ~1023u) && (!(w.Options & Multiline) || w.Type == Kind::TextField)
				&& (w.Type != Kind::Grid || (w.Columns && w.Columns <= 1024))
				&& w.RowHeight >= 0 && w.RowHeight <= 1e7f
				&& w.NameOffset <= bytes && w.NameLength <= bytes - w.NameOffset
				&& (!(w.Options & Horizontal) || w.Type == Kind::Scroll)
				&& size(w.Width) && size(w.Height) && std::abs(w.X) <= 1e7f && std::abs(w.Y) <= 1e7f
				&& w.AlignX >= 0 && w.AlignX <= 1 && w.AlignY >= 0 && w.AlignY <= 1
				&& w.Padding >= 0 && w.Padding <= 1e6f && w.Gap >= 0 && w.Gap <= 1e6f
				&& w.Weight > 0 && w.Weight <= 1e6f && w.FontSize >= 0 && w.FontSize <= 4096
				&& w.Duration >= 0 && w.Duration <= 3600 && std::isfinite(w.Value)
				&& w.TextOffset <= bytes && w.TextLength <= bytes - w.TextOffset;
		}
		Rect Intersect(Rect a, Rect b) {
			const float x = std::max(a.X, b.X), y = std::max(a.Y, b.Y);
			return { x, y, std::max(0.f, std::min(a.X + a.Width, b.X + b.Width) - x),
				std::max(0.f, std::min(a.Y + a.Height, b.Y + b.Height) - y) };
		}
		struct Line { int Start, End; };
		struct FieldLayout {
			std::vector<Line> Lines;
			float Wrap = -1, Scroll = 0;
			int Row(int pos, bool trailing) const {
				auto it = std::upper_bound(Lines.begin(), Lines.end(), pos,
					[](int p, Line l) { return p < l.Start; });
				int row = std::max(0, int(it - Lines.begin()) - 1);
				if (trailing && row && Lines[row - 1].End == pos) --row;
				return row;
			}
		};
		struct TextEdit {
			int At, Anchor, Caret;
			std::string Removed, Inserted;
			size_t Bytes() const { return Removed.size() + Inserted.size(); }
		};
		struct TextHistory {
			std::deque<TextEdit> Edits;
			size_t Cursor = 0, Bytes = 0;
			void Record(int at, int anchor, int caret, std::string_view removed, const std::string& inserted) {
				constexpr size_t budget = 1024 * 1024;
				while (Edits.size() > Cursor) {
					Bytes -= Edits.back().Bytes();
					Edits.pop_back();
				}
				const size_t cost = removed.size() + inserted.size();
				while (!Edits.empty() && (Edits.size() >= 128 || Bytes + cost > budget)) {
					Bytes -= Edits.front().Bytes();
					Edits.pop_front();
				}
				if (cost <= budget) {
					Edits.push_back({ at, anchor, caret, std::string(removed), inserted });
					Bytes += cost;
				}
				Cursor = Edits.size();
			}
		};
		struct Node {
			Widget Spec;
			std::string Label, Name;
			std::unique_ptr<std::vector<Line>> Choices;
			void ParseChoices() {
				if (Spec.Type != Kind::Dropdown) return;
				if (!Choices) Choices = std::make_unique<std::vector<Line>>();
				Choices->clear();
				for (size_t start = 0; start < Label.size();) {
					const size_t newline = Label.find('\n', start);
					size_t end = newline == Label.npos ? Label.size() : newline;
					if (end > start && Label[end - 1] == '\r') --end;
					Choices->push_back({ int(start), int(end) });
					if (newline == Label.npos) break;
					start = newline + 1;
				}
			}
			float Value(float value) const {
				if (!Choices) return Unit(value);
				return std::clamp(std::floor(value), 0.f, float(std::max(0, int(Choices->size()) - 1)));
			}
			std::string_view Choice(int index) const {
				if (index < 0 || size_t(index) >= Choices->size()) return {};
				const auto line = (*Choices)[index];
				return std::string_view(Label).substr(line.Start, line.End - line.Start);
			}
			std::unique_ptr<FieldLayout> Field;
			std::unique_ptr<TextHistory> History;
			bool Across() const { return Spec.Options & Horizontal; }
			float Axis(float x, float y) const { return Across() ? x : y; }
			float LineHeight() const { return Size * 1.3f; }
			Rect Bounds, Clip;
			Pose Transform;
			float Alpha = 1;
			uint32_t Parent = k_None, First = k_None, Last = k_None, Next = k_None, Depth = 0;
			uint32_t Fill = k_None, Thumb = k_None, LabelDraw = k_None;
			float NaturalWidth = 0, NaturalHeight = 0, Size = 0;
			float Target = 0, Current = 0, Start = 0, Elapsed = 0;
			float Offset = 0, Limit = 0;
			uint32_t Ink = 0, Accent = 0;
			bool Disabled = false, Animating = false, Reflow = false;
		};
	}

	struct Document::Data {
		struct Motion { Key Id; Pose From; Animation Track; float Time; };
		struct Finger { int64_t Id; Key Press, Scroll; float Start, Offset; bool Moved = false; float X = 0, Y = 0; };
		std::vector<Motion> Motions;
		std::vector<Finger> Fingers;
		Measure MeasureRich = nullptr;
		CaretStep Step = nullptr;
		int Caret = 0, Anchor = 0;
		float Blink = 0, TextScroll = 0, ColumnX = -1;
		bool Trailing = false, Reveal = true;
		std::vector<Node> Nodes;
		std::unordered_map<Key, uint32_t> Index;
		std::vector<uint32_t> Visible, Interactive, Animations, TabOrder;
		std::vector<Draw> Commands;
		std::vector<SemanticNode> Accessible;
		uint32_t Popup = k_None;
		int Highlight = 0, FirstChoice = 0, PressedChoice = -1;
		DragState Transfer;
		uint32_t Candidate = k_None;
		float OriginX = 0, OriginY = 0;
		bool KeyboardDrag = false;
		int64_t TransferFinger = 0;
		bool TouchDrag = false;
		std::string Preedit, Display;
		bool ScreenReader = true;
		int KeyboardAnchor = 0, KeyboardCaret = 0;
		int PreeditStart = 0, PreeditLength = 0;
		std::array<Event, 512> Events{};
		size_t Head = 0, Count = 0;
		Stats Counters;
		Theme Palette;
		Measure MeasureText = nullptr;
		uint64_t FontRevision = 0;
		Rect Surface;
		Insets Safe;
		uint32_t Hover = k_None, Press = k_None, Focus = k_None, Drag = k_None;
		float DragStart = 0, DragOffset = 0;
		bool CompleteBounds = false;
		bool Dragging = false, LayoutDirty = true, PaintDirty = true, MeasureDirty = true;
		float LastX = -1, LastY = -1;
		uint32_t Hit = k_None, WheelTarget = k_None;
		bool HitDirty = true;

		uint32_t Find(Key id) const {
			auto it = Index.find(id);
			return it == Index.end() ? k_None : it->second;
		}
		void Emit(uint32_t index, EventType type, float value = 0, Key related = 0) {
			const Key id = index == k_None ? 0 : Nodes[index].Spec.Id;
			if (Count && (type == EventType::Change || type == EventType::Scroll)) {
				auto& last = Events[(Head + Count - 1) % Events.size()];
				if (last.Id == id && last.Type == type) { last.Value = value; return; }
			}
			if (Count == Events.size()) {
				Head = (Head + 1) % Events.size();
				--Count;
				++Counters.DroppedEvents;
			}
			Events[(Head + Count++) % Events.size()] = { id, type, value, related };
		}
		bool Editing() const { return Focus != k_None && Nodes[Focus].Spec.Type == Kind::TextField; }
		float Width(std::string_view text, float size) const {
			if (MeasureText) return MeasureText(text, size);
			size_t count = 0;
			for (unsigned char ch : text) count += (ch & 0xc0) != 0x80;
			return size * .6f * float(count);
		}
		int StepCaret(std::string_view text, int pos, bool forward) const {
			const auto size = int(text.size());
			if ((forward && pos >= size) || (!forward && pos <= 0)) return pos;
			if (Step) {
				const int at = Step(text, pos, forward);
				if (at >= 0 && at <= size && (forward ? at > pos : at < pos)
					&& (at == size || (text[at] & 0xc0) != 0x80)) return at;
			}
			do { pos += forward ? 1 : -1; } while (pos > 0 && pos < size && (text[pos] & 0xc0) == 0x80);
			return pos;
		}
		int WordEdge(std::string_view text, int pos, bool forward) const {
			auto group = [&](int at) {
				const unsigned char c = text[at];
				if (c <= 32) return 0;
				if (c >= 128 || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')
					|| (c >= 'a' && c <= 'z') || c == '_') return 1;
				return 2;
			};
			if (forward) {
				if (pos == int(text.size())) return pos;
				const int kind = group(pos);
				while (pos < int(text.size()) && group(pos) == kind) pos = StepCaret(text, pos, true);
				while (pos < int(text.size()) && !group(pos)) pos = StepCaret(text, pos, true);
			} else {
				int kind = 0;
				while (pos > 0) {
					const int before = StepCaret(text, pos, false);
					const int next = group(before);
					if (kind && kind != next) break;
					kind = next;
					pos = before;
				}
			}
			return pos;
		}
		int Nearest(const Node& n, std::string_view text, float target) const {
			int at = 0;
			float left = 0;
			// Search valid caret boundaries without measuring every prefix of a long field.
			int end = int(text.size());
			float right = Width(text, n.Size);
			while (at < end && target > left && target < right) {
				int mid = StepCaret(text, at + (end - at) / 2 + 1, false);
				if (mid <= at) mid = StepCaret(text, at, true);
				if (mid <= at || mid >= end) break;
				const float width = Width(text.substr(0, mid), n.Size);
				if (target < width) { end = mid; right = width; }
				else { at = mid; left = width; }
			}
			if (target >= (left + right) * .5f) at = end;
			return at;
		}
		int FitLine(std::string_view text, int start, int end, float size, float limit) const {
			if (start == end) return end;
			// Bound the search to this visual line, even for an entire paragraph without spaces.
			int low = start, high = end;
			int probe = std::min(16, end - start);
			for (;;) {
				const int at = probe == end - start ? end : StepCaret(text, start + probe, true);
				if (Width(text.substr(start, at - start), size) > limit) { high = at; break; }
				if (at >= end) return end;
				low = at;
				probe += std::min(probe, end - start - probe);
			}
			while (high - low > 1) {
				int mid = StepCaret(text, low + (high - low) / 2 + 1, false);
				if (mid <= low) mid = StepCaret(text, low, true);
				if (mid <= low || mid >= high) break;
				if (Width(text.substr(start, mid - start), size) <= limit) low = mid;
				else high = mid;
			}
			if (low == start) return high;
			const auto space = text.substr(start, low - start).find_last_of(" \t");
			return space == text.npos ? low : StepCaret(text, start + int(space), true);
		}
		bool Composing(const Node& n) const { return !Preedit.empty() && Focus != k_None && &n == &Nodes[Focus]; }
		std::string_view DisplayText(const Node& n) const { return Composing(n) ? Display : n.Label; }
		void Wrap(Node& n, float width) {
			auto& field = *n.Field;
			const float limit = std::max(1.f, width - 14);
			if (field.Wrap == limit) return;
			field.Wrap = limit;
			field.Lines.clear();
			const auto text = DisplayText(n);
			int start = 0;
			for (;;) {
				const size_t newline = text.find('\n', start);
				const int end = int(newline == text.npos ? text.size() : newline);
				int stop = end;
				if (stop > start && text[stop - 1] == '\r') --stop;
				do {
					const int at = FitLine(text, start, stop, n.Size, limit);
					field.Lines.push_back({ start, at });
					start = at;
				} while (start < stop);
				if (newline == text.npos) break;
				start = end + 1;
			}
			if (Focus != k_None && &n == &Nodes[Focus]) Reveal = true;
		}
		bool NeedsRemeasure(uint32_t index) const {
			bool autoWidth = true, autoHeight = true;
			for (auto j = index; j != k_None && (autoWidth || autoHeight); j = Nodes[j].Parent) {
				const auto& node = Nodes[j];
				const auto& w = node.Spec;
				autoWidth &= w.Width <= 0;
				autoHeight &= w.Height <= 0;
				const auto* parent = node.Parent == k_None ? nullptr : &Nodes[node.Parent];
				const bool scroll = parent && parent->Spec.Type == Kind::Scroll;
				if ((parent && parent->Spec.Type == Kind::Wrap && (autoWidth || autoHeight))
					|| (autoWidth && (w.Width < 0 || (scroll && parent->Across())))
					|| (autoHeight && (w.Height < 0 || (scroll && !parent->Across())))) return true;
			}
			return false;
		}
		void FieldChanged(uint32_t index) {
			auto& n = Nodes[index];
			if (n.Field) n.Field->Wrap = -1;
			if (NeedsRemeasure(index)) MeasureDirty = LayoutDirty = true;
			else if (n.Field && !LayoutDirty && n.Clip.Width && n.Clip.Height) Wrap(n, n.Bounds.Width);
			PaintDirty = true;
		}
		void SetCaret(int at, bool extend, bool trailing = false, bool vertical = false) {
			Caret = at;
			if (!extend) Anchor = at;
			if (!vertical) ColumnX = -1;
			Trailing = trailing;
			Blink = 0;
			Reveal = PaintDirty = true;
		}
		void PlaceCaret(float x, float y, bool extend) {
			auto& n = Nodes[Focus];
			const std::string_view text = n.Label;
			float target = x - n.Bounds.X - 6;
			if (!n.Field) {
				SetCaret(Nearest(n, text, target + TextScroll), extend);
				return;
			}
			auto& f = *n.Field;
			const float row = (y - n.Bounds.Y - 4 + f.Scroll) / n.LineHeight();
			const Line line = f.Lines[int(std::clamp(row, 0.f, float(f.Lines.size() - 1)))];
			const int at = line.Start + Nearest(n, text.substr(line.Start, line.End - line.Start), target);
			SetCaret(at, extend, at == line.End);
		}
		void MoveLine(Node& n, EditAction action, bool extend) {
			const auto& f = *n.Field;
			const int row = f.Row(Caret, Trailing);
			const Line line = f.Lines[row];
			if (action == EditAction::Home) return SetCaret(line.Start, extend);
			if (action == EditAction::End) return SetCaret(line.End, extend, true);
			const int next = std::clamp(row + (action == EditAction::Up ? -1 : 1), 0, int(f.Lines.size()) - 1);
			if (next == row) return;
			const std::string_view text = n.Label;
			if (ColumnX < 0) ColumnX = Width(text.substr(line.Start, Caret - line.Start), n.Size);
			const Line dest = f.Lines[next];
			const int at = dest.Start + Nearest(n, text.substr(dest.Start, dest.End - dest.Start), ColumnX);
			SetCaret(at, extend, at == dest.End, true);
		}
		void ClearPreedit() {
			if (Preedit.empty()) return;
			Preedit.clear();
			Display.clear();
			Reveal = true;
			if (Editing()) FieldChanged(Focus);
		}
		void ClosePopup() {
			if (Popup == k_None) return;
			Emit(Popup, EventType::Closed, Nodes[Popup].Target);
			Popup = k_None;
			PressedChoice = -1;
			PaintDirty = HitDirty = true;
		}
		void Select(uint32_t index) {
			if (Focus == index) return;
			ClearPreedit();
			ClosePopup();
			if (Focus != k_None) Emit(Focus, EventType::Blur);
			Focus = index;
			Blink = TextScroll = 0;
			ColumnX = -1;
			Trailing = false;
			Reveal = true;
			Caret = Anchor = Editing() ? int(Nodes[index].Label.size()) : 0;
			if (Focus != k_None) Emit(Focus, EventType::Focus);
			PaintDirty = true;
		}
		void CollectControls(uint32_t index) {
			const auto& n = Nodes[index];
			if (n.Disabled || (n.Spec.Options & Hidden)) return;
			if (Control(n.Spec.Type) || (n.Spec.Options & (Draggable | DropTarget))) TabOrder.push_back(index);
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) CollectControls(c);
		}
		// Share line breaking between measurement and arrangement. Hidden items take no gap.
		float WrapRows(Node& parent, Rect area, bool arrange) {
			float x = 0, y = 0, line = 0;
			const float gap = parent.Spec.Gap;
			bool first = true;
			for (auto c = parent.First; c != k_None; c = Nodes[c].Next) {
				auto& child = Nodes[c];
				const auto& spec = child.Spec;
				if (spec.Options & Hidden) continue;
				const float width = spec.Width > 0 ? spec.Width : std::min(area.Width, child.NaturalWidth);
				if (!first && x + gap + width > area.Width) {
					y += line + gap;
					line = x = 0;
				} else if (!first) x += gap;
				first = false;
				if (!arrange && child.Reflow) MeasureHeight(child, width);
				const float height = spec.Height > 0 ? spec.Height : child.NaturalHeight;
				if (arrange) Arrange(c, { area.X + x, area.Y + y, width, height }, parent.Clip, width, height);
				line = std::max(line, height);
				x += width;
			}
			return y + line;
		}
		float GridRows(Node& parent, Rect area, bool arrange) {
			const auto& w = parent.Spec;
			const float width = std::max(0.f, area.Width - (w.Columns - 1) * w.Gap) / w.Columns;
			float y = 0;
			for (auto start = parent.First; start != k_None;) {
				auto end = start;
				uint32_t count = 0;
				float height = w.RowHeight;
				for (; end != k_None && count < w.Columns; end = Nodes[end].Next) {
					auto& child = Nodes[end];
					if (child.Spec.Options & Hidden) continue;
					++count;
					if (!arrange && child.Reflow) MeasureHeight(child, width);
					if (!w.RowHeight) height = std::max(height, child.Spec.Height > 0 ? child.Spec.Height : child.NaturalHeight);
				}
				if (!count) break;
				if (start != parent.First) y += w.Gap;
				if (arrange) {
					float x = area.X;
					for (auto c = start; c != end; c = Nodes[c].Next) {
						if (Nodes[c].Spec.Options & Hidden) continue;
						Arrange(c, { x, area.Y + y, width, height }, parent.Clip, width, height);
						x += width + w.Gap;
					}
				}
				y += height;
				start = end;
			}
			return y;
		}
		// Widths are known after the intrinsic pass. Only revisit branches with wrapping content.
		void MeasureHeight(Node& n, float width) {
			const auto& w = n.Spec;
			const float inner = std::max(0.f, width - 2 * w.Padding);
			if (w.Type == Kind::Grid) {
				n.NaturalHeight = GridRows(n, { 0, 0, inner, 0 }, false) + 2 * w.Padding;
				return;
			}
			if (w.Type == Kind::Wrap) {
				n.NaturalHeight = WrapRows(n, { 0, 0, inner, 0 }, false) + 2 * w.Padding;
				return;
			}
			const bool row = w.Type == Kind::Row, column = w.Type == Kind::Column || (w.Type == Kind::Scroll && !n.Across());
			float fixed = 0, weights = 0;
			if (row) {
				bool first = true;
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
					const auto& child = Nodes[c];
					if (child.Spec.Options & Hidden) continue;
					if (!first) fixed += w.Gap;
					first = false;
					if (!child.Spec.Width) weights += child.Spec.Weight;
					else fixed += child.Spec.Width > 0 ? child.Spec.Width : child.NaturalWidth;
				}
			}
			float height = 0;
			bool first = true;
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
				auto& child = Nodes[c];
				const auto& spec = child.Spec;
				if (spec.Options & Hidden) continue;
				if (child.Reflow) {
					float cw = spec.Width;
					if (cw < 0 || (!cw && n.Across())) cw = child.NaturalWidth;
					else if (!cw) cw = row ? std::max(0.f, inner - fixed) / weights * spec.Weight : inner;
					MeasureHeight(child, cw);
				}
				const float ch = spec.Height > 0 ? spec.Height : child.NaturalHeight;
				height = column ? height + ch + (first ? 0 : w.Gap) : std::max(height, ch);
				first = false;
			}
			if (n.Field && w.Height <= 0) {
				Wrap(n, width);
				height = std::max(height, 8 + n.LineHeight() * n.Field->Lines.size());
			} else if (!n.Label.empty()) height = std::max(height, n.LineHeight());
			if (Control(w.Type)) height = std::max(height, 36.f);
			n.NaturalHeight = height + 2 * w.Padding;
		}
		void MeasureNodes() {
			for (auto& n : Nodes) {
				const auto& w = n.Spec;
				const Node* parent = n.Parent == k_None ? nullptr : &Nodes[n.Parent];
				n.Ink = w.Foreground ? w.Foreground : parent ? parent->Ink : Palette.Foreground;
				n.Accent = w.Accent ? w.Accent : parent ? parent->Accent : Palette.Accent;
				n.Size = w.FontSize ? w.FontSize : parent ? parent->Size : Palette.FontSize;
				n.Disabled = (w.Options & Flags::Disabled) || (parent && parent->Disabled);
				n.Clip = {};
			}
			TabOrder.clear();
			for (uint32_t i = 0; i < Nodes.size(); ++i)
				if (Nodes[i].Parent == k_None) CollectControls(i);
			for (size_t i = Nodes.size(); i-- > 0;) {
				auto& n = Nodes[i];
				const auto& w = n.Spec;
				const bool row = w.Type == Kind::Row || n.Across() || w.Type == Kind::Wrap;
				const bool column = w.Type == Kind::Column || (w.Type == Kind::Scroll && !row);
				n.Reflow = w.Type == Kind::Wrap || w.Type == Kind::Grid || (n.Field && w.Height <= 0);
				float width = 0, height = 0;
				unsigned count = 0;
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
					const auto& child = Nodes[c];
					if (child.Spec.Options & Hidden) continue;
					n.Reflow |= child.Reflow;
					const float cw = child.Spec.Width > 0 ? child.Spec.Width : child.NaturalWidth;
					const float ch = child.Spec.Height > 0 ? child.Spec.Height : child.NaturalHeight;
					width = row ? width + cw : std::max(width, cw);
					height = column ? height + ch : std::max(height, ch);
					++count;
				}
				if (count > 1) {
					if (row) width += (count - 1) * w.Gap;
					if (column) height += (count - 1) * w.Gap;
				}
				if (w.Type == Kind::Grid) width = width * w.Columns + (w.Columns - 1) * w.Gap;
				if (n.Choices) {
					for (int j = 0; j < int(n.Choices->size()); ++j)
						width = std::max(width, Width(n.Choice(j), n.Size) + 36);
					height = std::max(height, n.LineHeight() + 8);
				} else if (n.Field) {
					n.Field->Wrap = -1;
					if (w.Width <= 0 && (w.Width < 0 || (n.Parent != k_None &&
						(Nodes[n.Parent].Across() || Nodes[n.Parent].Spec.Type == Kind::Wrap)))) {
						Wrap(n, 1e7f);
						for (const auto& line : n.Field->Lines)
							width = std::max(width, 14 + Width(DisplayText(n).substr(line.Start, line.End - line.Start), n.Size));
					}
				} else if (!n.Label.empty()) {
					const float advance = w.Type == Kind::RichText && MeasureRich ?
						MeasureRich(n.Label, n.Size) : Width(n.Label, n.Size);
					width = std::max(width, advance + (w.Type == Kind::Button ? 24.f : 0.f));
					height = std::max(height, n.Size * 1.3f);
				}
				if (Control(w.Type)) {
					width = std::max(width, w.Type == Kind::Slider ? 120.f : 40.f);
					height = std::max(height, 36.f);
				}
				n.NaturalWidth = width + 2 * w.Padding;
				n.NaturalHeight = height + 2 * w.Padding;
				if (n.Parent == k_None && n.Reflow) {
					const float available = Surface.Width - ((w.Options & SafeArea) ? Safe.Left + Safe.Right : 0);
					MeasureHeight(n, w.Width < 0 ? n.NaturalWidth : w.Width ? w.Width : available);
				}
			}
		}

		void Arrange(uint32_t index, Rect area, Rect clip, float allocatedWidth = -1, float allocatedHeight = -1) {
			auto& n = Nodes[index];
			const auto& w = n.Spec;
			if (w.Options & Hidden) return;
			if (w.Options & SafeArea)
				area = Intersect(area, { Safe.Left, Safe.Top, Surface.Width - Safe.Left - Safe.Right,
					Surface.Height - Safe.Top - Safe.Bottom });
			const float width = allocatedWidth >= 0 ? allocatedWidth : w.Width < 0 ? n.NaturalWidth : w.Width ? w.Width : area.Width;
			const float height = allocatedHeight >= 0 ? allocatedHeight : w.Height < 0 ? n.NaturalHeight : w.Height ? w.Height : area.Height;
			n.Bounds = { area.X + (area.Width - width) * w.AlignX + w.X,
				area.Y + (area.Height - height) * w.AlignY + w.Y, width, height };
			const auto& pose = n.Transform;
			n.Alpha = pose.Opacity * (n.Parent == k_None ? 1.f : Nodes[n.Parent].Alpha);
			n.Bounds.X += pose.X + width * (1 - pose.Scale) * .5f;
			n.Bounds.Y += pose.Y + height * (1 - pose.Scale) * .5f;
			n.Bounds.Width *= pose.Scale;
			n.Bounds.Height *= pose.Scale;
			n.Clip = Intersect(clip, n.Bounds);
			if (n.Clip.Width > 0 && n.Clip.Height > 0) {
				if (n.Field) Wrap(n, n.Bounds.Width);
				Visible.push_back(index);
				if (!n.Disabled && n.Alpha > 0 && (Control(w.Type) || w.Type == Kind::Scroll || (w.Options & (BlockPointer | Draggable | DropTarget))))
					Interactive.push_back(index);
			} else if (!CompleteBounds) return;
			Rect inner{ n.Bounds.X + w.Padding, n.Bounds.Y + w.Padding,
				std::max(0.f, n.Bounds.Width - 2 * w.Padding), std::max(0.f, n.Bounds.Height - 2 * w.Padding) };
			const bool row = w.Type == Kind::Row || n.Across(), scroll = w.Type == Kind::Scroll;
			if (w.Type == Kind::Wrap) { WrapRows(n, inner, true); return; }
			if (w.Type == Kind::Grid) { GridRows(n, inner, true); return; }
			const bool flow = row || scroll || w.Type == Kind::Column;
			if (!flow) {
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) Arrange(c, inner, n.Clip);
				return;
			}
			float fixed = 0, weights = 0;
			int count = 0;
			auto extent = [&](const Node& child) {
				float size = row ? child.Spec.Width : child.Spec.Height;
				return size < 0 || (scroll && !size) ? (row ? child.NaturalWidth : child.NaturalHeight) : size;
			};
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
				const auto& child = Nodes[c];
				if (child.Spec.Options & Hidden) continue;
				if (count++) fixed += w.Gap;
				if (!scroll && (row ? child.Spec.Width : child.Spec.Height) == 0) weights += child.Spec.Weight;
				else fixed += extent(child);
			}
			const float remaining = (row ? inner.Width : inner.Height) - fixed;
			const float share = weights ? std::max(0.f, remaining) / weights : 0;
			n.Limit = scroll ? std::max(0.f, -remaining) : 0;
			n.Offset = std::clamp(n.Offset, 0.f, n.Limit);
			float cursor = -n.Offset;
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
				const auto& child = Nodes[c];
				if (child.Spec.Options & Hidden) continue;
				const float length = !scroll && (row ? child.Spec.Width : child.Spec.Height) == 0
					? share * child.Spec.Weight : extent(child);
				Rect slot = inner;
				if (row) { slot.X += cursor; slot.Width = length; }
				else { slot.Y += cursor; slot.Height = length; }
				Arrange(c, slot, n.Clip, row ? length : -1, row ? -1 : length);
				cursor += length + w.Gap;
			}
		}
		void Resolve(bool includeClipped = false) {
			if (!LayoutDirty && (!includeClipped || CompleteBounds)) return;
			CompleteBounds = includeClipped;
			Visible.clear();
			Interactive.clear();
			if (MeasureDirty) MeasureNodes();
			else for (auto& n : Nodes) n.Clip = {};
			MeasureDirty = false;
			for (uint32_t i = 0; i < Nodes.size(); ++i)
				if (Nodes[i].Parent == k_None) Arrange(i, Surface, Surface);
			if (Focus != k_None && (!Nodes[Focus].Clip.Width || !Nodes[Focus].Clip.Height || !Nodes[Focus].Alpha))
				Select(k_None);
			if (Popup != k_None) HighlightChoice(Highlight);
			LayoutDirty = false;
			PaintDirty = HitDirty = true;
			++Counters.Layouts;
		}

		void Patch(Node& n) {
			if (LayoutDirty || PaintDirty || !n.Clip.Width || !n.Clip.Height || n.Fill == k_None) return;
			auto& fill = Commands[n.Fill];
			fill.Bounds.Width = n.Bounds.Width * n.Current;
			if (n.Thumb != k_None) {
				auto& thumb = Commands[n.Thumb];
				thumb.Bounds.X = n.Bounds.X + (n.Bounds.Width - thumb.Bounds.Width) * n.Current;
			}
			++Counters.Patches;
		}
		void Change(uint32_t index, float value, bool user) {
			auto& n = Nodes[index];
			if (user && (n.Spec.Options & ReadOnly)) return;
			value = n.Value(value);
			if (n.Target == value) return;
			n.Target = value;
			if (n.Choices) {
				n.Current = value;
				PaintDirty = true;
			} else if (n.Spec.Duration > 0 && !(user && n.Spec.Type == Kind::Slider)) {
				n.Start = n.Current;
				n.Elapsed = 0;
				if (!n.Animating) Animations.push_back(index);
				n.Animating = true;
			} else {
				if (n.Animating) {
					std::erase(Animations, index);
					n.Animating = false;
				}
				n.Current = n.Start = value;
				Patch(n);
			}
			if (user) Emit(index, EventType::Change, value);
		}
		void Apply(Node& node, Pose pose) {
			auto& old = node.Transform;
			if (old.X != pose.X || old.Y != pose.Y || old.Scale != pose.Scale) LayoutDirty = true;
			if (old.Opacity != pose.Opacity) LayoutDirty = true;
			old = pose;
		}
		void Advance(float dt) {
			if (Editing()) {
				const bool visible = Blink < .5f;
				Blink = std::fmod(Blink + dt, 1.f);
				if (visible != (Blink < .5f)) PaintDirty = true;
			}
			for (size_t i = 0; i < Motions.size();) {
				auto& motion = Motions[i];
				const auto& track = motion.Track;
				motion.Time += dt;
				if (motion.Time < track.Delay) { ++i; continue; }
				const auto index = Find(motion.Id);
				const float elapsed = motion.Time - track.Delay;
				const float cycles = track.Duration ? elapsed / track.Duration : 1;
				const bool done = !track.Duration || (track.Cycles && cycles >= track.Cycles);
				float t = done ? 1 : cycles - std::floor(cycles);
				if (track.Alternate && (done ? track.Cycles % 2 == 0 : std::fmod(cycles, 2.f) >= 1)) t = 1 - t;
				switch (track.Easing) {
				case Curve::Smooth: t = t * t * (3 - 2 * t); break;
				case Curve::EaseIn: t *= t; break;
				case Curve::EaseOut: t = t * (2 - t); break;
				case Curve::BackOut: t = 1 + (t - 1) * (t - 1) * (2.70158f * (t - 1) + 1.70158f); break;
				default: break;
				}
				const auto& a = motion.From;
				const auto& b = track.To;
				Apply(Nodes[index], { std::lerp(a.X,b.X,t), std::lerp(a.Y,b.Y,t),
					std::max(0.f, std::lerp(a.Scale,b.Scale,t)), Unit(std::lerp(a.Opacity,b.Opacity,t)) });
				if (done) {
					Emit(index, EventType::AnimationEnd);
					motion = Motions.back();
					Motions.pop_back();
				} else ++i;
			}
			for (size_t i = 0; i < Animations.size();) {
				auto& n = Nodes[Animations[i]];
				n.Elapsed += dt;
				const float t = n.Spec.Duration ? Unit(n.Elapsed / n.Spec.Duration) : 1;
				n.Current = std::lerp(n.Start, n.Target, t * t * (3 - 2 * t));
				Patch(n);
				if (t >= 1) {
					n.Animating = false;
					Animations[i] = Animations.back();
					Animations.pop_back();
				} else ++i;
			}
		}
		void ScrollTo(uint32_t index, float offset, bool user) {
			auto& n = Nodes[index];
			offset = std::clamp(offset, 0.f, n.Limit);
			if (offset == n.Offset) return;
			n.Offset = offset;
			LayoutDirty = true;
			if (user) Emit(index, EventType::Scroll, offset);
		}
		void Pick(float x, float y) {
			if (!HitDirty && x == LastX && y == LastY) return;
			LastX = x;
			LastY = y;
			HitDirty = false;
			Hit = WheelTarget = k_None;
			for (auto it = Interactive.rbegin(); it != Interactive.rend(); ++it) {
				if (!Nodes[*it].Clip.Contains(x, y)) continue;
				Hit = *it;
				for (auto i = Hit; i != k_None; i = Nodes[i].Parent)
					if (Nodes[i].Spec.Type == Kind::Scroll) { WheelTarget = i; break; }
				break;
			}
			if (Hover != Hit) { Hover = Hit; PaintDirty = true; }
		}
		bool BringIntoView(uint32_t index, bool user) {
			if (index == k_None) return false;
			Resolve();
			for (auto i = index; i != k_None; i = Nodes[i].Parent)
				if (Nodes[i].Spec.Options & Hidden) return false;
			const auto& target = Nodes[index];
			if (!target.Clip.Width || !target.Clip.Height) Resolve(true);
			if (target.Alpha <= 0) return false;
			Rect rect = target.Bounds;
			// Compute inside out, then apply only if the target is reachable.
			struct Adjustment { uint32_t Index; float Offset; };
			std::array<Adjustment, k_MaxDepth> changes;
			size_t count = 0;
			for (auto i = target.Parent; i != k_None; i = Nodes[i].Parent) {
				const auto& p = Nodes[i];
				if (p.Spec.Type == Kind::Scroll && p.Limit > 0) {
					const float start = p.Axis(rect.X - p.Bounds.X, rect.Y - p.Bounds.Y) - p.Spec.Padding;
					const float end = start + p.Axis(rect.Width, rect.Height)
						- (p.Axis(p.Bounds.Width, p.Bounds.Height) - 2 * p.Spec.Padding);
					const float delta = start < 0 ? start : std::min(start, std::max(0.f, end));
					const float offset = std::clamp(p.Offset + delta, 0.f, p.Limit);
					if (offset != p.Offset) {
						changes[count++] = { i, offset };
						(p.Across() ? rect.X : rect.Y) += p.Offset - offset;
					}
				}
				rect = Intersect(rect, p.Bounds);
				if (!rect.Width || !rect.Height) return false;
			}
			rect = Intersect(rect, Surface);
			if (!rect.Width || !rect.Height) return false;
			for (size_t j = 0; j < count; ++j) ScrollTo(changes[j].Index, changes[j].Offset, user);
			Resolve();
			return target.Clip.Width > 0 && target.Clip.Height > 0;
		}
		void MoveFocus(bool backwards) {
			const auto count = TabOrder.size();
			size_t pos = std::find(TabOrder.begin(), TabOrder.end(), Focus) - TabOrder.begin();
			if (pos == count && backwards) pos = 0;
			for (size_t step = 0; step < count; ++step) {
				pos = backwards ? (pos ? pos - 1 : count - 1) : (pos + 1 >= count ? 0 : pos + 1);
				const auto i = TabOrder[pos];
				if (BringIntoView(i, true)) { Select(i); return; }
			}
		}
		struct Menu { Rect Box; float Step; int Rows; };
		Menu PopupArea() const {
			const auto& n = Nodes[Popup];
			const Rect b = n.Clip;
			const float bottom = b.Y + b.Height;
			const float above = b.Y, below = Surface.Height - bottom;
			const float step = std::min(Surface.Height, std::max(28.f, n.LineHeight() + 8));
			const int want = std::min(8, int(n.Choices->size()));
			const bool up = below < want * step && above > below;
			const float space = up ? above : below;
			const int rows = std::clamp(int(space / step), 1, want);
			const float height = rows * step;
			const float y = std::clamp(up ? b.Y - height : bottom, 0.f, Surface.Height - height);
			return { { b.X, y, b.Width, height }, step, rows };
		}
		void HighlightChoice(int index) {
			const int count = int(Nodes[Popup].Choices->size());
			const int rows = PopupArea().Rows;
			Highlight = std::clamp(index, 0, count - 1);
			FirstChoice = std::clamp(FirstChoice, std::max(0, Highlight - rows + 1), std::min(Highlight, count - rows));
			PaintDirty = true;
		}
		bool OpenPopup(uint32_t i) {
			auto& n = Nodes[i];
			if (n.Disabled || (n.Spec.Options & ReadOnly) || !n.Choices || n.Choices->empty() || !n.Clip.Height || !n.Clip.Width) return false;
			if (Popup == i) return true;
			Select(i);
			Press = Drag = Candidate = k_None;
			Fingers.clear();
			Popup = i;
			FirstChoice = 0;
			HighlightChoice(int(n.Target));
			Emit(i, EventType::Opened, n.Target);
			return true;
		}
		void AcceptChoice(int index) {
			Change(Popup, float(index), true);
			ClosePopup();
		}
		void RoutePopup(const Input& input) {
			const auto menu = PopupArea();
			const bool inside = menu.Box.Contains(input.X, input.Y);
			const int row = inside ? FirstChoice + std::min(menu.Rows - 1, int((input.Y - menu.Box.Y) / menu.Step)) : -1;
			if (input.Cancel || (input.Down && !inside)) { ClosePopup(); return; }
			if (input.Down) PressedChoice = row;
			if (input.Up && PressedChoice >= 0) {
				if (PressedChoice == row) AcceptChoice(row);
				PressedChoice = -1;
				return;
			}
			if (input.Activate) { AcceptChoice(Highlight); return; }
			if (input.Wheel) {
				const int count = int(Nodes[Popup].Choices->size());
				FirstChoice = std::clamp(FirstChoice + (input.Wheel > 0 ? -1 : 1), 0, count - menu.Rows);
				HighlightChoice(std::clamp(Highlight, FirstChoice, FirstChoice + menu.Rows - 1));
			} else if (input.Previous || input.Left) HighlightChoice(Highlight - 1);
			else if (input.Next || input.Right) HighlightChoice(Highlight + 1);
			else if (inside && (input.Down || input.X != LastX || input.Y != LastY)) HighlightChoice(row);
			LastX = input.X;
			LastY = input.Y;
		}
		bool Accepts(uint32_t i) const {
			if (i == k_None || !Transfer.Source) return false;
			const auto& n = Nodes[i];
			if (!(n.Spec.Options & DropTarget) || (n.Spec.Options & ReadOnly) || n.Disabled ||
				n.Spec.DragGroup != Nodes[Find(Transfer.Source)].Spec.DragGroup) return false;
			for (auto j = i; j != k_None; j = Nodes[j].Parent)
				if (Nodes[j].Spec.Id == Transfer.Source) return false;
			return true;
		}
		void BeginDrag(uint32_t i, float x, float y, bool keyboard) {
			Transfer = { Nodes[i].Spec.Id, 0, x, y };
			KeyboardDrag = keyboard;
			Press = Drag = Candidate = k_None;
			Emit(i, EventType::DragStart);
			PaintDirty = true;
		}
		void SetTarget(uint32_t i) {
			const Key target = i == k_None ? 0 : Nodes[i].Spec.Id;
			if (Transfer.Target == target) return;
			if (Transfer.Target) Emit(Find(Transfer.Target), EventType::DragLeave, 0, Transfer.Source);
			Transfer.Target = target;
			if (target) Emit(i, EventType::DragEnter, 0, Transfer.Source);
			PaintDirty = true;
		}
		void MoveDrag(float x, float y) {
			Transfer.X = x;
			Transfer.Y = y;
			PaintDirty = true;
			for (auto it = Interactive.rbegin(); it != Interactive.rend(); ++it) {
				const auto& n = Nodes[*it];
				if (!n.Clip.Contains(x, y) || n.Spec.Id == Transfer.Source) continue;
				if (Accepts(*it)) return SetTarget(*it);
				if (n.Spec.Options & BlockPointer) break;
			}
			SetTarget(k_None);
		}
		void EndDrag(bool drop) {
			const auto source = Find(Transfer.Source);
			if (drop && Transfer.Target) {
				Emit(Find(Transfer.Target), EventType::Drop, 0, Transfer.Source);
				Emit(source, EventType::DragEnd, 0, Transfer.Target);
			} else {
				SetTarget(k_None);
				Emit(source, EventType::DragCancel);
			}
			Transfer = {};
			TouchDrag = false;
			KeyboardDrag = false;
			PaintDirty = HitDirty = true;
		}
		void Activate(uint32_t index) {
			auto& n = Nodes[index];
			if (n.Choices) {
				if (Popup == index) AcceptChoice(Highlight);
				else OpenPopup(index);
				return;
			}
			if (n.Spec.Type == Kind::Toggle) Change(index, n.Target < .5f ? 1.f : 0.f, true);
			if (n.Spec.Type == Kind::Button) Emit(index, EventType::Click);
			if (n.Spec.Type == Kind::TextField) Emit(index, EventType::Submitted);
		}
		Capture Route(const Input& input) {
			Resolve();
			if (!input.Enabled) {
				ClosePopup();
				ClearPreedit();
				if (Transfer.Source) EndDrag(false);
				Candidate = k_None;
				if (Hover != k_None || Press != k_None) PaintDirty = true;
				Hover = Press = Drag = k_None;
				HitDirty = true;
				return {};
			}
			if (Popup != k_None) {
				RoutePopup(input);
				return { true, true };
			}
			if (!Preedit.empty()) {
				if (input.Down || input.Cancel) ClearPreedit();
				if (!input.Down) return { false, true };
			}
			if (Transfer.Source && (input.Cancel || (KeyboardDrag && input.Down))) {
				EndDrag(false);
				return { true, true };
			}
			Pick(input.X, input.Y);
			if (input.Down) {
				Candidate = Hit;
				while (Candidate != k_None && !(Nodes[Candidate].Spec.Options & Draggable)) Candidate = Nodes[Candidate].Parent;
				if (Candidate != k_None && (Nodes[Candidate].Spec.Options & ReadOnly)) Candidate = k_None;
				OriginX = input.X;
				OriginY = input.Y;
			}
			if (Candidate != k_None && !input.Down) {
				if ((input.Held || input.Up) && std::hypot(input.X - OriginX, input.Y - OriginY) > 5)
					BeginDrag(Candidate, input.X, input.Y, false);
				if (input.Up || !input.Held) Candidate = k_None;
			}
			if (TouchDrag) { Candidate = k_None; return { true, true }; }
			if (Transfer.Source && !KeyboardDrag) {
				MoveDrag(input.X, input.Y);
				if (input.Up || !input.Held) EndDrag(input.Up);
				return { true, true };
			}
			const bool captured = Hit != k_None || Press != k_None || Drag != k_None;
			bool consumed = false;
			if (Hit != k_None && Nodes[Hit].Field && input.Wheel != 0) {
				auto& n = Nodes[Hit];
				auto& f = *n.Field;
				const float limit = std::max(0.f, f.Lines.size() * n.LineHeight() + 8 - n.Bounds.Height);
				const float offset = std::clamp(f.Scroll - input.Wheel * 3 * n.LineHeight(), 0.f, limit);
				if (offset != f.Scroll) { f.Scroll = offset; consumed = PaintDirty = true; }
			}
			if (!consumed && input.Wheel != 0) {
				for (auto i = WheelTarget; i != k_None; i = Nodes[i].Parent) {
					if (Nodes[i].Spec.Type != Kind::Scroll) continue;
					const float old = Nodes[i].Offset;
					ScrollTo(i, old - input.Wheel * 40, true);
					if (Nodes[i].Offset == old) continue;
					Resolve();
					Pick(input.X, input.Y);
					break;
				}
			}
			if (input.Down) {
				Press = Hit;
				Drag = Hit != k_None && Nodes[Hit].Spec.Type == Kind::TextField ? k_None : WheelTarget;
				Dragging = false;
				if (Drag != k_None) {
					DragStart = Nodes[Drag].Axis(input.X, input.Y);
					DragOffset = Nodes[Drag].Offset;
				}
				Select(Hit != k_None && (Control(Nodes[Hit].Spec.Type) || (Nodes[Hit].Spec.Options & (Draggable | DropTarget))) ? Hit : k_None);
				PaintDirty = true;
			}
			if (Editing() && Press == Focus && (input.Down || input.Held))
				PlaceCaret(input.X, input.Y, !input.Down || input.Extend);
			const float distance = Drag == k_None ? 0 : DragStart - Nodes[Drag].Axis(input.X, input.Y);
			if (Drag != k_None && (Press == k_None || Nodes[Press].Spec.Type != Kind::Slider)
				&& (Dragging || std::abs(distance) > 5)) {
				Dragging = true;
				if (Press != k_None) PaintDirty = true;
				Press = k_None;
				ScrollTo(Drag, DragOffset + distance, true);
			}
			if (Press != k_None && Nodes[Press].Spec.Type == Kind::Slider && (input.Down || input.Held || input.Up)) {
				const Rect b = Nodes[Press].Bounds;
				if (b.Width > 0) Change(Press, (input.X - b.X) / b.Width, true);
			}
			if ((input.Up || (!input.Held && !input.Down)) && (Press != k_None || Drag != k_None)) {
				if (input.Up && Press != k_None && Hit == Press && Nodes[Press].Spec.Type != Kind::TextField) Activate(Press);
				Press = Drag = k_None;
				PaintDirty = true;
			}
			const bool hadFocus = Focus != k_None;
			if (input.Cancel && hadFocus) { Emit(Focus, EventType::Cancel); Select(k_None); }
			else if (input.Next || input.Previous) MoveFocus(input.Previous);
			else if (input.Left || input.Right) {
				if (Editing()) {
					const auto& text = Nodes[Focus].Label;
					Caret = !input.Extend && Caret != Anchor ? (input.Right ? std::max(Caret, Anchor) : std::min(Caret, Anchor))
						: StepCaret(text, Caret, input.Right);
					SetCaret(Caret, input.Extend, input.Left);
				} else if (hadFocus && Nodes[Focus].Spec.Type == Kind::Slider)
					Change(Focus, Nodes[Focus].Target + (input.Right ? .05f : -.05f), true);
				else MoveFocus(input.Left);
			} else if (input.Activate && hadFocus) {
				if (KeyboardDrag && Accepts(Focus)) { SetTarget(Focus); EndDrag(true); }
				else if (!KeyboardDrag && (Nodes[Focus].Spec.Options & Draggable) && !(Nodes[Focus].Spec.Options & ReadOnly)) {
					const auto& b = Nodes[Focus].Bounds;
					BeginDrag(Focus, b.X + b.Width / 2, b.Y + b.Height / 2, true);
				} else if (!KeyboardDrag) Activate(Focus);
			}
			if (KeyboardDrag) SetTarget(Accepts(Focus) ? Focus : k_None);
			return { captured, hadFocus || Focus != k_None };
		}

		static Role SemanticRole(Kind kind) {
			switch (kind) {
				case Kind::Button: return Role::Button;
				case Kind::Toggle: return Role::Toggle;
				case Kind::Slider: return Role::Slider;
				case Kind::Progress: return Role::Progress;
				case Kind::TextField: return Role::TextField;
				case Kind::Scroll: return Role::Scroll;
				case Kind::Grid: return Role::Grid;
				case Kind::Dropdown: return Role::Dropdown;
				case Kind::Image: return Role::Image;
				case Kind::Text: case Kind::RichText: return Role::Label;
				default: return Role::Group;
			}
		}
		uint32_t ActionsFor(uint32_t i) const {
			const auto& n = Nodes[i];
			const auto& w = n.Spec;
			if (n.Disabled || !n.Alpha) return 0;
			uint32_t actions = uint32_t(Action::Reveal);
			if (Control(w.Type) || (w.Options & (Draggable | DropTarget))) actions |= uint32_t(Action::Focus);
			if (i == Popup || Transfer.Source == w.Id || i == Focus) actions |= uint32_t(Action::Cancel);
			if (w.Options & ReadOnly) return actions;
			if (w.Type == Kind::Button || w.Type == Kind::Toggle || w.Type == Kind::TextField || (n.Choices && !n.Choices->empty()))
				actions |= uint32_t(Action::Activate);
			if (w.Type == Kind::Slider || w.Type == Kind::Scroll || (n.Choices && !n.Choices->empty()))
				actions |= uint32_t(Action::Increment) | uint32_t(Action::Decrement);
			if ((w.Options & Draggable) && !Transfer.Source) actions |= uint32_t(Action::PickUp);
			if (Accepts(i)) actions |= uint32_t(Action::Drop);
			return actions;
		}
		void CollectSemantics(uint32_t i, Key parent) {
			const auto& n = Nodes[i];
			const auto& w = n.Spec;
			if ((w.Options & (Hidden | ExcludeSemantics)) || !n.Alpha) return;
			if (w.Type != Kind::Spacer || !n.Name.empty() || (w.Options & (Draggable | DropTarget))) {
				uint32_t state = 0;
				if (n.Disabled) state |= IsDisabled;
				if (i == Focus) state |= IsFocused;
				if (w.Options & ReadOnly) state |= IsReadOnly;
				if (w.Options & Multiline) state |= SemanticState::IsMultiline;
				if (w.Options & Draggable) state |= IsDraggable;
				if (w.Options & DropTarget) state |= IsDropTarget;
				if (w.Type == Kind::Toggle && n.Target >= .5f) state |= IsChecked;
				if (i == Popup) state |= IsExpanded;
				if (!n.Clip.Width || !n.Clip.Height) state |= IsOffscreen;
				std::string_view name = n.Name, text;
				if (n.Choices) text = n.Choice(i == Popup ? Highlight : int(n.Target));
				else if (w.Type == Kind::TextField) text = n.Label;
				else if (name.empty()) name = n.Label;
				Accessible.push_back({ w.Id, parent, n.Clip, SemanticRole(w.Type), state, ActionsFor(i),
					w.Type == Kind::Scroll ? n.Offset : n.Target, name, text });
				parent = w.Id;
			}
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) CollectSemantics(c, parent);
		}
		void RenderField(Node& n, bool focused, auto& quad, uint32_t ink) {
			auto& f = *n.Field;
			const Rect b = n.Bounds;
			const float step = n.LineHeight(), view = std::max(1.f, b.Height - 8);
			const bool composing = Composing(n);
			const int start = std::min(Caret, Anchor);
			const int anchor = composing ? start + PreeditStart : Anchor;
			const int caret = composing ? anchor + PreeditLength : Caret;
			const int current = focused ? f.Row(caret, !composing && Trailing) : -1;
			if (focused && Reveal) {
				const float top = current * step;
				f.Scroll = std::clamp(f.Scroll, std::max(0.f, top - std::max(0.f, view - step)), top);
				Reveal = false;
			}
			f.Scroll = std::clamp(f.Scroll, 0.f, std::max(0.f, step * f.Lines.size() - view));
			const int lo = std::min(caret, anchor), hi = std::max(caret, anchor);
			const auto text = DisplayText(n);
			for (int row = int(f.Scroll / step); row < int(f.Lines.size()); ++row) {
				const float y = b.Y + 4 + row * step - f.Scroll;
				if (y >= b.Y + b.Height) break;
				const Line line = f.Lines[row];
				const auto label = text.substr(line.Start, line.End - line.Start);
				auto x = [&](int pos) {
					return b.X + 6 + Width(label.substr(0, std::clamp(pos, line.Start, line.End) - line.Start), n.Size);
				};
				if (focused && lo < hi && hi > line.Start && lo <= line.End) {
					const float left = x(lo);
					const float right = hi > line.End ? b.X + b.Width - 5 : x(hi);
					if (right > left) quad({ left, y, right - left, step }, (n.Accent & ~255u) | 100);
				}
				if (!label.empty()) Commands.push_back({ { b.X + 6, y, b.Width, step }, n.Clip,
					ink, 0, label, n.Size, 0, false, true });
				if (composing) {
					const float left = x(start), right = x(start + int(Preedit.size()));
					if (right > left) quad({ left, y + step - 2, right - left, 2 }, n.Accent);
				}
				if (row == current && Blink < .5f) quad({ x(caret), y, 1.5f, step }, n.Ink);
			}
		}

		void Render() {
			Resolve();
			if (!PaintDirty) return;
			Commands.clear();
			for (auto i : Visible) {
				auto& n = Nodes[i];
				const auto& w = n.Spec;
				const Rect b = n.Bounds;
				n.Fill = n.Thumb = n.LabelDraw = k_None;
				auto color = [&](uint32_t rgba) {
					return (rgba & ~255u) | uint32_t((rgba & 255) * n.Alpha * (n.Disabled ? .5f : 1.f));
				};
				auto quad = [&](Rect rect, uint32_t rgba, uint64_t texture = 0) {
					const auto index = uint32_t(Commands.size());
					Commands.push_back({ rect, n.Clip, color(rgba), texture });
					Commands.back().Material = w.Material;
					return index;
				};
				const bool control = Control(w.Type) || (w.Options & (Draggable | DropTarget));
				uint32_t bg = w.Background;
				if (!bg && (Control(w.Type) || w.Type == Kind::Progress)) bg = Palette.Surface;
				if (control && i == Hover) bg = Palette.Hover;
				if (control && (i == Press || std::any_of(Fingers.begin(), Fingers.end(),
					[&](const Finger& f) { return f.Press == w.Id; }))) bg = Palette.Pressed;
				if (w.Type == Kind::Image) quad(b, bg ? bg : 0xffffffff, w.Texture);
				else if (bg || w.Material) quad(b, bg ? bg : 0xffffffff);
				if (w.Type == Kind::Progress || w.Type == Kind::Slider || w.Type == Kind::Toggle) {
					n.Fill = quad({ b.X, b.Y, b.Width * n.Current, b.Height }, n.Accent);
					if (w.Type != Kind::Progress) {
						const float thumb = std::min(b.Width, w.Type == Kind::Slider ? 8.f : b.Height);
						n.Thumb = quad({ b.X + (b.Width - thumb) * n.Current, b.Y, thumb, b.Height }, n.Ink);
					}
				}
				if (n.Choices) {
					const auto label = n.Choice(int(n.Target));
					const Rect box{ b.X + 8, b.Y, std::max(0.f, b.Width - 32), b.Height };
					if (!label.empty()) Commands.push_back({ box, Intersect(box, n.Clip), color(n.Ink), 0, label, n.Size, 0, false, true });
					for (int j = 0; j < 4; ++j)
						quad({ b.X + b.Width - 18 + j, b.Y + b.Height / 2 + (Popup == i ? 3 - j * 2 : j * 2 - 3), 9.f - j * 2, 2 }, n.Ink);
				} else if (n.Field) {
					RenderField(n, i == Focus, quad, color(n.Ink));
				} else if (w.Type == Kind::TextField) {
					const auto text = DisplayText(n);
					const bool focused = i == Focus;
					const bool composing = Composing(n);
					const int start = std::min(Caret, Anchor);
					const int aPos = composing ? start + PreeditStart : Anchor;
					const int cPos = composing ? aPos + PreeditLength : Caret;
					const float caret = focused ? Width(text.substr(0, cPos), n.Size) : 0;
					if (focused) TextScroll = std::clamp(TextScroll, std::max(0.f, caret - std::max(0.f, b.Width - 14)), caret);
					const float x = b.X + 6 - (focused ? TextScroll : 0);
					const float y = b.Y + (b.Height - n.Size) * .5f;
					if (focused && cPos != aPos) {
						const float a = Width(text.substr(0, aPos), n.Size);
						quad({ x + std::min(a, caret), y, std::abs(a - caret), n.Size }, (n.Accent & ~255u) | 100);
					}
					if (!text.empty()) Commands.push_back({ { x, b.Y, b.Width, b.Height }, n.Clip, color(n.Ink),
						0, text, n.Size, 0, false, true });
					if (composing) {
						const float left = Width(text.substr(0, start), n.Size);
						const float right = Width(text.substr(0, start + Preedit.size()), n.Size);
						quad({ x + left, y + n.Size, right - left, 2 }, n.Accent);
					}
					if (focused && Blink < .5f) quad({ x + caret, y, 1.5f, n.Size }, n.Ink);
				} else if (!n.Label.empty()) {
					n.LabelDraw = uint32_t(Commands.size());
					Commands.push_back({ b, n.Clip, color(n.Ink), 0, n.Label, n.Size, 0, w.Type == Kind::RichText });
				}
				if (i == Focus && control) {
					quad({ b.X, b.Y, b.Width, 2 }, Palette.Focus);
					quad({ b.X, b.Y + b.Height - 2, b.Width, 2 }, Palette.Focus);
					quad({ b.X, b.Y, 2, b.Height }, Palette.Focus);
					quad({ b.X + b.Width - 2, b.Y, 2, b.Height }, Palette.Focus);
				}
			}
			if (Popup != k_None) {
				const auto& n = Nodes[Popup];
				const auto menu = PopupArea();
				for (int j = 0; j < menu.Rows; ++j) {
					const int option = FirstChoice + j;
					Rect b{ menu.Box.X, menu.Box.Y + j * menu.Step, menu.Box.Width, menu.Step };
					Commands.push_back({ b, menu.Box, option == Highlight ? Palette.Hover : Palette.Surface });
					if (option == int(n.Target)) Commands.push_back({ { b.X, b.Y, 3, b.Height }, menu.Box, n.Accent });
					const auto label = n.Choice(option);
					if (!label.empty()) Commands.push_back({ b, menu.Box, n.Ink, 0, label, n.Size });
				}
			}
			if (Transfer.Source) {
				if (Transfer.Target) {
					const auto& target = Nodes[Find(Transfer.Target)];
					Commands.push_back({ target.Bounds, target.Clip, (target.Accent & ~255u) | 100 });
				}
				if (!KeyboardDrag) {
					const auto& source = Nodes[Find(Transfer.Source)];
					const auto& b = source.Bounds;
					const float left = std::clamp(Transfer.X - b.Width / 2, 0.f, std::max(0.f, Surface.Width - b.Width));
					const float top = Transfer.Y > b.Height + 20 ? Transfer.Y - b.Height - 20 : Transfer.Y + 20;
					Rect ghost{ left, std::clamp(top, 0.f, std::max(0.f, Surface.Height - b.Height)), b.Width, b.Height };
					if (Transfer.Target) {
						const Rect target = Nodes[Find(Transfer.Target)].Clip;
						if (target.X + target.Width + 8 + b.Width <= Surface.Width || target.X >= b.Width + 8) {
							ghost.X = target.X + target.Width + 8 + b.Width <= Surface.Width
								? target.X + target.Width + 8 : target.X - b.Width - 8;
							ghost.Y = std::clamp(Transfer.Y - b.Height / 2, 0.f, std::max(0.f, Surface.Height - b.Height));
						}
					}
					Commands.push_back({ ghost, Surface, source.Spec.Texture ? 0xffffffde : Palette.Pressed, source.Spec.Texture });
					Commands.push_back({ { ghost.X, ghost.Y, 3, ghost.Height }, Surface, source.Accent });
					if (!source.Label.empty() && !source.Choices)
						Commands.push_back({ ghost, Intersect(ghost, Surface), source.Ink, 0, source.Label, source.Size });
				}
			}
			PaintDirty = false;
			++Counters.Paints;
		}
	};

	bool GetListRange(float viewportHeight, float offset, uint32_t count,
		float rowHeight, uint32_t overscan, ListRange& out) {
		const double total = double(count) * rowHeight;
		if (!(viewportHeight > 0 && viewportHeight <= 1e7f && rowHeight >= 1 && rowHeight <= 1e7f)
			|| total > 1e7 || !std::isfinite(offset)) return false;
		const double start = std::clamp(double(offset), 0.0, std::max(0.0, total - viewportHeight));
		out.First = uint32_t(std::max(0.0, std::floor(start / rowHeight) - overscan));
		out.End = uint32_t(std::min(double(count), std::ceil((start + viewportHeight) / rowHeight) + overscan));
		out.ContentHeight = float(total);
		return true;
	}

	Document::Document() : m_Data(std::make_unique<Data>()) {}
	Document::~Document() = default;

	bool Document::Submit(std::span<const Widget> widgets, std::string_view utf8) {
		auto& d = *m_Data;
		if (widgets.size() > k_MaxWidgets || utf8.size() > INT32_MAX) return false;
		// Value-only submissions keep the node storage and the compiled draw list.
		bool same = widgets.size() == d.Nodes.size();
		for (size_t i = 0; same && i < widgets.size(); ++i) {
			const auto& w = widgets[i];
			auto old = d.Nodes[i].Spec;
			old.Value = w.Value;
			old.TextOffset = w.TextOffset;
			old.TextLength = w.TextLength;
			old.NameOffset = w.NameOffset;
			same = old == w && Valid(w, utf8.size()) && d.Nodes[i].Name == utf8.substr(w.NameOffset, w.NameLength);
		}
		if (same) {
			for (uint32_t i = 0; i < widgets.size(); ++i) {
				const auto& w = widgets[i];
				auto& n = d.Nodes[i];
				const auto label = utf8.substr(w.TextOffset, w.TextLength);
				if (label != n.Label) SetText(w.Id, label);
				d.Change(i, w.Value, false);
				n.Spec = w;
			}
			return true;
		}
		std::vector<Node> nodes;
		std::unordered_map<Key, uint32_t> index;
		nodes.reserve(widgets.size());
		index.reserve(widgets.size());
		for (const Widget& w : widgets) {
			const auto i = uint32_t(nodes.size());
			if (!Valid(w, utf8.size()) || !index.emplace(w.Id, i).second) return false;
			auto& n = nodes.emplace_back();
			n.Spec = w;
			n.Label = utf8.substr(w.TextOffset, w.TextLength);
			n.Name = utf8.substr(w.NameOffset, w.NameLength);
			n.ParseChoices();
			if (w.Options & Multiline) n.Field = std::make_unique<FieldLayout>();
			n.Target = n.Current = n.Value(w.Value);
			if (w.Parent) {
				auto parent = index.find(w.Parent);
				if (parent == index.end() || parent->second == i) return false;
				n.Parent = parent->second;
				auto& p = nodes[n.Parent];
				n.Depth = p.Depth + 1;
				if (n.Depth > k_MaxDepth) return false;
				if (p.Last == k_None) p.First = i;
				else nodes[p.Last].Next = i;
				p.Last = i;
			}
			auto previous = d.Find(w.Id);
			if (previous == k_None || d.Nodes[previous].Spec.Type != w.Type) continue;
			const auto& old = d.Nodes[previous];
			n.Offset = old.Offset;
			if (n.Field && old.Field) n.Field->Scroll = old.Field->Scroll;
			n.Transform = old.Transform;
			if (!n.Choices && w.Duration && old.Current != n.Target) {
				n.Current = n.Start = old.Current;
				n.Animating = true;
				if (old.Animating && old.Target == n.Target && old.Spec.Duration == w.Duration) {
					n.Start = old.Start;
					n.Elapsed = old.Elapsed;
				}
			}
		}
		auto remap = [&](uint32_t old) {
			if (old == k_None) return k_None;
			const auto& w = d.Nodes[old].Spec;
			auto it = index.find(w.Id);
			if (it == index.end() || nodes[it->second].Spec.Type != w.Type) return k_None;
			for (auto i = it->second; i != k_None; i = nodes[i].Parent)
				if (nodes[i].Spec.Options & (Hidden | Disabled)) return k_None;
			return it->second;
		};
		std::erase_if(d.Motions, [&](const auto& motion) {
			auto next = index.find(motion.Id);
			return next == index.end() || nodes[next->second].Spec.Type != d.Nodes[d.Find(motion.Id)].Spec.Type;
		});
		std::erase_if(d.Fingers, [&](const auto& f) {
			return (f.Press && remap(d.Find(f.Press)) == k_None) || (f.Scroll && remap(d.Find(f.Scroll)) == k_None);
		});
		auto focus = remap(d.Focus);
		if (focus == k_None || nodes[focus].Label != d.Nodes[d.Focus].Label ||
			((nodes[focus].Spec.Options ^ d.Nodes[d.Focus].Spec.Options) & (ReadOnly | Multiline))) d.ClearPreedit();
		d.ClosePopup();
		d.Candidate = k_None;
		if (d.Transfer.Source) CancelDrag();
		for (auto& n : nodes) {
			if (n.Spec.Type != Kind::TextField) continue;
			const auto previous = d.Find(n.Spec.Id);
			if (previous == k_None) continue;
			auto& old = d.Nodes[previous];
			if (old.History && old.Label == n.Label && !((old.Spec.Options ^ n.Spec.Options) & Multiline))
				n.History = std::move(old.History);
		}
		if (focus != k_None && d.Nodes[d.Focus].Label != nodes[focus].Label) d.Caret = d.Anchor = int(nodes[focus].Label.size());
		d.Focus = focus;
		d.Press = remap(d.Press);
		d.Drag = remap(d.Drag);
		d.Hover = remap(d.Hover);
		d.Animations.clear();
		for (uint32_t i = 0; i < nodes.size(); ++i)
			if (nodes[i].Animating) d.Animations.push_back(i);
		d.Nodes.swap(nodes);
		d.Index.swap(index);
		d.Commands.clear();
		d.MeasureDirty = d.LayoutDirty = true;
		return true;
	}

	Theme Document::Snapshot(WidgetTree& output) const {
		output.Clear();
		for (const auto& n : m_Data->Nodes) {
			auto spec = n.Spec;
			spec.Value = n.Target;
			output.Add(spec, n.Label, n.Name);
		}
		return m_Data->Palette;
	}

	bool Document::SetTheme(const Theme& theme) {
		if (!(theme.FontSize > 0 && theme.FontSize <= 4096)) return false;
		if (m_Data->Palette != theme) {
			m_Data->Palette = theme;
			m_Data->MeasureDirty = m_Data->LayoutDirty = true;
		}
		return true;
	}
	bool Document::SetValue(Key id, float value) {
		auto i = m_Data->Find(id);
		if (i == k_None || !std::isfinite(value)) return false;
		m_Data->Change(i, value, false);
		return true;
	}
	bool Document::SetText(Key id, std::string_view text) {
		if (text.size() > INT32_MAX) return false;
		auto& d = *m_Data;
		auto i = d.Find(id);
		if (i == k_None) return false;
		auto& n = d.Nodes[i];
		if (n.Label == text) return true;
		if (i == d.Focus) d.ClearPreedit();
		if (i == d.Popup) d.ClosePopup();
		n.Label = text;
		if (n.Choices) {
			n.ParseChoices();
			n.Target = n.Current = n.Value(n.Target);
			d.MeasureDirty = d.LayoutDirty = true;
			return true;
		}
		if (n.Spec.Type == Kind::TextField) {
			n.History.reset();
			if (d.Focus == i) d.SetCaret(int(text.size()), false);
			d.FieldChanged(i);
			return true;
		}
		if (d.NeedsRemeasure(i)) d.MeasureDirty = d.LayoutDirty = true;
		else if (!n.Clip.Width || !n.Clip.Height) return true;
		else if (!d.PaintDirty && !d.LayoutDirty && n.LabelDraw != k_None && !text.empty()) {
			d.Commands[n.LabelDraw].Text = n.Label;
			++d.Counters.Patches;
		} else d.PaintDirty = true;
		return true;
	}
	bool Document::GetText(Key id, std::string_view& text) const {
		auto i = m_Data->Find(id);
		if (i == k_None) return false;
		text = m_Data->Nodes[i].Label;
		return true;
	}
	Key Document::Focused() const {
		return m_Data->Focus == k_None ? 0 : m_Data->Nodes[m_Data->Focus].Spec.Id;
	}
	bool Document::SetFocus(Key id) {
		auto& d = *m_Data;
		if (!id) { d.Select(k_None); return true; }
		const auto i = d.Find(id);
		if (i == k_None || (!Control(d.Nodes[i].Spec.Type) && !(d.Nodes[i].Spec.Options & (Draggable | DropTarget)))) return false;
		d.Resolve();
		if (d.Nodes[i].Disabled || !d.BringIntoView(i, false)) return false;
		d.Select(i);
		return true;
	}
	Key Document::FocusedField() const {
		return m_Data->Editing() ? m_Data->Nodes[m_Data->Focus].Spec.Id : 0;
	}
	bool Document::CanEdit() const {
		return m_Data->Editing() && !(m_Data->Nodes[m_Data->Focus].Spec.Options & ReadOnly);
	}
	bool Document::IsMultiline() const {
		return m_Data->Editing() && m_Data->Nodes[m_Data->Focus].Field != nullptr;
	}
	std::string_view Document::Selection() const {
		auto& d = *m_Data;
		if (!d.Editing()) return {};
		return std::string_view(d.Nodes[d.Focus].Label).substr(std::min(d.Anchor, d.Caret), std::abs(d.Anchor - d.Caret));
	}
	bool Document::GetSelection(TextSelection& range) const {
		const auto& d = *m_Data;
		if (!d.Editing()) return false;
		const auto& n = d.Nodes[d.Focus];
		const auto* history = n.Spec.Options & ReadOnly ? nullptr : n.History.get();
		range = { d.Anchor, d.Caret, history && history->Cursor, history && history->Cursor < history->Edits.size() };
		return true;
	}
	bool Document::SetSelection(int anchor, int caret) {
		auto& d = *m_Data;
		if (!d.Editing()) return false;
		const auto& text = d.Nodes[d.Focus].Label;
		auto boundary = [&](int pos) {
			if (pos < 0 || pos > int(text.size())) return false;
			if (pos == 0 || pos == int(text.size())) return true;
			return (text[pos] & 0xc0) != 0x80 && d.StepCaret(text, d.StepCaret(text, pos, false), true) == pos;
		};
		if (!boundary(anchor) || !boundary(caret)) return false;
		d.ClearPreedit();
		d.Anchor = anchor;
		d.SetCaret(caret, true);
		return true;
	}
	bool Document::Edit(EditAction action, std::string_view text, bool extend) {
		auto& d = *m_Data;
		if (!d.Editing() || action > EditAction::Redo) return false;
		d.ClearPreedit();
		auto& n = d.Nodes[d.Focus];
		auto& label = n.Label;
		const int end = int(label.size());
		int lo = std::min(d.Anchor, d.Caret), hi = std::max(d.Anchor, d.Caret);
		if (action == EditAction::Submit) { d.Activate(d.Focus); return true; }
		if (action == EditAction::SelectAll) { d.Anchor = 0; d.SetCaret(end, true); return true; }
		if (action == EditAction::DocumentStart || action == EditAction::DocumentEnd) {
			d.SetCaret(action == EditAction::DocumentStart ? 0 : end, extend);
			return true;
		}
		if (action == EditAction::Home || action == EditAction::End || action == EditAction::Up || action == EditAction::Down) {
			if (n.Field) {
				d.Wrap(n, n.Bounds.Width);
				d.MoveLine(n, action, extend);
			} else if (action == EditAction::Home || action == EditAction::End) d.SetCaret(action == EditAction::Home ? 0 : end, extend);
			else return false;
			return true;
		}
		if (action == EditAction::Left || action == EditAction::Right) {
			const bool right = action == EditAction::Right;
			d.SetCaret(!extend && lo != hi ? (right ? hi : lo) : d.StepCaret(label, d.Caret, right), extend, !right);
			return true;
		}
		if (action == EditAction::WordLeft || action == EditAction::WordRight) {
			d.SetCaret(d.WordEdge(label, d.Caret, action == EditAction::WordRight), extend);
			return true;
		}
		if (n.Spec.Options & ReadOnly) return false;
		auto edited = [&] {
			d.FieldChanged(d.Focus);
			d.Emit(d.Focus, EventType::Edited);
			return true;
		};
		if (action == EditAction::Undo || action == EditAction::Redo) {
			if (!n.History) return false;
			auto& h = *n.History;
			const bool undo = action == EditAction::Undo;
			if (undo ? h.Cursor == 0 : h.Cursor == h.Edits.size()) return false;
			const auto& e = h.Edits[undo ? h.Cursor - 1 : h.Cursor];
			if (undo) {
				label.replace(e.At, e.Inserted.size(), e.Removed);
				d.Anchor = e.Anchor;
				d.SetCaret(e.Caret, true);
				--h.Cursor;
			} else {
				label.replace(e.At, e.Removed.size(), e.Inserted);
				d.SetCaret(e.At + int(e.Inserted.size()), false);
				++h.Cursor;
			}
			return edited();
		}
		if (action == EditAction::DeleteWordLeft && lo == hi) lo = d.WordEdge(label, lo, false);
		if (action == EditAction::DeleteWordRight && lo == hi) hi = d.WordEdge(label, hi, true);
		if (action == EditAction::Backspace && lo == hi) lo = d.StepCaret(label, lo, false);
		if (action == EditAction::Delete && lo == hi) hi = d.StepCaret(label, hi, true);
		if (action == EditAction::NewLine) {
			if (!n.Field) return false;
			text = "\n";
		} else if (action != EditAction::Insert) text = {};
		if (text.size() > size_t(INT32_MAX - end)) return false;
		std::string insert;
		for (size_t i = 0; i < text.size(); ++i) {
			const unsigned char ch = text[i];
			if (n.Field && (ch == '\r' || ch == '\n')) {
				if (ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
				insert += '\n';
			} else if (ch >= 32 && ch != 127) insert += char(ch);
		}
		if (insert.empty() && (action == EditAction::Insert || lo == hi)) return true;
		const auto removed = std::string_view(label).substr(lo, hi - lo);
		if (removed == insert) { d.SetCaret(hi, false); return true; }
		if (!n.History) n.History = std::make_unique<TextHistory>();
		n.History->Record(lo, d.Anchor, d.Caret, removed, insert);
		label.replace(lo, hi - lo, insert);
		d.SetCaret(lo + int(insert.size()), false);
		return edited();
	}

	std::span<const SemanticNode> Document::Semantics() {
		auto& d = *m_Data;
		d.Resolve(true);
		d.Accessible.clear();
		for (uint32_t i = 0; i < d.Nodes.size(); ++i)
			if (d.Nodes[i].Parent == k_None) d.CollectSemantics(i, 0);
		return d.Accessible;
	}
	bool Document::Perform(Key id, Action action) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None) return false;
		d.Resolve(true);
		for (auto j = i; j != k_None; j = d.Nodes[j].Parent)
			if (d.Nodes[j].Spec.Options & (Hidden | ExcludeSemantics)) return false;
		if (!(d.ActionsFor(i) & uint32_t(action))) return false;
		const auto& n = d.Nodes[i];
		switch (action) {
			case Action::Reveal: return d.BringIntoView(i, true);
			case Action::Focus: return SetFocus(id);
			case Action::Activate:
				if (!SetFocus(id)) return false;
				d.Activate(i);
				return true;
			case Action::Increment: case Action::Decrement: {
				const int step = action == Action::Increment ? 1 : -1;
				if (i == d.Popup) d.HighlightChoice(d.Highlight + step);
				else if (n.Spec.Type == Kind::Scroll) d.ScrollTo(i, n.Offset + 40 * step, true);
				else d.Change(i, n.Target + (n.Choices ? 1.f : .05f) * step, true);
				return true;
			}
			case Action::PickUp:
				if (!SetFocus(id)) return false;
				d.ClosePopup();
				d.BeginDrag(i, n.Bounds.X + n.Bounds.Width / 2, n.Bounds.Y + n.Bounds.Height / 2, true);
				return true;
			case Action::Drop:
				if (!SetFocus(id)) return false;
				d.SetTarget(i);
				d.EndDrag(true);
				return true;
			case Action::Cancel:
				if (CancelDrag() || CancelComposition()) return true;
				if (d.Popup == i) d.ClosePopup();
				else { d.Emit(i, EventType::Cancel); d.Select(k_None); }
				return true;
		}
		return false;
	}
	void Document::SetScreenReaderEnabled(bool enabled) { m_Data->ScreenReader = enabled; }
	bool Document::ScreenReaderEnabled() const { return m_Data->ScreenReader; }

	bool Document::GetKeyboardState(KeyboardState& state) const {
		const auto& d = *m_Data;
		if (!d.Editing()) return false;
		if (d.Preedit.empty()) state = { d.Nodes[d.Focus].Label, d.Anchor, d.Caret };
		else {
			const int start = std::min(d.Anchor, d.Caret);
			state = { d.Display, d.KeyboardAnchor, d.KeyboardCaret, start, start + int(d.Preedit.size()) };
		}
		return true;
	}

	bool Document::ApplyKeyboardEdit(KeyboardState state) {
		if (!CanEdit() || state.Text.size() > INT32_MAX) return false;
		auto& d = *m_Data;
		auto& n = d.Nodes[d.Focus];
		const auto text = state.Text;
		const bool marked = state.MarkStart != -1 || state.MarkEnd != -1;
		auto boundary = [&](int pos) {
			return pos >= 0 && pos <= int(text.size()) && (pos == int(text.size()) || (text[pos] & 0xc0) != 0x80);
		};
		if (!boundary(state.Anchor) || !boundary(state.Caret)) return false;
		if (marked && (!boundary(state.MarkStart) || !boundary(state.MarkEnd) || state.MarkStart >= state.MarkEnd)) return false;
		for (size_t i = 0; i < text.size();) {
			const unsigned char ch = text[i++];
			if (ch < 32 || ch == 127) {
				if (ch != '\n' || !n.Field) return false;
			} else if (ch >= 128) {
				const size_t count = ch < 224 ? 1 : ch < 240 ? 2 : 3;
				if (ch < 194 || ch > 244 || text.size() - i < count) return false;
				const unsigned char second = text[i];
				if ((ch == 224 && second < 160) || (ch == 237 && second >= 160) ||
					(ch == 240 && second < 144) || (ch == 244 && second >= 144)) return false;
				for (size_t j = 0; j < count; ++j) if ((text[i++] & 0xc0) != 0x80) return false;
			}
		}
		// Copy before clearing preedit. The caller can pass a view into this document.
		std::string committed(text), preedit;
		int first = state.Anchor, last = state.Caret;
		if (marked) {
			const int start = state.MarkStart, size = state.MarkEnd - start;
			preedit = committed.substr(start, size);
			if (preedit.find('\n') != preedit.npos) return false;
			const auto suffix = text.substr(state.MarkEnd);
			first = last = start;
			// Reconversion can mark an existing word without committing its deletion.
			if (n.Label.size() >= text.size() - size && n.Label.starts_with(text.substr(0, start)) && n.Label.ends_with(suffix)) {
				if (size_t(size) > size_t(INT32_MAX) - n.Label.size()) return false;
				last = int(n.Label.size() - suffix.size());
				if (d.Anchor == last && d.Caret == first) std::swap(first, last);
				committed = n.Label;
			} else committed.erase(start, size);
		}
		d.ClearPreedit();
		if (committed != n.Label) {
			// Record only the changed span, even when the IME replaces the whole buffer.
			size_t at = 0, tail = 0;
			const size_t limit = std::min(committed.size(), n.Label.size());
			while (at < limit && committed[at] == n.Label[at]) ++at;
			while (at && at < committed.size() && (committed[at] & 0xc0) == 0x80) --at;
			while (tail < limit - at && committed[committed.size()-1-tail] == n.Label[n.Label.size()-1-tail]) ++tail;
			while (tail && (committed[committed.size()-tail] & 0xc0) == 0x80) --tail;
			if (!n.History) n.History = std::make_unique<TextHistory>();
			n.History->Record(int(at), d.Anchor, d.Caret, std::string_view(n.Label).substr(at, n.Label.size()-tail-at),
				committed.substr(at, committed.size()-tail-at));
			n.Label = std::move(committed);
			d.FieldChanged(d.Focus);
			d.Emit(d.Focus, EventType::Edited);
		}
		d.Anchor = first;
		d.SetCaret(last, true);
		if (!marked) return true;
		const int a = std::clamp(std::min(state.Anchor, state.Caret), state.MarkStart, state.MarkEnd);
		const int b = std::clamp(std::max(state.Anchor, state.Caret), state.MarkStart, state.MarkEnd);
		if (!SetComposition(preedit, a - state.MarkStart, b - a)) return false;
		d.KeyboardAnchor = state.Anchor;
		d.KeyboardCaret = state.Caret;
		return true;
	}

	bool Document::SetComposition(std::string_view text, int start, int length) {
		auto& d = *m_Data;
		if (!d.Editing() || (d.Nodes[d.Focus].Spec.Options & ReadOnly)) return false;
		if (text.empty()) { d.ClearPreedit(); return true; }
		const auto& label = d.Nodes[d.Focus].Label;
		if (text.size() > size_t(INT32_MAX) - label.size() || text.find_first_of("\r\n") != text.npos) return false;
		if (start == -1) start = int(text.size());
		if (start < 0 || start > int(text.size()) || length < 0 || length > int(text.size()) - start) return false;
		for (int pos : { start, start + length })
			if (pos < int(text.size()) && (text[pos] & 0xc0) == 0x80) return false;
		d.Preedit = text;
		d.PreeditStart = start;
		d.PreeditLength = length;
		d.KeyboardAnchor = std::min(d.Anchor, d.Caret) + start;
		d.KeyboardCaret = d.KeyboardAnchor + length;
		d.Display = label;
		d.Display.replace(std::min(d.Anchor, d.Caret), std::abs(d.Anchor - d.Caret), d.Preedit);
		d.Blink = 0;
		d.Reveal = true;
		d.FieldChanged(d.Focus);
		return true;
	}
	bool Document::GetComposition(Composition& composition) const {
		const auto& d = *m_Data;
		composition = { d.Preedit, d.PreeditStart, d.PreeditLength };
		return !d.Preedit.empty();
	}
	bool Document::CommitComposition(std::string_view text) {
		if (m_Data->Preedit.empty()) return false;
		const std::string commit(text.empty() ? std::string_view(m_Data->Preedit) : text);
		return Edit(EditAction::Insert, commit);
	}
	bool Document::CancelComposition() {
		if (m_Data->Preedit.empty()) return false;
		m_Data->ClearPreedit();
		return true;
	}
	bool Document::GetDropdown(Key id, DropdownState& state) const {
		const auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || !d.Nodes[i].Choices) return false;
		const auto& n = d.Nodes[i];
		state = { int(n.Choices->size()), n.Choices->empty() ? -1 : int(n.Target), d.Popup == i ? d.Highlight : -1 };
		return true;
	}
	bool Document::SetDropdownOpen(Key id, bool open) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || !d.Nodes[i].Choices) return false;
		if (!open) {
			if (d.Popup == i) d.ClosePopup();
			return true;
		}
		if (d.Transfer.Source || d.Nodes[i].Choices->empty() || (d.Nodes[i].Spec.Options & ReadOnly)) return false;
		return SetFocus(id) && d.OpenPopup(i);
	}
	DragState Document::GetDrag() const { return m_Data->Transfer; }
	bool Document::CancelDrag() {
		if (!m_Data->Transfer.Source) return false;
		m_Data->EndDrag(false);
		return true;
	}

	bool Document::Touch(int64_t finger, Contact phase, float x, float y) {
		if (!std::isfinite(x) || !std::isfinite(y) || phase > Contact::Cancel) return false;
		auto& d = *m_Data;
		d.Resolve();
		if (d.TouchDrag && finger == d.TransferFinger) {
			d.MoveDrag(x, y);
			if (phase == Contact::End || phase == Contact::Cancel) d.EndDrag(phase == Contact::End);
			return true;
		}
		if (d.Popup != k_None) {
			d.RoutePopup({ .X = x, .Y = y, .Down = phase == Contact::Begin, .Up = phase == Contact::End,
				.Cancel = phase == Contact::Cancel });
			return true;
		}
		auto it = std::find_if(d.Fingers.begin(), d.Fingers.end(), [&](auto& f) { return f.Id == finger; });
		if (phase == Contact::Begin && it == d.Fingers.end()) {
			uint32_t hit = k_None;
			for (auto j = d.Interactive.rbegin(); j != d.Interactive.rend(); ++j)
				if (d.Nodes[*j].Clip.Contains(x, y)) { hit = *j; break; }
			if (hit == k_None) return false;
			const auto& n = d.Nodes[hit];
			auto scroll = hit;
			while (scroll != k_None && d.Nodes[scroll].Spec.Type != Kind::Scroll) scroll = d.Nodes[scroll].Parent;
			d.Fingers.push_back({ finger, n.Spec.Id, scroll == k_None ? 0 : d.Nodes[scroll].Spec.Id,
				scroll == k_None ? 0 : d.Nodes[scroll].Axis(x, y), scroll == k_None ? 0 : d.Nodes[scroll].Offset });
			it = d.Fingers.end() - 1;
			it->X = x;
			it->Y = y;
			d.PaintDirty = true;
		}
		if (it == d.Fingers.end()) return false;
		const auto index = d.Find(it->Press);
		if (phase != Contact::Cancel && index != k_None) {
			auto& n = d.Nodes[index];
			if ((n.Spec.Options & Draggable) && !(n.Spec.Options & ReadOnly) && !d.Transfer.Source
				&& std::hypot(x - it->X, y - it->Y) > 5) {
				d.Fingers.erase(it);
				d.BeginDrag(index, x, y, false);
				d.TouchDrag = true;
				d.TransferFinger = finger;
				d.MoveDrag(x, y);
				if (phase == Contact::End) d.EndDrag(true);
				return true;
			}
			const auto scroll = d.Find(it->Scroll);
			const float distance = scroll == k_None ? 0 : it->Start - d.Nodes[scroll].Axis(x, y);
			if (n.Spec.Type == Kind::Slider && n.Bounds.Width > 0) d.Change(index, (x - n.Bounds.X) / n.Bounds.Width, true);
			else if (scroll != k_None && (it->Moved || std::abs(distance) > 5)) {
				it->Moved = true;
				d.ScrollTo(scroll, it->Offset + distance, true);
			} else if (phase == Contact::End && n.Clip.Contains(x, y)) {
				if (n.Spec.Type == Kind::TextField) {
					d.ClearPreedit();
					d.Select(index);
					d.PlaceCaret(x, y, false);
				} else if (n.Choices) {
					d.Fingers.erase(it);
					d.PaintDirty = true;
					d.OpenPopup(index);
					return true;
				} else d.Activate(index);
			}
		}
		if (phase == Contact::End || phase == Contact::Cancel) { d.Fingers.erase(it); d.PaintDirty = true; }
		return true;
	}

	bool Document::Animate(Key id, const Animation& animation) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		const auto& p = animation.To;
		if (i == k_None || !(std::abs(p.X) <= 1e7f && std::abs(p.Y) <= 1e7f && p.Scale >= 0 && p.Scale <= 100 &&
			p.Opacity >= 0 && p.Opacity <= 1 && animation.Delay >= 0 && animation.Delay <= 3600 &&
			animation.Duration >= 0 && animation.Duration <= 3600 && animation.Easing <= Curve::BackOut)) return false;
		StopAnimation(id);
		if (!animation.Duration && !animation.Delay) {
			d.Apply(d.Nodes[i], p);
			d.Emit(i, EventType::AnimationEnd);
		} else d.Motions.push_back({ id, d.Nodes[i].Transform, animation, 0 });
		return true;
	}
	bool Document::StopAnimation(Key id, bool finish) {
		auto& d = *m_Data;
		auto it = std::find_if(d.Motions.begin(), d.Motions.end(), [&](auto& m) { return m.Id == id; });
		if (it == d.Motions.end()) return false;
		if (finish) {
			d.Apply(d.Nodes[d.Find(id)], it->Track.To);
			d.Emit(d.Find(id), EventType::AnimationEnd);
		}
		d.Motions.erase(it);
		return true;
	}
	bool Document::GetPose(Key id, Pose& pose) const {
		const auto i = m_Data->Find(id);
		if (i == k_None) return false;
		pose = m_Data->Nodes[i].Transform;
		return true;
	}

	bool Document::SetScroll(Key id, float offset) {
		auto i = m_Data->Find(id);
		if (i == k_None || m_Data->Nodes[i].Spec.Type != Kind::Scroll || !std::isfinite(offset)) return false;
		m_Data->Resolve();
		if (!m_Data->Nodes[i].Clip.Width || !m_Data->Nodes[i].Clip.Height) m_Data->Resolve(true);
		m_Data->ScrollTo(i, offset, false);
		return true;
	}
	bool Document::GetScroll(Key id, ScrollMetrics& metrics) const {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || d.Nodes[i].Spec.Type != Kind::Scroll) return false;
		for (auto j = i; j != k_None; j = d.Nodes[j].Parent)
			if (d.Nodes[j].Spec.Options & Hidden) return false;
		d.Resolve();
		const auto& n = d.Nodes[i];
		if (!n.Clip.Width || !n.Clip.Height) d.Resolve(true);
		metrics = { n.Offset, n.Limit, std::max(0.f, n.Axis(n.Bounds.Width, n.Bounds.Height) - 2 * n.Spec.Padding), n.Across() };
		return true;
	}
	bool Document::ScrollIntoView(Key id) {
		return m_Data->BringIntoView(m_Data->Find(id), false);
	}
	void Document::SetMeasure(Measure measure, uint64_t revision, Measure rich, CaretStep step) {
		auto& d = *m_Data;
		if (measure != d.MeasureText || rich != d.MeasureRich || step != d.Step || revision != d.FontRevision)
			d.MeasureDirty = d.LayoutDirty = true;
		d.Step = step;
		d.MeasureText = measure;
		d.MeasureRich = rich;
		d.FontRevision = revision;
	}
	void Document::Layout(float width, float height, Insets safe) {
		auto& d = *m_Data;
		Rect surface{ 0, 0, width, height };
		if (surface != d.Surface || safe != d.Safe) {
			if (surface.Width != d.Surface.Width || safe != d.Safe) d.MeasureDirty = true;
			d.Surface = surface;
			d.Safe = safe;
			d.LayoutDirty = true;
		}
		d.Resolve();
	}
	Capture Document::Update(const Input& input, float seconds) {
		m_Data->Advance(std::max(0.f, seconds));
		return m_Data->Route(input);
	}
	std::span<const Draw> Document::Paint() {
		m_Data->Render();
		return m_Data->Commands;
	}
	size_t Document::Poll(std::span<Event> output) {
		auto& d = *m_Data;
		const size_t count = std::min(output.size(), d.Count);
		for (size_t i = 0; i < count; ++i) output[i] = d.Events[(d.Head + i) % d.Events.size()];
		d.Head = (d.Head + count) % d.Events.size();
		d.Count -= count;
		return count;
	}
	Key Document::HitTest(float x, float y) const {
		auto& d = *m_Data;
		d.Resolve();
		if (d.Popup != k_None && d.PopupArea().Box.Contains(x, y)) return d.Nodes[d.Popup].Spec.Id;
		for (auto it = d.Visible.rbegin(); it != d.Visible.rend(); ++it) {
			const auto& n = d.Nodes[*it];
			if (n.Alpha > 0 && n.Clip.Contains(x, y)) return n.Spec.Id;
		}
		return 0;
	}
	bool Document::GetGeometry(Key id, Rect& geometry) const {
		const auto i = m_Data->Find(id);
		if (i == k_None) return false;
		const auto& w = m_Data->Nodes[i].Spec;
		geometry = { w.X, w.Y, w.Width, w.Height };
		return true;
	}
	bool Document::SetGeometry(Key id, Rect geometry) {
		const auto i = m_Data->Find(id);
		if (i == k_None) return false;
		auto& n = m_Data->Nodes[i];
		auto w = n.Spec;
		w.X = geometry.X;
		w.Y = geometry.Y;
		w.Width = geometry.Width;
		w.Height = geometry.Height;
		if (!Valid(w, SIZE_MAX)) return false;
		if (w != n.Spec) {
			if (w.Width != n.Spec.Width || w.Height != n.Spec.Height) m_Data->MeasureDirty = true;
			n.Spec = w;
			m_Data->LayoutDirty = true;
		}
		return true;
	}
	bool Document::GetBounds(Key id, Rect& bounds) const {
		auto i = m_Data->Find(id);
		if (i == k_None) return false;
		m_Data->Resolve();
		const auto& n = m_Data->Nodes[i];
		if (!n.Clip.Width || !n.Clip.Height) return false;
		bounds = n.Bounds;
		return true;
	}
	bool Document::GetValue(Key id, float& value) const {
		auto i = m_Data->Find(id);
		if (i == k_None) return false;
		const auto& n = m_Data->Nodes[i];
		value = n.Spec.Type == Kind::Scroll ? n.Offset : n.Target;
		return true;
	}
	Stats Document::GetStats() const { return m_Data->Counters; }
}

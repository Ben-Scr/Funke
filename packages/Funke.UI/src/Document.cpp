#define FUNKE_UI_BUILD
#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
#include <algorithm>
#include <array>
#include <cmath>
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
			return type == Kind::Button || type == Kind::Slider || type == Kind::Toggle || type == Kind::TextField;
		}
		bool Valid(const Widget& w, size_t bytes) {
			auto size = [](float x) { return x == -1 || (x >= 0 && x <= 1e7f); };
			return w.Id && w.Type <= Kind::TextField && !(w.Options & ~63u) && (!(w.Options & Multiline) || w.Type == Kind::TextField)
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
		struct Node {
			Widget Spec;
			std::string Label;
			std::unique_ptr<FieldLayout> Field;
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
			bool Disabled = false, Animating = false;
		};
	}

	struct Document::Data {
		struct Motion { Key Id; Pose From; Animation Track; float Time; };
		struct Finger { int64_t Id; Key Press, Scroll; float StartY, Offset; bool Moved = false; };
		std::vector<Motion> Motions;
		std::vector<Finger> Fingers;
		Measure MeasureRich = nullptr;
		CaretStep Step = nullptr;
		int Caret = 0, Anchor = 0;
		float Blink = 0, TextScroll = 0, ColumnX = -1;
		bool Trailing = false, Reveal = true;
		std::vector<Node> Nodes;
		std::unordered_map<Key, uint32_t> Index;
		std::vector<uint32_t> Visible, Interactive, Animations;
		std::vector<Draw> Commands;
		std::array<Event, 512> Events{};
		size_t Head = 0, Count = 0;
		Stats Counters;
		Theme Palette;
		Measure MeasureText = nullptr;
		uint64_t FontRevision = 0;
		Rect Surface;
		Insets Safe;
		uint32_t Hover = k_None, Press = k_None, Focus = k_None, Drag = k_None;
		float DragY = 0, DragOffset = 0;
		bool Dragging = false, LayoutDirty = true, PaintDirty = true, MeasureDirty = true;
		float LastX = -1, LastY = -1;
		uint32_t Hit = k_None, WheelTarget = k_None;
		bool HitDirty = true;

		uint32_t Find(Key id) const {
			auto it = Index.find(id);
			return it == Index.end() ? k_None : it->second;
		}
		void Emit(uint32_t index, EventType type, float value = 0) {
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
			Events[(Head + Count++) % Events.size()] = { id, type, value };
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
			if (Step) return Step(text, pos, forward);
			do { pos += forward ? 1 : -1; } while (pos > 0 && pos < size && (text[pos] & 0xc0) == 0x80);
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
		void Wrap(Node& n, float width) {
			auto& field = *n.Field;
			const float limit = std::max(1.f, width - 14);
			if (field.Wrap == limit) return;
			field.Wrap = limit;
			field.Lines.clear();
			const std::string_view text = n.Label;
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
		void Select(uint32_t index) {
			if (Focus == index) return;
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
			for (size_t i = Nodes.size(); i-- > 0;) {
				auto& n = Nodes[i];
				const auto& w = n.Spec;
				const bool row = w.Type == Kind::Row, column = w.Type == Kind::Column || w.Type == Kind::Scroll;
				float width = 0, height = 0;
				unsigned count = 0;
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
					const auto& child = Nodes[c];
					if (child.Spec.Options & Hidden) continue;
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
				if (n.Field) {
					n.Field->Wrap = -1;
					if (w.Height == -1 || w.Width == -1 || (w.Height == 0 && n.Parent != k_None && Nodes[n.Parent].Spec.Type == Kind::Scroll)) {
						Wrap(n, w.Width > 0 ? w.Width : w.Width < 0 ? 1e7f : Surface.Width);
						height = std::max(height, 8 + n.LineHeight() * n.Field->Lines.size());
						if (w.Width == -1) {
							for (const auto& line : n.Field->Lines)
								width = std::max(width, 14 + Width(std::string_view(n.Label).substr(line.Start, line.End - line.Start), n.Size));
						}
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
			if (n.Clip.Width <= 0 || n.Clip.Height <= 0) return;
			if (n.Field) Wrap(n, n.Bounds.Width);
			Visible.push_back(index);
			if (!n.Disabled && n.Alpha > 0 && (Control(w.Type) || w.Type == Kind::Scroll || (w.Options & BlockPointer)))
				Interactive.push_back(index);
			Rect inner{ n.Bounds.X + w.Padding, n.Bounds.Y + w.Padding,
				std::max(0.f, n.Bounds.Width - 2 * w.Padding), std::max(0.f, n.Bounds.Height - 2 * w.Padding) };
			const bool row = w.Type == Kind::Row, scroll = w.Type == Kind::Scroll;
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
		void Resolve() {
			if (!LayoutDirty) return;
			Visible.clear();
			Interactive.clear();
			if (MeasureDirty) MeasureNodes();
			else for (auto& n : Nodes) n.Clip = {};
			MeasureDirty = false;
			for (uint32_t i = 0; i < Nodes.size(); ++i)
				if (Nodes[i].Parent == k_None) Arrange(i, Surface, Surface);
			if (Focus != k_None && (!Nodes[Focus].Clip.Width || !Nodes[Focus].Clip.Height || !Nodes[Focus].Alpha))
				Select(k_None);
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
			value = Unit(value);
			if (n.Target == value) return;
			n.Target = value;
			if (n.Spec.Duration > 0 && !(user && n.Spec.Type == Kind::Slider)) {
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
		void MoveFocus(bool backwards) {
			const auto count = Interactive.size();
			size_t pos = std::find(Interactive.begin(), Interactive.end(), Focus) - Interactive.begin();
			if (pos == count && backwards) pos = 0;
			for (size_t step = 0; step < count; ++step) {
				pos = backwards ? (pos ? pos - 1 : count - 1) : (pos + 1 >= count ? 0 : pos + 1);
				const auto i = Interactive[pos];
				if (Control(Nodes[i].Spec.Type)) { Select(i); return; }
			}
		}
		void Activate(uint32_t index) {
			auto& n = Nodes[index];
			if (n.Spec.Type == Kind::Toggle) Change(index, n.Target < .5f ? 1.f : 0.f, true);
			if (n.Spec.Type == Kind::Button) Emit(index, EventType::Click);
			if (n.Spec.Type == Kind::TextField) Emit(index, EventType::Submitted);
		}
		Capture Route(const Input& input) {
			Resolve();
			if (!input.Enabled) {
				if (Hover != k_None || Press != k_None) PaintDirty = true;
				Hover = Press = Drag = k_None;
				HitDirty = true;
				return {};
			}
			Pick(input.X, input.Y);
			const bool captured = Hit != k_None || Press != k_None || Drag != k_None;
			if (Hit != k_None && Nodes[Hit].Field && input.Wheel != 0) {
				auto& n = Nodes[Hit];
				auto& f = *n.Field;
				const float limit = std::max(0.f, f.Lines.size() * n.LineHeight() + 8 - n.Bounds.Height);
				f.Scroll = std::clamp(f.Scroll - input.Wheel * 3 * n.LineHeight(), 0.f, limit);
				PaintDirty = true;
			} else if (WheelTarget != k_None && input.Wheel != 0) {
				ScrollTo(WheelTarget, Nodes[WheelTarget].Offset - input.Wheel * 40, true);
				Resolve();
				Pick(input.X, input.Y);
			}
			if (input.Down) {
				Press = Hit;
				Drag = Hit != k_None && Nodes[Hit].Spec.Type == Kind::TextField ? k_None : WheelTarget;
				DragY = input.Y;
				Dragging = false;
				if (Drag != k_None) DragOffset = Nodes[Drag].Offset;
				Select(Hit != k_None && Control(Nodes[Hit].Spec.Type) ? Hit : k_None);
				PaintDirty = true;
			}
			if (Editing() && Press == Focus && (input.Down || input.Held))
				PlaceCaret(input.X, input.Y, !input.Down || input.Extend);
			if (Drag != k_None && (Press == k_None || Nodes[Press].Spec.Type != Kind::Slider)
				&& (Dragging || std::abs(input.Y - DragY) > 5)) {
				Dragging = true;
				if (Press != k_None) PaintDirty = true;
				Press = k_None;
				ScrollTo(Drag, DragOffset + DragY - input.Y, true);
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
			} else if (input.Activate && hadFocus) Activate(Focus);
			return { captured, hadFocus || Focus != k_None };
		}

		void RenderField(Node& n, bool focused, auto& quad, uint32_t ink) {
			auto& f = *n.Field;
			const Rect b = n.Bounds;
			const float step = n.LineHeight(), view = std::max(1.f, b.Height - 8);
			const int current = focused ? f.Row(Caret, Trailing) : -1;
			if (focused && Reveal) {
				const float top = current * step;
				f.Scroll = std::clamp(f.Scroll, std::max(0.f, top - std::max(0.f, view - step)), top);
				Reveal = false;
			}
			f.Scroll = std::clamp(f.Scroll, 0.f, std::max(0.f, step * f.Lines.size() - view));
			const int lo = std::min(Caret, Anchor), hi = std::max(Caret, Anchor);
			const std::string_view text = n.Label;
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
				if (row == current && Blink < .5f) quad({ x(Caret), y, 1.5f, step }, n.Ink);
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
				const bool control = Control(w.Type);
				uint32_t bg = w.Background;
				if (!bg && (control || w.Type == Kind::Progress)) bg = Palette.Surface;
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
				if (n.Field) {
					RenderField(n, i == Focus, quad, color(n.Ink));
				} else if (w.Type == Kind::TextField) {
					const auto text = std::string_view(n.Label);
					const bool focused = i == Focus;
					const float caret = focused ? Width(text.substr(0, Caret), n.Size) : 0;
					if (focused) TextScroll = std::clamp(TextScroll, std::max(0.f, caret - std::max(0.f, b.Width - 14)), caret);
					const float x = b.X + 6 - (focused ? TextScroll : 0);
					const float y = b.Y + (b.Height - n.Size) * .5f;
					if (focused && Caret != Anchor) {
						const float a = Width(text.substr(0, Anchor), n.Size);
						quad({ x + std::min(a, caret), y, std::abs(a - caret), n.Size }, (n.Accent & ~255u) | 100);
					}
					if (!text.empty()) Commands.push_back({ { x, b.Y, b.Width, b.Height }, n.Clip, color(n.Ink),
						0, text, n.Size, 0, false, true });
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
			same = old == w && Valid(w, utf8.size());
		}
		if (same) {
			for (uint32_t i = 0; i < widgets.size(); ++i) {
				const auto& w = widgets[i];
				auto& n = d.Nodes[i];
				d.Change(i, w.Value, false);
				const auto label = utf8.substr(w.TextOffset, w.TextLength);
				if (label != n.Label) SetText(w.Id, label);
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
			if (w.Options & Multiline) n.Field = std::make_unique<FieldLayout>();
			n.Target = n.Current = Unit(w.Value);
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
			if (w.Duration && old.Current != n.Target) {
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
			output.Add(spec, n.Label);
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
		bool layout = false, autoWidth = true, autoHeight = true;
		for (auto j = i; j != k_None && (autoWidth || autoHeight); j = d.Nodes[j].Parent) {
			const auto& node = d.Nodes[j];
			const auto& w = node.Spec;
			autoWidth &= w.Width <= 0;
			autoHeight &= w.Height <= 0;
			if ((autoWidth && w.Width < 0) || (autoHeight && (w.Height < 0 ||
				(node.Parent != k_None && d.Nodes[node.Parent].Spec.Type == Kind::Scroll)))) {
				layout = true;
				break;
			}
		}
		n.Label = text;
		if (d.Focus == i && d.Editing()) d.SetCaret(int(text.size()), false);
		if (n.Field) n.Field->Wrap = -1;
		if (layout || n.Field) d.MeasureDirty = d.LayoutDirty = true;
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
	Key Document::FocusedField() const {
		return m_Data->Editing() ? m_Data->Nodes[m_Data->Focus].Spec.Id : 0;
	}
	bool Document::IsMultiline() const {
		return m_Data->Editing() && m_Data->Nodes[m_Data->Focus].Field != nullptr;
	}
	std::string_view Document::Selection() const {
		auto& d = *m_Data;
		if (!d.Editing()) return {};
		return std::string_view(d.Nodes[d.Focus].Label).substr(std::min(d.Anchor, d.Caret), std::abs(d.Anchor - d.Caret));
	}
	bool Document::Edit(EditAction action, std::string_view text, bool extend) {
		auto& d = *m_Data;
		if (!d.Editing() || action > EditAction::DocumentEnd) return false;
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
		if (n.Spec.Options & ReadOnly) return false;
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
		label.replace(lo, hi - lo, insert);
		if (n.Field) n.Field->Wrap = -1;
		d.SetCaret(lo + int(insert.size()), false);
		d.Emit(d.Focus, EventType::Edited);
		d.MeasureDirty = d.LayoutDirty = true;
		return true;
	}

	bool Document::Touch(int64_t finger, Contact phase, float x, float y) {
		if (!std::isfinite(x) || !std::isfinite(y) || phase > Contact::Cancel) return false;
		auto& d = *m_Data;
		d.Resolve();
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
				y, scroll == k_None ? 0 : d.Nodes[scroll].Offset });
			it = d.Fingers.end() - 1;
			d.PaintDirty = true;
		}
		if (it == d.Fingers.end()) return false;
		const auto index = d.Find(it->Press);
		if (phase != Contact::Cancel && index != k_None) {
			auto& n = d.Nodes[index];
			if (n.Spec.Type == Kind::Slider && n.Bounds.Width > 0) d.Change(index, (x - n.Bounds.X) / n.Bounds.Width, true);
			else if (it->Scroll && (it->Moved || std::abs(it->StartY - y) > 5)) {
				it->Moved = true;
				d.ScrollTo(d.Find(it->Scroll), it->Offset + it->StartY - y, true);
			} else if (phase == Contact::End && n.Clip.Contains(x, y)) {
				if (n.Spec.Type == Kind::TextField) { d.Select(index); d.PlaceCaret(x, y, false); }
				else d.Activate(index);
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
		m_Data->ScrollTo(i, offset, false);
		return true;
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
			if (surface.Width != d.Surface.Width) d.MeasureDirty = true;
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

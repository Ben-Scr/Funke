#define FUNKE_UI_BUILD
#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
#include "PathShape.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Funke::UI {
	namespace {
		constexpr uint32_t k_None = UINT32_MAX;
		constexpr size_t k_MaxWidgets = 1u << 20;
		constexpr uint32_t k_MaxDepth = 128;
		constexpr Rect k_DropdownArrow{ 0, 0, 12, 8 };
		constexpr float k_ArrowInset = 3;
		constexpr float k_ArrowSpace = k_ArrowInset + k_DropdownArrow.Width + 7;

		float Unit(float x) { return std::clamp(x, 0.f, 1.f); }
		bool Control(Kind type) {
			return type == Kind::Button || type == Kind::Slider || type == Kind::Toggle || type == Kind::TextField || type == Kind::Dropdown
				|| type == Kind::Checkbox || type == Kind::Radio || type == Kind::Segmented || type == Kind::Tabs || type == Kind::Link;
		}
		// Controls drawn as a surface with the theme's corners, border and minimum size; links stay bare text.
		bool Boxed(Kind type) { return Control(type) && type != Kind::Link; }
		// Choice controls whose newline-separated label holds the options and whose value is the selected index.
		bool HasChoices(Kind type) { return type == Kind::Dropdown || type == Kind::Segmented || type == Kind::Tabs; }
		bool Segments(Kind type) { return type == Kind::Segmented || type == Kind::Tabs; }
		// Black or white, whichever reads better on the given color.
		uint32_t Contrast(uint32_t rgba) {
			const float luma = .299f * (rgba >> 24) + .587f * ((rgba >> 16) & 255) + .114f * ((rgba >> 8) & 255);
			return luma > 150 ? 0x10141bffu : 0xffffffffu;
		}
		// A rotation around a pivot, composed down the tree: x' = A x + B y + E, y' = C x + D y + F.
		struct Affine {
			float A = 1, B = 0, C = 0, D = 1, E = 0, F = 0;
			bool Identity() const { return A == 1 && B == 0 && C == 0 && D == 1 && E == 0 && F == 0; }
			void Apply(float& x, float& y) const {
				const float px = x;
				x = A * px + B * y + E;
				y = C * px + D * y + F;
			}
			// Inverse of a rigid transform: rotate back by the transpose.
			void Unapply(float& x, float& y) const {
				const float dx = x - E, dy = y - F;
				x = A * dx + C * dy;
				y = B * dx + D * dy;
			}
			Affine Then(const Affine& inner) const {
				return { A * inner.A + B * inner.C, A * inner.B + B * inner.D, C * inner.A + D * inner.C, C * inner.B + D * inner.D,
					A * inner.E + B * inner.F + E, C * inner.E + D * inner.F + F };
			}
			static Affine Turn(float degrees, float cx, float cy) {
				const float r = degrees * 3.14159265f / 180.f, c = std::cos(r), s = std::sin(r);
				return { c, -s, s, c, cx - c * cx + s * cy, cy - s * cx - c * cy };
			}
		};
		bool Valid(const Widget& w, size_t bytes) {
			auto size = [](float x) { return x == -1 || (x >= 0 && x <= 1e7f); };
			return w.Id && w.Type <= Kind::Path && !(w.Options & ~33554431u) && std::abs(w.CaretBlink) <= 60 && (!(w.Options & Multiline) || w.Type == Kind::TextField)
				&& (w.Type != Kind::Grid || (w.Columns && w.Columns <= 1024))
				&& w.RowHeight >= 0 && w.RowHeight <= 1e7f
				&& w.NameOffset <= bytes && w.NameLength <= bytes - w.NameOffset
				&& (!(w.Options & Horizontal) || w.Type == Kind::Scroll || w.Type == Kind::Split)
				&& size(w.Width) && size(w.Height) && std::abs(w.X) <= 1e7f && std::abs(w.Y) <= 1e7f
				&& w.AlignX >= 0 && w.AlignX <= 1 && w.AlignY >= 0 && w.AlignY <= 1
				&& w.Padding >= 0 && w.Padding <= 1e6f && w.Gap >= 0 && w.Gap <= 1e6f
				&& w.Weight > 0 && w.Weight <= 1e6f && w.FontSize >= 0 && w.FontSize <= 4096
				&& w.Duration >= 0 && w.Duration <= 3600 && std::isfinite(w.Value)
				&& std::abs(w.Radius) <= 1e6f && std::abs(w.BorderWidth) <= 1e6f
				&& std::abs(w.GradientAngle) <= 1e6f && w.ShadowBlur >= 0 && w.ShadowBlur <= 1e4f
				&& std::abs(w.ShadowX) <= 1e6f && std::abs(w.ShadowY) <= 1e6f && w.Slice >= 0 && w.Slice <= 1e5f
				&& w.Fit <= ImageFit::Cover && w.Align <= TextAlign::Right && w.Overflow <= TextOverflow::Wrap
				&& w.Input <= InputType::Phone && !(w.Style & ~16383u) && ((w.Style & BlendMask) >> 6) <= 5
				&& (!(w.Style & PixelSnapImage) || w.Type == Kind::Image)
				&& std::abs(w.RadiusTopLeft) <= 1e6f && std::abs(w.RadiusTopRight) <= 1e6f && std::abs(w.RadiusBottomRight) <= 1e6f && std::abs(w.RadiusBottomLeft) <= 1e6f
				&& w.BorderDash >= 0 && w.BorderDash <= 1e6f && w.FilterBlur >= 0 && w.FilterBlur <= 1e4f
				&& w.Grayscale >= 0 && w.Grayscale <= 1 && w.Sepia >= 0 && w.Sepia <= 1 && w.Invert >= 0 && w.Invert <= 1
				&& w.Brightness >= -1 && w.Brightness <= 100 && w.Contrast >= -1 && w.Contrast <= 100 && w.Saturation >= -1 && w.Saturation <= 100
				&& std::abs(w.HueRotate) <= 1e6f && std::abs(w.BorderSweep) <= 100 && w.TextOutline >= 0 && w.TextOutline <= 256
				&& w.BackdropBlur >= 0 && w.BackdropBlur <= 1e4f && w.Refraction >= 0 && w.Refraction <= 1e4f
				&& w.HintOffset <= bytes && w.HintLength <= bytes - w.HintOffset
				&& w.MinWidth >= 0 && w.MinWidth <= 1e7f && w.MaxWidth >= 0 && w.MaxWidth <= 1e7f
				&& w.MinHeight >= 0 && w.MinHeight <= 1e7f && w.MaxHeight >= 0 && w.MaxHeight <= 1e7f
				&& w.Aspect >= 0 && w.Aspect <= 1e4f && w.WidthPercent >= 0 && w.WidthPercent <= 1000
				&& w.HeightPercent >= 0 && w.HeightPercent <= 1000
				&& w.TextOffset <= bytes && w.TextLength <= bytes - w.TextOffset;
		}
		// Corners of their own: zero takes `radius`, positive sets the corner, negative squares it. True when any is set.
		bool ResolveCorners(const Widget& w, float radius, float scale, float out[4]) {
			const float own[4] = { w.RadiusTopLeft, w.RadiusTopRight, w.RadiusBottomRight, w.RadiusBottomLeft };
			bool any = false;
			for (int k = 0; k < 4; ++k) {
				out[k] = own[k] > 0 ? own[k] * scale : own[k] < 0 ? 0.f : radius;
				any |= own[k] != 0;
			}
			return any;
		}
		// A rounded box with its own corners as path data, in units from its top left.
		std::string CornerPath(float w, float h, const float c[4]) {
			const float m = std::min(w, h) * .5f;
			const float tl = std::min(c[0], m), tr = std::min(c[1], m), br = std::min(c[2], m), bl = std::min(c[3], m);
			char text[400];
			std::snprintf(text, sizeof(text), "M%.3f 0H%.3fA%.3f %.3f 0 0 1 %.3f %.3fV%.3fA%.3f %.3f 0 0 1 %.3f %.3fH%.3fA%.3f %.3f 0 0 1 0 %.3fV%.3fA%.3f %.3f 0 0 1 %.3f 0Z",
				tl, w - tr, tr, tr, w, tr, h - br, br, br, w - br, h, bl, bl, bl, h - bl, tl, tl, tl, tl);
			return text;
		}
		// Filters as a 4x5 color matrix (RGBA rows, offset last), applied as brightness, contrast, saturation, grayscale,
		// sepia, hue rotation and inversion, like CSS filters in that order.
		using ColorMatrix = std::array<float, 20>;
		ColorMatrix Compose(const ColorMatrix& a, const ColorMatrix& b) {
			// Result applies b, then a.
			ColorMatrix r{};
			for (int i = 0; i < 4; ++i) {
				for (int j = 0; j < 4; ++j)
					for (int k = 0; k < 4; ++k) r[i * 5 + j] += a[i * 5 + k] * b[k * 5 + j];
				r[i * 5 + 4] = a[i * 5 + 4];
				for (int k = 0; k < 4; ++k) r[i * 5 + 4] += a[i * 5 + k] * b[k * 5 + 4];
			}
			return r;
		}
		ColorMatrix Rgb(const float m[9], float offset = 0) {
			return { m[0], m[1], m[2], 0, offset, m[3], m[4], m[5], 0, offset, m[6], m[7], m[8], 0, offset, 0, 0, 0, 1, 0 };
		}
		ColorMatrix FilterMatrix(const Widget& w) {
			const float id[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
			ColorMatrix m = Rgb(id);
			auto then = [&](const ColorMatrix& next) { m = Compose(next, m); };
			if (w.Brightness != 0) { const float k = 1 + w.Brightness; const float s[9] = { k, 0, 0, 0, k, 0, 0, 0, k }; then(Rgb(s)); }
			if (w.Contrast != 0) { const float k = 1 + w.Contrast; const float s[9] = { k, 0, 0, 0, k, 0, 0, 0, k }; then(Rgb(s, .5f * (1 - k))); }
			auto saturate = [&](float k) {
				const float r = .2126f, g = .7152f, b = .0722f;
				const float s[9] = { r + (1 - r) * k, g - g * k, b - b * k, r - r * k, g + (1 - g) * k, b - b * k, r - r * k, g - g * k, b + (1 - b) * k };
				return Rgb(s);
			};
			if (w.Saturation != 0) then(saturate(1 + w.Saturation));
			if (w.Grayscale > 0) then(saturate(1 - w.Grayscale));
			if (w.Sepia > 0) {
				const float a = w.Sepia;
				const float s[9] = { 1 - .607f * a, .769f * a, .189f * a, .349f * a, 1 - .314f * a, .168f * a, .272f * a, .534f * a, 1 - .869f * a };
				then(Rgb(s));
			}
			if (w.HueRotate != 0) {
				const float t = w.HueRotate * 3.14159265f / 180.f, c = std::cos(t), n = std::sin(t);
				const float s[9] = { .213f + c * .787f - n * .213f, .715f - c * .715f - n * .715f, .072f - c * .072f + n * .928f,
					.213f - c * .213f + n * .143f, .715f + c * .285f + n * .14f, .072f - c * .072f - n * .283f,
					.213f - c * .213f - n * .787f, .715f - c * .715f + n * .715f, .072f + c * .928f + n * .072f };
				then(Rgb(s));
			}
			if (w.Invert > 0) { const float k = 1 - 2 * w.Invert; const float s[9] = { k, 0, 0, 0, k, 0, 0, 0, k }; then(Rgb(s, w.Invert)); }
			return m;
		}
		bool Filtered(const Widget& w) {
			return w.FilterBlur > 0 || w.Grayscale > 0 || w.Sepia > 0 || w.Invert > 0 || w.Brightness != 0 || w.Contrast != 0
				|| w.Saturation != 0 || w.HueRotate != 0;
		}
		// Clamps to a minimum and, when positive, a maximum.
		float Limit(float value, float low, float high) { return std::max(low, high > 0 ? std::min(value, high) : value); }
		size_t CountChars(std::string_view text) {
			size_t count = 0;
			for (unsigned char ch : text) count += (ch & 0xc0) != 0x80;
			return count;
		}
		// Bytes of the first `chars` UTF-8 code points.
		size_t PrefixBytes(std::string_view text, size_t chars) {
			size_t i = 0;
			while (i < text.size() && chars) {
				++i;
				while (i < text.size() && (text[i] & 0xc0) == 0x80) ++i;
				--chars;
			}
			return i;
		}
		// Per-channel blend of two 0xRRGGBBAA colors, alpha included, so faint backgrounds also show the tint.
		uint32_t Mix(uint32_t from, uint32_t to, float t) {
			uint32_t out = 0;
			for (int shift = 24; shift >= 0; shift -= 8) {
				const float a = float((from >> shift) & 255), b = float((to >> shift) & 255);
				out |= uint32_t(a + (b - a) * t + .5f) << shift;
			}
			return out;
		}
		// A toggle draws as a pill switch: the accent track fades in and the knob slides across it.
		float SwitchInset(const Rect& track) { return std::max(2.f, track.Height * .12f); }
		float SwitchKnobX(const Rect& track, float value) {
			return track.X + SwitchInset(track) + (track.Width - track.Height) * value;
		}
		uint32_t SwitchFill(uint32_t rgba, float value) {
			return (rgba & ~255u) | uint32_t((rgba & 255) * std::clamp(value, 0.f, 1.f) + .5f);
		}
		// A slider draws a slim pill track and a round knob whose center travels between the track ends.
		float SliderKnob(const Rect& b) { return std::min(b.Height, b.Width); }
		// The track runs between the knob's centers at both ends, so the fill ends exactly under the knob's center and
		// reaches the track's end at full value; a see-through knob shows no unfilled stub.
		Rect SliderTrack(const Rect& b) {
			const float th = std::min(b.Height, std::max(4.f, b.Height * .32f)), knob = SliderKnob(b);
			return { b.X + knob * .5f, b.Y + (b.Height - th) * .5f, std::max(0.f, b.Width - knob), th };
		}
		float SliderFill(const Rect& b, float value) { return std::max(0.f, b.Width - SliderKnob(b)) * value; }
		// Liquid controls ease into and out of their held lens instead of snapping.
		bool LiquidPress(const Widget& w) {
			return (w.BackdropBlur > 0 || w.Refraction > 0)
				&& (w.Type == Kind::Toggle || w.Type == Kind::Slider || w.Type == Kind::Segmented || w.Type == Kind::Checkbox);
		}
		float SliderValue(const Rect& b, float x) {
			const float knob = SliderKnob(b), span = b.Width - knob;
			return span > 0 ? (x - b.X - knob * .5f) / span : 0.f;
		}
		Rect Intersect(Rect a, Rect b) {
			const float x = std::max(a.X, b.X), y = std::max(a.Y, b.Y);
			return { x, y, std::max(0.f, std::min(a.X + a.Width, b.X + b.Width) - x),
				std::max(0.f, std::min(a.Y + a.Height, b.Y + b.Height) - y) };
		}
		// A text line; field lines also keep their top, height and baseline (from the top), as rich lines differ in height.
		struct Line { int Start, End; float Top = 0, Height = 0, Base = 0; };
		struct FieldLayout {
			std::vector<Line> Lines;
			float Wrap = -1, Scroll = 0;
			// The wrap width the caret was last scrolled into view for.
			float Revealed = -1;
			int Row(int pos, bool trailing) const {
				auto it = std::upper_bound(Lines.begin(), Lines.end(), pos,
					[](int p, Line l) { return p < l.Start; });
				int row = std::max(0, int(it - Lines.begin()) - 1);
				if (trailing && row && Lines[row - 1].End == pos) --row;
				return row;
			}
			// The line at `y` from the first line's top, clamped to the first and last.
			int RowAt(float y) const {
				auto it = std::upper_bound(Lines.begin(), Lines.end(), y, [](float v, const Line& l) { return v < l.Top; });
				return std::clamp(int(it - Lines.begin()) - 1, 0, std::max(0, int(Lines.size()) - 1));
			}
			float Total() const { return Lines.empty() ? 0.f : Lines.back().Top + Lines.back().Height; }
		};
		// One character's style in a rich text, kept per byte of its text. Link and Image are 1-based indexes into the
		// text's links and images; an image is one U+FFFC character. Size is in canvas units (zero is the widget's).
		struct CharStyle {
			uint32_t Bits = 0, Color = 0, Mark = 0, Link = 0, Image = 0;
			float Size = 0;
			uint32_t Heading = 0;
			bool operator==(const CharStyle&) const = default;
		};
		// The "1. " in front of a numbered paragraph; its digits are kept in order by renumbering.
		constexpr uint32_t k_NumberBit = 1u << 16;
		constexpr float k_HeadingScale[4] = { 1.f, 1.8f, 1.45f, 1.2f };
		constexpr std::string_view k_Bullet = "\xe2\x80\xa2 ", k_ImageChar = "\xef\xbf\xbc";
		struct InlineImage {
			uint64_t Texture = 0;
			float Width = 0, Height = 0;
			// What screen readers and plain text say for it; empty images are left out.
			std::string Alt;
			bool operator==(const InlineImage&) const = default;
		};
		// Bidi classes of the minimal UAX #9 below: strong L, R and AL, numbers, number separators and terminators,
		// combining marks, white space and other neutrals.
		enum class BidiClass : uint8_t { L, R, AL, EN, AN, ES, ET, CS, NSM, WS, ON };
		uint32_t DecodeUtf8(std::string_view s, size_t& i) {
			const unsigned char lead = s[i];
			const size_t length = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
			uint32_t c = length == 1 ? lead : length == 2 ? lead & 0x1f : length == 3 ? lead & 0x0f : lead & 0x07;
			size_t k = 1;
			for (; k < length && i + k < s.size() && (s[i + k] & 0xc0) == 0x80; ++k) c = c << 6 | (s[i + k] & 0x3f);
			i += k;
			return c;
		}
		BidiClass Classify(uint32_t c) {
			if (c < 0x80) {
				if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return BidiClass::L;
				if (c >= '0' && c <= '9') return BidiClass::EN;
				if (c == ' ' || c == '\t') return BidiClass::WS;
				if (c == '+' || c == '-') return BidiClass::ES;
				if (c == '#' || c == '$' || c == '%') return BidiClass::ET;
				if (c == ',' || c == '.' || c == '/' || c == ':') return BidiClass::CS;
				return BidiClass::ON;
			}
			if (c == 0xa0) return BidiClass::CS;
			if ((c >= 0xa2 && c <= 0xa5) || c == 0xb0 || c == 0xb1 || (c >= 0x20a0 && c <= 0x20cf)) return BidiClass::ET;
			if (c < 0xc0 || c == 0xd7 || c == 0xf7) return BidiClass::ON;
			if (c >= 0x300 && c <= 0x36f) return BidiClass::NSM;
			if (c >= 0x591 && c <= 0x5c7 && c != 0x5be && c != 0x5c0 && c != 0x5c3 && c != 0x5c6) return BidiClass::NSM;
			if (c >= 0x590 && c <= 0x5ff) return BidiClass::R;
			if (c >= 0x660 && c <= 0x669) return BidiClass::AN;
			if (c == 0x66b || c == 0x66c) return BidiClass::AN;
			if (c >= 0x6f0 && c <= 0x6f9) return BidiClass::EN;
			if ((c >= 0x610 && c <= 0x61a) || (c >= 0x64b && c <= 0x65f) || c == 0x670 || (c >= 0x6d6 && c <= 0x6dc)
				|| (c >= 0x6df && c <= 0x6e4) || c == 0x6e7 || c == 0x6e8 || (c >= 0x6ea && c <= 0x6ed)) return BidiClass::NSM;
			if (c == 0x60c) return BidiClass::CS;
			if ((c >= 0x600 && c <= 0x6ff) || (c >= 0x700 && c <= 0x74f) || (c >= 0x750 && c <= 0x77f) || (c >= 0x8a0 && c <= 0x8ff)
				|| (c >= 0xfb50 && c <= 0xfdff) || (c >= 0xfe70 && c <= 0xfefe)) return BidiClass::AL;
			if ((c >= 0x7c0 && c <= 0x89f) || (c >= 0xfb1d && c <= 0xfb4f) || (c >= 0x10800 && c <= 0x10fff) || (c >= 0x1e800 && c <= 0x1efff))
				return BidiClass::R;
			if (c >= 0x2000 && c <= 0x200a) return BidiClass::WS;
			if (c == 0x200e) return BidiClass::L;
			if (c == 0x200f) return BidiClass::R;
			if ((c >= 0x2010 && c <= 0x2bff) || (c >= 0x3000 && c <= 0x303f) || c == 0xfffc || (c >= 0xfe30 && c <= 0xfe4f)
				|| (c >= 0xff01 && c <= 0xff20)) return BidiClass::ON;
			if (c >= 0x1f000 && c <= 0x1faff) return BidiClass::ON;
			return BidiClass::L;
		}
		// Whether the text has a right-to-left character, so a left-to-right line can skip the bidi pass.
		bool HasRightToLeft(std::string_view text) {
			for (size_t i = 0; i < text.size();) {
				if (static_cast<unsigned char>(text[i]) < 0xd6) { i += static_cast<unsigned char>(text[i]) < 0x80 ? 1 : 2; continue; }
				const auto type = Classify(DecodeUtf8(text, i));
				if (type == BidiClass::R || type == BidiClass::AL || type == BidiClass::AN) return true;
			}
			return false;
		}
		// Cursive joining type (Unicode ArabicShaping) of Arabic, Syriac and N'Ko: D joins on both sides, R only to the
		// letter before it, C causes joining (tatweel, ZWJ), T is transparent (marks), U never joins.
		enum class Joining : uint8_t { U, D, R, C, T };
		Joining JoiningOf(uint32_t c) {
			if (c < 0x0600) return c >= 0x0300 && c <= 0x036f ? Joining::T : Joining::U;
			if (c == 0x200d || c == 0x0640 || c == 0x07fa) return Joining::C;
			if ((c >= 0x0610 && c <= 0x061a) || (c >= 0x064b && c <= 0x065f) || c == 0x0670 || (c >= 0x06d6 && c <= 0x06dc)
				|| (c >= 0x06df && c <= 0x06e4) || c == 0x06e7 || c == 0x06e8 || (c >= 0x06ea && c <= 0x06ed) || c == 0x0711
				|| (c >= 0x0730 && c <= 0x074a) || (c >= 0x07eb && c <= 0x07f3) || c == 0x07fd || (c >= 0x08ca && c <= 0x08e1)
				|| (c >= 0x08e3 && c <= 0x08ff)) return Joining::T;
			auto in = [c](uint32_t a, uint32_t b) { return c >= a && c <= b; };
			if (in(0x0620, 0x06ff)) {
				if (in(0x0622, 0x0625) || c == 0x0627 || c == 0x0629 || in(0x062f, 0x0632) || c == 0x0648 || in(0x0671, 0x0673)
					|| in(0x0675, 0x0677) || in(0x0688, 0x0699) || c == 0x06c0 || in(0x06c3, 0x06cb) || c == 0x06cd || c == 0x06cf
					|| c == 0x06d2 || c == 0x06d3 || c == 0x06d5 || c == 0x06ee || c == 0x06ef) return Joining::R;
				if (c == 0x0620 || c == 0x0626 || c == 0x0628 || in(0x062a, 0x062e) || in(0x0633, 0x063f) || in(0x0641, 0x0647)
					|| c == 0x0649 || c == 0x064a || c == 0x066e || c == 0x066f || in(0x0678, 0x0687) || in(0x069a, 0x06bf)
					|| c == 0x06c1 || c == 0x06c2 || c == 0x06cc || c == 0x06ce || c == 0x06d0 || c == 0x06d1 || in(0x06fa, 0x06fc)
					|| c == 0x06ff) return Joining::D;
				return Joining::U;
			}
			if (in(0x0710, 0x074f)) {
				if (c == 0x0710 || in(0x0715, 0x0719) || c == 0x071e || c == 0x0728 || c == 0x072a || c == 0x072c || c == 0x072f
					|| c == 0x074d) return Joining::R;
				return in(0x0712, 0x072e) || c == 0x074e || c == 0x074f ? Joining::D : Joining::U;
			}
			if (in(0x0750, 0x077f)) {
				return in(0x0759, 0x075b) || c == 0x076b || c == 0x076c || c == 0x0771 || c == 0x0773 || c == 0x0774 || c == 0x0778
					|| c == 0x0779 ? Joining::R : Joining::D;
			}
			if (in(0x07ca, 0x07ea)) return Joining::D;
			if (in(0x08a0, 0x08c8)) {
				if (in(0x08aa, 0x08ac) || c == 0x08ae || c == 0x08b1 || c == 0x08b2 || c == 0x08b9) return Joining::R;
				return c == 0x08ad ? Joining::U : Joining::D;
			}
			return Joining::U;
		}
		// Whether the letters on both sides of byte `at` connect, marks skipped: a piece of text cut there is shaped with
		// a ZWJ on each side so the letters keep the forms they have in the whole word.
		bool JoinsAt(std::string_view text, int at) {
			if (at <= 0 || at >= int(text.size())) return false;
			if (static_cast<unsigned char>(text[size_t(at) - 1]) < 0x80 || static_cast<unsigned char>(text[size_t(at)]) < 0x80) return false;
			Joining before = Joining::U, after = Joining::U;
			for (int k = at; k > 0;) {
				int start = k - 1;
				while (start > 0 && (text[size_t(start)] & 0xc0) == 0x80) --start;
				size_t i = size_t(start);
				const Joining type = JoiningOf(DecodeUtf8(text, i));
				k = start;
				if (type != Joining::T) { before = type; break; }
			}
			for (size_t i = size_t(at); i < text.size();) {
				const Joining type = JoiningOf(DecodeUtf8(text, i));
				if (type != Joining::T) { after = type; break; }
			}
			return (before == Joining::D || before == Joining::C) && (after == Joining::D || after == Joining::R || after == Joining::C);
		}
		constexpr std::string_view k_Zwj = "\xE2\x80\x8D";
		// Embedding levels of one line's bytes [from, to) with base level 0 or 1, by a minimal Unicode Bidirectional
		// Algorithm: weak types W1-W7, neutrals N1-N2, implicit levels I1-I2 and trailing white space L1. Explicit
		// embeddings, isolates and bracket pairs are not resolved; text decides by its strong characters alone.
		void BidiLevels(std::string_view text, int from, int to, int base, std::vector<uint8_t>& levels) {
			struct Cp { BidiClass Type; int Start, End; };
			std::vector<Cp> cps;
			for (size_t i = size_t(from); i < size_t(to);) {
				const int start = int(i);
				const auto type = Classify(DecodeUtf8(text, i));
				cps.push_back({ type, start, std::min(int(i), to) });
			}
			const BidiClass sos = base ? BidiClass::R : BidiClass::L;
			// W1: marks take the type of what they sit on.
			for (size_t k = 0; k < cps.size(); ++k)
				if (cps[k].Type == BidiClass::NSM) cps[k].Type = k ? cps[k - 1].Type : sos;
			// W2, W3: European digits after Arabic letters are Arabic numbers; Arabic letters are R.
			BidiClass strong = sos;
			for (auto& cp : cps) {
				if (cp.Type == BidiClass::L || cp.Type == BidiClass::R || cp.Type == BidiClass::AL) strong = cp.Type;
				else if (cp.Type == BidiClass::EN && strong == BidiClass::AL) cp.Type = BidiClass::AN;
			}
			for (auto& cp : cps) if (cp.Type == BidiClass::AL) cp.Type = BidiClass::R;
			// W4: one separator between two numbers of a kind joins them.
			for (size_t k = 1; k + 1 < cps.size(); ++k) {
				const auto a = cps[k - 1].Type, b = cps[k + 1].Type;
				if (cps[k].Type == BidiClass::ES && a == BidiClass::EN && b == BidiClass::EN) cps[k].Type = BidiClass::EN;
				else if (cps[k].Type == BidiClass::CS && a == b && (a == BidiClass::EN || a == BidiClass::AN)) cps[k].Type = a;
			}
			// W5: terminators next to European digits are digits; W6: other separators are neutral.
			for (size_t k = 0; k < cps.size(); ++k) {
				if (cps[k].Type != BidiClass::ET) continue;
				size_t end = k;
				while (end < cps.size() && cps[end].Type == BidiClass::ET) ++end;
				const bool digit = (k && cps[k - 1].Type == BidiClass::EN) || (end < cps.size() && cps[end].Type == BidiClass::EN);
				for (size_t j = k; j < end; ++j) cps[j].Type = digit ? BidiClass::EN : BidiClass::ON;
				k = end - 1;
			}
			for (auto& cp : cps) if (cp.Type == BidiClass::ES || cp.Type == BidiClass::ET || cp.Type == BidiClass::CS) cp.Type = BidiClass::ON;
			// W7: European digits in left-to-right context are L.
			strong = sos;
			for (auto& cp : cps) {
				if (cp.Type == BidiClass::L || cp.Type == BidiClass::R) strong = cp.Type;
				else if (cp.Type == BidiClass::EN && strong == BidiClass::L) cp.Type = BidiClass::L;
			}
			// N1, N2: neutrals between two of one direction take it (numbers count as R), else the base direction.
			auto direction = [](BidiClass t) { return t == BidiClass::L ? BidiClass::L : BidiClass::R; };
			for (size_t k = 0; k < cps.size(); ++k) {
				if (cps[k].Type != BidiClass::WS && cps[k].Type != BidiClass::ON) continue;
				size_t end = k;
				while (end < cps.size() && (cps[end].Type == BidiClass::WS || cps[end].Type == BidiClass::ON)) ++end;
				const BidiClass before = k ? direction(cps[k - 1].Type) : sos, after = end < cps.size() ? direction(cps[end].Type) : sos;
				const BidiClass resolved = before == after ? before : sos;
				for (size_t j = k; j < end; ++j) cps[j].Type = resolved;
				k = end - 1;
			}
			levels.assign(size_t(to - from), uint8_t(base));
			for (size_t k = 0; k < cps.size(); ++k) {
				const auto t = cps[k].Type;
				uint8_t level;
				if (!base) level = t == BidiClass::R ? 1 : t == BidiClass::AN || t == BidiClass::EN ? 2 : 0;
				else level = t == BidiClass::L || t == BidiClass::AN || t == BidiClass::EN ? 2 : 1;
				for (int b = cps[k].Start; b < cps[k].End; ++b) levels[size_t(b - from)] = level;
			}
			// L1: white space at the end of the line goes back to the base level.
			for (int b = to; b > from && (text[size_t(b - 1)] == ' ' || text[size_t(b - 1)] == '\t'); --b) levels[size_t(b - 1 - from)] = uint8_t(base);
		}
		// A rich line in drawing order: runs of one bidi level, one size and no image (or one image), left to right. X
		// is from the line's left edge, Left is the line's left edge on the canvas.
		struct VisualRun { int Start, End; float X, Width; bool Rtl; };
		struct VisualLine {
			float Left = 0, Width = 0;
			bool Rtl = false;
			std::vector<VisualRun> Runs;
		};
		// A link's stretch of text: the bytes it covers and its 1-based link.
		struct LinkSpan { int Start, End; uint32_t Link; };
		float StyleSize(const CharStyle& s, float base) {
			return s.Size > 0 ? s.Size : s.Heading && s.Heading < 4 ? base * k_HeadingScale[s.Heading] : base;
		}
		bool StyleBoldFace(const CharStyle& s) { return (s.Bits & StyleBold) || s.Heading; }
		struct TextEdit {
			int At, Anchor, Caret;
			std::string Removed, Inserted;
			std::vector<CharStyle> RemovedStyles, InsertedStyles;
			// Undone and redone together with the edit before it (an edit group). The last edit of a group keeps the
			// selection the group ended with, for redo; -1 when it has none.
			bool Joined = false;
			int AfterAnchor = -1, AfterCaret = -1;
			size_t Bytes() const { return Removed.size() + Inserted.size(); }
		};
		struct RichState {
			std::vector<CharStyle> Styles;
			// Interned link targets and images; they only grow, so styles in the undo history keep their meaning.
			std::vector<std::string> Links;
			std::vector<InlineImage> Images;
			uint32_t InternLink(std::string_view url) {
				for (size_t k = 0; k < Links.size(); ++k) if (Links[k] == url) return uint32_t(k + 1);
				Links.emplace_back(url);
				return uint32_t(Links.size());
			}
			uint32_t InternImage(const InlineImage& image) {
				for (size_t k = 0; k < Images.size(); ++k) if (Images[k] == image) return uint32_t(k + 1);
				Images.push_back(image);
				return uint32_t(Images.size());
			}
			const InlineImage* ImageOf(const CharStyle& s) const { return s.Image && s.Image <= Images.size() ? &Images[s.Image - 1] : nullptr; }
			CharStyle At(int k) const { return k >= 0 && k < int(Styles.size()) ? Styles[k] : CharStyle{}; }
			// Styles toggled with no selection apply to text typed at TypingAt.
			CharStyle Typing;
			int TypingAt = -1;
			// The selection when the field lost focus, for toolbars that take focus.
			int SavedAnchor = -1, SavedCaret = -1;
			// GetText's markup and this paint's line markup; deque keeps earlier strings in place for the draws.
			mutable std::string Markup;
			mutable bool MarkupDirty = true;
			std::deque<std::string> Pieces;
			// What screen readers read for the text and for each link (images say their alt text), until the next
			// Semantics; deque keeps earlier names in place.
			mutable std::string Spoken;
			mutable std::deque<std::string> LinkNames;
			// Bytes [from, to) as read aloud: images become their alt text, or nothing without one.
			void Speak(std::string& out, std::string_view text, int from, int to) const {
				for (int at = from; at < to;) {
					const auto* image = ImageOf(At(at));
					if (image && std::string_view(text).substr(size_t(at), k_ImageChar.size()) == k_ImageChar) {
						out += image->Alt;
						at += int(k_ImageChar.size());
						continue;
					}
					out += text[size_t(at++)];
				}
			}
			void Replace(int at, int count, size_t inserted, const std::vector<CharStyle>* styles, CharStyle fill) {
				at = std::clamp(at, 0, int(Styles.size()));
				count = std::clamp(count, 0, int(Styles.size()) - at);
				Styles.erase(Styles.begin() + at, Styles.begin() + at + count);
				if (styles && styles->size() == inserted) Styles.insert(Styles.begin() + at, styles->begin(), styles->end());
				else Styles.insert(Styles.begin() + at, inserted, fill);
				MarkupDirty = true;
			}
		};
		// Escapes text for rich markup.
		static void AppendEscaped(std::string& out, std::string_view text) {
			for (char c : text) {
				if (c == '<') out += "&lt;";
				else if (c == '>') out += "&gt;";
				else if (c == '&') out += "&amp;";
				else out += c;
			}
		}
		static void AppendHex(std::string& out, uint32_t rgba) {
			char buffer[10];
			std::snprintf(buffer, sizeof(buffer), "#%08x", rgba);
			out += buffer;
		}
		static void AppendNumber(std::string& out, double value) {
			char buffer[32];
			std::snprintf(buffer, sizeof(buffer), "%g", value);
			out += buffer;
		}
		// A quoted attribute value inside a tag: quotes and the characters that would end the tag become entities.
		static void AppendAttribute(std::string& out, std::string_view value) {
			for (char c : value) {
				if (c == '"') out += "&quot;";
				else if (c == '<') out += "&lt;";
				else if (c == '>') out += "&gt;";
				else if (c == '&') out += "&amp;";
				else out += c;
			}
		}
		static std::string DecodeAttribute(std::string_view value) {
			std::string out;
			for (size_t k = 0; k < value.size(); ++k) {
				if (value[k] == '&') {
					const auto rest = value.substr(k);
					if (rest.starts_with("&quot;")) { out += '"'; k += 5; continue; }
					if (rest.starts_with("&lt;")) { out += '<'; k += 3; continue; }
					if (rest.starts_with("&gt;")) { out += '>'; k += 3; continue; }
					if (rest.starts_with("&amp;")) { out += '&'; k += 4; continue; }
				}
				out += value[k];
			}
			return out;
		}
		// A link target inside its tag: the characters that would end or break the tag are percent-encoded.
		static void AppendLinkTarget(std::string& out, std::string_view url) {
			for (char c : url) {
				if (c == '>') out += "%3E";
				else if (c == '<') out += "%3C";
				else if (c == '"') out += "%22";
				else out += c;
			}
		}
		// Markup for bytes [from, to) of a rich text with every tag, as GetText returns it. Headings and links stay open
		// across the runs they span; the other tags wrap each run.
		static void RichMarkup(std::string& out, std::string_view text, const RichState& rich, int from, int to) {
			uint32_t heading = 0, link = 0;
			auto closeLink = [&] { if (link) out += "</link>"; link = 0; };
			auto closeHeading = [&] {
				closeLink();
				if (heading) { out += "</h"; out += char('0' + heading); out += '>'; }
				heading = 0;
			};
			for (int at = from; at < to;) {
				const CharStyle style = rich.At(at);
				int end = at + 1;
				while (end < to && rich.At(end) == style) ++end;
				const auto piece = text.substr(at, end - at);
				at = end;
				// A list number is written as <li>; reading counts it again.
				if (style.Bits & k_NumberBit) { closeHeading(); out += "<li>"; continue; }
				const uint32_t level = style.Heading >= 1 && style.Heading <= 3 ? style.Heading : 0;
				const uint32_t target = style.Link && style.Link <= rich.Links.size() ? style.Link : 0;
				if (level != heading) {
					closeHeading();
					if (level) { out += "<h"; out += char('0' + level); out += '>'; }
					heading = level;
				}
				if (target != link) {
					closeLink();
					if (target) { out += "<link="; AppendLinkTarget(out, rich.Links[target - 1]); out += '>'; }
					link = target;
				}
				if (const auto* image = rich.ImageOf(style)) {
					for (size_t k = 0; k + k_ImageChar.size() <= piece.size(); k += k_ImageChar.size()) {
						out += "<img=";
						out += std::to_string(image->Texture);
						out += " w=";
						AppendNumber(out, image->Width);
						out += " h=";
						AppendNumber(out, image->Height);
						if (!image->Alt.empty()) {
							out += " alt=\"";
							AppendAttribute(out, image->Alt);
							out += '"';
						}
						out += '>';
					}
					continue;
				}
				if (style.Size > 0) { out += "<size="; AppendNumber(out, style.Size); out += '>'; }
				if (style.Bits & StyleBold) out += "<b>";
				if (style.Bits & StyleItalic) out += "<i>";
				if (style.Bits & StyleUnderline) out += "<u>";
				if (style.Bits & StyleStrike) out += "<s>";
				if (style.Color) { out += "<color="; AppendHex(out, style.Color); out += '>'; }
				if (style.Mark) { out += "<mark="; AppendHex(out, style.Mark); out += '>'; }
				AppendEscaped(out, piece);
				if (style.Mark) out += "</mark>";
				if (style.Color) out += "</color>";
				if (style.Bits & StyleStrike) out += "</s>";
				if (style.Bits & StyleUnderline) out += "</u>";
				if (style.Bits & StyleItalic) out += "</i>";
				if (style.Bits & StyleBold) out += "</b>";
				if (style.Size > 0) out += "</size>";
			}
			closeHeading();
		}
		// What the text renderer draws for bytes [from, to): bold (headings too), italic and the text color, where links
		// without a color of their own take `linkInk`. Images are left out; their callers draw them.
		static void FaceMarkup(std::string& out, std::string_view text, const RichState& rich, int from, int to, uint32_t linkInk) {
			for (int at = from; at < to;) {
				const CharStyle style = rich.At(at);
				int end = at + 1;
				while (end < to && rich.At(end) == style) ++end;
				if (!style.Image) {
					const bool bold = StyleBoldFace(style), italic = style.Bits & StyleItalic;
					const uint32_t color = style.Color ? style.Color : style.Link ? linkInk : 0;
					if (bold) out += "<b>";
					if (italic) out += "<i>";
					if (color) { out += "<color="; AppendHex(out, color); out += '>'; }
					AppendEscaped(out, text.substr(at, end - at));
					if (color) out += "</color>";
					if (italic) out += "</i>";
					if (bold) out += "</b>";
				}
				at = end;
			}
		}
		static bool ParseHexColor(std::string_view value, uint32_t& rgba) {
			if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
				value = value.substr(1, value.size() - 2);
			if ((value.size() != 7 && value.size() != 9) || value[0] != '#') return false;
			uint32_t v = 0;
			for (char c : value.substr(1)) {
				const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
				if (digit < 0) return false;
				v = v << 4 | uint32_t(digit);
			}
			rgba = value.size() == 7 ? v << 8 | 255 : v;
			return true;
		}
		static bool ParseFloat(std::string_view value, float low, float high, float& out) {
			if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
				value = value.substr(1, value.size() - 2);
			if (value.empty() || value.size() > 24) return false;
			char buffer[32];
			value.copy(buffer, value.size());
			buffer[value.size()] = 0;
			char* end = nullptr;
			const float v = std::strtof(buffer, &end);
			if (end != buffer + value.size() || !std::isfinite(v) || v < low || v > high) return false;
			out = v;
			return true;
		}
		// <img=texture w=24 h=24 alt="Map">: the texture's asset UUID, then its size in canvas units (each defaults to
		// the other, both to 24) and the text screen readers say for it, quoted, with &quot; &lt; &gt; &amp; inside.
		static bool ParseImage(std::string_view value, InlineImage& image) {
			image = {};
			size_t at = 0;
			bool first = true, width = false, height = false;
			while (at < value.size()) {
				while (at < value.size() && value[at] == ' ') ++at;
				if (!first && value.substr(at).starts_with("alt=")) {
					const char quote = at + 4 < value.size() ? value[at + 4] : 0;
					if (quote != '"' && quote != '\'') return false;
					const size_t close = value.find(quote, at + 5);
					if (close == value.npos) return false;
					image.Alt = DecodeAttribute(value.substr(at + 5, close - at - 5));
					at = close + 1;
					continue;
				}
				size_t end = value.find(' ', at);
				if (end == value.npos) end = value.size();
				const auto token = value.substr(at, end - at);
				at = end;
				if (token.empty()) continue;
				if (first) {
					first = false;
					uint64_t id = 0;
					for (char c : token) {
						if (c < '0' || c > '9' || id > (UINT64_MAX - 9) / 10) return false;
						id = id * 10 + uint64_t(c - '0');
					}
					image.Texture = id;
				} else if (token.starts_with("w=")) width = ParseFloat(token.substr(2), 1, 4096, image.Width);
				else if (token.starts_with("h=")) height = ParseFloat(token.substr(2), 1, 4096, image.Height);
				else return false;
			}
			if (!image.Texture) return false;
			if (!width) image.Width = height ? image.Height : 24.f;
			if (!height) image.Height = image.Width;
			return true;
		}
		static std::string DecodeLinkTarget(std::string_view value) {
			if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
				value = value.substr(1, value.size() - 2);
			std::string url;
			for (size_t k = 0; k < value.size(); ++k) {
				if (value[k] == '%' && k + 2 < value.size()) {
					const auto code = value.substr(k + 1, 2);
					if (code == "3E" || code == "3e") { url += '>'; k += 2; continue; }
					if (code == "3C" || code == "3c") { url += '<'; k += 2; continue; }
					if (code == "22") { url += '"'; k += 2; continue; }
				}
				url += value[k];
			}
			return url;
		}
		// Plain text and per-byte styles from markup; unknown or unbalanced tags stay as text. <li> at the start of a
		// paragraph and <img=...> are single tags without an end; list numbers are counted afterwards (Renumber).
		static void ParseMarkup(std::string_view markup, std::string& text, RichState& rich) {
			auto& styles = rich.Styles;
			text.clear();
			styles.clear();
			rich.Links.clear();
			rich.Images.clear();
			struct Scope { std::string_view Name; CharStyle Previous; };
			std::vector<Scope> stack;
			CharStyle style;
			for (size_t i = 0; i < markup.size();) {
				if (markup[i] == '<') {
					// Link targets and image alt texts can be long; other tags are short.
					const bool longTag = markup.substr(i + 1, 5) == "link=" || markup.substr(i + 1, 4) == "img=";
					const size_t length = markup.substr(i, longTag ? 4096 : 64).find('>');
					if (length != std::string_view::npos) {
						const auto tag = markup.substr(i + 1, length - 1);
						bool accepted = false;
						if (tag.starts_with('/')) {
							if (!stack.empty() && tag.substr(1) == stack.back().Name) {
								style = stack.back().Previous;
								stack.pop_back();
								accepted = true;
							}
						} else if (tag == "li") {
							if (text.empty() || text.back() == '\n') {
								CharStyle number{};
								number.Bits = k_NumberBit;
								text += "1. ";
								styles.insert(styles.end(), 3, number);
								accepted = true;
							}
						} else if (tag.starts_with("img=")) {
							InlineImage image;
							if (ParseImage(tag.substr(4), image)) {
								// An image keeps only what its markup can say: its link and heading.
								CharStyle at{};
								at.Link = style.Link;
								at.Heading = style.Heading;
								at.Image = rich.InternImage(image);
								text += k_ImageChar;
								styles.insert(styles.end(), k_ImageChar.size(), at);
								accepted = true;
							}
						} else if (stack.size() < 64) {
							CharStyle next = style;
							const size_t equals = tag.find('=');
							const auto name = tag.substr(0, equals);
							const auto value = equals == std::string_view::npos ? std::string_view{} : tag.substr(equals + 1);
							if (tag == "b") { next.Bits |= StyleBold; accepted = true; }
							else if (tag == "i") { next.Bits |= StyleItalic; accepted = true; }
							else if (tag == "u") { next.Bits |= StyleUnderline; accepted = true; }
							else if (tag == "s") { next.Bits |= StyleStrike; accepted = true; }
							else if (tag == "h1" || tag == "h2" || tag == "h3") { next.Heading = uint32_t(tag[1] - '0'); accepted = true; }
							else if (name == "color") accepted = ParseHexColor(value, next.Color);
							else if (name == "mark") accepted = ParseHexColor(value, next.Mark);
							else if (name == "size") accepted = ParseFloat(value, 1, 1024, next.Size);
							else if (name == "link" && !value.empty()) { next.Link = rich.InternLink(DecodeLinkTarget(value)); accepted = true; }
							if (accepted) { stack.push_back({ name, style }); style = next; }
						}
						if (accepted) { i += length + 1; continue; }
					}
				}
				std::string_view piece = markup.substr(i, 1);
				size_t advance = 1;
				if (markup.substr(i, 4) == "&lt;") { piece = "<"; advance = 4; }
				else if (markup.substr(i, 4) == "&gt;") { piece = ">"; advance = 4; }
				else if (markup.substr(i, 5) == "&amp;") { piece = "&"; advance = 5; }
				text += piece;
				// A heading ends with its paragraph: line breaks keep body size, so an empty line after it is not tall.
				CharStyle at = style;
				if (piece == "\n") at.Heading = 0;
				styles.push_back(at);
				i += advance;
			}
		}
		// The bytes of a numbered paragraph's "1. " that starts at `p`.
		static size_t NumberLength(const RichState& rich, std::string_view text, size_t p) {
			size_t q = p;
			while (q < text.size() && text[q] != '\n' && (rich.At(int(q)).Bits & k_NumberBit)) ++q;
			return q - p;
		}
		// Counts numbered paragraphs again into `out`: each run of them counts from one, and number characters left
		// inside a paragraph (after its line break was deleted) go away. `positions` follow the text; false when
		// nothing changes.
		static bool Renumber(std::string_view text, const RichState& rich, std::string& out, std::vector<CharStyle>& styles,
			std::span<int> positions) {
			bool any = false;
			for (const auto& s : rich.Styles) if (s.Bits & k_NumberBit) { any = true; break; }
			if (!any) return false;
			out.clear();
			styles.clear();
			std::vector<int> map(text.size() + 1);
			CharStyle number{};
			number.Bits = k_NumberBit;
			int count = 0;
			for (size_t p = 0;;) {
				size_t next = text.find('\n', p);
				if (next == text.npos) next = text.size();
				const size_t q = p + NumberLength(rich, text, p);
				if (q > p) {
					const std::string want = std::to_string(++count) + ". ";
					map[p] = int(out.size());
					out += want;
					styles.insert(styles.end(), want.size(), number);
					for (size_t k = p + 1; k < q; ++k) map[k] = int(out.size());
				} else count = 0;
				for (size_t k = q; k < next; ++k) {
					map[k] = int(out.size());
					if (rich.At(int(k)).Bits & k_NumberBit) continue;
					out += text[k];
					styles.push_back(rich.At(int(k)));
				}
				map[next] = int(out.size());
				if (next == text.size()) break;
				out += '\n';
				styles.push_back(rich.At(int(next)));
				p = next + 1;
			}
			if (out == text && styles == rich.Styles) return false;
			for (int& pos : positions) if (pos >= 0 && pos <= int(text.size())) pos = map[pos];
			return true;
		}
		struct TextHistory {
			std::deque<TextEdit> Edits;
			size_t Cursor = 0, Bytes = 0;
			// Counts recorded edits, so a caller can tell whether its edit is the last one.
			size_t Pushes = 0;
			// Undo steps held (edits that are not Joined to the one before).
			size_t Steps = 0;
			// An open edit group: its nesting depth, how many of the held edits belong to it, and the selection from
			// before it (-1 when it continues an earlier edit, which keeps its own).
			int Depth = 0, GroupAnchor = -1, GroupCaret = -1;
			size_t Open = 0;
			void Clear() {
				Edits.clear();
				Cursor = Bytes = Steps = Open = 0;
			}
			void Record(int at, int anchor, int caret, std::string_view removed, const std::string& inserted,
				std::vector<CharStyle> removedStyles = {}, std::vector<CharStyle> insertedStyles = {}) {
				constexpr size_t budget = 1024 * 1024;
				while (Edits.size() > Cursor) {
					Bytes -= Edits.back().Bytes();
					if (!Edits.back().Joined) --Steps;
					Edits.pop_back();
				}
				Open = std::min(Open, Edits.size());
				const size_t cost = removed.size() + inserted.size();
				// Too big to keep: the older edits could no longer be undone past it either.
				if (cost > budget) { Clear(); ++Pushes; return; }
				const bool joined = Depth > 0 && Open > 0;
				if (Depth > 0 && !joined && GroupAnchor >= 0) { anchor = GroupAnchor; caret = GroupCaret; }
				// Whole steps leave from the front; never the open group.
				while (Edits.size() > Open && ((!joined && Steps >= 128) || Bytes + cost > budget)) {
					do {
						Bytes -= Edits.front().Bytes();
						if (!Edits.front().Joined) --Steps;
						Edits.pop_front();
					} while (Edits.size() > Open && Edits.front().Joined);
				}
				TextEdit edit{ at, anchor, caret, std::string(removed), inserted, std::move(removedStyles), std::move(insertedStyles) };
				edit.Joined = joined;
				Edits.push_back(std::move(edit));
				Bytes += cost;
				if (!joined) ++Steps;
				if (Depth > 0) ++Open;
				++Pushes;
				Cursor = Edits.size();
			}
		};
		// Widget keys to node indexes, probed linearly in one flat array: a rebuild fills it once per widget, and a
		// node-based map's allocations dominated that.
		class KeyIndex {
			struct Entry { Key Id = 0; uint32_t At = 0; };
			std::vector<Entry> m_Entries;
			size_t m_Count = 0;
			int m_Shift = 64;
			size_t Home(Key id) const { return size_t((id * 0x9e3779b97f4a7c15ull) >> m_Shift); }
			void Resize(size_t capacity) {
				std::vector<Entry> old(capacity);
				old.swap(m_Entries);
				m_Shift = 64 - std::countr_zero(capacity);
				m_Count = 0;
				for (const auto& e : old) if (e.Id) Add(e.Id, e.At);
			}
		public:
			// Empties the index with room for `count` keys.
			void Reset(size_t count) {
				const size_t capacity = std::bit_ceil(std::max<size_t>(16, count * 2));
				if (m_Entries.size() < capacity || m_Entries.size() > capacity * 8) {
					m_Entries.assign(capacity, {});
					m_Shift = 64 - std::countr_zero(capacity);
				} else std::fill(m_Entries.begin(), m_Entries.end(), Entry{});
				m_Count = 0;
			}
			uint32_t Get(Key id) const {
				if (m_Entries.empty() || !id) return UINT32_MAX;
				for (size_t i = Home(id);; i = (i + 1) & (m_Entries.size() - 1)) {
					if (m_Entries[i].Id == id) return m_Entries[i].At;
					if (!m_Entries[i].Id) return UINT32_MAX;
				}
			}
			// The index the key already has, or UINT32_MAX when it was added.
			uint32_t Add(Key id, uint32_t at) {
				if ((m_Count + 1) * 2 > m_Entries.size()) Resize(std::max<size_t>(16, m_Entries.size() * 2));
				for (size_t i = Home(id);; i = (i + 1) & (m_Entries.size() - 1)) {
					if (m_Entries[i].Id == id) return m_Entries[i].At;
					if (m_Entries[i].Id) continue;
					m_Entries[i] = { id, at };
					++m_Count;
					return UINT32_MAX;
				}
			}
			void Remove(Key id) {
				if (m_Entries.empty() || !id) return;
				const size_t mask = m_Entries.size() - 1;
				size_t hole = Home(id);
				while (m_Entries[hole].Id != id) {
					if (!m_Entries[hole].Id) return;
					hole = (hole + 1) & mask;
				}
				// Later entries of the run move up unless that would put them before their home slot.
				for (size_t i = (hole + 1) & mask; m_Entries[i].Id; i = (i + 1) & mask) {
					if (((i - Home(m_Entries[i].Id)) & mask) < ((i - hole) & mask)) continue;
					m_Entries[hole] = m_Entries[i];
					hole = i;
				}
				m_Entries[hole] = {};
				--m_Count;
			}
			void Swap(KeyIndex& other) {
				m_Entries.swap(other.m_Entries);
				std::swap(m_Count, other.m_Count);
				std::swap(m_Shift, other.m_Shift);
			}
		};
		struct Node {
			Node() = default;
			explicit Node(const Widget& spec) : Spec(spec) {}
			Widget Spec;
			std::string Label, Name, Hint;
			// What few widgets have. A rebuild writes every node, so it stays out of them.
			struct Extras {
				// Password bullets and ellipsized labels; their draws point into these until the next paint.
				std::string Masked, Shown;
				// A Split's dragged child lengths in visible-child order; empty until a divider moves (Weight applies).
				std::vector<float> Shares;
				// This box's own corners as path data, for children clipped to them.
				std::string CornerPath;
				// Kind::Path: bounds of the shape in path units, parsed from PathSource (the label they were read from).
				std::string PathSource;
				bool PathParsed = false, PathOk = false;
				float PathMinX = 0, PathMinY = 0, PathMaxX = 0, PathMaxY = 0;
			};
			mutable std::unique_ptr<Extras> Rare;
			Extras& More() const {
				if (!Rare) Rare = std::make_unique<Extras>();
				return *Rare;
			}
			std::span<const float> Shares() const { return Rare ? std::span<const float>(Rare->Shares) : std::span<const float>(); }
			struct ChoiceList {
				std::vector<Line> Lines;
				std::vector<uint64_t> Icons;
				size_t size() const { return Lines.size(); }
				bool empty() const { return Lines.empty(); }
			};
			std::unique_ptr<ChoiceList> Choices;
			void ParseChoices() {
				if (!HasChoices(Spec.Type)) return;
				if (!Choices) Choices = std::make_unique<ChoiceList>();
				Choices->Lines.clear();
				Choices->Icons.clear();
				for (size_t start = 0; start < Label.size();) {
					const size_t newline = Label.find('\n', start);
					size_t end = newline == Label.npos ? Label.size() : newline;
					if (end > start && Label[end - 1] == '\r') --end;
					Choices->Lines.push_back({ int(start), int(end) });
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
				const auto line = Choices->Lines[index];
				return std::string_view(Label).substr(line.Start, line.End - line.Start);
			}
			std::unique_ptr<FieldLayout> Field;
			std::unique_ptr<TextHistory> History;
			std::unique_ptr<RichState> Rich;
			bool Across() const { return Spec.Options & Horizontal; }
			float Axis(float x, float y) const { return Across() ? x : y; }
			float LineHeight() const { return Size * 1.3f; }
			// Seconds a value change animates. A switch that snapped would read as broken, so toggles slide by default;
			// checkboxes and radios fade their mark and segment pills slide.
			float ValueDuration(float transition) const {
				if (transition <= 0 && Spec.Type == Kind::Checkbox && LiquidPress(Spec)) return 0.f;
				if (Spec.Duration > 0) return Spec.Duration;
				switch (Spec.Type) {
				case Kind::Toggle: return .18f;
				case Kind::Checkbox: return LiquidPress(Spec) ? .24f : .12f;
				case Kind::Radio: return .12f;
				case Kind::Segmented: case Kind::Tabs: return .2f;
				default: return 0.f;
				}
			}
			bool IsDropdown() const { return Spec.Type == Kind::Dropdown; }
			Rect Bounds, Clip;
			Pose Transform;
			float Alpha = 1;
			uint32_t Parent = k_None, First = k_None, Last = k_None, Next = k_None, Depth = 0;
			uint32_t Fill = k_None, Thumb = k_None, LabelDraw = k_None;
			// A slider's focus ring follows its knob, so value patches move it too.
			uint32_t Ring = k_None;
			// Toggle switch geometry and the opaque fill color its value fades in.
			Rect Track;
			uint32_t FillColor = 0;
			float NaturalWidth = 0, NaturalHeight = 0, Size = 0;
			// The label's measured width at TextSize while TextEpoch is the document's MeasureEpoch; zero means none. It
			// moves to the widget's next node when its text and font stay, so layouts measure only what changed.
			float TextWidth = 0, TextSize = 0;
			uint32_t TextEpoch = 0;
			float Target = 0, Current = 0, Start = 0, Elapsed = 0;
			float Offset = 0, Limit = 0;
			// Seconds since a scroll view last moved: touch scrollbars show for a second after that.
			float BarAge = 10;
			uint32_t Ink = 0, Accent = 0;
			bool Disabled = false, Animating = false, Reflow = false;
			// Implicit transitions of Animated subtrees. Slide is the offset at the start of a move, easing to zero;
			// Before is the on-screen position before a submission, turned into a slide by the next layout.
			bool Animated = false, FlipPending = false;
			float BeforeX = 0, BeforeY = 0, SlideX = 0, SlideY = 0, SlideTime = -1, EnterTime = -1;
			// A Fold widget's height eases from FoldFrom to its content's (or to zero while FoldClosing, which holds back
			// its Hidden bit until the fold ends); FoldNatural is the content height its children lay out in.
			float FoldFrom = 0, FoldTime = -1, FoldNatural = 0;
			bool FoldClosing = false;
			// Hover and press feedback blend toward these targets instead of switching.
			float HoverMix = 0, PressMix = 0;
			bool HoverOn = false, PressOn = false, QueuedFade = false;
			// This node's own draw commands in the last paint, for exit ghosts.
			uint32_t CmdBegin = k_None, CmdEnd = k_None;
			// Rounded clip inherited from the nearest ClipChildren ancestor; zero radius means none.
			Rect ClipShape;
			float ClipRadius = 0;
			// Inherited RightToLeft.
			bool Rtl = false;
			// Rotation of this widget and its ancestors: Turn maps layout coordinates to the screen, TurnDegrees is
			// the total angle and TurnClip the unrotated clip of the outermost rotated ancestor's parent.
			Affine Turn;
			float TurnDegrees = 0;
			Rect TurnClip;
			bool Turned() const { return TurnDegrees != 0; }
			// The nearest ClipChildren ancestor that clips to a shape (a path, an image or corners of their own) instead of
			// a plain rounded box.
			uint32_t ClipOwner = UINT32_MAX;
			bool PathBounds() {
				Extras& path = More();
				if (!path.PathParsed || path.PathSource != Label) {
					PathShape::Outline outline;
					PathShape::Parse(Label, outline, .5f);
					path.PathOk = outline.HasBounds;
					path.PathMinX = outline.MinX; path.PathMinY = outline.MinY; path.PathMaxX = outline.MaxX; path.PathMaxY = outline.MaxY;
					path.PathSource = Label;
					path.PathParsed = true;
				}
				return path.PathOk;
			}
			// Path units to canvas units for this widget's Fit, inside box `b`.
			struct PathMap { float Scale = 1, X = 0, Y = 0; };
			PathMap MapPath(const Rect& b) {
				if (!PathBounds() || Spec.Fit == ImageFit::Stretch) return { 1, b.X, b.Y };
				const Extras& path = *Rare;
				const float w = path.PathMaxX - path.PathMinX, h = path.PathMaxY - path.PathMinY;
				float s = 1;
				if (w > 0 && h > 0) s = Spec.Fit == ImageFit::Contain ? std::min(b.Width / w, b.Height / h) : std::max(b.Width / w, b.Height / h);
				else if (w > 0) s = b.Width / w;
				else if (h > 0) s = b.Height / h;
				return { s, b.X + (b.Width - w * s) * .5f - path.PathMinX * s, b.Y + (b.Height - h * s) * .5f - path.PathMinY * s };
			}
			float PathStroke() const { return Spec.BorderWidth > 0 ? Spec.BorderWidth : 0.f; }
			// Canvas area the shape covers, its stroke included.
			Rect PathArea(const Rect& b) {
				if (!PathBounds()) return { b.X, b.Y, 0, 0 };
				const auto m = MapPath(b);
				const Extras& path = *Rare;
				const float reach = PathStroke() * .5f + 1;
				return { path.PathMinX * m.Scale + m.X - reach, path.PathMinY * m.Scale + m.Y - reach,
					(path.PathMaxX - path.PathMinX) * m.Scale + 2 * reach, (path.PathMaxY - path.PathMinY) * m.Scale + 2 * reach };
			}
		};
		// Ease-out cubic: transitions start fast and settle gently.
		float EaseOut(float t) {
			t = std::clamp(t, 0.f, 1.f);
			return 1 - (1 - t) * (1 - t) * (1 - t);
		}
		// A removed Animated subtree keeps its last draws, with owned text, and fades out over one transition.
		// The texts live on the heap so the draws' views stay valid when the ghost list grows and moves them.
		struct Ghost {
			std::vector<Draw> Draws;
			std::vector<std::unique_ptr<std::string>> Texts;
			float Time = 0;
		};
		static_assert(std::is_nothrow_move_constructible_v<Ghost>);
		// A rich text from markup: its plain text, styles, links, images and counted list numbers.
		void LoadRich(Node& n, std::string_view markup) {
			if (!n.Rich) n.Rich = std::make_unique<RichState>();
			const std::string source(markup);
			ParseMarkup(source, n.Label, *n.Rich);
			std::string out;
			std::vector<CharStyle> styles;
			if (Renumber(n.Label, *n.Rich, out, styles, {})) {
				n.Label = std::move(out);
				n.Rich->Styles = std::move(styles);
			}
			n.Rich->MarkupDirty = true;
		}
	}

	struct Document::Data {
		// One animation track; Mask holds the channels it still owns.
		struct Motion { Key Id; Pose From; Animation Track; float Time; uint32_t Mask; };
		struct Finger {
			int64_t Id; Key Press, Scroll; float Start, Offset; bool Moved = false; float X = 0, Y = 0;
			// Scroll velocity in canvas units per second, for the fling after release.
			float Velocity = 0, LastOffset = 0;
			double LastTime = 0;
		};
		std::vector<Motion> Motions;
		std::vector<Finger> Fingers;
		Measure MeasureRich = nullptr;
		CaretStep Step = nullptr;
		int Caret = 0, Anchor = 0;
		float Blink = 0, TextScroll = 0, ColumnX = -1;
		bool Trailing = false, Reveal = true;
		std::vector<Node> Nodes;
		// The nodes and index of the submission before; the next one builds in their memory.
		std::vector<Node> SpareNodes;
		KeyIndex Index, SpareIndex;
		// Changes with the measuring callbacks and fonts, which outdates every cached text width.
		uint32_t MeasureEpoch = 1;
		std::vector<DuplicateKey> Duplicates;
		std::vector<uint32_t> Visible, Interactive, Animations, TabOrder;
		std::vector<Draw> Commands;
		std::vector<Draw> ScratchDraws;
		std::vector<uint32_t> Fades, ChangedSpecs;
		// Widgets with filters whose subtree is still being painted.
		std::vector<uint32_t> FilterStack;
		std::vector<SemanticNode> Accessible;
		uint32_t Popup = k_None;
		int Highlight = 0, FirstChoice = 0, PressedChoice = -1;
		DragState Transfer;
		// Files dragged from the OS: the AcceptFiles widget they hover over and the latest drop's paths.
		Key FileTarget = 0;
		std::string DroppedPaths;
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
		uint32_t TooltipBackground = Palette.Surface, TooltipShadow = Palette.Scrim;
		Measure MeasureText = nullptr;
		// Widgets with their own font measure through this; ActiveFont is the font of the node being measured.
		FontMeasure MeasureFont = nullptr;
		mutable uint64_t ActiveFont = 0;
		// The rich field being measured: Width measures its text with the styles of the measured bytes.
		mutable const Node* RichNode = nullptr;
		// The pointer at the latest Update; negative when there is none.
		float PointerX = -1, PointerY = -1;
		mutable std::string RichScratch;
		// The link of the focused rich text that has keyboard focus, 1-based in its LinkSpans; zero is the widget itself.
		int FocusLink = 0;
		// Screen-reader nodes of links from the latest Semantics: their key, widget and 0-based span.
		struct LinkTarget { Key Id, Owner; int Span; };
		std::vector<LinkTarget> LinkTargets;
		mutable std::vector<LinkSpan> SpanScratch;
		mutable std::vector<uint8_t> LevelScratch;
		mutable VisualLine LineScratch;
		void UseFont(const Node& n) const {
			ActiveFont = n.Spec.Font;
			RichNode = n.Rich && !(n.Spec.Options & Password) ? &n : nullptr;
		}
		uint64_t FontMeasureRevision = 0;
		uint64_t FontRevision = 0;
		Rect Surface;
		Insets Safe;
		uint32_t Hover = k_None, Press = k_None, Focus = k_None, Drag = k_None;
		float DragStart = 0, DragOffset = 0;
		bool CompleteBounds = false;
		bool Dragging = false, LayoutDirty = true, PaintDirty = true, MeasureDirty = true;
		std::vector<Ghost> Ghosts;
		// Set while any node enters or slides, has a move pending, or blends its hover or press color.
		bool Transiting = false, FlipsPending = false, Fading = false, Folding = false;
		float FoldSeconds() const { return std::min(Palette.Transition, .2f); }
		// The height a Fold widget takes in its parent's layout this frame, for a content height of `natural`.
		float Folded(Node& n, float natural) const {
			n.FoldNatural = natural;
			if (n.FoldTime < 0 || FoldSeconds() <= 0) return natural;
			return std::max(0.f, std::lerp(n.FoldFrom, n.FoldClosing ? 0.f : natural, EaseOut(n.FoldTime / FoldSeconds())));
		}
		// Some widget has a ZIndex: paint and input order follow it instead of tree order.
		bool HasZ = false, HasTransitions = false;
		// Z order only depends on the submitted tree. Layout changes which members participate.
		std::vector<uint32_t> ZOrder;
		std::vector<uint8_t> ZFlags;
		void ApplyZOrder() {
			if (ZOrder.empty()) {
				std::vector<uint32_t> stack;
				auto sort = [&](size_t first) {
					std::stable_sort(stack.begin() + first, stack.end(),
						[&](uint32_t a, uint32_t b) { return Nodes[a].Spec.ZIndex < Nodes[b].Spec.ZIndex; });
					std::reverse(stack.begin() + first, stack.end());
				};
				for (uint32_t i = 0; i < Nodes.size(); ++i) if (Nodes[i].Parent == k_None) stack.push_back(i);
				sort(0);
				while (!stack.empty()) {
					const auto i = stack.back();
					stack.pop_back();
					ZOrder.push_back(i);
					const size_t first = stack.size();
					for (auto c = Nodes[i].First; c != k_None; c = Nodes[c].Next) stack.push_back(c);
					if (stack.size() > first + 1) sort(first);
				}
			}
			ZFlags.assign(Nodes.size(), 0);
			for (auto i : Visible) ZFlags[i] = 1;
			for (auto i : Interactive) ZFlags[i] |= 2;
			Visible.clear();
			Interactive.clear();
			for (auto i : ZOrder) {
				if (ZFlags[i] & 1) Visible.push_back(i);
				if (ZFlags[i] & 2) Interactive.push_back(i);
			}
		}
		// Where drawing that reaches past a widget may go: shadows, grown knobs and focus rings. Only scroll views and
		// ClipChildren panels cut off their children's paint; plain rows, columns and stacks do not.
		Rect OverflowClip(const Node& n) const {
			for (auto j = n.Parent; j != k_None; j = Nodes[j].Parent)
				if (Nodes[j].Spec.Type == Kind::Scroll || (Nodes[j].Spec.Options & ClipChildren)) return ContentClip(Nodes[j]);
			return Surface;
		}
		// The topmost visible Modal or Popover; input and focus stay inside it.
		uint32_t ModalRoot = k_None;
		bool InsideModal(uint32_t i) const {
			if (ModalRoot == k_None) return true;
			for (auto j = i; j != k_None; j = Nodes[j].Parent) if (j == ModalRoot) return true;
			return false;
		}
		// Point tests in screen coordinates, undoing the rotation of turned widgets.
		void ToLayout(uint32_t i, float& x, float& y) const {
			if (Nodes[i].Turned()) Nodes[i].Turn.Unapply(x, y);
		}
		bool Hits(uint32_t i, float x, float y) const {
			const auto& n = Nodes[i];
			if (!n.Turned()) return n.Clip.Contains(x, y);
			if (!n.TurnClip.Contains(x, y)) return false;
			n.Turn.Unapply(x, y);
			return n.Clip.Contains(x, y);
		}
		// Tooltips show a widget's hint after the pointer rests on it, or while a finger holds it.
		uint32_t TipNode = k_None;
		float TipTime = 0;
		bool TipShown = false, TipTouch = false, TipBlocked = false;
		float TipX = -1, TipY = -1;
		std::vector<std::string_view> TipLines;
		uint32_t TipAt(float x, float y) const {
			for (auto it = Visible.rbegin(); it != Visible.rend(); ++it) {
				// An empty popup host is headless. Its visible children still take precedence over the widgets below it.
				if (!InsideModal(*it) || (Nodes[*it].Spec.Options & Headless) || Nodes[*it].Alpha <= 0 || !Hits(*it, x, y)) continue;
				for (auto j = *it; j != k_None; j = Nodes[j].Parent) {
					const auto& w = Nodes[j].Spec;
					// Text fields use Hint for placeholder text and gradients for intermediate color stops.
					if ((w.Options & Headless) || w.Type == Kind::TextField || Nodes[j].Hint.empty()) continue;
					if (w.BackgroundEnd && Nodes[j].Hint.find('#') != std::string::npos) continue;
					return j;
				}
				return k_None;
			}
			return k_None;
		}
		void TrackTip(float x, float y, bool touch) {
			const auto tip = x < 0 ? k_None : TipAt(x, y);
			TipX = x;
			TipY = y;
			if (tip == TipNode) return;
			if (TipShown) PaintDirty = true;
			TipNode = tip;
			TipTime = 0;
			TipShown = TipBlocked = false;
			TipTouch = touch;
		}
		void HideTip() {
			if (TipShown) PaintDirty = true;
			TipShown = false;
			TipBlocked = true;
		}
		// Menus opened with OpenMenu borrow the popup of dropdowns; their items live here.
		bool MenuOpen = false;
		std::string MenuText;
		std::vector<Line> MenuLines;
		std::vector<uint64_t> MenuIcons;
		float MenuX = 0, MenuY = 0;
		int MenuSelected = -1;
		int PopupCount() const { return MenuOpen ? int(MenuLines.size()) : int(Nodes[Popup].Choices->size()); }
		std::string_view PopupChoice(int j) const {
			if (!MenuOpen) return Nodes[Popup].Choice(j);
			if (j < 0 || j >= int(MenuLines.size())) return {};
			return std::string_view(MenuText).substr(MenuLines[j].Start, MenuLines[j].End - MenuLines[j].Start);
		}
		int PopupSelected() const { return MenuOpen ? MenuSelected : int(Nodes[Popup].Target); }
		bool Spinning = false;
		// A border sweep is painted: repaint every frame.
		bool Sweeping = false;
		// Like CSS :focus-visible: keys, gamepads and screen readers show the focus ring, pointers and touch hide it.
		bool FocusVisible = true;
		void ShowFocus(bool visible) {
			if (FocusVisible == visible) return;
			FocusVisible = visible;
			PaintDirty = true;
		}
		float LastX = -1, LastY = -1;
		// A divider of a Split being dragged by the mouse (finger -1) or a finger, and the one under the mouse.
		struct DividerDrag {
			Key Split = 0;
			int Handle = -1;
			int64_t Finger = 0;
			float Start = 0, A = 0, B = 0, Sign = 1;
		} SplitDrag;
		Key HoverSplit = 0;
		int HoverHandle = -1;
		std::unordered_map<Key, Cursor> Cursors;
		static float SplitGap(const Node& n) { return n.Spec.Gap > 0 ? n.Spec.Gap : 6.f; }
		static float SplitMin(const Node& child, bool row) {
			const float own = row ? child.Spec.MinWidth : child.Spec.MinHeight;
			return own > 0 ? own : 24.f;
		}
		// Visible children of a Split in order.
		void SplitChildren(const Node& n, std::vector<uint32_t>& out) const {
			out.clear();
			for (auto c = n.First; c != k_None; c = Nodes[c].Next)
				if (!(Nodes[c].Spec.Options & Hidden)) out.push_back(c);
		}
		std::vector<uint32_t> SplitScratch;
		// The gap between two neighbouring children, across the split's whole inner extent.
		Rect DividerRect(const Node& n, const Node& a, const Node& b) const {
			const bool row = n.Across();
			const Rect& ra = a.Bounds; const Rect& rb = b.Bounds;
			const float pad = n.Spec.Padding;
			if (row) {
				const bool aFirst = ra.X < rb.X;
				const float lo = aFirst ? ra.X + ra.Width : rb.X + rb.Width, hi = aFirst ? rb.X : ra.X;
				return { lo, n.Bounds.Y + pad, std::max(0.f, hi - lo), std::max(0.f, n.Bounds.Height - 2 * pad) };
			}
			const float lo = ra.Y + ra.Height, hi = rb.Y;
			return { n.Bounds.X + pad, lo, std::max(0.f, n.Bounds.Width - 2 * pad), std::max(0.f, hi - lo) };
		}
		// The divider under a point, grabbable a little wider than a thin gap.
		bool DividerAt(float x, float y, uint32_t& split, int& handle) {
			for (auto it = Visible.rbegin(); it != Visible.rend(); ++it) {
				const auto& n = Nodes[*it];
				// A ReadOnly split keeps its shares: its dividers take no drags.
				if (n.Spec.Type != Kind::Split || n.Disabled || (n.Spec.Options & ReadOnly) || n.Alpha <= 0 || !InsideModal(*it)) continue;
				float lx = x, ly = y;
				ToLayout(*it, lx, ly);
				if (!n.Clip.Contains(lx, ly)) continue;
				SplitChildren(n, SplitScratch);
				for (size_t k = 0; k + 1 < SplitScratch.size(); ++k) {
					Rect r = DividerRect(n, Nodes[SplitScratch[k]], Nodes[SplitScratch[k + 1]]);
					const bool row = n.Across();
					const float grow = std::max(0.f, 10.f - (row ? r.Width : r.Height)) * .5f;
					if (row) { r.X -= grow; r.Width += 2 * grow; } else { r.Y -= grow; r.Height += 2 * grow; }
					if (r.Contains(lx, ly) && !Covered(*it, x, y)) { split = *it; handle = int(k); return true; }
				}
			}
			return false;
		}
		// A widget that takes the pointer in front of the split and outside it, like a floating window, hides
		// its dividers there.
		bool Covered(uint32_t split, float x, float y) {
			for (auto it = Interactive.rbegin(); it != Interactive.rend(); ++it) {
				if (!InsideModal(*it) || !Hits(*it, x, y)) continue;
				// Inside the split, or one of its ancestors behind it.
				for (auto i = *it; i != k_None; i = Nodes[i].Parent)
					if (i == split) return false;
				for (auto i = split; i != k_None; i = Nodes[i].Parent)
					if (i == *it) return false;
				return true;
			}
			return false;
		}
		void BeginDivider(uint32_t split, int handle, float x, float y, int64_t finger) {
			auto& n = Nodes[split];
			SplitChildren(n, SplitScratch);
			const bool row = n.Across();
			// The first drag turns the weights into lengths, so later window resizes keep the proportions.
			auto& shares = n.More().Shares;
			if (shares.size() != SplitScratch.size()) {
				shares.clear();
				for (auto c : SplitScratch) shares.push_back(std::max(1.f, row ? Nodes[c].Bounds.Width : Nodes[c].Bounds.Height));
			}
			ToLayout(split, x, y);
			const auto& a = Nodes[SplitScratch[handle]].Bounds;
			const auto& b = Nodes[SplitScratch[handle + 1]].Bounds;
			SplitDrag = { n.Spec.Id, handle, finger, row ? x : y, shares[handle], shares[handle + 1],
				row && a.X > b.X ? -1.f : 1.f };
			Press = Drag = Candidate = k_None;
			HideTip();
			PaintDirty = true;
		}
		void MoveDivider(float x, float y) {
			const auto split = Find(SplitDrag.Split);
			if (split == k_None) { SplitDrag = {}; return; }
			auto& n = Nodes[split];
			SplitChildren(n, SplitScratch);
			auto& shares = n.More().Shares;
			if (SplitDrag.Handle + 1 >= int(SplitScratch.size()) || shares.size() != SplitScratch.size()) { SplitDrag = {}; return; }
			ToLayout(split, x, y);
			const bool row = n.Across();
			// Shares are lengths; scale the pointer's travel into them through the split's current length.
			float total = 0;
			for (float s : shares) total += s;
			const float gap = SplitGap(n), avail = std::max(1.f, (row ? n.Bounds.Width : n.Bounds.Height) - 2 * n.Spec.Padding
				- gap * float(SplitScratch.size() - 1));
			const float delta = ((row ? x : y) - SplitDrag.Start) * SplitDrag.Sign * total / avail;
			const float unit = total / avail;
			const float minA = SplitMin(Nodes[SplitScratch[SplitDrag.Handle]], row) * unit;
			const float minB = SplitMin(Nodes[SplitScratch[SplitDrag.Handle + 1]], row) * unit;
			const float pair = SplitDrag.A + SplitDrag.B;
			const float a = std::clamp(SplitDrag.A + delta, std::min(minA, pair * .5f), std::max(pair - minB, pair * .5f));
			if (a == shares[SplitDrag.Handle]) return;
			shares[SplitDrag.Handle] = a;
			shares[SplitDrag.Handle + 1] = pair - a;
			LayoutDirty = true;
			Emit(split, EventType::Change, float(SplitDrag.Handle));
		}
		void ArrangeSplit(uint32_t index, Rect inner) {
			auto& n = Nodes[index];
			std::vector<uint32_t> kids;
			SplitChildren(n, kids);
			if (kids.empty()) return;
			const bool row = n.Across();
			const float gap = SplitGap(n);
			const float avail = std::max(0.f, (row ? inner.Width : inner.Height) - gap * float(kids.size() - 1));
			const auto shares = n.Shares();
			const bool own = shares.size() == kids.size();
			std::vector<float> lengths(kids.size());
			float sum = 0;
			for (size_t k = 0; k < kids.size(); ++k) sum += lengths[k] = own ? shares[k] : std::max(Nodes[kids[k]].Spec.Weight, 1e-3f);
			for (auto& length : lengths) length = sum > 0 ? avail * length / sum : 0;
			// Minimum sizes come out of the largest neighbours.
			for (size_t k = 0; k < kids.size(); ++k) {
				float need = SplitMin(Nodes[kids[k]], row) - lengths[k];
				if (need <= 0) continue;
				for (size_t pass = 0; pass < kids.size() && need > 0; ++pass) {
					size_t donor = k;
					for (size_t j = 0; j < kids.size(); ++j)
						if (j != k && (donor == k || lengths[j] - SplitMin(Nodes[kids[j]], row) > lengths[donor] - SplitMin(Nodes[kids[donor]], row))) donor = j;
					const float spare = donor == k ? 0 : lengths[donor] - SplitMin(Nodes[kids[donor]], row);
					if (spare <= 0) break;
					const float take = std::min(spare, need);
					lengths[donor] -= take;
					lengths[k] += take;
					need -= take;
				}
			}
			float cursor = 0;
			for (size_t k = 0; k < kids.size(); ++k) {
				Rect slot = inner;
				if (row) { slot.X = n.Rtl ? inner.X + inner.Width - cursor - lengths[k] : inner.X + cursor; slot.Width = lengths[k]; }
				else { slot.Y = inner.Y + cursor; slot.Height = lengths[k]; }
				// Wrapping content was measured for the weights; the dragged width can differ.
				if (row && Nodes[kids[k]].Reflow) MeasureHeight(Nodes[kids[k]], slot.Width);
				Arrange(kids[k], slot, n.Clip, slot.Width, slot.Height);
				cursor += lengths[k] + gap;
			}
		}
		uint32_t Hit = k_None, WheelTarget = k_None;
		bool HitDirty = true;
		// The pointer is over the hovered toggle's switch or slider's knob, not just the widget: only they react to hover.
		bool HoverSwitch = false;
		// Segment of a Segmented or Tabs widget under the pointer and the one pressed; -1 is none. Only that segment
		// reacts, not the whole control.
		int HoverSegment = -1, PressSegment = -1;
		// The press began on the chosen segment: only then does the pill darken, not when a new choice slides in.
		bool PressOnChoice = false;

		// Scrollbars of Scroll widgets whose content overflows: on desktops a thin thumb at the end edge (the left edge
		// right to left) that widens under the mouse, drags and pages; on phones, or after touch input, a thinner one
		// shown only while the view moves, which takes no input.
#if defined(__ANDROID__) || defined(FNK_PLATFORM_ANDROID) || defined(FNK_PLATFORM_IOS)
		static constexpr bool k_TouchPlatform = true;
#else
		static constexpr bool k_TouchPlatform = false;
#endif
		bool TouchBars = k_TouchPlatform, BarsFading = false, BarArrows = false, FlatControls = false;
		Key BarHover = 0, BarDrag = 0;
		int BarStep = 0;
		double BarRepeat = 0;
		float BarGrab = 0;
		struct Bar {
			Rect Track, Thumb, Zone;
			bool Arrows = false;
			int StepAt(bool across, float x, float y) const {
				if (!Arrows) return 0;
				const float at = across ? x - Track.X : y - Track.Y;
				return at < 0 ? -1 : at >= (across ? Track.Width : Track.Height) ? 1 : 0;
			}
		};
		float BarWidth() const { return Palette.ScrollbarWidth > 0 ? Palette.ScrollbarWidth : 6.f; }
		bool ShowsBar(const Node& n) const {
			return n.Spec.Type == Kind::Scroll && !(n.Spec.Options & NoScrollbar) && n.Limit >= .5f && !n.Turned()
				&& n.Bounds.Width > 0 && n.Bounds.Height > 0;
		}
		// Reserve the entire hit strip, including the extra width on hover.
		float BarStrip() const { return BarWidth() + 3 + 2; }
		Rect ContentArea(const Node& n) const {
			Rect r = n.Bounds;
			if (ShowsBar(n)) {
				if (n.Across()) r.Height = std::max(0.f, r.Height - BarStrip());
				else {
					if (n.Rtl) r.X += BarStrip();
					r.Width = std::max(0.f, r.Width - BarStrip());
				}
			}
			return r;
		}
		Rect ContentClip(const Node& n) const {
			return ShowsBar(n) ? Intersect(n.Clip, ContentArea(n)) : n.Clip;
		}
		Bar BarOf(const Node& n, bool wide) const {
			const bool fixed = BarArrows && !TouchBars;
			const float width = TouchBars ? std::max(2.f, BarWidth() * .5f) : wide && !fixed ? BarWidth() + 3 : BarWidth();
			const Rect& b = n.Bounds;
			const bool across = n.Across();
			const float view = std::max(1.f, (across ? b.Width : b.Height) - 2 * n.Spec.Padding);
			Bar bar;
			const float zone = BarStrip();
			const float inset = fixed ? (zone - width) * .5f : 2.f;
			bar.Arrows = fixed && (across ? b.Width : b.Height) - 2 * inset > 4 * zone;
			const float end = inset + (bar.Arrows ? zone : 0);
			if (across) bar.Track = { b.X + end, b.Y + b.Height - inset - width, std::max(0.f, b.Width - 2 * end), width };
			else bar.Track = { n.Rtl ? b.X + inset : b.X + b.Width - inset - width, b.Y + end, width, std::max(0.f, b.Height - 2 * end) };
			const float track = across ? bar.Track.Width : bar.Track.Height;
			const float length = std::min(track, std::max(18.f, track * view / (view + n.Limit)));
			float start = (track - length) * std::clamp(n.Offset / n.Limit, 0.f, 1.f);
			if (across && n.Rtl) start = track - length - start;
			bar.Thumb = bar.Track;
			(across ? bar.Thumb.X : bar.Thumb.Y) += start;
			(across ? bar.Thumb.Width : bar.Thumb.Height) = length;
			// The mouse finds the bar in a strip as wide as the hovered bar, up to the edge.
			if (across) bar.Zone = { b.X, b.Y + b.Height - zone, b.Width, zone };
			else bar.Zone = { n.Rtl ? b.X : b.X + b.Width - zone, b.Y, zone, b.Height };
			return bar;
		}
		// The scroll view whose bar is under the pointer: the hit widget's own or an enclosing one's, so whatever lies
		// in front of the view keeps the pointer.
		uint32_t BarAt(float x, float y) const {
			if (TouchBars || x < 0) return k_None;
			for (auto i = Hit; i != k_None; i = Nodes[i].Parent) {
				const auto& n = Nodes[i];
				if (ShowsBar(n) && n.Alpha > 0 && !n.Disabled && n.Clip.Contains(x, y) && BarOf(n, true).Zone.Contains(x, y)) return i;
			}
			return k_None;
		}
		void StepBar(uint32_t i) {
			const auto& n = Nodes[i];
			const int direction = n.Across() && n.Rtl ? -BarStep : BarStep;
			ScrollTo(i, n.Offset + direction * n.Size * 3, true);
		}
		// Arrows step three lines, the thumb drags and the remaining track pages.
		void BeginBar(uint32_t i, float x, float y) {
			auto& n = Nodes[i];
			const Bar bar = BarOf(n, true);
			const bool across = n.Across();
			const float at = across ? x : y, lo = across ? bar.Thumb.X : bar.Thumb.Y;
			const float length = across ? bar.Thumb.Width : bar.Thumb.Height;
			Press = Drag = Candidate = k_None;
			Flings.clear();
			HideTip();
			PaintDirty = true;
			BarStep = bar.StepAt(across, x, y);
			if (BarStep) {
				BarDrag = n.Spec.Id;
				BarRepeat = Clock + .3;
				StepBar(i);
				return;
			}
			if (at >= lo && at < lo + length) { BarDrag = n.Spec.Id; BarGrab = at - lo; return; }
			const float view = (across ? n.Bounds.Width : n.Bounds.Height) - 2 * n.Spec.Padding;
			const bool back = (at < lo) != (across && n.Rtl);
			ScrollTo(i, n.Offset + (back ? -view : view), true);
		}
		void MoveBar(uint32_t i, float x, float y) {
			const auto& n = Nodes[i];
			const Bar bar = BarOf(n, true);
			const bool across = n.Across();
			const float track = across ? bar.Track.Width : bar.Track.Height, length = across ? bar.Thumb.Width : bar.Thumb.Height;
			if (track <= length) return;
			float start = (across ? x - bar.Track.X : y - bar.Track.Y) - BarGrab;
			if (across && n.Rtl) start = track - length - start;
			ScrollTo(i, start / (track - length) * n.Limit, true);
		}
		void PaintBar(uint32_t i) {
			const auto& n = Nodes[i];
			if (!ShowsBar(n)) return;
			float fade = 1;
			if (TouchBars) {
				if (n.BarAge >= 1) return;
				fade = n.BarAge < .7f ? 1.f : (1 - n.BarAge) / .3f;
			}
			const Key id = n.Spec.Id;
			const bool active = !TouchBars && (BarDrag == id || BarHover == id);
			const Bar bar = BarOf(n, active);
			const uint32_t idle = Palette.Scrollbar ? Palette.Scrollbar : (Palette.Foreground & ~255u) | 0x40u;
			const uint32_t lit = Palette.ScrollbarHover ? Palette.ScrollbarHover : (Palette.Foreground & ~255u) | 0x80u;
			const float round = std::min(bar.Track.Width, bar.Track.Height) * .5f;
			auto push = [&](Rect r, uint32_t rgba) {
				Draw d{ r, n.Clip, (rgba & ~255u) | uint32_t((rgba & 255) * n.Alpha * fade) };
				d.Radius = round;
				if (n.ClipRadius > 0) { d.Mask = n.ClipShape; d.MaskRadius = n.ClipRadius; }
				d.Owner = id;
				Commands.push_back(d);
			};
			const uint32_t hover = Mix(idle, lit, .5f);
			if (BarArrows && !TouchBars) {
				push(bar.Zone, Palette.Surface);
				Commands.back().Radius = BarStrip() * .5f;
				push(bar.Zone, Palette.Border);
				Commands.back().Radius = BarStrip() * .5f;
				Commands.back().Ring = .8f;
				if (bar.Arrows) {
					const bool across = n.Across();
					const float size = BarStrip() * .54f;
					const float offset = (BarStrip() + 2.5f) * .5f;
					for (int dir : { -1, 1 }) {
						const Rect& z = bar.Zone;
						const float x = z.X + (!across ? z.Width * .5f : dir < 0 ? offset : z.Width - offset);
						const float y = z.Y + (across ? z.Height * .5f : dir < 0 ? offset : z.Height - offset);
						const bool hot = BarHover == id && bar.StepAt(across, PointerX, PointerY) == dir;
						push({ x - size * .5f, y - size * .5f, size, size }, BarDrag == id && BarStep == dir ? lit : hot ? hover : idle);
						auto& arrow = Commands.back();
						arrow.Radius = 0;
						arrow.Path = true;
						arrow.View = { 0, 0, 10, 10 };
						arrow.Text = across ? (dir < 0 ? "M1.5 5L8.5 0V10Z" : "M8.5 5L1.5 10V0Z")
							: (dir < 0 ? "M5 1.5L10 8.5H0Z" : "M5 8.5L0 1.5H10Z");
					}
				}
			} else if (active) push(bar.Track, (idle & ~255u) | ((idle & 255) / 3));
			push(bar.Thumb, BarDrag == id ? lit : active ? (BarArrows ? hover : Mix(idle, lit, .6f)) : idle);
		}

		uint32_t Find(Key id) const {
			return Index.Get(id);
		}
		void Emit(uint32_t index, EventType type, float value = 0, Key related = 0, float x = 0, float y = 0) {
			const Key id = index == k_None ? 0 : Nodes[index].Spec.Id;
			if (Count && (type == EventType::Change || type == EventType::Scroll || type == EventType::PointerMove
				|| type == EventType::Pinch)) {
				auto& last = Events[(Head + Count - 1) % Events.size()];
				if (last.Id == id && last.Type == type && last.Related == related) {
					last.Value = value;
					last.X = x;
					last.Y = y;
					return;
				}
			}
			if (Count == Events.size()) {
				Head = (Head + 1) % Events.size();
				--Count;
				++Counters.DroppedEvents;
			}
			Events[(Head + Count++) % Events.size()] = { id, type, value, related, x, y };
		}
		// Pointer tracking for PointerEvents widgets, shared by the mouse (finger -1) and touches.
		struct PointerTrack {
			int64_t Finger;
			Key Id;
			float X, Y, StartX, StartY, VX = 0, VY = 0, PinchBase = 0;
			double Start, Last;
			bool Long = false, Claimed = false;
		};
		std::vector<PointerTrack> Pointers;
		double Clock = 0;
		void TrackPointer(int64_t finger, Contact phase, float x, float y) {
			const Key related = finger < 0 ? 0 : Key(finger);
			if (phase == Contact::Begin) {
				if (std::any_of(Pointers.begin(), Pointers.end(), [&](const PointerTrack& p) { return p.Finger == finger; })) return;
				uint32_t target = k_None;
				for (auto j = Interactive.rbegin(); j != Interactive.rend() && target == k_None; ++j)
					if (InsideModal(*j) && Hits(*j, x, y)) target = *j;
				// Every PointerEvents widget around the finger follows it, innermost first: a swipe row inside a
				// pull-to-refresh list both see the gesture, and the one that recognizes it claims it.
				for (; target != k_None; target = Nodes[target].Parent) {
					if (!(Nodes[target].Spec.Options & PointerEvents)) continue;
					PointerTrack track{ finger, Nodes[target].Spec.Id, x, y, x, y };
					track.Start = track.Last = Clock;
					for (auto& other : Pointers) {
						if (other.Id != track.Id) continue;
						// The second finger on a widget starts a pinch measured against this distance.
						track.PinchBase = other.PinchBase = std::max(1.f, std::hypot(x - other.X, y - other.Y));
					}
					Pointers.push_back(track);
					Emit(target, EventType::PointerDown, 0, related, x, y);
				}
				return;
			}
			for (size_t i = 0; i < Pointers.size();)
				if (Pointers[i].Finger != finger || !StepPointer(Pointers.begin() + i, phase, x, y, related)) ++i;
		}
		// Moves or ends one widget's track of a finger; true when the track is gone.
		bool StepPointer(std::vector<PointerTrack>::iterator it, Contact phase, float x, float y, Key related) {
			const auto index = Find(it->Id);
			if (index == k_None) { Pointers.erase(it); return true; }
			if (phase == Contact::Move) {
				if (x == it->X && y == it->Y) return false;
				const double dt = Clock - it->Last;
				if (dt > 1e-4) {
					// Smoothed so a single uneven frame does not decide a swipe.
					it->VX = it->VX * .5f + float((x - it->X) / dt) * .5f;
					it->VY = it->VY * .5f + float((y - it->Y) / dt) * .5f;
					it->Last = Clock;
				}
				it->X = x;
				it->Y = y;
				Emit(index, EventType::PointerMove, 0, related, x, y);
				for (const auto& other : Pointers) {
					if (&other == &*it || other.Id != it->Id || it->PinchBase <= 0) continue;
					Emit(index, EventType::Pinch, std::hypot(x - other.X, y - other.Y) / it->PinchBase, 0,
						(x + other.X) * .5f, (y + other.Y) * .5f);
				}
				return false;
			}
			Emit(index, EventType::PointerUp, 0, related, x, y);
			const float speed = std::hypot(it->VX, it->VY);
			if (phase == Contact::End && speed > 800 && std::hypot(x - it->StartX, y - it->StartY) > 40 && Clock - it->Last < .1)
				Emit(index, EventType::Swipe, speed, related, it->VX, it->VY);
			const Key id = it->Id;
			Pointers.erase(it);
			for (auto& other : Pointers) if (other.Id == id) other.PinchBase = 0;
			return true;
		}
		// Released drag-scrolls keep moving and slow down with friction.
		struct Fling { Key Id; float Velocity; };
		std::vector<Fling> Flings;
		float DragVelocity = 0, DragLastOffset = 0;
		double DragLastTime = 0;
		void StartFling(uint32_t scroll, float velocity) {
			if (scroll == k_None || std::abs(velocity) < 80) return;
			const Key id = Nodes[scroll].Spec.Id;
			std::erase_if(Flings, [&](const Fling& f) { return f.Id == id; });
			Flings.push_back({ id, std::clamp(velocity, -8000.f, 8000.f) });
		}
		bool Editing() const { return Focus != k_None && Nodes[Focus].Spec.Type == Kind::TextField; }
		// The focused field's blink cycle in seconds; zero keeps the caret steady.
		float BlinkPeriod() const {
			const float own = Editing() ? Nodes[Focus].Spec.CaretBlink : 0.f;
			return own > 0 ? own : own < 0 ? 0.f : 1.f;
		}
		bool CaretOn() const { return BlinkPeriod() <= 0 || Blink < BlinkPeriod() * .5f; }
		uint32_t CaretInk(const Node& n) const { return n.Spec.CaretColor ? n.Spec.CaretColor : n.Ink; }
		float PlainWidth(std::string_view text, float size) const {
			if (MeasureFont && ActiveFont) return MeasureFont(ActiveFont, text, size, false);
			return DocumentWidth(text, size);
		}
		float DocumentWidth(std::string_view text, float size) const {
			if (MeasureText) return MeasureText(text, size);
			size_t count = 0;
			for (unsigned char ch : text) count += (ch & 0xc0) != 0x80;
			return size * .6f * float(count);
		}
		// Whether a character's style changes how wide it is.
		static bool Measured(const CharStyle& s) { return (s.Bits & (StyleBold | StyleItalic)) || s.Size > 0 || s.Heading || s.Image; }
		static bool SameMeasure(const CharStyle& a, const CharStyle& b) {
			return (a.Bits & (StyleBold | StyleItalic)) == (b.Bits & (StyleBold | StyleItalic)) && a.Size == b.Size
				&& a.Heading == b.Heading && a.Image == b.Image;
		}
		float Width(std::string_view text, float size) const {
			if (RichNode && RichNode >= Nodes.data() && RichNode < Nodes.data() + Nodes.size() && RichNode->Rich
				&& !text.empty() && text.data() >= RichNode->Label.data()
				&& text.data() + text.size() <= RichNode->Label.data() + RichNode->Label.size()) {
				const int from = int(text.data() - RichNode->Label.data()), to = from + int(text.size());
				const auto& rich = *RichNode->Rich;
				const std::string_view label = RichNode->Label;
				// A piece cut out of a joined word (Arabic) measures with ZWJs at its cut edges, in the forms drawn.
				auto joined = [&](int a, int z, std::string_view piece) {
					const bool before = JoinsAt(label, a), after = JoinsAt(label, z);
					if (!before && !after) return piece;
					RichScratch.assign(before ? k_Zwj : std::string_view{});
					RichScratch += piece;
					if (after) RichScratch += k_Zwj;
					return std::string_view(RichScratch);
				};
				bool plain = true;
				for (int k = from; k < to && plain; ++k) plain = !Measured(rich.At(k));
				if (!plain) {
					// Run by run: each size and face measures on its own; images are as wide as they are set.
					float total = 0;
					for (int at = from; at < to;) {
						const CharStyle style = rich.At(at);
						int end = at + 1;
						while (end < to && SameMeasure(rich.At(end), style)) ++end;
						const auto piece = label.substr(at, end - at);
						const float runSize = StyleSize(style, size);
						if (const auto* image = rich.ImageOf(style))
							total += image->Width * float(CountChars(piece));
						else if ((StyleBoldFace(style) || (style.Bits & StyleItalic)) && (MeasureRich || (MeasureFont && ActiveFont))) {
							RichScratch.clear();
							if (JoinsAt(label, at)) RichScratch += k_Zwj;
							FaceMarkup(RichScratch, label, rich, at, end, 0);
							if (JoinsAt(label, end)) RichScratch += k_Zwj;
							total += MeasureFont && ActiveFont ? MeasureFont(ActiveFont, RichScratch, runSize, true) : MeasureRich(RichScratch, runSize);
						} else total += PlainWidth(joined(at, end, piece), runSize);
						at = end;
					}
					return total;
				}
				return PlainWidth(joined(from, to, text), size);
			}
			return PlainWidth(text, size);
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
			UseFont(n);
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
			// The space after a word that just fits hangs over the edge.
			if (low < end && (text[low] == ' ' || text[low] == '\t')) return StepCaret(text, low, true);
			const auto space = text.substr(start, low - start).find_last_of(" \t");
			if (space != text.npos) return StepCaret(text, start + int(space), true);
			// A word wider than the line breaks at its punctuation first: before a dot (file names keep ".scene"
			// together), after _ - / \, and only mid-word when it has none.
			const std::string_view part = text.substr(start, low - start);
			const auto dot = part.find_last_of('.'), mark = part.find_last_of("_-/\\");
			if (dot != part.npos && dot > 0 && (mark == part.npos || dot > mark)) return start + int(dot);
			if (mark != part.npos && mark + 1 < part.size()) return start + int(mark) + 1;
			return low;
		}
		// Corner radius after theme defaults: positive own value, zero takes the theme on controls, negative is square.
		float CornerRadius(const Node& n) const {
			const auto& w = n.Spec;
			const bool themed = Boxed(w.Type) || w.Type == Kind::Progress;
			return w.Radius > 0 ? w.Radius : w.Radius == 0 && themed ? Palette.Radius : 0.f;
		}
		// Horizontal text inset of fields and dropdowns: own padding, else enough to clear the rounded corners.
		float TextInset(const Node& n) const {
			if (n.Spec.Padding > 0) return n.Spec.Padding;
			// Plain labels sit where their padding puts them; only fields and dropdowns clear rounded corners.
			if (n.Spec.Type != Kind::TextField && !n.IsDropdown()) return 0;
			return std::clamp(CornerRadius(n) * .6f, 12.f, 24.f);
		}
		bool Composing(const Node& n) const { return !Preedit.empty() && Focus != k_None && &n == &Nodes[Focus]; }
		// How far Align moves a single-line field's text from its start edge; text wider than the field scrolls
		// from the start instead.
		float FieldShift(const Node& n, std::string_view text) const {
			const auto align = n.Spec.Align;
			if (align != TextAlign::Center && align != TextAlign::Right && !(align == TextAlign::Left && n.Rtl)) return 0;
			const float room = n.Bounds.Width - 2 * TextInset(n), used = Width(text, n.Size);
			if (used >= room) return 0;
			return align == TextAlign::Center ? (room - used) * .5f : (align == TextAlign::Right) != n.Rtl ? room - used : 0;
		}
		// Password text keeps its byte length so caret and selection offsets still match the real text.
		std::string_view DisplayText(const Node& n) const {
			if (Composing(n)) return Display;
			if (!(n.Spec.Options & Password)) return n.Label;
			auto& masked = n.More().Masked;
			masked.clear();
			for (size_t i = 0; i < n.Label.size();) {
				const unsigned char lead = n.Label[i];
				const size_t length = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
				masked += length == 3 ? "\xe2\x80\xa2" : length == 2 ? "\xc2\xb7" : length == 4 ? "****" : "*";
				i += length;
			}
			masked.resize(n.Label.size(), '*');
			return masked;
		}
		// A RichText label without Wrap keeps its lines whole and centers them in its box, as single-line labels do.
		static bool Unwrapped(const Node& n) { return n.Spec.Type == Kind::RichText && n.Spec.Overflow != TextOverflow::Wrap; }
		// Text in a size draws its baseline a size below its line's top and leaves .3 of it under the baseline;
		// an image stands on the baseline.
		void LineMetrics(const Node& n, Line& line, std::string_view text) const {
			const RichState* rich = n.Rich && text.data() == n.Label.data() ? n.Rich.get() : nullptr;
			float ascent = 0, descent = 0;
			if (rich) {
				const int count = int(rich->Styles.size());
				for (int k = line.Start; k < line.End && count; ++k) {
					const CharStyle& s = rich->Styles[std::min(k, count - 1)];
					if (const auto* image = rich->ImageOf(s)) ascent = std::max(ascent, image->Height);
					else {
						const float size = StyleSize(s, n.Size);
						ascent = std::max(ascent, size);
						descent = std::max(descent, size * .3f);
					}
				}
				if (line.Start == line.End) {
					// An empty line is as tall as what would be typed there.
					const float size = count ? StyleSize(rich->At(std::min(line.Start, count - 1)), n.Size) : n.Size;
					ascent = size;
					descent = size * .3f;
				}
			}
			if (ascent <= 0) { ascent = n.Size; descent = std::max(descent, n.Size * .3f); }
			line.Base = ascent;
			line.Height = ascent + descent;
		}
		void Wrap(Node& n, float width) {
			UseFont(n);
			auto& field = *n.Field;
			const float limit = Unwrapped(n) ? 1e7f : std::max(1.f, width - 2 * TextInset(n) - 2);
			if (field.Wrap == limit) return;
			field.Wrap = limit;
			field.Lines.clear();
			const auto text = DisplayText(n);
			int start = 0;
			float top = 0;
			for (;;) {
				const size_t newline = text.find('\n', start);
				const int end = int(newline == text.npos ? text.size() : newline);
				int stop = end;
				if (stop > start && text[stop - 1] == '\r') --stop;
				do {
					const int at = FitLine(text, start, stop, n.Size, limit);
					Line line{ start, at, top };
					LineMetrics(n, line, text);
					top += line.Height;
					field.Lines.push_back(line);
					start = at;
				} while (start < stop);
				if (newline == text.npos) break;
				start = end + 1;
			}
			if (field.Revealed != limit && Focus != k_None && &n == &Nodes[Focus]) Reveal = true;
			field.Revealed = limit;
		}
		// Where a field's first line starts, before scrolling: fields and wrapped labels sit 4 units in, unwrapped
		// rich labels are centered.
		float FieldTop(const Node& n) const {
			if (Unwrapped(n)) return n.Bounds.Y + std::max(0.f, (n.Bounds.Height - n.Field->Total()) * .5f);
			return n.Bounds.Y + 4;
		}
		// Where a field line's advance zero sits and which way text runs from it (-1 right to left): text fields run
		// from their start edge; rich labels place each line by their Align.
		float LineOrigin(const Node& n, const Line& line, std::string_view text, float& direction) const {
			const Rect b = n.Bounds;
			const float inset = TextInset(n);
			direction = 1;
			if (n.Spec.Type == Kind::TextField) {
				if (n.Rtl) { direction = -1; return b.X + b.Width - inset; }
				return b.X + inset;
			}
			const auto align = n.Spec.Align;
			const bool center = align == TextAlign::Center || (align == TextAlign::Auto && Unwrapped(n));
			if (!center && align != TextAlign::Right) return b.X + inset;
			const float room = b.Width - 2 * inset, used = Width(text.substr(line.Start, line.End - line.Start), n.Size);
			return b.X + inset + std::max(0.f, center ? (room - used) * .5f : room - used);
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
			FocusLink = 0;
		}
		// Rich lines are laid out in visual order (bidi runs), so their caret, selection and hits follow it.
		bool Visual(const Node& n) const { return n.Rich && n.Field && !Composing(n) && !(n.Spec.Options & Password); }
		void LayoutLine(const Node& n, const Line& line, VisualLine& out) const {
			UseFont(n);
			const std::string_view text = n.Label;
			const auto& rich = *n.Rich;
			out.Runs.clear();
			out.Rtl = n.Rtl;
			const int base = n.Rtl ? 1 : 0;
			const int start = std::clamp(line.Start, 0, int(text.size())), stop = std::clamp(line.End, start, int(text.size()));
			auto& levels = LevelScratch;
			if (base || HasRightToLeft(text.substr(start, stop - start))) BidiLevels(text, start, stop, base, levels);
			else levels.assign(size_t(stop - start), 0);
			auto level = [&](int at) { return levels[size_t(at - start)]; };
			uint8_t high = 0, lowOdd = 255;
			for (int at = start; at < stop;) {
				const CharStyle style = rich.At(at);
				int end = at + 1;
				while (end < stop && (text[end] & 0xc0) == 0x80) ++end;
				if (!style.Image) {
					const float size = StyleSize(style, n.Size);
					while (end < stop && level(end) == level(at) && !rich.At(end).Image && StyleSize(rich.At(end), n.Size) == size) ++end;
				}
				const uint8_t l = level(at);
				high = std::max(high, l);
				if (l & 1) lowOdd = std::min(lowOdd, l);
				// The level rides in X until the runs are ordered.
				out.Runs.push_back({ at, end, float(l), 0, (l & 1) != 0 });
				at = end;
			}
			// L2: from the highest level down to the lowest odd one, reverse every stretch of runs at that level or above.
			for (int l = high; lowOdd != 255 && l >= lowOdd; --l)
				for (size_t k = 0; k < out.Runs.size();) {
					if (out.Runs[k].X < float(l)) { ++k; continue; }
					size_t end = k;
					while (end < out.Runs.size() && out.Runs[end].X >= float(l)) ++end;
					std::reverse(out.Runs.begin() + k, out.Runs.begin() + end);
					k = end;
				}
			float x = 0;
			for (auto& r : out.Runs) {
				r.X = x;
				r.Width = Width(text.substr(r.Start, r.End - r.Start), n.Size);
				x += r.Width;
			}
			out.Width = x;
			const Rect b = n.Bounds;
			const float inset = TextInset(n), room = b.Width - 2 * inset;
			if (n.Spec.Type == Kind::TextField) out.Left = n.Rtl ? b.X + b.Width - inset - x : b.X + inset;
			else {
				// Labels place each line by Align; Auto starts it at the start edge (centered when unwrapped).
				const auto align = n.Spec.Align;
				const bool center = align == TextAlign::Center || (align == TextAlign::Auto && Unwrapped(n));
				const bool right = align == TextAlign::Right || (align == TextAlign::Auto && n.Rtl && !center);
				out.Left = center ? b.X + inset + std::max(0.f, (room - x) * .5f)
					: right ? b.X + inset + (n.Rtl ? room - x : std::max(0.f, room - x)) : b.X + inset;
			}
		}
		// Where position `pos` of a visual run sits from the line's left edge.
		float RunX(const Node& n, const VisualRun& r, int pos) const {
			const float w = pos <= r.Start ? 0.f : pos >= r.End ? r.Width : Width(std::string_view(n.Label).substr(r.Start, pos - r.Start), n.Size);
			return r.X + (r.Rtl ? r.Width - w : w);
		}
		// The caret of a position on the line: the leading edge of the character after it, or past the last character.
		float CaretX(const Node& n, const VisualLine& v, int pos) const {
			const VisualRun* hit = nullptr;
			for (const auto& r : v.Runs) if (pos >= r.Start && pos < r.End) { hit = &r; break; }
			if (!hit) for (const auto& r : v.Runs) if (pos == r.End) { hit = &r; break; }
			if (!hit) return v.Rtl ? v.Left : v.Left + v.Width;
			return v.Left + RunX(n, *hit, pos);
		}
		// The caret position nearest to canvas x on the line.
		int HitPos(const Node& n, const VisualLine& v, const Line& line, float x) const {
			if (v.Runs.empty()) return line.Start;
			const float local = x - v.Left;
			if (local <= 0) { const auto& r = v.Runs.front(); return r.Rtl ? r.End : r.Start; }
			if (local >= v.Width) { const auto& r = v.Runs.back(); return r.Rtl ? r.Start : r.End; }
			for (const auto& r : v.Runs) {
				if (local > r.X + r.Width) continue;
				const float t = r.Rtl ? r.X + r.Width - local : local - r.X;
				return r.Start + Nearest(n, std::string_view(n.Label).substr(r.Start, r.End - r.Start), t);
			}
			return line.End;
		}
		// The character under canvas x on the line, or -1.
		int CharAt(const Node& n, const VisualLine& v, float x) const {
			const float local = x - v.Left;
			const std::string_view text = n.Label;
			for (const auto& r : v.Runs) {
				if (local < r.X || local >= r.X + r.Width) continue;
				const float t = r.Rtl ? r.X + r.Width - local : local - r.X;
				for (int k = r.Start; k < r.End;) {
					const int next = StepCaret(text, k, true);
					if (next >= r.End || t < Width(text.substr(r.Start, next - r.Start), n.Size)) return k;
					k = next;
				}
			}
			return -1;
		}
		// Calls each(run, left, width) for the pieces of bytes [lo, hi) on the line, left to right.
		void SpanRects(const Node& n, const VisualLine& v, int lo, int hi, auto&& each) const {
			for (const auto& r : v.Runs) {
				const int a = std::max(lo, r.Start), z = std::min(hi, r.End);
				if (a >= z) continue;
				const float xa = RunX(n, r, a), xz = RunX(n, r, z);
				each(r, v.Left + std::min(xa, xz), std::abs(xz - xa));
			}
		}
		// The links of a rich text in text order; a link broken by other text counts once per piece.
		const std::vector<LinkSpan>& LinkSpans(const Node& n) const {
			auto& out = SpanScratch;
			out.clear();
			if (!n.Rich || n.Rich->Links.empty() || (n.Spec.Options & Password)) return out;
			const auto& styles = n.Rich->Styles;
			const int size = std::min(int(styles.size()), int(n.Label.size()));
			for (int at = 0; at < size;) {
				const uint32_t link = styles[at].Link;
				int end = at + 1;
				while (end < size && styles[end].Link == link) ++end;
				if (link && link <= n.Rich->Links.size()) out.push_back({ at, end, link });
				at = end;
			}
			return out;
		}
		// Rich labels and fields take keyboard focus link by link: a field first as itself, then each link.
		int LinkStops(const Node& n) const {
			if (!n.Field || (n.Spec.Type != Kind::RichText && n.Spec.Type != Kind::TextField)) return 0;
			return int(LinkSpans(n).size());
		}
		bool Focusable(const Node& n) const {
			return Control(n.Spec.Type) || (n.Spec.Options & (Draggable | DropTarget)) || (n.Spec.Type == Kind::RichText && LinkStops(n));
		}
		// Canvas rectangles of bytes [start, end) of a rich text, one per line and run, touching pieces joined.
		void TextRects(const Node& n, int start, int end, std::vector<Rect>& out) const {
			out.clear();
			if (!n.Field || !n.Rich) return;
			const auto& f = *n.Field;
			const float top = FieldTop(n) - f.Scroll;
			for (const auto& line : f.Lines) {
				if (line.End <= start || line.Start >= end) continue;
				LayoutLine(n, line, LineScratch);
				SpanRects(n, LineScratch, start, end, [&](const VisualRun&, float left, float width) {
					const float y = top + line.Top;
					if (!out.empty() && out.back().Y == y && std::abs(out.back().X + out.back().Width - left) < .5f) out.back().Width = left + width - out.back().X;
					else out.push_back({ left, y, width, line.Height });
				});
			}
		}
		std::vector<Rect> RectScratch;
		void RevealLink() {
			auto& n = Nodes[Focus];
			const auto& spans = LinkSpans(n);
			if (FocusLink < 1 || FocusLink > int(spans.size()) || !n.Field || Unwrapped(n) || n.Field->Lines.empty()) return;
			auto& f = *n.Field;
			const Line& line = f.Lines[f.Row(spans[FocusLink - 1].Start, false)];
			const float view = std::max(1.f, n.Bounds.Height - 8);
			f.Scroll = std::clamp(std::min(std::max(f.Scroll, line.Top + line.Height - view), line.Top), 0.f, std::max(0.f, f.Total() - view));
			Reveal = false;
		}
		// Tab inside a rich text: the next or previous link, false when it leaves the widget.
		bool StepLink(bool backwards) {
			if (Focus == k_None) return false;
			const auto& n = Nodes[Focus];
			const int count = LinkStops(n);
			if (!count) return false;
			const int first = n.Spec.Type == Kind::RichText ? 1 : 0;
			const int next = std::clamp(FocusLink, 0, count) + (backwards ? -1 : 1);
			if (next < first || next > count) return false;
			FocusLink = next;
			RevealLink();
			PaintDirty = true;
			return true;
		}
		// Focus arriving at a rich text: labels start at their first link (their last going backwards), fields at
		// themselves (their last link going backwards).
		void EnterLinks(bool backwards) {
			if (Focus == k_None) return;
			const auto& n = Nodes[Focus];
			const int count = LinkStops(n);
			FocusLink = !count ? 0 : backwards ? count : n.Spec.Type == Kind::RichText ? 1 : 0;
			if (FocusLink) RevealLink();
			PaintDirty = true;
		}
		// Enter or Space on a focused link: Link with its index, as a click.
		bool ActivateLink() {
			if (Focus == k_None || FocusLink < 1) return false;
			const auto& spans = LinkSpans(Nodes[Focus]);
			if (FocusLink > int(spans.size())) return false;
			Emit(Focus, EventType::Link, float(spans[FocusLink - 1].Link - 1));
			return true;
		}
		void PlaceCaret(float x, float y, bool extend) {
			auto& n = Nodes[Focus];
			// The glyphs on screen are measured: a password shows its mask, which has a byte for every byte of the text.
			const std::string_view text = DisplayText(n);
			auto whole = [&](int at) {
				while (at > 0 && size_t(at) < n.Label.size() && (uint8_t(n.Label[size_t(at)]) & 0xc0) == 0x80) --at;
				return at;
			};
			ToLayout(Focus, x, y);
			float target = n.Rtl ? n.Bounds.X + n.Bounds.Width - TextInset(n) - x : x - n.Bounds.X - TextInset(n);
			if (!n.Field) {
				UseFont(n);
				target -= FieldShift(n, text);
				SetCaret(whole(Nearest(n, text, target + TextScroll)), extend);
				return;
			}
			// Ending a composition changes the text before its next layout.
			Wrap(n, n.Bounds.Width);
			auto& f = *n.Field;
			const Line line = f.Lines[f.RowAt(y - FieldTop(n) + f.Scroll)];
			if (Visual(n)) {
				LayoutLine(n, line, LineScratch);
				const int at = HitPos(n, LineScratch, line, x);
				SetCaret(at, extend, at == line.End);
				return;
			}
			const int at = whole(line.Start + Nearest(n, text.substr(line.Start, line.End - line.Start), target));
			SetCaret(at, extend, at == line.End);
		}
		// The 1-based link of the character under (x, y) in a rich text, zero when there is none.
		uint32_t LinkAt(uint32_t index, float x, float y) {
			auto& n = Nodes[index];
			if (!n.Rich || !n.Field || n.Rich->Links.empty() || !Visual(n)) return 0;
			ToLayout(index, x, y);
			auto& f = *n.Field;
			if (f.Lines.empty()) return 0;
			const float local = y - FieldTop(n) + f.Scroll;
			const Line line = f.Lines[f.RowAt(local)];
			if (local < line.Top || local >= line.Top + line.Height) return 0;
			LayoutLine(n, line, LineScratch);
			const int at = CharAt(n, LineScratch, x);
			return at >= 0 ? n.Rich->At(at).Link : 0;
		}
		// A click on a link of a rich text: Link with the link's index, whose target GetLink reads.
		bool OpenLink(uint32_t index, float x, float y) {
			const uint32_t link = LinkAt(index, x, y);
			if (link) Emit(index, EventType::Link, float(link - 1));
			return link != 0;
		}
		void MoveLine(Node& n, EditAction action, bool extend) {
			UseFont(n);
			const auto& f = *n.Field;
			const int row = f.Row(Caret, Trailing);
			const Line line = f.Lines[row];
			if (action == EditAction::Home) return SetCaret(line.Start, extend);
			if (action == EditAction::End) return SetCaret(line.End, extend, true);
			const int next = std::clamp(row + (action == EditAction::Up ? -1 : 1), 0, int(f.Lines.size()) - 1);
			if (next == row) return;
			const std::string_view text = n.Label;
			const Line dest = f.Lines[next];
			if (Visual(n)) {
				// Rich lines keep the caret's canvas x, as their lines are laid out on their own.
				if (ColumnX < 0) { LayoutLine(n, line, LineScratch); ColumnX = CaretX(n, LineScratch, Caret); }
				LayoutLine(n, dest, LineScratch);
				const int at = HitPos(n, LineScratch, dest, ColumnX);
				SetCaret(at, extend, at == dest.End, true);
				return;
			}
			if (ColumnX < 0) ColumnX = Width(text.substr(line.Start, Caret - line.Start), n.Size);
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
			Emit(Popup, EventType::Closed, MenuOpen ? -1.f : Nodes[Popup].Target);
			Popup = k_None;
			MenuOpen = false;
			PressedChoice = -1;
			PaintDirty = HitDirty = true;
		}
		// The style of text typed at `at` in a rich field: a style toggled there, else that of the character before.
		// A rich text field that Format, FormatLink and InsertImage may change.
		static bool RichEditable(const Node& n) {
			return n.Rich && n.Spec.Type == Kind::TextField && !n.Disabled && !(n.Spec.Options & ReadOnly);
		}
		CharStyle InsertStyle(const Node& n, int at) const {
			const auto& r = *n.Rich;
			if (r.TypingAt == at) return r.Typing;
			CharStyle s = at > 0 && at <= int(r.Styles.size()) ? r.Styles[at - 1] : r.Styles.empty() ? CharStyle{} : r.Styles[0];
			// Typed text is never a list number or an image, and extends a link only inside it.
			s.Bits &= ~k_NumberBit;
			s.Image = 0;
			if (s.Link && r.At(at).Link != s.Link) s.Link = 0;
			return s;
		}
		// After an edit of a rich text: counts its numbered lists again and folds that into the edit just recorded
		// (when `pushes` shows it was), so one undo takes both back. `positions` default to the selection.
		void Renumbered(Node& n, size_t pushes, std::span<int> positions = {}) {
			if (!n.Rich) return;
			const bool focused = Focus != k_None && &Nodes[Focus] == &n;
			int selection[2] = { focused ? Anchor : -1, focused ? Caret : -1 };
			if (positions.empty()) positions = selection;
			std::string out;
			std::vector<CharStyle> styles;
			if (!Renumber(n.Label, *n.Rich, out, styles, positions)) return;
			auto* h = n.History.get();
			if (h && h->Pushes == pushes + 1 && h->Cursor == h->Edits.size() && h->Cursor) {
				auto& e = h->Edits.back();
				// The text before the edit, then one change from there to the renumbered text.
				std::string before = n.Label;
				before.replace(e.At, e.Inserted.size(), e.Removed);
				std::vector<CharStyle> was = n.Rich->Styles;
				was.erase(was.begin() + std::min<size_t>(e.At, was.size()), was.begin() + std::min<size_t>(e.At + e.Inserted.size(), was.size()));
				if (e.RemovedStyles.size() == e.Removed.size())
					was.insert(was.begin() + std::min<size_t>(e.At, was.size()), e.RemovedStyles.begin(), e.RemovedStyles.end());
				else was.insert(was.begin() + std::min<size_t>(e.At, was.size()), e.Removed.size(), CharStyle{});
				auto style = [](const std::vector<CharStyle>& v, size_t k) { return k < v.size() ? v[k] : CharStyle{}; };
				size_t p = 0, s = 0;
				while (p < before.size() && p < out.size() && before[p] == out[p] && style(was, p) == style(styles, p)) ++p;
				while (p && p < before.size() && (before[p] & 0xc0) == 0x80) --p;
				while (s < before.size() - p && s < out.size() - p && before[before.size() - 1 - s] == out[out.size() - 1 - s]
					&& style(was, before.size() - 1 - s) == style(styles, out.size() - 1 - s)) ++s;
				while (s && (out[out.size() - s] & 0xc0) == 0x80) --s;
				h->Bytes -= e.Bytes();
				e.At = int(p);
				e.Removed = before.substr(p, before.size() - s - p);
				e.Inserted = out.substr(p, out.size() - s - p);
				e.RemovedStyles.assign(was.begin() + p, was.begin() + (before.size() - s));
				e.InsertedStyles.assign(styles.begin() + p, styles.begin() + (out.size() - s));
				h->Bytes += e.Bytes();
			} else if (h) n.History.reset();
			n.Label = std::move(out);
			n.Rich->Styles = std::move(styles);
			n.Rich->MarkupDirty = true;
			if (focused && positions.data() == selection) { Anchor = selection[0]; Caret = selection[1]; }
		}
		void Select(uint32_t index) {
			if (Focus == index) return;
			ClearPreedit();
			ClosePopup();
			if (Focus != k_None && Nodes[Focus].Rich) {
				Nodes[Focus].Rich->SavedAnchor = Anchor;
				Nodes[Focus].Rich->SavedCaret = Caret;
			}
			if (Focus != k_None) Emit(Focus, EventType::Blur);
			Focus = index;
			FocusLink = 0;
			Blink = TextScroll = 0;
			ColumnX = -1;
			Trailing = false;
			Reveal = true;
			Caret = Anchor = Editing() ? int(Nodes[index].Label.size()) : 0;
			// A rich field comes back with the selection it had, so a toolbar can format it.
			if (Editing() && Nodes[index].Rich) {
				const auto& r = *Nodes[index].Rich;
				const int size = int(Nodes[index].Label.size());
				if (r.SavedCaret >= 0 && r.SavedCaret <= size && r.SavedAnchor >= 0 && r.SavedAnchor <= size) { Anchor = r.SavedAnchor; Caret = r.SavedCaret; }
			}
			if (Focus != k_None) Emit(Focus, EventType::Focus);
			PaintDirty = true;
		}
		void CollectControls(uint32_t index) {
			const auto& n = Nodes[index];
			if (n.Disabled || (n.Spec.Options & Hidden)) return;
			if (Focusable(n)) TabOrder.push_back(index);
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
				const float width = spec.WidthPercent > 0 ? Limit(area.Width * spec.WidthPercent * .01f, spec.MinWidth, spec.MaxWidth)
					: spec.Width > 0 ? spec.Width : std::min(area.Width, child.NaturalWidth);
				if (!first && x + gap + width > area.Width + .01f) {
					y += line + gap;
					line = x = 0;
				} else if (!first) x += gap;
				first = false;
				if (!arrange && child.Reflow) MeasureHeight(child, width);
				const float height = spec.Height > 0 ? spec.Height : child.NaturalHeight;
				// Right-to-left rows fill from the right edge.
				const float left = parent.Rtl ? area.X + area.Width - x - width : area.X + x;
				if (arrange) Arrange(c, { left, area.Y + y, width, height }, parent.Clip, width, height);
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
					float x = 0;
					for (auto c = start; c != end; c = Nodes[c].Next) {
						if (Nodes[c].Spec.Options & Hidden) continue;
						const float left = parent.Rtl ? area.X + area.Width - x - width : area.X + x;
						Arrange(c, { left, area.Y + y, width, height }, parent.Clip, width, height);
						x += width + w.Gap;
					}
				}
				y += height;
				start = end;
			}
			return y;
		}
		static const float* FrozenAt(const std::vector<std::pair<uint32_t, float>>& frozen, uint32_t c) {
			for (const auto& [k, v] : frozen) if (k == c) return &v;
			return nullptr;
		}
		// The room one unit of weight gets. Fill children keep their min and max sizes (listed in `frozen`); what a
		// capped one cannot take goes to the others (as in flexbox).
		template<class Fills, class Lower, class Upper>
		float ShareRoom(const Node& n, float remaining, float weights, Fills fills, Lower lower, Upper upper,
			std::vector<std::pair<uint32_t, float>>& frozen) const {
			float share = weights ? std::max(0.f, remaining) / weights : 0;
			for (int pass = 0; weights > 0 && pass < 8; ++pass) {
				float freed = 0;
				bool changed = false;
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
					const auto& child = Nodes[c];
					if ((child.Spec.Options & Hidden) || !fills(child) || FrozenAt(frozen, c)) continue;
					const float want = share * child.Spec.Weight, limited = Limit(want, lower(child), upper(child));
					if (limited != want) { frozen.emplace_back(c, limited); freed += child.Spec.Weight; changed = true; }
				}
				if (!changed) break;
				weights -= freed;
				float left = std::max(0.f, remaining);
				for (const auto& f : frozen) left -= f.second;
				share = weights > 0 ? std::max(0.f, left) / weights : 0;
			}
			return share;
		}
		// Widths are known after the intrinsic pass. Only revisit branches with wrapping content.
		void MeasureHeight(Node& n, float width) {
			const auto& w = n.Spec;
			// A capped column wraps at its arranged width, even when its parent fills the screen.
			width = Limit(width, w.MinWidth, w.MaxWidth);
			const float inner = std::max(0.f, width - 2 * w.Padding);
			if (w.Type == Kind::Grid) {
				n.NaturalHeight = GridRows(n, { 0, 0, inner, 0 }, false) + 2 * w.Padding;
				return;
			}
			if (w.Type == Kind::Wrap) {
				n.NaturalHeight = WrapRows(n, { 0, 0, inner, 0 }, false) + 2 * w.Padding;
				return;
			}
			const bool row = w.Type == Kind::Row || (w.Type == Kind::Split && n.Across());
			const bool column = w.Type == Kind::Column || ((w.Type == Kind::Scroll || w.Type == Kind::Split) && !n.Across());
			float fixed = 0, weights = 0;
			if (row) {
				bool first = true;
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
					const auto& child = Nodes[c];
					if (child.Spec.Options & Hidden) continue;
					if (!first) fixed += w.Gap;
					first = false;
					const auto& spec = child.Spec;
					if (spec.WidthPercent > 0) fixed += Limit(inner * spec.WidthPercent * .01f, spec.MinWidth, spec.MaxWidth);
					else if (!spec.Width) weights += spec.Weight;
					else fixed += spec.Width > 0 ? Limit(spec.Width, spec.MinWidth, spec.MaxWidth) : child.NaturalWidth;
				}
			}
			// The widths Arrange gives the children of a row; a split shares its room out on its own.
			std::vector<std::pair<uint32_t, float>> frozen;
			const float share = !row ? 0 : w.Type == Kind::Row
				? ShareRoom(n, inner - fixed, weights, [](const Node& child) { return !child.Spec.Width && child.Spec.WidthPercent <= 0; },
					[](const Node& child) { return child.Spec.MinWidth; }, [](const Node& child) { return child.Spec.MaxWidth; }, frozen)
				: weights > 0 ? std::max(0.f, inner - fixed) / weights : 0;
			float height = 0;
			bool first = true;
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
				auto& child = Nodes[c];
				const auto& spec = child.Spec;
				if (spec.Options & Hidden) continue;
				if (child.Reflow) {
					float cw = spec.Width;
					// A horizontal scroll gives children their natural width; a horizontal split shares it out.
					if (spec.WidthPercent > 0) cw = inner * spec.WidthPercent * .01f;
					else if (cw < 0 || (!cw && n.Across() && w.Type != Kind::Split)) cw = child.NaturalWidth;
					else if (!cw) {
						const float* held = FrozenAt(frozen, c);
						cw = held ? *held : row ? share * spec.Weight : inner;
					}
					MeasureHeight(child, cw);
				}
				const float ch = spec.Height > 0 ? spec.Height : child.NaturalHeight;
				height = column ? height + ch + (first ? 0 : w.Gap) : std::max(height, ch);
				first = false;
			}
			if (n.Field && w.Height <= 0) {
				Wrap(n, width);
				if (!Unwrapped(n)) height = std::max(height, 8 + n.Field->Total());
				else if (!n.Label.empty()) height = std::max(height, n.Field->Total());
			} else if (!n.Label.empty() && w.Type != Kind::Path) height = std::max(height, n.LineHeight());
			if (Boxed(w.Type)) height = std::max(height, 36.f);
			n.NaturalHeight = Limit(w.Aspect > 0 ? width / w.Aspect : height + 2 * w.Padding, w.MinHeight, w.MaxHeight);
			if (w.Options & Fold) n.NaturalHeight = Folded(n, n.NaturalHeight);
		}
		void InheritColors(Node& n) {
			const auto& w = n.Spec;
			const Node* parent = n.Parent == k_None ? nullptr : &Nodes[n.Parent];
			n.Ink = w.Foreground ? w.Foreground : w.Type == Kind::Link ? Palette.Link : parent ? parent->Ink : Palette.Foreground;
			n.Accent = w.Accent ? w.Accent : parent ? parent->Accent : Palette.Accent;
		}

		bool HasReflow = false;
		void MeasureNodes() {
			HasReflow = false;
			for (auto& n : Nodes) {
				const auto& w = n.Spec;
				const Node* parent = n.Parent == k_None ? nullptr : &Nodes[n.Parent];
				InheritColors(n);
				n.Size = w.FontSize ? w.FontSize : parent ? parent->Size : Palette.FontSize;
				n.Disabled = (w.Options & Flags::Disabled) || (parent && parent->Disabled);
				n.Rtl = (w.Options & RightToLeft) || (parent && parent->Rtl);
				n.Clip = {};
			}
			TabOrder.clear();
			for (uint32_t i = 0; i < Nodes.size(); ++i)
				if (Nodes[i].Parent == k_None) CollectControls(i);
			for (size_t i = Nodes.size(); i-- > 0;) MeasureNatural(Nodes[i]);
		}

		void MeasureNatural(Node& n) {
			const auto& w = n.Spec;
			const bool row = w.Type == Kind::Row || n.Across() || w.Type == Kind::Wrap;
			const bool column = w.Type == Kind::Column || ((w.Type == Kind::Scroll || w.Type == Kind::Split) && !row);
			n.Reflow = w.Type == Kind::Wrap || w.Type == Kind::Grid || (n.Field && w.Height <= 0) || w.Aspect > 0;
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
			UseFont(n);
			// Measures the text part of a widget once per text, size and font.
			auto text = [&](auto measure) {
				if (n.TextEpoch != MeasureEpoch || n.TextSize != n.Size) {
					n.TextWidth = measure();
					n.TextEpoch = MeasureEpoch;
					n.TextSize = n.Size;
				}
				return n.TextWidth;
			};
			auto widest = [&] {
				float most = 0;
				for (int j = 0; j < int(n.Choices->size()); ++j) most = std::max(most, Width(n.Choice(j), n.Size));
				return most;
			};
			if (n.IsDropdown()) {
				// Explicit padding is added to the natural width below.
				const float extra = 2 * (TextInset(n) - w.Padding) + k_ArrowSpace + (n.Choices->Icons.empty() ? 0.f : 24.f);
				if (!n.Choices->empty()) width = std::max(width, text(widest) + extra);
				height = std::max(height, n.LineHeight() + 8);
			} else if (n.Choices) {
				// Segments share the width equally, so the widest choice sets every segment.
				width = std::max(width, (text(widest) + 32) * float(n.Choices->size()));
				height = std::max(height, n.LineHeight() + (w.Type == Kind::Tabs ? 18 : 12));
			} else if (w.Type == Kind::Checkbox || w.Type == Kind::Radio) {
				width = std::max(width, (n.Label.empty() ? 0 : text([&] { return Width(n.Label, n.Size); }) + 10) + std::max(18.f, n.Size * 1.2f));
				height = std::max(height, std::max(n.LineHeight(), n.Size * 1.2f));
			} else if (w.Type == Kind::Spinner) {
				width = std::max(width, 32.f);
				height = std::max(height, 32.f);
			} else if (w.Type == Kind::Path) {
				// Unscaled paths measure to their far edge from the widget origin, fitted ones to their extent.
				if (n.PathBounds()) {
					const bool fitted = w.Fit != ImageFit::Stretch;
					const auto& path = *n.Rare;
					width = std::max(width, fitted ? path.PathMaxX - path.PathMinX : std::max(0.f, path.PathMaxX));
					height = std::max(height, fitted ? path.PathMaxY - path.PathMinY : std::max(0.f, path.PathMaxY));
				}
			} else if (n.Field) {
				// A wrapped label's lines stay valid until its text, size or font changes; fields change in many ways.
				const bool settled = n.TextEpoch == MeasureEpoch && n.TextSize == n.Size && w.Type == Kind::Text && !n.Rich;
				if (!settled) n.Field->Wrap = -1;
				// Unwrapped rich labels are as wide as their widest line, like other labels.
				if (Unwrapped(n)) {
					Wrap(n, 1e7f);
					for (const auto& line : n.Field->Lines)
						width = std::max(width, Width(DisplayText(n).substr(line.Start, line.End - line.Start), n.Size));
				} else if (w.Width <= 0 && (w.Width < 0 || (n.Parent != k_None &&
					(Nodes[n.Parent].Across() || Nodes[n.Parent].Spec.Type == Kind::Wrap)))) {
					if (!settled || n.TextWidth <= 0) {
						Wrap(n, 1e7f);
						n.TextWidth = 14;
						for (const auto& line : n.Field->Lines)
							n.TextWidth = std::max(n.TextWidth, 14 + Width(DisplayText(n).substr(line.Start, line.End - line.Start), n.Size));
					}
					width = std::max(width, n.TextWidth);
				} else if (!settled) n.TextWidth = 0;
				n.TextEpoch = MeasureEpoch;
				n.TextSize = n.Size;
			} else if (!n.Label.empty()) {
				const float advance = text([&] {
					return w.Type == Kind::RichText && MeasureRich ?
						(MeasureFont && w.Font ? MeasureFont(w.Font, n.Label, n.Size, true) : MeasureRich(n.Label, n.Size))
						: (ActiveFont = w.Font, Width(n.Label, n.Size));
				});
				// Hosts draw Bold synthetically, widening every character by 0.035 of the size (the engine's text
				// layout), and Italic leans the last one past its advance; content-sized text makes room for both.
				float face = 0;
				if (w.Type != Kind::RichText && (w.Style & FontStyle::Bold)) face += n.Size * .035f * float(CountChars(n.Label));
				if (w.Type != Kind::RichText && (w.Style & FontStyle::Italic)) face += n.Size * .2f;
				width = std::max(width, advance + face + (w.Type == Kind::Button ? 24.f : 0.f));
				height = std::max(height, n.Size * 1.3f);
			}
			if (Boxed(w.Type)) {
				width = std::max(width, w.Type == Kind::Slider ? 120.f : 40.f);
				height = std::max(height, 36.f);
			}
			n.NaturalWidth = Limit(width + 2 * w.Padding, w.MinWidth, w.MaxWidth);
			n.NaturalHeight = Limit(height + 2 * w.Padding, w.MinHeight, w.MaxHeight);
			if (w.Aspect > 0) n.NaturalHeight = Limit(n.NaturalWidth / w.Aspect, w.MinHeight, w.MaxHeight);
			if (w.Options & Fold) n.NaturalHeight = Folded(n, n.NaturalHeight);
			if (n.Parent == k_None && n.Reflow) {
				HasReflow = true;
				const float available = Surface.Width - ((w.Options & SafeArea) ? Safe.Left + Safe.Right : 0);
				MeasureHeight(n, w.WidthPercent > 0 ? available * w.WidthPercent * .01f
					: w.Width < 0 ? n.NaturalWidth : w.Width ? w.Width : available);
			}
		}

		Rect Slot(const Node& n, Rect area, float allocatedWidth = -1, float allocatedHeight = -1) const {
			const auto& w = n.Spec;
			if (w.Options & SafeArea)
				area = Intersect(area, { Safe.Left, Safe.Top, Surface.Width - Safe.Left - Safe.Right,
					Surface.Height - Safe.Top - Safe.Bottom });
			float width = allocatedWidth >= 0 ? allocatedWidth : w.WidthPercent > 0 ? area.Width * w.WidthPercent * .01f
				: w.Width < 0 ? n.NaturalWidth : w.Width ? w.Width : area.Width;
			float height = allocatedHeight >= 0 ? allocatedHeight : w.HeightPercent > 0 ? area.Height * w.HeightPercent * .01f
				: w.Height < 0 ? n.NaturalHeight : w.Height ? w.Height : area.Height;
			width = Limit(width, w.MinWidth, w.MaxWidth);
			height = Limit(height, w.MinHeight, w.MaxHeight);
			if (w.Aspect > 0) {
				// The given dimension wins: a set height derives the width, otherwise the width derives the height.
				if ((w.Height > 0 || w.HeightPercent > 0) && w.Width <= 0 && w.WidthPercent <= 0) width = Limit(height * w.Aspect, w.MinWidth, w.MaxWidth);
				else height = Limit(width / w.Aspect, w.MinHeight, w.MaxHeight);
			}
			// Right to left, horizontal alignment and offset mirror: 0 is the start edge.
			return { area.X + (area.Width - width) * (n.Rtl ? 1 - w.AlignX : w.AlignX) + (n.Rtl ? -w.X : w.X),
				area.Y + (area.Height - height) * w.AlignY + w.Y, width, height };
		}

		void Arrange(uint32_t index, Rect area, Rect clip, float allocatedWidth = -1, float allocatedHeight = -1) {
			auto& n = Nodes[index];
			const auto& w = n.Spec;
			if (w.Options & Hidden) return;
			n.Bounds = Slot(n, area, allocatedWidth, allocatedHeight);
			const float width = n.Bounds.Width, height = n.Bounds.Height;
			const auto& pose = n.Transform;
			const float transition = Palette.Transition;
			if (n.FlipPending) {
				// FLIP: start the move where the widget was drawn before the submission, then ease to its new slot.
				n.FlipPending = false;
				const float dx = n.BeforeX - (n.Bounds.X + pose.X), dy = n.BeforeY - (n.Bounds.Y + pose.Y);
				if (transition > 0 && (std::abs(dx) > .5f || std::abs(dy) > .5f)) {
					n.SlideX = dx;
					n.SlideY = dy;
					n.SlideTime = 0;
					Transiting = true;
				}
			}
			float slideX = 0, slideY = 0, enter = 1;
			if (n.SlideTime >= 0 && transition > 0) {
				const float left = 1 - EaseOut(n.SlideTime / transition);
				slideX = n.SlideX * left;
				slideY = n.SlideY * left;
			}
			if (n.EnterTime >= 0 && transition > 0) enter = EaseOut(n.EnterTime / transition);
			n.Alpha = pose.Opacity * enter * (n.Parent == k_None ? 1.f : Nodes[n.Parent].Alpha);
			n.Bounds.X += pose.X + slideX + width * (1 - pose.Scale) * .5f;
			n.Bounds.Y += pose.Y + slideY + (1 - enter) * 16 + height * (1 - pose.Scale) * .5f;
			n.Bounds.Width *= pose.Scale;
			n.Bounds.Height *= pose.Scale;
			// A line's stroke and round ends reach past its box, which may have no width or height at all.
			// So does the outline of letters.
			const float stroke = n.Spec.Type == Kind::Line ? (n.Spec.BorderWidth > 0 ? n.Spec.BorderWidth : 2.f)
				: n.Spec.TextOutline > 0 ? n.Spec.TextOutline * pose.Scale + 1 : 0.f;
			n.Clip = Intersect(clip, { n.Bounds.X - stroke, n.Bounds.Y - stroke, n.Bounds.Width + 2 * stroke, n.Bounds.Height + 2 * stroke });
			// Paths draw where their shape is, which may reach past their box; Cover crops to the box.
			if (n.Spec.Type == Kind::Path && n.Spec.Fit != ImageFit::Cover) {
				const Rect shape = n.PathArea(n.Bounds);
				const float x0 = std::min(shape.X, n.Bounds.X), y0 = std::min(shape.Y, n.Bounds.Y);
				n.Clip = Intersect(clip, { x0, y0, std::max(shape.X + shape.Width, n.Bounds.X + n.Bounds.Width) - x0,
					std::max(shape.Y + shape.Height, n.Bounds.Y + n.Bounds.Height) - y0 });
			}
			// Offscreen rows need their layout bounds but no draw transforms or mask state.
			const bool visible = n.Clip.Width > 0 && n.Clip.Height > 0;
			if (!visible && !CompleteBounds) return;
			// Rotation composes down the tree around each widget's layout center; it never moves layout or clips.
			const Node* up = n.Parent == k_None ? nullptr : &Nodes[n.Parent];
			n.Turn = up ? up->Turn : Affine{};
			n.TurnDegrees = (up ? up->TurnDegrees : 0.f) + pose.Rotation;
			n.TurnClip = up && up->Turned() ? up->TurnClip : clip;
			if (pose.Rotation != 0)
				n.Turn = n.Turn.Then(Affine::Turn(pose.Rotation, n.Bounds.X + n.Bounds.Width * .5f, n.Bounds.Y + n.Bounds.Height * .5f));
			if (std::abs(std::remainder(n.TurnDegrees, 360.f)) < 1e-4f && !n.Turn.Identity()) n.TurnDegrees = 360;
			// The rounded clip of the nearest ClipChildren ancestor travels down to every descendant's draws.
			n.ClipRadius = 0;
			if (n.Parent != k_None) {
				const auto& parent = Nodes[n.Parent];
				const auto& pw = parent.Spec;
				const bool shaped = (pw.Type == Kind::Path && !parent.Label.empty()) || (pw.Type == Kind::Image && pw.Texture)
					|| pw.RadiusTopLeft != 0 || pw.RadiusTopRight != 0 || pw.RadiusBottomRight != 0 || pw.RadiusBottomLeft != 0;
				n.ClipOwner = k_None;
				if ((pw.Options & ClipChildren) && shaped) {
					n.ClipOwner = n.Parent;
				} else if (pw.Options & ClipChildren) {
					n.ClipShape = parent.Bounds;
					n.ClipRadius = std::min(CornerRadius(parent), std::min(parent.Bounds.Width, parent.Bounds.Height) * .5f);
				} else {
					n.ClipShape = parent.ClipShape;
					n.ClipRadius = parent.ClipRadius;
					n.ClipOwner = parent.ClipOwner;
				}
			}
			if (visible) {
				if (n.Field) Wrap(n, n.Bounds.Width);
				Visible.push_back(index);
				if (!n.Disabled && n.Alpha > 0 && !(w.Options & Headless)
					&& (Control(w.Type) || w.Type == Kind::Scroll || (w.Options & (BlockPointer | Draggable | DropTarget | PointerEvents))
						|| (w.Type == Kind::RichText && n.Rich && !n.Rich->Links.empty())))
					Interactive.push_back(index);
			}
			Rect inner{ n.Bounds.X + w.Padding, n.Bounds.Y + w.Padding,
				std::max(0.f, n.Bounds.Width - 2 * w.Padding), std::max(0.f, n.Bounds.Height - 2 * w.Padding) };
			// A folding widget's children keep their full layout; its bounds cut them.
			if (n.FoldTime >= 0 && (w.Options & Fold)) inner.Height = std::max(inner.Height, n.FoldNatural * n.Transform.Scale - 2 * w.Padding);
			const bool row = w.Type == Kind::Row || n.Across(), scroll = w.Type == Kind::Scroll;
			if (w.Type == Kind::Wrap) { WrapRows(n, inner, true); return; }
			if (w.Type == Kind::Grid) { GridRows(n, inner, true); return; }
			if (w.Type == Kind::Split) { ArrangeSplit(index, inner); return; }
			const bool flow = row || scroll || w.Type == Kind::Column;
			if (!flow) {
				// A scroll content stack often holds thousands of fixed rows. Resolve has cleared their
				// clips already. Accessibility and ScrollIntoView request complete bounds separately.
				const bool cull = !CompleteBounds && !Transfer.Source && !n.Turned() && w.Type == Kind::Stack
					&& n.Parent != k_None && Nodes[n.Parent].Spec.Type == Kind::Scroll;
				for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
					if (cull) {
						const auto& child = Nodes[c];
						const auto& spec = child.Spec;
						const float y = inner.Y + spec.Y;
						if ((y >= n.Clip.Y + n.Clip.Height || y + spec.Height <= n.Clip.Y)
							&& spec.Height > 0 && !spec.HeightPercent && !spec.MinHeight && !spec.Aspect
							&& !spec.AlignY && !spec.Options && !child.Animated && !child.Transform.Y
							&& child.Transform.Scale == 1 && !spec.TextOutline && spec.Type != Kind::Line && spec.Type != Kind::Path
							&& c != Press && c != Drag) continue;
					}
					Arrange(c, inner, n.Clip);
				}
				return;
			}
			float fixed = 0, weights = 0;
			int count = 0;
			auto percent = [&](const Node& child) { return row ? child.Spec.WidthPercent : child.Spec.HeightPercent; };
			// Percent children take a fixed share of the inner size; only zero-size children split what is left.
			auto fills = [&](const Node& child) {
				return !scroll && (row ? child.Spec.Width : child.Spec.Height) == 0 && percent(child) <= 0;
			};
			auto extent = [&](const Node& child) {
				float size = row ? child.Spec.Width : child.Spec.Height;
				if (percent(child) > 0) size = (row ? inner.Width : inner.Height) * percent(child) * .01f;
				else if (size < 0 || (scroll && !size)) size = row ? child.NaturalWidth : child.NaturalHeight;
				return row ? Limit(size, child.Spec.MinWidth, child.Spec.MaxWidth) : Limit(size, child.Spec.MinHeight, child.Spec.MaxHeight);
			};
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
				const auto& child = Nodes[c];
				if (child.Spec.Options & Hidden) continue;
				if (count++) fixed += w.Gap;
				if (fills(child)) weights += child.Spec.Weight;
				else fixed += extent(child);
			}
			const float remaining = (row ? inner.Width : inner.Height) - fixed;
			float share = 0;
			auto lower = [&](const Node& child) { return row ? child.Spec.MinWidth : child.Spec.MinHeight; };
			auto upper = [&](const Node& child) { return row ? child.Spec.MaxWidth : child.Spec.MaxHeight; };
			std::vector<std::pair<uint32_t, float>> frozen;
			share = ShareRoom(n, remaining, weights, fills, lower, upper, frozen);
			auto frozenAt = [&](uint32_t c) { return FrozenAt(frozen, c); };
			n.Limit = scroll ? std::max(0.f, -remaining) : 0;
			if (ShowsBar(n)) {
				const Rect content = ContentArea(n);
				if (row) inner.Height = std::max(0.f, content.Height - 2 * w.Padding);
				else {
					inner.X = content.X + w.Padding;
					inner.Width = std::max(0.f, content.Width - 2 * w.Padding);
					if (n.Reflow) {
						MeasureHeight(n, content.Width);
						fixed = std::max(0, count - 1) * w.Gap;
						for (auto c = n.First; c != k_None; c = Nodes[c].Next)
							if (!(Nodes[c].Spec.Options & Hidden)) fixed += extent(Nodes[c]);
						n.Limit = std::max(0.f, fixed - inner.Height);
					}
				}
			}
			const Rect childClip = ContentClip(n);
			n.Offset = std::clamp(n.Offset, 0.f, n.Limit);
			float cursor = -n.Offset;
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) {
				const auto& child = Nodes[c];
				if (child.Spec.Options & Hidden) continue;
				const float* held = fills(child) ? frozenAt(c) : nullptr;
				const float length = held ? *held : fills(child) ? share * child.Spec.Weight : extent(child);
				Rect slot = inner;
				if (row) { slot.X = n.Rtl ? inner.X + inner.Width - cursor - length : inner.X + cursor; slot.Width = length; }
				else { slot.Y += cursor; slot.Height = length; }
				Arrange(c, slot, childClip, row ? length : -1, row ? -1 : length);
				cursor += length + w.Gap;
			}
		}
		// A transparent fill stack with independent leaves has no sibling layout dependencies.
		// Cache the extent of fixed leaves so resizing inside the free margin only touches the root.
		bool StackChecked = false, SimpleStack = false;
		float StackWidth = 0, StackHeight = 0;
		std::vector<uint32_t> Flexible;
		static bool SimpleLeaf(const Widget& w) {
			return (w.Type == Kind::Button || w.Type == Kind::Progress || w.Type == Kind::Text || w.Type == Kind::Box)
				&& !(w.Options & ~uint32_t(Disabled)) && !w.Style && !w.Material && !w.ShadowColor && w.BorderWidth <= 0
				&& !w.BorderSweep && !w.TextOutline && !w.BackdropBlur && !w.Refraction && !Filtered(w) && w.Overflow == TextOverflow::Clip
				&& !w.Aspect;
		}

		void TrackLeaf(uint32_t i) {
			const auto& n = Nodes[i];
			const auto& w = n.Spec;
			if (!w.Width || !w.Height || w.WidthPercent || w.HeightPercent || w.AlignX || w.AlignY)
				Flexible.push_back(i);
			else {
				StackWidth = std::max(StackWidth, n.Bounds.X + n.Bounds.Width);
				StackHeight = std::max(StackHeight, n.Bounds.Y + n.Bounds.Height);
			}
		}

		bool CheckStack() {
			Flexible.clear();
			StackWidth = StackHeight = 0;
			if (Nodes.empty() || Palette.BorderWidth || !Palette.Surface || Surface.Width <= 0 || Surface.Height <= 0) return false;
			const auto& root = Nodes.front();
			const auto& r = root.Spec;
			Widget plain{ .Id = r.Id };
			plain.ZIndex = r.ZIndex;
			plain.Foreground = r.Foreground;
			plain.Accent = r.Accent;
			plain.FontSize = r.FontSize;
			if (r != plain || root.Bounds != Surface || root.Turned() || root.Transform.Scale != 1 || !root.Label.empty()) return false;
			for (uint32_t i = 1; i < Nodes.size(); ++i) {
				const auto& n = Nodes[i];
				if (n.Parent != 0 || !SimpleLeaf(n.Spec) || n.Field || n.Turned() || n.Transform.Rotation
					|| n.Transform.X || n.Transform.Y || n.Transform.Scale != 1 || n.Animated)
					return false;
				TrackLeaf(i);
			}
			return true;
		}

		bool CanPatchStack() {
			if (LayoutDirty || PaintDirty || Focus != k_None || Popup != k_None || Transfer.Source || TipShown
				|| !Ghosts.empty() || Transiting || Folding || FlipsPending || HasTransitions) return false;
			if (!StackChecked) {
				SimpleStack = CheckStack();
				StackChecked = true;
			}
			return SimpleStack;
		}

		bool PatchStack(Rect area, bool font) {
			if (!(area.Width > 0 && area.Height > 0) || !CanPatchStack()) return false;
			auto& root = Nodes.front();
			root.Bounds = root.Clip = root.TurnClip = area;
			if (font) root.Size = root.Spec.FontSize ? root.Spec.FontSize : Palette.FontSize;
			bool visibilityChanged = false;
			auto update = [&](Node& n) {
				const auto& w = n.Spec;
				if (font) {
					if (w.FontSize || n.Size == root.Size) return;
					n.Size = root.Size;
					if (w.Width < 0 || w.Height < 0) MeasureNatural(n);
				}
				n.Bounds = Slot(n, area);
				if (font) {
					StackWidth = std::max(StackWidth, n.Bounds.X + n.Bounds.Width);
					StackHeight = std::max(StackHeight, n.Bounds.Y + n.Bounds.Height);
				}
				n.TurnClip = area;
				n.Clip = Intersect(area, n.Bounds);
				const bool visible = n.Clip.Width > 0 && n.Clip.Height > 0;
				visibilityChanged |= visible != (n.CmdBegin != k_None);
				if (!visible || visibilityChanged) return;
				for (auto j = n.CmdBegin; j < n.CmdEnd; ++j) {
					auto& draw = Commands[j];
					draw.Clip = n.Clip;
					draw.Bounds = n.Bounds;
					if (j == n.Fill) draw.Bounds.Width *= n.Current;
					if (j == n.LabelDraw) {
						draw.FontSize = n.Size;
						draw.Bounds.X += w.Padding;
						draw.Bounds.Width = std::max(0.f, n.Bounds.Width - 2 * w.Padding);
					}
				}
				++Counters.Patches;
			};
			if (font || std::min(Surface.Width, area.Width) < StackWidth || std::min(Surface.Height, area.Height) < StackHeight) {
				for (size_t i = 1; i < Nodes.size(); ++i) update(Nodes[i]);
			} else {
				for (auto i : Flexible) update(Nodes[i]);
			}

			Surface = area;
			HitDirty = true;
			if (visibilityChanged) {
				Visible.clear();
				Interactive.clear();
				Visible.push_back(0);
				for (uint32_t i = 1; i < Nodes.size(); ++i) {
					const auto& n = Nodes[i];
					if (!n.Clip.Width || !n.Clip.Height) continue;
					Visible.push_back(i);
					if (n.Spec.Type == Kind::Button && !n.Disabled && n.Alpha > 0) Interactive.push_back(i);
				}
				if (HasZ) ApplyZOrder();
				PaintDirty = true;
			}
			return true;
		}

		void ChangeTheme(const Theme& theme) {
			const auto old = Palette;
			Palette = theme;
			if (!theme.Surface || !old.Surface) StackChecked = false;
			if (old.Radius != theme.Radius || old.BorderWidth != theme.BorderWidth || old.Transition != theme.Transition
				|| old.ScrollbarWidth != theme.ScrollbarWidth) {
				MeasureDirty = LayoutDirty = true;
				return;
			}
			if (old.FontSize != theme.FontSize && !PatchStack(Surface, true)) {
				MeasureDirty = LayoutDirty = true;
				return;
			}
			auto colors = old;
			colors.FontSize = theme.FontSize;
			if (colors == theme || MeasureDirty) return;
			const bool patch = old.Surface && theme.Surface && !Fading && Hover == k_None && Press == k_None
				&& Fingers.empty() && CanPatchStack();
			if (!patch) PaintDirty = true;
			const bool inherit = old.Accent != theme.Accent || old.Foreground != theme.Foreground || old.Link != theme.Link;
			if (!inherit && !patch) return;
			for (auto& n : Nodes) {
				if (inherit) InheritColors(n);
				if (!patch || n.CmdBegin == k_None) continue;
				auto color = [&](uint32_t rgba) {
					return (rgba & ~255u) | uint32_t((rgba & 255) * n.Alpha * (n.Disabled ? .5f : 1.f));
				};
				const auto& w = n.Spec;
				if (old.Surface != theme.Surface && !w.Background && (w.Type == Kind::Button || w.Type == Kind::Progress)) {
					auto& body = Commands[n.CmdBegin];
					body.Color = body.Fade < 1 ? theme.Surface : color(theme.Surface);
					++Counters.Patches;
				}
				if (old.Accent != theme.Accent && n.Fill != k_None) {
					Commands[n.Fill].Color = color(n.Accent);
					++Counters.Patches;
				}
				if (old.Foreground != theme.Foreground && n.LabelDraw != k_None) {
					Commands[n.LabelDraw].Color = color(n.Ink);
					++Counters.Patches;
				}
			}
		}

		void Resolve(bool includeClipped = false) {
			if (!LayoutDirty && (!includeClipped || CompleteBounds)) return;
			StackChecked = false;
			CompleteBounds = includeClipped;
			Visible.clear();
			Interactive.clear();
			if (MeasureDirty) MeasureNodes();
			else for (auto& n : Nodes) n.Clip = {};
			MeasureDirty = false;
			for (uint32_t i = 0; i < Nodes.size(); ++i)
				if (Nodes[i].Parent == k_None) Arrange(i, Surface, Surface);
			if (HasZ) ApplyZOrder();
			ModalRoot = k_None;
			for (auto i : Visible)
				if ((Nodes[i].Spec.Options & (Modal | Popover)) && Nodes[i].Alpha > 0) ModalRoot = i;
			// Widgets this layout did not reach keep their new slot without a slide.
			if (FlipsPending) {
				FlipsPending = false;
				for (auto& n : Nodes) n.FlipPending = false;
			}
			if (Focus != k_None && (!Nodes[Focus].Clip.Width || !Nodes[Focus].Clip.Height || !Nodes[Focus].Alpha))
				Select(k_None);
			if (Popup != k_None && !MenuOpen && (!InsideModal(Popup) || !Nodes[Popup].Clip.Width || !Nodes[Popup].Clip.Height))
				ClosePopup();
			if (Popup != k_None) HighlightChoice(Highlight);
			LayoutDirty = false;
			PaintDirty = HitDirty = true;
			++Counters.Layouts;
		}

		void Patch(Node& n) {
			const auto type = n.Spec.Type;
			// Marks, dots and segment pills are several draws; repaint them instead of patching.
			if (type == Kind::Checkbox || type == Kind::Radio || Segments(type)) { PaintDirty = true; return; }
			// Glass parts change shape and tint with the value; repaint them.
			if (n.Spec.BackdropBlur > 0 || n.Spec.Refraction > 0) { PaintDirty = true; return; }
			// A line's direction and a path's dash offset have no draw to patch; turned parts lie around the turn's center.
			if (type == Kind::Line || type == Kind::Path || n.Turned()) { PaintDirty = true; return; }
			if (LayoutDirty || PaintDirty || !n.Clip.Width || !n.Clip.Height || n.Fill == k_None) return;
			auto& fill = Commands[n.Fill];
			const float along = n.Rtl ? 1 - n.Current : n.Current;
			if (type == Kind::Toggle) {
				fill.Color = SwitchFill(n.FillColor, n.Current);
				auto& knob = Commands[n.Thumb];
				// A hovered or pressed knob is larger; it stays centered on its slide position.
				knob.Bounds.X = SwitchKnobX(n.Track, along) - (knob.Bounds.Width - (n.Track.Height - 2 * SwitchInset(n.Track))) * .5f;
				++Counters.Patches;
				return;
			}
			fill.Bounds.Width = type == Kind::Slider ? SliderFill(n.Bounds, n.Current) : n.Bounds.Width * n.Current;
			if (n.Rtl) fill.Bounds.X = n.Bounds.X + n.Bounds.Width - (type == Kind::Slider ? SliderKnob(n.Bounds) * .5f : 0.f) - fill.Bounds.Width;
			if (n.Thumb != k_None) {
				auto& thumb = Commands[n.Thumb];
				// A grown slider knob stays centered where the base knob would be.
				const float base = type == Kind::Slider ? SliderKnob(n.Bounds) : thumb.Bounds.Width;
				const float moved = n.Bounds.X + (n.Bounds.Width - base) * along - (thumb.Bounds.Width - base) * .5f - thumb.Bounds.X;
				thumb.Bounds.X += moved;
				if (n.Ring != k_None) Commands[n.Ring].Bounds.X += moved;
			}
			++Counters.Patches;
		}
		void Change(uint32_t index, float value, bool user) {
			auto& n = Nodes[index];
			if (user && (n.Spec.Options & ReadOnly)) return;
			value = n.Value(value);
			if (n.Target == value) return;
			n.Target = value;
			if (n.IsDropdown()) {
				n.Current = value;
				PaintDirty = true;
			} else if (n.ValueDuration(Palette.Transition) > 0 && !(user && n.Spec.Type == Kind::Slider)) {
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
			const Pose old = node.Transform;
			node.Transform = pose;
			if (old.X != pose.X || old.Y != pose.Y || old.Scale != pose.Scale || old.Rotation != pose.Rotation || old.Opacity != pose.Opacity) {
				if (old.Opacity != pose.Opacity || !ArrangeLeaf(uint32_t(&node - Nodes.data()), false)) LayoutDirty = true;
			}
		}
		// Copies the channels in `mask` from `from` onto `to`.
		static Pose Blend(Pose to, const Pose& from, uint32_t mask) {
			if (mask & ChannelX) to.X = from.X;
			if (mask & ChannelY) to.Y = from.Y;
			if (mask & ChannelScale) to.Scale = from.Scale;
			if (mask & ChannelOpacity) to.Opacity = from.Opacity;
			if (mask & ChannelRotation) to.Rotation = from.Rotation;
			return to;
		}
		// Removed Animated subtrees keep their last draws as a fading ghost. The topmost removed widget owns it.
		void CaptureGhosts(const std::vector<Node>& next, const KeyIndex& nextIndex) {
			auto kept = [&](uint32_t j) {
				const auto i = nextIndex.Get(Nodes[j].Spec.Id);
				return i != k_None && next[i].Spec.Type == Nodes[j].Spec.Type;
			};
			for (uint32_t j = 0; j < Nodes.size(); ++j) {
				const auto& n = Nodes[j];
				if (!n.Animated || n.CmdBegin == k_None || kept(j)) continue;
				if (n.Parent != k_None && Nodes[n.Parent].Animated && !kept(n.Parent)) continue;
				Ghost ghost;
				auto collect = [&](auto& self, uint32_t k) -> void {
					const auto& node = Nodes[k];
					if (node.CmdBegin != k_None) {
						for (uint32_t c = node.CmdBegin; c < node.CmdEnd && c < Commands.size(); ++c) {
							Draw draw = Commands[c];
							if (!draw.Text.empty()) draw.Text = *ghost.Texts.emplace_back(std::make_unique<std::string>(draw.Text));
							if (!draw.MaskPath.empty()) draw.MaskPath = *ghost.Texts.emplace_back(std::make_unique<std::string>(draw.MaskPath));
							if (!draw.Stops.empty()) draw.Stops = *ghost.Texts.emplace_back(std::make_unique<std::string>(draw.Stops));
							ghost.Draws.push_back(draw);
						}
					}
					for (auto child = node.First; child != k_None; child = Nodes[child].Next) self(self, child);
				};
				collect(collect, j);
				if (!ghost.Draws.empty()) Ghosts.push_back(std::move(ghost));
			}
		}
		// Only runs node loops while something moves, so an idle document stays free.
		void AdvanceTransitions(float dt) {
			const float transition = Palette.Transition;
			if (Transiting) {
				bool active = false;
				for (auto& n : Nodes) {
					for (float* time : { &n.EnterTime, &n.SlideTime }) {
						if (*time < 0) continue;
						*time += dt;
						if (*time >= transition) *time = -1;
						else active = true;
					}
				}
				// One more layout settles everything in its final slot.
				LayoutDirty = true;
				Transiting = active;
			}
			if (Folding) {
				bool active = false;
				for (auto& n : Nodes) {
					if (n.FoldTime < 0) continue;
					n.FoldTime += dt;
					if (n.FoldTime < FoldSeconds()) { active = true; continue; }
					n.FoldTime = -1;
					// A closed fold hides now, so its subtree leaves layout, input and semantics.
					if (n.FoldClosing) { n.FoldClosing = false; n.Spec.Options |= Hidden; }
				}
				// Heights feed the parents' measured sizes, so the fold measures again; one more pass settles it.
				MeasureDirty = LayoutDirty = true;
				Folding = active;
			}
			if (!Ghosts.empty()) {
				for (auto& ghost : Ghosts) ghost.Time += dt;
				std::erase_if(Ghosts, [&](const Ghost& ghost) { return ghost.Time >= transition; });
				PaintDirty = true;
			}
			if (Fading) {
				bool active = false;
				auto blend = [&](float& mix, bool on, float seconds) {
					const float target = on ? 1.f : 0.f;
					if (mix == target) return;
					const float step = transition > 0 ? dt / seconds : 1.f;
					mix = mix < target ? std::min(target, mix + step) : std::max(target, mix - step);
					if (mix != target) active = true;
				};
				for (size_t j = 0; j < Fades.size();) {
					const auto i = Fades[j];
					auto& n = Nodes[i];
					blend(n.HoverMix, n.HoverOn, .12f);
					const float held = n.Spec.Type == Kind::Checkbox ? .14f : .28f;
					blend(n.PressMix, n.PressOn, LiquidPress(n.Spec) ? held : .15f);
					if (!Repaint(i)) PaintDirty = true;
					if (n.HoverMix == float(n.HoverOn) && n.PressMix == float(n.PressOn)) {
						n.QueuedFade = false;
						Fades[j] = Fades.back();
						Fades.pop_back();
					} else ++j;
				}
				Fading = active;
			}
		}
		void Advance(float dt) {
			Clock += dt;
			for (auto& p : Pointers) {
				if (p.Long || Clock - p.Start < .5 || std::hypot(p.X - p.StartX, p.Y - p.StartY) >= 10) continue;
				p.Long = true;
				if (const auto i = Find(p.Id); i != k_None) Emit(i, EventType::LongPress, 0, p.Finger < 0 ? 0 : Key(p.Finger), p.X, p.Y);
			}
			if (TipNode != k_None && !TipShown && !TipBlocked) {
				TipTime += dt;
				// A finger shows the hint sooner, since holding it is already deliberate.
				if (TipTime >= (TipTouch ? .45f : .6f)) { TipShown = true; PaintDirty = true; }
			}
			// Spinners redraw while visible; their dots step twelve times a second.
			if (Spinning && std::floor((Clock - dt) * 12) != std::floor(Clock * 12)) PaintDirty = true;
			if (Sweeping) PaintDirty = true;
			if (BarsFading) {
				BarsFading = false;
				for (auto& n : Nodes)
					if (n.BarAge < 1) { n.BarAge += dt; BarsFading = true; }
				if (TouchBars) PaintDirty = true;
			}
			// Friction halves a fling's speed about every 0.15 s; it stops at the scroll limits.
			std::erase_if(Flings, [&](Fling& f) {
				const auto i = Find(f.Id);
				if (i == k_None || dt <= 0) return i == k_None;
				const float before = Nodes[i].Offset;
				ScrollTo(i, before + f.Velocity * dt, true);
				f.Velocity *= std::exp(-4.5f * dt);
				return std::abs(f.Velocity) < 25 || Nodes[i].Offset == before;
			});
			if (Editing() && BlinkPeriod() > 0) {
				const bool visible = CaretOn();
				Blink = std::fmod(Blink + dt, BlinkPeriod());
				if (visible != CaretOn()) PaintDirty = true;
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
				const Pose now{ std::lerp(a.X,b.X,t), std::lerp(a.Y,b.Y,t), std::max(0.f, std::lerp(a.Scale,b.Scale,t)),
					Unit(std::lerp(a.Opacity,b.Opacity,t)), std::lerp(a.Rotation,b.Rotation,t) };
				Apply(Nodes[index], Blend(Nodes[index].Transform, now, motion.Mask));
				if (done) {
					Emit(index, EventType::AnimationEnd);
					motion = Motions.back();
					Motions.pop_back();
				} else ++i;
			}
			AdvanceTransitions(dt);
			for (size_t i = 0; i < Animations.size();) {
				auto& n = Nodes[Animations[i]];
				n.Elapsed += dt;
				const float duration = n.ValueDuration(Palette.Transition);
				const float t = duration > 0 ? Unit(n.Elapsed / duration) : 1;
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
			n.BarAge = 0;
			BarsFading = true;
			LayoutDirty = true;
			if (user) Emit(index, EventType::Scroll, offset);
		}
		bool IsTitleBarButton(uint32_t i) const {
			return i != k_None && Nodes[i].Spec.Type == Kind::Button && (Nodes[i].Spec.Options & TitleBarButton);
		}
		void Pick(float x, float y) {
			if (!HitDirty && x == LastX && y == LastY) return;
			LastX = x;
			LastY = y;
			HitDirty = false;
			Hit = WheelTarget = k_None;
			for (auto it = Interactive.rbegin(); it != Interactive.rend(); ++it) {
				if (!InsideModal(*it) || !Hits(*it, x, y)) continue;
				Hit = *it;
				for (auto i = Hit; i != k_None; i = Nodes[i].Parent)
					if (Nodes[i].Spec.Type == Kind::Scroll) { WheelTarget = i; break; }
				break;
			}
			// A context menu can cover the window with a transparent dismissal surface.
			if (ModalRoot != k_None && (Nodes[ModalRoot].Spec.Options & (Modal | Popover)) == Popover
				&& ((Hit == k_None && !Hits(ModalRoot, x, y))
					|| (Hit != k_None && Nodes[Hit].Spec.Type == Kind::Stack && (Nodes[Hit].Spec.Options & ExcludeSemantics)))) {
				for (auto it = Interactive.rbegin(); it != Interactive.rend(); ++it) {
					if (!IsTitleBarButton(*it) || !Hits(*it, x, y)) continue;
					Hit = *it;
					WheelTarget = k_None;
					break;
				}
			}
			if (Hover != Hit) {
				const auto previous = Hover;
				Hover = Hit;
				if ((previous != k_None && !Repaint(previous)) || (Hover != k_None && !Repaint(Hover))) PaintDirty = true;
			}
			bool overSwitch = false;
			if (Hit != k_None && (Nodes[Hit].Spec.Type == Kind::Toggle || Nodes[Hit].Spec.Type == Kind::Slider)) {
				const auto& n = Nodes[Hit];
				float lx = x, ly = y;
				ToLayout(Hit, lx, ly);
				if (n.Spec.Type == Kind::Toggle) overSwitch = n.Track.Contains(lx, ly);
				else {
					const Rect b = n.Bounds;
					const float knob = SliderKnob(b), along = n.Rtl ? 1 - n.Current : n.Current;
					overSwitch = Rect{ b.X + (b.Width - knob) * along, b.Y + (b.Height - knob) * .5f, knob, knob }.Contains(lx, ly);
				}
			}
			if (overSwitch != HoverSwitch) { HoverSwitch = overSwitch; PaintDirty = true; }
			const int segment = Hit != k_None && Segments(Nodes[Hit].Spec.Type) ? SegmentAt(Hit, x, y) : -1;
			if (segment != HoverSegment) { HoverSegment = segment; PaintDirty = true; }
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
					// Right-to-left horizontal lists start at the right edge, so their distances run leftwards.
					const bool mirrored = p.Across() && p.Rtl;
					const float start = mirrored ? p.Bounds.X + p.Bounds.Width - (rect.X + rect.Width) - p.Spec.Padding
						: p.Axis(rect.X - p.Bounds.X, rect.Y - p.Bounds.Y) - p.Spec.Padding;
					const float end = start + p.Axis(rect.Width, rect.Height)
						- (p.Axis(p.Bounds.Width, p.Bounds.Height) - 2 * p.Spec.Padding);
					const float delta = start < 0 ? start : std::min(start, std::max(0.f, end));
					const float offset = std::clamp(p.Offset + delta, 0.f, p.Limit);
					if (offset != p.Offset) {
						changes[count++] = { i, offset };
						(p.Across() ? rect.X : rect.Y) += mirrored ? offset - p.Offset : p.Offset - offset;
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
			// Links of a focused rich text come before the next widget.
			if (StepLink(backwards)) return;
			const auto count = TabOrder.size();
			size_t pos = std::find(TabOrder.begin(), TabOrder.end(), Focus) - TabOrder.begin();
			if (pos == count && backwards) pos = 0;
			for (size_t step = 0; step < count; ++step) {
				pos = backwards ? (pos ? pos - 1 : count - 1) : (pos + 1 >= count ? 0 : pos + 1);
				const auto i = TabOrder[pos];
				if (InsideModal(i) && BringIntoView(i, true)) { Select(i); EnterLinks(backwards); return; }
			}
		}
		// Pad insets the rows inside the rounded panel; Gap separates the panel from its field.
		struct Menu { Rect Box; float Step; int Rows; float Pad; };
		Menu PopupArea() const {
			constexpr float pad = 6, gap = 6;
			const auto& n = Nodes[Popup];
			Rect b = n.Clip;
			if (MenuOpen) {
				// Menus open at the pointer, as wide as their longest item, toward the start edge's opposite side.
				UseFont(n);
				float widest = 0;
				for (int j = 0; j < PopupCount(); ++j) widest = std::max(widest, Width(PopupChoice(j), n.Size));
				const float width = std::min(Surface.Width, std::max(160.f, widest + 48 + 2 * pad));
				const float x = n.Rtl ? MenuX - width : MenuX;
				b = { std::clamp(x, 0.f, std::max(0.f, Surface.Width - width)), MenuY - gap, width, 0 };
			}
			const float bottom = b.Y + b.Height + gap;
			const float above = b.Y - gap, below = Surface.Height - bottom;
			const float step = std::min(Surface.Height, std::max(28.f, n.LineHeight() + 8));
			const int want = std::min(8, PopupCount());
			const bool up = below < want * step + 2 * pad && above > below;
			const float space = (up ? above : below) - 2 * pad;
			const int rows = std::clamp(int(space / step), 1, want);
			const float height = rows * step + 2 * pad;
			const float y = std::clamp(up ? above - height : bottom, 0.f, std::max(0.f, Surface.Height - height));
			return { { b.X, y, b.Width, height }, step, rows, pad };
		}
		void HighlightChoice(int index) {
			const int count = PopupCount();
			const int rows = PopupArea().Rows;
			Highlight = std::clamp(index, 0, count - 1);
			FirstChoice = std::clamp(FirstChoice, std::max(0, Highlight - rows + 1), std::min(Highlight, count - rows));
			PaintDirty = true;
		}
		bool OpenPopup(uint32_t i) {
			auto& n = Nodes[i];
			if (n.Disabled || (n.Spec.Options & ReadOnly) || !n.IsDropdown() || n.Choices->empty() || !n.Clip.Height || !n.Clip.Width) return false;
			if (Popup == i && !MenuOpen) return true;
			ClosePopup();
			Select(i);
			Press = Drag = Candidate = k_None;
			ThumbEnd(true);
			Fingers.clear();
			Popup = i;
			FirstChoice = 0;
			HighlightChoice(int(n.Target));
			Emit(i, EventType::Opened, n.Target);
			return true;
		}
		void AcceptChoice(int index) {
			if (MenuOpen) Emit(Popup, EventType::Select, float(index));
			else Change(Popup, float(index), true);
			ClosePopup();
		}
		void RoutePopup(const Input& input) {
			const auto menu = PopupArea();
			const bool inside = menu.Box.Contains(input.X, input.Y);
			const int row = inside ? FirstChoice + std::clamp(int((input.Y - menu.Box.Y - menu.Pad) / menu.Step), 0, menu.Rows - 1) : -1;
			if (input.Cancel || (input.Down && !inside)) { ClosePopup(); return; }
			if (input.Down) PressedChoice = row;
			if (input.Up && PressedChoice >= 0) {
				if (PressedChoice == row) AcceptChoice(row);
				PressedChoice = -1;
				return;
			}
			if (input.Activate) { AcceptChoice(Highlight); return; }
			if (input.Wheel) {
				const int count = PopupCount();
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
			Emit(i, EventType::DragStart, keyboard ? 1.f : 0.f, 0, x, y);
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
				if (!Hits(*it, x, y) || n.Spec.Id == Transfer.Source) continue;
				if (Accepts(*it)) return SetTarget(*it);
				if (n.Spec.Options & BlockPointer) break;
			}
			SetTarget(k_None);
		}
		void EndDrag(bool drop) {
			const auto source = Find(Transfer.Source);
			if (drop && Transfer.Target) {
				Emit(Find(Transfer.Target), EventType::Drop, 0, Transfer.Source, Transfer.X, Transfer.Y);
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
		// Which segment of a Segmented or Tabs widget a screen point falls on.
		int SegmentAt(uint32_t index, float x, float y) const {
			const auto& n = Nodes[index];
			const int count = int(n.Choices->size());
			if (!count || n.Bounds.Width <= 0) return -1;
			ToLayout(index, x, y);
			const int at = std::clamp(int((x - n.Bounds.X) / (n.Bounds.Width / count)), 0, count - 1);
			return n.Rtl ? count - 1 - at : at;
		}
		// Pointer activations pass where they landed; keys and screen readers pass a negative x.
		void Activate(uint32_t index, float x = -1, float y = -1) {
			auto& n = Nodes[index];
			if (n.IsDropdown()) {
				if (Popup == index) AcceptChoice(Highlight);
				else OpenPopup(index);
				return;
			}
			if (n.Choices) {
				const int count = int(n.Choices->size());
				if (count) Change(index, x >= 0 ? float(SegmentAt(index, x, y)) : float((int(n.Target) + 1) % count), true);
				return;
			}
			if (n.Spec.Type == Kind::Radio) {
				if (n.Target >= .5f || (n.Spec.Options & ReadOnly)) return;
				// Radios under one parent form a group: choosing one clears the others.
				Change(index, 1, true);
				if (n.Parent != k_None)
					for (auto c = Nodes[n.Parent].First; c != k_None; c = Nodes[c].Next)
						if (c != index && Nodes[c].Spec.Type == Kind::Radio && Nodes[c].Target != 0) Change(c, 0, true);
				return;
			}
			if (n.Spec.Type == Kind::Toggle || n.Spec.Type == Kind::Checkbox) Change(index, n.Target < .5f ? 1.f : 0.f, true);
			if (n.Spec.Type == Kind::Button || n.Spec.Type == Kind::Link) Emit(index, EventType::Click);
			// A focused link of a rich text opens instead of submitting its field.
			if (x < 0 && index == Focus && FocusLink && ActivateLink()) return;
			if (n.Spec.Type == Kind::TextField) Emit(index, EventType::Submitted);
			if (n.Spec.Type == Kind::RichText && x >= 0) OpenLink(index, x, y);
		}
		// A toggle's knob can be dragged: it follows the pointer sideways, and on release the toggle settles on the side
		// the knob is nearer. A press that does not move stays a tap that flips it. Finger -1 is the mouse.
		uint32_t ThumbNode = k_None;
		int64_t ThumbFinger = 0;
		float ThumbX = 0, ThumbValue = 0;
		bool ThumbMoved = false;
		void ThumbBegin(uint32_t index, int64_t finger, float x, float y) {
			auto& n = Nodes[index];
			if (n.Spec.Type != Kind::Toggle || n.Disabled || (n.Spec.Options & ReadOnly) || n.Track.Width <= n.Track.Height) return;
			ToLayout(index, x, y);
			const Rect t = n.Track;
			// The knob is picked up on the switch or just around it, not on the label beside it.
			if (x < t.X - 12 || x > t.X + t.Width + 12 || y < t.Y - 12 || y > t.Y + t.Height + 12) return;
			ThumbNode = index;
			ThumbFinger = finger;
			ThumbX = x;
			ThumbValue = n.Current;
			ThumbMoved = false;
		}
		void ThumbMove(float x, float y) {
			if (ThumbNode == k_None) return;
			auto& n = Nodes[ThumbNode];
			ToLayout(ThumbNode, x, y);
			const float moved = (x - ThumbX) * (n.Rtl ? -1.f : 1.f);
			if (!ThumbMoved && std::abs(moved) < 4) return;
			ThumbMoved = true;
			if (n.Animating) {
				std::erase(Animations, ThumbNode);
				n.Animating = false;
			}
			n.Current = Unit(ThumbValue + moved / std::max(1.f, n.Track.Width - n.Track.Height));
			PaintDirty = true;
		}
		// Settles a dragged knob; false when it never moved, so the release is an ordinary tap.
		bool ThumbEnd(bool cancel = false) {
			if (ThumbNode == k_None) return false;
			const auto index = ThumbNode;
			const bool moved = ThumbMoved;
			ThumbNode = k_None;
			ThumbMoved = false;
			if (!moved) return false;
			auto& n = Nodes[index];
			const float side = cancel ? n.Target : n.Current >= .5f ? 1.f : 0.f;
			if (side != n.Target) Change(index, side, true);
			else {
				// Back to where it was, eased like any value change.
				n.Start = n.Current;
				n.Elapsed = 0;
				if (!n.Animating) Animations.push_back(index);
				n.Animating = true;
			}
			PaintDirty = true;
			return true;
		}
		// Sliders take the pointer in their own unrotated frame and fill from the start edge.
		void SlideTo(uint32_t index, float x, float y) {
			const Rect b = Nodes[index].Bounds;
			if (b.Width <= 0) return;
			ToLayout(index, x, y);
			const float value = SliderValue(b, x);
			Change(index, Nodes[index].Rtl ? 1 - value : value, true);
		}
		Capture Route(const Input& input) {
			Resolve();
			if (!input.Enabled) {
				TrackTip(-1, -1, false);
				ClosePopup();
				ClearPreedit();
				if (Transfer.Source) EndDrag(false);
				Candidate = k_None;
				if (Hover != k_None || Press != k_None) PaintDirty = true;
				Hover = Press = Drag = k_None;
				BarHover = BarDrag = 0;
				ThumbEnd(true);
				HitDirty = true;
				return {};
			}
			if (Popup != k_None) {
				RoutePopup(input);
				if (Popup != k_None || !input.Down || input.Cancel) return { true, true };
				// Only a title bar button keeps the press that dismissed the menu.
				Pick(input.X, input.Y);
				if (!IsTitleBarButton(Hit)) return { true, true };
			}
			if (!Preedit.empty()) {
				if (input.Down || input.Cancel) ClearPreedit();
				if (!input.Down) return { false, true };
			}
			if (Transfer.Source && (input.Cancel || (KeyboardDrag && input.Down))) {
				EndDrag(false);
				return { true, true };
			}
			const bool moved = input.X != LastX || input.Y != LastY;
			const bool refreshTip = moved || HitDirty;
			Pick(input.X, input.Y);
			// Hover shows a hint after a rest; a held press (the first finger on phones) shows it sooner and then
			// does not count as a click.
			if (input.Down) { TrackTip(-1, -1, false); TrackTip(input.X, input.Y, true); }
			else if (refreshTip) TrackTip(input.X, input.Y, TipTouch && input.Held);
			const bool tipPress = TipShown && TipTouch;
			if (input.Up || input.Secondary) HideTip();
			// Split dividers: a mouse drag resizes the neighbours; hovering lights the divider.
			if (SplitDrag.Split && SplitDrag.Finger == -1) {
				if (input.Down || input.Held) MoveDivider(input.X, input.Y);
				if (input.Up || !(input.Held || input.Down)) { SplitDrag = {}; PaintDirty = true; }
				return { true, true };
			}
			if (moved || input.Down) {
				uint32_t split = k_None;
				int handle = -1;
				const bool over = input.X >= 0 && DividerAt(input.X, input.Y, split, handle);
				const Key hoverSplit = over ? Nodes[split].Spec.Id : 0;
				if (hoverSplit != HoverSplit || handle != HoverHandle) { HoverSplit = hoverSplit; HoverHandle = over ? handle : -1; PaintDirty = true; }
				if (over && input.Down) { BeginDivider(split, handle, input.X, input.Y, -1); return { true, true }; }
			}
			// A held scrollbar thumb follows the mouse even outside the bar, until the button is up.
			if (BarDrag) {
				const auto bar = Find(BarDrag);
				const bool visible = bar != k_None && ShowsBar(Nodes[bar]) && !Nodes[bar].Disabled && InsideModal(bar);
				if (visible && BarStep && input.Held && !input.Up && Clock >= BarRepeat) {
					StepBar(bar);
					BarRepeat = Clock + .06;
				} else if (visible && !BarStep && (input.Down || input.Held || input.Up)) MoveBar(bar, input.X, input.Y);
				if (!visible || input.Up || !(input.Held || input.Down)) { BarDrag = 0; BarStep = 0; PaintDirty = HitDirty = true; }
				return { true, true };
			}
			// The mouse hovering is not a finger: desktop bars come back after touch input.
			if (!k_TouchPlatform && TouchBars && moved && !input.Held && !input.Down && input.X >= 0) { TouchBars = false; PaintDirty = true; }
			if (input.X >= 0 || BarHover) {
				const auto bar = BarAt(input.X, input.Y);
				const Key over = bar == k_None ? 0 : Nodes[bar].Spec.Id;
				if (over != BarHover || (BarArrows && over && moved)) { BarHover = over; PaintDirty = true; }
				// The widget under the bar does not light up as hovered.
				if (bar != k_None && Hover != k_None) { Hover = k_None; PaintDirty = true; }
				if (bar != k_None && input.Down) { BeginBar(bar, input.X, input.Y); return { true, true }; }
			}
			if (input.Secondary && input.X >= 0) {
				// A right-click goes to the frontmost widget under the pointer, interactive or not.
				for (auto it = Visible.rbegin(); it != Visible.rend(); ++it) {
					if (!InsideModal(*it) || (Nodes[*it].Spec.Options & Headless) || Nodes[*it].Alpha <= 0 || !Hits(*it, input.X, input.Y)) continue;
					Emit(*it, EventType::ContextMenu, 0, 0, input.X, input.Y);
					break;
				}
			}
			// A press outside a modal or popover dismisses it.
			if (input.Down && ModalRoot != k_None && !Hits(ModalRoot, input.X, input.Y)) Emit(ModalRoot, EventType::Cancel);
			if (input.Down) {
				Candidate = Hit;
				while (Candidate != k_None && !(Nodes[Candidate].Spec.Options & Draggable)) Candidate = Nodes[Candidate].Parent;
				if (Candidate != k_None && (Nodes[Candidate].Spec.Options & ReadOnly)) Candidate = k_None;
				OriginX = input.X;
				OriginY = input.Y;
			}
			if (Candidate != k_None && !input.Down) {
				if ((input.Held || input.Up) && std::hypot(input.X - OriginX, input.Y - OriginY) > 5)
					BeginDrag(Candidate, OriginX, OriginY, false);
				if (input.Up || !input.Held) Candidate = k_None;
			}
			if (TouchDrag) { Candidate = k_None; return { true, true }; }
			if (Transfer.Source && !KeyboardDrag) {
				MoveDrag(input.X, input.Y);
				if (input.Up || !input.Held) EndDrag(input.Up);
				return { true, true };
			}
			const bool captured = Hit != k_None || Press != k_None || Drag != k_None || ModalRoot != k_None;
			bool consumed = false;
			if (Hit != k_None && Nodes[Hit].Field && input.Wheel != 0) {
				auto& n = Nodes[Hit];
				auto& f = *n.Field;
				const float limit = Unwrapped(n) ? 0.f : std::max(0.f, f.Total() + 8 - n.Bounds.Height);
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
			if (input.Down) TrackPointer(-1, Contact::Begin, input.X, input.Y);
			else if (input.Held) TrackPointer(-1, Contact::Move, input.X, input.Y);
			if (input.Up || (!input.Held && !input.Down)) TrackPointer(-1, Contact::End, input.X, input.Y);
			if (input.Down) {
				Flings.clear();
				Press = Hit;
				// Press feedback starts fading in now, even before the next paint notices the press.
				Fading = true;
				if (Hit != k_None) ThumbBegin(Hit, -1, input.X, input.Y);
				Drag = Hit != k_None && Nodes[Hit].Spec.Type == Kind::TextField ? k_None : WheelTarget;
				Dragging = false;
				if (Drag != k_None) {
					DragStart = Nodes[Drag].Axis(input.X, input.Y);
					DragOffset = DragLastOffset = Nodes[Drag].Offset;
					DragVelocity = 0;
					DragLastTime = Clock;
				}
				PressSegment = HoverSegment;
				PressOnChoice = Hit != k_None && PressSegment >= 0 && PressSegment == int(std::lround(Nodes[Hit].Target));
				Select(Hit != k_None && (Control(Nodes[Hit].Spec.Type) || (Nodes[Hit].Spec.Options & (Draggable | DropTarget))) ? Hit : k_None);
				PaintDirty = true;
			}
			if (Editing() && Press == Focus && (input.Down || input.Held))
				PlaceCaret(input.X, input.Y, !input.Down || input.Extend);
			float distance = Drag == k_None ? 0 : DragStart - Nodes[Drag].Axis(input.X, input.Y);
			if (Drag != k_None && Nodes[Drag].Across() && Nodes[Drag].Rtl) distance = -distance;
			if (ThumbNode != k_None && ThumbFinger == -1 && (input.Held || input.Up)) ThumbMove(input.X, input.Y);
			if (Drag != k_None && (Press == k_None || Nodes[Press].Spec.Type != Kind::Slider) && !(ThumbMoved && ThumbFinger == -1)
				&& (Dragging || std::abs(distance) > 5)) {
				Dragging = true;
				HideTip();
				if (Press != k_None) PaintDirty = true;
				Press = k_None;
				ScrollTo(Drag, DragOffset + distance, true);
				const double dt = Clock - DragLastTime;
				if (dt > 1e-4) {
					DragVelocity = DragVelocity * .5f + float((Nodes[Drag].Offset - DragLastOffset) / dt) * .5f;
					DragLastOffset = Nodes[Drag].Offset;
					DragLastTime = Clock;
				}
				if (input.Up && Clock - DragLastTime < .1) StartFling(Drag, DragVelocity);
			}
			if (Press != k_None && Nodes[Press].Spec.Type == Kind::Slider && (input.Down || input.Held || input.Up))
				SlideTo(Press, input.X, input.Y);
			const bool settled = ThumbFinger == -1 && (input.Up || (!input.Held && !input.Down)) && ThumbEnd();
			if ((input.Up || (!input.Held && !input.Down)) && (Press != k_None || Drag != k_None)) {
				if (input.Up && !settled && Press != k_None && Hit == Press && Nodes[Press].Spec.Type != Kind::TextField && !tipPress)
					Activate(Press, input.X, input.Y);
				// A click on a link of a rich field opens it when the field is read-only, or with Ctrl while editing.
				if (input.Up && Press != k_None && Press == Focus && Hit == Press && Nodes[Press].Rich && Anchor == Caret
					&& ((Nodes[Press].Spec.Options & ReadOnly) || input.Command))
					OpenLink(Press, input.X, input.Y);
				Press = Drag = k_None;
				PaintDirty = true;
			}
			const bool hadFocus = Focus != k_None;
			if (input.Cancel && ModalRoot != k_None) { Emit(ModalRoot, EventType::Cancel); Select(k_None); }
			else if (input.Cancel && hadFocus) { Emit(Focus, EventType::Cancel); Select(k_None); }
			else if (input.Next || input.Previous) MoveFocus(input.Previous);
			else if (input.Left || input.Right) {
				// Right to left, the arrow keys act on what they point at: Left moves forward and increases.
				const bool rtl = hadFocus ? Nodes[Focus].Rtl : !Nodes.empty() && Nodes[0].Rtl;
				const bool forward = input.Right != rtl;
				if (Editing()) {
					const auto& text = Nodes[Focus].Label;
					Caret = !input.Extend && Caret != Anchor ? (forward ? std::max(Caret, Anchor) : std::min(Caret, Anchor))
						: StepCaret(text, Caret, forward);
					SetCaret(Caret, input.Extend, !forward);
				} else if (hadFocus && Nodes[Focus].Spec.Type == Kind::Slider)
					Change(Focus, Nodes[Focus].Target + (forward ? .05f : -.05f), true);
				else if (hadFocus && Segments(Nodes[Focus].Spec.Type))
					Change(Focus, Nodes[Focus].Target + (forward ? 1.f : -1.f), true);
				else MoveFocus(!forward);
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
				case Kind::Button: case Kind::Link: return Role::Button;
				case Kind::Toggle: case Kind::Checkbox: case Kind::Radio: return Role::Toggle;
				case Kind::Segmented: case Kind::Tabs: return Role::Dropdown;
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
			if (Focusable(n)) actions |= uint32_t(Action::Focus);
			if (i == Popup || Transfer.Source == w.Id || i == Focus) actions |= uint32_t(Action::Cancel);
			if (w.Options & ReadOnly) return actions;
			if (w.Type == Kind::Button || w.Type == Kind::Link || w.Type == Kind::Toggle || w.Type == Kind::Checkbox || w.Type == Kind::Radio
				|| w.Type == Kind::TextField || (n.Choices && !n.Choices->empty()))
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
				if ((w.Type == Kind::Toggle || w.Type == Kind::Checkbox || w.Type == Kind::Radio) && n.Target >= .5f) state |= IsChecked;
				if (w.Options & Selected) state |= IsSelected;
				if (i == Popup) state |= IsExpanded;
				if (!n.Clip.Width || !n.Clip.Height) state |= IsOffscreen;
				// Rich text reads its images' alt texts.
				std::string_view label = n.Label;
				if (n.Rich && !(w.Options & Password)) {
					n.Rich->Spoken.clear();
					n.Rich->Speak(n.Rich->Spoken, n.Label, 0, int(n.Label.size()));
					label = n.Rich->Spoken;
				}
				const int links = (w.Options & (Hidden | Password)) ? 0 : LinkStops(n);
				// A focused link holds the focus in its widget's place.
				if (i == Focus && FocusLink >= 1 && FocusLink <= links) state &= ~uint32_t(IsFocused);
				std::string_view name = n.Name, text;
				if (n.Choices) text = n.Choice(i == Popup ? Highlight : int(n.Target));
				else if (w.Type == Kind::TextField) text = (w.Options & Password) ? std::string_view{} : label;
				else if (name.empty() && w.Type != Kind::Path) name = label;
				if (name.empty() && w.Type == Kind::Spinner) name = "Loading";
				Accessible.push_back({ w.Id, parent, n.Clip, SemanticRole(w.Type), state, ActionsFor(i),
					w.Type == Kind::Scroll ? n.Offset : n.Target, name, text });
				parent = w.Id;
				// Each link is a child of its own: its text as the name, focus and activation like a button.
				if (links) {
					n.Rich->LinkNames.clear();
					const std::vector<LinkSpan> spans = LinkSpans(n);
					const uint32_t actions = n.Disabled ? 0u : uint32_t(Action::Focus) | uint32_t(Action::Activate) | uint32_t(Action::Reveal);
					for (int k = 0; k < int(spans.size()); ++k) {
						auto& linkName = n.Rich->LinkNames.emplace_back();
						n.Rich->Speak(linkName, n.Label, spans[k].Start, spans[k].End);
						if (linkName.find_first_not_of(" \t\n") == linkName.npos) linkName = n.Rich->Links[spans[k].Link - 1];
						TextRects(n, spans[k].Start, spans[k].End, RectScratch);
						Rect box{};
						for (const auto& r : RectScratch) {
							if (!box.Width) { box = r; continue; }
							const float x1 = std::max(box.X + box.Width, r.X + r.Width), y1 = std::max(box.Y + box.Height, r.Y + r.Height);
							box.X = std::min(box.X, r.X);
							box.Y = std::min(box.Y, r.Y);
							box.Width = x1 - box.X;
							box.Height = y1 - box.Y;
						}
						box = Intersect(box, n.Clip);
						uint32_t linkState = n.Disabled ? uint32_t(IsDisabled) : 0u;
						if (i == Focus && FocusLink == k + 1) linkState |= IsFocused;
						if (!box.Width || !box.Height) linkState |= IsOffscreen;
						const Key key = LinkKey(w.Id, k);
						LinkTargets.push_back({ key, w.Id, k });
						Accessible.push_back({ key, w.Id, box, Role::Link, linkState, actions, 0, linkName, {} });
					}
				}
			}
			for (auto c = n.First; c != k_None; c = Nodes[c].Next) CollectSemantics(c, parent);
		}
		// Keys of link nodes: derived from their widget and place, with the top bit set so they stay apart from ids.
		static Key LinkKey(Key id, int span) { return ((id * 0x9e3779b97f4a7c15ull) ^ (uint64_t(span + 1) * 0xbf58476d1ce4e5b9ull)) | (1ull << 63); }
		void RenderField(Node& n, bool focused, auto& quad, uint32_t ink) {
			auto& f = *n.Field;
			const Rect b = n.Bounds;
			const float view = std::max(1.f, b.Height - 8), inset = TextInset(n);
			const bool composing = Composing(n);
			const int start = std::min(Caret, Anchor);
			const int anchor = composing ? start + PreeditStart : Anchor;
			const int caret = composing ? anchor + PreeditLength : Caret;
			const int current = focused && !f.Lines.empty() ? f.Row(caret, !composing && Trailing) : -1;
			if (Unwrapped(n)) f.Scroll = 0;
			else {
				if (focused && Reveal && current >= 0) {
					const Line& line = f.Lines[current];
					f.Scroll = std::min(std::max(f.Scroll, line.Top + line.Height - view), line.Top);
					Reveal = false;
				}
				f.Scroll = std::clamp(f.Scroll, 0.f, std::max(0.f, f.Total() - view));
			}
			const float top = FieldTop(n) - f.Scroll;
			const int lo = std::min(caret, anchor), hi = std::max(caret, anchor);
			const auto text = DisplayText(n);
			// Rich text draws each line as markup in pieces of one size, its images as quads, and adds underlines,
			// strikes, highlights and link underlines.
			RichState* rich = n.Rich && !composing && !(n.Spec.Options & Password) ? n.Rich.get() : nullptr;
			if (n.Rich) n.Rich->Pieces.clear();
			if (text.empty() && !n.Hint.empty()) {
				Commands.push_back({ { b.X + inset, FieldTop(n), std::max(0.f, b.Width - 2 * inset), n.LineHeight() }, n.Clip,
					(ink & ~255u) | uint32_t((ink & 255) * .45f), 0, n.Hint, n.Size, 0, false, !n.Rtl });
				Commands.back().Right = n.Rtl;
			}
			for (int row = f.Lines.empty() ? 0 : f.RowAt(f.Scroll); row < int(f.Lines.size()); ++row) {
				const Line line = f.Lines[row];
				const float y = top + line.Top, step = line.Height, baseline = y + line.Base;
				if (y >= b.Y + b.Height) break;
				const auto label = text.substr(line.Start, line.End - line.Start);
				float direction = 1;
				// Rich lines are laid out as a whole in visual (bidi) order; plain lines run from their origin.
				auto& visual = LineScratch;
				const float origin = rich ? 0.f : LineOrigin(n, line, text, direction);
				if (rich) LayoutLine(n, line, visual);
				auto x = [&](int pos) {
					if (rich) return CaretX(n, visual, std::clamp(pos, line.Start, line.End));
					return origin + direction * Width(label.substr(0, std::clamp(pos, line.Start, line.End) - line.Start), n.Size);
				};
				// Runs of one style on this line, left to right: highlights before the text, lines after it.
				auto runs = [&](auto&& each) {
					for (const auto& r : visual.Runs) {
						if (rich->At(r.Start).Image) continue;
						for (int at = r.Start; at < r.End;) {
							const CharStyle style = rich->At(at);
							int end = at + 1;
							while (end < r.End && rich->At(end) == style) ++end;
							const float a = RunX(n, r, at), z = RunX(n, r, end);
							each(style, visual.Left + std::min(a, z), std::abs(z - a));
							at = end;
						}
					}
				};
				if (rich) runs([&](const CharStyle& style, float left, float width) {
					const float size = StyleSize(style, n.Size);
					if (style.Mark) quad({ left, baseline - size * .9f, width, size * 1.1f }, style.Mark);
				});
				if (focused && lo < hi && hi > line.Start && lo <= line.End) {
					const uint32_t shade = (n.Accent & ~255u) | 100;
					if (rich) {
						// Each piece of the selection on its own, as bidi can split it; a selected line break reaches
						// to the end edge.
						SpanRects(n, visual, lo, hi, [&](const VisualRun&, float left, float width) { quad({ left, y, width, step }, shade); });
						if (hi > line.End) {
							const float from = n.Rtl ? b.X + inset - 1 : visual.Left + visual.Width;
							const float to = n.Rtl ? visual.Left : b.X + b.Width - inset + 1;
							if (to > from) quad({ from, y, to - from, step }, shade);
						}
					} else {
						float left = x(lo), right = hi > line.End ? b.X + b.Width - inset + 1 : x(hi);
						if (n.Rtl) { right = left; left = hi > line.End ? b.X + inset - 1 : x(hi); }
						if (right > left) quad({ left, y, right - left, step }, shade);
					}
				}
				if (rich && !label.empty()) {
					// Each run is one piece in one size and direction, drawn from its left edge; images are quads.
					for (const auto& r : visual.Runs) {
						const CharStyle style = rich->At(r.Start);
						if (style.Image) {
							if (const auto* image = rich->ImageOf(style))
								quad({ visual.Left + r.X, baseline - image->Height, image->Width, image->Height }, 0xffffffffu, image->Texture);
							continue;
						}
						const float size = StyleSize(style, n.Size);
						auto& piece = rich->Pieces.emplace_back();
						// A word cut by a size change keeps its joined (Arabic) forms: a ZWJ stands in for each lost neighbour.
						if (JoinsAt(text, r.Start)) piece += k_Zwj;
						FaceMarkup(piece, text, *rich, r.Start, r.End, Palette.Link);
						if (JoinsAt(text, r.End)) piece += k_Zwj;
						Commands.push_back({ { visual.Left + r.X, baseline - size, r.Width, size * 1.3f }, n.Clip, ink, 0, piece, size, 0, true, true });
						Commands.back().Rtl = r.Rtl;
					}
					runs([&](const CharStyle& style, float left, float width) {
						const float size = StyleSize(style, n.Size), thick = std::max(1.f, size * .07f);
						const uint32_t lineInk = style.Color ? style.Color : style.Link ? Palette.Link : ink;
						if ((style.Bits & StyleUnderline) || style.Link) quad({ left, baseline + size * .07f, width, thick }, lineInk);
						if (style.Bits & StyleStrike) quad({ left, baseline - size * .33f, width, thick }, lineInk);
					});
				} else if (!label.empty()) {
					// Wrapped labels honor Align; fields keep their lines left-aligned under the caret.
					auto align = n.Spec.Type == Kind::TextField ? TextAlign::Left : n.Spec.Align;
					if (n.Rtl && n.Spec.Type == Kind::TextField) align = TextAlign::Right;
					Commands.push_back({ { b.X + inset, y, std::max(0.f, b.Width - 2 * inset), step }, n.Clip,
						ink, 0, label, n.Size, 0, false, align == TextAlign::Auto || align == TextAlign::Left });
					Commands.back().Right = align == TextAlign::Right;
					// Wrapped liquid text: each line's letters are glass.
					if (n.Spec.Type == Kind::Text && (n.Spec.BackdropBlur > 0 || n.Spec.Refraction > 0) && !n.Spec.Background) {
						Commands.back().Backdrop = std::max(.01f, n.Spec.BackdropBlur);
						Commands.back().Refraction = n.Spec.Refraction;
						Commands.back().Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
						Commands.back().Merge = false;
					}
				}
				if (composing) {
					const float left = x(start), right = x(start + int(Preedit.size()));
					if (right > left) quad({ left, y + step - 2, right - left, 2 }, n.Accent);
				}
				if (row == current && CaretOn()) quad({ x(caret), y, 1.5f, step }, CaretInk(n));
			}
		}

		// A plain trailing leaf leaves all existing node indices stable. Complex state uses the normal remap.
		bool EditTail(std::span<const Widget> widgets, std::string_view text) {
			const bool add = widgets.size() > Nodes.size();
			const auto& w = add ? widgets.back() : Nodes.back().Spec;
			if (w.ZIndex || w.Options || w.Overflow == TextOverflow::Wrap || !w.Parent
				|| (w.Type != Kind::Box && w.Type != Kind::Button && w.Type != Kind::Text
					&& w.Type != Kind::Image && w.Type != Kind::Progress && w.Type != Kind::Spacer)) return false;
			const auto parent = Find(w.Parent);
			if (parent == k_None || Nodes[parent].Spec.Type == Kind::Split || Nodes[parent].Depth >= k_MaxDepth) return false;
			// Growing Nodes can move short strings referenced by existing text draws.
			const bool patch = parent == 0 && (!add || Nodes.size() < Nodes.capacity()) && SimpleLeaf(w) && CanPatchStack();
			if (add) {
				if (!Valid(w, text.size()) || Find(w.Id) != k_None) return false;
				const auto index = uint32_t(Nodes.size());
				auto& node = Nodes.emplace_back();
				node.Spec = w;
				node.Label = text.substr(w.TextOffset, w.TextLength);
				node.Name = text.substr(w.NameOffset, w.NameLength);
				node.Hint = text.substr(w.HintOffset, w.HintLength);
				node.Current = node.Target = node.Value(w.Value);
				node.Parent = parent;
				auto& p = Nodes[parent];
				node.Depth = p.Depth + 1;
				if (p.Last == k_None) p.First = index;
				else Nodes[p.Last].Next = index;
				p.Last = index;
				Index.Add(w.Id, index);
				if (patch) {
					InheritColors(node);
					node.Size = w.FontSize ? w.FontSize : p.Size;
					if (Focusable(node)) TabOrder.push_back(index);
					MeasureNatural(node);
					Arrange(index, Surface, Surface);
					TrackLeaf(index);
					if (node.Clip.Width && node.Clip.Height) PaintNodes({ &index, 1 });
				}
			} else {
				const auto last = uint32_t(Nodes.size() - 1);
				if (last == Focus || last == Hover || last == Press || last == Drag || last == TipNode
					|| last == Candidate || last == Hit || last == WheelTarget || Nodes.back().QueuedFade) return false;
				auto& p = Nodes[parent];
				if (p.First == last) p.First = p.Last = k_None;
				else {
					auto previous = last - 1;
					while (Nodes[previous].Parent != parent) --previous;
					Nodes[previous].Next = k_None;
					p.Last = previous;
				}
				Index.Remove(w.Id);
				if (patch) {
					const auto begin = Nodes.back().CmdBegin;
					if (begin != k_None) Commands.resize(begin);
					for (auto* list : { &Visible, &Interactive, &TabOrder, &Flexible })
						if (!list->empty() && list->back() == last) list->pop_back();
				}
				Nodes.pop_back();
			}
			if (patch) {
				HitDirty = true;
				++Counters.Patches;
				return true;
			}
			Commands.clear();
			MeasureDirty = LayoutDirty = true;
			return true;
		}

		// Isolated draws keep their slots so later patches and exit animations still refer to the same ranges.
		bool Repaint(uint32_t i) {
			StackChecked = false;
			auto& n = Nodes[i];
			const auto& w = n.Spec;
			if (LayoutDirty || PaintDirty || n.CmdBegin == k_None || n.CmdEnd > Commands.size() || Filtered(w) || (w.Options & (Modal | Popover))
				|| Popup != k_None || Transfer.Source || TipShown || w.Type == Kind::Scroll || w.Type == Kind::Split
				|| w.Type == Kind::TextField || w.Type == Kind::RichText || w.Type == Kind::Path) return false;
			const auto begin = n.CmdBegin, end = n.CmdEnd;
			Commands.swap(ScratchDraws);
			Commands.clear();
			PaintNodes({ &i, 1 });
			Commands.swap(ScratchDraws);
			n.CmdBegin = begin;
			n.CmdEnd = end;
			if (ScratchDraws.size() != end - begin) return false;
			for (auto* at : { &n.Fill, &n.Thumb, &n.LabelDraw, &n.Ring })
				if (*at != k_None) *at += begin;
			std::copy(ScratchDraws.begin(), ScratchDraws.end(), Commands.begin() + begin);
			++Counters.Patches;
			return true;
		}

		bool ArrangeLeaf(uint32_t i, bool measure) {
			auto& n = Nodes[i];
			if (LayoutDirty || PaintDirty || n.First != k_None || n.Field || n.Animated || n.FoldTime >= 0
				|| !n.Clip.Width || !n.Clip.Height || n.Spec.Type == Kind::Scroll || n.Spec.Type == Kind::Split
				|| n.Spec.Type == Kind::Grid || n.Spec.Type == Kind::Wrap || n.Spec.Type == Kind::Path) return false;
			Rect area = Surface, clip = Surface;
			if (n.Parent != k_None) {
				const auto& parent = Nodes[n.Parent];
				if (parent.Spec.Type != Kind::Stack || parent.FoldTime >= 0) return false;
				// A content-sized ancestor may depend on this leaf's natural size.
				if (measure) {
					for (auto p = n.Parent; p != k_None; p = Nodes[p].Parent) {
						const auto& up = Nodes[p].Spec;
						if (up.Type != Kind::Stack || up.Width < 0 || up.Height < 0) return false;
					}
				}
				clip = parent.Clip;
				const float pad = parent.Spec.Padding;
				const Rect b = parent.Bounds;
				area = { b.X + pad, b.Y + pad, std::max(0.f, b.Width - 2 * pad), std::max(0.f, b.Height - 2 * pad) };
			}
			if (measure) MeasureNatural(n);
			const auto visible = Visible.size(), interactive = Interactive.size();
			Arrange(i, area, clip);
			Visible.resize(visible);
			Interactive.resize(interactive);
			HitDirty = true;
			return n.Clip.Width && n.Clip.Height && Repaint(i);
		}

		void PaintNodes(std::span<const uint32_t> indices) {
			// Filters close once paint order leaves the filtered widget's subtree: their draw comes after its children.
			// Scrollbars ride the same stack (marked by k_BarMark) to draw over their view's content.
			FilterStack.clear();
			constexpr uint32_t k_BarMark = 0x80000000u;
			auto closeFilter = [&](uint32_t owner) {
				if (owner & k_BarMark) { PaintBar(owner & ~k_BarMark); return; }
				const auto& f = Nodes[owner];
				const auto& fw = f.Spec;
				Draw d{ f.Bounds, OverflowClip(f), 0xffffffffu };
				d.Filter = true;
				d.FilterBlur = fw.FilterBlur * f.Transform.Scale;
				const auto m = FilterMatrix(fw);
				std::copy(m.begin(), m.end(), d.ColorMatrix);
				d.Radius = CornerRadius(f) * f.Transform.Scale;
				d.Cornered = ResolveCorners(fw, d.Radius, f.Transform.Scale, d.Corners);
				d.Opacity = f.Alpha;
				d.Owner = fw.Id;
				Commands.push_back(d);
			};
			auto within = [&](uint32_t node, uint32_t ancestor) {
				ancestor &= ~k_BarMark;
				for (auto p = node; p != k_None; p = Nodes[p].Parent) if (p == ancestor) return true;
				return false;
			};
			for (auto i : indices) {
				while (!FilterStack.empty() && !within(i, FilterStack.back())) { closeFilter(FilterStack.back()); FilterStack.pop_back(); }
				auto& n = Nodes[i];
				const auto& w = n.Spec;
				if (ShowsBar(n) && n.Alpha > 0) FilterStack.push_back(i | k_BarMark);
				const Rect b = n.Bounds;
				n.Fill = n.Thumb = n.LabelDraw = n.Ring = k_None;
				// The scrim goes right under the modal, so everything before it in paint order is dimmed.
				if (i == ModalRoot && (w.Options & Modal) && (Palette.Scrim & 255))
					Commands.push_back({ Surface, Surface, (Palette.Scrim & ~255u) | uint32_t((Palette.Scrim & 255) * n.Alpha) });
				n.CmdBegin = uint32_t(Commands.size());
				UseFont(n);
				auto color = [&](uint32_t rgba) {
					return (rgba & ~255u) | uint32_t((rgba & 255) * n.Alpha * (n.Disabled ? .5f : 1.f));
				};
				const float opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
				const bool control = Control(w.Type) || (w.Options & (Draggable | DropTarget | PointerEvents));
				// Theme shape defaults cover controls; other widgets opt in with positive values.
				const bool themed = Boxed(w.Type) || w.Type == Kind::Progress;
				auto pick = [&](float own, float theme) { return own > 0 ? own : own == 0 && themed ? theme : 0.f; };
				// Corners scale with the widget's pose, so a grown round knob stays round.
				const float radius = pick(w.Radius, Palette.Radius) * n.Transform.Scale;
				float cornerRadii[4];
				const bool cornered = ResolveCorners(w, radius, n.Transform.Scale, cornerRadii);
				auto applyCorners = [&](Draw& d) {
					if (!cornered) return;
					d.Cornered = true;
					std::copy(cornerRadii, cornerRadii + 4, d.Corners);
				};
				const float border = pick(w.BorderWidth, Palette.BorderWidth);
				auto quad = [&](Rect rect, uint32_t rgba, uint64_t texture = 0, float corner = 0) {
					const auto index = uint32_t(Commands.size());
					Commands.push_back({ rect, n.Clip, color(rgba), texture });
					Commands.back().Material = w.Material;
					Commands.back().Radius = corner;
					return index;
				};
				auto outline = [&](float width, uint32_t rgba) {
					Commands.push_back({ b, n.Clip, color(rgba) });
					Commands.back().Radius = radius;
					Commands.back().Ring = width;
					applyCorners(Commands.back());
					if (cornered || (rgba != Palette.Focus && (w.BorderColorEnd || w.BorderDash > 0))) {
						Commands.back().Color = rgba;
						Commands.back().Fade = opacity;
					}
					// Gradient and dashed borders; the focus ring stays plain.
					if (rgba != Palette.Focus) {
						if (w.BorderColorEnd) {
							Commands.back().StrokeEnd = w.BorderColorEnd;
							Commands.back().Angle = w.GradientAngle;
							Commands.back().Radial = (w.Style & RadialGradient) != 0;
							Commands.back().Conic = (w.Style & ConicGradient) != 0;
						}
						Commands.back().Dash = w.BorderDash;
					}
				};
				if (w.Options & Headless) {
					// Its owner draws the control; only the keyboard focus ring is its own.
					if (i == Focus && FocusVisible) {
						Commands.push_back({ { b.X - 3, b.Y - 3, b.Width + 6, b.Height + 6 }, OverflowClip(n), color(Palette.Focus) });
						Commands.back().Radius = radius > 0 ? radius + 3 : 0;
						Commands.back().Ring = 2;
					}
					n.CmdEnd = uint32_t(Commands.size());
					continue;
				}
				uint32_t bg = w.Background;
				if (w.Type == Kind::Line) {
					const float thick = w.BorderWidth > 0 ? w.BorderWidth : 2.f;
					const bool rising = n.Target >= .5f;
					const float ax = b.X, ay = rising ? b.Y + b.Height : b.Y, bx = b.X + b.Width, by = rising ? b.Y : b.Y + b.Height;
					// Round ends reach half the thickness past each end point; a negative radius cuts them square.
					const bool square = w.Radius < 0;
					const float length = std::hypot(bx - ax, by - ay) + (square ? 0 : thick);
					quad({ (ax + bx - length) * .5f, (ay + by - thick) * .5f, length, thick }, bg ? bg : n.Ink, 0, square ? 0 : thick * .5f);
					Commands.back().Rotation = std::atan2(by - ay, bx - ax) * 180.f / 3.14159265f;
					bg = 0;
				}
				// Toggle, checkbox, radio and tab rows stay clear; their marks carry the surface.
				const bool preview = (w.Style & AlphaPreview) != 0;
				const bool clear = preview || w.Type == Kind::Toggle || w.Type == Kind::Checkbox || w.Type == Kind::Radio || w.Type == Kind::Tabs
					|| w.Type == Kind::Link;
				if (!bg && (Control(w.Type) || w.Type == Kind::Progress) && !clear) bg = Palette.Surface;
				// A selected list item takes on the accent; it still reacts to hover and press.
				const bool highlight = (w.Options & Selected) && !(w.Style & CustomSelection);
				if (!preview && highlight) bg = Mix(bg ? bg : Palette.Surface | 255u, n.Accent | 255u, .35f);
				// Hover and press tint real controls and draggables. A plain container that only listens to the pointer
				// (PointerEvents: a canvas, plot or picture surface) keeps its look; its owner draws its own feedback.
				// Accepting drops is no reason to react to the pointer: drop targets light up while a drag is over them.
				const bool feedback = Control(w.Type) || (w.Options & Draggable);
				n.HoverOn = feedback && i == Hover && ((w.Type != Kind::Toggle && w.Type != Kind::Slider) || HoverSwitch);
				n.PressOn = feedback && (i == Press || std::any_of(Fingers.begin(), Fingers.end(),
					[&](const Finger& f) { return f.Press == w.Id; }));
				// Press feedback shows at once; both blends ease back out in Advance.
				if ((n.PressOn && !LiquidPress(w)) || Palette.Transition <= 0) n.PressMix = n.PressOn ? 1.f : n.PressMix;
				if (Palette.Transition <= 0) { n.HoverMix = n.HoverOn; n.PressMix = n.PressOn; }
				if (n.HoverMix != float(n.HoverOn) || n.PressMix != float(n.PressOn)) {
					if (!n.QueuedFade) Fades.push_back(i);
					n.QueuedFade = Fading = true;
				}
				const float hover = n.HoverMix, press = n.PressMix;
				// The switch shows a toggle's hover and press; its row only reacts when it has a background of its own.
				auto tint = [&](uint32_t rgba) {
					return Mix(Mix(rgba, 0xffffffff, .16f * hover), 0x000000ff, .3f * press);
				};
				// A widget's own color is tinted on hover and press, so a colored button keeps its identity.
				// Sliders and segmented controls show feedback on their knob or segment, not their track.
				// Text fields keep their color too: the caret shows where typing goes.
				const bool steady = preview || w.Type == Kind::Slider || Segments(w.Type) || w.Type == Kind::TextField;
				// A nearly clear body (a hover-only row or icon button) has no color to tint: it fades into the theme's hover.
				const bool faint = w.Background && (w.Background & 255u) < 16 && !highlight;
				if ((w.Background || highlight) && !steady && !faint) bg = tint(bg);
				else if (!clear && !steady && bg)
					bg = Mix(Mix(bg, Palette.Hover, hover), Palette.Pressed, press);
				// A path draws as one shape; its shadow is the same shape, blurred.
				auto pathDraw = [&](bool shadow) {
					const Rect area = n.PathArea(b);
					const auto m = n.MapPath(b);
					const float scale = std::max(m.Scale, 1e-6f);
					Draw d{ area, shadow ? OverflowClip(n) : n.Clip, 0 };
					d.Path = true;
					d.Text = n.Label;
					d.View = { (area.X - m.X) / scale, (area.Y - m.Y) / scale, area.Width / scale, area.Height / scale };
					const uint32_t stroke = n.PathStroke() > 0 ? (w.BorderColor ? w.BorderColor : n.Ink) : 0;
					d.StrokeWidth = n.PathStroke();
					d.Dash = w.Gap;
					if (!shadow && stroke && w.BorderColorEnd) {
						d.StrokeEnd = w.BorderColorEnd;
						d.Angle = w.GradientAngle;
						d.Radial = (w.Style & RadialGradient) != 0;
						d.Conic = (w.Style & ConicGradient) != 0;
						d.Slice = w.Slice;
					}
					d.DashOffset = n.Current * 2 * w.Gap;
					d.EvenOdd = (w.Style & EvenOdd) != 0;
					// The post pass below turns every draw of a turned widget; setting it here too turned paths twice.
					// A glass path bends what is behind it like the glass boxes do, and melts into glass it touches.
					if (!shadow && (w.BackdropBlur > 0 || w.Refraction > 0)) {
						d.Backdrop = std::max(.01f, w.BackdropBlur);
						d.Refraction = w.Refraction;
						d.Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
					}
					if (shadow) {
						d.Bounds.X += w.ShadowX;
						d.Bounds.Y += w.ShadowY;
						d.Color = bg ? color(w.ShadowColor) : 0;
						d.Stroke = stroke ? color(w.ShadowColor) : 0;
						d.Blur = std::max(w.ShadowBlur, .01f);
					} else {
						d.Color = bg;
						d.Stroke = stroke;
						d.Fade = opacity;
						if (bg && w.BackgroundEnd) {
							d.ColorEnd = tint(w.BackgroundEnd);
							d.Angle = w.GradientAngle;
							d.Radial = (w.Style & RadialGradient) != 0;
							d.Conic = (w.Style & ConicGradient) != 0;
							d.Slice = w.Slice;
							d.Stops = n.Hint;
						}
						// Glass takes its tint directly, not through a texture.
						if (d.Backdrop > 0 || d.Refraction > 0) d.ApplyFade();
					}
					Commands.push_back(d);
				};
				const bool innerShadow = (w.ShadowColor & 255) && (w.Style & InnerShadow);
				if ((w.ShadowColor & 255) && !innerShadow && w.Type == Kind::Path) pathDraw(true);
				else if ((w.ShadowColor & 255) && !innerShadow) {
					// Shadows reach past the widget and its layout parent; only a clipping ancestor cuts them.
					const Rect area = OverflowClip(n);
					Commands.push_back({ { b.X + w.ShadowX, b.Y + w.ShadowY, b.Width, b.Height }, area, color(w.ShadowColor) });
					Commands.back().Radius = w.Type == Kind::Toggle || w.Type == Kind::Slider ? 0 : radius;
					if (w.Type != Kind::Toggle && w.Type != Kind::Slider) applyCorners(Commands.back());
					Commands.back().Blur = std::max(w.ShadowBlur, .01f);
				}
				const bool glass = w.BackdropBlur > 0 || w.Refraction > 0;
				// Liquid controls: their knob or pill is glass, frosted at rest and a clear, stretched lens while held.
				const bool liquid = LiquidPress(w);
				const float lp = press * press * (3 - 2 * press);
				auto liquify = [&](uint32_t at, uint32_t tintColor, float rest, float held) {
					auto& k = Commands[at];
					k.Color = color(tintColor & ~255u | uint32_t((tintColor & 255) * (rest + (held - rest) * lp)));
					k.Backdrop = std::max(.01f, w.BackdropBlur * (1 - lp) * .35f);
					k.Refraction = (w.Refraction > 0 ? w.Refraction : 10.f) * (.5f + .5f * lp);
					k.Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
					k.Clip = OverflowClip(n);
				};
				// Every surface of a glass control is glass: track, fill, box and knob, stacked rather than melted together.
				const bool glassControl = glass && (Control(w.Type) || w.Type == Kind::Progress);
				const auto partsFrom = uint32_t(Commands.size());
				// Paint behind the actual RGBA fill so its alpha controls the contrast of the checks.
				if (preview && ((bg & 255) < 255 || (w.BackgroundEnd && (w.BackgroundEnd & 255) < 255))) {
					quad(b, 0x585858ff, 0, radius);
					// Limit the number of tiles even on oversized surfaces.
					const float cell = std::max({ 8.f * n.Transform.Scale, b.Width / 256, b.Height / 32, 1.f });
					const int rows = int(std::ceil(b.Height / cell)), cols = int(std::ceil(b.Width / cell));
					for (int row = 0; row < rows; ++row) {
						for (int col = row % 2; col < cols; col += 2) {
							const float x = col * cell, y = row * cell;
							quad({ b.X + x, b.Y + y, std::min(cell, b.Width - x), std::min(cell, b.Height - y) }, 0xbcbcbcff);
							if ((x < radius || x + cell > b.Width - radius) && (y < radius || y + cell > b.Height - radius)) {
								Commands.back().Mask = b;
								Commands.back().MaskRadius = radius;
							}
						}
					}
				}
				// Text with glass and no background of its own is liquid text: the letters themselves are glass.
				const bool liquidText = glass && w.Type == Kind::Text && !w.Background;
				if (w.Type == Kind::Path) pathDraw(false);
				else if (liquidText) {}
				else if (glass && !liquid && !(clear && !w.Background) && w.Type != Kind::Image) {
					// The glass replaces the background; Background only tints it. Checkboxes, radios and links have no
					// body of their own unless they are given a Background; only their marks turn to glass.
					quad(b, bg, 0, radius);
					applyCorners(Commands.back());
					Commands.back().Backdrop = w.BackdropBlur;
					Commands.back().Refraction = w.Refraction;
					Commands.back().Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
					Commands.back().Merge = !glassControl;
				}
				else if (w.Type == Kind::Image) {
					quad(b, bg ? bg : 0xffffffff, w.Texture, radius);
					applyCorners(Commands.back());
					Commands.back().Slice = w.Slice;
					Commands.back().Fit = w.Fit;
					Commands.back().Style = w.Style & PixelSnapImage;
				}
				else if (w.Type == Kind::Slider) {
					// The handle reacts to hover and press; the track keeps its color.
					const Rect track = SliderTrack(b);
					quad(track, bg ? bg : 0xffffffff, 0, track.Height * .5f);
				}
				else if (w.Type == Kind::Segmented) {
					// Segments are a pill track unless the widget sets its own corners.
					quad(b, bg, 0, w.Radius != 0 || Palette.Radius > 0 ? radius : b.Height * .5f);
				}
				else if (bg || w.Material || (preview && w.BackgroundEnd)) {
					quad(b, bg || preview ? bg : 0xffffffff, 0, radius);
					applyCorners(Commands.back());
					const bool graded = w.BackgroundEnd && (w.Background || preview);
					if (graded || cornered) {
						Commands.back().Color = bg || preview ? bg : 0xffffffff;
						Commands.back().Fade = opacity;
					}
					if (graded) {
						Commands.back().ColorEnd = preview ? w.BackgroundEnd : tint(w.BackgroundEnd);
						Commands.back().Angle = w.GradientAngle;
						Commands.back().Radial = (w.Style & RadialGradient) != 0;
						if (w.Type != Kind::TextField) Commands.back().Stops = n.Hint;
					}
				}
				if (innerShadow) {
					// Inside the shape, over its fill: a copy of the box or path in the shadow color, marked inset.
					Draw d{ b, n.Clip, color(w.ShadowColor) };
					d.Radius = radius;
					applyCorners(d);
					if (w.Type == Kind::Path && Commands.size() > partsFrom && Commands.back().Path) {
						d = Commands.back();
						d.Color = color(w.ShadowColor);
						d.Stroke = d.ColorEnd = d.StrokeEnd = 0;
						d.Fade = 1;
						d.Stops = {};
						d.Backdrop = d.Refraction = 0;
					}
					d.Blur = std::max(w.ShadowBlur, .01f);
					d.Inset = true;
					d.InsetX = w.ShadowX;
					d.InsetY = w.ShadowY;
					Commands.push_back(d);
				}
				if (w.Type == Kind::Split) {
					// Dividers: a faint line in each gap, lit across the gap while hovered or dragged.
					SplitChildren(n, SplitScratch);
					for (size_t k = 0; k + 1 < SplitScratch.size(); ++k) {
						const Rect gap = DividerRect(n, Nodes[SplitScratch[k]], Nodes[SplitScratch[k + 1]]);
						const bool active = (SplitDrag.Split == w.Id && SplitDrag.Handle == int(k)) || (HoverSplit == w.Id && HoverHandle == int(k));
						if (active) quad(gap, (n.Accent & ~255u) | 200u, 0, std::min(gap.Width, gap.Height) * .5f);
						// A translucent (glass) theme surface keeps its alpha: an opaque line would cut through the glass.
						else if (n.Across()) quad({ gap.X + gap.Width * .5f - .5f, gap.Y, 1, gap.Height }, w.BorderColor ? w.BorderColor : Mix(Palette.Surface, n.Ink | 255u, .14f));
						else quad({ gap.X, gap.Y + gap.Height * .5f - .5f, gap.Width, 1 }, w.BorderColor ? w.BorderColor : Mix(Palette.Surface, n.Ink | 255u, .14f));
					}
				}
				if (w.Type == Kind::Toggle) {
					const float th = std::min(b.Height, 32.f), tw = std::min(b.Width, th * 1.75f);
					n.Track = { n.Rtl ? b.X + std::min(w.Padding, std::max(0.f, b.Width - tw)) : b.X + std::max(0.f, b.Width - tw - w.Padding),
						b.Y + (b.Height - th) * .5f, tw, th };
					quad(n.Track, tint(Mix(Palette.Surface | 255u, Palette.Foreground | 255u, .2f)), 0, th * .5f);
					n.Fill = quad(n.Track, tint(n.Accent), 0, th * .5f);
					n.FillColor = Commands[n.Fill].Color;
					Commands[n.Fill].Color = SwitchFill(n.FillColor, n.Current);
					// The knob grows by up to a tenth on hover and another tenth while pressed, around its center.
					const float base = th - 2 * SwitchInset(n.Track), knob = base * (1 + .1f * hover + (liquid ? 0.f : .1f * press)), grow = (knob - base) * .5f;
					// A held liquid knob stretches a little into a lens, staying inside the look of a switch.
					const float wide = liquid ? knob * (1 + .35f * lp) : knob, tall = liquid ? knob * (1 + .06f * lp) : knob;
					n.Thumb = quad({ SwitchKnobX(n.Track, n.Rtl ? 1 - n.Current : n.Current) - grow - (wide - knob) * .5f,
						n.Track.Y + SwitchInset(n.Track) - grow - (tall - knob) * .5f, wide, tall }, 0xffffffff, 0, tall * .5f);
					if (grow > 0) Commands[n.Thumb].Clip = OverflowClip(n);
					if (liquid) liquify(n.Thumb, 0xffffffff, .55f, .06f);
				} else if (w.Type == Kind::Slider) {
					const Rect track = SliderTrack(b);
					const float knob = SliderKnob(b);
					const float fill = SliderFill(b, n.Current), along = n.Rtl ? 1 - n.Current : n.Current;
					n.Fill = quad({ n.Rtl ? track.X + track.Width - fill : track.X, track.Y, fill, track.Height }, n.Accent, 0, track.Height * .5f);
					// Hovering the knob or holding the slider grows the knob around its center, like the toggle's; it may
					// reach past the slider's touch area, so only the parent's clip applies.
					const float size = knob * (1 + .12f * hover + .12f * press), grow = (size - knob) * .5f;
					const float wide = liquid ? size * (1 + .7f * lp) : size, tall = liquid ? size * (1 + .25f * lp) : size;
					n.Thumb = quad({ b.X + (b.Width - knob) * along - grow - (wide - size) * .5f, b.Y + (b.Height - knob) * .5f - grow - (tall - size) * .5f, wide, tall },
						liquid ? 0xffffffffu : FlatControls ? Mix(n.Accent | 255u, 0xffffffffu, .18f * hover + .1f * press)
							: Mix(0xffffffffu, 0x8a8f99ffu, .25f * hover + .25f * press), 0, tall * .5f);
					if (grow > 0) Commands[n.Thumb].Clip = OverflowClip(n);
					if (liquid) liquify(n.Thumb, 0xffffffff, .55f, .06f);
				} else if (w.Type == Kind::Progress) {
					n.Fill = quad({ n.Rtl ? b.X + b.Width * (1 - n.Current) : b.X, b.Y, b.Width * n.Current, b.Height }, n.Accent, 0, radius);
				} else if (w.Type == Kind::Checkbox || w.Type == Kind::Radio) {
					// The mark sits at the start edge with the label after it.
					const float s = std::min(b.Height, std::max(18.f, n.Size * 1.2f));
					const float pad = std::max(w.Padding, bg ? 10.f : 0.f);
					const Rect box{ n.Rtl ? b.X + b.Width - pad - s : b.X + pad, b.Y + (b.Height - s) * .5f, s, s };
					n.Track = box;
					const bool round = w.Type == Kind::Radio;
					const float corner = round ? s * .5f : std::min(s * .25f, std::max(4.f, radius * .5f));
					const uint32_t off = Mix(Palette.Surface | 255u, n.Ink | 255u, .55f);
					const uint32_t on = n.Accent;
					if (round) {
						quad(box, tint(Mix(Palette.Surface | 255u, 0x000000ffu, .15f)), 0, corner);
						Commands.push_back({ box, n.Clip, color(tint(Mix(off, on, n.Current))) });
						Commands.back().Radius = corner;
						Commands.back().Ring = std::max(1.5f, s * .09f);
						const float dot = s * .5f * n.Current;
						if (dot > .5f) quad({ box.X + (s - dot) * .5f, box.Y + (s - dot) * .5f, dot, dot }, tint(on), 0, dot * .5f);
					} else {
						const float checked = n.Current;
						if (liquid) {
							// A single lens lifts on hover, compresses under the pointer and expands as the tick changes.
							const float over = hover * hover * (3 - 2 * hover);
							const float pulse = 4 * checked * (1 - checked);
							const float side = s * (1 + .055f * over - .13f * lp + .07f * pulse);
							const float inset = (s - side) * .5f;
							n.Track = { box.X + inset, box.Y + inset, side, side };
							const uint32_t clearTint = SwitchFill(n.Ink, .12f + .1f * over);
							const uint32_t accent = SwitchFill(Mix(on, 0xffffffffu, .13f * over), .84f - .16f * lp);
							auto& lens = Commands[quad(n.Track, Mix(clearTint, accent, checked), 0, side * (.26f + .09f * lp))];
							lens.Clip = OverflowClip(n);
							lens.Backdrop = w.BackdropBlur * (1 - .75f * lp);
							lens.Refraction = (w.Refraction > 0 ? w.Refraction : 10.f) * (.55f + .2f * over + .45f * lp + .25f * pulse);
							lens.Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
						} else {
							quad(box, tint(Mix(Palette.Surface | 255u, 0x000000ffu, .15f)), 0, corner);
							quad(box, SwitchFill(tint(on), checked), 0, corner);
							Commands.push_back({ box, n.Clip, color(SwitchFill(tint(off), 1 - checked)) });
							Commands.back().Radius = corner;
							Commands.back().Ring = std::max(1.5f, s * .09f);
						}
						// Draw the short stroke first, then the long stroke. Unchecking reverses the motion.
						const float side = n.Track.Width;
						const float thick = std::max(2.f, side * .12f);
						const float alpha = liquid ? Unit(checked * 4) : checked;
						auto bar = [&](float x0, float y0, float x1, float y1, float progress) {
							if (progress <= 0) return;
							const float ax = n.Track.X + x0 * side, ay = n.Track.Y + y0 * side;
							const float bx = n.Track.X + std::lerp(x0, x1, progress) * side;
							const float by = n.Track.Y + std::lerp(y0, y1, progress) * side;
							const float length = std::hypot(bx - ax, by - ay) + thick * .5f;
							quad({ (ax + bx - length) * .5f, (ay + by - thick) * .5f, length, thick },
								SwitchFill(Contrast(on), alpha), 0, thick * .5f);
							Commands.back().Rotation = std::atan2(by - ay, bx - ax) * 180.f / 3.14159265f;
						};
						bar(.24f, .52f, .42f, .7f, liquid ? Unit(checked * 3) : 1.f);
						bar(.42f, .7f, .76f, .32f, liquid ? Unit((checked * 3 - 1) * .5f) : 1.f);
					}
					if (!n.Label.empty()) {
						const float start = s + 10 + pad;
						const Rect text{ n.Rtl ? b.X : b.X + start, b.Y, std::max(0.f, b.Width - start), b.Height };
						n.LabelDraw = uint32_t(Commands.size());
						Commands.push_back({ text, Intersect(text, n.Clip), color(n.Ink), 0, n.Label, n.Size, 0, false, !n.Rtl });
						Commands.back().Right = n.Rtl;
					}
				} else if (Segments(w.Type) && !n.Choices->empty()) {
					const int count = int(n.Choices->size());
					const float segment = b.Width / count;
					// The pill or underline slides between segments as the value animates.
					const float at = n.Rtl ? float(count - 1) - n.Current : n.Current;
					const bool tabs = w.Type == Kind::Tabs;
					const int selected = int(std::lround(n.Target));
					// A press shows on the pressed segment; hover lights the segment under the pointer.
					const int lit = press > 0 && PressSegment >= 0 ? PressSegment : i == Hover ? HoverSegment : -1;
					const float strength = press > 0 && PressSegment >= 0 ? press : hover;
					const float cellInset = tabs ? 4.f : 3.f;
					const float cellRadius = tabs ? 8.f : w.Radius != 0 || Palette.Radius > 0 ? std::max(0.f, radius - cellInset) : (b.Height - 2 * cellInset) * .5f;
					if (lit >= 0 && lit < count && lit != selected && strength > 0) {
						const int slot = n.Rtl ? count - 1 - lit : lit;
						const uint32_t shade = Mix(Palette.Surface | 255u, n.Ink | 255u, press > 0 && PressSegment >= 0 ? .16f : .1f);
						quad({ b.X + slot * segment + cellInset, b.Y + cellInset, segment - 2 * cellInset, b.Height - 2 * cellInset - (tabs ? 3 : 0) },
							SwitchFill(shade, strength), 0, cellRadius);
					}
					if (tabs) {
						quad({ b.X, b.Y + b.Height - 1, b.Width, 1 }, Mix(Palette.Surface | 255u, n.Ink | 255u, .18f));
						const float bar = std::max(0.f, segment - 24);
						quad({ b.X + at * segment + (segment - bar) * .5f, b.Y + b.Height - 3, bar, 3 }, n.Accent, 0, 1.5f);
					} else {
						const float inset = 3, pill = w.Radius != 0 || Palette.Radius > 0 ? std::max(0.f, radius - inset) : (b.Height - 2 * inset) * .5f;
						if (liquid) {
							// The glass pill stretches while it slides between segments, like a drop pulled along.
							const float between = std::abs(n.Current - std::round(n.Current)), stretch = std::sin(between * 3.14159265f);
							const float pw = segment - 2 * inset, ph = b.Height - 2 * inset, extra = pw * .35f * stretch + 6 * lp;
							const uint32_t at2 = quad({ b.X + at * segment + inset - extra * .5f, b.Y + inset - 2 * stretch - 2 * lp, pw + extra, ph + 4 * stretch + 4 * lp },
								n.Accent, 0, pill + 2 * stretch);
							liquify(at2, n.Accent, .6f, .3f);
							Commands[at2].Refraction *= 1 + stretch;
						} else
						quad({ b.X + at * segment + inset, b.Y + inset, segment - 2 * inset, b.Height - 2 * inset },
							Mix(n.Accent, 0x000000ffu, PressOnChoice && PressSegment == selected ? .3f * press : 0.f), 0, pill);
					}
					for (int j = 0; j < count; ++j) {
						const int slot = n.Rtl ? count - 1 - j : j;
						const Rect cell{ b.X + slot * segment, b.Y, segment, tabs ? b.Height - 3 : b.Height };
						const float near = 1 - std::min(1.f, std::abs(n.Current - float(j)));
						const uint32_t idle = tabs ? (n.Ink & ~255u) | uint32_t((n.Ink & 255) * .65f) : n.Ink;
						const uint32_t chosen = tabs ? n.Accent : Contrast(n.Accent);
						const auto label = n.Choice(j);
						if (!label.empty()) Commands.push_back({ cell, Intersect(cell, n.Clip), color(Mix(idle, chosen, near)), 0, label, n.Size });
					}
				} else if (w.Type == Kind::Spinner) {
					// Eight dots around a circle; the bright one steps clockwise twelve times a second.
					Spinning = true;
					const float d = std::min(b.Width, b.Height), dot = std::max(3.f, d * .16f), ring = (d - dot) * .5f;
					const float cx = b.X + b.Width * .5f, cy = b.Y + b.Height * .5f;
					const int lead = int(std::floor(Clock * 12)) % 8;
					for (int k = 0; k < 8; ++k) {
						const float angle = k * 3.14159265f / 4 - 3.14159265f / 2;
						const int behind = (lead - k + 8) % 8;
						const uint32_t ink = (n.Accent & ~255u) | uint32_t((n.Accent & 255) * (1 - behind / 9.f));
						quad({ cx + std::cos(angle) * ring - dot * .5f, cy + std::sin(angle) * ring - dot * .5f, dot, dot }, ink, 0, dot * .5f);
					}
				}
				// A slider's bounds are only its touch area; a frame around them would not match the slim track.
				if (glassControl) {
					// Remaining plain parts become glass tinted by their color. Text, outlines and thin marks (check
					// strokes, carets, underlines) stay as they are.
					for (uint32_t k = partsFrom; k < Commands.size(); ++k) {
						auto& d = Commands[k];
						d.Merge = false;
						if (w.Type == Kind::Checkbox) continue; // Its lens is complete. Keep even large tick strokes opaque.
						if (d.Backdrop > 0 || d.Refraction > 0 || !d.Text.empty() || d.Texture || d.Path || d.Ring > 0 || d.Blur > 0
							|| std::min(d.Bounds.Width, d.Bounds.Height) < 6) continue;
						d.ApplyFade();
						const float alpha = float(d.Color & 255);
						// A toggle's fill fades its glass in with the value instead of popping.
						const float fade = k == n.Fill && w.Type == Kind::Toggle ? std::min(1.f, alpha / std::max(1.f, float(n.FillColor & 255))) : 1.f;
						if (fade <= 0) continue;
						d.Color = (d.Color & ~255u) | uint32_t(std::min(alpha / std::max(fade, .01f), 255.f) * .6f);
						d.Backdrop = std::max(.01f, w.BackdropBlur * .6f);
						d.Refraction = std::max(2.f, w.Refraction * .5f);
						d.Opacity = opacity * fade;
					}
				}
				if (border > 0 && w.Type != Kind::Slider && w.Type != Kind::Line && w.Type != Kind::Path) outline(border, w.BorderColor ? w.BorderColor : Palette.Border);
				if (w.BorderSweep != 0) {
					// The running light repaints every frame.
					Sweeping = true;
					Draw d{ b, OverflowClip(n), color(w.BorderColorEnd ? w.BorderColorEnd : n.Accent) };
					d.Sweep = true;
					d.SweepPhase = float(Clock * w.BorderSweep - std::floor(Clock * w.BorderSweep));
					d.Ring = w.BorderWidth > 0 ? w.BorderWidth : 2.f;
					d.StrokeEnd = color(w.BorderColor ? w.BorderColor : Palette.Border);
					d.Radius = radius;
					applyCorners(d);
					d.Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
					Commands.push_back(d);
				}
				if (n.IsDropdown()) {
					const auto label = n.Choice(int(n.Target));
					const float inset = TextInset(n);
					Rect box{ b.X + inset + (n.Rtl ? k_ArrowSpace : 0), b.Y,
						std::max(0.f, b.Width - 2 * inset - k_ArrowSpace), b.Height };
					const auto& icons = n.Choices->Icons;
					if (!icons.empty()) {
						const float size = std::min({ 16.f, box.Width, box.Height });
						const float x = n.Rtl ? box.X + box.Width - size : box.X;
						if (size_t(n.Target) < icons.size() && icons[size_t(n.Target)]) {
							Commands.push_back({ { x, b.Y + (b.Height - size) * .5f, size, size }, n.Clip, color(n.Ink), icons[size_t(n.Target)] });
							Commands.back().Style = PixelSnapImage;
							Commands.back().Fit = ImageFit::Contain;
						}
						if (!n.Rtl) box.X += 24;
						box.Width = std::max(0.f, box.Width - 24);
					}
					if (!label.empty()) {
						Commands.push_back({ box, Intersect(box, n.Clip), color(n.Ink), 0, label, n.Size, 0, false, !n.Rtl });
						Commands.back().Right = n.Rtl;
					}
					const float edge = inset + k_ArrowInset;
					Rect arrow = k_DropdownArrow;
					if (FlatControls) { arrow.Width *= .75f; arrow.Height *= .75f; }
					arrow.X = b.X + (n.Rtl ? edge : b.Width - edge - arrow.Width);
					arrow.Y = b.Y + (b.Height - arrow.Height) * .5f;
					auto& indicator = Commands[quad(arrow, n.Ink)];
					indicator.Path = true;
					indicator.View = k_DropdownArrow;
					if (FlatControls) indicator.Text = Popup == i
						? "M1.7 6.6L6 2.6L10.3 6.6L11.2 5.6L6 .8L.8 5.6Z"
						: "M1.7 1.4L6 5.4L10.3 1.4L11.2 2.4L6 7.2L.8 2.4Z";
					else indicator.Text = Popup == i
						? "M2 7H10Q12 7 10.5 5.5L7 1.5Q6 .3 5 1.5L1.5 5.5Q0 7 2 7Z"
						: "M2 1H10Q12 1 10.5 2.5L7 6.5Q6 7.7 5 6.5L1.5 2.5Q0 1 2 1Z";
				} else if (n.Field) {
					// A focused RichText label (on one of its links) has no caret or selection.
					RenderField(n, i == Focus && w.Type == Kind::TextField, quad, color(n.Ink));
				} else if (w.Type == Kind::TextField) {
					const auto text = DisplayText(n);
					const bool focused = i == Focus;
					const bool composing = Composing(n);
					const int start = std::min(Caret, Anchor);
					const int aPos = composing ? start + PreeditStart : Anchor;
					const int cPos = composing ? aPos + PreeditLength : Caret;
					const float caret = focused ? Width(text.substr(0, cPos), n.Size) : 0;
					const float inset = TextInset(n);
					if (focused) TextScroll = std::clamp(TextScroll, std::max(0.f, caret - std::max(0.f, b.Width - 2 * inset - 2)), caret);
					// Offsets run from the start edge: rightwards normally, leftwards right to left.
					const float shift = FieldShift(n, text);
					const float origin = n.Rtl ? b.X + b.Width - inset - shift + (focused ? TextScroll : 0) : b.X + inset + shift - (focused ? TextScroll : 0);
					auto at = [&](float advance) { return n.Rtl ? origin - advance : origin + advance; };
					const float y = b.Y + (b.Height - n.Size) * .5f;
					if (focused && cPos != aPos) {
						const float a = Width(text.substr(0, aPos), n.Size);
						quad({ std::min(at(a), at(caret)), y, std::abs(a - caret), n.Size }, (n.Accent & ~255u) | 100);
					}
					if (!text.empty()) {
						Commands.push_back({ n.Rtl ? Rect{ origin - b.Width, b.Y, b.Width, b.Height } : Rect{ origin, b.Y, b.Width, b.Height },
							n.Clip, color(n.Ink), 0, text, n.Size, 0, false, !n.Rtl });
						Commands.back().Right = n.Rtl;
					} else if (!n.Hint.empty() && !composing) {
						// The placeholder sits where typed text would start.
						const float hint = FieldShift(n, n.Hint);
						Commands.push_back({ { b.X + inset + (n.Rtl ? -hint : hint), b.Y, std::max(0.f, b.Width - 2 * inset), b.Height }, n.Clip,
							color((n.Ink & ~255u) | uint32_t((n.Ink & 255) * .45f)), 0, n.Hint, n.Size, 0, false, !n.Rtl });
						Commands.back().Right = n.Rtl;
					}
					if (composing) {
						const float left = Width(text.substr(0, start), n.Size);
						const float right = Width(text.substr(0, start + Preedit.size()), n.Size);
						quad({ std::min(at(left), at(right)), y + n.Size, right - left, 2 }, n.Accent);
					}
					if (focused && CaretOn()) quad({ at(caret) - (n.Rtl ? 1.5f : 0.f), y, 1.5f, n.Size }, CaretInk(n));
				} else if (!n.Label.empty() && w.Type == Kind::Toggle) {
					// The label sits left of the switch, inset so a hover background does not crowd it.
					const float inset = std::max(w.Padding, bg ? 12.f : 0.f);
					const Rect box = n.Rtl ? Rect{ n.Track.X + n.Track.Width + 12, b.Y, std::max(0.f, b.X + b.Width - inset - n.Track.X - n.Track.Width - 12), b.Height }
						: Rect{ b.X + inset, b.Y, std::max(0.f, n.Track.X - b.X - inset - 12), b.Height };
					n.LabelDraw = uint32_t(Commands.size());
					Commands.push_back({ box, Intersect(box, n.Clip), color(n.Ink), 0, n.Label, n.Size, 0, false, !n.Rtl });
					Commands.back().Right = n.Rtl;
				} else if (!n.Label.empty() && !n.Choices && w.Type != Kind::Checkbox && w.Type != Kind::Radio && w.Type != Kind::Path) {
					const bool rich = w.Type == Kind::RichText;
					const Rect box{ b.X + w.Padding, b.Y, std::max(0.f, b.Width - 2 * w.Padding), b.Height };
					std::string_view label = n.Label;
					if (w.Overflow == TextOverflow::Ellipsis && !rich && Width(label, n.Size) > box.Width) {
						// Drop whole characters until the rest and the ellipsis fit.
						auto& shown = n.More().Shown;
						shown.assign(label);
						while (!shown.empty() && Width(shown + "\xe2\x80\xa6", n.Size) > box.Width) {
							size_t cut = shown.size() - 1;
							while (cut > 0 && (shown[cut] & 0xc0) == 0x80) --cut;
							shown.resize(cut);
						}
						shown += "\xe2\x80\xa6";
						label = shown;
					} else if (w.Type != Kind::Link) n.LabelDraw = uint32_t(Commands.size());
					const bool link = w.Type == Kind::Link;
					// Links brighten on hover and darken while pressed, text and underline together.
					const uint32_t ink = link ? Mix(Mix(n.Ink, 0xffffffffu, .3f * hover), 0x000000ffu, .25f * press) : n.Ink;
					Commands.push_back({ box, n.Clip, color(ink), 0, label, n.Size, 0, rich, w.Align == TextAlign::Left });
					Commands.back().Right = w.Align == TextAlign::Right;
					if (liquidText) {
						// The text color tints the glass letters; its alpha is how strongly. They melt into glass they touch.
						Commands.back().Backdrop = std::max(.01f, w.BackdropBlur);
						Commands.back().Refraction = w.Refraction;
						Commands.back().Opacity = n.Alpha * (n.Disabled ? .5f : 1.f);
					}
					if (link) {
						const float width = std::min(box.Width, Width(label, n.Size));
						const float left = w.Align == TextAlign::Left ? box.X : w.Align == TextAlign::Right ? box.X + box.Width - width
							: box.X + (box.Width - width) * .5f;
						const float thick = std::max(1.f, n.Size * .07f);
						quad({ left, b.Y + b.Height * .5f + n.Size * .42f, width, thick }, ink);
					}
				}
				// A focused link of a rich text rings its words, line by line.
				if (i == Focus && FocusLink && FocusVisible) {
					const auto& spans = LinkSpans(n);
					if (FocusLink <= int(spans.size())) {
						TextRects(n, spans[FocusLink - 1].Start, spans[FocusLink - 1].End, RectScratch);
						const Rect area = w.Type == Kind::TextField ? n.Clip : OverflowClip(n);
						for (const auto& r : RectScratch) {
							Commands.push_back({ { r.X - 3, r.Y, r.Width + 6, r.Height }, area, color(Palette.Focus) });
							Commands.back().Radius = 4;
							Commands.back().Ring = 2;
						}
					}
				}
				// Composite text fields include the prefix and trailing controls in one rounded focus outline.
				// Use the frame's clip too, since the text editor only occupies part of it.
				if (i == Focus && w.Type == Kind::TextField && !(w.Style & CustomFocus)
					&& n.Parent != k_None && (Nodes[n.Parent].Spec.Style & FieldFrame)) {
					const auto& frame = Nodes[n.Parent];
					auto& ring = Commands.emplace_back(Draw{ frame.Bounds, frame.Clip, color(Palette.Focus) });
					ring.Ring = 1;
					ring.Radius = CornerRadius(frame) * frame.Transform.Scale;
					ring.Cornered = ResolveCorners(frame.Spec, ring.Radius, frame.Transform.Scale, ring.Corners);
				} else if (i == Focus && control && !(w.Style & CustomFocus) && (FocusVisible || (w.Type == Kind::TextField && w.BorderWidth >= 0))) {
					// Switches, knobs and check marks carry the ring themselves; other controls ring their bounds.
					const bool mark = w.Type == Kind::Toggle || w.Type == Kind::Checkbox || w.Type == Kind::Radio;
					if ((mark || w.Type == Kind::Slider) && (w.Type != Kind::Slider || n.Thumb != k_None)) {
						const Rect inner = w.Type == Kind::Slider ? Commands[n.Thumb].Bounds : n.Track;
						const float gap = 3;
						const Rect ring{ inner.X - gap, inner.Y - gap, inner.Width + 2 * gap, inner.Height + 2 * gap };
						// The checkbox ring follows the box's corner, offset by the gap; round marks get round rings.
						const float corner = w.Type == Kind::Checkbox
							? std::min(inner.Width * .25f, std::max(4.f, radius * .5f)) + gap : ring.Height * .5f;
						if (w.Type == Kind::Slider) n.Ring = uint32_t(Commands.size());
						Commands.push_back({ ring, OverflowClip(n), color(Palette.Focus) });
						Commands.back().Radius = corner;
						Commands.back().Ring = 2;
					} else outline(2, Palette.Focus);
				}
				n.CmdEnd = uint32_t(Commands.size());
				// A shaped clip from an ancestor: its path, image or corners.
				std::string_view maskPath{};
				Rect maskArea{}, maskView{};
				uint64_t maskTexture = 0;
				bool maskEvenOdd = false;
				if (n.ClipOwner != k_None) {
					auto& owner = Nodes[n.ClipOwner];
					const auto& ow = owner.Spec;
					if (ow.Type == Kind::Path && !owner.Label.empty()) {
						maskArea = owner.PathArea(owner.Bounds);
						const auto m = owner.MapPath(owner.Bounds);
						const float scale = std::max(m.Scale, 1e-6f);
						maskView = { (maskArea.X - m.X) / scale, (maskArea.Y - m.Y) / scale, maskArea.Width / scale, maskArea.Height / scale };
						maskPath = owner.Label;
						maskEvenOdd = (ow.Style & EvenOdd) != 0;
					} else if (ow.Type == Kind::Image && ow.Texture) {
						maskArea = owner.Bounds;
						maskTexture = ow.Texture;
					} else {
						float corners[4];
						ResolveCorners(ow, CornerRadius(owner) * owner.Transform.Scale, owner.Transform.Scale, corners);
						// Every child of the owner points its draws into this string: rebuild it only when it changes,
						// or the earlier children's draws would point at freed text.
						if (auto path = CornerPath(owner.Bounds.Width, owner.Bounds.Height, corners); path != owner.More().CornerPath) owner.More().CornerPath = std::move(path);
						maskArea = owner.Bounds;
						maskView = { 0, 0, owner.Bounds.Width, owner.Bounds.Height };
						maskPath = owner.More().CornerPath;
					}
				}
				for (uint32_t c = n.CmdBegin; c < n.CmdEnd; ++c) {
					auto& draw = Commands[c];
					draw.Owner = w.Id;
					if (draw.Backdrop <= 0 && draw.Refraction <= 0) draw.Blend = (w.Style & BlendMask) >> 6;
					if (!draw.Text.empty()) {
						draw.Font = w.Font;
						draw.Style = w.Style;
						// Rich text pieces are bidi runs that already carry their own direction.
						if (!draw.Rich || !n.Rich) draw.Rtl = n.Rtl;
						if (w.TextOutline > 0 && (w.TextOutlineColor & 255) && !draw.Path && draw.Backdrop <= 0 && draw.Refraction <= 0) {
							draw.Stroke = color(w.TextOutlineColor);
							draw.StrokeWidth = w.TextOutline * n.Transform.Scale;
						}
						// Gradient text runs from the text color to ForegroundEnd.
						if (w.ForegroundEnd && !draw.Path && draw.Backdrop <= 0 && draw.Refraction <= 0) {
							draw.ColorEnd = (w.ForegroundEnd & ~255u) | uint32_t((w.ForegroundEnd & 255) * n.Alpha * (n.Disabled ? .5f : 1.f));
							draw.Angle = w.GradientAngle;
							draw.Radial = (w.Style & RadialGradient) != 0;
							draw.Conic = (w.Style & ConicGradient) != 0;
						}
					}
					if (n.ClipRadius > 0 && draw.MaskRadius <= 0) {
						draw.Mask = n.ClipShape;
						draw.MaskRadius = n.ClipRadius;
					}
					if (n.ClipOwner != k_None) {
						draw.Mask = maskArea;
						draw.MaskRadius = 0;
						draw.MaskPath = maskPath;
						draw.MaskView = maskView;
						draw.MaskTexture = maskTexture;
						draw.MaskEvenOdd = maskEvenOdd;
					}
					if (n.Turned()) {
						// Rotated draws keep their size and turn around their own center, moved to where the
						// rotation of the widget and its ancestors puts it.
						float cx = draw.Bounds.X + draw.Bounds.Width * .5f, cy = draw.Bounds.Y + draw.Bounds.Height * .5f;
						n.Turn.Apply(cx, cy);
						draw.Bounds.X = cx - draw.Bounds.Width * .5f;
						draw.Bounds.Y = cy - draw.Bounds.Height * .5f;
						draw.Rotation += n.TurnDegrees;
						draw.Clip = n.TurnClip;
					}
				}
				if (Filtered(w)) FilterStack.push_back(i);
			}
			while (!FilterStack.empty()) { closeFilter(FilterStack.back()); FilterStack.pop_back(); }
		}

		void Render() {
			Resolve();
			if (!PaintDirty) return;
			Commands.clear();
			Fades.clear();
			for (auto& n : Nodes) {
				n.CmdBegin = n.CmdEnd = k_None;
				n.QueuedFade = false;
			}
			Spinning = false;
			Sweeping = false;
			PaintNodes(Visible);
			for (const auto& ghost : Ghosts) {
				const float t = Palette.Transition > 0 ? EaseOut(ghost.Time / Palette.Transition) : 1.f;
				const float drift = 12 * t;
				// Everything of a removed widget fades together: colors, gradient ends, strokes and glass.
				for (Draw draw : ghost.Draws) {
					draw.Fade *= 1 - t;
					if (!draw.Baked()) draw.ApplyFade();
					draw.Opacity *= 1 - t;
					draw.Bounds.Y += drift;
					draw.Clip.Y += drift;
					Commands.push_back(draw);
				}
			}
			if (!Transfer.Source && TipShown && TipNode != k_None && TipNode < Nodes.size() && Nodes[TipNode].Clip.Width > 0) {
				// The hint floats above its widget, or below when there is no room, inside the canvas.
				const auto& n = Nodes[TipNode];
				const float size = Palette.FontSize * .85f;
				ActiveFont = 0;
				// Wrap long explanations and paths using the same character boundaries as text fields.
				const float limit = std::clamp(Surface.Width - 40, 1.f, 420.f);
				const float lineHeight = size * 1.3f;
				const std::string_view hint = n.Hint;
				TipLines.clear();
				float widest = 0;
				for (int start = 0; start < int(hint.size());) {
					const auto newline = hint.find('\n', start);
					const int end = newline == hint.npos ? int(hint.size()) : int(newline);
					do {
						const int at = FitLine(hint, start, end, size, limit);
						auto line = hint.substr(start, at - start);
						while (!line.empty() && (line.back() == ' ' || line.back() == '\r')) line.remove_suffix(1);
						widest = std::max(widest, Width(line, size));
						TipLines.push_back(line);
						start = at;
					} while (start < end);
					if (newline == hint.npos) break;
					start = end + 1;
				}
				const float width = std::min(limit, widest) + 24, height = lineHeight * float(TipLines.size()) + 12;
				Rect anchor = n.Clip;
				if (n.Turned()) anchor = { TipX - 1, TipY - 1, 2, 2 };
				float y = anchor.Y - height - 8;
				if (y < 4) y = anchor.Y + anchor.Height + 8;
				const Rect box{ std::clamp(anchor.X + anchor.Width * .5f - width * .5f, 8.f, std::max(8.f, Surface.Width - width - 8)),
					std::clamp(y, 4.f, std::max(4.f, Surface.Height - height - 4)), width, height };
				Commands.push_back({ { box.X, box.Y + 3, box.Width, box.Height }, Surface, TooltipShadow });
				Commands.back().Radius = 8;
				Commands.back().Blur = 8;
				Commands.push_back({ box, Surface, TooltipBackground });
				Commands.back().Radius = 8;
				Commands.push_back({ box, Surface, Palette.Border });
				Commands.back().Radius = 8;
				Commands.back().Ring = 1.f;
				Rect text{ box.X + 12, box.Y + 6, box.Width - 24, lineHeight };
				for (auto line : TipLines) {
					Commands.push_back({ text, Surface, Palette.Foreground, 0, line, size });
					Commands.back().Rtl = n.Rtl;
					Commands.back().Left = !n.Rtl;
					Commands.back().Right = n.Rtl;
					text.Y += lineHeight;
				}
			}
			if (Popup != k_None) {
				const auto& n = Nodes[Popup];
				const auto& w = n.Spec;
				const auto menu = PopupArea();
				// The panel takes the dropdown's corners and border; rows are rounded pills inside its padding.
				const float radius = std::min(CornerRadius(n), menu.Box.Height * .5f);
				const float border = w.BorderWidth > 0 ? w.BorderWidth : w.BorderWidth == 0 ? Palette.BorderWidth : 0.f;
				// A glass dropdown opens a glass list: frosted more than the field, so the options stay readable.
				const bool glassMenu = w.BackdropBlur > 0 || w.Refraction > 0;
				Commands.push_back({ menu.Box, Surface, glassMenu ? (Palette.Surface & ~255u) | 0x99u : Palette.Surface });
				Commands.back().Radius = radius;
				if (glassMenu) {
					Commands.back().Backdrop = std::max(12.f, w.BackdropBlur * 1.6f);
					Commands.back().Refraction = w.Refraction;
					Commands.back().Merge = false;
				}
				Commands.push_back({ menu.Box, Surface, glassMenu ? 0xffffff38u : border > 0 ? (w.BorderColor ? w.BorderColor : Palette.Border)
					: Mix(Palette.Surface | 255u, Palette.Foreground | 255u, .12f) });
				Commands.back().Radius = radius;
				Commands.back().Ring = border > 0 ? border : 1.f;
				const Rect inner{ menu.Box.X + menu.Pad, menu.Box.Y + menu.Pad, menu.Box.Width - 2 * menu.Pad, menu.Box.Height - 2 * menu.Pad };
				const float rowRadius = std::max(0.f, radius - menu.Pad);
				const auto& icons = MenuOpen ? MenuIcons : n.Choices->Icons;
				for (int j = 0; j < menu.Rows; ++j) {
					const int option = FirstChoice + j;
					const Rect b{ inner.X, inner.Y + j * menu.Step, inner.Width, menu.Step };
					if (glassMenu && (option == Highlight || option == PopupSelected())) {
						// Glass lists mark options with glass pills instead of bars: the chosen one tinted by the accent,
						// the one under the pointer clear.
						const bool chosen = option == PopupSelected();
						Commands.push_back({ { b.X + 1, b.Y + 1, b.Width - 2, b.Height - 2 }, inner,
							chosen ? (n.Accent & ~255u) | 0x66u : 0xffffff2eu });
						Commands.back().Radius = std::max(0.f, rowRadius - 1);
						Commands.back().Backdrop = .01f;
						Commands.back().Refraction = std::max(4.f, w.Refraction * .6f);
						Commands.back().Merge = false;
					} else if (option == Highlight) {
						Commands.push_back({ b, inner, Palette.Hover });
						Commands.back().Radius = rowRadius;
					}
					if (option == PopupSelected()) {
						// A drag target can inherit a transparent accent to suppress its hover tint.
						const uint32_t marker = (n.Accent & 255u) ? n.Accent : Palette.Accent;
						Commands.push_back({ { n.Rtl ? b.X + b.Width - 8 : b.X + 4, b.Y + b.Height * .25f, 4, b.Height * .5f }, inner, marker });
						Commands.back().Radius = 2;
					}
					// Icon menus reserve a column after the selection marker. Plain choices stay centered.
					Rect text = b;
					const bool withIcons = !icons.empty();
					if (withIcons) {
						const float size = std::min(16.f, b.Height);
						if (size_t(option) < icons.size() && icons[option]) {
							const float x = n.Rtl ? b.X + b.Width - 16 - size : b.X + 16;
							Commands.push_back({ { x, b.Y + (b.Height - size) * .5f, size, size }, inner, n.Ink, icons[option] });
							Commands.back().Style = PixelSnapImage;
							Commands.back().Fit = ImageFit::Contain;
						}
						text.X += n.Rtl ? 8 : 40;
						text.Width = std::max(0.f, b.Width - 48);
					}
					const auto label = PopupChoice(option);
					if (!label.empty()) {
						Commands.push_back({ text, inner, n.Ink, 0, label, n.Size });
						Commands.back().Left = withIcons && !n.Rtl;
						Commands.back().Right = withIcons && n.Rtl;
						Commands.back().Font = w.Font;
						Commands.back().Rtl = n.Rtl;
					}
				}
			}
			if (Transfer.Source) {
				// A target with a set but fully transparent Accent draws its own hover feedback.
				if (Transfer.Target) {
					const auto& target = Nodes[Find(Transfer.Target)];
					if (!(target.Spec.Accent && !(target.Spec.Accent & 255)))
						Commands.push_back({ target.Bounds, target.Clip, (target.Accent & ~255u) | 100 });
				}
				// A source with a set but transparent Accent shows its own drag feedback, such as a torn-off window.
				const auto& dragged = Nodes[Find(Transfer.Source)];
				if (!KeyboardDrag && !(dragged.Spec.Accent && !(dragged.Spec.Accent & 255))) {
					const auto& source = dragged;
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
					// A source drawn by its children, such as a tab, shows its accessible name.
					const std::string_view text = !source.Label.empty() && !source.Choices ? std::string_view(source.Label) : source.Name;
					if (!text.empty()) Commands.push_back({ ghost, Intersect(ghost, Surface), source.Ink, 0, text, source.Size });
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
		// Check the entire shared prefix before mutating anything. A rejected submit must leave the old document intact.
		d.ChangedSpecs.clear();
		const auto common = std::min(widgets.size(), d.Nodes.size());
		bool same = widgets.size() == d.Nodes.size();
		const bool tail = common && !d.HasTransitions && !d.HasZ && !d.Transfer.Source && d.Motions.empty()
			&& d.Fingers.empty() && d.Popup == k_None && d.Animations.empty()
			&& (widgets.size() == common + 1 || d.Nodes.size() == common + 1);
		same |= tail;
		for (uint32_t i = 0; same && i < common; ++i) {
			const auto& w = widgets[i];
			const auto& n = d.Nodes[i];
			if (n.FoldClosing) { same = false; break; }
			// Byte equality is sufficient. Padding differences take the field comparison below.
			const bool identical = std::memcmp(&w, &n.Spec, sizeof(Widget)) == 0;
			if (!identical) {
				auto old = n.Spec;
				old.Value = w.Value;
				old.TextOffset = w.TextOffset;
				old.TextLength = w.TextLength;
				old.NameOffset = w.NameOffset;
				old.HintOffset = w.HintOffset;
				old.Background = w.Background;
				old.BackgroundEnd = w.BackgroundEnd;
				old.BorderColor = w.BorderColor;
				old.BorderColorEnd = w.BorderColorEnd;
				old.Foreground = w.Foreground;
				old.ForegroundEnd = w.ForegroundEnd;
				old.TextOutlineColor = w.TextOutlineColor;
				old.Accent = w.Accent;
				if (old != w || !Valid(w, utf8.size())) { same = false; break; }
			} else if (uint64_t(w.TextOffset) + w.TextLength > utf8.size() ||
				uint64_t(w.NameOffset) + w.NameLength > utf8.size() || uint64_t(w.HintOffset) + w.HintLength > utf8.size()) return false;
			if (n.Name != utf8.substr(w.NameOffset, w.NameLength) || n.Hint != utf8.substr(w.HintOffset, w.HintLength)) {
				same = false;
				break;
			}
			if (!identical || n.Target != w.Value || n.Label != utf8.substr(w.TextOffset, w.TextLength)) d.ChangedSpecs.push_back(i);
		}
		if (same && tail) same = d.EditTail(widgets, utf8);
		if (same) {
			for (auto i : d.ChangedSpecs) {
				const auto& w = widgets[i];
				auto& n = d.Nodes[i];
				const auto label = utf8.substr(w.TextOffset, w.TextLength);
				if (label != n.Label) SetText(w.Id, label);
				d.Change(i, w.Value, false);
				const auto& old = n.Spec;
				const bool inherited = old.Accent != w.Accent || old.Foreground != w.Foreground;
				const bool repaint = inherited || old.Background != w.Background || old.BackgroundEnd != w.BackgroundEnd
					|| old.BorderColor != w.BorderColor || old.BorderColorEnd != w.BorderColorEnd || old.ForegroundEnd != w.ForegroundEnd
					|| old.TextOutlineColor != w.TextOutlineColor;
				n.Spec = w;
				if (!repaint) continue;
				if (inherited && n.First != k_None) d.MeasureDirty = d.LayoutDirty = true;
				else {
					d.InheritColors(n);
					if (!d.Repaint(i)) d.PaintDirty = true;
				}
			}
			return true;
		}
		auto& nodes = d.SpareNodes;
		auto& index = d.SpareIndex;
		nodes.clear();
		if (nodes.capacity() > widgets.size() * 8 + 1024) nodes.shrink_to_fit();
		nodes.reserve(widgets.size());
		index.Reset(widgets.size());
		// Widgets usually keep their order and follow their parent or a sibling, so both are found without a lookup.
		uint32_t expected = 0, lastParent = k_None;
		std::vector<char> fresh;
		fresh.reserve(widgets.size());
		bool hasZ = false, hasTransitions = false;
		std::vector<DuplicateKey> duplicates;
		for (const Widget& w : widgets) {
			const auto i = uint32_t(nodes.size());
			if (!Valid(w, utf8.size())) return false;
			if (const auto kept = index.Add(w.Id, i); kept != k_None) {
				// A second widget with a key drops out instead of failing the whole screen; the host reports it.
				const auto& first = nodes[kept].Spec;
				const auto second = uint32_t(&w - widgets.data());
				uint32_t firstAt = 0;
				while (widgets[firstAt].Id != w.Id) ++firstAt;
				const auto known = [&](const DuplicateKey& k) { return k.Id == w.Id; };
				if (std::ranges::none_of(d.Duplicates, known) && std::ranges::none_of(duplicates, known))
					duplicates.push_back({ w.Id, first.Parent, w.Parent, first.Type, w.Type, firstAt, second });
				continue;
			}
			auto& n = nodes.emplace_back(w);
			if (w.TextLength) n.Label = utf8.substr(w.TextOffset, w.TextLength);
			// Rich fields and RichText labels share one parser, layout and renderer.
			if ((w.Type == Kind::TextField && (w.Options & RichEditing) && (w.Options & Multiline)) || w.Type == Kind::RichText) {
				const std::string markup = std::move(n.Label);
				LoadRich(n, markup);
			}
			if (w.NameLength) n.Name = utf8.substr(w.NameOffset, w.NameLength);
			n.ParseChoices();
			if (w.HintLength) n.Hint = utf8.substr(w.HintOffset, w.HintLength);
			// Wrapping labels reuse the multiline field layout for their lines and natural height.
			if ((w.Options & Multiline) || w.Type == Kind::RichText || (w.Type == Kind::Text && w.Overflow == TextOverflow::Wrap))
				n.Field = std::make_unique<FieldLayout>();
			n.Target = n.Current = n.Value(w.Value);
			if (w.Parent) {
				const uint32_t parent = lastParent != k_None && nodes[lastParent].Spec.Id == w.Parent ? lastParent
					: i && nodes[i - 1].Spec.Id == w.Parent ? i - 1 : index.Get(w.Parent);
				if (parent == k_None || parent == i) return false;
				n.Parent = lastParent = parent;
				auto& p = nodes[n.Parent];
				n.Depth = p.Depth + 1;
				if (n.Depth > k_MaxDepth) return false;
				if (p.Last == k_None) p.First = i;
				else nodes[p.Last].Next = i;
				p.Last = i;
			}
			n.Animated = (w.Options & Animated) || (n.Parent != k_None && nodes[n.Parent].Animated);
			if (w.ZIndex) hasZ = true;
			if (w.Options & (Animated | Fold)) hasTransitions = true;
			const uint32_t previous = expected < d.Nodes.size() && d.Nodes[expected].Spec.Id == w.Id ? expected : d.Find(w.Id);
			if (previous != k_None) expected = previous + 1;
			const bool isNew = previous == k_None || d.Nodes[previous].Spec.Type != w.Type;
			fresh.push_back(isNew);
			if (isNew) {
				// Only the topmost new widget fades in, so a new panel enters as one piece.
				const bool parentEntering = n.Parent != k_None && fresh[n.Parent] && nodes[n.Parent].Animated;
				if (n.Animated && !parentEntering && d.Palette.Transition > 0 && !d.Nodes.empty()) {
					n.EnterTime = 0;
					d.Transiting = true;
				}
				// A fold grows open from zero; one inside a new parent grows with it.
				if ((w.Options & Fold) && !(w.Options & Hidden) && n.Parent != k_None && !fresh[n.Parent]
					&& d.FoldSeconds() > 0 && !d.Nodes.empty()) {
					n.FoldTime = 0;
					d.Folding = true;
				}
				continue;
			}
			const auto& old = d.Nodes[previous];
			if (w.Options & Fold) {
				n.FoldTime = old.FoldTime;
				n.FoldFrom = old.FoldFrom;
				const bool wasHidden = (old.Spec.Options & Hidden) || old.FoldClosing, hide = w.Options & Hidden;
				if (d.FoldSeconds() > 0) {
					if (hide != wasHidden) {
						// Starts from the height on screen, so a fold reversed midway turns back smoothly.
						n.FoldFrom = (old.Spec.Options & Hidden) ? 0.f : old.Bounds.Height;
						n.FoldTime = 0;
					}
					if (hide && n.FoldTime >= 0) {
						n.FoldClosing = true;
						n.Spec.Options &= ~uint32_t(Hidden);
					}
				} else n.FoldTime = -1;
				if (n.FoldTime >= 0) d.Folding = true;
			}
			// Measured text stays while the text and its font do; a wrapped label keeps its lines as well.
			if (old.TextEpoch == d.MeasureEpoch && w.Type != Kind::TextField && !n.Rich && w.Font == old.Spec.Font && n.Label == old.Label) {
				const bool wraps = w.Type == Kind::Text && n.Field;
				if (!n.Field || (wraps && old.Field && w.Padding == old.Spec.Padding && w.Style == old.Spec.Style && w.Align == old.Spec.Align)) {
					n.TextWidth = old.TextWidth;
					n.TextSize = old.TextSize;
					n.TextEpoch = old.TextEpoch;
					if (wraps) *n.Field = *old.Field;
				}
			}
			// Parsing a path is the costly part of measuring it.
			if (w.Type == Kind::Path && old.Rare && old.Rare->PathParsed && n.Label == old.Label) n.Rare = std::make_unique<Node::Extras>(*old.Rare);
			n.HoverMix = old.HoverMix;
			n.PressMix = old.PressMix;
			if (n.Animated && d.Palette.Transition > 0) {
				n.EnterTime = old.EnterTime;
				if (old.Clip.Width > 0 && old.Clip.Height > 0) {
					n.BeforeX = old.Bounds.X;
					n.BeforeY = old.Bounds.Y;
					n.FlipPending = d.FlipsPending = true;
				}
			}
			n.Offset = old.Offset;
			if (n.IsDropdown() && old.IsDropdown() && n.Label == old.Label && !old.Choices->Icons.empty())
				n.Choices->Icons = old.Choices->Icons;
			n.BarAge = old.BarAge;
			if (n.Field && old.Field) {
				n.Field->Scroll = old.Field->Scroll;
				n.Field->Revealed = old.Field->Revealed;
			}
			n.Transform = old.Transform;
			if (!n.IsDropdown() && n.ValueDuration(d.Palette.Transition) > 0 && old.Current != n.Target) {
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
			const auto at = index.Get(w.Id);
			if (at == k_None || nodes[at].Spec.Type != w.Type) return k_None;
			for (auto i = at; i != k_None; i = nodes[i].Parent)
				if (nodes[i].Spec.Options & (Hidden | Disabled)) return k_None;
			return at;
		};
		std::erase_if(d.Motions, [&](const auto& motion) {
			const auto next = index.Get(motion.Id);
			return next == k_None || nodes[next].Spec.Type != d.Nodes[d.Find(motion.Id)].Spec.Type;
		});
		std::erase_if(d.Fingers, [&](const auto& f) {
			return (f.Press && remap(d.Find(f.Press)) == k_None) || (f.Scroll && remap(d.Find(f.Scroll)) == k_None);
		});
		auto focus = remap(d.Focus);
		if (focus == k_None || nodes[focus].Label != d.Nodes[d.Focus].Label ||
			((nodes[focus].Spec.Options ^ d.Nodes[d.Focus].Spec.Options) & (ReadOnly | Multiline))) d.ClearPreedit();
		// An unrelated rebuild (e.g. new log messages) must not dismiss a choice list.
		auto menuOwner = remap(d.Popup);
		if (menuOwner != k_None && !d.MenuOpen && (nodes[menuOwner].Label != d.Nodes[d.Popup].Label ||
			(nodes[menuOwner].Spec.Options & ReadOnly))) menuOwner = k_None;
		if (menuOwner == k_None) d.ClosePopup();
		const auto tip = d.TipNode == k_None ? k_None : remap(d.TipNode);
		// A rebuild between the press and the drag threshold must preserve the original grab.
		d.Candidate = remap(d.Candidate);
		if (d.Candidate != k_None && (nodes[d.Candidate].Spec.Options & (Draggable | ReadOnly)) != Draggable)
			d.Candidate = k_None;
		// A drag survives a rebuild while its source does, so a drop can add targets as the drag begins. The
		// target stays while it is still a drop target, so a release without another move still drops.
		if (d.Transfer.Source) {
			if (remap(d.Find(d.Transfer.Source)) == k_None) CancelDrag();
			else if (d.Transfer.Target) {
				const auto target = remap(d.Find(d.Transfer.Target));
				if (target == k_None || !(nodes[target].Spec.Options & DropTarget)) d.Transfer.Target = 0;
			}
		}
		for (auto& n : nodes) {
			if (n.Spec.Type != Kind::TextField) continue;
			const auto previous = d.Find(n.Spec.Id);
			if (previous == k_None) continue;
			auto& old = d.Nodes[previous];
			// Styles refer to links and images by index, so those have to be the same as well.
			auto begins = [](const auto& all, const auto& first) {
				return first.size() <= all.size() && std::equal(first.begin(), first.end(), all.begin());
			};
			const bool sameStyles = !n.Rich == !old.Rich && (!n.Rich || (n.Rich->Styles == old.Rich->Styles
				&& begins(old.Rich->Links, n.Rich->Links) && begins(old.Rich->Images, n.Rich->Images)));
			if (old.History && old.Label == n.Label && sameStyles && !((old.Spec.Options ^ n.Spec.Options) & Multiline))
				n.History = std::move(old.History);
			if (n.Rich && old.Rich && old.Label == n.Label && sameStyles) {
				// Equal styles use the same indexes; the old lists also hold what the undo history refers to.
				n.Rich->Links = std::move(old.Rich->Links);
				n.Rich->Images = std::move(old.Rich->Images);
				n.Rich->Typing = old.Rich->Typing;
				n.Rich->TypingAt = old.Rich->TypingAt;
				n.Rich->SavedAnchor = old.Rich->SavedAnchor;
				n.Rich->SavedCaret = old.Rich->SavedCaret;
			}
		}
		if (focus != k_None && d.Nodes[d.Focus].Label != nodes[focus].Label) d.Caret = d.Anchor = int(nodes[focus].Label.size());
		d.Focus = focus;
		if (d.ThumbNode != k_None) {
			// The knob stays where the pointer holds it.
			const float held = d.Nodes[d.ThumbNode].Current;
			d.ThumbNode = remap(d.ThumbNode);
			if (d.ThumbNode == k_None) d.ThumbMoved = false;
			else if (d.ThumbMoved) {
				nodes[d.ThumbNode].Current = held;
				nodes[d.ThumbNode].Animating = false;
			}
		}
		d.Press = remap(d.Press);
		d.Drag = remap(d.Drag);
		d.Hover = remap(d.Hover);
		d.Animations.clear();
		for (uint32_t i = 0; i < nodes.size(); ++i)
			if (nodes[i].Animating) d.Animations.push_back(i);
		if (d.Palette.Transition > 0) d.CaptureGhosts(nodes, index);
		// A Split keeps its dragged sizes while its children and their weights stay the same. During a divider drag
		// new weights don't count: owners often store the dragged sizes as weights and rebuild, which must not end the drag.
		for (uint32_t i = 0; i < nodes.size(); ++i) {
			auto& n = nodes[i];
			if (n.Spec.Type != Kind::Split) continue;
			const auto previous = d.Find(n.Spec.Id);
			if (previous == k_None || d.Nodes[previous].Spec.Type != Kind::Split || d.Nodes[previous].Shares().empty()) continue;
			const auto& old = d.Nodes[previous];
			const bool dragged = d.SplitDrag.Split == n.Spec.Id;
			auto a = n.First, b = old.First;
			bool matching = true;
			for (; matching && a != k_None && b != k_None; a = nodes[a].Next, b = d.Nodes[b].Next) {
				const auto& x = nodes[a].Spec; const auto& y = d.Nodes[b].Spec;
				matching = x.Id == y.Id && (dragged || x.Weight == y.Weight) && ((x.Options ^ y.Options) & Hidden) == 0;
			}
			if (matching && a == k_None && b == k_None) n.More().Shares = old.Rare->Shares;
		}
		if (d.SplitDrag.Split && d.Find(d.SplitDrag.Split) == k_None) d.SplitDrag = {};
		d.HasZ = hasZ;
		d.ZOrder.clear();
		d.HasTransitions = hasTransitions;
		d.Fades.clear();
		d.Nodes.swap(nodes);
		d.Index.Swap(index);
		d.Duplicates.insert(d.Duplicates.end(), duplicates.begin(), duplicates.end());
		if (menuOwner != k_None) d.Popup = menuOwner;
		d.TipNode = tip;
		if (tip == k_None) d.TipShown = false;
		d.ModalRoot = k_None;
		d.Commands.clear();
		d.MeasureDirty = d.LayoutDirty = true;
		return true;
	}

	Theme Document::Snapshot(WidgetTree& output) const {
		output.Clear();
		for (const auto& n : m_Data->Nodes) {
			auto spec = n.Spec;
			spec.Value = n.Target;
			output.Add(spec, n.Label, n.Name, n.Hint);
		}
		return m_Data->Palette;
	}

	float Document::GetTransition() const { return m_Data->Palette.Transition; }
	bool Document::SetTheme(const Theme& theme) {
		return SetTheme(theme, theme.Surface, theme.Scrim);
	}

	bool Document::SetTheme(const Theme& theme, uint32_t tooltipBackground, uint32_t tooltipShadow) {
		if (!(theme.FontSize > 0 && theme.FontSize <= 4096 && theme.Radius >= 0 && theme.Radius <= 1e6f
			&& theme.BorderWidth >= 0 && theme.BorderWidth <= 1e6f && theme.Transition >= 0 && theme.Transition <= 10
			&& theme.ScrollbarWidth >= 0 && theme.ScrollbarWidth <= 64)) return false;
		if (m_Data->Palette != theme) m_Data->ChangeTheme(theme);
		if (m_Data->TooltipBackground != tooltipBackground || m_Data->TooltipShadow != tooltipShadow) {
			m_Data->TooltipBackground = tooltipBackground;
			m_Data->TooltipShadow = tooltipShadow;
			if (m_Data->TipShown) m_Data->PaintDirty = true;
		}
		return true;
	}
	void Document::SetFlatControls(bool enabled) {
		if (m_Data->FlatControls == enabled) return;
		m_Data->FlatControls = enabled;
		m_Data->PaintDirty = true;
	}
	void Document::SetScrollbarArrows(bool enabled) {
		auto& d = *m_Data;
		if (d.BarArrows == enabled) return;
		d.BarArrows = enabled;
		d.BarDrag = 0;
		d.BarStep = 0;
		d.PaintDirty = true;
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
		// Rich texts compare their markup, so resubmitting the same markup keeps the caret and the undo history.
		if (n.Rich) {
			std::string_view current;
			if (GetText(id, current) && current == text) return true;
		} else if (n.Label == text) return true;
		if (i == d.Focus) d.ClearPreedit();
		if (i == d.Popup) d.ClosePopup();
		const bool linked = n.Rich && !n.Rich->Links.empty();
		if (n.Rich) {
			LoadRich(n, text);
			n.Rich->TypingAt = n.Rich->SavedAnchor = n.Rich->SavedCaret = -1;
		} else n.Label = text;
		n.TextEpoch = 0;
		if (n.Spec.Type == Kind::Path) {
			// The shape's extent sets its clip and, for -1 sizes, its size.
			if (d.NeedsRemeasure(i)) d.MeasureDirty = true;
			d.LayoutDirty = true;
			return true;
		}
		// Wrapped labels break their lines again; rich labels whose size does not follow their text only repaint.
		if (n.Field && n.Spec.Type != Kind::TextField) {
			if (n.Spec.Type == Kind::RichText) {
				d.FieldChanged(i);
				// Labels with links take clicks: gaining or losing them changes what is interactive.
				if (linked != !n.Rich->Links.empty()) d.LayoutDirty = true;
			} else d.MeasureDirty = d.LayoutDirty = true;
			return true;
		}
		if (n.Choices) {
			n.ParseChoices();
			n.Target = n.Current = n.Value(n.Target);
			d.MeasureDirty = d.LayoutDirty = true;
			return true;
		}
		if (n.Spec.Type == Kind::TextField) {
			n.History.reset();
			if (d.Focus == i) d.SetCaret(int(n.Label.size()), false);
			d.FieldChanged(i);
			return true;
		}
		if (d.NeedsRemeasure(i)) {
			if (!d.ArrangeLeaf(i, true)) d.MeasureDirty = d.LayoutDirty = true;
		}
		else if (!n.Clip.Width || !n.Clip.Height) return true;
		else if (!d.PaintDirty && !d.LayoutDirty && n.LabelDraw != k_None && !text.empty()
			// An ellipsis is cut by the paint pass, and a drag's ghost shows a second copy of the label.
			&& n.Spec.Overflow != TextOverflow::Ellipsis && !d.Transfer.Source) {
			d.Commands[n.LabelDraw].Text = n.Label;
			++d.Counters.Patches;
		} else d.PaintDirty = true;
		return true;
	}
	bool Document::GetText(Key id, std::string_view& text) const {
		auto i = m_Data->Find(id);
		if (i == k_None) return false;
		const auto& n = m_Data->Nodes[i];
		if (n.Rich) {
			if (n.Rich->MarkupDirty) {
				n.Rich->Markup.clear();
				RichMarkup(n.Rich->Markup, n.Label, *n.Rich, 0, int(n.Label.size()));
				n.Rich->MarkupDirty = false;
			}
			text = n.Rich->Markup;
			return true;
		}
		text = n.Label;
		return true;
	}
	Key Document::Focused() const {
		return m_Data->Focus == k_None ? 0 : m_Data->Nodes[m_Data->Focus].Spec.Id;
	}
	bool Document::SetFocus(Key id) {
		auto& d = *m_Data;
		if (!id) { d.Select(k_None); return true; }
		const auto i = d.Find(id);
		if (i == k_None || !d.Focusable(d.Nodes[i])) return false;
		d.Resolve();
		if (d.Nodes[i].Disabled || !d.BringIntoView(i, false)) return false;
		const bool already = d.Focus == i;
		d.Select(i);
		// A rich label is focused at its first link.
		if (!already && d.Nodes[i].Spec.Type == Kind::RichText) d.EnterLinks(false);
		return true;
	}
	Key Document::FocusedField() const {
		return m_Data->Editing() ? m_Data->Nodes[m_Data->Focus].Spec.Id : 0;
	}
	Cursor Document::GetCursor() const {
		const auto& d = *m_Data;
		auto splitCursor = [&](Key id) {
			const auto i = d.Find(id);
			if (i == k_None) return Cursor::Default;
			return d.Nodes[i].Across() ? Cursor::ResizeHorizontal : Cursor::ResizeVertical;
		};
		if (d.SplitDrag.Split) return splitCursor(d.SplitDrag.Split);
		// ClaimPointer releases the ordinary press. Keep the handle's cursor until the mouse is released.
		auto cursorOf = [&](uint32_t node) {
			if (node == k_None || node >= d.Nodes.size() || d.Nodes[node].Disabled) return Cursor::Default;
			const auto& w = d.Nodes[node].Spec;
			if (auto it = d.Cursors.find(w.Id); it != d.Cursors.end()) return it->second;
			return (w.Options & ScrubHorizontal) && !(w.Options & ReadOnly) ? Cursor::ResizeHorizontal : Cursor::Default;
		};
		for (const auto& pointer : d.Pointers)
			if (pointer.Finger < 0 && pointer.Claimed)
				if (const auto cursor = cursorOf(d.Find(pointer.Id)); cursor != Cursor::Default) return cursor;
		for (const uint32_t node : { d.Press, d.Drag, d.Hover })
			if (const auto cursor = cursorOf(node); cursor != Cursor::Default) return cursor;
		if (d.HoverSplit) return splitCursor(d.HoverSplit);
		if (d.Hover != k_None && d.Hover < d.Nodes.size()) {
			const auto& n = d.Nodes[d.Hover];
			if (n.Spec.Type == Kind::TextField && !(n.Spec.Options & Disabled)) return Cursor::Text;
		}
		return Cursor::Default;
	}
	void Document::SetCursor(Key id, Cursor cursor) {
		if (cursor == Cursor::Default) m_Data->Cursors.erase(id);
		else m_Data->Cursors[id] = cursor;
	}
	bool Document::CanEdit() const {
		return m_Data->Editing() && !(m_Data->Nodes[m_Data->Focus].Spec.Options & ReadOnly);
	}
	bool Document::IsMultiline() const {
		return m_Data->Editing() && m_Data->Nodes[m_Data->Focus].Field != nullptr;
	}
	std::string_view Document::Selection() const {
		auto& d = *m_Data;
		if (!d.Editing() || (d.Nodes[d.Focus].Spec.Options & Password)) return {};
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
		// Enter and Space on a focused link of a rich field open it, as on a RichText label.
		if (d.FocusLink && (action == EditAction::NewLine || action == EditAction::Submit || (action == EditAction::Insert && text == " ")))
			return d.ActivateLink();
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
			// An open group ends here: later edits are a step of their own.
			h.Open = 0;
			h.GroupAnchor = h.GroupCaret = -1;
			// A group goes back (or forward) as a whole: undo ends on its first edit's selection, redo on its last's.
			if (undo) {
				bool joined;
				do {
					const auto& e = h.Edits[h.Cursor - 1];
					label.replace(e.At, e.Inserted.size(), e.Removed);
					if (n.Rich) n.Rich->Replace(e.At, int(e.Inserted.size()), e.Removed.size(), &e.RemovedStyles, {});
					d.Anchor = e.Anchor;
					d.SetCaret(e.Caret, true);
					joined = e.Joined;
					--h.Cursor;
				} while (joined && h.Cursor > 0);
			} else {
				do {
					const auto& e = h.Edits[h.Cursor];
					label.replace(e.At, e.Removed.size(), e.Inserted);
					if (n.Rich) n.Rich->Replace(e.At, int(e.Removed.size()), e.Inserted.size(), &e.InsertedStyles, {});
					if (e.AfterAnchor >= 0 && e.AfterAnchor <= int(label.size()) && e.AfterCaret >= 0 && e.AfterCaret <= int(label.size())) {
						d.Anchor = e.AfterAnchor;
						d.SetCaret(e.AfterCaret, true);
					} else d.SetCaret(e.At + int(e.Inserted.size()), false);
					++h.Cursor;
				} while (h.Cursor < h.Edits.size() && h.Edits[h.Cursor].Joined);
			}
			return edited();
		}
		if (action == EditAction::DeleteWordLeft && lo == hi) lo = d.WordEdge(label, lo, false);
		if (action == EditAction::DeleteWordRight && lo == hi) hi = d.WordEdge(label, hi, true);
		if (action == EditAction::Backspace && lo == hi) {
			lo = d.StepCaret(label, lo, false);
			// Backspace after a list number removes the whole number, ending that item.
			if (n.Rich && lo < hi && (n.Rich->At(lo).Bits & k_NumberBit))
				while (lo > 0 && label[lo - 1] != '\n' && (n.Rich->At(lo - 1).Bits & k_NumberBit)) --lo;
		}
		if (action == EditAction::Delete && lo == hi) hi = d.StepCaret(label, hi, true);
		std::string continued;
		size_t numbered = 0;
		if (action == EditAction::NewLine) {
			if (!n.Field) return false;
			text = "\n";
			// A new line in a bullet or numbered list starts another item; Enter on an empty item ends the list.
			if (n.Rich && lo == hi) {
				const size_t para = label.rfind('\n', lo > 0 ? size_t(lo - 1) : 0);
				const size_t start = lo == 0 || para == label.npos ? 0 : para + 1;
				const size_t number = NumberLength(*n.Rich, label, start);
				const std::string_view prefix = number ? std::string_view(label).substr(start, number)
					: std::string_view(label).substr(start).starts_with(k_Bullet) ? k_Bullet : std::string_view{};
				if (!prefix.empty()) {
					if (size_t(lo) == start + prefix.size() && (size_t(lo) == label.size() || label[lo] == '\n')) {
						lo = int(start);
						text = {};
					} else if (size_t(lo) >= start + prefix.size()) {
						continued = "\n";
						// The number is counted again after the edit.
						continued += number ? std::string_view("1. ") : prefix;
						numbered = number ? 3 : 0;
						text = continued;
					}
				}
			}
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
		if (n.Spec.MaxLength) {
			const size_t kept = CountChars(label) - CountChars(std::string_view(label).substr(lo, hi - lo));
			insert.resize(PrefixBytes(insert, kept >= n.Spec.MaxLength ? 0 : n.Spec.MaxLength - kept));
		}
		if (insert.empty() && (action == EditAction::Insert || lo == hi)) return true;
		const auto removed = std::string_view(label).substr(lo, hi - lo);
		if (removed == insert) { d.SetCaret(hi, false); return true; }
		if (!n.History) n.History = std::make_unique<TextHistory>();
		const size_t pushes = n.History->Pushes;
		if (n.Rich) {
			const CharStyle style = d.InsertStyle(n, lo);
			std::vector<CharStyle> removedStyles(n.Rich->Styles.begin() + std::min(lo, int(n.Rich->Styles.size())),
				n.Rich->Styles.begin() + std::min(hi, int(n.Rich->Styles.size())));
			std::vector<CharStyle> insertedStyles(insert.size(), style);
			// A heading ends at its line break: what follows a new line is body text.
			if (const size_t brk = insert.find('\n'); brk != insert.npos)
				for (size_t j = brk; j < insert.size(); ++j) insertedStyles[j].Heading = 0;
			if (numbered && insert.size() == 1 + numbered) {
				CharStyle number{};
				number.Bits = k_NumberBit;
				std::fill(insertedStyles.begin() + 1, insertedStyles.end(), number);
			}
			n.History->Record(lo, d.Anchor, d.Caret, removed, insert, std::move(removedStyles), insertedStyles);
			n.Rich->Replace(lo, hi - lo, insert.size(), &insertedStyles, style);
			n.Rich->TypingAt = -1;
		} else n.History->Record(lo, d.Anchor, d.Caret, removed, insert);
		label.replace(lo, hi - lo, insert);
		d.SetCaret(lo + int(insert.size()), false);
		d.Renumbered(n, pushes);
		return edited();
	}
	bool Document::BeginEditGroup(Key field, bool joinLast) {
		auto& d = *m_Data;
		const auto i = d.Find(field);
		if (i == k_None || d.Nodes[i].Spec.Type != Kind::TextField) return false;
		auto& n = d.Nodes[i];
		if (!n.History) n.History = std::make_unique<TextHistory>();
		auto& h = *n.History;
		if (h.Depth++ > 0) return true;
		h.Open = 0;
		h.GroupAnchor = h.GroupCaret = -1;
		if (joinLast && h.Cursor > 0) {
			// The group continues the latest step: count that step's edits as its own.
			size_t k = h.Cursor;
			while (k > 0 && h.Edits[k - 1].Joined) --k;
			h.Open = h.Cursor - k + 1;
		} else if (d.Focus == i) {
			h.GroupAnchor = d.Anchor;
			h.GroupCaret = d.Caret;
		}
		return true;
	}
	bool Document::EndEditGroup(Key field) {
		auto& d = *m_Data;
		const auto i = d.Find(field);
		if (i == k_None || !d.Nodes[i].History) return false;
		auto& h = *d.Nodes[i].History;
		if (h.Depth == 0) return false;
		if (--h.Depth > 0) return true;
		// Redo of the group ends on the selection it ended with.
		if (h.Open > 0 && h.Cursor == h.Edits.size() && d.Focus == i) {
			h.Edits.back().AfterAnchor = d.Anchor;
			h.Edits.back().AfterCaret = d.Caret;
		}
		h.Open = 0;
		h.GroupAnchor = h.GroupCaret = -1;
		return true;
	}

	std::span<const SemanticNode> Document::Semantics() {
		auto& d = *m_Data;
		d.Resolve(true);
		d.Accessible.clear();
		d.LinkTargets.clear();
		if (d.ModalRoot != k_None) d.CollectSemantics(d.ModalRoot, 0);
		else for (uint32_t i = 0; i < d.Nodes.size(); ++i)
			if (d.Nodes[i].Parent == k_None) d.CollectSemantics(i, 0);
		return d.Accessible;
	}
	bool Document::Perform(Key id, Action action) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None) {
			// A link node of a rich text: focus moves to the link; activating it is a click on it.
			const auto target = std::find_if(d.LinkTargets.begin(), d.LinkTargets.end(), [&](const auto& t) { return t.Id == id; });
			if (target == d.LinkTargets.end()) return false;
			const Key owner = target->Owner;
			const int span = target->Span;
			const auto o = d.Find(owner);
			if (o == k_None || (action != Action::Focus && action != Action::Activate && action != Action::Reveal)) return false;
			d.ShowFocus(true);
			d.Resolve(true);
			for (auto j = o; j != k_None; j = d.Nodes[j].Parent)
				if (d.Nodes[j].Spec.Options & (Hidden | ExcludeSemantics)) return false;
			if (d.Nodes[o].Disabled || span >= d.LinkStops(d.Nodes[o])) return false;
			if (action == Action::Reveal) return d.BringIntoView(o, true);
			if (!SetFocus(owner)) return false;
			d.FocusLink = span + 1;
			d.RevealLink();
			d.PaintDirty = true;
			if (action == Action::Activate) d.ActivateLink();
			return true;
		}
		d.ShowFocus(true);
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
		// A keyboard edit past the limit is refused; the next sync puts the field's text back on the keyboard.
		if (n.Spec.MaxLength && CountChars(text) > n.Spec.MaxLength) return false;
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
			const size_t pushes = n.History->Pushes;
			const size_t gone = n.Label.size() - tail - at, added = committed.size() - tail - at;
			if (n.Rich) {
				const CharStyle style = d.InsertStyle(n, int(at));
				std::vector<CharStyle> removedStyles(n.Rich->Styles.begin() + std::min(at, n.Rich->Styles.size()),
					n.Rich->Styles.begin() + std::min(at + gone, n.Rich->Styles.size()));
				std::vector<CharStyle> insertedStyles(added, style);
				n.History->Record(int(at), d.Anchor, d.Caret, std::string_view(n.Label).substr(at, gone),
					committed.substr(at, added), std::move(removedStyles), insertedStyles);
				n.Rich->Replace(int(at), int(gone), added, &insertedStyles, style);
				n.Rich->TypingAt = -1;
			} else
			n.History->Record(int(at), d.Anchor, d.Caret, std::string_view(n.Label).substr(at, gone),
				committed.substr(at, added));
			n.Label = std::move(committed);
			int positions[2] = { first, last };
			d.Renumbered(n, pushes, positions);
			first = positions[0];
			last = positions[1];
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
	bool Document::GetPointer(float& x, float& y) const {
		const auto& d = *m_Data;
		if (d.PointerX < 0 || d.PointerY < 0) return false;
		x = d.PointerX;
		y = d.PointerY;
		return true;
	}
	bool Document::IsPressed(Key id) const {
		const auto& d = *m_Data;
		if (!id) return false;
		if (d.Press < d.Nodes.size() && d.Nodes[d.Press].Spec.Id == id) return true;
		return std::any_of(d.Fingers.begin(), d.Fingers.end(), [id](const auto& finger) { return finger.Press == id; });
	}

	Key Document::Hovered() const {
		const auto& d = *m_Data;
		return d.Hover == k_None || d.Hover >= d.Nodes.size() ? 0 : d.Nodes[d.Hover].Spec.Id;
	}
	bool Document::Format(Key id, FormatAction action, uint32_t value) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || action > FormatAction::Size) return false;
		if ((action == FormatAction::Heading && value > 3) || (action == FormatAction::Size && value > 1024)) return false;
		auto& n = d.Nodes[i];
		if (!d.RichEditable(n)) return false;
		d.Select(i);
		d.ClearPreedit();
		auto& r = *n.Rich;
		auto& label = n.Label;
		int lo = std::min(d.Anchor, d.Caret), hi = std::max(d.Anchor, d.Caret);
		if (!n.History) n.History = std::make_unique<TextHistory>();
		const size_t pushes = n.History->Pushes;
		auto changed = [&] {
			r.MarkupDirty = true;
			d.Renumbered(n, pushes);
			d.FieldChanged(i);
			d.Emit(i, EventType::Edited);
			return true;
		};
		// Paragraph formats cover whole paragraphs: from the start of the first to the end of the last selected one.
		size_t start = lo == 0 ? 0 : label.rfind('\n', size_t(lo - 1));
		start = start == label.npos || lo == 0 ? 0 : start + 1;
		size_t end = label.find('\n', size_t(hi));
		if (end == label.npos) end = label.size();
		if (action == FormatAction::Bullets || action == FormatAction::Numbers) {
			const bool numbers = action == FormatAction::Numbers;
			auto prefix = [&](size_t p, bool number) -> size_t {
				if (number) return NumberLength(r, label, p);
				return std::string_view(label).substr(p).starts_with(k_Bullet) ? k_Bullet.size() : 0;
			};
			bool all = true;
			for (size_t p = start; p <= end;) {
				all &= prefix(p, numbers) > 0;
				const size_t next = label.find('\n', p);
				if (next == label.npos || next >= end) break;
				p = next + 1;
			}
			// Each paragraph loses its prefix, or gains one in place of the other kind (a bullet becomes a number).
			struct Change { size_t At, Removed, Added; };
			std::vector<Change> changes;
			std::string replaced;
			std::vector<CharStyle> styles;
			CharStyle number{};
			number.Bits = k_NumberBit;
			for (size_t p = start; p <= end;) {
				size_t next = label.find('\n', p);
				if (next == label.npos || next > end) next = end;
				size_t from = p;
				const size_t own = prefix(p, numbers), other = prefix(p, !numbers);
				if (all) {
					from += own;
					changes.push_back({ p, own, 0 });
				} else if (!own) {
					from += other;
					const std::string_view add = numbers ? std::string_view("1. ") : k_Bullet;
					replaced += add;
					styles.insert(styles.end(), add.size(), numbers ? number : CharStyle{});
					changes.push_back({ p, other, add.size() });
				}
				replaced.append(label, from, next - from);
				for (size_t k = from; k < next; ++k) styles.push_back(r.At(int(k)));
				if (next >= end) break;
				replaced += '\n';
				styles.push_back(r.At(int(next)));
				p = next + 1;
			}
			auto map = [&](int pos) {
				long shift = 0;
				for (const auto& c : changes) {
					if (pos < int(c.At)) break;
					if (pos < int(c.At + c.Removed)) return int(long(c.At) + shift + long(c.Added));
					shift += long(c.Added) - long(c.Removed);
				}
				return int(pos + shift);
			};
			std::vector<CharStyle> removedStyles(r.Styles.begin() + std::min(start, r.Styles.size()), r.Styles.begin() + std::min(end, r.Styles.size()));
			n.History->Record(int(start), d.Anchor, d.Caret, std::string_view(label).substr(start, end - start), replaced,
				std::move(removedStyles), styles);
			const int anchor = map(d.Anchor), caret = map(d.Caret);
			label.replace(start, end - start, replaced);
			r.Replace(int(start), int(end - start), replaced.size(), &styles, {});
			d.Anchor = anchor;
			d.SetCaret(caret, true);
			return changed();
		}
		if (action == FormatAction::Heading) {
			if (start == end) {
				// An empty paragraph: what is typed there becomes the heading.
				CharStyle typing = d.InsertStyle(n, lo);
				typing.Heading = value;
				typing.Size = 0;
				r.Typing = typing;
				r.TypingAt = lo;
				d.PaintDirty = true;
				return true;
			}
			std::vector<CharStyle> before(r.Styles.begin() + start, r.Styles.begin() + end), after = before;
			for (size_t k = 0; k < after.size(); ++k) {
				// Line breaks and list numbers keep body size.
				if (label[start + k] == '\n' || (after[k].Bits & k_NumberBit)) continue;
				after[k].Heading = value;
				after[k].Size = 0;
			}
			if (after == before) return true;
			const std::string same(label, start, end - start);
			n.History->Record(int(start), d.Anchor, d.Caret, same, same, std::move(before), after);
			r.Replace(int(start), int(end - start), end - start, &after, {});
			return changed();
		}
		auto apply = [&](CharStyle& style, bool on) {
			switch (action) {
				case FormatAction::Bold: style.Bits = on ? style.Bits | StyleBold : style.Bits & ~StyleBold; break;
				case FormatAction::Italic: style.Bits = on ? style.Bits | StyleItalic : style.Bits & ~StyleItalic; break;
				case FormatAction::Underline: style.Bits = on ? style.Bits | StyleUnderline : style.Bits & ~StyleUnderline; break;
				case FormatAction::Strike: style.Bits = on ? style.Bits | StyleStrike : style.Bits & ~StyleStrike; break;
				case FormatAction::Color: style.Color = value; break;
				case FormatAction::Highlight: style.Mark = value; break;
				case FormatAction::Size: style.Size = float(value); break;
				default: {
					// Clearing keeps what is not a style: list numbers and images.
					CharStyle plain{};
					plain.Bits = style.Bits & k_NumberBit;
					plain.Image = style.Image;
					style = plain;
					break;
				}
			}
		};
		const uint32_t bit = action == FormatAction::Bold ? StyleBold : action == FormatAction::Italic ? StyleItalic
			: action == FormatAction::Underline ? StyleUnderline : action == FormatAction::Strike ? StyleStrike : 0;
		if (lo == hi) {
			// No selection: the style applies to what is typed next here.
			CharStyle typing = d.InsertStyle(n, lo);
			apply(typing, bit ? !(typing.Bits & bit) : true);
			r.Typing = typing;
			r.TypingAt = lo;
			d.PaintDirty = true;
			return true;
		}
		bool every = bit != 0;
		for (int k = lo; k < hi && every; ++k) every = k < int(r.Styles.size()) && (r.Styles[k].Bits & bit);
		std::vector<CharStyle> before(r.Styles.begin() + std::min(lo, int(r.Styles.size())), r.Styles.begin() + std::min(hi, int(r.Styles.size())));
		std::vector<CharStyle> after = before;
		after.resize(size_t(hi - lo));
		// List numbers and images keep their own look.
		for (auto& style : after) if (!(style.Bits & k_NumberBit) && !style.Image) apply(style, !every);
		if (after == before) return true;
		const std::string same(label, size_t(lo), size_t(hi - lo));
		n.History->Record(lo, d.Anchor, d.Caret, same, same, std::move(before), after);
		r.Replace(lo, hi - lo, size_t(hi - lo), &after, {});
		d.PaintDirty = true;
		return changed();
	}
	bool Document::FormatLink(Key id, std::string_view url) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || url.size() > 4096) return false;
		for (unsigned char c : url) if (c < 32 || c == 127) return false;
		auto& n = d.Nodes[i];
		if (!d.RichEditable(n)) return false;
		d.Select(i);
		d.ClearPreedit();
		auto& r = *n.Rich;
		auto& label = n.Label;
		int lo = std::min(d.Anchor, d.Caret), hi = std::max(d.Anchor, d.Caret);
		if (!n.History) n.History = std::make_unique<TextHistory>();
		const size_t pushes = n.History->Pushes;
		if (lo == hi && !url.empty()) {
			// No selection: the target goes in as its own linked text.
			if (n.Spec.MaxLength && CountChars(label) + CountChars(url) > n.Spec.MaxLength) return false;
			CharStyle style = d.InsertStyle(n, lo);
			style.Link = r.InternLink(url);
			std::vector<CharStyle> inserted(url.size(), style);
			const std::string text(url);
			n.History->Record(lo, d.Anchor, d.Caret, {}, text, {}, inserted);
			label.insert(size_t(lo), text);
			r.Replace(lo, 0, text.size(), &inserted, style);
			r.TypingAt = -1;
			d.SetCaret(lo + int(text.size()), false);
		} else {
			if (lo == hi) {
				// No selection: the link around the caret is removed.
				const uint32_t link = r.At(lo).Link ? r.At(lo).Link : r.At(lo - 1).Link;
				if (!link) return true;
				if (!r.At(lo).Link) --lo;
				while (lo > 0 && r.At(lo - 1).Link == link) --lo;
				hi = lo;
				while (hi < int(label.size()) && r.At(hi).Link == link) ++hi;
			}
			const uint32_t link = url.empty() ? 0 : r.InternLink(url);
			std::vector<CharStyle> before(r.Styles.begin() + lo, r.Styles.begin() + hi), after = before;
			for (auto& style : after) if (!(style.Bits & k_NumberBit)) style.Link = link;
			if (after == before) return true;
			const std::string same(label, size_t(lo), size_t(hi - lo));
			n.History->Record(lo, d.Anchor, d.Caret, same, same, std::move(before), after);
			r.Replace(lo, hi - lo, size_t(hi - lo), &after, {});
		}
		r.MarkupDirty = true;
		d.Renumbered(n, pushes);
		d.FieldChanged(i);
		d.Emit(i, EventType::Edited);
		return true;
	}
	bool Document::InsertImage(Key id, uint64_t texture, float width, float height, std::string_view alt) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || !texture || !(width >= 1 && width <= 4096) || !(height >= 1 && height <= 4096)) return false;
		auto& n = d.Nodes[i];
		if (!d.RichEditable(n)) return false;
		d.Select(i);
		d.ClearPreedit();
		auto& r = *n.Rich;
		auto& label = n.Label;
		const int lo = std::min(d.Anchor, d.Caret), hi = std::max(d.Anchor, d.Caret);
		if (n.Spec.MaxLength && CountChars(label) - CountChars(std::string_view(label).substr(lo, hi - lo)) + 1 > n.Spec.MaxLength) return false;
		if (!n.History) n.History = std::make_unique<TextHistory>();
		const size_t pushes = n.History->Pushes;
		// An image keeps only what its markup can say: its link and heading.
		const CharStyle around = d.InsertStyle(n, lo);
		CharStyle style{};
		style.Link = around.Link;
		style.Heading = around.Heading;
		style.Image = r.InternImage({ texture, width, height, std::string(alt) });
		std::vector<CharStyle> removed(r.Styles.begin() + lo, r.Styles.begin() + hi), inserted(k_ImageChar.size(), style);
		const std::string image(k_ImageChar);
		n.History->Record(lo, d.Anchor, d.Caret, std::string_view(label).substr(lo, hi - lo), image, std::move(removed), inserted);
		label.replace(size_t(lo), size_t(hi - lo), image);
		r.Replace(lo, hi - lo, image.size(), &inserted, style);
		r.TypingAt = -1;
		d.SetCaret(lo + int(image.size()), false);
		r.MarkupDirty = true;
		d.Renumbered(n, pushes);
		d.FieldChanged(i);
		d.Emit(i, EventType::Edited);
		return true;
	}
	bool Document::GetLink(Key id, uint32_t index, std::string_view& url) const {
		const auto i = m_Data->Find(id);
		if (i == k_None || !m_Data->Nodes[i].Rich) return false;
		const auto& links = m_Data->Nodes[i].Rich->Links;
		if (index >= links.size()) return false;
		url = links[index];
		return true;
	}
	bool Document::GetFormat(Key id, TextFormat& format) const {
		const auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || !d.Nodes[i].Rich) return false;
		const auto& n = d.Nodes[i];
		const auto& r = *n.Rich;
		int anchor = r.SavedAnchor, caret = r.SavedCaret;
		if (d.Focus == i) { anchor = d.Anchor; caret = d.Caret; }
		const int size = int(n.Label.size());
		anchor = std::clamp(anchor < 0 ? size : anchor, 0, size);
		caret = std::clamp(caret < 0 ? size : caret, 0, size);
		const int lo = std::min(anchor, caret), hi = std::max(anchor, caret);
		format = {};
		auto take = [&](const CharStyle& style) {
			format.Styles = style.Bits & (StyleBold | StyleItalic | StyleUnderline | StyleStrike);
			format.Color = style.Color;
			format.Highlight = style.Mark;
			format.Size = style.Size;
			format.Link = style.Link;
		};
		if (lo == hi) {
			take(d.InsertStyle(n, lo));
			// A caret just before or inside a link shows that link.
			if (!format.Link) format.Link = r.At(lo).Link ? r.At(lo).Link : r.At(lo - 1).Link;
		} else {
			bool first = true;
			for (int k = lo; k < hi; ++k) {
				const CharStyle style = r.At(k);
				if (style.Bits & k_NumberBit) continue;
				if (first) { take(style); first = false; continue; }
				format.Styles &= style.Bits;
				if (format.Color != style.Color) format.Color = 0;
				if (format.Highlight != style.Mark) format.Highlight = 0;
				if (format.Size != style.Size) format.Size = 0;
				if (format.Link != style.Link) format.Link = 0;
			}
		}
		const std::string_view label = n.Label;
		size_t p = lo == 0 ? 0 : label.rfind('\n', size_t(lo - 1));
		p = p == label.npos || lo == 0 ? 0 : p + 1;
		bool bullets = true, numbers = true, firstParagraph = true;
		uint32_t heading = 0;
		for (;;) {
			bullets &= label.substr(p).starts_with(k_Bullet);
			const size_t number = NumberLength(r, label, p);
			numbers &= number > 0;
			// A paragraph's heading is its first character's; an empty one shows what would be typed there.
			const size_t at = p + number;
			const uint32_t level = at < label.size() && label[at] != '\n' ? r.At(int(at)).Heading
				: r.TypingAt == lo ? r.Typing.Heading : 0;
			heading = firstParagraph || heading == level ? level : 0;
			firstParagraph = false;
			const size_t next = label.find('\n', p);
			if (next == label.npos || int(next) >= hi) break;
			p = next + 1;
		}
		format.Bullets = bullets;
		format.Numbers = numbers;
		format.Heading = heading;
		return true;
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
	bool Document::SetDropdownIcons(Key id, std::span<const uint64_t> icons) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || !d.Nodes[i].IsDropdown()) return false;
		auto& current = d.Nodes[i].Choices->Icons;
		if (std::equal(current.begin(), current.end(), icons.begin(), icons.end())) return true;
		if (current.empty() != icons.empty()) d.MeasureDirty = d.LayoutDirty = true;
		current.assign(icons.begin(), icons.end());
		d.PaintDirty = true;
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
	bool Document::OpenMenu(Key owner, float x, float y, std::string_view items, int selected) {
		return OpenMenu(owner, x, y, items, selected, {});
	}

	bool Document::OpenMenu(Key owner, float x, float y, std::string_view items, int selected, std::span<const uint64_t> icons) {
		auto& d = *m_Data;
		const auto i = d.Find(owner);
		if (i == k_None || !std::isfinite(x) || !std::isfinite(y) || items.size() > INT32_MAX || d.Transfer.Source) return false;
		std::vector<Line> lines;
		for (size_t start = 0; start <= items.size();) {
			const size_t newline = items.find('\n', start);
			size_t end = newline == items.npos ? items.size() : newline;
			if (end > start && items[end - 1] == '\r') --end;
			if (end > start) lines.push_back({ int(start), int(end) });
			if (newline == items.npos) break;
			start = newline + 1;
		}
		if (lines.empty()) return false;
		d.Resolve();
		d.ClosePopup();
		d.HideTip();
		d.Press = d.Drag = d.Candidate = k_None;
		d.ThumbEnd(true);
		d.Fingers.clear();
		d.MenuText = items;
		d.MenuLines = std::move(lines);
		d.MenuIcons.assign(icons.begin(), icons.end());
		d.MenuX = x;
		d.MenuY = y;
		d.MenuSelected = selected >= 0 && selected < int(d.MenuLines.size()) ? selected : -1;
		d.MenuOpen = true;
		d.Popup = i;
		d.FirstChoice = 0;
		d.HighlightChoice(std::max(0, d.MenuSelected));
		d.Emit(i, EventType::Opened, float(d.MenuSelected));
		return true;
	}
	bool Document::CloseMenu() {
		auto& d = *m_Data;
		if (!d.MenuOpen) return false;
		d.ClosePopup();
		return true;
	}
	size_t Document::GetSplitShares(Key id, std::span<float> shares) const {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		if (i == k_None || d.Nodes[i].Spec.Type != Kind::Split) return 0;
		std::vector<uint32_t> kids;
		d.SplitChildren(d.Nodes[i], kids);
		const auto own = d.Nodes[i].Shares();
		float sum = 0;
		for (size_t k = 0; k < kids.size(); ++k) sum += own.size() == kids.size() ? own[k] : std::max(d.Nodes[kids[k]].Spec.Weight, 1e-3f);
		for (size_t k = 0; k < kids.size() && k < shares.size(); ++k)
			shares[k] = (own.size() == kids.size() ? own[k] : std::max(d.Nodes[kids[k]].Spec.Weight, 1e-3f)) / sum;
		return kids.size();
	}
	DragState Document::GetDrag() const { return m_Data->Transfer; }
	bool Document::CancelDrag() {
		if (!m_Data->Transfer.Source) return false;
		m_Data->EndDrag(false);
		return true;
	}

	bool Document::ClaimPointer(Key id) {
		auto& d = *m_Data;
		bool claimed = false;
		std::vector<int64_t> fingers;
		for (auto& pointer : d.Pointers) {
			if (pointer.Id != id) continue;
			pointer.Claimed = true;
			claimed = true;
			fingers.push_back(pointer.Finger);
			if (pointer.Finger < 0) {
				d.Press = d.Drag = d.Candidate = k_None;
				d.Dragging = false;
			} else std::erase_if(d.Fingers, [&](const auto& f) { return f.Id == pointer.Finger; });
		}
		if (!claimed) return false;
		// The other widgets following these fingers let go of them.
		std::erase_if(d.Pointers, [&](const auto& p) {
			if (p.Id == id || std::find(fingers.begin(), fingers.end(), p.Finger) == fingers.end()) return false;
			if (const auto i = d.Find(p.Id); i != k_None) d.Emit(i, EventType::PointerUp, 0, p.Finger < 0 ? 0 : Key(p.Finger), p.X, p.Y);
			return true;
		});
		d.Flings.clear();
		d.HideTip();
		d.PaintDirty = true;
		return true;
	}

	bool Document::Touch(int64_t finger, Contact phase, float x, float y) {
		if (!std::isfinite(x) || !std::isfinite(y) || phase > Contact::Cancel) return false;
		auto& d = *m_Data;
		if (phase == Contact::Begin) {
			d.ShowFocus(false);
			d.HideTip();
			if (!d.TouchBars) { d.TouchBars = true; d.BarHover = 0; d.PaintDirty = true; }
		}
		d.Resolve();
		if (d.TouchDrag && finger == d.TransferFinger) {
			d.MoveDrag(x, y);
			if (phase == Contact::End || phase == Contact::Cancel) d.EndDrag(phase == Contact::End);
			return true;
		}
		if (d.SplitDrag.Split && d.SplitDrag.Finger == finger) {
			if (phase == Contact::Move || phase == Contact::End) d.MoveDivider(x, y);
			if (phase == Contact::End || phase == Contact::Cancel) { d.SplitDrag = {}; d.PaintDirty = true; }
			return true;
		}
		if (phase == Contact::Begin && !d.SplitDrag.Split && d.Popup == k_None) {
			uint32_t split = k_None;
			int handle = -1;
			if (d.DividerAt(x, y, split, handle)) { d.BeginDivider(split, handle, x, y, finger); return true; }
		}
		if (d.Popup != k_None) {
			d.RoutePopup({ .X = x, .Y = y, .Down = phase == Contact::Begin, .Up = phase == Contact::End,
				.Cancel = phase == Contact::Cancel });
			return true;
		}
		d.TrackPointer(finger, phase, x, y);
		if (phase == Contact::Begin) d.Flings.clear();
		auto it = std::find_if(d.Fingers.begin(), d.Fingers.end(), [&](auto& f) { return f.Id == finger; });
		if (phase == Contact::Begin && it == d.Fingers.end()) {
			if (d.ModalRoot != k_None && !d.Hits(d.ModalRoot, x, y)) {
				d.Emit(d.ModalRoot, EventType::Cancel);
				return true;
			}
			uint32_t hit = k_None;
			for (auto j = d.Interactive.rbegin(); j != d.Interactive.rend(); ++j)
				if (d.InsideModal(*j) && d.Hits(*j, x, y)) { hit = *j; break; }
			if (hit == k_None) return d.ModalRoot != k_None;
			const auto& n = d.Nodes[hit];
			auto scroll = hit;
			while (scroll != k_None && d.Nodes[scroll].Spec.Type != Kind::Scroll) scroll = d.Nodes[scroll].Parent;
			if (Segments(n.Spec.Type)) {
				d.PressSegment = d.SegmentAt(hit, x, y);
				d.PressOnChoice = d.PressSegment == int(std::lround(n.Target));
			}
			if (d.ThumbNode == k_None) d.ThumbBegin(hit, finger, x, y);
			d.Fading = true;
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
				d.BeginDrag(index, it->X, it->Y, false);
				d.Fingers.erase(it);
				d.TouchDrag = true;
				d.TransferFinger = finger;
				d.MoveDrag(x, y);
				if (phase == Contact::End) d.EndDrag(true);
				return true;
			}
			const auto scroll = d.Find(it->Scroll);
			float distance = scroll == k_None ? 0 : it->Start - d.Nodes[scroll].Axis(x, y);
			if (scroll != k_None && d.Nodes[scroll].Across() && d.Nodes[scroll].Rtl) distance = -distance;
			const bool thumb = d.ThumbNode == index && d.ThumbFinger == finger;
			if (thumb && !it->Moved) d.ThumbMove(x, y);
			if (n.Spec.Type == Kind::Slider && n.Bounds.Width > 0) d.SlideTo(index, x, y);
			else if (thumb && d.ThumbMoved) {
				if (phase == Contact::End) d.ThumbEnd();
			}
			else if (scroll != k_None && (it->Moved || std::abs(distance) > 5)) {
				if (thumb) d.ThumbEnd(true);
				if (!it->Moved) { it->LastOffset = d.Nodes[scroll].Offset; it->LastTime = d.Clock; }
				it->Moved = true;
				d.ScrollTo(scroll, it->Offset + distance, true);
				const double dt = d.Clock - it->LastTime;
				if (dt > 1e-4) {
					it->Velocity = it->Velocity * .5f + float((d.Nodes[scroll].Offset - it->LastOffset) / dt) * .5f;
					it->LastOffset = d.Nodes[scroll].Offset;
					it->LastTime = d.Clock;
				}
				if (phase == Contact::End && d.Clock - it->LastTime < .1) d.StartFling(scroll, it->Velocity);
			} else if (phase == Contact::End && d.Hits(index, x, y)) {
				if (n.Spec.Type == Kind::TextField) {
					d.ClearPreedit();
					d.Select(index);
					d.PlaceCaret(x, y, false);
					if (n.Rich && (n.Spec.Options & ReadOnly)) d.OpenLink(index, x, y);
				} else if (n.IsDropdown()) {
					d.Fingers.erase(it);
					d.PaintDirty = true;
					d.OpenPopup(index);
					return true;
				} else d.Activate(index, x, y);
			}
		}
		if (phase == Contact::Cancel && d.ThumbFinger == finger) d.ThumbEnd(true);
		if (phase == Contact::End && d.ThumbFinger == finger) d.ThumbEnd();
		if (phase == Contact::End || phase == Contact::Cancel) { d.Fingers.erase(it); d.PaintDirty = true; }
		return true;
	}

	bool Document::Animate(Key id, const Animation& animation) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		const auto& p = animation.To;
		if (i == k_None || !(std::abs(p.X) <= 1e7f && std::abs(p.Y) <= 1e7f && p.Scale >= 0 && p.Scale <= 100 &&
			p.Opacity >= 0 && p.Opacity <= 1 && std::abs(p.Rotation) <= 1e6f && animation.Delay >= 0 && animation.Delay <= 3600 &&
			animation.Duration >= 0 && animation.Duration <= 3600 && animation.Easing <= Curve::BackOut
			&& animation.Channels <= AllChannels)) return false;
		const uint32_t mask = animation.Channels ? animation.Channels : AllChannels;
		// A new track takes over only the channels it animates; other tracks keep running.
		std::erase_if(d.Motions, [&](Data::Motion& m) {
			if (m.Id != id) return false;
			m.Mask &= ~mask;
			return m.Mask == 0;
		});
		if (!animation.Duration && !animation.Delay) {
			d.Apply(d.Nodes[i], Data::Blend(d.Nodes[i].Transform, p, mask));
			d.Emit(i, EventType::AnimationEnd);
		} else d.Motions.push_back({ id, d.Nodes[i].Transform, animation, 0, mask });
		return true;
	}
	bool Document::StopAnimation(Key id, bool finish) {
		auto& d = *m_Data;
		const auto i = d.Find(id);
		bool any = false;
		std::erase_if(d.Motions, [&](const Data::Motion& m) {
			if (m.Id != id) return false;
			any = true;
			if (finish && i != k_None) {
				d.Apply(d.Nodes[i], Data::Blend(d.Nodes[i].Transform, m.Track.To, m.Mask));
				d.Emit(i, EventType::AnimationEnd);
			}
			return true;
		});
		return any;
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
		if (measure != d.MeasureText || rich != d.MeasureRich || step != d.Step || revision != d.FontRevision) {
			d.MeasureDirty = d.LayoutDirty = true;
			++d.MeasureEpoch;
		}
		d.Step = step;
		d.MeasureText = measure;
		d.MeasureRich = rich;
		d.FontRevision = revision;
	}
	float Document::MeasureText(std::string_view text, float size, uint64_t font) const {
		const auto& d = *m_Data;
		return font && d.MeasureFont ? d.MeasureFont(font, text, size, false) : d.DocumentWidth(text, size);
	}
	void Document::SetFontMeasure(FontMeasure measure, uint64_t revision) {
		auto& d = *m_Data;
		if (measure != d.MeasureFont || revision != d.FontMeasureRevision) {
			d.MeasureDirty = d.LayoutDirty = true;
			++d.MeasureEpoch;
		}
		d.MeasureFont = measure;
		d.FontMeasureRevision = revision;
	}
	InputType Document::FocusedInputType() const {
		const auto& d = *m_Data;
		return d.Editing() ? d.Nodes[d.Focus].Spec.Input : InputType::Text;
	}
	bool Document::IsPassword() const {
		const auto& d = *m_Data;
		return d.Editing() && (d.Nodes[d.Focus].Spec.Options & Password);
	}
	bool Document::IsRightToLeft() const {
		const auto& d = *m_Data;
		return d.Editing() && d.Nodes[d.Focus].Rtl;
	}
	void Document::Layout(float width, float height, Insets safe) {
		auto& d = *m_Data;
		Rect surface{ 0, 0, width, height };
		if (surface != d.Surface || safe != d.Safe) {
			if (safe == d.Safe && d.PatchStack(surface, false)) return;
			if ((surface.Width != d.Surface.Width && d.HasReflow) || safe != d.Safe) d.MeasureDirty = true;
			d.Surface = surface;
			d.Safe = safe;
			d.LayoutDirty = true;
		}
		d.Resolve();
	}
	Capture Document::Update(const Input& input, float seconds) {
		auto& d = *m_Data;
		d.PointerX = input.Enabled ? input.X : -1;
		d.PointerY = input.Enabled ? input.Y : -1;
		d.Advance(std::max(0.f, seconds));
		if (input.Enabled && (input.Next || input.Previous || input.Left || input.Right || input.Activate)) d.ShowFocus(true);
		else if (input.Enabled && input.Down) d.ShowFocus(false);
		return d.Route(input);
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
			if (n.Alpha > 0 && d.Hits(*it, x, y)) return n.Spec.Id;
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
			const bool measure = w.Width != n.Spec.Width || w.Height != n.Spec.Height;
			n.Spec = w;
			if (!m_Data->ArrangeLeaf(i, measure)) {
				m_Data->MeasureDirty |= measure;
				m_Data->LayoutDirty = true;
			}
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
	std::span<const DuplicateKey> Document::Duplicates() const { return m_Data->Duplicates; }
	bool Document::GetWidget(Key id, Widget& spec, std::string_view* label, std::string_view* name) const {
		const auto i = m_Data->Find(id);
		if (i == k_None) return false;
		const auto& n = m_Data->Nodes[i];
		spec = n.Spec;
		spec.Value = n.Spec.Type == Kind::Scroll ? n.Offset : n.Target;
		if (label) *label = n.Label;
		if (name) *name = n.Name;
		return true;
	}
	size_t Document::GetChildren(Key id, std::span<Key> keys) const {
		const auto& d = *m_Data;
		size_t count = 0;
		const auto add = [&](uint32_t i) { if (count < keys.size()) keys[count] = d.Nodes[i].Spec.Id; ++count; };
		if (!id) {
			for (uint32_t i = 0; i < d.Nodes.size(); ++i)
				if (d.Nodes[i].Parent == k_None) add(i);
			return count;
		}
		const auto parent = d.Find(id);
		if (parent == k_None) return 0;
		for (auto i = d.Nodes[parent].First; i != k_None; i = d.Nodes[i].Next) add(i);
		return count;
	}
	size_t Document::HitTestAll(float x, float y, std::span<Key> keys) const {
		auto& d = *m_Data;
		d.Resolve();
		size_t count = 0;
		for (auto it = d.Visible.rbegin(); it != d.Visible.rend(); ++it) {
			const auto& n = d.Nodes[*it];
			if (n.Alpha <= 0 || !d.Hits(*it, x, y)) continue;
			if (count < keys.size()) keys[count] = n.Spec.Id;
			++count;
		}
		return count;
	}

	// Files go to the innermost AcceptFiles widget around the frontmost widget at the point. A popup menu, a widget in
	// front without one around it, or one outside the open modal turns them away.
	bool Document::DragFiles(Contact phase, float x, float y, std::string_view paths) {
		return DragFiles(phase, x, y, paths, 0);
	}

	bool Document::DragFiles(Contact phase, float x, float y, std::string_view paths, Key serial) {
		auto& d = *m_Data;
		d.Resolve();
		uint32_t target = k_None;
		if (phase != Contact::Cancel && std::isfinite(x) && std::isfinite(y) && x >= 0 && y >= 0) {
			if (d.Popup == k_None || !d.PopupArea().Box.Contains(x, y)) {
				for (auto it = d.Visible.rbegin(); it != d.Visible.rend(); ++it) {
					if (d.Nodes[*it].Alpha <= 0 || (d.Nodes[*it].Spec.Options & Headless) || !d.Hits(*it, x, y)) continue;
					for (auto j = *it; j != k_None; j = d.Nodes[j].Parent) {
						const auto& n = d.Nodes[j];
						if (!(n.Spec.Options & AcceptFiles)) continue;
						if (!(n.Spec.Options & ReadOnly) && !n.Disabled && d.InsideModal(j)) target = j;
						break;
					}
					break;
				}
			}
		}
		const Key id = target == k_None ? 0 : d.Nodes[target].Spec.Id;
		if (d.FileTarget != id) {
			if (const auto old = d.Find(d.FileTarget); old != k_None) d.Emit(old, EventType::FileDragLeave, 0, 0, x, y);
			d.FileTarget = id;
			if (target != k_None && phase != Contact::End) d.Emit(target, EventType::FileDragEnter, 0, 0, x, y);
		}
		if (phase == Contact::End) {
			d.FileTarget = 0;
			if (target != k_None) {
				d.DroppedPaths.assign(paths);
				float count = 0;
				for (size_t start = 0; start < paths.size();) {
					size_t end = paths.find('\n', start);
					if (end == std::string_view::npos) end = paths.size();
					if (end > start) ++count;
					start = end + 1;
				}
				d.Emit(target, EventType::FilesDropped, count, serial, x, y);
			}
		}
		return target != k_None;
	}
	Key Document::FileDragTarget() const { return m_Data->FileTarget; }
	std::string_view Document::DroppedFiles() const { return m_Data->DroppedPaths; }
}

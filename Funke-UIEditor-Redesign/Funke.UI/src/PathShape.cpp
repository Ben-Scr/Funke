#include "PathShape.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cctype>
#include <cstring>
#include <thread>

namespace Funke::UI::PathShape {
	namespace {
		constexpr float k_Pi = 3.14159265358979f;

		struct Reader {
			std::string_view Text;
			size_t At = 0;
			void Skip() {
				while (At < Text.size() && (Text[At] == ' ' || Text[At] == ',' || Text[At] == '\t' || Text[At] == '\n' || Text[At] == '\r')) ++At;
			}
			bool HasNumber() {
				Skip();
				if (At >= Text.size()) return false;
				const char c = Text[At];
				return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.';
			}
			// SVG numbers: sign, digits, fraction and exponent. Parsed by hand because some standard libraries (Android's)
			// have no floating-point from_chars, and strtod follows the locale's decimal mark.
			bool Number(float& value) {
				if (!HasNumber()) return false;
				size_t i = At;
				const size_t n = Text.size();
				const bool negative = Text[i] == '-';
				if (Text[i] == '-' || Text[i] == '+') ++i;
				double mantissa = 0;
				int digits = 0, scale = 0;
				while (i < n && Text[i] >= '0' && Text[i] <= '9') { mantissa = mantissa * 10 + (Text[i++] - '0'); ++digits; }
				if (i < n && Text[i] == '.') {
					++i;
					while (i < n && Text[i] >= '0' && Text[i] <= '9') { mantissa = mantissa * 10 + (Text[i++] - '0'); ++digits; --scale; }
				}
				if (!digits) return false;
				if (i < n && (Text[i] == 'e' || Text[i] == 'E')) {
					size_t j = i + 1;
					const bool down = j < n && Text[j] == '-';
					if (j < n && (Text[j] == '-' || Text[j] == '+')) ++j;
					if (j < n && Text[j] >= '0' && Text[j] <= '9') {
						int exponent = 0;
						while (j < n && Text[j] >= '0' && Text[j] <= '9') exponent = std::min(exponent * 10 + (Text[j++] - '0'), 400);
						scale += down ? -exponent : exponent;
						i = j;
					}
				}
				const double result = mantissa * std::pow(10.0, scale);
				value = float(negative ? -result : result);
				if (!std::isfinite(value)) return false;
				At = i;
				return true;
			}
			// Arc flags may be written without separators ("a1 1 0 11 5 5").
			bool Flag(bool& value) {
				Skip();
				if (At >= Text.size() || (Text[At] != '0' && Text[At] != '1')) return false;
				value = Text[At++] == '1';
				return true;
			}
		};

		struct Builder {
			Outline& Out;
			float Tolerance;
			Point Current, Start;
			bool Open = false;
			void Bound(Point p) {
				if (!Out.HasBounds) { Out.MinX = Out.MaxX = p.X; Out.MinY = Out.MaxY = p.Y; Out.HasBounds = true; return; }
				Out.MinX = std::min(Out.MinX, p.X); Out.MaxX = std::max(Out.MaxX, p.X);
				Out.MinY = std::min(Out.MinY, p.Y); Out.MaxY = std::max(Out.MaxY, p.Y);
			}
			void Move(Point p) {
				Out.Contours.push_back({ uint32_t(Out.Points.size()), 1, false });
				Out.Points.push_back(p);
				Current = Start = p;
				Open = true;
				Bound(p);
			}
			void Line(Point p) {
				if (!Open) Move(Current);
				Out.Points.push_back(p);
				++Out.Contours.back().Count;
				Current = p;
				Bound(p);
			}
			void Close() {
				if (Open) Out.Contours.back().Closed = true;
				Current = Start;
				Open = false;
			}
			static int Steps(float deviation, float tolerance) {
				return std::clamp(int(std::ceil(std::sqrt(std::max(deviation, 0.f) / tolerance))), 1, 1024);
			}
			void Quad(Point c, Point p) {
				const Point a = Current;
				const float dx = a.X - 2 * c.X + p.X, dy = a.Y - 2 * c.Y + p.Y;
				const int n = Steps(std::hypot(dx, dy) * .25f, Tolerance);
				for (int i = 1; i <= n; ++i) {
					const float t = float(i) / n, u = 1 - t;
					Line({ u * u * a.X + 2 * u * t * c.X + t * t * p.X, u * u * a.Y + 2 * u * t * c.Y + t * t * p.Y });
				}
			}
			void Cubic(Point c1, Point c2, Point p) {
				const Point a = Current;
				const float d1 = std::hypot(a.X - 2 * c1.X + c2.X, a.Y - 2 * c1.Y + c2.Y);
				const float d2 = std::hypot(c1.X - 2 * c2.X + p.X, c1.Y - 2 * c2.Y + p.Y);
				const int n = Steps(std::max(d1, d2) * .75f, Tolerance);
				for (int i = 1; i <= n; ++i) {
					const float t = float(i) / n, u = 1 - t;
					const float a0 = u * u * u, a1 = 3 * u * u * t, a2 = 3 * u * t * t, a3 = t * t * t;
					Line({ a0 * a.X + a1 * c1.X + a2 * c2.X + a3 * p.X, a0 * a.Y + a1 * c1.Y + a2 * c2.Y + a3 * p.Y });
				}
			}
			// SVG endpoint arc, converted to center form (SVG 1.1 appendix F.6.5).
			void Arc(float rx, float ry, float degrees, bool large, bool sweep, Point p) {
				const Point a = Current;
				rx = std::abs(rx); ry = std::abs(ry);
				if ((a.X == p.X && a.Y == p.Y)) return;
				if (rx == 0 || ry == 0) { Line(p); return; }
				const float phi = degrees * k_Pi / 180.f, cp = std::cos(phi), sp = std::sin(phi);
				const float hx = (a.X - p.X) * .5f, hy = (a.Y - p.Y) * .5f;
				const float x1 = cp * hx + sp * hy, y1 = -sp * hx + cp * hy;
				const float lambda = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
				if (lambda > 1) { const float s = std::sqrt(lambda); rx *= s; ry *= s; }
				const float num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
				const float den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
				float k = den > 0 ? std::sqrt(std::max(0.f, num / den)) : 0.f;
				if (large == sweep) k = -k;
				const float cx1 = k * rx * y1 / ry, cy1 = -k * ry * x1 / rx;
				const float cx = cp * cx1 - sp * cy1 + (a.X + p.X) * .5f, cy = sp * cx1 + cp * cy1 + (a.Y + p.Y) * .5f;
				auto angle = [](float ux, float uy, float vx, float vy) {
					return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
				};
				const float theta = angle(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry);
				float delta = angle((x1 - cx1) / rx, (y1 - cy1) / ry, (-x1 - cx1) / rx, (-y1 - cy1) / ry);
				if (!sweep && delta > 0) delta -= 2 * k_Pi;
				else if (sweep && delta < 0) delta += 2 * k_Pi;
				const float r = std::max(rx, ry);
				const float step = r > Tolerance ? 2 * std::acos(std::clamp(1 - Tolerance / r, -1.f, 1.f)) : k_Pi / 2;
				const int n = std::clamp(int(std::ceil(std::abs(delta) / std::max(step, 1e-3f))), 1, 1024);
				for (int i = 1; i <= n; ++i) {
					const float t = theta + delta * i / n, ex = rx * std::cos(t), ey = ry * std::sin(t);
					Line(i == n ? p : Point{ cp * ex - sp * ey + cx, sp * ex + cp * ey + cy });
				}
			}
		};
	}

	bool Parse(std::string_view data, Outline& out, float tolerance) {
		out = {};
		Builder b{ out, std::max(tolerance, 1e-4f) };
		Reader r{ data };
		char command = 0;
		Point control{};
		char previous = 0;
		while (true) {
			r.Skip();
			if (r.At >= data.size()) return true;
			const char c = data[r.At];
			if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) { command = c; ++r.At; }
			else if (!command || !r.HasNumber()) return false;
			const bool rel = command >= 'a';
			const Point at = b.Current;
			auto pt = [&](Point& p) {
				if (!r.Number(p.X) || !r.Number(p.Y)) return false;
				if (rel) { p.X += at.X; p.Y += at.Y; }
				return true;
			};
			const char upper = char(rel ? command - 32 : command);
			Point p, c1, c2;
			switch (upper) {
			case 'M':
				if (!pt(p)) return false;
				b.Move(p);
				// Further pairs after a move are lines.
				command = rel ? 'l' : 'L';
				break;
			case 'L': if (!pt(p)) return false; b.Line(p); break;
			case 'H': {
				float x;
				if (!r.Number(x)) return false;
				b.Line({ rel ? at.X + x : x, at.Y });
				break;
			}
			case 'V': {
				float y;
				if (!r.Number(y)) return false;
				b.Line({ at.X, rel ? at.Y + y : y });
				break;
			}
			case 'C':
				if (!pt(c1) || !pt(c2) || !pt(p)) return false;
				b.Cubic(c1, c2, p);
				control = c2;
				break;
			case 'S':
				c1 = previous == 'C' || previous == 'S' ? Point{ 2 * at.X - control.X, 2 * at.Y - control.Y } : at;
				if (!pt(c2) || !pt(p)) return false;
				b.Cubic(c1, c2, p);
				control = c2;
				break;
			case 'Q':
				if (!pt(c1) || !pt(p)) return false;
				b.Quad(c1, p);
				control = c1;
				break;
			case 'T':
				c1 = previous == 'Q' || previous == 'T' ? Point{ 2 * at.X - control.X, 2 * at.Y - control.Y } : at;
				if (!pt(p)) return false;
				b.Quad(c1, p);
				control = c1;
				break;
			case 'A': {
				float rx, ry, rot;
				bool large, sweep;
				if (!r.Number(rx) || !r.Number(ry) || !r.Number(rot) || !r.Flag(large) || !r.Flag(sweep) || !pt(p)) return false;
				b.Arc(rx, ry, rot, large, sweep, p);
				break;
			}
			case 'Z':
				b.Close();
				command = 0;
				break;
			default: return false;
			}
			previous = upper;
			if (out.Points.size() > 1u << 20) return false;
		}
	}

	namespace {
		struct Edge { float X0, Y0, X1, Y1; int Dir; };
		struct Crossing { float X; int Dir; };

		void FillCoverage(const std::vector<Point>& pts, const Outline& outline, bool evenOdd, int width, int height, int rowBegin, int rowEnd, std::vector<float>& cover) {
			std::vector<Edge> edges;
			for (const auto& c : outline.Contours) {
				if (c.Count < 2) continue;
				for (uint32_t i = 0; i < c.Count; ++i) {
					const Point a = pts[c.First + i], b = pts[c.First + (i + 1) % c.Count];
					if (a.Y == b.Y) continue;
					edges.push_back(a.Y < b.Y ? Edge{ a.X, a.Y, b.X, b.Y, 1 } : Edge{ b.X, b.Y, a.X, a.Y, -1 });
				}
			}
			if (edges.empty()) return;
			std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.Y0 < b.Y0; });
			const int samples = size_t(width) * height <= 1u << 20 ? 8 : 4;
			const float share = 1.f / samples;
			std::vector<const Edge*> active;
			std::vector<Crossing> hits;
			// Whole pixels inside a span go into a running sum per row instead of being touched once per sample.
			std::vector<float> steps(size_t(width) + 1, 0.f);
			size_t next = 0;
			for (int row = rowBegin; row < rowEnd; ++row) {
				const float top = float(row), bottom = top + 1;
				while (next < edges.size() && edges[next].Y0 < bottom) active.push_back(&edges[next++]);
				std::erase_if(active, [&](const Edge* e) { return e->Y1 <= top; });
				if (active.empty()) continue;
				float* line = cover.data() + size_t(row) * width;
				int first = width, last = -1;
				for (int k = 0; k < samples; ++k) {
					const float y = top + (k + .5f) * share;
					hits.clear();
					for (const Edge* e : active)
						if (y >= e->Y0 && y < e->Y1) hits.push_back({ e->X0 + (y - e->Y0) * (e->X1 - e->X0) / (e->Y1 - e->Y0), e->Dir });
					if (hits.size() < 2) continue;
					std::sort(hits.begin(), hits.end(), [](const Crossing& a, const Crossing& b) { return a.X < b.X; });
					int winding = 0;
					for (size_t h = 0; h + 1 < hits.size(); ++h) {
						winding += hits[h].Dir;
						const bool inside = evenOdd ? (winding & 1) != 0 : winding != 0;
						if (!inside) continue;
						const float x0 = std::clamp(hits[h].X, 0.f, float(width)), x1 = std::clamp(hits[h + 1].X, 0.f, float(width));
						if (x1 <= x0) continue;
						const int p0 = int(x0), p1 = int(x1);
						if (p0 == p1) { line[std::min(p0, width - 1)] += (x1 - x0) * share; continue; }
						line[p0] += (p0 + 1 - x0) * share;
						if (p1 > p0 + 1) {
							steps[p0 + 1] += share;
							steps[p1] -= share;
							first = std::min(first, p0 + 1);
							last = std::max(last, p1);
						}
						if (p1 < width) line[p1] += (x1 - p1) * share;
					}
				}
				float run = 0;
				for (int p = first; p <= last && p < width; ++p) {
					run += steps[p];
					steps[p] = 0;
					line[p] += run;
				}
				if (last >= width) steps[width] = 0;
			}
		}

		void Capsule(Point a, Point b, float half, int width, int rowBegin, int rowEnd, std::vector<float>& cover) {
			const float reach = half + 1;
			const float dx = b.X - a.X, dy = b.Y - a.Y, length2 = dx * dx + dy * dy;
			const int y0 = std::max(rowBegin, int(std::floor(std::min(a.Y, b.Y) - reach)));
			const int y1 = std::min(rowEnd - 1, int(std::ceil(std::max(a.Y, b.Y) + reach)));
			for (int y = y0; y <= y1; ++y) {
				const float cy = y + .5f;
				float lo = std::min(a.X, b.X), hi = std::max(a.X, b.X);
				if (std::abs(dy) > 1e-6f) {
					float t0 = (cy - reach - a.Y) / dy, t1 = (cy + reach - a.Y) / dy;
					if (t0 > t1) std::swap(t0, t1);
					t0 = std::clamp(t0, 0.f, 1.f);
					t1 = std::clamp(t1, 0.f, 1.f);
					lo = std::min(a.X + dx * t0, a.X + dx * t1);
					hi = std::max(a.X + dx * t0, a.X + dx * t1);
				}
				const int x0 = std::max(0, int(std::floor(lo - reach))), x1 = std::min(width - 1, int(std::ceil(hi + reach)));
				float* line = cover.data() + size_t(y) * width;
				const float edge2 = (half + .5f) * (half + .5f);
				for (int x = x0; x <= x1; ++x) {
					const float px = x + .5f - a.X, py = cy - a.Y;
					const float t = length2 > 0 ? std::clamp((px * dx + py * dy) / length2, 0.f, 1.f) : 0.f;
					const float ex = px - dx * t, ey = py - dy * t, d2 = ex * ex + ey * ey;
					if (d2 >= edge2) continue;
					const float d = std::sqrt(d2);
					// Hairlines thinner than a pixel fade instead of disappearing.
					const float c = std::clamp(half + .5f - d, 0.f, 1.f) * std::min(1.f, half * 2);
					if (c > line[x]) line[x] = c;
				}
			}
		}

		void StrokeCoverage(const std::vector<Point>& pts, const Outline& outline, const Style& style, int width, int rowBegin, int rowEnd, std::vector<float>& cover) {
			const float half = style.StrokeWidth * .5f;
			const float period = style.Dash > 0 ? style.Dash * 2 : 0.f;
			for (const auto& c : outline.Contours) {
				if (c.Count < 2) {
					// A closed lone point ("M x y Z") strokes as a dot; a bare move, such as one framing an icon, draws nothing.
					if (c.Count == 1 && c.Closed && !period) Capsule(pts[c.First], pts[c.First], half, width, rowBegin, rowEnd, cover);
					continue;
				}
				// Double: in float, the distance walked around a long outline stops growing by the 1e-4 steps at a dash
				// boundary, and the loop then strokes millions of slivers.
				double walked = period ? std::fmod(std::fmod(double(style.DashOffset), period) + period, period) : 0.0;
				const uint32_t segments = c.Closed ? c.Count : c.Count - 1;
				for (uint32_t i = 0; i < segments; ++i) {
					const Point a = pts[c.First + i], b = pts[c.First + (i + 1) % c.Count];
					const float length = std::hypot(b.X - a.X, b.Y - a.Y);
					if (!period) { Capsule(a, b, half, width, rowBegin, rowEnd, cover); continue; }
					double along = 0;
					while (along < length) {
						const double phase = std::fmod(walked, double(period));
						const bool on = phase < style.Dash;
						const double span = std::min((on ? double(style.Dash) : double(period)) - phase, double(length) - along);
						if (on && span > 1e-4) {
							const float t0 = float(along / std::max(length, 1e-6f)), t1 = float((along + span) / std::max(length, 1e-6f));
							Capsule({ a.X + (b.X - a.X) * t0, a.Y + (b.Y - a.Y) * t0 }, { a.X + (b.X - a.X) * t1, a.Y + (b.Y - a.Y) * t1 },
								half, width, rowBegin, rowEnd, cover);
						}
						along += std::max(span, 1e-4);
						walked += std::max(span, 1e-4);
					}
				}
			}
		}

		struct Rgba { float R, G, B, A; };
		Rgba Unpack(uint32_t c) {
			return { float(c >> 24), float((c >> 16) & 255), float((c >> 8) & 255), float(c & 255) / 255.f };
		}
	}

	void Rasterize(const Outline& outline, const Style& style, float scaleX, float scaleY, float offsetX, float offsetY,
		int width, int height, std::vector<uint8_t>& rgba) {
		rgba.assign(size_t(std::max(width, 0)) * std::max(height, 0) * 4, 0);
		if (width <= 0 || height <= 0) return;
		std::vector<Point> pts(outline.Points.size());
		float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
		for (size_t i = 0; i < pts.size(); ++i) {
			pts[i] = { outline.Points[i].X * scaleX + offsetX, outline.Points[i].Y * scaleY + offsetY };
			minX = std::min(minX, pts[i].X); maxX = std::max(maxX, pts[i].X);
			minY = std::min(minY, pts[i].Y); maxY = std::max(maxY, pts[i].Y);
		}
		const size_t area = size_t(width) * height;
		const bool filled = (style.Fill & 255) || (style.FillEnd & 255) || !style.Stops.empty();
		const bool stroked = (style.Stroke & 255) && style.StrokeWidth > 0;
		std::vector<float> fill(filled ? area : 0, 0.f), stroke(stroked ? area : 0, 0.f);
		const Rgba from = Unpack(style.Fill), to = Unpack(style.FillEnd ? style.FillEnd : style.Fill), line = Unpack(style.Stroke);
		// Stops between Fill at 0 and FillEnd (or Fill) at 1, in order.
		std::vector<std::pair<float, Rgba>> ramp{ { 0.f, from } };
		for (const auto& [at, color] : style.Stops) ramp.push_back({ std::clamp(at, 0.f, 1.f), Unpack(color) });
		ramp.push_back({ 1.f, to });
		std::stable_sort(ramp.begin(), ramp.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		const bool graded = (style.FillEnd && style.FillEnd != style.Fill) || !style.Stops.empty();
		const bool strokeGraded = style.StrokeEnd && style.StrokeEnd != style.Stroke;
		const Rgba lineEnd = Unpack(style.StrokeEnd);
		auto shade = [&](float t) {
			size_t k = 1;
			while (k + 1 < ramp.size() && ramp[k].first < t) ++k;
			const auto& [t0, c0] = ramp[k - 1];
			const auto& [t1, c1] = ramp[k];
			const float u = t1 > t0 ? std::clamp((t - t0) / (t1 - t0), 0.f, 1.f) : 1.f;
			return Rgba{ c0.R + (c1.R - c0.R) * u, c0.G + (c1.G - c0.G) * u, c0.B + (c1.B - c0.B) * u, c0.A + (c1.A - c0.A) * u };
		};
		const float turn = style.Angle * k_Pi / 180.f, ux = std::cos(turn), uy = std::sin(turn);
		float lo = 0, hi = 1;
		if ((graded || strokeGraded) && !style.Radial && !style.Conic) {
			lo = 1e30f; hi = -1e30f;
			for (float cx : { minX, maxX }) for (float cy : { minY, maxY }) {
				lo = std::min(lo, cx * ux + cy * uy);
				hi = std::max(hi, cx * ux + cy * uy);
			}
		}
		const float centerX = (minX + maxX) * .5f, centerY = (minY + maxY) * .5f;
		const float radiusX = std::max((maxX - minX) * .5f, 1e-3f), radiusY = std::max((maxY - minY) * .5f, 1e-3f);
		const uint8_t solid[3] = { uint8_t(from.R), uint8_t(from.G), uint8_t(from.B) };
		// Rows rasterize independently, so large shapes split into bands on several threads.
		auto band = [&](int rowBegin, int rowEnd) {
			if (filled) FillCoverage(pts, outline, style.EvenOdd, width, height, rowBegin, rowEnd, fill);
			if (stroked) StrokeCoverage(pts, outline, style, width, rowBegin, rowEnd, stroke);
			// Where a pixel lies along the gradient, 0 to 1.
			auto along = [&](int x, int y) {
				const float px = x + .5f, py = y + .5f;
				const float rx = (px - centerX) / radiusX, ry = (py - centerY) / radiusY;
				if (style.Conic) {
					const float span = style.Span > 0 && style.Span < 360 ? style.Span : 360.f;
					const float a = std::fmod(std::atan2(py - centerY, px - centerX) * 180.f / k_Pi - style.Angle + 720.f, 360.f);
					return a <= span ? a / span : a > span + (360 - span) * .5f ? 0.f : 1.f;
				}
				return style.Radial ? std::min(1.f, std::sqrt(rx * rx + ry * ry))
					: std::clamp(hi > lo ? (px * ux + py * uy - lo) / (hi - lo) : 0.f, 0.f, 1.f);
			};
			for (int y = rowBegin; y < rowEnd; ++y) {
				for (int x = 0; x < width; ++x) {
					const size_t i = size_t(y) * width + x;
					// Common cases without blending: a plain fill alone, or nothing.
					const float sc = stroked ? stroke[i] : 0.f;
					if (sc <= 0) {
						if (!filled || fill[i] <= 0) continue;
						if (!graded) {
							uint8_t* out = rgba.data() + i * 4;
							out[0] = solid[0]; out[1] = solid[1]; out[2] = solid[2];
							out[3] = uint8_t(std::min(fill[i], 1.f) * from.A * 255 + .5f);
							continue;
						}
					}
					Rgba f{ 0, 0, 0, 0 };
					if (filled && fill[i] > 0) {
						f = from;
						if (graded) f = shade(along(x, y));
						f.A *= std::min(fill[i], 1.f);
					}
					Rgba ink = line;
					if (strokeGraded && sc > 0) {
						const float t = along(x, y);
						ink = { line.R + (lineEnd.R - line.R) * t, line.G + (lineEnd.G - line.G) * t, line.B + (lineEnd.B - line.B) * t, line.A + (lineEnd.A - line.A) * t };
					}
					const float sa = ink.A * sc;
					uint8_t* out = rgba.data() + i * 4;
					if (sa <= 0) {
						out[0] = uint8_t(f.R + .5f); out[1] = uint8_t(f.G + .5f); out[2] = uint8_t(f.B + .5f);
						out[3] = uint8_t(f.A * 255 + .5f);
						continue;
					}
					const float a = sa + f.A * (1 - sa);
					out[0] = uint8_t(std::clamp((ink.R * sa + f.R * f.A * (1 - sa)) / a + .5f, 0.f, 255.f));
					out[1] = uint8_t(std::clamp((ink.G * sa + f.G * f.A * (1 - sa)) / a + .5f, 0.f, 255.f));
					out[2] = uint8_t(std::clamp((ink.B * sa + f.B * f.A * (1 - sa)) / a + .5f, 0.f, 255.f));
					out[3] = uint8_t(std::clamp(a * 255 + .5f, 0.f, 255.f));
				}
			}
		};
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
		// Web builds without threads cannot start workers, though the browser still reports its cores.
		const unsigned cores = 1;
#else
		const unsigned cores = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
#endif
		const int bands = area >= (1u << 18) && height >= 64 ? int(std::min<unsigned>(cores, unsigned(height / 32))) : 1;
		if (bands <= 1) { band(0, height); return; }
		std::vector<std::thread> workers;
		workers.reserve(bands - 1);
		for (int k = 1; k < bands; ++k) workers.emplace_back(band, height * k / bands, height * (k + 1) / bands);
		band(0, height / bands);
		for (auto& worker : workers) worker.join();
	}

	bool RasterizeTiles(const Outline& outline, const Style& style, float scaleX, float scaleY, float offsetX, float offsetY,
		int width, int height, float share, Tiles& out) {
		constexpr int k_Cell = k_TileSize + 2;
		constexpr size_t k_CellBytes = size_t(k_Cell) * k_Cell * 4;
		out = {};
		if (width <= 0 || height <= 0) return true;
		const int rows = (height + k_TileSize - 1) / k_TileSize, columns = (width + k_TileSize - 1) / k_TileSize;
		const int limit = int(share * width * height / (k_Cell * k_Cell));
		// Rows of tiles no contour reaches are skipped. A miter reaches past the line by several times its half width.
		std::vector<uint8_t> reached(rows, 0);
		const float reach = 2 + style.StrokeWidth * 4;
		for (const auto& contour : outline.Contours) {
			float top = 1e30f, bottom = -1e30f;
			for (uint32_t i = 0; i < contour.Count; ++i) {
				const float y = outline.Points[contour.First + i].Y * scaleY + offsetY;
				top = std::min(top, y); bottom = std::max(bottom, y);
			}
			if (top > bottom || bottom + reach < 0 || top - reach > height) continue;
			const int first = int(std::max(top - reach, 0.f)) / k_TileSize, last = std::min(int(bottom + reach) / k_TileSize, rows - 1);
			for (int row = first; row <= last; ++row) reached[row] = 1;
		}
		struct Part { std::vector<Tile> Cells; std::vector<uint8_t> Rgba; };
		std::vector<Part> parts(rows);
		std::atomic<int> next = 0, used = 0;
		auto work = [&] {
			std::vector<uint8_t> strip;
			for (int row; (row = next++) < rows && used <= limit;) {
				if (!reached[row]) continue;
				// One pixel above and below; rows outside the shape repeat its edge as the whole texture's sampler would.
				const int y0 = std::max(row * k_TileSize - 1, 0), y1 = std::min((row + 1) * k_TileSize + 1, height);
				Rasterize(outline, style, scaleX, scaleY, offsetX, offsetY - y0, width, y1 - y0, strip);
				auto& part = parts[row];
				for (int column = 0; column < columns; ++column) {
					const int x0 = std::max(column * k_TileSize - 1, 0), x1 = std::min((column + 1) * k_TileSize + 1, width);
					uint32_t color;
					std::memcpy(&color, strip.data() + size_t(x0) * 4, 4);
					bool ink = false, solid = true;
					for (int y = 0; y < y1 - y0 && (!ink || solid); ++y) {
						const uint8_t* at = strip.data() + (size_t(y) * width + x0) * 4;
						for (int x = x0; x < x1; ++x, at += 4) {
							uint32_t texel;
							std::memcpy(&texel, at, 4);
							ink |= at[3] != 0;
							solid &= texel == color;
						}
					}
					if (!ink) continue;
					if (solid && !part.Cells.empty() && part.Cells.back().Solid && part.Cells.back().X + part.Cells.back().Span == column
						&& std::memcmp(part.Rgba.data() + size_t(part.Cells.back().Cell) * k_CellBytes, &color, 4) == 0) {
						++part.Cells.back().Span;
						continue;
					}
					if (++used > limit) return;
					part.Cells.push_back({ uint16_t(column), uint16_t(row), 1, solid, uint32_t(part.Cells.size()) });
					const size_t base = part.Rgba.size();
					part.Rgba.resize(base + k_CellBytes);
					for (int y = 0; y < k_Cell; ++y) {
						const int from = std::clamp(row * k_TileSize - 1 + y, 0, height - 1) - y0;
						uint8_t* to = part.Rgba.data() + base + size_t(y) * k_Cell * 4;
						const uint8_t* line = strip.data() + size_t(std::min(from, y1 - y0 - 1)) * width * 4;
						const int left = x0 - (column * k_TileSize - 1), count = x1 - x0;
						std::memcpy(to + size_t(left) * 4, line + size_t(x0) * 4, size_t(count) * 4);
						if (left) std::memcpy(to, line, 4);
						for (int x = left + count; x < k_Cell; ++x) std::memcpy(to + size_t(x) * 4, line + size_t(width - 1) * 4, 4);
					}
				}
			}
		};
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
		const unsigned cores = 1;
#else
		const unsigned cores = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
#endif
		const int threads = size_t(width) * height >= (1u << 18) ? std::min(int(cores), rows) : 1;
		std::vector<std::thread> workers;
		for (int k = 1; k < threads; ++k) workers.emplace_back(work);
		work();
		for (auto& worker : workers) worker.join();
		if (used > limit) return false;
		if (!used) return true;
		// Solid spans of one color share a cell.
		std::vector<std::pair<uint32_t, uint32_t>> solids;
		std::vector<const uint8_t*> cells;
		for (const auto& part : parts) {
			for (Tile tile : part.Cells) {
				const uint8_t* from = part.Rgba.data() + size_t(tile.Cell) * k_CellBytes;
				tile.Cell = uint32_t(cells.size());
				if (tile.Solid) {
					uint32_t color;
					std::memcpy(&color, from, 4);
					const auto known = std::find_if(solids.begin(), solids.end(), [&](const auto& s) { return s.first == color; });
					if (known != solids.end()) tile.Cell = known->second;
					else if (solids.size() < 16) solids.push_back({ color, tile.Cell });
				}
				if (tile.Cell == cells.size()) cells.push_back(from);
				out.Cells.push_back(tile);
			}
		}
		const int count = int(cells.size());
		// Coarse sheet sizes, so the next shape of an animation often fits the texture an earlier one leaves behind.
		auto coarse = [](int n) {
			int size = 4;
			while (size < n) size = size % 3 == 0 ? size / 3 * 4 : size / 2 * 3; // 4, 6, 8, 12, 16, 24, ...
			return size;
		};
		out.Columns = std::min(coarse(int(std::ceil(std::sqrt(float(count))))), 4096 / k_Cell);
		out.Width = out.Columns * k_Cell;
		out.Height = coarse((count + out.Columns - 1) / out.Columns) * k_Cell;
		out.Rgba.assign(size_t(out.Width) * out.Height * 4, 0);
		for (size_t cell = 0; cell < cells.size(); ++cell) {
			uint8_t* to = out.Rgba.data() + (cell / out.Columns * k_Cell * out.Width + cell % out.Columns * k_Cell) * 4;
			for (int y = 0; y < k_Cell; ++y) std::memcpy(to + size_t(y) * out.Width * 4, cells[cell] + size_t(y) * k_Cell * 4, size_t(k_Cell) * 4);
		}
		return true;
	}

	bool ParseStops(std::string_view text, std::vector<std::pair<float, uint32_t>>& stops) {
		stops.clear();
		Reader r{ text };
		while (true) {
			r.Skip();
			if (r.At >= text.size()) return true;
			float at;
			if (!r.Number(at) || at < 0 || at > 1) return false;
			r.Skip();
			if (r.At >= text.size() || text[r.At] != '#') return false;
			size_t end = ++r.At;
			while (end < text.size() && std::isxdigit(static_cast<unsigned char>(text[end]))) ++end;
			const size_t digits = end - r.At;
			if (digits != 6 && digits != 8) return false;
			uint32_t color = 0;
			for (size_t i = r.At; i < end; ++i) {
				const char c = text[i];
				color = color << 4 | uint32_t(c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
			}
			if (digits == 6) color = color << 8 | 255;
			stops.push_back({ at, color });
			r.At = end;
			if (stops.size() > 64) return false;
		}
	}

	bool ParseArc(std::string_view data, ArcLine& arc) {
		const char* at = data.data();
		const char* const end = at + data.size();
		auto skip = [&] { while (at < end && (*at == ' ' || *at == ',')) ++at; };
		auto number = [&](float& v) {
			Reader reader{ std::string_view(at, size_t(end - at)) };
			if (!reader.Number(v)) return false;
			at += reader.At;
			return true;
		};
		constexpr double k_Turn = 6.283185307179586;
		float x = 0, y = 0, firstX = 0, firstY = 0, minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
		double centerX = 0, centerY = 0, total = 0, begin = 0;
		float radius = 0;
		int pieces = 0, turning = 0;
		bool closed = false;
		auto reach = [&](float px, float py) {
			minX = std::min(minX, px); maxX = std::max(maxX, px);
			minY = std::min(minY, py); maxY = std::max(maxY, py);
		};
		for (skip(); at < end; skip()) {
			const char command = *at++;
			if (closed) return false;
			if (command == 'M') {
				if (pieces || !number(x) || !number(y)) return false;
				firstX = x; firstY = y;
				reach(x, y);
			} else if (command == 'A') {
				float rx = 0, ry = 0, turn = 0, large = 0, sweep = 0, tx = 0, ty = 0;
				if (!number(rx) || !number(ry) || !number(turn) || !number(large) || !number(sweep) || !number(tx) || !number(ty)) return false;
				if (!(rx > 0) || rx != ry || large != 0 || minX > maxX || (pieces && (rx != radius || (sweep != 0 ? 1 : -1) != turning))) return false;
				radius = rx;
				turning = sweep != 0 ? 1 : -1;
				const double dx = double(tx) - x, dy = double(ty) - y, chord = std::sqrt(dx * dx + dy * dy);
				if (!(chord > 0) || chord > 2.0 * rx + .02) return false;
				const double lift = std::sqrt(std::max(0.0, double(rx) * rx - chord * chord * .25)) / chord * turning;
				const double cx = (double(x) + tx) * .5 - dy * lift, cy = (double(y) + ty) * .5 + dx * lift;
				// Path data is rounded, so the pieces of one arc only nearly share their center.
				if (pieces && (std::abs(cx - centerX / pieces) > .05 || std::abs(cy - centerY / pieces) > .05)) return false;
				if (!pieces) begin = std::atan2(y - cy, x - cx);
				centerX += cx; centerY += cy;
				++pieces;
				total += 2 * std::asin(std::min(1.0, chord / (2.0 * rx)));
				x = tx; y = ty;
				reach(x, y);
			} else if (command == 'Z') closed = true;
			else return false;
		}
		if (!pieces || total > k_Turn + .01) return false;
		const bool full = total > k_Turn - .002 && std::abs(x - firstX) < .02f && std::abs(y - firstY) < .02f;
		// Closing part of a circle adds a straight line.
		if (closed && !full) return false;
		arc.X = float(centerX / pieces);
		arc.Y = float(centerY / pieces);
		arc.Radius = radius;
		arc.Sweep = full ? 360.f : float(std::min(total, k_Turn) / k_Turn * 360);
		double start = (turning > 0 ? begin : begin - total) / k_Turn * 360;
		arc.Start = float(start - std::floor(start / 360) * 360);
		if (arc.Start > 359.99f) arc.Start = 0;
		// The bounds also reach each side the arc passes.
		for (int side = 0; side < 4; ++side) {
			double along = side * 90.0 - arc.Start;
			if (along < 0) along += 360;
			if (along > arc.Sweep) continue;
			reach(arc.X + (side == 0 ? radius : side == 2 ? -radius : 0), arc.Y + (side == 1 ? radius : side == 3 ? -radius : 0));
		}
		arc.Centered = std::abs((minX + maxX) * .5f - arc.X) < .1f && std::abs((minY + maxY) * .5f - arc.Y) < .1f;
		return true;
	}

	void InnerShadow(const std::vector<uint8_t>& coverage, int width, int height, float dx, float dy, float blur, std::vector<uint8_t>& rgba) {
		const size_t area = size_t(std::max(width, 0)) * std::max(height, 0);
		rgba.assign(area * 4, 0);
		if (!area || coverage.size() < area) return;
		// Light falls where the shape, moved by the offset, does not cover; blurred and kept inside the shape.
		// A margin as wide as the blur reaches: a shape that touches the edge of the image has its outside there.
		const int margin = blur > 0 ? int(std::ceil(blur)) + 2 : 0, wide = width + 2 * margin, tall = height + 2 * margin;
		std::vector<uint8_t> outside(size_t(wide) * tall * 4, 255);
		const int ox = int(std::lround(dx)), oy = int(std::lround(dy));
		for (int y = 0; y < tall; ++y)
			for (int x = 0; x < wide; ++x) {
				const int sx = x - margin - ox, sy = y - margin - oy;
				const uint8_t c = sx >= 0 && sy >= 0 && sx < width && sy < height ? coverage[size_t(sy) * width + sx] : 0;
				outside[(size_t(y) * wide + x) * 4 + 3] = uint8_t(255 - c);
			}
		if (blur > 0) BlurAlpha(outside, wide, tall, blur);
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x) {
				const size_t i = size_t(y) * width + x;
				rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
				rgba[i * 4 + 3] = uint8_t(outside[(size_t(y + margin) * wide + x + margin) * 4 + 3] * coverage[i] / 255);
			}
	}

	namespace {
		// Squared distances along one line to the nearest zero entry (Felzenszwalb and Huttenlocher's lower envelope).
		void Transform(const float* f, int n, float* d, int* v, float* z) {
			int k = 0;
			v[0] = 0;
			z[0] = -1e30f;
			z[1] = 1e30f;
			for (int q = 1; q < n; ++q) {
				float s;
				while (true) {
					const int p = v[k];
					s = ((f[q] + float(q) * q) - (f[p] + float(p) * p)) / (2.f * q - 2.f * p);
					if (s > z[k] || k == 0) break;
					--k;
				}
				if (s <= z[k]) { v[0] = q; z[0] = -1e30f; z[1] = 1e30f; k = 0; continue; }
				++k;
				v[k] = q;
				z[k] = s;
				z[k + 1] = 1e30f;
			}
			k = 0;
			for (int q = 0; q < n; ++q) {
				while (z[k + 1] < q) ++k;
				const float dq = float(q - v[k]);
				d[q] = dq * dq + f[v[k]];
			}
		}
		// Squared distance from every pixel to the nearest pixel where `seed` holds.
		std::vector<float> Distances(const std::vector<uint8_t>& alpha, int width, int height, bool inside) {
			constexpr float far = 1e20f;
			std::vector<float> grid(size_t(width) * height);
			for (size_t i = 0; i < grid.size(); ++i) grid[i] = ((alpha[i] >= 128) == inside) ? 0.f : far;
			const int n = std::max(width, height);
			std::vector<float> f(n), d(n), z(n + 1);
			std::vector<int> v(n);
			for (int x = 0; x < width; ++x) {
				for (int y = 0; y < height; ++y) f[y] = grid[size_t(y) * width + x];
				Transform(f.data(), height, d.data(), v.data(), z.data());
				for (int y = 0; y < height; ++y) grid[size_t(y) * width + x] = d[y];
			}
			for (int y = 0; y < height; ++y) {
				float* row = grid.data() + size_t(y) * width;
				std::copy(row, row + width, f.begin());
				Transform(f.data(), width, d.data(), v.data(), z.data());
				std::copy(d.begin(), d.begin() + width, row);
			}
			return grid;
		}
	}

	void DistanceField(const std::vector<uint8_t>& alpha, int width, int height, float range, std::vector<uint8_t>& rgba, float grow) {
		rgba.assign(size_t(std::max(width, 0)) * std::max(height, 0) * 4, 0);
		if (width <= 0 || height <= 0 || alpha.size() < size_t(width) * height) return;
		const auto toInside = Distances(alpha, width, height, true), toOutside = Distances(alpha, width, height, false);
		const float scale = .5f / std::max(range, 1e-3f);
		const size_t area = size_t(width) * height;
		std::vector<float> field(area);
		for (size_t i = 0; i < area; ++i) {
			const float a = alpha[i] / 255.f;
			// Edge pixels take their coverage; others their distance to the nearest pixel across the edge, less half a pixel.
			field[i] = a > 0 && a < 1 ? .5f - a : a >= .5f ? -(std::sqrt(toOutside[i]) - .5f) : std::sqrt(toInside[i]) - .5f;
		}
		// Distances to the nearest pixel step along the grid; two small box passes smooth them, so a lens that follows
		// the field's slope bends smoothly instead of in grainy facets.
		std::vector<float> line(std::max(width, height));
		auto smooth = [&](float* data, int count, int stride) {
			for (int i = 0; i < count; ++i) {
				const float a = data[size_t(std::max(i - 1, 0)) * stride], b = data[size_t(i) * stride], c = data[size_t(std::min(i + 1, count - 1)) * stride];
				line[i] = (a + 2 * b + c) * .25f;
			}
			for (int i = 0; i < count; ++i) data[size_t(i) * stride] = line[i];
		};
		for (int pass = 0; pass < 2; ++pass) {
			for (int y = 0; y < height; ++y) smooth(field.data() + size_t(y) * width, width, 1);
			for (int x = 0; x < width; ++x) smooth(field.data() + x, height, width);
		}
		for (size_t i = 0; i < area; ++i) {
			const uint8_t value = uint8_t(std::clamp(.5f - (field[i] - grow) * scale, 0.f, 1.f) * 255 + .5f);
			rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = value;
			rgba[i * 4 + 3] = 255;
		}
	}

	void BlurAlpha(std::vector<uint8_t>& rgba, int width, int height, float radius) {
		if (width <= 0 || height <= 0) return;
		const size_t area = size_t(width) * height;
		std::vector<float> a(area), t(std::max(width, height));
		for (size_t i = 0; i < area; ++i) a[i] = rgba[i * 4 + 3];
		// Three box passes of this half-width approach a Gaussian whose spread matches `radius`.
		const int box = std::max(1, int(std::lround(radius / 3)));
		auto pass = [&](float* data, int count, int stride) {
			float sum = 0;
			for (int i = -box; i <= box; ++i) sum += data[size_t(std::clamp(i, 0, count - 1)) * stride];
			const float scale = 1.f / (2 * box + 1);
			for (int i = 0; i < count; ++i) {
				t[i] = sum * scale;
				sum += data[size_t(std::min(i + box + 1, count - 1)) * stride] - data[size_t(std::max(i - box, 0)) * stride];
			}
			for (int i = 0; i < count; ++i) data[size_t(i) * stride] = t[i];
		};
		for (int k = 0; k < 3; ++k) {
			for (int y = 0; y < height; ++y) pass(a.data() + size_t(y) * width, width, 1);
			for (int x = 0; x < width; ++x) pass(a.data() + x, height, width);
		}
		for (size_t i = 0; i < area; ++i) {
			rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
			rgba[i * 4 + 3] = uint8_t(std::clamp(a[i] + .5f, 0.f, 255.f));
		}
	}
}

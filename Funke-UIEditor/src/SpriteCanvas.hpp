#pragma once
#include "Collections/Vec2.hpp"
#include "Editor/SpriteSlicing.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace Funke::UIEditor {
	struct SpriteCanvas {
		enum Edge { Body = 0, Left = 1, Right = 2, Top = 4, Bottom = 8 };
		struct Hit { int Index = -1, Edges = Body; };
		static constexpr std::array<int, 8> Handles{
			Left | Top, Right | Top, Left | Bottom, Right | Bottom, Top, Bottom, Left, Right
		};

		Vec2 Size{}, Pan{};
		float Zoom = 1;
		int Width = 0, Height = 0;

		Vec2 Screen(Vec2 point) const { return Pan + point * Zoom; }
		Vec2 Pixel(Vec2 point) const { return (point - Pan) / Zoom; }

		void Fit(const SpriteSlice* slice = nullptr) {
			const Vec2 extent = slice ? Vec2(slice->W, slice->H) : Vec2(Width, Height);
			const Vec2 origin = slice ? Vec2(slice->X, slice->Y) : Vec2(0);
			const float padding = slice ? 32.f : 24.f;
			Zoom = std::clamp(std::min((Size.x - padding) / extent.x, (Size.y - padding) / extent.y), .05f, 64.f);
			Pan = Size * .5f - (origin + extent * .5f) * Zoom;
		}

		void ZoomAt(float factor, Vec2 anchor) {
			const auto pixel = Pixel(anchor);
			Zoom = std::clamp(Zoom * factor, .05f, 64.f);
			Pan = anchor - pixel * Zoom;
		}

		Vec2 Handle(const SpriteSlice& s, int edges) const {
			return Screen({ s.X + s.W * (edges & Left ? 0.f : edges & Right ? 1.f : .5f),
				s.Y + s.H * (edges & Top ? 0.f : edges & Bottom ? 1.f : .5f) });
		}

		Hit Pick(const std::vector<SpriteSlice>& slices, int primary, Vec2 point) const {
			// Handles win over overlapping bodies. Their hit area stays fixed at every zoom.
			if (primary >= 0 && size_t(primary) < slices.size()) {
				for (int edge : Handles) {
					const auto delta = Handle(slices[size_t(primary)], edge) - point;
					if (std::abs(delta.x) <= 6 && std::abs(delta.y) <= 6) return { primary, edge };
				}
			}
			const Vec2 p = Pixel(point);
			for (int i = int(slices.size()) - 1; i >= 0; --i) {
				const auto& s = slices[size_t(i)];
				if (p.x >= s.X && p.y >= s.Y && p.x <= s.X + s.W && p.y <= s.Y + s.H) return { i, Body };
			}
			return {};
		}

		void Clamp(SpriteSlice& s) const {
			s.X = std::clamp(s.X, 0, Width - 1);
			s.Y = std::clamp(s.Y, 0, Height - 1);
			s.W = std::clamp(s.W, 1, Width - s.X);
			s.H = std::clamp(s.H, 1, Height - s.Y);
			auto& b = s.Border;
			b.Left = std::clamp(b.Left, 0, s.W);
			b.Right = std::clamp(b.Right, 0, s.W - b.Left);
			b.Top = std::clamp(b.Top, 0, s.H);
			b.Bottom = std::clamp(b.Bottom, 0, s.H - b.Top);
		}

		SpriteSlice Drag(SpriteSlice s, int edges, Vec2 delta) const {
			const int dx = int(std::round(delta.x)), dy = int(std::round(delta.y));
			if (!edges) {
				s.X += dx;
				s.Y += dy;
			} else {
				int x = s.X + s.W, y = s.Y + s.H;
				if (edges & Left) s.X += dx;
				if (edges & Right) x += dx;
				if (edges & Top) s.Y += dy;
				if (edges & Bottom) y += dy;
				if (x < s.X) std::swap(x, s.X);
				if (y < s.Y) std::swap(y, s.Y);
				s.W = x - s.X;
				s.H = y - s.Y;
			}
			Clamp(s);
			return s;
		}

		SpriteSlice Draw(Vec2 a, Vec2 b) const {
			const int x0 = std::clamp(int(std::round(std::min(a.x, b.x))), 0, Width);
			const int y0 = std::clamp(int(std::round(std::min(a.y, b.y))), 0, Height);
			const int x1 = std::clamp(int(std::round(std::max(a.x, b.x))), 0, Width);
			const int y1 = std::clamp(int(std::round(std::max(a.y, b.y))), 0, Height);
			return { {}, x0, y0, x1 - x0, y1 - y0 };
		}
	};
}

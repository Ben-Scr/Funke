#pragma once
#include "Inspector/CurveEncoding.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace Funke::UIEditor {
	// Keep the scale fixed during a gesture so the point stays under the pointer.
	struct CurvePlot {
		Curve Data;
		float Low = 0, High = 1;
		int Selected = 0, Drag = -1;
		Vec2 Offset{};
		bool Changed = false;

		void Fit() {
			Low = 0;
			High = 1;
			for (const auto& k : Data.Keys) {
				Low = std::min({ Low, k.Pos.y, k.Pos.y + k.InTangent.y, k.Pos.y + k.OutTangent.y });
				High = std::max({ High, k.Pos.y, k.Pos.y + k.InTangent.y, k.Pos.y + k.OutTangent.y });
			}
			const float pad = (High - Low) * .1f;
			High += pad;
			Low -= pad;
		}

		void Load(const std::string& encoded) {
			Data = CurveEncoding::DecodeCurve(encoded);
			Selected = std::clamp(Selected, 0, int(Data.Keys.size()) - 1);
			Drag = -1;
			Changed = false;
			Fit();
		}

		Vec2 Pixel(Vec2 p, Vec2 size) const {
			return { 9 + p.x * (size.x - 18), size.y * (High - p.y) / (High - Low) };
		}

		static void Mark(std::string& path, char op, Vec2 p) {
			path += op;
			char buf[48];
			for (float value : { p.x, p.y }) {
				const auto end = std::to_chars(buf, buf + sizeof buf, value, std::chars_format::fixed, 2);
				path.append(buf, end.ptr);
				path += ' ';
			}
		}

		std::string Path(Vec2 size, bool preview) const {
			// Native cubic segments follow the handles directly, without solving for t at each sample.
			std::string path;
			const auto& keys = Data.Keys;
			const auto first = keys.front().Pos, last = keys.back().Pos;
			Mark(path, 'M', Pixel({ 0, first.y }, size));
			if (first.x != 0) Mark(path, 'L', Pixel(first, size));
			for (size_t i = 1; i < keys.size(); ++i) {
				const auto& a = keys[i - 1];
				const auto& b = keys[i];
				Mark(path, 'C', Pixel(a.Pos + a.OutTangent, size));
				Mark(path, ' ', Pixel(b.Pos + b.InTangent, size));
				Mark(path, ' ', Pixel(b.Pos, size));
			}
			if (last.x != 1) Mark(path, 'L', Pixel({ 1, last.y }, size));
			if (preview) for (const auto& k : keys) {
				const auto p = Pixel(k.Pos, size);
				Mark(path, 'M', { p.x - 2, p.y });
				Mark(path, 'L', { p.x, p.y - 2 });
				Mark(path, 'L', { p.x + 2, p.y });
				Mark(path, 'L', { p.x, p.y + 2 });
				path += 'Z';
			}
			return path;
		}

		void Begin(Vec2 mouse, Vec2 size, bool handles) {
			Changed = false;
			Drag = -1;
			float closest = handles ? 13.f : 9.f;
			int target = Selected;
			for (int i = 0; i < int(Data.Keys.size()); ++i) {
				const auto& k = Data.Keys[i];
				auto hit = [&](int handle, Vec2 position) {
					const auto delta = mouse - Pixel(position, size);
					const float distance = std::hypot(delta.x, delta.y);
					if (distance < closest) {
						closest = distance;
						Drag = handle;
						Offset = delta;
						target = i;
					}
				};
				hit(0, k.Pos);
				if (!handles || i != Selected) continue;
				if (i > 0) hit(1, k.Pos + k.InTangent);
				if (i + 1 < int(Data.Keys.size())) hit(2, k.Pos + k.OutTangent);
			}
			Selected = target;
		}

		void Add() {
			auto& keys = Data.Keys;
			const int at = std::min(Selected + 1, int(keys.size()) - 1);
			auto& left = keys[at - 1];
			auto& right = keys[at];
			// Split the cubic in two so inserting a key preserves the existing curve.
			const auto a = left.Pos, b = a + left.OutTangent, d = right.Pos, c = d + right.InTangent;
			const auto ab = (a + b) * .5f, bc = (b + c) * .5f, cd = (c + d) * .5f;
			const auto u = (ab + bc) * .5f, v = (bc + cd) * .5f;
			const auto center = (u + v) * .5f;
			if (center.x <= a.x || center.x >= d.x) return;
			left.OutTangent = ab - a;
			right.InTangent = cd - d;
			keys.insert(keys.begin() + at, Curve::Key{ center, u - center, v - center });
			Selected = at;
		}

		void Move(Vec2 mouse, Vec2 size) {
			if (Drag < 0 || size.x <= 18 || size.y <= 0) return;
			const auto point = mouse - Offset;
			const float x = (point.x - 9) / (size.x - 18);
			const float y = High - point.y * (High - Low) / size.y;
			auto& keys = Data.Keys;
			auto& k = keys[Selected];
			if (Drag == 0) {
				if (Selected && Selected + 1 < int(keys.size()))
					k.Pos.x = std::max(keys[Selected - 1].Pos.x, std::min(x, keys[Selected + 1].Pos.x));
				k.Pos.y = y;
			} else if (Drag == 1) k.InTangent = { std::clamp(x - k.Pos.x, std::min(0.f, keys[Selected - 1].Pos.x - k.Pos.x), 0.f), y - k.Pos.y };
			else k.OutTangent = { std::clamp(x - k.Pos.x, 0.f, std::max(0.f, keys[Selected + 1].Pos.x - k.Pos.x)), y - k.Pos.y };
			Changed = true;
		}
	};
}

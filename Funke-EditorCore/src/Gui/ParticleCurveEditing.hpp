#pragma once
#include "Collections/Curve.hpp"
#include <algorithm>
#include <cmath>

namespace Funke::ParticleCurveEditing {
	inline float Snap(float v) { return std::round(v / .1f) * .1f; }

	// Split the cubic at the clicked time. The new key and its neighbors reproduce
	// the original shape exactly until a key or tangent is moved.
	inline int Insert(Curve& curve, float mx) {
		using Key = Curve::Key;
		auto& keys = curve.Keys;
		if (keys.size() < 2) return -1;
		if (mx <= keys.front().Pos.x + 1e-4f || mx >= keys.back().Pos.x - 1e-4f) return -1;
		// Segment [i-1, i] with keys[i-1].Pos.x < mx <= keys[i].Pos.x.
		std::size_t i = 1;
		while (i < keys.size() - 1 && keys[i].Pos.x < mx) ++i;
		Key& a = keys[i - 1];
		Key& b = keys[i];
		const Vec2 p0 = a.Pos;
		const Vec2 p1{ a.Pos.x + a.OutTangent.x, a.Pos.y + a.OutTangent.y };
		const Vec2 p2{ b.Pos.x + b.InTangent.x,  b.Pos.y + b.InTangent.y };
		const Vec2 p3 = b.Pos;
		// x is monotonic in t (handle x is clamped on drag): bisect for t(mx).
		float lo = 0.0f, hi = 1.0f;
		for (int iter = 0; iter < 24; ++iter) {
			const float mid = 0.5f * (lo + hi);
			if (Curve::BezierPoint(p0, p1, p2, p3, mid).x < mx) lo = mid; else hi = mid;
		}
		const float t = 0.5f * (lo + hi);
		auto lerp2 = [](const Vec2& u, const Vec2& v, float s) {
			return Vec2{ u.x + (v.x - u.x) * s, u.y + (v.y - u.y) * s };
		};
		const Vec2 A = lerp2(p0, p1, t);
		const Vec2 B = lerp2(p1, p2, t);
		const Vec2 C = lerp2(p2, p3, t);
		const Vec2 D = lerp2(A, B, t);
		const Vec2 E = lerp2(B, C, t);
		const Vec2 F = lerp2(D, E, t);   // split point — lies exactly on the curve
		// Rewrite handles so the two sub-segments equal the original halves.
		a.OutTangent = Vec2{ A.x - p0.x, A.y - p0.y };
		b.InTangent  = Vec2{ C.x - p3.x, C.y - p3.y };
		Key nk;
		nk.Pos        = F;
		nk.InTangent  = Vec2{ D.x - F.x, D.y - F.y };
		nk.OutTangent = Vec2{ E.x - F.x, E.y - F.y };
		keys.insert(keys.begin() + static_cast<std::ptrdiff_t>(i), nk);
		return static_cast<int>(i);
	}

	inline void AlignTangents(Curve& curve, int index, bool isIn, Vec2 direction, bool ctrlSnap) {
		auto& keys = curve.Keys;
		auto& k = keys[index];
		float dx = direction.x, dy = direction.y;
		const float l = std::sqrt(dx * dx + dy * dy);
		if (l > 1e-4f) { dx /= l; dy /= l; }
		// Build a tangent offset for the given side from a unit direction: magnitude
		// scales with that side's segment, x clamped to the side's half-plane.
		auto makeTangent = [&](float ux, float uy, bool in) -> Vec2 {
			const float segW = in
				? (index > 0 ? k.Pos.x - keys[index - 1].Pos.x : 0.5f)
				: (index < static_cast<int>(keys.size()) - 1 ? keys[index + 1].Pos.x - k.Pos.x : 0.5f);
			const float mag = 0.45f * std::max(0.05f, segW);
			Vec2 off{ ux * mag, uy * mag };
			off.x = in ? std::clamp(off.x, -segW, 0.0f) : std::clamp(off.x, 0.0f, segW);
			return off;
		};
		// Dragged handle follows the mouse (snapped under Ctrl).
		Vec2 dragged = makeTangent(dx, dy, isIn);
		if (ctrlSnap) { dragged.x = Snap(dragged.x); dragged.y = Snap(dragged.y); }
		// Opposite handle stays collinear (antiparallel) so the tangent line through
		// the key remains smooth/aligned — move one side, the other mirrors it.
		float ndx = dragged.x, ndy = dragged.y;
		const float nl = std::sqrt(ndx * ndx + ndy * ndy);
		if (nl > 1e-4f) { ndx /= nl; ndy /= nl; }
		else { ndx = isIn ? -1.0f : 1.0f; ndy = 0.0f; }
		const Vec2 mirrored = makeTangent(-ndx, -ndy, !isIn);
		if (isIn) { k.InTangent = dragged; k.OutTangent = mirrored; }
		else      { k.OutTangent = dragged; k.InTangent = mirrored; }
	}
}

#pragma once
#include "Collections/Vec2.hpp"
#include "Random.hpp"
#include "Trigonometry.hpp"
#include "Math.hpp"

#include <cmath>
#include <glm/glm.hpp>

namespace Funke::Vector {
	inline float Dot(const Vec2& a, const Vec2& b) noexcept {
		return glm::dot(a, b);
	}

	inline float Length(const Vec2& a) noexcept {
		return std::hypot(a.x, a.y);
	}

	inline float LengthSquared(const Vec2& a) noexcept {
		return Dot(a, a);
	}

	inline Vec2 Normalized(const Vec2& a) noexcept {
		const double len = std::hypot(static_cast<double>(a.x), static_cast<double>(a.y));
		if (!(len > 0.0)) return Vec2(0.0f, 0.0f);
		return Vec2(static_cast<float>(a.x / len), static_cast<float>(a.y / len));
	}

	inline float Distance(const Vec2& a, const Vec2& b) noexcept {
		return Length(a - b);
	}

	inline float DistanceSquared(const Vec2& a, const Vec2& b) noexcept {
		return LengthSquared(a - b);
	}
	inline float Magnitude(const Vec2& a) noexcept {
		return Length(a);
	}

	inline Vec2 Rotated(const Vec2& v, float radians) noexcept {
		float c = Cos(radians);
		float s = Sin(radians);
		return Vec2(v.x * c - v.y * s, v.x * s + v.y * c);
	}

	inline Vec2 Lerp(const Vec2& a, const Vec2& b, float t) noexcept {
		return Vec2(std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t));
	}


	inline float Angle(const Vec2& a) noexcept {
		return std::atan2(a.y, a.x);
	}

	inline Vec2 Zero() noexcept { return Vec2(0.0f, 0.0f); }
	inline Vec2 One() noexcept { return Vec2(1.0f, 1.0f); }
	inline Vec2 Up() noexcept { return Vec2(0.0f, 1.0f); }
	inline Vec2 Down() noexcept { return Vec2(0.0f, -1.0f); }
	inline Vec2 Left() noexcept { return Vec2(-1.0f, 0.0f); }
	inline Vec2 Right() noexcept { return Vec2(1.0f, 0.0f); }

	inline Vec2 FromAngle(float radians) noexcept {
		return Vec2(std::cos(radians), std::sin(radians));
	}

	inline Vec2 RandomInCircle(float radius) {
		if (!std::isfinite(radius))
			return Zero();

		float theta = Random::NextFloat(TwoPi<float>());
		float u = Random::NextFloat(1.0f);
		float r = radius * std::sqrt(u);
		return FromAngle(theta) * r;
	}
	inline Vec2 RandomOnCircle(float radius) {
		if (!std::isfinite(radius))
			return Zero();

		float theta = Random::NextFloat(TwoPi<float>());
		return FromAngle(theta) * radius;
	}

	inline float LookAt2D(const Vec2& from, const Vec2& to) {
		Vec2 lookDir = to - from;
		return std::atan2(lookDir.y, lookDir.x) - HalfPi<float>();
	}
}

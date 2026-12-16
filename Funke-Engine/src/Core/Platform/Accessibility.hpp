#pragma once
#include "Core/Export.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;

namespace Funke::Platform {
	// A convex quad gains at most one vertex per clip plane.
	struct AccessibleShape {
		struct Point {
			float X, Y;
			bool operator==(const Point&) const = default;
		};
		std::array<Point, 12> Points{};
		uint32_t Count = 0;
		bool operator==(const AccessibleShape&) const = default;
		bool Contains(float x, float y) const {
			bool positive = false, negative = false;
			for (uint32_t i = 0; i < Count; ++i) {
				const auto& a = Points[i];
				const auto& b = Points[(i + 1) % Count];
				const float side = (b.X - a.X) * (y - a.Y) - (b.Y - a.Y) * (x - a.X);
				positive |= side > 0;
				negative |= side < 0;
				if (positive && negative) return false;
			}
			return true;
		}
	};

	// Owned copies only. OS callbacks can outlive a scene or a dynamically loaded package.
	struct AccessibleItem {
		uint64_t Id;
		uint32_t Role, State, Actions;
		float X, Y, Width, Height, Value;
		std::string Name, Text;
		AccessibleShape Shape{};
		bool Contains(float x, float y) const {
			return x >= X && y >= Y && x < X + Width && y < Y + Height && Shape.Contains(x, y);
		}
		bool operator==(const AccessibleItem&) const = default;
	};
	struct AccessibleAction { uint64_t Id; uint32_t Action; };
	FUNKE_API bool PublishAccessibility(const void* owner, SDL_Window* window, const std::vector<AccessibleItem>& items);
	FUNKE_API void ClearAccessibility(const void* owner);
	FUNKE_API bool PollAccessibility(const void* owner, AccessibleAction& action);
	bool RequestAccessibility(uint64_t session, uint64_t id, uint32_t action);
#if defined(FNK_PLATFORM_IOS)
	void UpdateVoiceOver(void* window, uint64_t session, const std::vector<AccessibleItem>& items);
#endif
}

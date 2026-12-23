#include "pch.hpp"
#include "Collections/AABB.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#endif

#include <cmath>

namespace Funke {
#if FUNKE_WITH_2D
	AABB AABB::FromTransform(const Transform2DComponent& transform) {
		// A negative scale mirrors the entity; its bounds stay the same.
		const Vec2 halfExtents{ std::abs(transform.Scale.x) * 0.5f, std::abs(transform.Scale.y) * 0.5f };
		// Fast-path the rotation == 0 case (overwhelmingly common for sprites/particles).
		if (transform.Rotation == 0.0f) {
			return { transform.Position - halfExtents, transform.Position + halfExtents };
		}
		return AABB::Create(
			transform.Position,
			halfExtents,
			transform.GetRotationDegrees()
		);
	}
#endif
}

#pragma once

#include "Collections/Vec2.hpp"
#include "Scene/EntityHandle.hpp"

namespace Funke {
	class Scene;

	struct RaycastHit2D {
		EntityHandle entity;
		Scene* scene = nullptr;
		Vec2 point;
		Vec2 normal;
		float distance;
		// The entity whose collider was hit: entity itself, or a child collider of a compound body.
		EntityHandle collider = entt::null;
	};

} // namespace Funke

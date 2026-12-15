#include "pch.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"

#include <cmath>

namespace Funke {
	namespace {
		// The entity's rotation as PhysicsWorld3D poses its body: unit axes, a mirrored basis flips X.
		glm::mat3 RotationOf(const glm::mat4& world) {
			Vec3 axes[3] = { Vec3(world[0]), Vec3(world[1]), Vec3(world[2]) };
			float scale[3] = { glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]) };
			if (glm::dot(glm::cross(axes[0], axes[1]), axes[2]) < 0.0f) scale[0] = -scale[0];
			for (int i = 0; i < 3; ++i) {
				if (std::abs(scale[i]) < 1e-8f) return glm::mat3(1.0f);
				axes[i] /= scale[i];
			}
			return glm::mat3_cast(glm::normalize(glm::quat_cast(glm::mat3(axes[0], axes[1], axes[2]))));
		}
	}

	Vec3 JointPointToWorld(const glm::mat4& entityWorld, const Vec3& localPoint) {
		return Vec3(entityWorld[3]) + RotationOf(entityWorld) * localPoint;
	}

	Vec3 JointAxisToWorld(const glm::mat4& entityWorld, const Vec3& localAxis) {
		const float length = glm::length(localAxis);
		if (!(length > 1e-6f) || !std::isfinite(length)) return RotationOf(entityWorld) * Vec3(0.0f, 1.0f, 0.0f);
		return RotationOf(entityWorld) * (localAxis / length);
	}
}

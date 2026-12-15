#pragma once
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"

#include <glm/gtc/quaternion.hpp>

namespace Funke {
	// Fields shared by the 3D joints. Plain data: PhysicsWorld3D builds the Jolt constraint during play once
	// both bodies exist and rebuilds it when a body is recreated or a structural field changes.
	// Body A is the body holding this entity (its Rigidbody 3D or collider, or a Rigidbody 3D ancestor);
	// ConnectedBody names body B, or the world when null. Lengths in meters, angles in radians.
	struct FUNKE_API Joint3DBase {
		EntityHandle ConnectedBody = entt::null;
		// In this entity's local frame: rotated with it, not scaled.
		Vec3 Anchor{ 0.0f, 0.0f, 0.0f };
		// In ConnectedBody's local frame (rotated, not scaled), or world space without one. Ignored while
		// AutoConfigureConnectedAnchor is on: the joint then pins the anchor where it is when the joint is built.
		Vec3 ConnectedAnchor{ 0.0f, 0.0f, 0.0f };
		bool AutoConfigureConnectedAnchor = true;
		// Off: the two jointed bodies pass through each other.
		bool CollideConnected = false;
	};

	// Glues body B to body A in their relative pose when the joint is built.
	struct FUNKE_API FixedJoint3DComponent : Joint3DBase {};

	// Body B turns around Axis through the anchor. Angles count from the pose the bodies had when the joint was built.
	struct FUNKE_API HingeJoint3DComponent : Joint3DBase {
		// In this entity's local frame.
		Vec3 Axis{ 0.0f, 1.0f, 0.0f };
		bool EnableLimit = false;
		float LowerAngle = -1.5707964f;   // radians, -pi..0
		float UpperAngle = 1.5707964f;    // radians, 0..pi
		bool EnableMotor = false;
		float MotorSpeed = 0.0f;          // radians per second of body B relative to A around Axis
		float MaxMotorTorque = 0.0f;      // N·m
	};

	// Keeps the anchors of body A and body B between MinDistance and MaxDistance apart: a rod when they are
	// equal, a rope when MinDistance is 0. The connected anchor is given, not pinned: Auto Connected Anchor
	// starts off, so with ConnectedAnchor (0, 0, 0) the joint holds body B's origin (or the world origin).
	struct FUNKE_API DistanceJoint3DComponent : Joint3DBase {
		DistanceJoint3DComponent() { AutoConfigureConnectedAnchor = false; }

		// Takes MaxDistance from the anchors' distance when the joint is built; MaxDistance is then ignored.
		bool AutoConfigureDistance = true;
		float MinDistance = 0.0f;         // meters
		float MaxDistance = 1.0f;         // meters
		// 0 Hz: hard limits. Above 0 the limits act as a spring.
		float SpringFrequency = 0.0f;     // Hz
		float SpringDamping = 0.0f;       // damping ratio, 1 = critical
	};

	enum class JointKind3D : int { Fixed = 0, Hinge = 1, Distance = 2 };

	// World position of a point given in an entity's local frame (rotation and translation, no scale).
	FUNKE_API Vec3 JointPointToWorld(const glm::mat4& entityWorld, const Vec3& localPoint);
	// World direction of an axis given in an entity's local frame; (0, 1, 0) for a zero axis.
	FUNKE_API Vec3 JointAxisToWorld(const glm::mat4& entityWorld, const Vec3& localAxis);
}

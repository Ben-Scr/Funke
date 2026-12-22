#pragma once
#include "Core/Export.hpp"
#include "Collections/Vec2.hpp"

namespace Funke {

	// Upright capsule moved by Jolt's CharacterVirtual in the fixed step (PhysicsWorld3D). Sizes are world
	// units: the entity's scale does not apply. The entity origin is the controller position; with the
	// default Center it sits at the feet. Only the position is driven, the rotation stays with scripts.
	struct FUNKE_API CharacterController3DComponent {
		float Radius = 0.4f;
		// End to end, caps included; at least 2 * Radius.
		float Height = 1.8f;
		// Capsule centre relative to the entity origin.
		Vec3 Center{ 0.0f, 0.9f, 0.0f };
		// Steepest walkable slope in degrees; steeper ground counts as a wall and is slid down.
		float MaxSlope = 45.0f;
		// Highest step walked up without jumping; also how far it snaps down to stay on descending ground.
		float StepHeight = 0.3f;
		// Gap kept to geometry so sweeps start outside it.
		float SkinWidth = 0.02f;
		// Multiplies the physics world's gravity.
		float GravityScale = 1.0f;
		// Renders between the last two fixed steps, like Rigidbody 3D Interpolate.
		bool Interpolate = true;
		// A solid capsule in the physics world: queries, triggers, dynamic bodies and other controllers meet it. Off, only
		// the controller itself notices what it touches.
		bool HasBody = false;
		// Largest force in newtons it pushes dynamic bodies with; 0 = they block it like walls.
		float PushStrength = 0.0f;

		// Runtime state, not serialized. Move/Jump write the inputs; the physics step writes the rest.
		Vec3 MoveVelocity{ 0.0f };
		float PendingJumpSpeed = 0.0f;
		bool IsGrounded = false;
		bool IsOnSteepGround = false;
		Vec3 Velocity{ 0.0f };
		Vec3 GroundNormal{ 0.0f };
	};

}

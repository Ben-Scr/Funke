#include "pch.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Physics/Box2DWorld.hpp"
#include "Physics/CompoundMass2D.hpp"
#include "Physics/PhysicsSystem2D.hpp"
#include "Physics/CollisionDispatcher.hpp"

namespace Funke {
	// Guard against stale b2BodyId: a sibling Destroy() can zero its own id leaving this one dangling (audit H15).
	#define FNK_RB_GUARD() do { if (!IsValid()) return; } while (0)

	namespace {
		// Box2D also damps kinematic bodies, so a velocity set from script would decay. Kinematic bodies
		// get zero damping in the solver; the authored values stay on the component for Dynamic.
		void ApplyDamping(b2BodyId bodyId, BodyType type, float linear, float angular) {
			const bool kinematic = type == BodyType::Kinematic;
			b2Body_SetLinearDamping(bodyId, kinematic ? 0.0f : linear);
			b2Body_SetAngularDamping(bodyId, kinematic ? 0.0f : angular);
		}
	}

	void Rigidbody2DComponent::SetBodyType(BodyType bodyType) {
		m_BodyType = bodyType;
		FNK_RB_GUARD();
		switch (bodyType) {
		case BodyType::Static:
			b2Body_SetType(m_BodyId, b2_staticBody);
			break;
		case BodyType::Kinematic:
			b2Body_SetType(m_BodyId, b2_kinematicBody);
			break;
		case BodyType::Dynamic:
			b2Body_SetType(m_BodyId, b2_dynamicBody);
			break;
		}
		ApplyDamping(m_BodyId, m_BodyType, m_LinearDamping, m_AngularDamping);
	}

	BodyType Rigidbody2DComponent::GetBodyType() const {
		if (!IsValid()) return m_BodyType;
		switch (b2Body_GetType(m_BodyId)) {
		case b2_staticBody:
			return BodyType::Static;
			break;
		case b2_kinematicBody:
			return BodyType::Kinematic;
			break;
		case b2_dynamicBody:
			return BodyType::Dynamic;
		default:
			return BodyType::Static; // ERROR
		}
	}

	bool Rigidbody2DComponent::IsAwake() const {
		if (!IsValid()) return false;
		return b2Body_IsAwake(m_BodyId);
	}

	// Velocity is runtime physics state, not a serialized field, so it is NOT
	// logical-first: on a body-less component (prefab edit) it stays at zero rather
	// than presenting an editable value the save would silently drop.
	void Rigidbody2DComponent::SetVelocity(const Vec2& velocity) {
		FNK_RB_GUARD();
		b2Body_SetLinearVelocity(m_BodyId, b2Vec2(velocity.x, velocity.y));
	}
	Vec2 Rigidbody2DComponent::GetVelocity() const {
		if (!IsValid()) return Vec2{ 0.0f, 0.0f };
		b2Vec2 b2v = b2Body_GetLinearVelocity(m_BodyId);
		return Vec2{ b2v.x, b2v.y };
	}

	void Rigidbody2DComponent::SetAngularVelocity(float velocity) {
		FNK_RB_GUARD();
		b2Body_SetAngularVelocity(m_BodyId, velocity);
	}
	float Rigidbody2DComponent::GetAngularVelocity() const {
		if (!IsValid()) return 0.0f;
		return b2Body_GetAngularVelocity(m_BodyId);
	}

	void Rigidbody2DComponent::SetGravityScale(float gravityScale) {
		m_GravityScale = gravityScale;
		FNK_RB_GUARD();
		b2Body_SetGravityScale(m_BodyId, gravityScale);
	}
	float Rigidbody2DComponent::GetGravityScale() const {
		if (!IsValid()) return m_GravityScale;
		return b2Body_GetGravityScale(m_BodyId);
	}

	void Rigidbody2DComponent::SetMass(float mass) {
		m_Mass = mass;
		m_MassOverridden = true; // explicit intent: pin mass, don't let shape attach recompute it
		ApplyMassFromState();
	}

	void Rigidbody2DComponent::ResetMass() {
		m_Mass = 1.0f;
		m_MassOverridden = false;
		FNK_RB_GUARD();
		b2Body_ApplyMassFromShapes(m_BodyId);
	}

	void Rigidbody2DComponent::ApplyMassFromState() {
		if (!m_MassOverridden) return; // auto mass: leave Box2D's density*area result in place
		FNK_RB_GUARD();
		if (DeferCompoundMassOverride2D(m_BodyId)) return;
		auto massData = b2Body_GetMassData(m_BodyId);
		const float previousMass = massData.mass;
		const float newMass = m_Mass > 0.0f ? m_Mass : 0.0f;
		if (previousMass > 0.0f) {
			massData.rotationalInertia *= newMass / previousMass;
		}
		else {
			// Zero-mass promotion: don't touch rotationalInertia — Box2D recomputes it from shapes.
		}
		massData.mass = newMass;
		b2Body_SetMassData(m_BodyId, massData);
	}
	float Rigidbody2DComponent::GetMass() const {
		if (!IsValid()) return m_Mass;
		return b2Body_GetMass(m_BodyId);
	}

	void Rigidbody2DComponent::RestoreBodyFromState() {
		FNK_RB_GUARD();
		// Members hold the byte-restored values; the construct hook created the body with defaults
		// (and already honored m_BodyType), so push the rest into the live body. Re-assert the type
		// too for coherence — it's a no-op when already correct.
		SetBodyType(m_BodyType);
		SetGravityScale(m_GravityScale);
		SetFreezePositionX(m_FreezeX);
		SetFreezePositionY(m_FreezeY);
		SetFreezeRotation(m_FreezeRot);
		SetLinearDrag(m_LinearDamping);
		SetAngularDrag(m_AngularDamping);
		SetBullet(m_Bullet);
		ApplyMassFromState();
	}

	void Rigidbody2DComponent::SetLinearDrag(float value) {
		m_LinearDamping = std::max(value, 0.0f);
		FNK_RB_GUARD();
		ApplyDamping(m_BodyId, GetBodyType(), m_LinearDamping, m_AngularDamping);
	}
	void Rigidbody2DComponent::SetAngularDrag(float value) {
		m_AngularDamping = std::max(value, 0.0f);
		FNK_RB_GUARD();
		ApplyDamping(m_BodyId, GetBodyType(), m_LinearDamping, m_AngularDamping);
	}
	// The authored values, not the solver's: kinematic bodies run undamped (ApplyDamping).
	float Rigidbody2DComponent::GetLinearDrag() const { return m_LinearDamping; }
	float Rigidbody2DComponent::GetAngularDrag() const { return m_AngularDamping; }
	void Rigidbody2DComponent::SetBullet(bool bullet) {
		m_Bullet = bullet;
		FNK_RB_GUARD();
		b2Body_SetBullet(m_BodyId, bullet);
	}
	bool Rigidbody2DComponent::IsBullet() const {
		return IsValid() ? b2Body_IsBullet(m_BodyId) : m_Bullet;
	}

	float Rigidbody2DComponent::GetInertia() const {
		return IsValid() ? b2Body_GetRotationalInertia(m_BodyId) : 0.0f;
	}
	Vec2 Rigidbody2DComponent::GetLocalCenterOfMass() const {
		if (!IsValid()) return Vec2{ 0.0f, 0.0f };
		const b2Vec2 c = b2Body_GetLocalCenterOfMass(m_BodyId);
		return Vec2{ c.x, c.y };
	}
	Vec2 Rigidbody2DComponent::GetWorldCenterOfMass() const {
		if (!IsValid()) return Vec2{ 0.0f, 0.0f };
		const b2Vec2 c = b2Body_GetWorldCenterOfMass(m_BodyId);
		return Vec2{ c.x, c.y };
	}
	void Rigidbody2DComponent::ApplyForceAtPoint(const Vec2& force, const Vec2& worldPoint, bool wake) {
		FNK_RB_GUARD();
		b2Body_ApplyForce(m_BodyId, b2Vec2{ force.x, force.y }, b2Vec2{ worldPoint.x, worldPoint.y }, wake);
	}
	void Rigidbody2DComponent::ApplyImpulseAtPoint(const Vec2& impulse, const Vec2& worldPoint, bool wake) {
		FNK_RB_GUARD();
		b2Body_ApplyLinearImpulse(m_BodyId, b2Vec2{ impulse.x, impulse.y }, b2Vec2{ worldPoint.x, worldPoint.y }, wake);
	}
	void Rigidbody2DComponent::ApplyTorque(float torque, bool wake) {
		FNK_RB_GUARD();
		b2Body_ApplyTorque(m_BodyId, torque, wake);
	}
	void Rigidbody2DComponent::ApplyAngularImpulse(float impulse, bool wake) {
		FNK_RB_GUARD();
		b2Body_ApplyAngularImpulse(m_BodyId, impulse, wake);
	}

	void Rigidbody2DComponent::SetRotation(float radians) {
		m_ResetInterpolation = true;
		FNK_RB_GUARD();
		// Standard b2Rot encoding (cos, sin) — see Transform2DComponent::GetB2Rotation
		// for the matching convention. Both sides of the boundary use the same
		// CCW-positive frame.
		b2Body_SetTransform(m_BodyId, b2Body_GetPosition(m_BodyId), b2Rot(std::cos(radians), std::sin(radians)));
	}
	void Rigidbody2DComponent::SetPosition(const Vec2& position) {
		m_ResetInterpolation = true;
		FNK_RB_GUARD();
		b2Body_SetTransform(m_BodyId, b2Vec2(position.x, position.y), b2Body_GetRotation(m_BodyId));
	}
	Vec2 Rigidbody2DComponent::GetPosition() const { b2Vec2 b2Pos = IsValid() ? b2Body_GetPosition(m_BodyId) : b2Vec2_zero; return { b2Pos.x, b2Pos.y }; }

	void Rigidbody2DComponent::SetTransform(const Transform2DComponent& tr) {
		m_ResetInterpolation = true;
		FNK_RB_GUARD();
		b2Body_SetTransform(m_BodyId, b2Vec2(tr.Position.x, tr.Position.y), tr.GetB2Rotation());
	}

	float Rigidbody2DComponent::GetRotation() const {
		if (!IsValid()) return 0.0f;
		return b2Rot_GetAngle(b2Body_GetRotation(m_BodyId));
	}

	void Rigidbody2DComponent::SetFreezePositionX(bool freeze) {
		m_FreezeX = freeze;
		FNK_RB_GUARD();
		b2MotionLocks locks = b2Body_GetMotionLocks(m_BodyId);
		locks.linearX = freeze;
		b2Body_SetMotionLocks(m_BodyId, locks);
	}
	void Rigidbody2DComponent::SetFreezePositionY(bool freeze) {
		m_FreezeY = freeze;
		FNK_RB_GUARD();
		b2MotionLocks locks = b2Body_GetMotionLocks(m_BodyId);
		locks.linearY = freeze;
		b2Body_SetMotionLocks(m_BodyId, locks);
	}
	void Rigidbody2DComponent::SetFreezeRotation(bool freeze) {
		m_FreezeRot = freeze;
		FNK_RB_GUARD();
		b2MotionLocks locks = b2Body_GetMotionLocks(m_BodyId);
		locks.angularZ = freeze;
		b2Body_SetMotionLocks(m_BodyId, locks);
	}
	bool Rigidbody2DComponent::GetFreezePositionX() const {
		if (!IsValid()) return m_FreezeX;
		return b2Body_GetMotionLocks(m_BodyId).linearX;
	}
	bool Rigidbody2DComponent::GetFreezePositionY() const {
		if (!IsValid()) return m_FreezeY;
		return b2Body_GetMotionLocks(m_BodyId).linearY;
	}
	bool Rigidbody2DComponent::GetFreezeRotation() const {
		if (!IsValid()) return m_FreezeRot;
		return b2Body_GetMotionLocks(m_BodyId).angularZ;
	}

	void Rigidbody2DComponent::SetEnabled(bool enabled) {
		FNK_RB_GUARD();
		if (enabled)
			b2Body_Enable(m_BodyId);
		else
			b2Body_Disable(m_BodyId);
	}

	b2BodyId Rigidbody2DComponent::GetBodyHandle() const {
		if (IsValid())
		{
			return m_BodyId;
		}
		return b2_nullBodyId;
	}

	bool Rigidbody2DComponent::IsValid() const {
		if (!b2Body_IsValid(m_BodyId)) {
			return false;
		}

		return true;
	}

	void Rigidbody2DComponent::Destroy() {
		if (IsValid()) {
			// Unregister shapes before body destroy: Box2D recycles ids, so stale b2ShapeIds would fire callbacks on wrong entities.
			if (PhysicsSystem2D::IsInitialized()) {
				constexpr int kInlineShapes = 8;
				b2ShapeId stack[kInlineShapes];
				const int count = b2Body_GetShapeCount(m_BodyId);
				auto& dispatcher = PhysicsSystem2D::GetMainPhysicsWorld().GetDispatcher();
				if (count <= kInlineShapes) {
					b2Body_GetShapes(m_BodyId, stack, count);
					for (int i = 0; i < count; ++i) dispatcher.UnregisterShape(stack[i]);
				} else {
					std::vector<b2ShapeId> heap(static_cast<size_t>(count));
					b2Body_GetShapes(m_BodyId, heap.data(), count);
					for (int i = 0; i < count; ++i) dispatcher.UnregisterShape(heap[i]);
				}
			}
			if (PhysicsSystem2D::IsInitialized()) {
				PhysicsSystem2D::GetMainPhysicsWorld().UnregisterBodyBinding(m_BodyId);
			}
			b2DestroyBody(m_BodyId);
		}

		m_BodyId = b2_nullBodyId;
	}
}

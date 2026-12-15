#include "pch.hpp"
#include "Components/Physics/Joint2DComponents.hpp"

#include <box2d/box2d.h>

namespace Funke {
	bool Joint2DBase::IsCreated() const {
		return b2Joint_IsValid(m_JointId);
	}

	Vec2 Joint2DBase::GetReactionForce() const {
		if (!b2Joint_IsValid(m_JointId)) return Vec2{ 0.0f, 0.0f };
		const b2Vec2 f = b2Joint_GetConstraintForce(m_JointId);
		return Vec2{ f.x, f.y };
	}

	float Joint2DBase::GetReactionTorque() const {
		return b2Joint_IsValid(m_JointId) ? b2Joint_GetConstraintTorque(m_JointId) : 0.0f;
	}

	void Joint2DBase::DestroyJoint() {
		if (b2Joint_IsValid(m_JointId)) {
			b2DestroyJoint(m_JointId, true);
		}
		m_JointId = b2_nullJointId;
		m_BodyA = b2_nullBodyId;
		m_BodyB = b2_nullBodyId;
		m_BuiltRevision = 0;
	}

	void RevoluteJoint2DComponent::ApplyLive() {
		if (!b2Joint_IsValid(m_JointId)) return;
		b2RevoluteJoint_SetLimits(m_JointId, std::min(LowerAngle, UpperAngle), std::max(LowerAngle, UpperAngle));
		b2RevoluteJoint_EnableLimit(m_JointId, EnableLimit);
		b2RevoluteJoint_SetMaxMotorTorque(m_JointId, std::max(MaxMotorTorque, 0.0f));
		b2RevoluteJoint_SetMotorSpeed(m_JointId, MotorSpeed);
		b2RevoluteJoint_EnableMotor(m_JointId, EnableMotor);
		b2RevoluteJoint_SetSpringHertz(m_JointId, std::max(SpringHertz, 0.0f));
		b2RevoluteJoint_SetSpringDampingRatio(m_JointId, std::max(SpringDampingRatio, 0.0f));
		b2RevoluteJoint_EnableSpring(m_JointId, EnableSpring);
		b2Joint_WakeBodies(m_JointId);
	}

	float RevoluteJoint2DComponent::GetJointAngle() const {
		return b2Joint_IsValid(m_JointId) ? b2RevoluteJoint_GetAngle(m_JointId) : 0.0f;
	}

	float RevoluteJoint2DComponent::GetJointSpeed() const {
		if (!b2Joint_IsValid(m_JointId)) return 0.0f;
		return b2Body_GetAngularVelocity(b2Joint_GetBodyB(m_JointId)) - b2Body_GetAngularVelocity(b2Joint_GetBodyA(m_JointId));
	}

	float RevoluteJoint2DComponent::GetMotorTorque() const {
		return b2Joint_IsValid(m_JointId) ? b2RevoluteJoint_GetMotorTorque(m_JointId) : 0.0f;
	}

	void PrismaticJoint2DComponent::ApplyLive() {
		if (!b2Joint_IsValid(m_JointId)) return;
		b2PrismaticJoint_SetLimits(m_JointId, std::min(LowerTranslation, UpperTranslation), std::max(LowerTranslation, UpperTranslation));
		b2PrismaticJoint_EnableLimit(m_JointId, EnableLimit);
		b2PrismaticJoint_SetMaxMotorForce(m_JointId, std::max(MaxMotorForce, 0.0f));
		b2PrismaticJoint_SetMotorSpeed(m_JointId, MotorSpeed);
		b2PrismaticJoint_EnableMotor(m_JointId, EnableMotor);
		b2PrismaticJoint_SetSpringHertz(m_JointId, std::max(SpringHertz, 0.0f));
		b2PrismaticJoint_SetSpringDampingRatio(m_JointId, std::max(SpringDampingRatio, 0.0f));
		b2PrismaticJoint_EnableSpring(m_JointId, EnableSpring);
		b2Joint_WakeBodies(m_JointId);
	}

	float PrismaticJoint2DComponent::GetJointTranslation() const {
		return b2Joint_IsValid(m_JointId) ? b2PrismaticJoint_GetTranslation(m_JointId) : 0.0f;
	}

	float PrismaticJoint2DComponent::GetJointSpeed() const {
		return b2Joint_IsValid(m_JointId) ? b2PrismaticJoint_GetSpeed(m_JointId) : 0.0f;
	}

	float PrismaticJoint2DComponent::GetMotorForce() const {
		return b2Joint_IsValid(m_JointId) ? b2PrismaticJoint_GetMotorForce(m_JointId) : 0.0f;
	}

	void WeldJoint2DComponent::ApplyLive() {
		if (!b2Joint_IsValid(m_JointId)) return;
		b2WeldJoint_SetLinearHertz(m_JointId, std::max(LinearHertz, 0.0f));
		b2WeldJoint_SetAngularHertz(m_JointId, std::max(AngularHertz, 0.0f));
		b2WeldJoint_SetLinearDampingRatio(m_JointId, std::max(LinearDampingRatio, 0.0f));
		b2WeldJoint_SetAngularDampingRatio(m_JointId, std::max(AngularDampingRatio, 0.0f));
		b2Joint_WakeBodies(m_JointId);
	}

	void DistanceJoint2DComponent::ApplyLive() {
		if (!b2Joint_IsValid(m_JointId)) return;
		// An auto-configured joint keeps the length it measured when it was built.
		if (!AutoConfigureLength) b2DistanceJoint_SetLength(m_JointId, Length);
		b2DistanceJoint_EnableSpring(m_JointId, EnableSpring);
		b2DistanceJoint_SetSpringHertz(m_JointId, std::max(SpringHertz, 0.0f));
		b2DistanceJoint_SetSpringDampingRatio(m_JointId, std::max(SpringDampingRatio, 0.0f));
		b2DistanceJoint_SetLengthRange(m_JointId, std::min(MinLength, MaxLength), std::max(MinLength, MaxLength));
		b2DistanceJoint_EnableLimit(m_JointId, EnableLimit);
		b2DistanceJoint_SetMaxMotorForce(m_JointId, std::max(MaxMotorForce, 0.0f));
		b2DistanceJoint_SetMotorSpeed(m_JointId, MotorSpeed);
		b2DistanceJoint_EnableMotor(m_JointId, EnableMotor);
		b2Joint_WakeBodies(m_JointId);
	}

	float DistanceJoint2DComponent::GetCurrentLength() const {
		return b2Joint_IsValid(m_JointId) ? b2DistanceJoint_GetCurrentLength(m_JointId) : 0.0f;
	}

	float DistanceJoint2DComponent::GetRestLength() const {
		return b2Joint_IsValid(m_JointId) ? b2DistanceJoint_GetLength(m_JointId) : 0.0f;
	}

	float DistanceJoint2DComponent::GetMotorForce() const {
		return b2Joint_IsValid(m_JointId) ? b2DistanceJoint_GetMotorForce(m_JointId) : 0.0f;
	}

	void WheelJoint2DComponent::ApplyLive() {
		if (!b2Joint_IsValid(m_JointId)) return;
		b2WheelJoint_SetLimits(m_JointId, std::min(LowerTranslation, UpperTranslation), std::max(LowerTranslation, UpperTranslation));
		b2WheelJoint_EnableLimit(m_JointId, EnableLimit);
		b2WheelJoint_SetMaxMotorTorque(m_JointId, std::max(MaxMotorTorque, 0.0f));
		b2WheelJoint_SetMotorSpeed(m_JointId, MotorSpeed);
		b2WheelJoint_EnableMotor(m_JointId, EnableMotor);
		b2WheelJoint_SetSpringHertz(m_JointId, std::max(SpringHertz, 0.0f));
		b2WheelJoint_SetSpringDampingRatio(m_JointId, std::max(SpringDampingRatio, 0.0f));
		b2WheelJoint_EnableSpring(m_JointId, EnableSpring);
		b2Joint_WakeBodies(m_JointId);
	}

	float WheelJoint2DComponent::GetJointTranslation() const {
		if (!b2Joint_IsValid(m_JointId)) return 0.0f;
		// Box2D has no getter for it: project the anchor separation on the axis, as the solver does.
		const b2Transform frameA = b2MulTransforms(b2Body_GetTransform(b2Joint_GetBodyA(m_JointId)), b2Joint_GetLocalFrameA(m_JointId));
		const b2Transform frameB = b2MulTransforms(b2Body_GetTransform(b2Joint_GetBodyB(m_JointId)), b2Joint_GetLocalFrameB(m_JointId));
		return b2Dot(b2Sub(frameB.p, frameA.p), b2RotateVector(frameA.q, b2Vec2{ 1.0f, 0.0f }));
	}

	float WheelJoint2DComponent::GetJointAngularSpeed() const {
		if (!b2Joint_IsValid(m_JointId)) return 0.0f;
		return b2Body_GetAngularVelocity(b2Joint_GetBodyB(m_JointId)) - b2Body_GetAngularVelocity(b2Joint_GetBodyA(m_JointId));
	}

	float WheelJoint2DComponent::GetMotorTorque() const {
		return b2Joint_IsValid(m_JointId) ? b2WheelJoint_GetMotorTorque(m_JointId) : 0.0f;
	}
}

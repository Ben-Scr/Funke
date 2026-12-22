#include "pch.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics3D/PhysicsWorld3DInternal.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <ranges>

namespace Funke {
	using namespace PhysicsWorldDetail;

	namespace {
		uint64_t JointKey(EntityHandle entity, JointKind3D kind) {
			return (static_cast<uint64_t>(entt::to_integral(entity)) << 2) | static_cast<uint64_t>(kind);
		}
	}

	void PhysicsWorld3D::Impl::ReleaseJoint(JointRecord& joint) {
		if (joint.Constraint) {
			System.RemoveConstraint(joint.Constraint);
			joint.Constraint = nullptr;
			JointPairsDirty = true;
			// Jolt remembers a pair at rest as not touching while the joint suppressed its contact.
			for (const JPH::BodyID id : { joint.BodyA, joint.BodyB }) {
				if (Shared->Exists(id)) System.GetBodyInterface().InvalidateContactCache(id);
			}
		}
		joint.BodyA = JPH::BodyID();
		joint.BodyB = JPH::BodyID();
		joint.LiveValid = false;
	}

	void PhysicsWorld3D::Impl::WakeJoint(const JointRecord& joint) {
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		for (const JPH::BodyID id : { joint.BodyA, joint.BodyB }) {
			if (id.IsInvalid()) continue;
			if (Shared->IsMoving(id)) bodies.ActivateBody(id);
		}
	}

	// A world point given against `ownerWorld` (the body owner's Transform3D), moved onto the body's live pose:
	// an interpolated Transform3D may trail the body by a fraction of a step.
	JPH::RVec3 PhysicsWorld3D::Impl::OnLiveBody(const glm::mat4& ownerWorld, JPH::BodyID body, const Vec3& worldPoint) const {
		const Pose pose = DecomposePose(ownerWorld);
		const Vec3 local = glm::inverse(pose.Rotation) * (worldPoint - pose.Position);
		JPH::RVec3 position;
		JPH::Quat rotation;
		System.GetBodyInterface().GetPositionAndRotation(body, position, rotation);
		return position + rotation * ToJolt(local);
	}

	JPH::Vec3 PhysicsWorld3D::Impl::AxisOnLiveBody(const glm::mat4& ownerWorld, JPH::BodyID body, const Vec3& worldAxis) const {
		const Vec3 local = glm::inverse(DecomposePose(ownerWorld).Rotation) * worldAxis;
		return (System.GetBodyInterface().GetRotation(body) * ToJolt(local)).Normalized();
	}

	// 0 when both bodies are usable, else a diagnostic code (see ReportJointProblem).
	int PhysicsWorld3D::Impl::ResolveJointBodies(const entt::registry& registry, EntityHandle entity, const Joint3DBase& joint, JointBodies& out) const {
		out.OwnerA = FindOwner(registry, entity);
		out.A = FindRecord(out.OwnerA);
		if (!out.A) return 1;
		if (joint.ConnectedBody == entt::null) return 0;
		if (!registry.valid(joint.ConnectedBody)) return 2;
		if (!registry.all_of<Transform3DComponent>(joint.ConnectedBody) || !IsEnabled(registry, joint.ConnectedBody)) return 3;
		out.OwnerB = FindOwner(registry, joint.ConnectedBody);
		out.B = FindRecord(out.OwnerB);
		if (!out.B) return 3;
		if (out.B->Id == out.A->Id) return 4;
		return 0;
	}

	const char* PhysicsWorld3D::Impl::JointKindName(JointKind3D kind) {
		switch (kind) {
		case JointKind3D::Fixed: return "Fixed Joint 3D";
		case JointKind3D::Hinge: return "Hinge Joint 3D";
		case JointKind3D::Distance: return "Distance Joint 3D";
		}
		return "Joint 3D";
	}

	void PhysicsWorld3D::Impl::ReportJointProblem(JointRecord& record, EntityHandle entity, JointKind3D kind, int code) {
		if (record.Diagnostic == code) return;
		record.Diagnostic = code;
		const uint32_t id = static_cast<uint32_t>(entt::to_integral(entity));
		switch (code) {
		case 1:
			FNK_CORE_WARN_TAG("Physics3D", "{} on entity {}: the entity has no physics body (add a Rigidbody 3D or a 3D collider); the joint is inactive", JointKindName(kind), id);
			break;
		case 2:
			FNK_CORE_WARN_TAG("Physics3D", "{} on entity {}: Connected Body no longer exists; the joint is inactive", JointKindName(kind), id);
			break;
		case 3:
			FNK_CORE_WARN_TAG("Physics3D", "{} on entity {}: Connected Body is disabled or has no physics body; the joint is inactive", JointKindName(kind), id);
			break;
		case 4:
			FNK_CORE_WARN_TAG("Physics3D", "{} on entity {}: Connected Body belongs to the same physics body; the joint is inactive", JointKindName(kind), id);
			break;
		default: break;
		}
	}

	bool PhysicsWorld3D::Impl::SameStructure(const JointRecord& r, const Joint3DBase& j) const {
		return r.Connected == j.ConnectedBody && r.Anchor == j.Anchor && r.ConnectedAnchor == j.ConnectedAnchor
			&& r.AutoAnchor == j.AutoConfigureConnectedAnchor && r.Collide == j.CollideConnected;
	}

	void PhysicsWorld3D::Impl::StoreStructure(JointRecord& r, const Joint3DBase& j) {
		r.Connected = j.ConnectedBody;
		r.Anchor = j.Anchor;
		r.ConnectedAnchor = j.ConnectedAnchor;
		r.AutoAnchor = j.AutoConfigureConnectedAnchor;
		r.Collide = j.CollideConnected;
	}

	void PhysicsWorld3D::Impl::HingeLimits(const HingeJoint3DComponent& j, float& lower, float& upper) {
		constexpr float k_Pi = 3.14159265358979f;
		lower = -k_Pi;
		upper = k_Pi;
		if (!j.EnableLimit) return;
		lower = std::clamp(std::min(j.LowerAngle, j.UpperAngle), -k_Pi, 0.0f);
		upper = std::clamp(std::max(j.LowerAngle, j.UpperAngle), 0.0f, k_Pi);
	}

	void PhysicsWorld3D::Impl::DistanceRange(const DistanceJoint3DComponent& j, float measured, float& minDistance, float& maxDistance) {
		maxDistance = std::max(j.AutoConfigureDistance ? measured : j.MaxDistance, 0.0f);
		minDistance = std::clamp(j.MinDistance, 0.0f, maxDistance);
	}

	void PhysicsWorld3D::Impl::ApplyLive(JointRecord& r, const HingeJoint3DComponent& j) {
		float lower, upper;
		HingeLimits(j, lower, upper);
		const float torque = std::max(j.MaxMotorTorque, 0.0f);
		if (r.LiveValid && r.EnableLimit == j.EnableLimit && r.Lower == lower && r.Upper == upper
			&& r.EnableMotor == j.EnableMotor && r.MotorSpeed == j.MotorSpeed && r.MaxMotorTorque == torque) return;
		auto* hinge = static_cast<JPH::HingeConstraint*>(r.Constraint.GetPtr());
		hinge->SetLimits(lower, upper);
		hinge->GetMotorSettings().SetTorqueLimit(torque);
		hinge->SetTargetAngularVelocity(j.MotorSpeed);
		hinge->SetMotorState(j.EnableMotor ? JPH::EMotorState::Velocity : JPH::EMotorState::Off);
		r.LiveValid = true;
		r.EnableLimit = j.EnableLimit;
		r.Lower = lower;
		r.Upper = upper;
		r.EnableMotor = j.EnableMotor;
		r.MotorSpeed = j.MotorSpeed;
		r.MaxMotorTorque = torque;
		WakeJoint(r);
	}

	void PhysicsWorld3D::Impl::ApplyLive(JointRecord& r, const DistanceJoint3DComponent& j) {
		float minDistance, maxDistance;
		DistanceRange(j, r.MeasuredDistance, minDistance, maxDistance);
		const float frequency = std::max(j.SpringFrequency, 0.0f);
		const float damping = std::max(j.SpringDamping, 0.0f);
		if (r.LiveValid && r.MinDistance == minDistance && r.MaxDistance == maxDistance
			&& r.SpringFrequency == frequency && r.SpringDamping == damping) return;
		auto* distance = static_cast<JPH::DistanceConstraint*>(r.Constraint.GetPtr());
		distance->SetDistance(minDistance, maxDistance);
		distance->SetLimitsSpringSettings(JPH::SpringSettings(JPH::ESpringMode::FrequencyAndDamping, frequency, damping));
		r.LiveValid = true;
		r.MinDistance = minDistance;
		r.MaxDistance = maxDistance;
		r.SpringFrequency = frequency;
		r.SpringDamping = damping;
		WakeJoint(r);
	}

	void PhysicsWorld3D::Impl::ApplyLive(JointRecord&, const FixedJoint3DComponent&) {}

	template <typename T>
	void PhysicsWorld3D::Impl::SyncJointType(entt::registry& registry, JointKind3D kind) {
		for (auto [entity, joint, transform] : registry.view<T, Transform3DComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>).each()) {
			JointRecord& record = Joints[JointKey(entity, kind)];
			record.Stamp = JointStamp;

			JointBodies bodies;
			if (const int problem = ResolveJointBodies(registry, entity, joint, bodies)) {
				ReleaseJoint(record);
				ReportJointProblem(record, entity, kind, problem);
				continue;
			}
			record.Diagnostic = 0;

			bool same = record.Constraint && record.BodyA == bodies.A->Id
				&& record.BodyB == (bodies.B ? bodies.B->Id : JPH::BodyID()) && SameStructure(record, joint);
			if constexpr (std::is_same_v<T, HingeJoint3DComponent>) same = same && record.Axis == joint.Axis;
			if constexpr (std::is_same_v<T, DistanceJoint3DComponent>) same = same && record.AutoDistance == joint.AutoConfigureDistance;
			if (same) {
				ApplyLive(record, joint);
				continue;
			}

			ReleaseJoint(record);
			const glm::mat4& ownerWorldA = registry.get<Transform3DComponent>(bodies.OwnerA).WorldMatrix;
			const Vec3 anchorWorld = JointPointToWorld(transform.WorldMatrix, joint.Anchor);
			const JPH::RVec3 pointA = OnLiveBody(ownerWorldA, bodies.A->Id, anchorWorld);
			JPH::RVec3 pointB = pointA;
			if (!joint.AutoConfigureConnectedAnchor) {
				if (bodies.B) {
					const glm::mat4& connectedWorld = registry.get<Transform3DComponent>(joint.ConnectedBody).WorldMatrix;
					const glm::mat4& ownerWorldB = registry.get<Transform3DComponent>(bodies.OwnerB).WorldMatrix;
					pointB = OnLiveBody(ownerWorldB, bodies.B->Id, JointPointToWorld(connectedWorld, joint.ConnectedAnchor));
				}
				else {
					pointB = JPH::RVec3(ToJolt(joint.ConnectedAnchor));
				}
			}

			JPH::Ref<JPH::TwoBodyConstraintSettings> settings;
			if constexpr (std::is_same_v<T, FixedJoint3DComponent>) {
				// Equal world axes on both sides keep the current relative rotation.
				auto fixed = new JPH::FixedConstraintSettings();
				fixed->mSpace = JPH::EConstraintSpace::WorldSpace;
				fixed->mPoint1 = pointA;
				fixed->mPoint2 = pointB;
				settings = fixed;
			}
			else if constexpr (std::is_same_v<T, HingeJoint3DComponent>) {
				const JPH::Vec3 axis = AxisOnLiveBody(ownerWorldA, bodies.A->Id, JointAxisToWorld(transform.WorldMatrix, joint.Axis));
				auto hinge = new JPH::HingeConstraintSettings();
				hinge->mSpace = JPH::EConstraintSpace::WorldSpace;
				hinge->mPoint1 = pointA;
				hinge->mPoint2 = pointB;
				hinge->mHingeAxis1 = hinge->mHingeAxis2 = axis;
				hinge->mNormalAxis1 = hinge->mNormalAxis2 = axis.GetNormalizedPerpendicular();
				HingeLimits(joint, hinge->mLimitsMin, hinge->mLimitsMax);
				settings = hinge;
			}
			else {
				record.MeasuredDistance = static_cast<float>((pointB - pointA).Length());
				float minDistance, maxDistance;
				DistanceRange(joint, record.MeasuredDistance, minDistance, maxDistance);
				auto distance = new JPH::DistanceConstraintSettings();
				distance->mSpace = JPH::EConstraintSpace::WorldSpace;
				distance->mPoint1 = pointA;
				distance->mPoint2 = pointB;
				distance->mMinDistance = minDistance;
				distance->mMaxDistance = maxDistance;
				settings = distance;
			}

			const JPH::BodyID idB = bodies.B ? bodies.B->Id : JPH::BodyID();
			JPH::TwoBodyConstraint* constraint = System.GetBodyInterface().CreateConstraint(settings, bodies.A->Id, idB);
			if (!constraint) continue;
			record.Constraint = constraint;
			System.AddConstraint(constraint);
			record.BodyA = bodies.A->Id;
			record.BodyB = idB;
			StoreStructure(record, joint);
			if constexpr (std::is_same_v<T, HingeJoint3DComponent>) record.Axis = joint.Axis;
			if constexpr (std::is_same_v<T, DistanceJoint3DComponent>) record.AutoDistance = joint.AutoConfigureDistance;
			JointPairsDirty = true;
			ApplyLive(record, joint);
			WakeJoint(record);
			if (!idB.IsInvalid() && !joint.CollideConnected) {
				// Drop contacts the two bodies already cached so the filter applies at once.
				System.GetBodyInterface().InvalidateContactCache(bodies.A->Id);
				System.GetBodyInterface().InvalidateContactCache(idB);
			}
		}
	}

	void PhysicsWorld3D::Impl::SyncJoints(entt::registry& registry) {
		++JointStamp;
		if (!Joints.empty() || !registry.view<FixedJoint3DComponent>().empty() || !registry.view<HingeJoint3DComponent>().empty()
			|| !registry.view<DistanceJoint3DComponent>().empty()) {
			SyncJointType<FixedJoint3DComponent>(registry, JointKind3D::Fixed);
			SyncJointType<HingeJoint3DComponent>(registry, JointKind3D::Hinge);
			SyncJointType<DistanceJoint3DComponent>(registry, JointKind3D::Distance);
		}
		// Removed components, destroyed or disabled entities.
		for (auto it = Joints.begin(); it != Joints.end();) {
			if (it->second.Stamp == JointStamp) {
				++it;
				continue;
			}
			ReleaseJoint(it->second);
			it = Joints.erase(it);
		}
		if (!JointPairsDirty) return;
		JointPairsDirty = false;
		// A joint and both its bodies live in one scene, so no other world lists the same pair.
		for (uint64_t pair : NoCollidePairs) Shared->NoCollidePairs.erase(pair);
		NoCollidePairs.clear();
		for (const JointRecord& joint : Joints | std::views::values) {
			if (joint.Constraint && !joint.Collide && !joint.BodyB.IsInvalid()) NoCollidePairs.push_back(SortedPairKey(joint.BodyA, joint.BodyB));
		}
		Shared->NoCollidePairs.insert(NoCollidePairs.begin(), NoCollidePairs.end());
	}

	const PhysicsWorld3D::Impl::JointRecord* PhysicsWorld3D::Impl::FindJoint(EntityHandle entity, JointKind3D kind) const {
		const auto it = Joints.find(JointKey(entity, kind));
		return it == Joints.end() || !it->second.Constraint ? nullptr : &it->second;
	}

	size_t PhysicsWorld3D::GetJointCount() const {
		size_t count = 0;
		for (const auto& joint : m_Impl->Joints | std::views::values) count += joint.Constraint ? 1 : 0;
		return count;
	}

	bool PhysicsWorld3D::GetJointState(EntityHandle entity, JointKind3D kind, JointState3D& out) const {
		out = {};
		const Impl::JointRecord* record = m_Impl->FindJoint(entity, kind);
		if (!record) return false;
		out.Created = true;
		const JPH::TwoBodyConstraint& constraint = *record->Constraint;
		const JPH::Body& bodyA = *constraint.GetBody1();
		const JPH::Body& bodyB = *constraint.GetBody2();
		const JPH::RVec3 pointA = bodyA.GetCenterOfMassTransform() * constraint.GetConstraintToBody1Matrix().GetTranslation();
		const JPH::RVec3 pointB = bodyB.GetCenterOfMassTransform() * constraint.GetConstraintToBody2Matrix().GetTranslation();
		// Jolt applies +lambda to body 2 (B) and -lambda to body 1 (A); report what acts on A.
		const float invDt = m_Impl->Shared->LastSubStepDt > 0.0f ? 1.0f / m_Impl->Shared->LastSubStepDt : 0.0f;
		switch (kind) {
		case JointKind3D::Fixed: {
			const auto& fixed = static_cast<const JPH::FixedConstraint&>(constraint);
			out.ReactionForce = -FromJolt(fixed.GetTotalLambdaPosition() * invDt);
			out.ReactionTorque = -FromJolt(fixed.GetTotalLambdaRotation() * invDt);
			break;
		}
		case JointKind3D::Hinge: {
			const auto& hinge = static_cast<const JPH::HingeConstraint&>(constraint);
			out.ReactionForce = -FromJolt(hinge.GetTotalLambdaPosition() * invDt);
			out.Angle = hinge.GetCurrentAngle();
			const JPH::Vec3 axis = bodyA.GetRotation() * hinge.GetLocalSpaceHingeAxis1();
			out.AngularSpeed = (bodyB.GetAngularVelocity() - bodyA.GetAngularVelocity()).Dot(axis);
			out.MotorTorque = hinge.GetTotalLambdaMotor() * invDt;
			break;
		}
		case JointKind3D::Distance: {
			const auto& distance = static_cast<const JPH::DistanceConstraint&>(constraint);
			const JPH::Vec3 delta(pointB - pointA);
			const float length = delta.Length();
			out.CurrentDistance = length;
			if (length > 1e-6f) out.ReactionForce = -FromJolt(delta / length * (distance.GetTotalLambdaPosition() * invDt));
			break;
		}
		}
		out.AnchorA = FromJolt(JPH::Vec3(pointA));
		out.AnchorB = FromJolt(JPH::Vec3(pointB));
		return true;
	}
} // namespace Funke

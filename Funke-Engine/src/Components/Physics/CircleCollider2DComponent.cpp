#include <pch.hpp>
#include <Components/Physics/CircleCollider2DComponent.hpp>
#include <Components/Physics/Rigidbody2DComponent.hpp>
#include <Components/General/Transform2DComponent.hpp>

#include <Scene/Scene.hpp>

namespace Funke {
	namespace {
		const Transform2DComponent* TryGetTransform(const Scene& scene, EntityHandle entity, const char* context) {
			if (entity == entt::null || !scene.IsValid(entity) || !scene.HasComponent<Transform2DComponent>(entity)) {
				FNK_CORE_WARN_TAG("CircleCollider2D", "{} skipped because entity {} has no Transform2DComponent", context, static_cast<uint32_t>(entity));
				return nullptr;
			}

			return &scene.GetComponent<Transform2DComponent>(entity);
		}

		float ComputeWorldRadius(const Vec2& scale, float localRadius) {
			return localRadius * std::max(std::abs(scale.x), std::abs(scale.y));
		}
	}

	void CircleCollider2DComponent::SetRadius(float radius, const Scene& scene) {
		m_LocalRadius = radius;

		if (!b2Shape_IsValid(m_ShapeId)) return;
		const Transform2DComponent* tr = TryGetTransform(scene, m_EntityHandle, "SetRadius");
		if (!tr) return;

		ApplyCircle(*tr, this->GetCenter(), scene);
	}

	void CircleCollider2DComponent::ApplyCircle(const Transform2DComponent& tr, const Vec2& center, const Scene& scene) {
		const Vec2 scale = GetShapeScale(tr);
		b2Circle circle{ ToBodyFrame(center), ComputeWorldRadius(scale, m_LocalRadius) };
		b2Shape_SetCircle(m_ShapeId, &circle);
		b2Body_ApplyMassFromShapes(m_BodyId);
		ApplyBodyMass(scene);
		m_LastAppliedScale = scale;
		m_LastAppliedLocalRadius = m_LocalRadius;
	}

	void CircleCollider2DComponent::SetEnabled(bool enabled) {
		// A compound part shares the owner's body; the part follows its entity's enabled state instead.
		if (!b2Body_IsValid(m_BodyId) || IsCompoundPart()) return;
		if (enabled)
			b2Body_Enable(m_BodyId);
		else
			b2Body_Disable(m_BodyId);
	}

	void CircleCollider2DComponent::SetSensor(bool sensor, Scene& scene) {
		m_Sensor = sensor;
		if (!IsValid() || IsSensor() == sensor) {
			return;
		}

		const float localRadius = GetLocalRadius(scene);
		const Vec2 center = GetCenter();
		const float friction = GetFriction();
		const float bounciness = GetBounciness();
		const uint64_t layer = GetLayer();
		const bool enabled = IsEnabled();
		const bool registerContacts = CanRegisterContacts();

		// Snapshot callbacks BEFORE DestroyShape: recreated b2Shape gets a fresh id, so callbacks must be re-bound or they silently disappear.
		auto& dispatcher = PhysicsSystem2D::GetMainPhysicsWorld().GetDispatcher();
		auto savedCallbacks = dispatcher.SnapshotCallbacks(m_ShapeId);
		DestroyShape(false);
		m_ShapeId = PhysicsSystem2D::GetMainPhysicsWorld().CreateShape(m_EntityHandle, scene, m_BodyId, ShapeType::Circle, sensor);
		dispatcher.RestoreCallbacks(m_ShapeId, std::move(savedCallbacks));
		SetCenter(center, scene);
		SetRadius(localRadius, scene);
		SetFriction(friction);
		SetBounciness(bounciness);
		SetDensity(m_Density);
		SetLayer(layer);
		SetRegisterContacts(registerContacts);
		SetEnabled(enabled);

		// Recreating the shape recomputed mass from density*area; restore a pinned mass.
		ApplyBodyMass(scene);
	}

	float CircleCollider2DComponent::GetRadius() const {
		if (!b2Shape_IsValid(m_ShapeId)) return 0.0f;
		b2ShapeType shapeType = b2Shape_GetType(m_ShapeId);

		FNK_ASSERT(shapeType == b2_circleShape, FunkeErrorCode::Undefined, "This b2shape type isn't type of b2_circleShape");

		b2Circle circle = b2Shape_GetCircle(m_ShapeId);
		return circle.radius;
	}

	float CircleCollider2DComponent::GetLocalRadius(const Scene& scene) const {
		(void)scene;
		return m_LocalRadius;
	}

	void CircleCollider2DComponent::SyncWithTransform(const Scene& scene) {
		const Transform2DComponent* tr = TryGetTransform(scene, m_EntityHandle, "SyncWithTransform");
		if (!tr) return;
		if (GetShapeScale(*tr) == m_LastAppliedScale && m_LocalRadius == m_LastAppliedLocalRadius) return;
		if (!b2Shape_IsValid(m_ShapeId)) return;

		ApplyCircle(*tr, this->GetCenter(), scene);
	}

	void CircleCollider2DComponent::SetCenter(const Vec2& center, const Scene& scene) {
		m_Center = center;
		if (!b2Shape_IsValid(m_ShapeId)) return;
		const Transform2DComponent* tr = TryGetTransform(scene, m_EntityHandle, "SetCenter");
		if (!tr) return;

		ApplyCircle(*tr, center, scene);
	}

	Vec2 CircleCollider2DComponent::GetCenter() const {
		if (!b2Shape_IsValid(m_ShapeId) || IsCompoundPart()) return m_Center;
		b2Circle circle = b2Shape_GetCircle(m_ShapeId);
		return Vec2(circle.center.x, circle.center.y);
	}

	void CircleCollider2DComponent::RestoreShapeFromState(Scene& scene) {
		if (!b2Shape_IsValid(m_ShapeId)) return;
		// Members hold the byte-restored values; re-push them into the live shape. Order matters:
		// SetSensor is last because it destroys+recreates the shape, re-reading the (by then correct)
		// center/radius/friction/etc. from the getters.
		SetCenter(m_Center, scene);
		SetRadius(m_LocalRadius, scene);
		SetFriction(m_Friction);
		SetBounciness(m_Bounciness);
		SetDensity(m_Density);
		SetLayer(m_Layer);
		SetRegisterContacts(m_RegisterContacts);
		SetSensor(m_Sensor, scene);
	}

	// Idempotent: destroy hooks fire from both Rigidbody2D and this component.
	void CircleCollider2DComponent::Destroy() {
		if (IsCompoundPart()) {
			ReleaseCompoundPart();
			return;
		}
		if (b2Shape_IsValid(m_ShapeId)) {
			DestroyShape(true);
		}
		if (b2Body_IsValid(m_BodyId)) {
			if (PhysicsSystem2D::IsInitialized()) {
				PhysicsSystem2D::GetMainPhysicsWorld().UnregisterBodyBinding(m_BodyId);
			}
			b2DestroyBody(m_BodyId);
		}
		m_ShapeId = b2_nullShapeId;
		m_BodyId = b2_nullBodyId;
	}
}

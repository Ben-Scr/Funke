#include "pch.hpp"
#include "Physics/PhysicsLayers.hpp"
#include "Physics/CompoundMass2D.hpp"
#include "Scene/Scene.hpp"
#include <Components/Physics/Collider2D.hpp>
#include <Components/General/Transform2DComponent.hpp>

#include <Math/Trigonometry.hpp>


namespace Funke {
	// Stale m_ShapeId after SetSensor/scene-unload is UB: Box2D recycles slots and the old id may alias a different shape.
	#define FNK_COLLIDER_SHAPE_GUARD() do { if (!b2Shape_IsValid(m_ShapeId)) return; } while (0)
	#define FNK_COLLIDER_BODY_GUARD()  do { if (!b2Body_IsValid(m_BodyId))   return; } while (0)

	bool Collider2D::IsValid() const { return b2Body_IsValid(m_BodyId) && b2Shape_IsValid(m_ShapeId); }

	namespace {
		template <typename F>
		void ForEachExtra(const b2ShapeId* shapes, int count, F&& fn) {
			for (int i = 0; i < count; ++i) {
				if (b2Shape_IsValid(shapes[i])) fn(shapes[i]);
			}
		}
	}

	Vec2 Collider2D::GetShapeScale(const Transform2DComponent& tr) const {
		return IsCompoundPart() ? m_FrameScale : tr.Scale;
	}

	b2Rot Collider2D::GetFrameRot() const {
		return IsCompoundPart() ? b2MakeRot(m_FrameRotation) : b2Rot_identity;
	}

	b2Vec2 Collider2D::ToBodyFrame(const Vec2& point) const {
		if (!IsCompoundPart()) return b2Vec2{ point.x, point.y };
		const Vec2 rotated = Rotate(point, m_FrameRotation);
		return b2Vec2{ m_FramePosition.x + rotated.x, m_FramePosition.y + rotated.y };
	}

	Vec2 Collider2D::FromBodyFrame(const b2Vec2& point) const {
		if (!IsCompoundPart()) return Vec2{ point.x, point.y };
		return Rotate(Vec2{ point.x - m_FramePosition.x, point.y - m_FramePosition.y }, -m_FrameRotation);
	}

	Rigidbody2DComponent* Collider2D::FindBodyRigidbody(const Scene& scene) const {
		const EntityHandle bodyEntity = IsCompoundPart() ? m_CompoundOwner : m_EntityHandle;
		if (bodyEntity == entt::null || !scene.IsValid(bodyEntity)) return nullptr;
		auto& registry = const_cast<Scene&>(scene).GetRegistry();
		return registry.try_get<Rigidbody2DComponent>(bodyEntity);
	}

	void Collider2D::ApplyBodyMass(const Scene& scene) const {
		if (Rigidbody2DComponent* rigidbody = FindBodyRigidbody(scene)) rigidbody->ApplyMassFromState();
	}

	void Collider2D::ReleaseCompoundPart() {
		DestroyShape(true);
		m_ShapeId = b2_nullShapeId;
		m_BodyId = b2_nullBodyId;
		m_CompoundOwner = entt::null;
	}

	void Collider2D::SetFriction(float friction) {
		m_Friction = friction;
		FNK_COLLIDER_SHAPE_GUARD();
		b2Shape_SetFriction(m_ShapeId, friction);
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_SetFriction(s, friction); });
	}
	float Collider2D::GetFriction() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_Friction;
		return b2Shape_GetFriction(m_ShapeId);
	}
	void Collider2D::SetBounciness(float bounciness) {
		m_Bounciness = bounciness;
		FNK_COLLIDER_SHAPE_GUARD();
		b2Shape_SetRestitution(m_ShapeId, bounciness);
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_SetRestitution(s, bounciness); });
	}
	void Collider2D::SetDensity(float density) {
		m_Density = std::max(density, 0.0f);
		FNK_COLLIDER_SHAPE_GUARD();
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_SetDensity(s, m_Density, false); });
		// Box2D skips an unchanged density. Preserve any pending mass override in that case.
		if (b2Shape_GetDensity(m_ShapeId) != m_Density)
			b2Shape_SetDensity(m_ShapeId, m_Density, !DeferCompoundMass2D(m_BodyId));
	}
	float Collider2D::GetDensity() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_Density;
		return b2Shape_GetDensity(m_ShapeId);
	}
	float Collider2D::GetBounciness() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_Bounciness;
		return b2Shape_GetRestitution(m_ShapeId);
	}
	void Collider2D::SetLayer(uint64_t layer) {
		m_Layer = layer;
		FNK_COLLIDER_SHAPE_GUARD();
		// Writes the mask too: shape recreation (SetSensor) restores only via SetLayer.
		b2Filter filter = b2Shape_GetFilter(m_ShapeId);
		const auto ref = PhysicsSystem2D::GetMainPhysicsWorld().ResolveShape(m_ShapeId);
		filter.categoryBits = ref.OwningScene
			? GetEntityPhysicsLayer(ref.OwningScene->GetRegistry(), ref.Collider, layer) : layer;
		filter.maskBits = m_CollisionMask;
		filter.groupIndex = m_GroupIndex;
		b2Shape_SetFilter(m_ShapeId, filter);
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_SetFilter(s, filter); });
	}
	void Collider2D::SetCollisionMask(uint64_t mask) {
		m_CollisionMask = mask;
		FNK_COLLIDER_SHAPE_GUARD();
		b2Filter filter = b2Shape_GetFilter(m_ShapeId);
		filter.maskBits = mask;
		b2Shape_SetFilter(m_ShapeId, filter);
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_SetFilter(s, filter); });
	}
	void Collider2D::SetGroupIndex(int group) {
		m_GroupIndex = group;
		FNK_COLLIDER_SHAPE_GUARD();
		b2Filter filter = b2Shape_GetFilter(m_ShapeId);
		filter.groupIndex = group;
		b2Shape_SetFilter(m_ShapeId, filter);
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_SetFilter(s, filter); });
	}
	int Collider2D::GetGroupIndex() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_GroupIndex;
		return b2Shape_GetFilter(m_ShapeId).groupIndex;
	}
	uint64_t Collider2D::GetCollisionMask() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_CollisionMask;
		return b2Shape_GetFilter(m_ShapeId).maskBits;
	}
	uint64_t Collider2D::GetLayer() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_Layer;
		return b2Shape_GetFilter(m_ShapeId).categoryBits;
	}
	bool Collider2D::IsEnabled() const {
		if (!b2Body_IsValid(m_BodyId)) return false;
		return b2Body_IsEnabled(m_BodyId);
	}
	bool Collider2D::IsSensor() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_Sensor;
		return b2Shape_IsSensor(m_ShapeId);
	}

	Vec2 Collider2D::GetBodyPosition() const {
		if (!b2Body_IsValid(m_BodyId)) return Vec2{ 0.0f, 0.0f };
		b2Vec2 position = b2Body_GetPosition(m_BodyId);
		return { position.x, position.y };
	}
	float Collider2D::GetRotationDegrees() const {
		if (!b2Body_IsValid(m_BodyId)) return 0.0f;
		// Matches Rigidbody2DComponent::GetRotation and Transform2DComponent::GetB2Rotation
		// (both now use the standard CCW-positive b2Rot(cos, sin) convention).
		return Degrees<float>(b2Rot_GetAngle(b2Body_GetRotation(m_BodyId)));
	}
	float Collider2D::GetRotationRadiant() const {
		if (!b2Body_IsValid(m_BodyId)) return 0.0f;
		return b2Rot_GetAngle(b2Body_GetRotation(m_BodyId));
	}

	void Collider2D::SetRegisterContacts(bool enabled) {
		m_RegisterContacts = enabled;
		FNK_COLLIDER_SHAPE_GUARD();
		b2Shape_EnableContactEvents(m_ShapeId, enabled);
		const b2ShapeId* extra = nullptr;
		const int extraCount = GetExtraShapes(extra);
		ForEachExtra(extra, extraCount, [&](b2ShapeId s) { b2Shape_EnableContactEvents(s, enabled); });
	}
	bool Collider2D::CanRegisterContacts() const {
		if (!b2Shape_IsValid(m_ShapeId)) return m_RegisterContacts;
		return b2Shape_AreContactEventsEnabled(m_ShapeId);
	}


	void Collider2D::EnableRotation(bool enabled) {
		FNK_COLLIDER_SHAPE_GUARD();
		b2Shape_SetDensity(m_ShapeId, enabled ? 1.f : 0.f, false);
	}


	void Collider2D::DestroyShape(bool updateBodyMass) {
		const bool hasShapeHandle = b2StoreShapeId(m_ShapeId) != b2StoreShapeId(b2_nullShapeId);
		if (hasShapeHandle) {
			PhysicsSystem2D::GetMainPhysicsWorld().GetDispatcher().UnregisterShape(m_ShapeId);
		}

		if (b2Shape_IsValid(m_ShapeId)) {
			b2DestroyShape(m_ShapeId, updateBodyMass && !DeferCompoundMass2D(m_BodyId));
		}

		m_ShapeId = b2_nullShapeId;
	}

	void Collider2D::Destroy() {
		if (IsCompoundPart()) {
			ReleaseCompoundPart();
			return;
		}
		DestroyShape(true);
		if (b2Body_IsValid(m_BodyId)) {
			if (PhysicsSystem2D::IsInitialized()) {
				PhysicsSystem2D::GetMainPhysicsWorld().UnregisterBodyBinding(m_BodyId);
			}
			b2DestroyBody(m_BodyId);
		}

		m_BodyId = b2_nullBodyId;
	}

	void Collider2D::SetRotation(float radiant) {
		FNK_COLLIDER_BODY_GUARD();
		if (IsCompoundPart()) return;
		// Standard CCW-positive b2Rot(cos, sin) — matches Rigidbody2DComponent::SetRotation
		// and Transform2DComponent::GetB2Rotation after the rotation-handedness fix.
		b2Body_SetTransform(m_BodyId, b2Body_GetPosition(m_BodyId), b2Rot(std::cos(radiant), std::sin(radiant)));
	}
	void Collider2D::SetPositionRotation(const Vec2& position, float radiant) {
		FNK_COLLIDER_BODY_GUARD();
		if (IsCompoundPart()) return;
		b2Body_SetTransform(m_BodyId, b2Vec2(position.x, position.y), b2Rot(std::cos(radiant), std::sin(radiant)));
	}
	void Collider2D::SetPosition(const Vec2& position) {
		FNK_COLLIDER_BODY_GUARD();
		if (IsCompoundPart()) return;
		b2Body_SetTransform(m_BodyId, b2Vec2(position.x, position.y), b2Body_GetRotation(m_BodyId));
	}
	void Collider2D::SetTransform(const Transform2DComponent& tr) {
		FNK_COLLIDER_BODY_GUARD();
		if (IsCompoundPart()) return;
		b2Body_SetTransform(m_BodyId, b2Vec2(tr.Position.x, tr.Position.y), tr.GetB2Rotation());
	}
}

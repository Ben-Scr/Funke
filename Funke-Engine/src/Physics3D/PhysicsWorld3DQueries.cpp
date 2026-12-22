#include "pch.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics3D/PhysicsWorld3DInternal.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

namespace Funke {
	using namespace PhysicsWorldDetail;

	namespace {

		// Unit direction and clamped distance, or false for a degenerate cast.
		bool NormalizeCast(const Vec3& direction, float& maxDistance, Vec3& outDirection) {
			const float length = glm::length(direction);
			if (!std::isfinite(length) || length < 1e-8f || !(maxDistance > 0.0f) || std::isnan(maxDistance)) return false;
			outDirection = direction / length;
			maxDistance = std::min(maxDistance, 1e6f);
			return true;
		}

		bool IsValidShape(const QueryShape3D& s) {
			if (!IsFinite(s.Center) || !std::isfinite(s.Rotation.x) || !std::isfinite(s.Rotation.y)
				|| !std::isfinite(s.Rotation.z) || !std::isfinite(s.Rotation.w) || glm::length(s.Rotation) < 1e-6f) return false;
			switch (s.Type) {
			case QueryShapeType3D::Sphere: return s.Radius > 0.0f && std::isfinite(s.Radius);
			case QueryShapeType3D::Capsule: return s.Radius > 0.0f && std::isfinite(s.Radius) && s.HalfHeight >= 0.0f && std::isfinite(s.HalfHeight);
			case QueryShapeType3D::Box: return IsFinite(s.HalfExtents) && s.HalfExtents.x > 0.0f && s.HalfExtents.y > 0.0f && s.HalfExtents.z > 0.0f;
			}
			return false;
		}

		// Builds the Jolt shape on the stack (embedded, never ref-counted away) and hands it to f.
		template <typename F>
		auto WithQueryShape(const QueryShape3D& s, F&& f) {
			const JPH::RMat44 transform = JPH::RMat44::sRotationTranslation(ToJolt(s.Rotation), JPH::RVec3(ToJolt(s.Center)));
			switch (s.Type) {
			case QueryShapeType3D::Capsule:
				if (s.HalfHeight > 1e-6f) {
					JPH::CapsuleShape capsule(s.HalfHeight, s.Radius);
					capsule.SetEmbedded();
					return f(static_cast<const JPH::Shape&>(capsule), transform);
				}
				[[fallthrough]];
			case QueryShapeType3D::Sphere: {
				JPH::SphereShape sphere(s.Radius);
				sphere.SetEmbedded();
				return f(static_cast<const JPH::Shape&>(sphere), transform);
			}
			case QueryShapeType3D::Box:
			default: {
				const JPH::Vec3 half = ToJolt(s.HalfExtents);
				JPH::BoxShape box(half, std::min(JPH::cDefaultConvexRadius, half.ReduceMin()));
				box.SetEmbedded();
				return f(static_cast<const JPH::Shape&>(box), transform);
			}
			}
		}

		template <typename TCollector>
		class VectorCollector final : public TCollector {
		public:
			explicit VectorCollector(std::vector<typename TCollector::ResultType>& hits) : m_Hits(hits) { m_Hits.clear(); }
			void AddHit(const typename TCollector::ResultType& result) override { m_Hits.push_back(result); }
		private:
			std::vector<typename TCollector::ResultType>& m_Hits;
		};
	}

	QueryShape3D QueryShape3D::Sphere(const Vec3& center, float radius) {
		QueryShape3D shape;
		shape.Type = QueryShapeType3D::Sphere;
		shape.Center = center;
		shape.Radius = radius;
		return shape;
	}

	QueryShape3D QueryShape3D::Capsule(const Vec3& point1, const Vec3& point2, float radius) {
		QueryShape3D shape;
		shape.Type = QueryShapeType3D::Capsule;
		shape.Center = (point1 + point2) * 0.5f;
		shape.Radius = radius;
		const Vec3 axis = point2 - point1;
		const float length = glm::length(axis);
		shape.HalfHeight = std::isfinite(length) ? length * 0.5f : std::numeric_limits<float>::quiet_NaN();
		if (length > 1e-6f) {
			// Shortest rotation from +Y (Jolt's capsule axis) onto the segment.
			const Vec3 to = axis / length;
			const float d = to.y;
			if (d < -0.999999f) shape.Rotation = glm::quat(0.0f, 1.0f, 0.0f, 0.0f);
			else shape.Rotation = glm::normalize(glm::quat(1.0f + d, to.z, 0.0f, -to.x));
		}
		return shape;
	}

	QueryShape3D QueryShape3D::Box(const Vec3& center, const Vec3& halfExtents, const glm::quat& rotation) {
		QueryShape3D shape;
		shape.Type = QueryShapeType3D::Box;
		shape.Center = center;
		shape.HalfExtents = halfExtents;
		shape.Rotation = rotation;
		return shape;
	}

	bool PhysicsWorld3D::Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, RaycastHit3D& outHit) const {
		return Raycast(origin, direction, maxDistance, outHit, ~uint64_t(0));
	}

	bool PhysicsWorld3D::Raycast(const Vec3& origin, const Vec3& direction, float maxDistance,
		RaycastHit3D& outHit, uint64_t layerMask, bool includeTriggers) const {
		const float length = glm::length(direction);
		if (!std::isfinite(length) || length < 1e-8f || !(maxDistance > 0.0f) || layerMask == 0) return false;
		const Vec3 dir = direction / length;
		maxDistance = std::min(maxDistance, 1e6f);

		class QueryFilter final : public JPH::BodyFilter {
		public:
			const Impl& World;
			uint64_t Mask;
			bool IncludeTriggers;
			QueryFilter(const Impl& world, uint64_t mask, bool triggers)
				: World(world), Mask(mask), IncludeTriggers(triggers) {}
			bool ShouldCollideLocked(const JPH::Body& body) const override {
				return (IncludeTriggers || !body.IsSensor())
					&& (World.BodyLayers[body.GetID().GetIndex()] & Mask) != 0;
			}
		};

		const JPH::RRayCast ray{ JPH::RVec3(ToJolt(origin)), ToJolt(dir * maxDistance) };
		JPH::RayCastResult hit;
		QueryFilter filter(*m_Impl, layerMask, includeTriggers);
		if (!m_Impl->System.GetNarrowPhaseQuery().CastRay(ray, hit, {}, {}, filter)) return false;

		JPH::BodyLockRead lock(m_Impl->System.GetBodyLockInterface(), hit.mBodyID);
		if (!lock.Succeeded()) return false;
		const JPH::Body& body = lock.GetBody();
		const JPH::RVec3 point = ray.GetPointOnRay(hit.mFraction);
		outHit.Point = FromJolt(JPH::Vec3(point));
		outHit.Normal = FromJolt(body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point));
		outHit.Distance = hit.mFraction * maxDistance;
		const OverlapHit3D collider = m_Impl->ColliderOf(body, hit.mSubShapeID2).Collider;
		outHit.OwningScene = collider.OwningScene;
		outHit.Entity = collider.Entity;
		return true;
	}

	bool PhysicsWorld3D::CheckSphere(const Vec3& center, float radius, uint64_t layerMask, bool includeTriggers) const {
		if (!(radius > 0) || !std::isfinite(radius) || layerMask == 0
			|| !std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) return false;
		class Filter final : public JPH::BodyFilter {
		public:
			const Impl& World; uint64_t Mask; bool Triggers;
			Filter(const Impl& world, uint64_t mask, bool triggers) : World(world), Mask(mask), Triggers(triggers) {}
			bool ShouldCollideLocked(const JPH::Body& body) const override {
				return (Triggers || !body.IsSensor()) && (World.BodyLayers[body.GetID().GetIndex()] & Mask) != 0;
			}
		} filter(*m_Impl, layerMask, includeTriggers);
		JPH::SphereShape sphere(radius);
		JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> hits;
		const JPH::RVec3 position(ToJolt(center));
		m_Impl->System.GetNarrowPhaseQuery().CollideShape(&sphere, JPH::Vec3::sReplicate(1),
			JPH::RMat44::sTranslation(position), JPH::CollideShapeSettings{}, position, hits, {}, {}, filter);
		return hits.HadHit();
	}

	bool PhysicsWorld3D::Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, RaycastHit3D& outHit,
		const PhysicsQueryFilter3D& filter) const {
		Vec3 dir;
		if (filter.LayerMask == 0 || !IsFinite(origin) || !NormalizeCast(direction, maxDistance, dir)) return false;
		const JPH::RRayCast ray{ JPH::RVec3(ToJolt(origin)), ToJolt(dir * maxDistance) };
		JPH::RayCastResult result;
		const Impl::QueryBodyFilter bodyFilter(*m_Impl, filter);
		if (!m_Impl->System.GetNarrowPhaseQuery().CastRay(ray, result, {}, {}, bodyFilter)) return false;
		JPH::BodyLockRead lock(m_Impl->System.GetBodyLockInterface(), result.mBodyID);
		if (!lock.Succeeded()) return false;
		const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);
		const OverlapHit3D collider = m_Impl->ColliderOf(lock.GetBody(), result.mSubShapeID2).Collider;
		outHit.OwningScene = collider.OwningScene;
		outHit.Entity = collider.Entity;
		outHit.Point = FromJolt(JPH::Vec3(point));
		outHit.Normal = FromJolt(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
		outHit.Distance = result.mFraction * maxDistance;
		return true;
	}

	size_t PhysicsWorld3D::RaycastAll(const Vec3& origin, const Vec3& direction, float maxDistance, std::span<RaycastHit3D> outHits,
		const PhysicsQueryFilter3D& filter) const {
		Vec3 dir;
		if (filter.LayerMask == 0 || !IsFinite(origin) || !NormalizeCast(direction, maxDistance, dir)) return 0;
		const JPH::RRayCast ray{ JPH::RVec3(ToJolt(origin)), ToJolt(dir * maxDistance) };
		JPH::RayCastSettings settings;
		// Same surfaces as the single Raycast: both sides of mesh triangles, convex shapes solid from inside.
		settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
		settings.mBackFaceModeConvex = JPH::EBackFaceMode::IgnoreBackFaces;
		settings.mTreatConvexAsSolid = true;
		thread_local std::vector<JPH::RayCastResult> raw;
		VectorCollector<JPH::CastRayCollector> collector(raw);
		const Impl::QueryBodyFilter bodyFilter(*m_Impl, filter);
		m_Impl->System.GetNarrowPhaseQuery().CastRay(ray, settings, collector, {}, {}, bodyFilter);

		thread_local std::vector<Impl::QueryHit> hits;
		hits.clear();
		for (const JPH::RayCastResult& result : raw) {
			JPH::BodyLockRead lock(m_Impl->System.GetBodyLockInterface(), result.mBodyID);
			if (!lock.Succeeded()) continue;
			const JPH::Body& body = lock.GetBody();
			const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);
			Impl::QueryHit& hit = hits.emplace_back();
			hit.SetCollider(m_Impl->ColliderOf(body, result.mSubShapeID2));
			hit.Hit.Point = FromJolt(JPH::Vec3(point));
			hit.Hit.Normal = FromJolt(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
			hit.Hit.Distance = result.mFraction * maxDistance;
		}
		return Impl::FinishHits(hits, outHits);
	}

	namespace {
		JPH::ShapeCastSettings MakeShapeCastSettings() {
			JPH::ShapeCastSettings settings;
			// Report shapes that start inside a collider whatever the direction, and both sides of mesh triangles.
			settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
			settings.mReturnDeepestPoint = true;
			return settings;
		}
	}

	bool PhysicsWorld3D::ShapeCast(const QueryShape3D& shape, const Vec3& direction, float maxDistance, RaycastHit3D& outHit,
		const PhysicsQueryFilter3D& filter) const {
		thread_local std::vector<Impl::QueryHit> hits;
		hits.clear();
		if (!m_Impl->CastShapeInto(shape, direction, maxDistance, filter, false, hits) || hits.empty()) return false;
		outHit = hits.front().Hit;
		return true;
	}

	size_t PhysicsWorld3D::ShapeCastAll(const QueryShape3D& shape, const Vec3& direction, float maxDistance,
		std::span<RaycastHit3D> outHits, const PhysicsQueryFilter3D& filter) const {
		thread_local std::vector<Impl::QueryHit> hits;
		hits.clear();
		if (!m_Impl->CastShapeInto(shape, direction, maxDistance, filter, true, hits)) return 0;
		return Impl::FinishHits(hits, outHits);
	}

	bool PhysicsWorld3D::Impl::CastShapeInto(const QueryShape3D& shape, const Vec3& direction, float maxDistance,
		const PhysicsQueryFilter3D& filter, bool allHits, std::vector<QueryHit>& outHits) const {
		Vec3 dir;
		if (filter.LayerMask == 0 || !IsValidShape(shape) || !NormalizeCast(direction, maxDistance, dir)) return false;
		thread_local std::vector<JPH::ShapeCastResult> raw;
		raw.clear();
		const JPH::RVec3 base(ToJolt(shape.Center));
		const QueryBodyFilter bodyFilter(*this, filter);
		WithQueryShape(shape, [&](const JPH::Shape& joltShape, const JPH::RMat44& transform) {
			const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(&joltShape, JPH::Vec3::sReplicate(1.0f), transform, ToJolt(dir * maxDistance));
			const JPH::NarrowPhaseQuery& query = System.GetNarrowPhaseQuery();
			if (allHits) {
				VectorCollector<JPH::CastShapeCollector> collector(raw);
				query.CastShape(cast, MakeShapeCastSettings(), base, collector, {}, {}, bodyFilter);
			}
			else {
				// Early-out fraction is -depth for a starting overlap, so the deepest one wins, as in the sorted list.
				JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
				query.CastShape(cast, MakeShapeCastSettings(), base, collector, {}, {}, bodyFilter);
				if (collector.HadHit()) raw.push_back(collector.mHit);
			}
			return 0;
		});

		for (const JPH::ShapeCastResult& result : raw) {
			JPH::BodyLockRead lock(System.GetBodyLockInterface(), result.mBodyID2);
			if (!lock.Succeeded()) continue;
			QueryHit& hit = outHits.emplace_back();
			hit.SetCollider(ColliderOf(lock.GetBody(), result.mSubShapeID2));
			hit.Hit.Point = FromJolt(JPH::Vec3(base + result.mContactPointOn2));
			hit.Hit.Normal = FromJolt((-result.mPenetrationAxis).NormalizedOr(ToJolt(-dir)));
			hit.Hit.Distance = result.mFraction * maxDistance;
			hit.Depth = result.mFraction > 0.0f ? 0.0f : result.mPenetrationDepth;
		}
		return true;
	}

	size_t PhysicsWorld3D::Overlap(const QueryShape3D& shape, std::span<OverlapHit3D> outColliders, const PhysicsQueryFilter3D& filter) const {
		if (filter.LayerMask == 0 || !IsValidShape(shape)) return 0;
		thread_local std::vector<JPH::CollideShapeResult> raw;
		const JPH::RVec3 base(ToJolt(shape.Center));
		const Impl::QueryBodyFilter bodyFilter(*m_Impl, filter);
		WithQueryShape(shape, [&](const JPH::Shape& joltShape, const JPH::RMat44& transform) {
			JPH::CollideShapeSettings settings;
			settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
			VectorCollector<JPH::CollideShapeCollector> collector(raw);
			m_Impl->System.GetNarrowPhaseQuery().CollideShape(&joltShape, JPH::Vec3::sReplicate(1.0f),
				transform.PreTranslated(joltShape.GetCenterOfMass()), settings, base, collector, {}, {}, bodyFilter);
			return 0;
		});

		thread_local std::vector<Impl::HitCollider> colliders;
		colliders.clear();
		for (const JPH::CollideShapeResult& result : raw) {
			JPH::BodyLockRead lock(m_Impl->System.GetBodyLockInterface(), result.mBodyID2);
			if (lock.Succeeded()) colliders.push_back(m_Impl->ColliderOf(lock.GetBody(), result.mSubShapeID2));
		}
		std::sort(colliders.begin(), colliders.end(), [](const Impl::HitCollider& a, const Impl::HitCollider& b) {
			if (a.World != b.World) return a.World < b.World;
			return entt::to_integral(a.Collider.Entity) < entt::to_integral(b.Collider.Entity);
		});
		colliders.erase(std::unique(colliders.begin(), colliders.end(), [](const Impl::HitCollider& a, const Impl::HitCollider& b) {
			return a.World == b.World && a.Collider.Entity == b.Collider.Entity;
		}), colliders.end());
		const size_t written = std::min(colliders.size(), outColliders.size());
		for (size_t i = 0; i < written; ++i) outColliders[i] = colliders[i].Collider;
		return colliders.size();
	}

	size_t PhysicsWorld3D::Overlap(const QueryShape3D& shape, std::span<EntityHandle> outColliders, const PhysicsQueryFilter3D& filter) const {
		thread_local std::vector<OverlapHit3D> hits;
		hits.resize(outColliders.size());
		const size_t total = Overlap(shape, std::span<OverlapHit3D>(hits), filter);
		for (size_t i = 0; i < std::min(total, outColliders.size()); ++i) outColliders[i] = hits[i].Entity;
		return total;
	}
} // namespace Funke

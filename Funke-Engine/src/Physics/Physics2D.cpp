#include "pch.hpp"

#include "Physics/Physics2D.hpp"
#include "Physics/PhysicsSystem2D.hpp"
#include "Physics/Box2DWorld.hpp"
#include "Scene/Scene.hpp"
#include "Core/Application.hpp"

#include <Collections/Mat2.hpp>
#include <Math/Common.hpp>

#include <box2d/box2d.h>
#include <box2d/types.h>
#include <box2d/collision.h>
#include <unordered_map>
#include <unordered_set>

namespace Funke {
	namespace {
		uint64_t s_QueryLayerMask = UINT64_MAX;

		b2QueryFilter MakeQueryFilter() {
			b2QueryFilter filter = b2DefaultQueryFilter();
			filter.maskBits = s_QueryLayerMask;
			return filter;
		}

		bool IsValidRef(const PhysicsBodyRef2D& ref) {
			return ref.scene && ref.entity != entt::null && ref.scene->IsValid(ref.entity);
		}

		PhysicsBodyRef2D ResolveBodyRefFromShape(Box2DWorld& phys, b2ShapeId shapeId) {
			const CollisionBodyRef body = phys.ResolveShape(shapeId);
			PhysicsBodyRef2D ref{ body.Entity, body.OwningScene, body.Collider };
			return IsValidRef(ref) ? ref : PhysicsBodyRef2D{};
		}

		std::optional<EntityHandle> ToEntityHandle(std::optional<PhysicsBodyRef2D> ref) {
			if (!ref.has_value() || !IsValidRef(*ref)) {
				return std::nullopt;
			}
			return ref->entity;
		}

		std::vector<EntityHandle> ToEntityHandles(const std::vector<PhysicsBodyRef2D>& refs) {
			std::vector<EntityHandle> handles;
			handles.reserve(refs.size());
			for (const PhysicsBodyRef2D& ref : refs) {
				if (IsValidRef(ref)) {
					handles.push_back(ref.entity);
				}
			}
			return handles;
		}

		bool EnsurePhysicsQueryThread() {
			if (Application::IsMainThread()) {
				return true;
			}

			FNK_CORE_ASSERT(false, FunkeErrorCode::InvalidArgument,
				"Physics2D queries must run on the main thread because they touch the live Box2D world.");
			return false;
		}

		std::optional<PhysicsBodyRef2D> QueryProxyRef(const Vec2& center, const b2ShapeProxy& proxy, OverlapMode mode) {
			if (!EnsurePhysicsQueryThread() || !PhysicsSystem2D::IsInitialized() || !PhysicsSystem2D::IsEnabled()) {
				return std::nullopt;
			}

			auto& phys = PhysicsSystem2D::GetMainPhysicsWorld();
			b2WorldId world = phys.GetWorldID();
			b2QueryFilter filter = MakeQueryFilter();

			struct QueryContext {
				Vec2 center;
				OverlapMode mode;
				Box2DWorld* phys = nullptr;
				std::optional<PhysicsBodyRef2D> first;
				std::optional<PhysicsBodyRef2D> nearest;
				float bestDist2 = std::numeric_limits<float>::max();

				static bool Report(b2ShapeId shapeId, void* ctx) {
					auto* self = static_cast<QueryContext*>(ctx);
					PhysicsBodyRef2D ref = ResolveBodyRefFromShape(*self->phys, shapeId);
					if (!IsValidRef(ref)) {
						return true;
					}

					if (self->mode == OverlapMode::First) {
						self->first = ref;
						return false;
					}

					b2BodyId bodyId = b2Shape_GetBody(shapeId);
					b2Transform xf = b2Body_GetTransform(bodyId);
					float dx = xf.p.x - self->center.x;
					float dy = xf.p.y - self->center.y;
					float d2 = dx * dx + dy * dy;
					if (d2 < self->bestDist2) {
						self->bestDist2 = d2;
						self->nearest = ref;
					}
					return true;
				}
			} context{ center, mode, &phys, std::nullopt, std::nullopt };

			b2World_OverlapShape(world, &proxy, filter, QueryContext::Report, &context);
			return mode == OverlapMode::First ? context.first : context.nearest;
		}

		// A body with several shapes, or a compound's colliders, reports the same entity more than once.
		class UniqueRefs {
		public:
			explicit UniqueRefs(std::vector<PhysicsBodyRef2D>& out) : m_Out(out) {}
			void Add(const PhysicsBodyRef2D& ref) {
				constexpr size_t k_ScanLimit = 16;
				if (m_Out.size() < k_ScanLimit) {
					for (const PhysicsBodyRef2D& known : m_Out) {
						if (known.entity == ref.entity && known.scene == ref.scene) return;
					}
				}
				else {
					if (m_Seen.empty()) for (const PhysicsBodyRef2D& known : m_Out) m_Seen[known.scene].insert(known.entity);
					if (!m_Seen[ref.scene].insert(ref.entity).second) return;
				}
				m_Out.push_back(ref);
			}
		private:
			std::vector<PhysicsBodyRef2D>& m_Out;
			std::unordered_map<Scene*, std::unordered_set<EntityHandle>> m_Seen;
		};

		std::vector<PhysicsBodyRef2D> QueryProxyAllRefs(const b2ShapeProxy& proxy) {
			std::vector<PhysicsBodyRef2D> results;
			if (!EnsurePhysicsQueryThread() || !PhysicsSystem2D::IsInitialized() || !PhysicsSystem2D::IsEnabled()) {
				return results;
			}

			auto& phys = PhysicsSystem2D::GetMainPhysicsWorld();
			b2WorldId world = phys.GetWorldID();
			b2QueryFilter filter = MakeQueryFilter();

			struct QueryContext {
				Box2DWorld* phys = nullptr;
				UniqueRefs out;
				static bool Report(b2ShapeId shapeId, void* ctx) {
					auto* self = static_cast<QueryContext*>(ctx);
					PhysicsBodyRef2D ref = ResolveBodyRefFromShape(*self->phys, shapeId);
					if (IsValidRef(ref)) self->out.Add(ref);
					return true;
				}
			} context{ &phys, UniqueRefs(results) };

			b2World_OverlapShape(world, &proxy, filter, QueryContext::Report, &context);
			return results;
		}

		std::optional<PhysicsBodyRef2D> QueryPointRef(const Vec2& point, OverlapMode mode) {
			if (!EnsurePhysicsQueryThread() || !PhysicsSystem2D::IsInitialized() || !PhysicsSystem2D::IsEnabled()) {
				return std::nullopt;
			}

			auto& phys = PhysicsSystem2D::GetMainPhysicsWorld();
			b2WorldId world = phys.GetWorldID();
			b2QueryFilter filter = MakeQueryFilter();
			constexpr float epsilon = 0.001f;
			b2AABB aabb{
				.lowerBound = { point.x - epsilon, point.y - epsilon },
				.upperBound = { point.x + epsilon, point.y + epsilon }
			};

			struct QueryContext {
				Vec2 point;
				OverlapMode mode;
				Box2DWorld* phys = nullptr;
				std::optional<PhysicsBodyRef2D> first;
				std::optional<PhysicsBodyRef2D> nearest;
				float bestDist2 = std::numeric_limits<float>::max();

				static bool Report(b2ShapeId shapeId, void* ctx) {
					auto* self = static_cast<QueryContext*>(ctx);
					if (!b2Shape_TestPoint(shapeId, { self->point.x, self->point.y })) {
						return true;
					}

					PhysicsBodyRef2D ref = ResolveBodyRefFromShape(*self->phys, shapeId);
					if (!IsValidRef(ref)) {
						return true;
					}
					if (self->mode == OverlapMode::First) {
						self->first = ref;
						return false;
					}

					b2BodyId bodyId = b2Shape_GetBody(shapeId);
					b2Transform xf = b2Body_GetTransform(bodyId);
					float dx = xf.p.x - self->point.x;
					float dy = xf.p.y - self->point.y;
					float d2 = dx * dx + dy * dy;
					if (d2 < self->bestDist2) {
						self->bestDist2 = d2;
						self->nearest = ref;
					}
					return true;
				}
			} context{ point, mode, &phys, std::nullopt, std::nullopt };

			b2World_OverlapAABB(world, aabb, filter, QueryContext::Report, &context);
			return mode == OverlapMode::First ? context.first : context.nearest;
		}

		std::vector<PhysicsBodyRef2D> QueryPointAllRefs(const Vec2& point) {
			std::vector<PhysicsBodyRef2D> results;
			if (!EnsurePhysicsQueryThread() || !PhysicsSystem2D::IsInitialized() || !PhysicsSystem2D::IsEnabled()) {
				return results;
			}

			auto& phys = PhysicsSystem2D::GetMainPhysicsWorld();
			b2WorldId world = phys.GetWorldID();
			b2QueryFilter filter = MakeQueryFilter();
			constexpr float epsilon = 0.001f;
			b2AABB aabb{
				.lowerBound = { point.x - epsilon, point.y - epsilon },
				.upperBound = { point.x + epsilon, point.y + epsilon }
			};

			struct QueryContext {
				Vec2 point;
				Box2DWorld* phys = nullptr;
				UniqueRefs out;

				static bool Report(b2ShapeId shapeId, void* ctx) {
					auto* self = static_cast<QueryContext*>(ctx);
					if (b2Shape_TestPoint(shapeId, { self->point.x, self->point.y })) {
						PhysicsBodyRef2D ref = ResolveBodyRefFromShape(*self->phys, shapeId);
						if (IsValidRef(ref)) self->out.Add(ref);
					}
					return true;
				}
			} context{ point, &phys, UniqueRefs(results) };

			b2World_OverlapAABB(world, aabb, filter, QueryContext::Report, &context);
			return results;
		}
	}

	void Physics2D::SetQueryLayerMask(uint64_t layerMask) { s_QueryLayerMask = layerMask; }
	uint64_t Physics2D::GetQueryLayerMask() { return s_QueryLayerMask; }

	std::optional<EntityHandle> Physics2D::OverlapCircle(const Vec2& center, float radius, OverlapMode mode) {
		return ToEntityHandle(OverlapCircleRef(center, radius, mode));
	}
	std::optional<PhysicsBodyRef2D> Physics2D::OverlapCircleRef(const Vec2& center, float radius, OverlapMode mode) {
		if (radius < 0.0f) {
			return std::nullopt;
		}

		b2ShapeProxy proxy{};
		proxy.count = 1;
		proxy.points[0] = { center.x, center.y };
		proxy.radius = radius;

		return QueryProxyRef(center, proxy, mode);
	}
	std::optional<EntityHandle> Physics2D::OverlapBox(const Vec2& center, const Vec2& halfExtents, float degrees, OverlapMode mode) {
		return ToEntityHandle(OverlapBoxRef(center, halfExtents, degrees, mode));
	}
	std::optional<PhysicsBodyRef2D> Physics2D::OverlapBoxRef(const Vec2& center, const Vec2& halfExtents, float degrees, OverlapMode mode) {
		float radians = Radians<float>(degrees);

		Vec2 corners[4] = {
			{ halfExtents.x,  halfExtents.y},
			{-halfExtents.x,  halfExtents.y},
			{-halfExtents.x, -halfExtents.y},
			{ halfExtents.x, -halfExtents.y}
		};
		// Funke::Rotation is the canonical CCW matrix (matches AABB::Create and the
		// b2Rot body convention). The previous hand-written brace-init was its
		// transpose (clockwise), which mirrored non-square query boxes.
		Mat2 rot = Funke::Rotation(radians);

		b2ShapeProxy proxy{};
		proxy.count = 4;
		proxy.radius = 0.0f;
		for (int i = 0; i < 4; ++i) {
			Vec2 w = rot * corners[i] + Vec2{ center.x, center.y };
			proxy.points[i] = { w.x, w.y };
		}

		return QueryProxyRef(center, proxy, mode);
	}
	std::optional<EntityHandle> Physics2D::OverlapPolygon(const Vec2& center, const std::vector<Vec2>& points, OverlapMode mode) {
		return ToEntityHandle(OverlapPolygonRef(center, points, mode));
	}
	std::optional<PhysicsBodyRef2D> Physics2D::OverlapPolygonRef(const Vec2& center, const std::vector<Vec2>& points, OverlapMode mode) {
		if (points.size() < 3 || points.size() > B2_MAX_POLYGON_VERTICES) {
			return std::nullopt;
		}

		b2ShapeProxy proxy{};
		proxy.count = static_cast<int>(points.size());
		proxy.radius = 0.0f;
		for (int i = 0; i < proxy.count; ++i) {
			proxy.points[i] = { center.x + points[static_cast<size_t>(i)].x, center.y + points[static_cast<size_t>(i)].y };
		}

		return QueryProxyRef(center, proxy, mode);
	}
	std::optional<EntityHandle> Physics2D::ContainsPoint(const Vec2& point, OverlapMode mode) {
		return ToEntityHandle(ContainsPointRef(point, mode));
	}
	std::optional<PhysicsBodyRef2D> Physics2D::ContainsPointRef(const Vec2& point, OverlapMode mode) {
		return QueryPointRef(point, mode);
	}
	std::optional<RaycastHit2D> Physics2D::Raycast(const Vec2& origin,const Vec2& direction, float maxDistance) {
		if (!EnsurePhysicsQueryThread() || !PhysicsSystem2D::IsInitialized() || !PhysicsSystem2D::IsEnabled() || maxDistance <= 0.0f) {
			return std::nullopt;
		}

		// Reject zero direction up-front — Normalized below would otherwise
		// produce NaN, which Box2D would happily ray-cast to garbage.
		if (!std::isfinite(origin.x) || !std::isfinite(origin.y)
			|| !std::isfinite(direction.x) || !std::isfinite(direction.y) || std::isnan(maxDistance)
			|| (direction.x == 0.0f && direction.y == 0.0f)) {
			return std::nullopt;
		}

		auto& phys = PhysicsSystem2D::GetMainPhysicsWorld();
		b2WorldId world = phys.GetWorldID();

		b2Vec2 o{ origin.x, origin.y };
		// Queries are bounded to one million world units, including the unbounded overload.
		maxDistance = std::min(maxDistance, k_MaxRaycastDistance);
		const double length = std::hypot(static_cast<double>(direction.x), static_cast<double>(direction.y));
		Vec2 nd{ static_cast<float>(direction.x / length), static_cast<float>(direction.y / length) };
		b2Vec2 t{ nd.x * maxDistance, nd.y * maxDistance };

		b2QueryFilter filter = MakeQueryFilter();

		b2RayResult r = b2World_CastRayClosest(world, o, t, filter);

		if (!b2Shape_IsValid(r.shapeId))
			return std::nullopt;

		PhysicsBodyRef2D ref = ResolveBodyRefFromShape(phys, r.shapeId);
		if (!IsValidRef(ref)) {
			return std::nullopt;
		}

		RaycastHit2D hit;
		hit.entity = ref.entity;
		hit.scene = ref.scene;
		hit.point = { r.point.x, r.point.y };
		hit.normal = { r.normal.x, r.normal.y };
		hit.distance = r.fraction * maxDistance;
		hit.collider = ref.collider;
		return hit;
	}

	std::vector<EntityHandle> Physics2D::OverlapCircleAll(const Vec2& center, float radius) {
		return ToEntityHandles(OverlapCircleAllRefs(center, radius));
	}
	std::vector<PhysicsBodyRef2D> Physics2D::OverlapCircleAllRefs(const Vec2& center, float radius) {
		if (radius < 0.0f) {
			return {};
		}

		b2ShapeProxy proxy{};
		proxy.count = 1;
		proxy.points[0] = { center.x, center.y };
		proxy.radius = radius;

		return QueryProxyAllRefs(proxy);
	}
	std::vector<EntityHandle> Physics2D::OverlapBoxAll(const Vec2& center, const Vec2& halfExtents, float degrees) {
		return ToEntityHandles(OverlapBoxAllRefs(center, halfExtents, degrees));
	}
	std::vector<PhysicsBodyRef2D> Physics2D::OverlapBoxAllRefs(const Vec2& center, const Vec2& halfExtents, float degrees) {
		float radians = Radians<float>(degrees);

		Vec2 corners[4] = {
			{ halfExtents.x,  halfExtents.y},
			{-halfExtents.x,  halfExtents.y},
			{-halfExtents.x, -halfExtents.y},
			{ halfExtents.x, -halfExtents.y}
		};
		// Funke::Rotation is the canonical CCW matrix (matches AABB::Create and the
		// b2Rot body convention). The previous hand-written brace-init was its
		// transpose (clockwise), which mirrored non-square query boxes.
		Mat2 rot = Funke::Rotation(radians);

		b2ShapeProxy proxy{};
		proxy.count = 4;
		proxy.radius = 0.0f;
		for (int i = 0; i < 4; ++i) {
			Vec2 w = rot * corners[i] + Vec2{ center.x, center.y };
			proxy.points[i] = { w.x, w.y };
		}

		return QueryProxyAllRefs(proxy);
	}
	std::vector<EntityHandle> Physics2D::OverlapPolygonAll(const Vec2& center, const std::vector<Vec2>& points) {
		return ToEntityHandles(OverlapPolygonAllRefs(center, points));
	}
	std::vector<PhysicsBodyRef2D> Physics2D::OverlapPolygonAllRefs(const Vec2& center, const std::vector<Vec2>& points) {
		if (points.size() < 3 || points.size() > B2_MAX_POLYGON_VERTICES) {
			return {};
		}

		b2ShapeProxy proxy{};
		proxy.count = static_cast<int>(points.size());
		proxy.radius = 0.0f;
		for (int i = 0; i < proxy.count; ++i) {
			proxy.points[i] = { center.x + points[static_cast<size_t>(i)].x, center.y + points[static_cast<size_t>(i)].y };
		}

		return QueryProxyAllRefs(proxy);
	}
	std::vector<EntityHandle> Physics2D::ContainsPointAll(const Vec2& point) {
		return ToEntityHandles(ContainsPointAllRefs(point));
	}
	std::vector<PhysicsBodyRef2D> Physics2D::ContainsPointAllRefs(const Vec2& point) {
		return QueryPointAllRefs(point);
	}
}

#include "pch.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics3D/PhysicsWorld3DInternal.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Core/Time.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Project/ProjectManager.hpp"
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Core/StreamIn.h>
#include <Jolt/Core/StreamOut.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <ranges>

namespace Funke {
	using namespace PhysicsWorldDetail;

	namespace PhysicsWorldDetail {
		JPH::Ref<JPH::Shape> CreateOrNull(const JPH::ShapeSettings& settings, EntityHandle entity, const char* what) {
			JPH::ShapeSettings::ShapeResult result = settings.Create();
			if (result.HasError()) {
				FNK_CORE_WARN_TAG("Physics3D", "Entity {}: could not build {} shape ({})",
					static_cast<uint32_t>(entt::to_integral(entity)), what, result.GetError().c_str());
				return nullptr;
			}
			return result.Get();
		}
	}

	namespace {
		bool SameCollider(const ColliderDesc& a, const ColliderDesc& b) {
			return a.Entity == b.Entity && a.Kind == b.Kind && Near(a.Size, b.Size) && Near(a.Radius, b.Radius)
				&& Near(a.Height, b.Height) && a.Axis == b.Axis && a.Mesh == b.Mesh && a.CustomMesh == b.CustomMesh
			&& a.CustomMeshRevision == b.CustomMeshRevision && a.Convex == b.Convex
				&& Near(a.Center, b.Center) && a.IsTrigger == b.IsTrigger && Near(a.Friction, b.Friction)
				&& Near(a.Bounciness, b.Bounciness) && Near(a.Scale, b.Scale)
				&& Near(a.LocalPosition, b.LocalPosition) && Near(a.LocalRotation, b.LocalRotation);
		}

		bool SameRigidbody(const Rigidbody3DComponent& a, const Rigidbody3DComponent& b) {
			if (std::memcmp(&a, &b, sizeof(a)) == 0) return true;
			return a.Type == b.Type && Near(a.Mass, b.Mass) && Near(a.LinearDrag, b.LinearDrag)
				&& Near(a.AngularDrag, b.AngularDrag) && Near(a.GravityScale, b.GravityScale)
				&& a.ContinuousCollision == b.ContinuousCollision && a.Interpolate == b.Interpolate
				&& a.FreezePositionX == b.FreezePositionX && a.FreezePositionY == b.FreezePositionY
				&& a.FreezePositionZ == b.FreezePositionZ && a.FreezeRotationX == b.FreezeRotationX
				&& a.FreezeRotationY == b.FreezeRotationY && a.FreezeRotationZ == b.FreezeRotationZ;
		}

		bool SameBody(const BodyDesc& a, const BodyDesc& b) {
			if (a.HasRigidbody != b.HasRigidbody || a.Colliders.size() != b.Colliders.size()) return false;
			if (a.HasRigidbody && !SameRigidbody(a.Rigidbody, b.Rigidbody)) return false;
			for (size_t i = 0; i < a.Colliders.size(); ++i) {
				if (!SameCollider(a.Colliders[i], b.Colliders[i])) return false;
			}
			return true;
		}

		uint8_t AllowedDofMask(const Rigidbody3DComponent& rb) {
			uint8_t mask = static_cast<uint8_t>(JPH::EAllowedDOFs::All);
			if (rb.FreezePositionX) mask &= ~static_cast<uint8_t>(JPH::EAllowedDOFs::TranslationX);
			if (rb.FreezePositionY) mask &= ~static_cast<uint8_t>(JPH::EAllowedDOFs::TranslationY);
			if (rb.FreezePositionZ) mask &= ~static_cast<uint8_t>(JPH::EAllowedDOFs::TranslationZ);
			if (rb.FreezeRotationX) mask &= ~static_cast<uint8_t>(JPH::EAllowedDOFs::RotationX);
			if (rb.FreezeRotationY) mask &= ~static_cast<uint8_t>(JPH::EAllowedDOFs::RotationY);
			if (rb.FreezeRotationZ) mask &= ~static_cast<uint8_t>(JPH::EAllowedDOFs::RotationZ);
			return mask;
		}

		JPH::EMotionType MotionTypeFor(const BodyDesc& desc) {
			if (!desc.HasRigidbody) return JPH::EMotionType::Static;
			switch (desc.Rigidbody.Type) {
			case BodyType::Static: return JPH::EMotionType::Static;
			case BodyType::Kinematic: return JPH::EMotionType::Kinematic;
			case BodyType::Dynamic:
				// Jolt rejects a dynamic body with every degree of freedom locked; it can't move anyway.
				return AllowedDofMask(desc.Rigidbody) == 0 ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic;
			}
			return JPH::EMotionType::Static;
		}

		const PrimitiveMeshData& CachedPrimitiveMesh(PrimitiveMeshType type) {
			static std::array<PrimitiveMeshData, k_PrimitiveMeshTypeCount> s_Meshes;
			static std::array<bool, k_PrimitiveMeshTypeCount> s_Built{};
			const size_t index = std::min(static_cast<size_t>(type), k_PrimitiveMeshTypeCount - 1);
			if (!s_Built[index]) {
				s_Meshes[index] = BuildPrimitiveMesh(static_cast<PrimitiveMeshType>(index));
				s_Built[index] = true;
			}
			return s_Meshes[index];
		}

		JPH::Ref<JPH::Shape> CreateBox(const Vec3& halfExtents, EntityHandle entity) {
			const JPH::Vec3 half(std::max(halfExtents.x, 1e-3f), std::max(halfExtents.y, 1e-3f), std::max(halfExtents.z, 1e-3f));
			const float convexRadius = std::min(JPH::cDefaultConvexRadius, half.ReduceMin());
			return CreateOrNull(JPH::BoxShapeSettings(half, convexRadius), entity, "box");
		}

		// Building the tree of a triangle mesh or a hull takes milliseconds, and a level start does it for every mesh
		// collider. Finished shapes are kept as bytes, so the next collider of the same mesh and size is a copy.
		// Each collider needs its own shape object, since the shape's user data names the entity. Main thread.
		class MeshShapeCache {
		public:
			struct Key {
				uint64_t Mesh = 0;
				uint32_t Revision = 0;
				PrimitiveMeshType Primitive{};
				bool Convex = false;
				Vec3 Scale{ 1.0f };
				bool operator==(const Key&) const = default;
			};

			JPH::Ref<JPH::Shape> Find(const Key& key) {
				const auto it = std::ranges::find(m_Entries, key, &Entry::Id);
				if (it == m_Entries.end()) return nullptr;
				std::rotate(it, it + 1, m_Entries.end()); // Most recently used last.
				Reader reader(m_Entries.back().Bytes);
				JPH::Shape::ShapeResult result = JPH::Shape::sRestoreFromBinaryState(reader);
				return result.HasError() ? nullptr : result.Get();
			}

			void Store(const Key& key, const JPH::Shape& shape) {
				Writer writer;
				shape.SaveBinaryState(writer);
				if (writer.Bytes.size() > k_MaxBytes / 2) return;
				// A reloaded mesh never comes back under its old revision.
				std::erase_if(m_Entries, [&](const Entry& entry) {
					const bool stale = key.Mesh != 0 && entry.Id.Mesh == key.Mesh && entry.Id.Revision != key.Revision;
					if (stale) m_Bytes -= entry.Bytes.size();
					return stale;
				});
				m_Bytes += writer.Bytes.size();
				size_t drop = 0;
				while (drop < m_Entries.size() && (m_Bytes > k_MaxBytes || m_Entries.size() - drop >= k_MaxEntries)) {
					m_Bytes -= m_Entries[drop++].Bytes.size();
				}
				m_Entries.erase(m_Entries.begin(), m_Entries.begin() + drop);
				m_Entries.push_back({ key, std::move(writer.Bytes) });
			}

		private:
			static constexpr size_t k_MaxBytes = 32u << 20;
			static constexpr size_t k_MaxEntries = 512;

			struct Writer final : JPH::StreamOut {
				std::vector<uint8_t> Bytes;
				void WriteBytes(const void* data, size_t count) override {
					const auto* bytes = static_cast<const uint8_t*>(data);
					Bytes.insert(Bytes.end(), bytes, bytes + count);
				}
				bool IsFailed() const override { return false; }
			};
			struct Reader final : JPH::StreamIn {
				explicit Reader(const std::vector<uint8_t>& bytes) : Bytes(bytes) {}
				const std::vector<uint8_t>& Bytes;
				size_t Position = 0;
				bool Failed = false;
				void ReadBytes(void* data, size_t count) override {
					if (count > Bytes.size() - Position) { Failed = true; std::memset(data, 0, count); return; }
					std::memcpy(data, Bytes.data() + Position, count);
					Position += count;
				}
				bool IsEOF() const override { return Failed; }
				bool IsFailed() const override { return Failed; }
			};
			struct Entry {
				Key Id;
				std::vector<uint8_t> Bytes;
			};
			std::vector<Entry> m_Entries;
			size_t m_Bytes = 0;
		};

		JPH::Ref<JPH::Shape> BuildMeshShape(const ColliderDesc& c, const Vec3& scale, bool forceConvex) {
			const MeshAsset* asset = c.CustomMesh != 0 ? MeshLibrary::Get(c.CustomMesh) : nullptr;
			if (c.CustomMesh != 0 && !asset) return nullptr;
			const PrimitiveMeshData& mesh = asset ? asset->Data : CachedPrimitiveMesh(c.Mesh);
			if (c.Convex || forceConvex) {
				JPH::Array<JPH::Vec3> points;
				points.reserve(mesh.Vertices.size());
				Vec3 minPoint(std::numeric_limits<float>::max()), maxPoint(std::numeric_limits<float>::lowest());
				for (const MeshVertex& v : mesh.Vertices) {
					const Vec3 p = Vec3(v.Position[0], v.Position[1], v.Position[2]) * scale;
					points.push_back(ToJolt(p));
					minPoint = glm::min(minPoint, p);
					maxPoint = glm::max(maxPoint, p);
				}
				JPH::ConvexHullShapeSettings settings(points);
				if (JPH::ShapeSettings::ShapeResult result = settings.Create(); !result.HasError()) {
					return result.Get();
				}
				// Flat meshes (the Plane primitive) have no hull: approximate with a thin box.
				const Vec3 half = glm::max((maxPoint - minPoint) * 0.5f, Vec3(0.01f));
				JPH::Ref<JPH::Shape> box = CreateBox(half, c.Entity);
				if (!box) return nullptr;
				const Vec3 center = (maxPoint + minPoint) * 0.5f;
				return CreateOrNull(JPH::RotatedTranslatedShapeSettings(ToJolt(center), JPH::Quat::sIdentity(), box), c.Entity, "convex mesh");
			}

			JPH::VertexList vertices;
			vertices.reserve(mesh.Vertices.size());
			for (const MeshVertex& v : mesh.Vertices) {
				vertices.push_back(JPH::Float3(v.Position[0] * scale.x, v.Position[1] * scale.y, v.Position[2] * scale.z));
			}
			JPH::IndexedTriangleList triangles;
			triangles.reserve(mesh.Indices.size() / 3);
			for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3) {
				const bool reflected = (scale.x < 0) ^ (scale.y < 0) ^ (scale.z < 0);
				triangles.push_back(JPH::IndexedTriangle(mesh.Indices[i], mesh.Indices[i + (reflected ? 2 : 1)], mesh.Indices[i + (reflected ? 1 : 2)], 0));
			}
			return CreateOrNull(JPH::MeshShapeSettings(std::move(vertices), std::move(triangles)), c.Entity, "mesh");
		}

		JPH::Ref<JPH::Shape> CreateMeshShape(const ColliderDesc& c, const Vec3& scale, bool forceConvex) {
			// Meshes made by code change too often to be worth a copy.
			if (MeshLibrary::IsLiveRuntime(c.CustomMesh)) return BuildMeshShape(c, scale, forceConvex);
			const MeshAsset* asset = c.CustomMesh != 0 ? MeshLibrary::Get(c.CustomMesh) : nullptr;
			if (c.CustomMesh != 0 && !asset) return nullptr;
			static MeshShapeCache s_Cache;
			const MeshShapeCache::Key key{ c.CustomMesh, asset ? asset->Revision : 0,
				asset ? PrimitiveMeshType{} : c.Mesh, c.Convex || forceConvex, scale };
			if (JPH::Ref<JPH::Shape> shape = s_Cache.Find(key)) return shape;
			JPH::Ref<JPH::Shape> shape = BuildMeshShape(c, scale, forceConvex);
			// An offset box stands in for a flat convex mesh; its inner shape is not part of its own bytes.
			if (shape && (shape->GetSubType() == JPH::EShapeSubType::Mesh || shape->GetSubType() == JPH::EShapeSubType::ConvexHull)) {
				s_Cache.Store(key, *shape);
			}
			return shape;
		}

		// Leaf shape centred on the collider's own origin (Center is applied by the caller).
		JPH::Ref<JPH::Shape> CreateColliderShape(const ColliderDesc& c, bool dynamic, glm::quat& outAxisRotation) {
			outAxisRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
			const Vec3 scale = glm::abs(c.Scale);
			switch (c.Kind) {
			case ColliderKind::Box:
				return CreateBox(glm::abs(c.Size) * scale * 0.5f, c.Entity);
			case ColliderKind::Sphere: {
				const float radius = std::max(std::abs(c.Radius) * std::max({ scale.x, scale.y, scale.z }), 1e-3f);
				return CreateOrNull(JPH::SphereShapeSettings(radius), c.Entity, "sphere");
			}
			case ColliderKind::Capsule: {
				const int axis = static_cast<int>(c.Axis);
				const float radiusScale = std::max(scale[(axis + 1) % 3], scale[(axis + 2) % 3]);
				const float radius = std::max(std::abs(c.Radius) * radiusScale, 1e-3f);
				const float halfCylinder = std::abs(c.Height) * scale[axis] * 0.5f - radius;
				// Jolt capsules run along Y.
				if (c.Axis == CapsuleAxis::X) outAxisRotation = glm::angleAxis(glm::radians(-90.0f), Vec3(0.0f, 0.0f, 1.0f));
				else if (c.Axis == CapsuleAxis::Z) outAxisRotation = glm::angleAxis(glm::radians(90.0f), Vec3(1.0f, 0.0f, 0.0f));
				if (halfCylinder <= 1e-4f) {
					return CreateOrNull(JPH::SphereShapeSettings(radius), c.Entity, "capsule");
				}
				return CreateOrNull(JPH::CapsuleShapeSettings(halfCylinder, radius), c.Entity, "capsule");
			}
			case ColliderKind::Mesh:
				return CreateMeshShape(c, c.Scale, dynamic);
			}
			return nullptr;
		}
	}

	bool PhysicsWorld3D::Impl::CreateBody(EntityHandle owner, const BodyDesc& desc, const Pose& pose, BodyRecord& record) {
		const JPH::EMotionType motion = MotionTypeFor(desc);
		const bool dynamic = motion == JPH::EMotionType::Dynamic;

		bool allTriggers = !desc.Colliders.empty();
		float friction = 0.0f;
		float restitution = 0.0f;
		using ShapeParts = std::vector<std::pair<JPH::Ref<JPH::Shape>, std::pair<Vec3, glm::quat>>>;
		ShapeParts parts, sensorParts;
		for (const ColliderDesc& c : desc.Colliders) allTriggers = allTriggers && c.IsTrigger;
		for (const ColliderDesc& c : desc.Colliders) {
			if (dynamic && c.Kind == ColliderKind::Mesh && !c.Convex) {
				FNK_CORE_WARN_TAG("Physics3D", "Entity {}: a non-convex Mesh Collider 3D on a dynamic Rigidbody 3D uses its convex hull",
					static_cast<uint32_t>(entt::to_integral(c.Entity)));
			}
			glm::quat axisRotation;
			JPH::Ref<JPH::Shape> leaf = CreateColliderShape(c, dynamic, axisRotation);
			if (!leaf) continue;
			leaf->SetUserData(EntityToUserData(c.Entity));
			const Vec3 position = c.LocalPosition + c.LocalRotation * (c.Center * c.Scale);
			// A body is a sensor as a whole, so triggers beside solid colliders get their own.
			(c.IsTrigger && !allTriggers ? sensorParts : parts).push_back({ leaf, { position, c.LocalRotation * axisRotation } });
			if (c.IsTrigger && !allTriggers) continue;
			friction += c.Friction;
			restitution = std::max(restitution, c.Bounciness);
		}

		const auto combine = [owner](const ShapeParts& parts) -> JPH::Ref<JPH::Shape> {
			const auto& [first, firstTransform] = parts.front();
			const bool atOrigin = glm::length(firstTransform.first) < 1e-6f
				&& std::abs(firstTransform.second.w) >= 1.0f - 1e-7f;
			if (parts.size() == 1 && atOrigin) return first;
			if (parts.size() == 1) {
				return CreateOrNull(JPH::RotatedTranslatedShapeSettings(ToJolt(firstTransform.first), ToJolt(firstTransform.second), first), owner, "offset");
			}
			JPH::StaticCompoundShapeSettings compound;
			for (const auto& [leaf, transform] : parts) {
				compound.AddShape(ToJolt(transform.first), ToJolt(transform.second), leaf);
			}
			return CreateOrNull(compound, owner, "compound");
		};
		if (parts.empty()) allTriggers = false;
		else friction /= static_cast<float>(parts.size());
		JPH::Ref<JPH::Shape> shape = parts.empty() ? CreateOrNull(JPH::EmptyShapeSettings(), owner, "empty") : combine(parts);
		if (!shape) return false;

		const JPH::ObjectLayer layer = motion == JPH::EMotionType::Static ? Layers::NonMoving : Layers::Moving;
		JPH::BodyCreationSettings settings(shape, ToJolt(pose.Position), ToJolt(pose.Rotation), motion, layer);
		settings.mUserData = EntityToUserData(owner);
		settings.mIsSensor = allTriggers;
		// Lets kinematic triggers see static geometry too.
		settings.mCollideKinematicVsNonDynamic = allTriggers;
		settings.mFriction = parts.empty() ? 0.5f : friction;
		settings.mRestitution = restitution;
		if (desc.HasRigidbody) {
			const Rigidbody3DComponent& rb = desc.Rigidbody;
			settings.mLinearDamping = std::max(rb.LinearDrag, 0.0f);
			settings.mAngularDamping = std::max(rb.AngularDrag, 0.0f);
			settings.mGravityFactor = rb.GravityScale;
			settings.mMotionQuality = rb.ContinuousCollision ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
			// Levels are built from many separate boxes; without this, a body rolling across a seam between
			// two flush surfaces catches on the internal edge and hops.
			settings.mEnhancedInternalEdgeRemoval = dynamic;
			if (dynamic) {
				settings.mAllowedDOFs = static_cast<JPH::EAllowedDOFs>(AllowedDofMask(rb));
			}
		}
		const float mass = desc.HasRigidbody ? std::max(desc.Rigidbody.Mass, 1e-4f) : 1.0f;
		if (dynamic && !parts.empty()) {
			settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
			settings.mMassPropertiesOverride.mMass = mass;
		}
		else if (motion != JPH::EMotionType::Static) {
			// Empty and triangle-mesh shapes have no volume to derive mass from.
			settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
			settings.mMassPropertiesOverride.SetMassAndInertiaOfSolidBox(JPH::Vec3::sReplicate(1.0f), mass);
		}

		JPH::BodyInterface& bodies = System.GetBodyInterface();
		const JPH::BodyID id = bodies.CreateAndAddBody(settings,
			motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
		if (id.IsInvalid()) return false;
		record.Id = id;
		record.Motion = motion;
		record.Desc = desc;
		record.KinematicMoving = false;
		record.Interpolate = dynamic && desc.HasRigidbody && desc.Rigidbody.Interpolate;
		record.ResetInterpolation(pose.Position, pose.Rotation);
		using Motion = Simulation::BodyOwner::Motion;
		Shared->SetBodyOwner(id, *this, owner, motion == JPH::EMotionType::Static ? Motion::Static : Motion::Moving);

		if (JPH::Ref<JPH::Shape> sensorShape = sensorParts.empty() ? nullptr : combine(sensorParts)) {
			JPH::BodyCreationSettings sensor(sensorShape, ToJolt(pose.Position), ToJolt(pose.Rotation),
				motion == JPH::EMotionType::Static ? JPH::EMotionType::Static : JPH::EMotionType::Kinematic, layer);
			sensor.mUserData = EntityToUserData(owner);
			sensor.mIsSensor = true;
			sensor.mCollideKinematicVsNonDynamic = true;
			sensor.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
			sensor.mMassPropertiesOverride.SetMassAndInertiaOfSolidBox(JPH::Vec3::sReplicate(1.0f), 1.0f);
			record.Sensor = bodies.CreateAndAddBody(sensor,
				motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
			if (record.Sensor.IsInvalid()) {
				FNK_CORE_WARN_TAG("Physics3D", "Body limit reached; the trigger colliders of entity {} stay inactive", static_cast<uint32_t>(entt::to_integral(owner)));
			}
			else {
				Shared->SetBodyOwner(record.Sensor, *this, owner, motion == JPH::EMotionType::Static ? Motion::Static : Motion::Moving);
				Shared->OwnPairs.insert(SortedPairKey(record.Id, record.Sensor));
			}
		}
		return true;
	}

	void PhysicsWorld3D::Impl::FollowSensors() {
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		for (const BodyRecord* record : SensorBodies) {
			JPH::RVec3 position, sensorPosition;
			JPH::Quat rotation, sensorRotation;
			bodies.GetPositionAndRotation(record->Id, position, rotation);
			bodies.GetPositionAndRotation(record->Sensor, sensorPosition, sensorRotation);
			const bool active = bodies.IsActive(record->Id);
			if (!active && position == sensorPosition && rotation == sensorRotation) {
				if (bodies.IsActive(record->Sensor)) bodies.SetLinearAndAngularVelocity(record->Sensor, JPH::Vec3::sZero(), JPH::Vec3::sZero());
				continue;
			}
			bodies.SetPositionAndRotation(record->Sensor, position, rotation, JPH::EActivation::Activate);
			// Carries it along over the collision steps within one fixed step.
			bodies.SetLinearAndAngularVelocity(record->Sensor,
				bodies.GetPointVelocity(record->Id, bodies.GetCenterOfMassPosition(record->Sensor)), bodies.GetAngularVelocity(record->Id));
		}
	}

	void PhysicsWorld3D::Impl::ShiftBodies(entt::registry& registry, const glm::dvec3& delta) {
		const auto moved = [&delta](const Vec3& position) { return Vec3(glm::dvec3(position) - delta); };
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		for (auto& [owner, record] : Bodies) {
			for (const JPH::BodyID id : { record.Id, record.Sensor }) {
				if (id.IsInvalid()) continue;
				const Vec3 position = moved(FromJolt(JPH::Vec3(bodies.GetPosition(id))));
				bodies.SetPosition(id, JPH::RVec3(ToJolt(position)), JPH::EActivation::DontActivate);
			}
			record.PreviousPosition = moved(record.PreviousPosition);
			record.CurrentPosition = moved(record.CurrentPosition);
			for (glm::mat4* world : { &record.LastWorld, &record.PresentedWorld }) (*world)[3] = glm::vec4(moved(Vec3((*world)[3])), 1.0f);
		}
		for (auto& [key, joint] : Joints) {
			if (joint.Connected == entt::null) joint.ConnectedAnchor = moved(joint.ConnectedAnchor);
			// The world is Jolt's fixed body at zero with an invalid id: this moves only the anchor on its side.
			if (joint.Constraint && joint.BodyB.IsInvalid()) joint.Constraint->NotifyShapeChanged(JPH::BodyID(), ToJolt(Vec3(delta)));
		}
		for (auto& pair : Shared->ActivePairs | std::views::values) {
			const Simulation::BodyOwner* owner = Shared->FindBodyOwner(pair.A);
			if (owner && owner->World == this) pair.Point = moved(pair.Point);
		}
		(void)registry;
	}

	bool PhysicsWorld3D::Impl::IsEnabled(const entt::registry& registry, EntityHandle entity) const {
		return !registry.any_of<DisabledTag, InheritedDisabledTag>(entity);
	}

	EntityHandle PhysicsWorld3D::Impl::FindOwner(const entt::registry& registry, EntityHandle entity) const {
		if (registry.all_of<Rigidbody3DComponent, Transform3DComponent>(entity)) return entity;
		constexpr int k_MaxDepth = 1024;
		const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(entity);
		for (int depth = 0; hierarchy && hierarchy->Parent != entt::null && depth < k_MaxDepth; ++depth) {
			const EntityHandle parent = hierarchy->Parent;
			if (!registry.valid(parent)) break;
			if (registry.all_of<Rigidbody3DComponent, Transform3DComponent>(parent) && IsEnabled(registry, parent)) {
				return parent;
			}
			hierarchy = registry.try_get<HierarchyComponent>(parent);
		}
		return entity;
	}

	bool PhysicsWorld3D::Impl::RefreshOwnership(entt::registry& registry) {
		bool changed = false;
		size_t index = 0;
		for (auto [entity, hierarchy] : registry.view<HierarchyComponent>().each()) {
			const std::pair snapshot{ entity, hierarchy.Parent };
			if (index == HierarchySnapshots.size()) {
				HierarchySnapshots.push_back(snapshot);
				changed = true;
			} else if (HierarchySnapshots[index] != snapshot) {
				HierarchySnapshots[index] = snapshot;
				changed = true;
			}
			++index;
		}
		changed = changed || index != HierarchySnapshots.size();
		HierarchySnapshots.resize(index);
		index = 0;
		for (auto entity : registry.view<Rigidbody3DComponent, Transform3DComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>)) {
			if (index == RigidbodyOwners.size()) {
				RigidbodyOwners.push_back(entity);
				changed = true;
			} else if (RigidbodyOwners[index] != entity) {
				RigidbodyOwners[index] = entity;
				changed = true;
			}
			++index;
		}
		changed = changed || index != RigidbodyOwners.size();
		RigidbodyOwners.resize(index);
		return changed;
	}

	void PhysicsWorld3D::Impl::InvalidateOwner(EntityHandle owner) {
		if (const auto found = Desired.find(owner); found != Desired.end()) found->second.Dirty = true;
	}

	const glm::mat4& PhysicsWorld3D::Impl::GetInverseFrame(BodyDesc& body, const glm::mat4& world) {
		if (!body.FrameValid || body.FrameWorld != world) {
			const Pose pose = DecomposePose(world);
			body.InverseFrame = glm::inverse(glm::translate(glm::mat4(1.0f), pose.Position) * glm::mat4_cast(pose.Rotation));
			body.FrameWorld = world;
			body.FrameValid = true;
			++SyncStats.OwnerFramesRecomputed;
		}
		return body.InverseFrame;
	}

	template <typename TCollider, typename TFill>
	void PhysicsWorld3D::Impl::GatherColliders(entt::registry& registry, ColliderKind kind, bool ownershipChanged, TFill&& fill) {
		auto& snapshots = ColliderSnapshots[static_cast<size_t>(kind)];
		size_t index = 0;
		auto view = registry.view<TCollider, Transform3DComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>);
		for (auto [entity, collider, transform] : view.each()) {
			if (index == snapshots.size()) snapshots.emplace_back();
			auto& cached = snapshots[index++];
			const bool newEntity = cached.Entity != entity;
			EntityHandle owner = cached.Owner;
			if (newEntity || ownershipChanged) {
				owner = FindOwner(registry, entity);
				++SyncStats.OwnerSearches;
			}
			const bool newOwner = newEntity || cached.Owner != owner;
			// The last sync touched this collider's body, so it still exists.
			BodyDesc& body = newOwner ? TouchDesired(owner) : *cached.Body;
			body.SyncStamp = DesiredStamp;
			static_assert(std::is_trivially_copyable_v<TCollider> && sizeof(TCollider) <= sizeof(cached.Component));
			// Nearly every collider of a level: neither its settings nor its place on the body changed since the last sync.
			// A mesh can be reloaded behind the component, so meshes always take the full path.
			if (!newOwner && kind != ColliderKind::Mesh && std::memcmp(cached.Component.data(), &collider, sizeof(TCollider)) == 0) {
				if (owner == entity) {
					// Moving a body moves its own collider along; only turning or scaling it touches the scale.
					if (std::memcmp(&cached.World, &transform.WorldMatrix, 3 * sizeof(glm::vec4)) == 0) continue;
					if (Near(DecomposeScale(transform.WorldMatrix), cached.Desc.Scale)) {
						++SyncStats.ColliderPosesRecomputed;
						cached.World = transform.WorldMatrix;
						continue;
					}
				}
				else if (std::memcmp(&cached.World, &transform.WorldMatrix, sizeof(glm::mat4)) == 0
					&& std::memcmp(&cached.OwnerWorld, &registry.get<Transform3DComponent>(owner).WorldMatrix, sizeof(glm::mat4)) == 0) {
					continue;
				}
			}
			if (newOwner) {
				InvalidateOwner(cached.Owner);
				body.Dirty = true;
			}
			ColliderDesc desc;
			desc.Entity = entity;
			desc.Kind = kind;
			desc.Center = collider.Center;
			desc.IsTrigger = collider.IsTrigger;
			desc.Friction = collider.Friction;
			desc.Bounciness = collider.Bounciness;
			fill(entity, collider, desc);
			desc.Scale = cached.Desc.Scale;
			desc.LocalPosition = cached.Desc.LocalPosition;
			desc.LocalRotation = cached.Desc.LocalRotation;

			const glm::mat4& ownerWorld = registry.get<Transform3DComponent>(owner).WorldMatrix;
			if (owner == entity) {
				if (newOwner || glm::mat3(cached.World) != glm::mat3(transform.WorldMatrix)) {
					desc.Scale = DecomposeScale(transform.WorldMatrix);
					desc.LocalPosition = Vec3(0.0f);
					desc.LocalRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
					++SyncStats.ColliderPosesRecomputed;
				}
			} else if (newOwner || cached.World != transform.WorldMatrix || cached.OwnerWorld != ownerWorld) {
				const glm::mat4 relative = GetInverseFrame(body, ownerWorld) * transform.WorldMatrix;
				// Rigid motion moves every child together and leaves its body-space shape unchanged.
				if (newOwner || !Near(relative, cached.Relative)) {
					const Pose pose = DecomposePose(relative);
					desc.Scale = pose.Scale;
					desc.LocalPosition = pose.Position;
					desc.LocalRotation = pose.Rotation;
					cached.Relative = relative;
					++SyncStats.ColliderPosesRecomputed;
				}
			}
			if (newOwner || !SameCollider(cached.Desc, desc)) {
				cached.Desc = desc;
				body.Dirty = true;
			}
			std::memcpy(cached.Component.data(), &collider, sizeof(TCollider));
			cached.Entity = entity;
			cached.Owner = owner;
			cached.Body = &body;
			cached.World = transform.WorldMatrix;
			cached.OwnerWorld = ownerWorld;
		}
		for (size_t removed = index; removed < snapshots.size(); ++removed) InvalidateOwner(snapshots[removed].Owner);
		snapshots.resize(index);
	}

	BodyDesc& PhysicsWorld3D::Impl::TouchDesired(EntityHandle owner) {
		const auto [found, inserted] = Desired.try_emplace(owner);
		if (inserted) BodyLinksValid = false;
		BodyDesc& desc = found->second;
		desc.SyncStamp = DesiredStamp;
		return desc;
	}

	void PhysicsWorld3D::Impl::BuildDesiredBodies(entt::registry& registry) {
		++DesiredStamp;
		const bool ownershipChanged = RefreshOwnership(registry);
		if (ownershipChanged) {
			RigidbodyDescs.clear();
			for (EntityHandle entity : RigidbodyOwners) RigidbodyDescs.push_back(&TouchDesired(entity));
		}
		for (size_t i = 0; i < RigidbodyOwners.size(); ++i) {
			const auto& rb = registry.get<Rigidbody3DComponent>(RigidbodyOwners[i]);
			BodyDesc& desc = *RigidbodyDescs[i];
			desc.SyncStamp = desc.RigidbodyStamp = DesiredStamp;
			if (!desc.HasRigidbody || !SameRigidbody(desc.Rigidbody, rb)) {
				desc.HasRigidbody = true;
				desc.Rigidbody = rb;
				desc.Dirty = true;
			}
		}
		GatherColliders<BoxCollider3DComponent>(registry, ColliderKind::Box, ownershipChanged,
			[](EntityHandle, const BoxCollider3DComponent& c, ColliderDesc& d) { d.Size = c.Size; });
		GatherColliders<SphereCollider3DComponent>(registry, ColliderKind::Sphere, ownershipChanged,
			[](EntityHandle, const SphereCollider3DComponent& c, ColliderDesc& d) { d.Radius = c.Radius; });
		GatherColliders<CapsuleCollider3DComponent>(registry, ColliderKind::Capsule, ownershipChanged,
			[](EntityHandle, const CapsuleCollider3DComponent& c, ColliderDesc& d) {
				d.Radius = c.Radius;
				d.Height = c.Height;
				d.Axis = c.Direction;
			});
		GatherColliders<MeshCollider3DComponent>(registry, ColliderKind::Mesh, ownershipChanged,
			[&registry](EntityHandle entity, const MeshCollider3DComponent& c, ColliderDesc& d) {
				const MeshRendererComponent* renderer = c.UseMeshRenderer ? registry.try_get<MeshRendererComponent>(entity) : nullptr;
				d.Mesh = renderer ? renderer->Mesh : c.Mesh;
				d.CustomMesh = renderer ? renderer->CustomMesh : c.CustomMesh;
				if (const MeshAsset* asset = MeshLibrary::Get(d.CustomMesh)) d.CustomMeshRevision = asset->Revision;
				d.Convex = c.Convex;
			});
		bool anyDirty = false;
		// The links hold the same entries in one array; the map is only walked when one of them changed or went.
		if (BodyLinksValid && std::ranges::all_of(BodyLinks, [&](const BodyLink& link) {
			return link.Desc->SyncStamp == DesiredStamp && !link.Desc->Dirty
				&& (!link.Desc->HasRigidbody || link.Desc->RigidbodyStamp == DesiredStamp);
		})) return;
		for (auto it = Desired.begin(); it != Desired.end();) {
			BodyDesc& desc = it->second;
			if (desc.SyncStamp != DesiredStamp) {
				BodyLinksValid = false;
				it = Desired.erase(it);
				continue;
			}
			++it;
			if (desc.HasRigidbody && desc.RigidbodyStamp != DesiredStamp) {
				desc.HasRigidbody = false;
				desc.Dirty = true;
			}
			if (!desc.Dirty) continue;
			desc.Colliders.clear();
			anyDirty = true;
		}
		if (!anyDirty) return;
		for (const auto& snapshots : ColliderSnapshots) {
			for (const auto& cached : snapshots) {
				if (cached.Body->Dirty) cached.Body->Colliders.push_back(cached.Desc);
			}
		}
		for (BodyDesc& desc : Desired | std::views::values) {
			if (!desc.Dirty) continue;
			desc.Dirty = false;
			desc.Revision = DesiredStamp;
			++SyncStats.BodyDescriptionsRebuilt;
			if (desc.Colliders.size() < 2) continue;
			std::sort(desc.Colliders.begin(), desc.Colliders.end(), [](const ColliderDesc& a, const ColliderDesc& b) {
				if (a.Entity != b.Entity) return entt::to_integral(a.Entity) < entt::to_integral(b.Entity);
				return a.Kind < b.Kind;
			});
			++SyncStats.CompoundSorts;
		}
	}

	void PhysicsWorld3D::Impl::Sync(Scene& scene, float dt) {
		SyncStats = {};
		if (OwningScene != &scene) {
			Desired.clear();
			for (auto& snapshots : ColliderSnapshots) snapshots.clear();
			HierarchySnapshots.clear();
			RigidbodyOwners.clear();
			BodyLinksValid = false;
		}
		OwningScene = &scene;
		entt::registry& registry = scene.GetRegistry();
		BuildDesiredBodies(registry);
		JPH::BodyInterface& bodies = System.GetBodyInterface();

		DynamicBodies.clear();
		SensorBodies.clear();
		if (!BodyLinksValid) {
			for (auto it = Bodies.begin(); it != Bodies.end();) {
				if (!registry.valid(it->first) || !Desired.contains(it->first)) {
					DestroyBody(it->second, true);
					it = Bodies.erase(it);
				}
				else {
					++it;
				}
			}
			BodyLinks.clear();
			for (auto& [owner, desc] : Desired) {
				const auto found = Bodies.find(owner);
				BodyLinks.push_back({ owner, &desc, found == Bodies.end() ? nullptr : &found->second });
			}
		}
		// Valid again once this sync got through.
		BodyLinksValid = false;

		size_t created = 0;
		// Other scenes share the simulation. Recheck capacity on the next sync,
		// and when replacing an existing body frees a slot during this sync.
		bool full = BodyLimitReported && System.GetNumBodies() >= System.GetMaxBodies();
		size_t deferred = 0;
		for (BodyLink& link : BodyLinks) {
			if (full && !link.Record) {
				++deferred;
				continue;
			}
			const EntityHandle owner = link.Owner;
			const BodyDesc& desc = *link.Desc;
			const glm::mat4& world = registry.get<Transform3DComponent>(owner).WorldMatrix;
			if (!link.Record || (link.Record->Desc.Revision != desc.Revision && !SameBody(link.Record->Desc, desc))) {
				JPH::Vec3 linear = JPH::Vec3::sZero();
				JPH::Vec3 angular = JPH::Vec3::sZero();
				bool hadBody = false;
				if (link.Record) {
					bodies.GetLinearAndAngularVelocity(link.Record->Id, linear, angular);
					DestroyBody(*link.Record, false);
					full = false;
					hadBody = true;
				}
				BodyRecord record;
				if (!CreateBody(owner, desc, DecomposePose(world), record)) {
					full = System.GetNumBodies() >= System.GetMaxBodies();
					if (full) ++deferred;
					if (link.Record) Bodies.erase(owner);
					link.Record = nullptr;
					continue;
				}
				record.LastWorld = world;
				if (hadBody && record.Motion == JPH::EMotionType::Dynamic) {
					bodies.SetLinearAndAngularVelocity(record.Id, linear, angular);
				}
				link.Record = &(Bodies[owner] = std::move(record));
				++created;
				continue;
			}

			BodyRecord& record = *link.Record;
			record.Desc.Revision = desc.Revision;
			if ((record.Presented && SamePose(record.PresentedWorld, world)) || SamePose(record.LastWorld, world)) {
				if (record.KinematicMoving) {
					bodies.SetLinearAndAngularVelocity(record.Id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
					record.KinematicMoving = false;
				}
				continue;
			}
			// Moved by a script, the inspector or a parent: follow the Transform3D.
			++SyncStats.ExternalPoseChanges;
			const Pose pose = DecomposePose(world);
			if (record.Motion == JPH::EMotionType::Kinematic && dt > 0.0f) {
				bodies.MoveKinematic(record.Id, ToJolt(pose.Position), ToJolt(pose.Rotation), dt);
				record.KinematicMoving = true;
			}
			else {
				bodies.SetPositionAndRotation(record.Id, ToJolt(pose.Position), ToJolt(pose.Rotation),
					record.Motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
			}
			record.LastWorld = world;
			record.ResetInterpolation(pose.Position, pose.Rotation);
		}

		if (deferred && !BodyLimitReported) {
			FNK_CORE_WARN_TAG("Physics3D", "Body limit reached, deferred creation for {} entities", deferred);
		}
		BodyLimitReported = deferred != 0;

		const auto& layerSettings = GetPhysicsLayerSettings();
		const bool matrixChanged = LayerSettings.CollisionMasks != layerSettings.CollisionMasks;
		LayerSettings.CollisionMasks = layerSettings.CollisionMasks;
		// A new body concerns its own scene; a changed matrix or a relayered body every scene.
		bool newLayers = false;
		bool filtersChanged = matrixChanged;
		for (const BodyLink& link : BodyLinks) {
			if (!link.Record) continue;
			if (link.Record->Motion == JPH::EMotionType::Dynamic) DynamicBodies.emplace_back(link.Owner, link.Record);
			if (!link.Record->Sensor.IsInvalid() && link.Record->Motion != JPH::EMotionType::Static) SensorBodies.push_back(link.Record);
			const uint64_t layer = GetEntityPhysicsLayer(registry, link.Owner);
			if (!link.Record->Sensor.IsInvalid()) BodyLayers[link.Record->Sensor.GetIndex()] = layer;
			auto& previous = BodyLayers[link.Record->Id.GetIndex()];
			if (previous != layer) (link.Record->HasLayer ? filtersChanged : newLayers) = true;
			link.Record->HasLayer = true;
			previous = layer;
		}
		if (filtersChanged) {
			// A changed static body's layer must also recheck sleeping dynamic neighbours.
			Shared->RefilterAll();
		}
		else if (newLayers) {
			for (const auto& [owner, record] : Bodies) {
				bodies.InvalidateContactCache(record.Id);
				if (record.Motion != JPH::EMotionType::Static) bodies.ActivateBody(record.Id);
				if (record.Sensor.IsInvalid()) continue;
				bodies.InvalidateContactCache(record.Sensor);
				if (record.Motion != JPH::EMotionType::Static) bodies.ActivateBody(record.Sensor);
			}
		}
		FollowSensors();

		if (created > 16) {
			System.OptimizeBroadPhase();
		}

		BodyLinksValid = true;
		SyncJoints(registry);
	}

	// Physics ancestors must already have their new locals; intermediate nodes may still have stale world caches.
	void PhysicsWorld3D::Impl::ApplyWorldPose(entt::registry& registry, EntityHandle owner, Transform3DComponent& transform,
		const Vec3& worldPosition, const glm::quat& worldRotation) {
		// Const: the mutable lookup creates a missing pool, and root bodies come here from several threads.
		const HierarchyComponent* hierarchy = std::as_const(registry).try_get<HierarchyComponent>(owner);
		if (!hierarchy || !registry.valid(hierarchy->Parent)) {
			transform.Position = worldPosition;
			transform.SetLocalRotationQuat(worldRotation);
			transform.WorldMatrix = transform.GetCachedLocalMatrix();
			return;
		}
		const glm::mat4 parentWorld = Transform3DHierarchySystem::ComputeWorldMatrix(registry, hierarchy->Parent);
		const Vec3 worldScale = DecomposePose(transform.WorldMatrix).Scale;
		const glm::mat4 world = glm::scale(glm::translate(glm::mat4(1.0f), worldPosition) * glm::mat4_cast(worldRotation), worldScale);
		Vec3 localPosition, localRotation, localScale;
		Transform3DComponent::Decompose(glm::inverse(parentWorld) * world, localPosition, localRotation, localScale);
		transform.Position = localPosition;
		transform.Rotation = localRotation;
		transform.WorldMatrix = parentWorld * transform.GetLocalMatrix();
	}

	void PhysicsWorld3D::Impl::QueuePoseUpdate(const entt::registry& registry, EntityHandle owner, BodyRecord& record) {
		int depth = 0;
		EntityHandle ancestor = owner;
		while (depth < 1024 && registry.valid(ancestor)) {
			const auto* hierarchy = registry.try_get<HierarchyComponent>(ancestor);
			if (!hierarchy || !registry.valid(hierarchy->Parent)) break;
			ancestor = hierarchy->Parent;
			++depth;
		}
		PoseUpdates.push_back({ owner, &record, depth });
	}

	bool PhysicsWorld3D::Impl::SettledRootPose(const entt::registry& registry, EntityHandle owner,
		const Transform3DComponent& transform, const BodyRecord& record) {
		const auto* hierarchy = registry.try_get<HierarchyComponent>(owner);
		if (hierarchy && registry.valid(hierarchy->Parent)) return false;
		return transform.WorldMatrix == record.LastWorld && transform.CachedLocalValid
			&& transform.Position == transform.CachedPosition && transform.Rotation == transform.CachedRotation
			&& transform.Scale == transform.CachedScale && transform.CachedLocalMatrix == transform.WorldMatrix;
	}

	void PhysicsWorld3D::Impl::ApplyPoseUpdates(entt::registry& registry, bool presenting, float alpha) {
		const auto shallower = [](const BodyPoseUpdate& a, const BodyPoseUpdate& b) { return a.HierarchyDepth < b.HierarchyDepth; };
		if (!std::is_sorted(PoseUpdates.begin(), PoseUpdates.end(), shallower)) std::sort(PoseUpdates.begin(), PoseUpdates.end(), shallower);
		const auto apply = [&](const BodyPoseUpdate& update) {
			BodyRecord& record = *update.Record;
			auto& transform = registry.get<Transform3DComponent>(update.Owner);
			const bool interpolate = presenting && record.Interpolate;
			const Vec3 position = interpolate ? glm::mix(record.PreviousPosition, record.CurrentPosition, alpha) : record.CurrentPosition;
			const glm::quat rotation = interpolate ? glm::slerp(record.PreviousRotation, record.CurrentRotation, alpha) : record.CurrentRotation;
			ApplyWorldPose(registry, update.Owner, transform, position, rotation);
			if (presenting) {
				record.PresentedWorld = transform.WorldMatrix;
				record.Presented = true;
			}
			else {
				record.LastWorld = transform.WorldMatrix;
				record.Presented = false;
			}
		};
		SyncStats.PoseWrites += PoseUpdates.size();
		// Bodies without a parent touch nothing but themselves.
		const size_t roots = static_cast<size_t>(std::ranges::find_if(PoseUpdates, [](const BodyPoseUpdate& update) { return update.HierarchyDepth > 0; }) - PoseUpdates.begin());
		size_t applied = 0;
		constexpr size_t k_ParallelPoses = 512;
		if (roots >= k_ParallelPoses && JobSystem::GetWorkerCount() > 1) {
			ParallelFor(0, roots, [&](size_t i) { apply(PoseUpdates[i]); }, std::max<size_t>(128, roots / 32));
			applied = roots;
		}
		for (; applied < PoseUpdates.size(); ++applied) apply(PoseUpdates[applied]);
	}

	void PhysicsWorld3D::Impl::WriteBack(Scene& scene) {
		entt::registry& registry = scene.GetRegistry();
		const JPH::BodyInterface& bodies = System.GetBodyInterface();
		FollowSensors();
		PoseUpdates.clear();
		for (const auto& [owner, body] : DynamicBodies) {
			BodyRecord& record = *body;
			if (!registry.valid(owner)) continue;
			auto* transform = registry.try_get<Transform3DComponent>(owner);
			if (!transform) continue;
			const bool active = bodies.IsActive(record.Id);
			// A body can wake, move and sleep again between two writebacks.
			auto& activation = Shared->ActivatedSinceWriteBack[record.Id.GetIndex()];
			const bool activated = activation.load(std::memory_order_acquire)
				&& activation.exchange(false, std::memory_order_acq_rel);
			const bool unchangedSleeping = !active && !record.WasActive && !activated;
			record.PreviousPosition = record.CurrentPosition;
			record.PreviousRotation = record.CurrentRotation;
			if (!unchangedSleeping) {
				JPH::RVec3 position;
				JPH::Quat rotation;
				bodies.GetPositionAndRotation(record.Id, position, rotation);
				record.CurrentPosition = FromJolt(JPH::Vec3(position));
				record.CurrentRotation = glm::normalize(FromJolt(rotation));
			}
			else ++SyncStats.SleepingPoseReadsSkipped;
			record.WasActive = active;
			if (!active) {
				// Asleep: settle the interpolation onto the final resting pose.
				record.PreviousPosition = record.CurrentPosition;
				record.PreviousRotation = record.CurrentRotation;
			}
			if (unchangedSleeping && SettledRootPose(registry, owner, *transform, record)) {
				record.Presented = false;
				continue;
			}
			QueuePoseUpdate(registry, owner, record);
		}
		ApplyPoseUpdates(registry, false);
	}

	void PhysicsWorld3D::Impl::Present(Scene& scene, float alpha) {
		entt::registry& registry = scene.GetRegistry();
		alpha = std::clamp(alpha, 0.0f, 1.0f);
		PoseUpdates.clear();
		for (const auto& [owner, body] : DynamicBodies) {
			BodyRecord& record = *body;
			if (!registry.valid(owner)) continue;
			auto* transform = registry.try_get<Transform3DComponent>(owner);
			if (!transform) continue;
			// A script moved it since the last step: show that, don't blend over it.
			if (!(record.Presented && SamePose(record.PresentedWorld, transform->WorldMatrix)) && !SamePose(record.LastWorld, transform->WorldMatrix)) {
				++SyncStats.PresentSkips;
				continue;
			}
			if (!record.WasActive && SettledRootPose(registry, owner, *transform, record)) continue;
			// Non-interpolating children must keep their physics pose while an ancestor interpolates.
			QueuePoseUpdate(registry, owner, record);
		}
		ApplyPoseUpdates(registry, true, alpha);
	}

	const PhysicsWorld3D::Impl::BodyRecord* PhysicsWorld3D::Impl::FindRecord(EntityHandle owner) const {
		auto it = Bodies.find(owner);
		return it == Bodies.end() ? nullptr : &it->second;
	}

	float PhysicsWorld3D::Impl::GetMass(JPH::BodyID id) const {
		JPH::BodyLockRead lock(System.GetBodyLockInterface(), id);
		if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return 0.0f;
		const float inverseMass = lock.GetBody().GetMotionProperties()->GetInverseMass();
		return inverseMass > 0.0f ? 1.0f / inverseMass : 0.0f;
	}
} // namespace Funke

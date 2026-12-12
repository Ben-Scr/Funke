#include "pch.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics/PhysicsLayers.hpp"

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Time.hpp"
#include "Core/ThreadingSettings.hpp"
#if FUNKE_WITH_APPLICATION
#include "Core/Application.hpp"
#endif
#include "Graphics/MeshAsset.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <mutex>
#include <ranges>
#include <thread>
#include <unordered_map>
#include <vector>

namespace Funke {
	namespace {
		namespace Layers {
			constexpr JPH::ObjectLayer NonMoving = 0;
			constexpr JPH::ObjectLayer Moving = 1;
		}

		namespace BroadPhaseLayers {
			constexpr JPH::BroadPhaseLayer NonMoving(0);
			constexpr JPH::BroadPhaseLayer Moving(1);
		}

		class BroadPhaseLayerMap final : public JPH::BroadPhaseLayerInterface {
		public:
			JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
			JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
				return layer == Layers::NonMoving ? BroadPhaseLayers::NonMoving : BroadPhaseLayers::Moving;
			}
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
			const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
				return layer == BroadPhaseLayers::NonMoving ? "NonMoving" : "Moving";
			}
#endif
		};

		class ObjectVsBroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
		public:
			bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhaseLayer) const override {
				return layer != Layers::NonMoving || broadPhaseLayer == BroadPhaseLayers::Moving;
			}
		};

		class ObjectLayerPairs final : public JPH::ObjectLayerPairFilter {
		public:
			bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
				return a != Layers::NonMoving || b == Layers::Moving;
			}
		};

		void JoltTrace(const char* format, ...) {
			char buffer[1024];
			va_list args;
			va_start(args, format);
			std::vsnprintf(buffer, sizeof(buffer), format, args);
			va_end(args);
			FNK_CORE_WARN_TAG("Physics3D", "Jolt: {}", buffer);
		}

		// Type registration is process-wide and never undone; the job system and temp allocator live
		// while any world does and are shared, since worlds only step on the main thread.
		struct JoltRuntime {
			std::unique_ptr<JPH::TempAllocator> TempAllocator;
			std::unique_ptr<JPH::JobSystem> JobSystem;
		};

		std::mutex s_RuntimeMutex;
		int s_RuntimeRefs = 0;
		std::unique_ptr<JoltRuntime> s_Runtime;

		JoltRuntime& AcquireRuntime() {
			static std::once_flag s_TypesRegistered;
			std::call_once(s_TypesRegistered, [] {
				JPH::RegisterDefaultAllocator();
				JPH::Trace = &JoltTrace;
				JPH::Factory::sInstance = new JPH::Factory();
				JPH::RegisterTypes();
			});

			std::lock_guard lock(s_RuntimeMutex);
			if (s_RuntimeRefs++ == 0) {
				s_Runtime = std::make_unique<JoltRuntime>();
				s_Runtime->TempAllocator = std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(16 * 1024 * 1024);
#if defined(__EMSCRIPTEN__)
				s_Runtime->JobSystem = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
#else
				ThreadingSettings threading;
#if FUNKE_WITH_APPLICATION
				if (const auto* app = Application::GetInstance()) threading = app->GetEffectiveThreadingSettings();
#endif
				const int workerThreads = threading.ResolvePhysics3DWorkers(std::thread::hardware_concurrency());
				if (workerThreads == 0) s_Runtime->JobSystem = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
				else s_Runtime->JobSystem = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, workerThreads);
#endif
			}
			return *s_Runtime;
		}

		void ReleaseRuntime() {
			std::lock_guard lock(s_RuntimeMutex);
			if (--s_RuntimeRefs == 0) {
				s_Runtime.reset();
			}
		}

		JPH::Vec3 ToJolt(const Vec3& v) { return JPH::Vec3(v.x, v.y, v.z); }
		JPH::Quat ToJolt(const glm::quat& q) { return JPH::Quat(q.x, q.y, q.z, q.w).Normalized(); }
		Vec3 FromJolt(JPH::Vec3Arg v) { return { v.GetX(), v.GetY(), v.GetZ() }; }
		glm::quat FromJolt(JPH::QuatArg q) { return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ()); }

		uint64_t EntityToUserData(EntityHandle entity) { return static_cast<uint64_t>(entt::to_integral(entity)) + 1; }
		EntityHandle UserDataToEntity(uint64_t data) {
			return data == 0 ? entt::null : static_cast<EntityHandle>(static_cast<entt::id_type>(data - 1));
		}

		struct Pose {
			Vec3 Position{ 0.0f };
			glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
			Vec3 Scale{ 1.0f };
		};

		// DecomposePose(matrix).Scale without the rotation work; Sync needs only the scale for most colliders.
		Vec3 DecomposeScale(const glm::mat4& matrix) {
			const Vec3 axes[3] = { Vec3(matrix[0]), Vec3(matrix[1]), Vec3(matrix[2]) };
			Vec3 scale{ glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]) };
			if (glm::dot(glm::cross(axes[0], axes[1]), axes[2]) < 0.0f) {
				scale.x = -scale.x;
			}
			return scale;
		}

		Pose DecomposePose(const glm::mat4& matrix) {
			Pose pose;
			pose.Position = Vec3(matrix[3]);
			Vec3 axes[3] = { Vec3(matrix[0]), Vec3(matrix[1]), Vec3(matrix[2]) };
			pose.Scale = DecomposeScale(matrix);
			for (int i = 0; i < 3; ++i) {
				if (std::abs(pose.Scale[i]) < 1e-8f) {
					return pose; // Degenerate basis: keep identity rotation.
				}
				axes[i] /= pose.Scale[i];
			}
			pose.Rotation = glm::normalize(glm::quat_cast(glm::mat3(axes[0], axes[1], axes[2])));
			return pose;
		}

		bool Near(float a, float b) {
			return std::abs(a - b) <= 1e-4f * std::max({ 1.0f, std::abs(a), std::abs(b) });
		}
		bool Near(const Vec3& a, const Vec3& b) { return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z); }
		bool Near(const glm::quat& a, const glm::quat& b) { return std::abs(glm::dot(a, b)) >= 1.0f - 1e-6f; }
		bool Near(const glm::mat4& a, const glm::mat4& b) {
			for (int c = 0; c < 4; ++c) {
				for (int r = 0; r < 4; ++r) {
					if (!Near(a[c][r], b[c][r])) return false;
				}
			}
			return true;
		}

		enum class ColliderKind : uint8_t { Box, Sphere, Capsule, Mesh };

		// Everything a collider contributes to its body's shape, in body space.
		struct ColliderDesc {
			EntityHandle Entity = entt::null;
			ColliderKind Kind = ColliderKind::Box;
			Vec3 Size{ 1.0f };
			float Radius = 0.5f;
			float Height = 2.0f;
			CapsuleAxis Axis = CapsuleAxis::Y;
			PrimitiveMeshType Mesh = PrimitiveMeshType::Cube;
			uint64_t CustomMesh = 0;
			// MeshAsset::Revision of CustomMesh when gathered (0 = not loadable), so a reloaded file rebuilds the shape.
			uint32_t CustomMeshRevision = 0;
			bool Convex = false;
			Vec3 Center{ 0.0f };
			bool IsTrigger = false;
			float Friction = 0.5f;
			float Bounciness = 0.0f;
			Vec3 Scale{ 1.0f };
			Vec3 LocalPosition{ 0.0f };
			glm::quat LocalRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		};

		bool SameCollider(const ColliderDesc& a, const ColliderDesc& b) {
			return a.Entity == b.Entity && a.Kind == b.Kind && Near(a.Size, b.Size) && Near(a.Radius, b.Radius)
				&& Near(a.Height, b.Height) && a.Axis == b.Axis && a.Mesh == b.Mesh && a.CustomMesh == b.CustomMesh
			&& a.CustomMeshRevision == b.CustomMeshRevision && a.Convex == b.Convex
				&& Near(a.Center, b.Center) && a.IsTrigger == b.IsTrigger && Near(a.Friction, b.Friction)
				&& Near(a.Bounciness, b.Bounciness) && Near(a.Scale, b.Scale)
				&& Near(a.LocalPosition, b.LocalPosition) && Near(a.LocalRotation, b.LocalRotation);
		}

		struct BodyDesc {
			bool HasRigidbody = false;
			Rigidbody3DComponent Rigidbody{};
			std::vector<ColliderDesc> Colliders;
			uint64_t SyncStamp = 0;
			uint64_t RigidbodyStamp = 0;
			uint64_t Revision = 0;
			bool Dirty = true;
			bool FrameValid = false;
			glm::mat4 FrameWorld{ 1.0f };
			glm::mat4 InverseFrame{ 1.0f };
		};

		bool SameRigidbody(const Rigidbody3DComponent& a, const Rigidbody3DComponent& b) {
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

		JPH::Ref<JPH::Shape> CreateOrNull(const JPH::ShapeSettings& settings, EntityHandle entity, const char* what) {
			JPH::ShapeSettings::ShapeResult result = settings.Create();
			if (result.HasError()) {
				FNK_CORE_WARN_TAG("Physics3D", "Entity {}: could not build {} shape ({})",
					static_cast<uint32_t>(entt::to_integral(entity)), what, result.GetError().c_str());
				return nullptr;
			}
			return result.Get();
		}

		JPH::Ref<JPH::Shape> CreateBox(const Vec3& halfExtents, EntityHandle entity) {
			const JPH::Vec3 half(std::max(halfExtents.x, 1e-3f), std::max(halfExtents.y, 1e-3f), std::max(halfExtents.z, 1e-3f));
			const float convexRadius = std::min(JPH::cDefaultConvexRadius, half.ReduceMin());
			return CreateOrNull(JPH::BoxShapeSettings(half, convexRadius), entity, "box");
		}

		JPH::Ref<JPH::Shape> CreateMeshShape(const ColliderDesc& c, const Vec3& scale, bool forceConvex) {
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

		uint64_t PairKey(JPH::BodyID a, JPH::BodyID b) {
			return (static_cast<uint64_t>(a.GetIndexAndSequenceNumber()) << 32) | b.GetIndexAndSequenceNumber();
		}
	}

	struct PhysicsWorld3D::Impl final : public JPH::ContactListener, public JPH::BodyActivationListener {
		static constexpr JPH::uint k_MaxBodies = 65536;

		struct BodyRecord {
			JPH::BodyID Id;
			JPH::EMotionType Motion = JPH::EMotionType::Static;
			BodyDesc Desc;
			// The owner's Transform3D world matrix as of our last write or teleport.
			glm::mat4 LastWorld{ 1.0f };
			bool KinematicMoving = false;
			// Render interpolation between the last two steps (dynamic bodies with Interpolate on).
			bool Interpolate = false;
			Vec3 PreviousPosition{ 0.0f };
			Vec3 CurrentPosition{ 0.0f };
			glm::quat PreviousRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
			glm::quat CurrentRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
			// The blended matrix Present() wrote; the Transform3D holding it is not a user move.
			bool Presented = false;
			glm::mat4 PresentedWorld{ 1.0f };
			bool WasActive = true;

			void ResetInterpolation(const Vec3& position, const glm::quat& rotation) {
				PreviousPosition = CurrentPosition = position;
				PreviousRotation = CurrentRotation = rotation;
				Presented = false;
				WasActive = true;
			}
		};

		struct RawContact {
			JPH::BodyID A, B;
			bool Added = false;
			bool IsTrigger = false;
			Vec3 Point{ 0.0f };
			Vec3 Normal{ 0.0f };
		};

		struct ActivePair {
			JPH::BodyID A, B;
			uint32_t Count = 0;
			bool IsTrigger = false;
			bool Entered = false;
			// Jolt drops the contacts of a body that falls asleep; the pair stays touching without Stay events.
			bool Sleeping = false;
			Vec3 Point{ 0.0f };
			Vec3 Normal{ 0.0f };
		};

		struct PendingEvent {
			JPH::BodyID A, B;
			CollisionPhase3D Phase = CollisionPhase3D::Enter;
			bool IsTrigger = false;
			Vec3 Point{ 0.0f };
			Vec3 Normal{ 0.0f };
		};

		JoltRuntime& Runtime;
		BroadPhaseLayerMap BroadPhaseMap;
		ObjectVsBroadPhaseFilter ObjectVsBroadPhase;
		ObjectLayerPairs ObjectPairs;
		JPH::PhysicsSystem System;
		std::array<std::atomic<bool>, k_MaxBodies> ActivatedSinceWriteBack{};
		// Immutable while Jolt steps, including on its worker threads.
		std::array<uint64_t, k_MaxBodies> BodyLayers{};
		PhysicsLayerSettings LayerSettings;

		Scene* OwningScene = nullptr;
		std::unordered_map<EntityHandle, BodyRecord> Bodies;
		struct BodyPoseUpdate {
			EntityHandle Owner;
			BodyRecord* Record;
			int HierarchyDepth;
		};
		std::vector<BodyPoseUpdate> PoseUpdates;
		std::unordered_map<EntityHandle, BodyDesc> Desired;
		uint64_t DesiredStamp = 0;
		PhysicsSyncStats3D SyncStats;
		struct ColliderSnapshot {
			EntityHandle Entity = entt::null;
			EntityHandle Owner = entt::null;
			BodyDesc* Body = nullptr;
			ColliderDesc Desc;
			glm::mat4 World{ 1.0f };
			glm::mat4 OwnerWorld{ 1.0f };
			glm::mat4 Relative{ 1.0f };
		};
		std::array<std::vector<ColliderSnapshot>, 4> ColliderSnapshots;
		std::vector<std::pair<EntityHandle, EntityHandle>> HierarchySnapshots;
		std::vector<EntityHandle> RigidbodyOwners;
		std::unordered_map<JPH::uint32, EntityHandle> Owners;

		std::mutex ContactMutex;
		std::vector<RawContact> RawContacts;
		std::unordered_map<uint64_t, ActivePair> ActivePairs;
		std::vector<PendingEvent> PendingEvents;

		struct CharacterRecord {
			JPH::Ref<JPH::CharacterVirtual> Character;
			// Shape inputs the capsule was built from; a change rebuilds it in place.
			float Radius = 0.0f;
			float Height = 0.0f;
			Vec3 Center{ 0.0f };
			float SkinWidth = 0.0f;
			bool Interpolate = true;
			// World position written after the last step; a different Transform3D means a script moved it.
			Vec3 LastWorldPosition{ 0.0f };
			bool Presented = false;
			Vec3 PresentedPosition{ 0.0f };
			Vec3 PreviousPosition{ 0.0f };
			Vec3 CurrentPosition{ 0.0f };

			void ResetInterpolation(const Vec3& position) {
				LastWorldPosition = PreviousPosition = CurrentPosition = position;
				Presented = false;
			}
		};
		// Declared after System: characters reference it and must go first.
		std::unordered_map<EntityHandle, CharacterRecord> Characters;
		std::vector<JPH::BodyID> CharacterIgnoredBodies;

		Impl() : Runtime(AcquireRuntime()) {
			constexpr JPH::uint k_NumBodyMutexes = 0;
			constexpr JPH::uint k_MaxBodyPairs = 65536;
			constexpr JPH::uint k_MaxContactConstraints = 10240;
			System.Init(k_MaxBodies, k_NumBodyMutexes, k_MaxBodyPairs, k_MaxContactConstraints,
				BroadPhaseMap, ObjectVsBroadPhase, ObjectPairs);
			const auto* project = ProjectManager::GetCurrentProject();
			System.SetGravity(ToJolt(project ? project->PhysicsGravity3D : Vec3(0, -9.81f, 0)));
			System.SetContactListener(this);
			System.SetBodyActivationListener(this);
		}

		~Impl() override {
			Characters.clear();
			System.SetContactListener(nullptr);
			System.SetBodyActivationListener(nullptr);
			JPH::BodyInterface& bodies = System.GetBodyInterface();
			for (auto& [entity, record] : Bodies) {
				bodies.RemoveBody(record.Id);
				bodies.DestroyBody(record.Id);
			}
			Bodies.clear();
			ReleaseRuntime();
		}

		void OnBodyActivated(const JPH::BodyID& bodyId, JPH::uint64) override {
			ActivatedSinceWriteBack[bodyId.GetIndex()].store(true, std::memory_order_release);
		}

		void OnBodyDeactivated(const JPH::BodyID&, JPH::uint64) override {}

		JPH::ValidateResult OnContactValidate(const JPH::Body& a, const JPH::Body& b,
			JPH::RVec3Arg, const JPH::CollideShapeResult&) override {
			return (LayerSettings.GetCollisionMask(BodyLayers[a.GetID().GetIndex()]) & BodyLayers[b.GetID().GetIndex()]) != 0
				? JPH::ValidateResult::AcceptAllContactsForThisBodyPair
				: JPH::ValidateResult::RejectAllContactsForThisBodyPair;
		}

		void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override {
			RecordContact(body1, body2, manifold);
		}

		void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override {
			// Persisted contacts only refresh the reported point; pairing is driven by add/remove.
			RawContact contact = MakeContact(body1, body2, manifold);
			std::lock_guard lock(ContactMutex);
			if (auto it = ActivePairs.find(PairKey(contact.A, contact.B)); it != ActivePairs.end()) {
				it->second.Point = contact.Point;
				it->second.Normal = contact.Normal;
			}
		}

		void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
			RawContact contact;
			contact.A = pair.GetBody1ID();
			contact.B = pair.GetBody2ID();
			if (contact.B < contact.A) std::swap(contact.A, contact.B);
			std::lock_guard lock(ContactMutex);
			RawContacts.push_back(contact);
		}

		static RawContact MakeContact(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold) {
			RawContact contact;
			contact.A = body1.GetID();
			contact.B = body2.GetID();
			contact.Added = true;
			contact.IsTrigger = body1.IsSensor() || body2.IsSensor();
			contact.Point = manifold.mRelativeContactPointsOn1.empty()
				? FromJolt(JPH::Vec3(manifold.mBaseOffset))
				: FromJolt(JPH::Vec3(manifold.GetWorldSpaceContactPointOn1(0)));
			contact.Normal = FromJolt(manifold.mWorldSpaceNormal);
			if (contact.B < contact.A) {
				std::swap(contact.A, contact.B);
				contact.Normal = -contact.Normal;
			}
			return contact;
		}

		void RecordContact(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold) {
			RawContact contact = MakeContact(body1, body2, manifold);
			std::lock_guard lock(ContactMutex);
			RawContacts.push_back(contact);
		}

		bool IsAsleep(JPH::BodyID id) const {
			const auto owner = Owners.find(id.GetIndexAndSequenceNumber());
			if (owner == Owners.end()) return false;
			const auto record = Bodies.find(owner->second);
			return record != Bodies.end() && record->second.Motion != JPH::EMotionType::Static
				&& !System.GetBodyInterface().IsActive(id);
		}

		bool Exists(JPH::BodyID id) const { return Owners.contains(id.GetIndexAndSequenceNumber()); }

		// Main thread, after a step: fold sub-shape contacts into per-body-pair enter/stay/exit events.
		void ResolveContacts() {
			std::lock_guard lock(ContactMutex);
			// Adds first, so a pair that swaps one touching sub-shape for another never reaches zero.
			std::stable_partition(RawContacts.begin(), RawContacts.end(), [](const RawContact& c) { return c.Added; });
			for (ActivePair& pair : ActivePairs | std::views::values) {
				pair.Entered = false;
			}
			for (const RawContact& contact : RawContacts) {
				const uint64_t key = PairKey(contact.A, contact.B);
				if (contact.Added) {
					ActivePair& pair = ActivePairs[key];
					if (pair.Count++ == 0) {
						pair.Point = contact.Point;
						pair.Normal = contact.Normal;
						if (pair.Sleeping) {
							pair.Sleeping = false; // Woke up still touching: the contact continues.
							continue;
						}
						pair.A = contact.A;
						pair.B = contact.B;
						pair.IsTrigger = contact.IsTrigger;
						pair.Entered = true;
						PendingEvents.push_back({ contact.A, contact.B, CollisionPhase3D::Enter, pair.IsTrigger, pair.Point, pair.Normal });
					}
					continue;
				}
				auto it = ActivePairs.find(key);
				if (it == ActivePairs.end() || it->second.Count == 0) continue;
				if (--it->second.Count == 0) {
					ActivePair& pair = it->second;
					if (Exists(pair.A) && Exists(pair.B) && (IsAsleep(pair.A) || IsAsleep(pair.B))) {
						pair.Sleeping = true;
						continue;
					}
					PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Exit, pair.IsTrigger, pair.Point, pair.Normal });
					ActivePairs.erase(it);
				}
			}
			RawContacts.clear();
			for (auto it = ActivePairs.begin(); it != ActivePairs.end();) {
				const ActivePair& pair = it->second;
				if (pair.Sleeping && !IsAsleep(pair.A) && !IsAsleep(pair.B)) {
					// Woke up without the contact coming back, e.g. teleported away.
					PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Exit, pair.IsTrigger, pair.Point, pair.Normal });
					it = ActivePairs.erase(it);
					continue;
				}
				if (!pair.Entered && !pair.Sleeping) {
					PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Stay, pair.IsTrigger, pair.Point, pair.Normal });
				}
				++it;
			}
		}

		// ── Bodies ──────────────────────────────────────────────────

		// notifyExit: the other side of each touching pair gets an Exit (the body is gone for good,
		// not just rebuilt with a new shape).
		void ForgetBodyContacts(JPH::BodyID id, bool notifyExit) {
			std::lock_guard lock(ContactMutex);
			std::erase_if(PendingEvents, [id](const PendingEvent& e) { return e.A == id || e.B == id; });
			for (auto it = ActivePairs.begin(); it != ActivePairs.end();) {
				const ActivePair& pair = it->second;
				if (pair.A != id && pair.B != id) {
					++it;
					continue;
				}
				if (notifyExit) {
					PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Exit, pair.IsTrigger, pair.Point, pair.Normal });
				}
				it = ActivePairs.erase(it);
			}
		}

		void DestroyBody(BodyRecord& record, bool notifyExit) {
			JPH::BodyInterface& bodies = System.GetBodyInterface();
			Owners.erase(record.Id.GetIndexAndSequenceNumber());
			ForgetBodyContacts(record.Id, notifyExit);
			bodies.RemoveBody(record.Id);
			bodies.DestroyBody(record.Id);
			record.Id = JPH::BodyID();
		}

		bool CreateBody(EntityHandle owner, const BodyDesc& desc, const Pose& pose, BodyRecord& record) {
			const JPH::EMotionType motion = MotionTypeFor(desc);
			const bool dynamic = motion == JPH::EMotionType::Dynamic;

			JPH::Ref<JPH::Shape> shape;
			bool allTriggers = !desc.Colliders.empty();
			float friction = 0.0f;
			float restitution = 0.0f;
			std::vector<std::pair<JPH::Ref<JPH::Shape>, std::pair<Vec3, glm::quat>>> parts;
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
				parts.push_back({ leaf, { position, c.LocalRotation * axisRotation } });
				allTriggers = allTriggers && c.IsTrigger;
				friction += c.Friction;
				restitution = std::max(restitution, c.Bounciness);
			}

			if (parts.empty()) {
				shape = CreateOrNull(JPH::EmptyShapeSettings(), owner, "empty");
				allTriggers = false;
			}
			else {
				friction /= static_cast<float>(parts.size());
				const auto& [first, firstTransform] = parts.front();
				const bool atOrigin = glm::length(firstTransform.first) < 1e-6f
					&& std::abs(firstTransform.second.w) >= 1.0f - 1e-7f;
				if (parts.size() == 1 && atOrigin) {
					shape = first;
				}
				else if (parts.size() == 1) {
					shape = CreateOrNull(JPH::RotatedTranslatedShapeSettings(ToJolt(firstTransform.first), ToJolt(firstTransform.second), first), owner, "offset");
				}
				else {
					JPH::StaticCompoundShapeSettings compound;
					for (const auto& [leaf, transform] : parts) {
						compound.AddShape(ToJolt(transform.first), ToJolt(transform.second), leaf);
					}
					shape = CreateOrNull(compound, owner, "compound");
				}
			}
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
			if (id.IsInvalid()) {
				FNK_CORE_WARN_TAG("Physics3D", "Body limit reached; entity {} gets no physics body", static_cast<uint32_t>(entt::to_integral(owner)));
				return false;
			}
			record.Id = id;
			record.Motion = motion;
			record.Desc = desc;
			record.KinematicMoving = false;
			record.Interpolate = dynamic && desc.HasRigidbody && desc.Rigidbody.Interpolate;
			record.ResetInterpolation(pose.Position, pose.Rotation);
			Owners[id.GetIndexAndSequenceNumber()] = owner;
			return true;
		}

		bool IsEnabled(const entt::registry& registry, EntityHandle entity) const {
			return !registry.any_of<DisabledTag, InheritedDisabledTag>(entity);
		}

		EntityHandle FindOwner(const entt::registry& registry, EntityHandle entity) const {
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

		bool RefreshOwnership(entt::registry& registry) {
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

		void InvalidateOwner(EntityHandle owner) {
			if (const auto found = Desired.find(owner); found != Desired.end()) found->second.Dirty = true;
		}

		const glm::mat4& GetInverseFrame(BodyDesc& body, const glm::mat4& world) {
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
		void GatherColliders(entt::registry& registry, ColliderKind kind, bool ownershipChanged, TFill&& fill) {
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
				BodyDesc& body = TouchDesired(owner);
				const bool newOwner = newEntity || cached.Owner != owner;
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
				cached.Entity = entity;
				cached.Owner = owner;
				cached.Body = &body;
				cached.World = transform.WorldMatrix;
				cached.OwnerWorld = ownerWorld;
			}
			for (size_t removed = index; removed < snapshots.size(); ++removed) InvalidateOwner(snapshots[removed].Owner);
			snapshots.resize(index);
		}

		BodyDesc& TouchDesired(EntityHandle owner) {
			BodyDesc& desc = Desired[owner];
			desc.SyncStamp = DesiredStamp;
			return desc;
		}

		void BuildDesiredBodies(entt::registry& registry) {
			++DesiredStamp;
			const bool ownershipChanged = RefreshOwnership(registry);
			for (EntityHandle entity : RigidbodyOwners) {
				const auto& rb = registry.get<Rigidbody3DComponent>(entity);
				BodyDesc& desc = TouchDesired(entity);
				desc.RigidbodyStamp = DesiredStamp;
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
			std::erase_if(Desired, [this](const auto& pair) { return pair.second.SyncStamp != DesiredStamp; });
			for (BodyDesc& desc : Desired | std::views::values) {
				if (desc.HasRigidbody && desc.RigidbodyStamp != DesiredStamp) {
					desc.HasRigidbody = false;
					desc.Dirty = true;
				}
				if (desc.Dirty) desc.Colliders.clear();
			}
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

		void Sync(Scene& scene, float dt) {
			SyncStats = {};
			if (OwningScene != &scene) {
				Desired.clear();
				for (auto& snapshots : ColliderSnapshots) snapshots.clear();
				HierarchySnapshots.clear();
				RigidbodyOwners.clear();
			}
			OwningScene = &scene;
			entt::registry& registry = scene.GetRegistry();
			BuildDesiredBodies(registry);
			const std::unordered_map<EntityHandle, BodyDesc>& desired = Desired;
			JPH::BodyInterface& bodies = System.GetBodyInterface();

			for (auto it = Bodies.begin(); it != Bodies.end();) {
				if (!registry.valid(it->first) || !desired.contains(it->first)) {
					DestroyBody(it->second, true);
					it = Bodies.erase(it);
				}
				else {
					++it;
				}
			}

			size_t created = 0;
			for (const auto& [owner, desc] : desired) {
				const glm::mat4& world = registry.get<Transform3DComponent>(owner).WorldMatrix;
				auto it = Bodies.find(owner);
				if (it == Bodies.end() || (it->second.Desc.Revision != desc.Revision && !SameBody(it->second.Desc, desc))) {
					JPH::Vec3 linear = JPH::Vec3::sZero();
					JPH::Vec3 angular = JPH::Vec3::sZero();
					bool hadBody = false;
					if (it != Bodies.end()) {
						bodies.GetLinearAndAngularVelocity(it->second.Id, linear, angular);
						DestroyBody(it->second, false);
						hadBody = true;
					}
					BodyRecord record;
					if (!CreateBody(owner, desc, DecomposePose(world), record)) {
						if (it != Bodies.end()) Bodies.erase(it);
						continue;
					}
					record.LastWorld = world;
					if (hadBody && record.Motion == JPH::EMotionType::Dynamic) {
						bodies.SetLinearAndAngularVelocity(record.Id, linear, angular);
					}
					Bodies[owner] = std::move(record);
					++created;
					continue;
				}

				BodyRecord& record = it->second;
				record.Desc.Revision = desc.Revision;
				if (Near(record.LastWorld, world) || (record.Presented && Near(record.PresentedWorld, world))) {
					if (record.KinematicMoving) {
						bodies.SetLinearAndAngularVelocity(record.Id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
						record.KinematicMoving = false;
					}
					continue;
				}
				// Moved by a script, the inspector or a parent: follow the Transform3D.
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

			const auto& layerSettings = GetPhysicsLayerSettings();
			const bool matrixChanged = LayerSettings.CollisionMasks != layerSettings.CollisionMasks;
			LayerSettings.CollisionMasks = layerSettings.CollisionMasks;
			bool filtersChanged = matrixChanged;
			for (const auto& [owner, record] : Bodies) {
				const uint64_t layer = GetEntityPhysicsLayer(registry, owner);
				auto& previous = BodyLayers[record.Id.GetIndex()];
				filtersChanged |= previous != layer;
				previous = layer;
			}
			if (filtersChanged) {
				// A changed static body's layer must also recheck sleeping dynamic neighbours.
				for (const auto& [owner, record] : Bodies) {
					bodies.InvalidateContactCache(record.Id);
					if (record.Motion != JPH::EMotionType::Static) bodies.ActivateBody(record.Id);
				}
			}

			if (created > 16) {
				System.OptimizeBroadPhase();
			}
		}

		// Physics ancestors must already have their new locals; intermediate nodes may still have stale world caches.
		static void ApplyWorldPose(entt::registry& registry, EntityHandle owner, Transform3DComponent& transform,
			const Vec3& worldPosition, const glm::quat& worldRotation)
		{
			const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(owner);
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

		void QueuePoseUpdate(const entt::registry& registry, EntityHandle owner, BodyRecord& record) {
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

		static bool SettledRootPose(const entt::registry& registry, EntityHandle owner,
			const Transform3DComponent& transform, const BodyRecord& record) {
			const auto* hierarchy = registry.try_get<HierarchyComponent>(owner);
			if (hierarchy && registry.valid(hierarchy->Parent)) return false;
			return transform.WorldMatrix == record.LastWorld && transform.CachedLocalValid
				&& transform.Position == transform.CachedPosition && transform.Rotation == transform.CachedRotation
				&& transform.Scale == transform.CachedScale && transform.CachedLocalMatrix == transform.WorldMatrix;
		}

		void ApplyPoseUpdates(entt::registry& registry, bool presenting, float alpha = 1.0f) {
			std::sort(PoseUpdates.begin(), PoseUpdates.end(), [](const BodyPoseUpdate& a, const BodyPoseUpdate& b) {
				return a.HierarchyDepth < b.HierarchyDepth;
			});
			for (const BodyPoseUpdate& update : PoseUpdates) {
				BodyRecord& record = *update.Record;
				auto& transform = registry.get<Transform3DComponent>(update.Owner);
				const bool interpolate = presenting && record.Interpolate;
				const Vec3 position = interpolate ? glm::mix(record.PreviousPosition, record.CurrentPosition, alpha) : record.CurrentPosition;
				const glm::quat rotation = interpolate ? glm::slerp(record.PreviousRotation, record.CurrentRotation, alpha) : record.CurrentRotation;
				ApplyWorldPose(registry, update.Owner, transform, position, rotation);
				++SyncStats.PoseWrites;
				if (presenting) {
					record.PresentedWorld = transform.WorldMatrix;
					record.Presented = true;
				}
				else {
					record.LastWorld = transform.WorldMatrix;
					record.Presented = false;
				}
			}
		}

		void WriteBack(Scene& scene) {
			entt::registry& registry = scene.GetRegistry();
			const JPH::BodyInterface& bodies = System.GetBodyInterface();
			PoseUpdates.clear();
			for (auto& [owner, record] : Bodies) {
				if (record.Motion != JPH::EMotionType::Dynamic || !registry.valid(owner)) continue;
				auto* transform = registry.try_get<Transform3DComponent>(owner);
				if (!transform) continue;
				const bool active = bodies.IsActive(record.Id);
				// A body can wake, move and sleep again between two writebacks.
				auto& activation = ActivatedSinceWriteBack[record.Id.GetIndex()];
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

		void Present(Scene& scene, float alpha) {
			entt::registry& registry = scene.GetRegistry();
			alpha = std::clamp(alpha, 0.0f, 1.0f);
			PoseUpdates.clear();
			for (auto& [owner, record] : Bodies) {
				if (record.Motion != JPH::EMotionType::Dynamic || !registry.valid(owner)) continue;
				auto* transform = registry.try_get<Transform3DComponent>(owner);
				if (!transform) continue;
				// A script moved it since the last step: show that, don't blend over it.
				if (!Near(record.LastWorld, transform->WorldMatrix) && !(record.Presented && Near(record.PresentedWorld, transform->WorldMatrix))) continue;
				if (!record.WasActive && SettledRootPose(registry, owner, *transform, record)) continue;
				// Non-interpolating children must keep their physics pose while an ancestor interpolates.
				QueuePoseUpdate(registry, owner, record);
			}
			ApplyPoseUpdates(registry, true, alpha);
		}

		const BodyRecord* FindRecord(EntityHandle owner) const {
			auto it = Bodies.find(owner);
			return it == Bodies.end() ? nullptr : &it->second;
		}

		float GetMass(JPH::BodyID id) const {
			JPH::BodyLockRead lock(System.GetBodyLockInterface(), id);
			if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return 0.0f;
			const float inverseMass = lock.GetBody().GetMotionProperties()->GetInverseMass();
			return inverseMass > 0.0f ? 1.0f / inverseMass : 0.0f;
		}

		// ── Queries ─────────────────────────────────────────────────

		class QueryBodyFilter final : public JPH::BodyFilter {
		public:
			QueryBodyFilter(const Impl& world, const PhysicsQueryFilter3D& filter) : m_World(world), m_Filter(filter) {
				if (filter.IgnoreEntity == entt::null || !world.OwningScene) return;
				const entt::registry& registry = world.OwningScene->GetRegistry();
				if (!registry.valid(filter.IgnoreEntity)) return;
				if (const BodyRecord* record = world.FindRecord(world.FindOwner(registry, filter.IgnoreEntity))) m_Ignored = record->Id;
			}
			bool ShouldCollide(const JPH::BodyID& id) const override { return id != m_Ignored; }
			bool ShouldCollideLocked(const JPH::Body& body) const override {
				return (m_Filter.IncludeTriggers || !body.IsSensor())
					&& (m_World.BodyLayers[body.GetID().GetIndex()] & m_Filter.LayerMask) != 0;
			}
		private:
			const Impl& m_World;
			const PhysicsQueryFilter3D& m_Filter;
			JPH::BodyID m_Ignored;
		};

		EntityHandle ColliderEntity(const JPH::Body& body, const JPH::SubShapeID& subShape) const {
			const EntityHandle collider = UserDataToEntity(body.GetShape()->GetSubShapeUserData(subShape));
			return collider != entt::null ? collider : UserDataToEntity(body.GetUserData());
		}

		struct QueryHit {
			RaycastHit3D Hit;
			float Depth = 0.0f;
		};

		// Appends converted shape-cast hits; allHits = false keeps only the closest. False for invalid input.
		bool CastShapeInto(const QueryShape3D& shape, const Vec3& direction, float maxDistance,
			const PhysicsQueryFilter3D& filter, bool allHits, std::vector<QueryHit>& outHits) const;

		// ── Character controllers ───────────────────────────────────
		void UpdateCharacters(Scene& scene, float dt);
		void PresentCharacters(Scene& scene, float alpha);
		bool BuildCharacter(EntityHandle entity, const CharacterController3DComponent& controller, const Vec3& position, CharacterRecord& record);
		void CollectCharacterIgnoredBodies(const entt::registry& registry, EntityHandle character);

		// One hit per collider, nearest first; returns the total and copies what fits.
		static size_t FinishHits(std::vector<QueryHit>& hits, std::span<RaycastHit3D> out) {
			const auto byEntity = [](const QueryHit& a, const QueryHit& b) { return entt::to_integral(a.Hit.Entity) < entt::to_integral(b.Hit.Entity); };
			const auto nearer = [](const QueryHit& a, const QueryHit& b) {
				if (a.Hit.Distance != b.Hit.Distance) return a.Hit.Distance < b.Hit.Distance;
				return a.Depth > b.Depth;
			};
			std::sort(hits.begin(), hits.end(), [&](const QueryHit& a, const QueryHit& b) {
				return byEntity(a, b) || (!byEntity(b, a) && nearer(a, b));
			});
			hits.erase(std::unique(hits.begin(), hits.end(), [](const QueryHit& a, const QueryHit& b) { return a.Hit.Entity == b.Hit.Entity; }), hits.end());
			std::sort(hits.begin(), hits.end(), [&](const QueryHit& a, const QueryHit& b) {
				return nearer(a, b) || (!nearer(b, a) && byEntity(a, b));
			});
			const size_t written = std::min(hits.size(), out.size());
			for (size_t i = 0; i < written; ++i) out[i] = hits[i].Hit;
			return hits.size();
		}
	};

	namespace {
		bool IsFinite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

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

	PhysicsWorld3D::PhysicsWorld3D() : m_Impl(std::make_unique<Impl>()) {}
	PhysicsWorld3D::~PhysicsWorld3D() = default;

	void PhysicsWorld3D::Simulate(Scene& scene, float dt) {
		SyncFromScene(scene, dt);
		UpdateCharacters(scene, dt);
		Step(dt);
		WriteBackToScene(scene);
	}

	void PhysicsWorld3D::SyncFromScene(Scene& scene, float dt) {
		m_Impl->Sync(scene, dt);
	}

	PhysicsSyncStats3D PhysicsWorld3D::GetLastSyncStats() const {
		return m_Impl->SyncStats;
	}

	void PhysicsWorld3D::Step(float dt) {
		if (dt <= 0.0f) return;
		constexpr float k_MaxCollisionStep = 1.0f / 60.0f;
		const int collisionSteps = std::max(1, static_cast<int>(std::ceil(dt / k_MaxCollisionStep - 1e-4f)));
		const JPH::EPhysicsUpdateError error = m_Impl->System.Update(dt, collisionSteps,
			m_Impl->Runtime.TempAllocator.get(), m_Impl->Runtime.JobSystem.get());
		if (error != JPH::EPhysicsUpdateError::None) {
			FNK_CORE_WARN_TAG("Physics3D", "Step overflowed Jolt's limits (error flags {}); raise the body pair or contact limits",
				static_cast<uint32_t>(error));
		}
		m_Impl->ResolveContacts();
	}

	void PhysicsWorld3D::WriteBackToScene(Scene& scene) {
		m_Impl->WriteBack(scene);
	}

	void PhysicsWorld3D::Present(Scene& scene, float alpha) {
		m_Impl->Present(scene, alpha);
		m_Impl->PresentCharacters(scene, alpha);
	}

	void PhysicsWorld3D::UpdateCharacters(Scene& scene, float dt) {
		m_Impl->UpdateCharacters(scene, dt);
	}

	size_t PhysicsWorld3D::GetCharacterCount() const { return m_Impl->Characters.size(); }

	void PhysicsWorld3D::DispatchContacts(const std::function<void(const Collision3D&, CollisionPhase3D)>& callback) {
		std::vector<Impl::PendingEvent> events;
		{
			std::lock_guard lock(m_Impl->ContactMutex);
			events.swap(m_Impl->PendingEvents);
		}
		// Resolved up front: a callback may destroy this world (scene unload), so the loop below
		// must not touch m_Impl.
		std::vector<std::pair<Collision3D, CollisionPhase3D>> resolved;
		resolved.reserve(events.size());
		for (const Impl::PendingEvent& e : events) {
			const auto a = m_Impl->Owners.find(e.A.GetIndexAndSequenceNumber());
			const auto b = m_Impl->Owners.find(e.B.GetIndexAndSequenceNumber());
			if (a == m_Impl->Owners.end() && b == m_Impl->Owners.end()) continue;
			Collision3D collision;
			collision.OwningScene = m_Impl->OwningScene;
			collision.EntityA = a != m_Impl->Owners.end() ? a->second : entt::null;
			collision.EntityB = b != m_Impl->Owners.end() ? b->second : entt::null;
			collision.ContactPoint = e.Point;
			collision.Normal = e.Normal;
			collision.IsTrigger = e.IsTrigger;
			resolved.emplace_back(collision, e.Phase);
		}
		for (const auto& [collision, phase] : resolved) {
			callback(collision, phase);
		}
	}

	void PhysicsWorld3D::ForEachActiveContact(const std::function<void(const Vec3&, const Vec3&, bool)>& callback) const {
		std::vector<Impl::ActivePair> pairs;
		{
			std::lock_guard lock(m_Impl->ContactMutex);
			pairs.reserve(m_Impl->ActivePairs.size());
			for (const Impl::ActivePair& pair : m_Impl->ActivePairs | std::views::values) {
				if (pair.Count > 0) pairs.push_back(pair);
			}
		}
		for (const Impl::ActivePair& pair : pairs) {
			callback(pair.Point, pair.Normal, pair.IsTrigger);
		}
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
		const EntityHandle collider = UserDataToEntity(body.GetShape()->GetSubShapeUserData(hit.mSubShapeID2));
		outHit.Entity = collider != entt::null ? collider : UserDataToEntity(body.GetUserData());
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
		outHit.Entity = m_Impl->ColliderEntity(lock.GetBody(), result.mSubShapeID2);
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
			hit.Hit.Entity = m_Impl->ColliderEntity(body, result.mSubShapeID2);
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
			hit.Hit.Entity = ColliderEntity(lock.GetBody(), result.mSubShapeID2);
			hit.Hit.Point = FromJolt(JPH::Vec3(base + result.mContactPointOn2));
			hit.Hit.Normal = FromJolt((-result.mPenetrationAxis).NormalizedOr(ToJolt(-dir)));
			hit.Hit.Distance = result.mFraction * maxDistance;
			hit.Depth = result.mFraction > 0.0f ? 0.0f : result.mPenetrationDepth;
		}
		return true;
	}

	size_t PhysicsWorld3D::Overlap(const QueryShape3D& shape, std::span<EntityHandle> outColliders, const PhysicsQueryFilter3D& filter) const {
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

		thread_local std::vector<EntityHandle> colliders;
		colliders.clear();
		for (const JPH::CollideShapeResult& result : raw) {
			JPH::BodyLockRead lock(m_Impl->System.GetBodyLockInterface(), result.mBodyID2);
			if (lock.Succeeded()) colliders.push_back(m_Impl->ColliderEntity(lock.GetBody(), result.mSubShapeID2));
		}
		std::sort(colliders.begin(), colliders.end(), [](EntityHandle a, EntityHandle b) { return entt::to_integral(a) < entt::to_integral(b); });
		colliders.erase(std::unique(colliders.begin(), colliders.end()), colliders.end());
		const size_t written = std::min(colliders.size(), outColliders.size());
		std::copy_n(colliders.begin(), written, outColliders.begin());
		return colliders.size();
	}

	Vec3 PhysicsWorld3D::GetGravity() const { return FromJolt(m_Impl->System.GetGravity()); }
	void PhysicsWorld3D::SetGravity(const Vec3& gravity) {
		if (!std::isfinite(gravity.x) || !std::isfinite(gravity.y) || !std::isfinite(gravity.z)) return;
		m_Impl->System.SetGravity(ToJolt(gravity));
		for (const auto& [owner, record] : m_Impl->Bodies)
			if (record.Motion != JPH::EMotionType::Static) m_Impl->System.GetBodyInterface().ActivateBody(record.Id);
	}

	size_t PhysicsWorld3D::GetBodyCount() const { return m_Impl->Bodies.size(); }

	EntityHandle PhysicsWorld3D::FindBodyOwner(Scene& scene, EntityHandle entity) const {
		const entt::registry& registry = scene.GetRegistry();
		return registry.valid(entity) ? m_Impl->FindOwner(registry, entity) : entt::null;
	}

	bool PhysicsWorld3D::EnsureBody(Scene& scene, EntityHandle owner) {
		if (m_Impl->FindRecord(owner)) return true;
		m_Impl->Sync(scene, 0.0f);
		return m_Impl->FindRecord(owner) != nullptr;
	}

	bool PhysicsWorld3D::HasBody(EntityHandle owner) const {
		return m_Impl->FindRecord(owner) != nullptr;
	}

	Vec3 PhysicsWorld3D::GetPosition(EntityHandle owner) const {
		const auto* record = m_Impl->FindRecord(owner);
		return record ? FromJolt(JPH::Vec3(m_Impl->System.GetBodyInterface().GetPosition(record->Id))) : Vec3(0.0f);
	}

	Vec3 PhysicsWorld3D::GetLinearVelocity(EntityHandle owner) const {
		const auto* record = m_Impl->FindRecord(owner);
		return record ? FromJolt(m_Impl->System.GetBodyInterface().GetLinearVelocity(record->Id)) : Vec3(0.0f);
	}

	void PhysicsWorld3D::SetLinearVelocity(EntityHandle owner, const Vec3& velocity) {
		const auto* record = m_Impl->FindRecord(owner);
		if (!record || record->Motion == JPH::EMotionType::Static) return;
		m_Impl->System.GetBodyInterface().SetLinearVelocity(record->Id, ToJolt(velocity));
	}

	Vec3 PhysicsWorld3D::GetAngularVelocity(EntityHandle owner) const {
		const auto* record = m_Impl->FindRecord(owner);
		return record ? FromJolt(m_Impl->System.GetBodyInterface().GetAngularVelocity(record->Id)) : Vec3(0.0f);
	}

	void PhysicsWorld3D::SetAngularVelocity(EntityHandle owner, const Vec3& velocity) {
		const auto* record = m_Impl->FindRecord(owner);
		if (!record || record->Motion == JPH::EMotionType::Static) return;
		m_Impl->System.GetBodyInterface().SetAngularVelocity(record->Id, ToJolt(velocity));
	}

	void PhysicsWorld3D::AddForce(EntityHandle owner, const Vec3& force, ForceMode3D mode) {
		const auto* record = m_Impl->FindRecord(owner);
		if (!record || record->Motion != JPH::EMotionType::Dynamic) return;
		JPH::BodyInterface& bodies = m_Impl->System.GetBodyInterface();
		switch (mode) {
		case ForceMode3D::Force: bodies.AddForce(record->Id, ToJolt(force)); break;
		case ForceMode3D::Acceleration: bodies.AddForce(record->Id, ToJolt(force * m_Impl->GetMass(record->Id))); break;
		case ForceMode3D::Impulse: bodies.AddImpulse(record->Id, ToJolt(force)); break;
		case ForceMode3D::VelocityChange: bodies.AddImpulse(record->Id, ToJolt(force * m_Impl->GetMass(record->Id))); break;
		}
	}

	void PhysicsWorld3D::AddForceAtPosition(EntityHandle owner, const Vec3& force, const Vec3& worldPosition, ForceMode3D mode) {
		const auto* record = m_Impl->FindRecord(owner);
		if (!record || record->Motion != JPH::EMotionType::Dynamic) return;
		JPH::BodyInterface& bodies = m_Impl->System.GetBodyInterface();
		const JPH::RVec3 point(ToJolt(worldPosition));
		switch (mode) {
		case ForceMode3D::Force: bodies.AddForce(record->Id, ToJolt(force), point); break;
		case ForceMode3D::Acceleration: bodies.AddForce(record->Id, ToJolt(force * m_Impl->GetMass(record->Id)), point); break;
		case ForceMode3D::Impulse: bodies.AddImpulse(record->Id, ToJolt(force), point); break;
		case ForceMode3D::VelocityChange: bodies.AddImpulse(record->Id, ToJolt(force * m_Impl->GetMass(record->Id)), point); break;
		}
	}

	void PhysicsWorld3D::AddTorque(EntityHandle owner, const Vec3& torque, ForceMode3D mode) {
		const auto* record = m_Impl->FindRecord(owner);
		if (!record || record->Motion != JPH::EMotionType::Dynamic) return;
		JPH::BodyInterface& bodies = m_Impl->System.GetBodyInterface();
		switch (mode) {
		case ForceMode3D::Force: bodies.AddTorque(record->Id, ToJolt(torque)); break;
		case ForceMode3D::Impulse: bodies.AddAngularImpulse(record->Id, ToJolt(torque)); break;
		// Mass-independent modes change angular velocity directly (inertia is ignored, as the name says).
		case ForceMode3D::Acceleration:
			bodies.SetAngularVelocity(record->Id, bodies.GetAngularVelocity(record->Id) + ToJolt(torque * Time::GetUnscaledFixedDeltaTime()));
			bodies.ActivateBody(record->Id);
			break;
		case ForceMode3D::VelocityChange:
			bodies.SetAngularVelocity(record->Id, bodies.GetAngularVelocity(record->Id) + ToJolt(torque));
			bodies.ActivateBody(record->Id);
			break;
		}
	}

	bool PhysicsWorld3D::IsSleeping(EntityHandle owner) const {
		const auto* record = m_Impl->FindRecord(owner);
		return record && !m_Impl->System.GetBodyInterface().IsActive(record->Id);
	}

	void PhysicsWorld3D::WakeUp(EntityHandle owner) {
		if (const auto* record = m_Impl->FindRecord(owner); record && record->Motion != JPH::EMotionType::Static) {
			m_Impl->System.GetBodyInterface().ActivateBody(record->Id);
		}
	}

	void PhysicsWorld3D::Sleep(EntityHandle owner) {
		if (const auto* record = m_Impl->FindRecord(owner); record && record->Motion != JPH::EMotionType::Static) {
			m_Impl->System.GetBodyInterface().DeactivateBody(record->Id);
		}
	}

	namespace {
		// Moves only the position (rotation stays the script's), keeping the world matrix current.
		void SetWorldPosition(entt::registry& registry, EntityHandle entity, Transform3DComponent& transform, const Vec3& world) {
			const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
			if (!hierarchy || !registry.valid(hierarchy->Parent)) {
				transform.Position = world;
				transform.WorldMatrix = transform.GetLocalMatrix();
				return;
			}
			const glm::mat4 parentWorld = Transform3DHierarchySystem::ComputeWorldMatrix(registry, hierarchy->Parent);
			transform.Position = Vec3(glm::inverse(parentWorld) * glm::vec4(world, 1.0f));
			transform.WorldMatrix = parentWorld * transform.GetLocalMatrix();
		}

		struct CharacterShapeInputs {
			float Radius;
			float Height;
			float HalfCylinder;
			float SkinWidth;
		};

		CharacterShapeInputs SanitizeCharacter(const CharacterController3DComponent& c) {
			CharacterShapeInputs inputs;
			inputs.Radius = std::isfinite(c.Radius) ? std::clamp(c.Radius, 0.01f, 100.0f) : 0.4f;
			inputs.Height = std::isfinite(c.Height) ? std::max(c.Height, 2.0f * inputs.Radius) : 2.0f * inputs.Radius;
			inputs.HalfCylinder = 0.5f * inputs.Height - inputs.Radius;
			inputs.SkinWidth = std::isfinite(c.SkinWidth) ? std::clamp(c.SkinWidth, 0.001f, 1.0f) : 0.02f;
			return inputs;
		}

		class CharacterBodyFilter final : public JPH::BodyFilter {
		public:
			CharacterBodyFilter(const std::array<uint64_t, 65536>& layers, uint64_t collisionMask, const std::vector<JPH::BodyID>& ignored)
				: m_Layers(layers), m_Mask(collisionMask), m_Ignored(ignored) {}
			bool ShouldCollide(const JPH::BodyID& id) const override {
				return std::find(m_Ignored.begin(), m_Ignored.end(), id) == m_Ignored.end();
			}
			bool ShouldCollideLocked(const JPH::Body& body) const override {
				return !body.IsSensor() && (m_Layers[body.GetID().GetIndex()] & m_Mask) != 0;
			}
		private:
			const std::array<uint64_t, 65536>& m_Layers;
			uint64_t m_Mask;
			const std::vector<JPH::BodyID>& m_Ignored;
		};
	}

	bool PhysicsWorld3D::Impl::BuildCharacter(EntityHandle entity, const CharacterController3DComponent& controller,
		const Vec3& position, CharacterRecord& record) {
		const CharacterShapeInputs inputs = SanitizeCharacter(controller);
		const Vec3 center = IsFinite(controller.Center) ? controller.Center : Vec3(0.0f, 0.5f * inputs.Height, 0.0f);
		JPH::Ref<JPH::Shape> capsule = inputs.HalfCylinder > 1e-4f
			? CreateOrNull(JPH::CapsuleShapeSettings(inputs.HalfCylinder, inputs.Radius), entity, "character capsule")
			: CreateOrNull(JPH::SphereShapeSettings(inputs.Radius), entity, "character sphere");
		if (!capsule) return false;
		JPH::Ref<JPH::Shape> shape = CreateOrNull(JPH::RotatedTranslatedShapeSettings(ToJolt(center), JPH::Quat::sIdentity(), capsule), entity, "character");
		if (!shape) return false;

		JPH::CharacterVirtualSettings settings;
		settings.mShape = shape;
		settings.mUp = JPH::Vec3::sAxisY();
		settings.mMaxSlopeAngle = glm::radians(std::clamp(controller.MaxSlope, 0.0f, 89.0f));
		// Contacts below the centre of the bottom cap can support the character; higher ones only block it.
		settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -(center.y - inputs.HalfCylinder));
		settings.mCharacterPadding = inputs.SkinWidth;
		// Pushing dynamic bodies is out of scope: they block the character like static geometry.
		settings.mMass = 0.0f;
		settings.mMaxStrength = 0.0f;
		settings.mEnhancedInternalEdgeRemoval = true;
		settings.mPenetrationRecoverySpeed = 1.0f;

		const JPH::RVec3 start = record.Character ? record.Character->GetPosition() : JPH::RVec3(ToJolt(position));
		const JPH::Vec3 velocity = record.Character ? record.Character->GetLinearVelocity() : JPH::Vec3::sZero();
		record.Character = new JPH::CharacterVirtual(&settings, start, JPH::Quat::sIdentity(), EntityToUserData(entity), &System);
		record.Character->SetLinearVelocity(velocity);
		record.Radius = controller.Radius;
		record.Height = controller.Height;
		record.Center = controller.Center;
		record.SkinWidth = controller.SkinWidth;
		return true;
	}

	void PhysicsWorld3D::Impl::CollectCharacterIgnoredBodies(const entt::registry& registry, EntityHandle character) {
		CharacterIgnoredBodies.clear();
		const auto* hierarchy = registry.try_get<HierarchyComponent>(character);
		if (!hierarchy || hierarchy->Children.empty()) return;
		// Colliders below the character (held items, hit boxes) must not block its own capsule.
		for (const auto& [owner, record] : Bodies) {
			EntityHandle current = owner;
			for (int depth = 0; depth < 1024 && registry.valid(current); ++depth) {
				const auto* node = registry.try_get<HierarchyComponent>(current);
				if (!node || !registry.valid(node->Parent)) break;
				current = node->Parent;
				if (current == character) {
					CharacterIgnoredBodies.push_back(record.Id);
					break;
				}
			}
		}
	}

	void PhysicsWorld3D::Impl::UpdateCharacters(Scene& scene, float dt) {
		entt::registry& registry = scene.GetRegistry();
		for (auto it = Characters.begin(); it != Characters.end();) {
			const bool keep = registry.valid(it->first)
				&& registry.all_of<CharacterController3DComponent, Transform3DComponent>(it->first)
				&& IsEnabled(registry, it->first);
			it = keep ? std::next(it) : Characters.erase(it);
		}
		if (!(dt > 0.0f)) return;

		const JPH::Vec3 up = JPH::Vec3::sAxisY();
		auto view = registry.view<CharacterController3DComponent, Transform3DComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>);
		for (auto [entity, controller, transform] : view.each()) {
			const Vec3 worldPosition = transform.GetWorldPosition();
			CharacterRecord& record = Characters[entity];
			const bool shapeChanged = !record.Character || !Near(record.Radius, controller.Radius) || !Near(record.Height, controller.Height)
				|| !Near(record.Center, controller.Center) || !Near(record.SkinWidth, controller.SkinWidth);
			const bool created = !record.Character;
			if (shapeChanged && !BuildCharacter(entity, controller, worldPosition, record)) {
				Characters.erase(entity);
				continue;
			}
			if (created) {
				record.ResetInterpolation(worldPosition);
			}
			else if (!Near(worldPosition, record.LastWorldPosition) && !(record.Presented && Near(worldPosition, record.PresentedPosition))) {
				// Moved by a script, the inspector or a parent: teleport without a sweep.
				record.Character->SetPosition(JPH::RVec3(ToJolt(worldPosition)));
				record.ResetInterpolation(worldPosition);
			}
			record.Interpolate = controller.Interpolate;
			JPH::CharacterVirtual& character = *record.Character;
			character.SetMaxSlopeAngle(glm::radians(std::clamp(std::isfinite(controller.MaxSlope) ? controller.MaxSlope : 45.0f, 0.0f, 89.0f)));

			const float gravityScale = std::isfinite(controller.GravityScale) ? controller.GravityScale : 1.0f;
			const JPH::Vec3 gravity = System.GetGravity() * gravityScale;
			// Same shape as Jolt's CharacterVirtual sample: ground velocity while standing, own vertical velocity in the air.
			character.UpdateGroundVelocity();
			const JPH::Vec3 vertical = character.GetLinearVelocity().Dot(up) * up;
			const JPH::Vec3 groundVelocity = character.GetGroundVelocity();
			const bool towardsGround = (vertical - groundVelocity).Dot(up) < 0.1f;
			JPH::Vec3 velocity;
			if (character.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround && towardsGround) {
				velocity = groundVelocity;
				if (controller.PendingJumpSpeed > 0.0f && std::isfinite(controller.PendingJumpSpeed)) velocity += controller.PendingJumpSpeed * up;
			}
			else {
				velocity = vertical;
			}
			controller.PendingJumpSpeed = 0.0f;
			velocity += gravity * dt;
			JPH::Vec3 move = IsFinite(controller.MoveVelocity) ? ToJolt(controller.MoveVelocity) : JPH::Vec3::sZero();
			move -= move.Dot(up) * up;
			velocity += move;
			character.SetLinearVelocity(velocity);

			JPH::CharacterVirtual::ExtendedUpdateSettings update;
			const float step = std::isfinite(controller.StepHeight) ? std::clamp(controller.StepHeight, 0.0f, 10.0f) : 0.0f;
			update.mWalkStairsStepUp = up * step;
			update.mStickToFloorStepDown = -up * step;
			CollectCharacterIgnoredBodies(registry, entity);
			const CharacterBodyFilter bodyFilter(BodyLayers, LayerSettings.GetCollisionMask(GetEntityPhysicsLayer(registry, entity)), CharacterIgnoredBodies);
			const Vec3 before = FromJolt(JPH::Vec3(character.GetPosition()));
			character.ExtendedUpdate(dt, gravity, update, {}, {}, bodyFilter, {}, *Runtime.TempAllocator);
			const Vec3 after = FromJolt(JPH::Vec3(character.GetPosition()));
			const Vec3 moved = (after - before) / dt;

			// A ceiling ends the rise at once instead of pinning the character until gravity wins.
			const float risingSpeed = velocity.Dot(up);
			if (risingSpeed > 0.0f && moved.y < risingSpeed - 1e-3f) {
				JPH::Vec3 corrected = character.GetLinearVelocity();
				corrected -= corrected.Dot(up) * up;
				corrected += std::max(moved.y, 0.0f) * up;
				character.SetLinearVelocity(corrected);
			}

			const auto state = character.GetGroundState();
			controller.IsGrounded = state == JPH::CharacterBase::EGroundState::OnGround;
			controller.IsOnSteepGround = state == JPH::CharacterBase::EGroundState::OnSteepGround;
			controller.GroundNormal = character.IsSupported() ? FromJolt(character.GetGroundNormal()) : Vec3(0.0f);
			controller.Velocity = moved;

			SetWorldPosition(registry, entity, transform, after);
			record.PreviousPosition = record.CurrentPosition;
			record.CurrentPosition = after;
			record.LastWorldPosition = transform.GetWorldPosition();
			record.Presented = false;
			if (!record.Interpolate) record.PreviousPosition = after;
		}
	}

	void PhysicsWorld3D::Impl::PresentCharacters(Scene& scene, float alpha) {
		entt::registry& registry = scene.GetRegistry();
		alpha = std::clamp(alpha, 0.0f, 1.0f);
		for (auto& [entity, record] : Characters) {
			if (!record.Interpolate || !registry.valid(entity)) continue;
			auto* transform = registry.try_get<Transform3DComponent>(entity);
			if (!transform) continue;
			const Vec3 world = transform->GetWorldPosition();
			// A script moved it since the last step: show that, don't blend over it.
			if (!Near(world, record.LastWorldPosition) && !(record.Presented && Near(world, record.PresentedPosition))) continue;
			SetWorldPosition(registry, entity, *transform, glm::mix(record.PreviousPosition, record.CurrentPosition, alpha));
			record.PresentedPosition = transform->GetWorldPosition();
			record.Presented = true;
		}
	}
}

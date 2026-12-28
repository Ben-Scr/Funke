#pragma once

#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics/PhysicsLayers.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Scene/Scene.hpp"
#include <Jolt/Jolt.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Funke {
	namespace PhysicsWorldDetail {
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

		// Type registration is process-wide and never undone; the job system and temp allocator live
		// while any world does and are shared, since worlds only step on the main thread.
		struct JoltRuntime {
			std::unique_ptr<JPH::TempAllocator> TempAllocator;
			std::unique_ptr<JPH::JobSystem> JobSystem;
		};

		inline JPH::Vec3 ToJolt(const Vec3& v) { return JPH::Vec3(v.x, v.y, v.z); }
		inline JPH::Quat ToJolt(const glm::quat& q) { return JPH::Quat(q.x, q.y, q.z, q.w).Normalized(); }
		inline Vec3 FromJolt(JPH::Vec3Arg v) { return { v.GetX(), v.GetY(), v.GetZ() }; }
		inline glm::quat FromJolt(JPH::QuatArg q) { return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ()); }

		inline uint64_t EntityToUserData(EntityHandle entity) { return static_cast<uint64_t>(entt::to_integral(entity)) + 1; }
		inline EntityHandle UserDataToEntity(uint64_t data) {
			return data == 0 ? entt::null : static_cast<EntityHandle>(static_cast<entt::id_type>(data - 1));
		}

		struct Pose {
			Vec3 Position{ 0.0f };
			glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
			Vec3 Scale{ 1.0f };
		};

		// DecomposePose(matrix).Scale without the rotation work; Sync needs only the scale for most colliders.
		inline Vec3 DecomposeScale(const glm::mat4& matrix) {
			const Vec3 axes[3] = { Vec3(matrix[0]), Vec3(matrix[1]), Vec3(matrix[2]) };
			Vec3 scale{ glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2]) };
			if (glm::dot(glm::cross(axes[0], axes[1]), axes[2]) < 0.0f) {
				scale.x = -scale.x;
			}
			return scale;
		}

		inline Pose DecomposePose(const glm::mat4& matrix) {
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

		inline bool Near(float a, float b) {
			return a == b || std::abs(a - b) <= 1e-4f * std::max(1.0f, std::max(std::abs(a), std::abs(b)));
		}
		inline bool Near(const Vec3& a, const Vec3& b) { return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z); }
		inline bool Near(const glm::quat& a, const glm::quat& b) { return std::abs(glm::dot(a, b)) >= 1.0f - 1e-6f; }
		inline bool Near(const glm::mat4& a, const glm::mat4& b) {
			for (int c = 0; c < 4; ++c) {
				for (int r = 0; r < 4; ++r) {
					if (!Near(a[c][r], b[c][r])) return false;
				}
			}
			return true;
		}

		// Whether a script, the inspector or a parent moved a transform. A few float steps at the value's own
		// magnitude absorb hierarchy round-trip rounding; Near's 1e-4 relative band would swallow 0.5 m at 10 km.
		inline bool SamePoseValue(float a, float b) {
			return a == b || std::abs(a - b) <= 6.0f * std::numeric_limits<float>::epsilon() * std::max(1.0f, std::max(std::abs(a), std::abs(b)));
		}
		inline bool SamePosition(const Vec3& a, const Vec3& b) {
			return SamePoseValue(a.x, b.x) && SamePoseValue(a.y, b.y) && SamePoseValue(a.z, b.z);
		}
		inline bool SamePose(const glm::mat4& a, const glm::mat4& b) {
			// Nearly every body of a level: untouched since the last step.
			if (std::memcmp(&a, &b, sizeof(glm::mat4)) == 0) return true;
			for (int c = 0; c < 4; ++c) {
				for (int r = 0; r < 4; ++r) {
					if (!SamePoseValue(a[c][r], b[c][r])) return false;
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

		inline uint64_t PairKey(JPH::BodyID a, JPH::BodyID b) {
			return (static_cast<uint64_t>(a.GetIndexAndSequenceNumber()) << 32) | b.GetIndexAndSequenceNumber();
		}

		inline uint64_t SortedPairKey(JPH::BodyID a, JPH::BodyID b) {
			return b < a ? PairKey(b, a) : PairKey(a, b);
		}

		inline bool IsFinite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

		JPH::Ref<JPH::Shape> CreateOrNull(const JPH::ShapeSettings& settings, EntityHandle entity, const char* what);
	}

	// The Jolt simulation behind one world, or behind all worlds of the common one. A body belongs to the world whose
	// scene holds its entity.
	struct PhysicsWorld3D::Simulation final : public JPH::ContactListener, public JPH::BodyActivationListener {
		static constexpr JPH::uint k_MaxBodies = 65536;

		struct RawContact {
			JPH::BodyID A, B;
			bool Added = false;
			bool IsTrigger = false;
			Vec3 Point{ 0.0f };
			Vec3 Normal{ 0.0f };
			Vec3 RelativeVelocity{ 0.0f }; // B minus A, before the impact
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
			Vec3 RelativeVelocity{ 0.0f }; // B minus A, before the impact
		};

		struct PendingEvent {
			JPH::BodyID A, B;
			CollisionPhase3D Phase = CollisionPhase3D::Enter;
			bool IsTrigger = false;
			Vec3 Point{ 0.0f };
			Vec3 Normal{ 0.0f };
			Vec3 RelativeVelocity{ 0.0f }; // B minus A, before the impact
		};

		struct BodyOwner {
			Impl* World = nullptr;
			EntityHandle Entity = entt::null;
			JPH::uint32 Body = JPH::BodyID::cInvalidBodyID; // index and sequence number; tells a reused index apart
			enum class Motion : uint8_t { Unknown, Static, Moving } BodyMotion = Motion::Unknown;
		};

		PhysicsWorldDetail::JoltRuntime& Runtime;
		PhysicsWorldDetail::BroadPhaseLayerMap BroadPhaseMap;
		PhysicsWorldDetail::ObjectVsBroadPhaseFilter ObjectVsBroadPhase;
		PhysicsWorldDetail::ObjectLayerPairs ObjectPairs;
		JPH::PhysicsSystem System;
		std::array<std::atomic<bool>, k_MaxBodies> ActivatedSinceWriteBack{};
		// Immutable while Jolt steps, including on its worker threads.
		std::array<uint64_t, k_MaxBodies> BodyLayers{};
		PhysicsLayerSettings LayerSettings;
		std::vector<Impl*> Worlds;
		uint32_t NextWorldOrder = 0;
		std::vector<BodyOwner> Owners; // by body index

		std::mutex ContactMutex;
		std::vector<RawContact> RawContacts;
		// Jolt's workers report contacts all at once: one shared lock made them take turns. Each thread queues into its
		// own shard, and the pairs of the last step, which only change after a step, are looked up without a lock.
		struct ContactShard {
			std::mutex Mutex;
			std::vector<RawContact> Contacts;
		};
		std::array<ContactShard, 32> ContactShards;
		std::array<std::mutex, 64> PairLocks; // by pair key, for the point and normal of a persisting contact
		std::unordered_map<uint64_t, ActivePair> ActivePairs;
		std::vector<PendingEvent> PendingEvents;
		// Sorted body pairs of joints with Collide Connected off. Read by OnContactValidate during the step.
		std::unordered_set<uint64_t> NoCollidePairs;
		// Sorted pairs that belong to one object: a body and its sensor, a controller's body and the colliders below it.
		std::unordered_set<uint64_t> OwnPairs;
		float LastSubStepDt = 0.0f;

		Simulation();
		~Simulation() override;
		static std::shared_ptr<Simulation> Acquire(PhysicsSimulation3D kind);

		void OnBodyActivated(const JPH::BodyID& bodyId, JPH::uint64) override;
		void OnBodyDeactivated(const JPH::BodyID&, JPH::uint64) override;
		JPH::ValidateResult OnContactValidate(const JPH::Body& a, const JPH::Body& b,
			JPH::RVec3Arg, const JPH::CollideShapeResult&) override;
		void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override;
		void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) override;
		void OnContactRemoved(const JPH::SubShapeIDPair& pair) override;
		static RawContact MakeContact(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold);
		void QueueContact(const RawContact& contact);
		void Step(float dt);
		void ResolveContacts();
		const BodyOwner* FindBodyOwner(JPH::BodyID id) const;
		void SetBodyOwner(JPH::BodyID id, Impl& world, EntityHandle entity, BodyOwner::Motion motion);
		void ForgetBodyOwner(JPH::BodyID id);
		bool IsMoving(JPH::BodyID id) const;
		// Velocity of the character controller this body belongs to: Jolt only teleports that body, so its own is zero.
		Vec3 GetCharacterVelocity(JPH::BodyID id) const; // dynamic or kinematic
		bool IsAsleep(JPH::BodyID id) const;
		bool Exists(JPH::BodyID id) const { return FindBodyOwner(id) != nullptr; }
		void ForgetBodyContacts(JPH::BodyID id, bool notifyExit);
		void ForgetWorldContacts(const Impl& world);
		template <typename TPredicate>
		void ForgetContacts(bool notifyExit, TPredicate&& leaving);
		// Drops every cached contact and wakes all worlds, so changed collision filters apply at once.
		void RefilterAll();
	};

	struct PhysicsWorld3D::Impl final {
		static constexpr JPH::uint k_MaxBodies = Simulation::k_MaxBodies;

		struct BodyRecord {
			JPH::BodyID Id;
			// The trigger colliders of an owner that also has solid ones; follows Id. Invalid without such a mix.
			JPH::BodyID Sensor;
			JPH::EMotionType Motion = JPH::EMotionType::Static;
			PhysicsWorldDetail::BodyDesc Desc;
			// The owner's Transform3D world matrix as of our last write or teleport.
			glm::mat4 LastWorld{ 1.0f };
			bool KinematicMoving = false;
			bool HasLayer = false; // BodyLayers holds its layer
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

		std::shared_ptr<Simulation> Shared;
		// Parts of Shared used all over this world.
		PhysicsWorldDetail::JoltRuntime& Runtime;
		JPH::PhysicsSystem& System;
		std::array<uint64_t, k_MaxBodies>& BodyLayers;
		PhysicsLayerSettings& LayerSettings;
		uint32_t Order = 0; // creation order in Shared, for stable query results

		Scene* OwningScene = nullptr;
		std::unordered_map<EntityHandle, BodyRecord> Bodies;
		struct BodyPoseUpdate {
			EntityHandle Owner;
			BodyRecord* Record;
			int HierarchyDepth;
		};
		std::vector<BodyPoseUpdate> PoseUpdates;
		std::unordered_map<EntityHandle, PhysicsWorldDetail::BodyDesc> Desired;
		uint64_t DesiredStamp = 0;
		PhysicsSyncStats3D SyncStats;
		struct ColliderSnapshot {
			EntityHandle Entity = entt::null;
			EntityHandle Owner = entt::null;
			PhysicsWorldDetail::BodyDesc* Body = nullptr;
			PhysicsWorldDetail::ColliderDesc Desc;
			std::array<std::byte, 64> Component{}; // the collider component Desc was gathered from
			glm::mat4 World{ 1.0f };
			glm::mat4 OwnerWorld{ 1.0f };
			glm::mat4 Relative{ 1.0f };
		};
		std::array<std::vector<ColliderSnapshot>, 4> ColliderSnapshots;
		// Desired's entries with their bodies in one array: a sync visits every body, and hashing each owner several
		// times cost more than comparing it. Both maps keep their nodes in place; rebuilt when an entry comes or goes.
		struct BodyLink {
			EntityHandle Owner = entt::null;
			PhysicsWorldDetail::BodyDesc* Desc = nullptr;
			BodyRecord* Record = nullptr; // null: no body could be created, retried every sync
		};
		std::vector<BodyLink> BodyLinks;
		bool BodyLinksValid = false;
		bool BodyLimitReported = false;
		// Bodies the simulation moves, as of the last sync.
		std::vector<std::pair<EntityHandle, BodyRecord*>> DynamicBodies;
		// Records with a Sensor that has to follow a moving body, as of the last sync.
		std::vector<const BodyRecord*> SensorBodies;
		std::vector<std::pair<EntityHandle, EntityHandle>> HierarchySnapshots;
		std::vector<EntityHandle> RigidbodyOwners;
		std::vector<PhysicsWorldDetail::BodyDesc*> RigidbodyDescs; // their entries in Desired

		struct CharacterRecord {
			JPH::Ref<JPH::CharacterVirtual> Character;
			// Shape inputs the capsule was built from; a change rebuilds it in place.
			float Radius = 0.0f;
			float Height = 0.0f;
			Vec3 Center{ 0.0f };
			float SkinWidth = 0.0f;
			bool Interpolate = true;
			bool WantsBody = false; // the setting it was built with
			bool HasBody = false;
			uint64_t Layer = 0; // of its body
			std::vector<uint64_t> OwnPairs; // its entries in Shared->OwnPairs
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
		// Declared after Shared: characters reference its System and must go first.
		std::unordered_map<EntityHandle, CharacterRecord> Characters;
		std::vector<JPH::BodyID> CharacterIgnoredBodies;

		// One record per joint component (entity + kind). The fields the constraint was built from tell
		// SyncJoints when to rebuild; the live ones are pushed into it when they change.
		struct JointRecord {
			JPH::Ref<JPH::TwoBodyConstraint> Constraint;
			JPH::BodyID BodyA;
			JPH::BodyID BodyB;      // invalid: fixed to the world
			uint64_t Stamp = 0;
			int Diagnostic = 0;     // last reported problem, so it is logged once
			EntityHandle Connected = entt::null;
			Vec3 Anchor{ 0.0f };
			Vec3 ConnectedAnchor{ 0.0f };
			bool AutoAnchor = false;
			bool Collide = false;
			Vec3 Axis{ 0.0f };
			bool AutoDistance = false;
			float MeasuredDistance = 0.0f;
			// Live values as last pushed into the constraint.
			bool LiveValid = false;
			bool EnableLimit = false, EnableMotor = false;
			float Lower = 0.0f, Upper = 0.0f, MotorSpeed = 0.0f, MaxMotorTorque = 0.0f;
			float MinDistance = 0.0f, MaxDistance = 0.0f, SpringFrequency = 0.0f, SpringDamping = 0.0f;
		};
		std::unordered_map<uint64_t, JointRecord> Joints;
		uint64_t JointStamp = 0;
		// This world's entries in Shared->NoCollidePairs.
		std::vector<uint64_t> NoCollidePairs;
		bool JointPairsDirty = false;

		explicit Impl(PhysicsSimulation3D simulation);
		~Impl();

		void DestroyBody(BodyRecord& record, bool notifyExit);
		void FollowSensors();

		bool CreateBody(EntityHandle owner, const PhysicsWorldDetail::BodyDesc& desc, const PhysicsWorldDetail::Pose& pose, BodyRecord& record);
		bool IsEnabled(const entt::registry& registry, EntityHandle entity) const;
		EntityHandle FindOwner(const entt::registry& registry, EntityHandle entity) const;
		bool RefreshOwnership(entt::registry& registry);
		void InvalidateOwner(EntityHandle owner);
		const glm::mat4& GetInverseFrame(PhysicsWorldDetail::BodyDesc& body, const glm::mat4& world);
		template <typename TCollider, typename TFill>
		void GatherColliders(entt::registry& registry, PhysicsWorldDetail::ColliderKind kind, bool ownershipChanged, TFill&& fill);
		PhysicsWorldDetail::BodyDesc& TouchDesired(EntityHandle owner);
		void BuildDesiredBodies(entt::registry& registry);
		void Sync(Scene& scene, float dt);

		static void ApplyWorldPose(entt::registry& registry, EntityHandle owner, Transform3DComponent& transform,
			const Vec3& worldPosition, const glm::quat& worldRotation);
		void QueuePoseUpdate(const entt::registry& registry, EntityHandle owner, BodyRecord& record);
		static bool SettledRootPose(const entt::registry& registry, EntityHandle owner,
			const Transform3DComponent& transform, const BodyRecord& record);
		void ApplyPoseUpdates(entt::registry& registry, bool presenting, float alpha = 1.0f);
		void WriteBack(Scene& scene);
		void Present(Scene& scene, float alpha);
		const BodyRecord* FindRecord(EntityHandle owner) const;
		float GetMass(JPH::BodyID id) const;

		struct JointBodies {
			const BodyRecord* A = nullptr;
			EntityHandle OwnerA = entt::null;
			const BodyRecord* B = nullptr;   // null: the world
			EntityHandle OwnerB = entt::null;
		};

		void ReleaseJoint(JointRecord& joint);
		void WakeJoint(const JointRecord& joint);
		JPH::RVec3 OnLiveBody(const glm::mat4& ownerWorld, JPH::BodyID body, const Vec3& worldPoint) const;
		JPH::Vec3 AxisOnLiveBody(const glm::mat4& ownerWorld, JPH::BodyID body, const Vec3& worldAxis) const;
		int ResolveJointBodies(const entt::registry& registry, EntityHandle entity, const Joint3DBase& joint, JointBodies& out) const;
		static const char* JointKindName(JointKind3D kind);
		void ReportJointProblem(JointRecord& record, EntityHandle entity, JointKind3D kind, int code);
		bool SameStructure(const JointRecord& r, const Joint3DBase& j) const;
		void StoreStructure(JointRecord& r, const Joint3DBase& j);
		static void HingeLimits(const HingeJoint3DComponent& j, float& lower, float& upper);
		static void DistanceRange(const DistanceJoint3DComponent& j, float measured, float& minDistance, float& maxDistance);
		void ApplyLive(JointRecord& r, const HingeJoint3DComponent& j);
		void ApplyLive(JointRecord& r, const DistanceJoint3DComponent& j);
		void ApplyLive(JointRecord&, const FixedJoint3DComponent&);
		template <typename T>
		void SyncJointType(entt::registry& registry, JointKind3D kind);
		void SyncJoints(entt::registry& registry);
		const JointRecord* FindJoint(EntityHandle entity, JointKind3D kind) const;

		class QueryBodyFilter final : public JPH::BodyFilter {
		public:
			QueryBodyFilter(const Impl& world, const PhysicsQueryFilter3D& filter) : m_World(world), m_Filter(filter) {
				const Scene* scene = filter.IgnoreScene ? filter.IgnoreScene : world.OwningScene;
				if (filter.IgnoreEntity == entt::null || !scene) return;
				const entt::registry& registry = scene->GetRegistry();
				if (!registry.valid(filter.IgnoreEntity)) return;
				for (const Impl* owner : world.Shared->Worlds) {
					if (owner->OwningScene != scene) continue;
					if (const BodyRecord* record = owner->FindRecord(owner->FindOwner(registry, filter.IgnoreEntity))) {
						m_Ignored = record->Id;
						m_IgnoredSensor = record->Sensor;
					}
					if (const auto found = owner->Characters.find(filter.IgnoreEntity); found != owner->Characters.end() && found->second.Character)
						m_IgnoredCharacter = found->second.Character->GetInnerBodyID();
					return;
				}
			}
			bool ShouldCollide(const JPH::BodyID& id) const override {
				return id != m_Ignored && id != m_IgnoredSensor && id != m_IgnoredCharacter;
			}
			bool ShouldCollideLocked(const JPH::Body& body) const override {
				return (m_Filter.IncludeTriggers || !body.IsSensor())
					&& (m_World.BodyLayers[body.GetID().GetIndex()] & m_Filter.LayerMask) != 0;
			}
		private:
			const Impl& m_World;
			const PhysicsQueryFilter3D& m_Filter;
			JPH::BodyID m_Ignored, m_IgnoredSensor, m_IgnoredCharacter;
		};

		struct HitCollider {
			uint32_t World = 0; // its Order
			OverlapHit3D Collider;
		};
		HitCollider ColliderOf(const JPH::Body& body, const JPH::SubShapeID& subShape) const {
			HitCollider hit;
			hit.Collider.Entity = PhysicsWorldDetail::UserDataToEntity(body.GetShape()->GetSubShapeUserData(subShape));
			if (hit.Collider.Entity == entt::null) hit.Collider.Entity = PhysicsWorldDetail::UserDataToEntity(body.GetUserData());
			if (const Simulation::BodyOwner* owner = Shared->FindBodyOwner(body.GetID())) {
				hit.World = owner->World->Order;
				hit.Collider.OwningScene = owner->World->OwningScene;
			}
			return hit;
		}

		struct QueryHit {
			RaycastHit3D Hit;
			uint32_t World = 0;
			void SetCollider(const HitCollider& collider) {
				World = collider.World;
				Hit.OwningScene = collider.Collider.OwningScene;
				Hit.Entity = collider.Collider.Entity;
			}
			float Depth = 0.0f;
		};

		// Appends converted shape-cast hits; allHits = false keeps only the closest. False for invalid input.
		bool CastShapeInto(const QueryShape3D& shape, const Vec3& direction, float maxDistance,
			const PhysicsQueryFilter3D& filter, bool allHits, std::vector<QueryHit>& outHits) const;

		// ── Character controllers ───────────────────────────────────
		void UpdateCharacters(Scene& scene, float dt);
		void PresentCharacters(Scene& scene, float alpha);
		// Takes the controller's body and everything known about it out of the simulation.
		void ReleaseCharacter(CharacterRecord& record, bool notifyExit);
		void SyncCharacterBody(CharacterRecord& record, uint64_t layer);
		void ShiftBodies(entt::registry& registry, const glm::dvec3& delta);
		// After every world's bodies moved: a character may stand on another scene's floor.
		void ShiftCharacters(entt::registry& registry, const glm::dvec3& delta);
		bool BuildCharacter(EntityHandle entity, const CharacterController3DComponent& controller, const Vec3& position, CharacterRecord& record);
		void CollectCharacterIgnoredBodies(const entt::registry& registry, EntityHandle character);

		// One hit per collider, nearest first; returns the total and copies what fits.
		static size_t FinishHits(std::vector<QueryHit>& hits, std::span<RaycastHit3D> out) {
			const auto byEntity = [](const QueryHit& a, const QueryHit& b) {
				if (a.World != b.World) return a.World < b.World;
				return entt::to_integral(a.Hit.Entity) < entt::to_integral(b.Hit.Entity);
			};
			const auto nearer = [](const QueryHit& a, const QueryHit& b) {
				if (a.Hit.Distance != b.Hit.Distance) return a.Hit.Distance < b.Hit.Distance;
				return a.Depth > b.Depth;
			};
			std::sort(hits.begin(), hits.end(), [&](const QueryHit& a, const QueryHit& b) {
				return byEntity(a, b) || (!byEntity(b, a) && nearer(a, b));
			});
			hits.erase(std::unique(hits.begin(), hits.end(), [](const QueryHit& a, const QueryHit& b) { return a.World == b.World && a.Hit.Entity == b.Hit.Entity; }), hits.end());
			std::sort(hits.begin(), hits.end(), [&](const QueryHit& a, const QueryHit& b) {
				return nearer(a, b) || (!nearer(b, a) && byEntity(a, b));
			});
			const size_t written = std::min(hits.size(), out.size());
			for (size_t i = 0; i < written; ++i) out[i] = hits[i].Hit;
			return hits.size();
		}
	};
} // namespace Funke

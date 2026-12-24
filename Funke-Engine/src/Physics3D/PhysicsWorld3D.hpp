#pragma once
#include "Core/Export.hpp"
#include "Collections/Vec2.hpp"
#include "Scene/EntityHandle.hpp"

#include <glm/gtc/quaternion.hpp>

#include <functional>
#include <memory>
#include <span>
#include <utility>

namespace Funke {
	class Scene;

	enum class ForceMode3D : int {
		Force = 0,          // mass * distance / time^2, applied over the next step
		Impulse = 1,        // mass * distance / time, applied instantly
		Acceleration = 2,   // like Force but ignores mass
		VelocityChange = 3  // like Impulse but ignores mass
	};

	// Ray and shape-cast hit. Entity is the collider's entity (a compound child, not its Rigidbody3D owner).
	// For a shape cast, Distance is how far the shape travelled, Point lies on the hit collider and Normal
	// points from that surface toward the cast shape. Distance 0 means the shape started overlapping it.
	// OwningScene is the scene Entity lives in: worlds of the common simulation hit each other's colliders.
	struct RaycastHit3D {
		Scene* OwningScene = nullptr;
		EntityHandle Entity = entt::null;
		Vec3 Point{ 0.0f };
		Vec3 Normal{ 0.0f };
		float Distance = 0.0f;
	};

	struct OverlapHit3D {
		Scene* OwningScene = nullptr;
		EntityHandle Entity = entt::null;
	};

	enum class QueryShapeType3D : uint8_t { Sphere = 0, Capsule = 1, Box = 2 };

	// A world-space query volume. A capsule runs along its local Y axis; HalfHeight excludes the caps.
	struct FUNKE_API QueryShape3D {
		QueryShapeType3D Type = QueryShapeType3D::Sphere;
		Vec3 Center{ 0.0f };
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		float Radius = 0.5f;
		float HalfHeight = 0.0f;
		Vec3 HalfExtents{ 0.5f };

		static QueryShape3D Sphere(const Vec3& center, float radius);
		// The capsule whose cap spheres are centred on point1 and point2.
		static QueryShape3D Capsule(const Vec3& point1, const Vec3& point2, float radius);
		static QueryShape3D Box(const Vec3& center, const Vec3& halfExtents, const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
	};

	// Candidate filter shared by every query. Membership comes from the body owner, like contacts.
	// IgnoreEntity excludes the whole body that holds it (pass the querying entity to skip itself).
	struct PhysicsQueryFilter3D {
		uint64_t LayerMask = ~uint64_t(0);
		bool IncludeTriggers = false;
		EntityHandle IgnoreEntity = entt::null;
		const Scene* IgnoreScene = nullptr; // where IgnoreEntity lives; null = the queried world's own scene
	};

	struct Collision3D {
		// Each side's scene; a side whose body is gone (Exit) has neither scene nor entity.
		Scene* SceneA = nullptr;
		Scene* SceneB = nullptr;
		EntityHandle EntityA = entt::null;
		EntityHandle EntityB = entt::null;
		Vec3 ContactPoint{ 0.0f };
		// Points from A to B.
		Vec3 Normal{ 0.0f };
		// Linear velocity of B minus that of A when the contact began, before the step resolved it.
		// Stay and Exit repeat it.
		Vec3 RelativeVelocity{ 0.0f };
		// At least one side is a trigger: routed to OnTrigger*3D.
		bool IsTrigger = false;
	};

	enum class CollisionPhase3D : int { Enter = 0, Stay = 1, Exit = 2 };

	enum class JointKind3D : int;

	// A live joint as of the last step. Forces in N and torques in N·m are what the joint applied to body A,
	// the entity holding the joint (world space).
	struct JointState3D {
		bool Created = false;
		Vec3 ReactionForce{ 0.0f };
		Vec3 ReactionTorque{ 0.0f };   // Fixed only
		Vec3 AnchorA{ 0.0f };          // world positions of the two joint points
		Vec3 AnchorB{ 0.0f };
		float Angle = 0.0f;            // Hinge: radians from the built pose
		float AngularSpeed = 0.0f;     // Hinge: radians per second of B relative to A around the axis
		float MotorTorque = 0.0f;      // Hinge
		float CurrentDistance = 0.0f;  // Distance: meters between the anchors
	};

	struct PhysicsSyncStats3D {
		size_t OwnerSearches = 0;
		size_t OwnerFramesRecomputed = 0;
		size_t ColliderPosesRecomputed = 0;
		size_t BodyDescriptionsRebuilt = 0;
		size_t CompoundSorts = 0;
		size_t SleepingPoseReadsSkipped = 0;
		size_t PoseWrites = 0;
		// Bodies and character controllers whose Transform3D was moved from outside since the last step.
		size_t ExternalPoseChanges = 0;
		// Present calls since the last sync that left a body or controller alone because it was moved from outside.
		size_t PresentSkips = 0;
	};

	enum class PhysicsSimulation3D : uint8_t {
		Own,    // isolated: tests, detached scenes
		Common  // shared by every live world created with it, so their bodies collide and queries see them all
	};

	// The bodies, joints and characters of one scene. Entities stay the source of truth: Simulate() rebuilds bodies whose
	// Rigidbody3D/collider fields or scale changed, teleports bodies whose Transform3D was moved from
	// outside, moves character controllers, steps, and writes dynamic bodies back into Transform3D.
	class FUNKE_API PhysicsWorld3D {
	public:
		explicit PhysicsWorld3D(PhysicsSimulation3D simulation = PhysicsSimulation3D::Own);
		// Takes only this scene's bodies out; what touched them gets an Exit and wakes up.
		~PhysicsWorld3D();

		PhysicsWorld3D(const PhysicsWorld3D&) = delete;
		PhysicsWorld3D& operator=(const PhysicsWorld3D&) = delete;

		void Simulate(Scene& scene, float dt);
		// One step for several worlds of the common simulation, in the given order.
		static void SimulateTogether(std::span<const std::pair<PhysicsWorld3D*, Scene*>> worlds, float dt);
		// The world origin moved by delta and the Transform3Ds already follow (WorldOrigin): bodies, joints, characters and
		// interpolation move along. Velocities, sleep, contacts and warm starting stay, and no contact event is raised.
		static void ShiftOrigin(std::span<const std::pair<PhysicsWorld3D*, Scene*>> worlds, const glm::dvec3& delta);

		// Building blocks of Simulate, public for tests.
		void SyncFromScene(Scene& scene, float dt);
		// Moves every enabled CharacterController3D by one fixed step against the synced bodies, before Step
		// (so a kinematic platform's velocity carries characters standing on it).
		void UpdateCharacters(Scene& scene, float dt);
		// Steps the whole simulation, including the other worlds sharing it.
		void Step(float dt);
		void WriteBackToScene(Scene& scene);
		// Per frame: moves interpolating bodies' Transform3D between their last two steps by alpha (0..1).
		void Present(Scene& scene, float alpha);

		// Contacts are paired per body, so a compound body touching another reports once. Hands out (once) the
		// events of the whole simulation, so one world of a common simulation dispatches for all.
		void DispatchContacts(const std::function<void(const Collision3D&, CollisionPhase3D)>& callback);
		// Every touching body pair with its latest point and normal (debug drawing), a pair across two worlds in one of them; the callback must not touch the world.
		void ForEachActiveContact(const std::function<void(const Vec3& point, const Vec3& normal, bool isTrigger)>& callback) const;

		bool Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, RaycastHit3D& outHit) const;
		// Membership is taken from the rigidbody owner, including compound children.
		bool Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, RaycastHit3D& outHit,
			uint64_t layerMask, bool includeTriggers = false) const;

		bool CheckSphere(const Vec3& center, float radius, uint64_t layerMask = ~uint64_t(0), bool includeTriggers = false) const;

		// Multi-hit queries report at most one hit per collider, sorted by distance (start overlaps first,
		// deepest first; ties by entity). They write the first min(total, outHits.size()) hits and return the
		// total, so a return value above the span size means the buffer overflowed and the farthest were dropped.
		bool Raycast(const Vec3& origin, const Vec3& direction, float maxDistance, RaycastHit3D& outHit, const PhysicsQueryFilter3D& filter) const;
		size_t RaycastAll(const Vec3& origin, const Vec3& direction, float maxDistance, std::span<RaycastHit3D> outHits,
			const PhysicsQueryFilter3D& filter = {}) const;
		// Sweeps the shape along direction; the closest hit, where a starting overlap counts as distance 0.
		bool ShapeCast(const QueryShape3D& shape, const Vec3& direction, float maxDistance, RaycastHit3D& outHit,
			const PhysicsQueryFilter3D& filter = {}) const;
		size_t ShapeCastAll(const QueryShape3D& shape, const Vec3& direction, float maxDistance, std::span<RaycastHit3D> outHits,
			const PhysicsQueryFilter3D& filter = {}) const;
		// Colliders overlapping the shape, one entry per collider entity, in ascending entity order per scene.
		size_t Overlap(const QueryShape3D& shape, std::span<OverlapHit3D> outColliders, const PhysicsQueryFilter3D& filter = {}) const;
		// For a world with its own simulation, where the scene is known.
		size_t Overlap(const QueryShape3D& shape, std::span<EntityHandle> outColliders, const PhysicsQueryFilter3D& filter = {}) const;

		// Gravity belongs to the simulation: worlds sharing one share it.
		Vec3 GetGravity() const;
		void SetGravity(const Vec3& gravity);

		size_t GetBodyCount() const;
		size_t GetCharacterCount() const;
		// Joints whose Jolt constraint exists (both bodies present and valid).
		size_t GetJointCount() const;
		// False (and a default state) when the entity's joint of that kind has no live constraint.
		bool GetJointState(EntityHandle entity, JointKind3D kind, JointState3D& out) const;
		PhysicsSyncStats3D GetLastSyncStats() const;
		// The entity owning the body that holds `entity`'s colliders (itself or a Rigidbody3D ancestor).
		EntityHandle FindBodyOwner(Scene& scene, EntityHandle entity) const;
		// Creates or refreshes the entity's body now, so script calls before the first step aren't lost.
		bool EnsureBody(Scene& scene, EntityHandle owner);
		// Unlike EnsureBody never syncs, so batch callers can sync once and skip body-less entities cheaply.
		bool HasBody(EntityHandle owner) const;

		// Body origin in world space as of the last step or teleport; zero without a body.
		Vec3 GetPosition(EntityHandle owner) const;
		Vec3 GetLinearVelocity(EntityHandle owner) const;
		void SetLinearVelocity(EntityHandle owner, const Vec3& velocity);
		Vec3 GetAngularVelocity(EntityHandle owner) const;
		void SetAngularVelocity(EntityHandle owner, const Vec3& velocity);
		void AddForce(EntityHandle owner, const Vec3& force, ForceMode3D mode);
		void AddForceAtPosition(EntityHandle owner, const Vec3& force, const Vec3& worldPosition, ForceMode3D mode);
		void AddTorque(EntityHandle owner, const Vec3& torque, ForceMode3D mode);
		bool IsSleeping(EntityHandle owner) const;
		void WakeUp(EntityHandle owner);
		void Sleep(EntityHandle owner);

	private:
		struct Simulation;
		struct Impl;
		std::unique_ptr<Impl> m_Impl;
	};

}

#include "pch.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics3D/PhysicsWorld3DInternal.hpp"
#include "Core/Time.hpp"
#include "Core/ThreadingSettings.hpp"
#if FUNKE_WITH_APPLICATION
#include "Core/Application.hpp"
#endif
#include "Project/ProjectManager.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/RegisterTypes.h>
#include <cstdarg>
#include <cstdio>
#include <ranges>
#include <thread>

namespace Funke {
	using namespace PhysicsWorldDetail;

	namespace {
		void JoltTrace(const char* format, ...) {
			char buffer[1024];
			va_list args;
			va_start(args, format);
			std::vsnprintf(buffer, sizeof(buffer), format, args);
			va_end(args);
			FNK_CORE_WARN_TAG("Physics3D", "Jolt: {}", buffer);
		}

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
	}

	PhysicsWorld3D::Simulation::Simulation() : Runtime(AcquireRuntime()) {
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

	PhysicsWorld3D::Simulation::~Simulation() {
		System.SetContactListener(nullptr);
		System.SetBodyActivationListener(nullptr);
		ReleaseRuntime();
	}

	std::shared_ptr<PhysicsWorld3D::Simulation> PhysicsWorld3D::Simulation::Acquire(PhysicsSimulation3D kind) {
		if (kind == PhysicsSimulation3D::Own) return std::make_shared<Simulation>();
		// Main thread only, like everything that owns a world. The last world takes the simulation with it, so the
		// next run starts with the project's gravity.
		static std::weak_ptr<Simulation> s_Common;
		std::shared_ptr<Simulation> simulation = s_Common.lock();
		if (!simulation) s_Common = simulation = std::make_shared<Simulation>();
		return simulation;
	}

	PhysicsWorld3D::Impl::Impl(PhysicsSimulation3D simulation)
		: Shared(Simulation::Acquire(simulation)), Runtime(Shared->Runtime), System(Shared->System),
		BodyLayers(Shared->BodyLayers), LayerSettings(Shared->LayerSettings), Order(Shared->NextWorldOrder++) {
		Shared->Worlds.push_back(this);
	}

	PhysicsWorld3D::Impl::~Impl() {
		for (CharacterRecord& record : Characters | std::views::values) ReleaseCharacter(record, true);
		Characters.clear();
		// Constraints point at their bodies and must leave the system first.
		for (JointRecord& joint : Joints | std::views::values) ReleaseJoint(joint);
		Joints.clear();
		for (uint64_t pair : NoCollidePairs) Shared->NoCollidePairs.erase(pair);
		if (Shared->Worlds.size() > 1) Shared->ForgetWorldContacts(*this);
		std::vector<JPH::BodyID> ids;
		ids.reserve(Bodies.size());
		for (const BodyRecord& record : Bodies | std::views::values) {
			ids.push_back(record.Id);
			Shared->ForgetBodyOwner(record.Id);
			if (record.Sensor.IsInvalid()) continue;
			ids.push_back(record.Sensor);
			Shared->ForgetBodyOwner(record.Sensor);
			Shared->OwnPairs.erase(SortedPairKey(record.Id, record.Sensor));
		}
		if (!ids.empty()) {
			JPH::BodyInterface& bodies = System.GetBodyInterface();
			bodies.RemoveBodies(ids.data(), static_cast<int>(ids.size()));
			bodies.DestroyBodies(ids.data(), static_cast<int>(ids.size()));
		}
		std::erase(Shared->Worlds, this);
	}

	void PhysicsWorld3D::Simulation::OnBodyActivated(const JPH::BodyID& bodyId, JPH::uint64) {
		ActivatedSinceWriteBack[bodyId.GetIndex()].store(true, std::memory_order_release);
	}

	void PhysicsWorld3D::Simulation::OnBodyDeactivated(const JPH::BodyID&, JPH::uint64) {}

	JPH::ValidateResult PhysicsWorld3D::Simulation::OnContactValidate(const JPH::Body& a, const JPH::Body& b,
		JPH::RVec3Arg, const JPH::CollideShapeResult&) {
		if (!NoCollidePairs.empty() && NoCollidePairs.contains(SortedPairKey(a.GetID(), b.GetID()))) {
			return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
		}
		if (!OwnPairs.empty() && OwnPairs.contains(SortedPairKey(a.GetID(), b.GetID()))) {
			return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
		}
		return (LayerSettings.GetCollisionMask(BodyLayers[a.GetID().GetIndex()]) & BodyLayers[b.GetID().GetIndex()]) != 0
			? JPH::ValidateResult::AcceptAllContactsForThisBodyPair
			: JPH::ValidateResult::RejectAllContactsForThisBodyPair;
	}

	void PhysicsWorld3D::Simulation::OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) {
		QueueContact(MakeContact(body1, body2, manifold));
	}

	void PhysicsWorld3D::Simulation::OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) {
		// Persisted contacts only refresh the reported point; pairing is driven by add/remove.
		const RawContact contact = MakeContact(body1, body2, manifold);
		const uint64_t key = PairKey(contact.A, contact.B);
		if (auto it = ActivePairs.find(key); it != ActivePairs.end()) {
			std::lock_guard lock(PairLocks[(key ^ (key >> 32)) % PairLocks.size()]);
			it->second.Point = contact.Point;
			it->second.Normal = contact.Normal;
		}
	}

	void PhysicsWorld3D::Simulation::OnContactRemoved(const JPH::SubShapeIDPair& pair) {
		RawContact contact;
		contact.A = pair.GetBody1ID();
		contact.B = pair.GetBody2ID();
		if (contact.B < contact.A) std::swap(contact.A, contact.B);
		QueueContact(contact);
	}

	PhysicsWorld3D::Simulation::RawContact PhysicsWorld3D::Simulation::MakeContact(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold) {
		RawContact contact;
		contact.A = body1.GetID();
		contact.B = body2.GetID();
		contact.Added = true;
		contact.IsTrigger = body1.IsSensor() || body2.IsSensor();
		contact.Point = manifold.mRelativeContactPointsOn1.empty()
			? FromJolt(JPH::Vec3(manifold.mBaseOffset))
			: FromJolt(JPH::Vec3(manifold.GetWorldSpaceContactPointOn1(0)));
		contact.Normal = FromJolt(manifold.mWorldSpaceNormal);
		// Jolt reports a new contact before it solves it, for continuous bodies too.
		contact.RelativeVelocity = FromJolt(body2.GetLinearVelocity() - body1.GetLinearVelocity());
		if (contact.B < contact.A) {
			std::swap(contact.A, contact.B);
			contact.Normal = -contact.Normal;
			contact.RelativeVelocity = -contact.RelativeVelocity;
		}
		return contact;
	}

	void PhysicsWorld3D::Simulation::QueueContact(const RawContact& contact) {
		static std::atomic<uint32_t> s_NextShard{ 0 };
		thread_local const uint32_t t_Shard = s_NextShard.fetch_add(1, std::memory_order_relaxed);
		ContactShard& shard = ContactShards[t_Shard % ContactShards.size()];
		std::lock_guard lock(shard.Mutex);
		shard.Contacts.push_back(contact);
	}

	const PhysicsWorld3D::Simulation::BodyOwner* PhysicsWorld3D::Simulation::FindBodyOwner(JPH::BodyID id) const {
		if (id.IsInvalid() || id.GetIndex() >= Owners.size()) return nullptr;
		const BodyOwner& owner = Owners[id.GetIndex()];
		return owner.Body == id.GetIndexAndSequenceNumber() ? &owner : nullptr;
	}

	void PhysicsWorld3D::Simulation::SetBodyOwner(JPH::BodyID id, Impl& world, EntityHandle entity, BodyOwner::Motion motion) {
		if (id.GetIndex() >= Owners.size()) Owners.resize(std::max<size_t>(id.GetIndex() + 1, Owners.size() * 2));
		Owners[id.GetIndex()] = { &world, entity, id.GetIndexAndSequenceNumber(), motion };
	}

	void PhysicsWorld3D::Simulation::ForgetBodyOwner(JPH::BodyID id) {
		if (FindBodyOwner(id)) Owners[id.GetIndex()] = {};
	}

	bool PhysicsWorld3D::Simulation::IsMoving(JPH::BodyID id) const {
		const BodyOwner* owner = FindBodyOwner(id);
		if (owner && owner->BodyMotion != BodyOwner::Motion::Unknown) return owner->BodyMotion == BodyOwner::Motion::Moving;
		const Impl::BodyRecord* record = owner ? owner->World->FindRecord(owner->Entity) : nullptr;
		return record && record->Motion != JPH::EMotionType::Static;
	}

	Vec3 PhysicsWorld3D::Simulation::GetCharacterVelocity(JPH::BodyID id) const {
		const BodyOwner* owner = FindBodyOwner(id);
		if (!owner) return Vec3(0.0f);
		const auto record = owner->World->Characters.find(owner->Entity);
		if (record == owner->World->Characters.end() || !record->second.Character || record->second.Character->GetInnerBodyID() != id) return Vec3(0.0f);
		return FromJolt(record->second.Character->GetLinearVelocity());
	}

	bool PhysicsWorld3D::Simulation::IsAsleep(JPH::BodyID id) const {
		return IsMoving(id) && !System.GetBodyInterface().IsActive(id);
	}

	void PhysicsWorld3D::Simulation::RefilterAll() {
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		for (const Impl* world : Worlds) {
			for (const Impl::BodyRecord& record : world->Bodies | std::views::values) {
				bodies.InvalidateContactCache(record.Id);
				if (record.Motion != JPH::EMotionType::Static) bodies.ActivateBody(record.Id);
				if (record.Sensor.IsInvalid()) continue;
				bodies.InvalidateContactCache(record.Sensor);
				if (record.Motion != JPH::EMotionType::Static) bodies.ActivateBody(record.Sensor);
			}
			for (const Impl::CharacterRecord& record : world->Characters | std::views::values)
				if (record.HasBody) bodies.InvalidateContactCache(record.Character->GetInnerBodyID());
		}
	}

	// Main thread, after a step: fold sub-shape contacts into per-body-pair enter/stay/exit events.
	void PhysicsWorld3D::Simulation::ResolveContacts() {
		std::lock_guard lock(ContactMutex);
		for (ContactShard& shard : ContactShards) {
			std::lock_guard shardLock(shard.Mutex);
			RawContacts.insert(RawContacts.end(), shard.Contacts.begin(), shard.Contacts.end());
			shard.Contacts.clear();
		}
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
					pair.RelativeVelocity = contact.RelativeVelocity + GetCharacterVelocity(contact.B) - GetCharacterVelocity(contact.A);
					PendingEvents.push_back({ contact.A, contact.B, CollisionPhase3D::Enter, pair.IsTrigger, pair.Point, pair.Normal, pair.RelativeVelocity });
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
				PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Exit, pair.IsTrigger, pair.Point, pair.Normal, pair.RelativeVelocity });
				ActivePairs.erase(it);
			}
		}
		RawContacts.clear();
		for (auto it = ActivePairs.begin(); it != ActivePairs.end();) {
			const ActivePair& pair = it->second;
			if (pair.Sleeping && !IsAsleep(pair.A) && !IsAsleep(pair.B)) {
				// Woke up without the contact coming back, e.g. teleported away.
				PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Exit, pair.IsTrigger, pair.Point, pair.Normal, pair.RelativeVelocity });
				it = ActivePairs.erase(it);
				continue;
			}
			if (!pair.Entered && !pair.Sleeping) {
				PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Stay, pair.IsTrigger, pair.Point, pair.Normal, pair.RelativeVelocity });
			}
			++it;
		}
	}

	// ── Bodies ──────────────────────────────────────────────────

	// notifyExit: the other side of each touching pair gets an Exit and wakes up (the body is gone for good,
	// not just rebuilt with a new shape).
	template <typename TPredicate>
	void PhysicsWorld3D::Simulation::ForgetContacts(bool notifyExit, TPredicate&& leaving) {
		std::vector<JPH::BodyID> left;
		{
			std::lock_guard lock(ContactMutex);
			std::erase_if(PendingEvents, [&](const PendingEvent& e) { return leaving(e.A) || leaving(e.B); });
			for (auto it = ActivePairs.begin(); it != ActivePairs.end();) {
				const ActivePair& pair = it->second;
				const bool leavingA = leaving(pair.A), leavingB = leaving(pair.B);
				if (!leavingA && !leavingB) {
					++it;
					continue;
				}
				if (notifyExit && !(leavingA && leavingB)) {
					PendingEvents.push_back({ pair.A, pair.B, CollisionPhase3D::Exit, pair.IsTrigger, pair.Point, pair.Normal, pair.RelativeVelocity });
					if (!pair.IsTrigger) left.push_back(leavingA ? pair.B : pair.A);
				}
				it = ActivePairs.erase(it);
			}
		}
		// Jolt leaves a sleeping body hanging in the air where its support was removed.
		for (JPH::BodyID id : left) {
			if (IsAsleep(id)) System.GetBodyInterface().ActivateBody(id);
		}
	}

	void PhysicsWorld3D::Simulation::ForgetBodyContacts(JPH::BodyID id, bool notifyExit) {
		ForgetContacts(notifyExit, [id](JPH::BodyID other) { return other == id; });
	}

	void PhysicsWorld3D::Simulation::ForgetWorldContacts(const Impl& world) {
		ForgetContacts(true, [&](JPH::BodyID id) {
			const BodyOwner* owner = FindBodyOwner(id);
			return owner && owner->World == &world;
		});
	}

	void PhysicsWorld3D::Impl::DestroyBody(BodyRecord& record, bool notifyExit) {
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		// Jolt constraints hold raw body pointers; SyncJoints rebuilds them on the new body.
		for (JointRecord& joint : Joints | std::views::values) {
			if (joint.Constraint && (joint.BodyA == record.Id || joint.BodyB == record.Id)) ReleaseJoint(joint);
		}
		Shared->ForgetBodyOwner(record.Id);
		Shared->ForgetBodyContacts(record.Id, notifyExit);
		bodies.RemoveBody(record.Id);
		bodies.DestroyBody(record.Id);
		if (!record.Sensor.IsInvalid()) {
			Shared->ForgetBodyOwner(record.Sensor);
			Shared->OwnPairs.erase(SortedPairKey(record.Id, record.Sensor));
			Shared->ForgetBodyContacts(record.Sensor, notifyExit);
			bodies.RemoveBody(record.Sensor);
			bodies.DestroyBody(record.Sensor);
			record.Sensor = JPH::BodyID();
		}
		record.Id = JPH::BodyID();
	}

	PhysicsWorld3D::PhysicsWorld3D(PhysicsSimulation3D simulation) : m_Impl(std::make_unique<Impl>(simulation)) {}
	PhysicsWorld3D::~PhysicsWorld3D() = default;

	void PhysicsWorld3D::Simulate(Scene& scene, float dt) {
		const std::pair<PhysicsWorld3D*, Scene*> world{ this, &scene };
		SimulateTogether({ &world, 1 }, dt);
	}

	void PhysicsWorld3D::SimulateTogether(std::span<const std::pair<PhysicsWorld3D*, Scene*>> worlds, float dt) {
		if (worlds.empty()) return;
		for (const auto& [world, scene] : worlds) world->SyncFromScene(*scene, dt);
		for (const auto& [world, scene] : worlds) world->UpdateCharacters(*scene, dt);
		worlds.front().first->Step(dt);
		for (const auto& [world, scene] : worlds) world->WriteBackToScene(*scene);
	}

	void PhysicsWorld3D::ShiftOrigin(std::span<const std::pair<PhysicsWorld3D*, Scene*>> worlds, const glm::dvec3& delta) {
		for (const auto& [world, scene] : worlds) world->m_Impl->ShiftBodies(scene->GetRegistry(), delta);
		std::vector<const Simulation*> optimized;
		for (const auto& [world, scene] : worlds) {
			const Simulation* simulation = world->m_Impl->Shared.get();
			if (std::ranges::find(optimized, simulation) != optimized.end()) continue;
			optimized.push_back(simulation);
			// Bodies moved one by one leave the tree with boxes spanning both places.
			world->m_Impl->System.OptimizeBroadPhase();
		}
		for (const auto& [world, scene] : worlds) world->m_Impl->ShiftCharacters(scene->GetRegistry(), delta);
	}

	void PhysicsWorld3D::SyncFromScene(Scene& scene, float dt) {
		m_Impl->Sync(scene, dt);
	}

	PhysicsSyncStats3D PhysicsWorld3D::GetLastSyncStats() const {
		return m_Impl->SyncStats;
	}

	void PhysicsWorld3D::Step(float dt) { m_Impl->Shared->Step(dt); }

	void PhysicsWorld3D::Simulation::Step(float dt) {
		if (dt <= 0.0f) return;
		constexpr float k_MaxCollisionStep = 1.0f / 60.0f;
		const int collisionSteps = std::max(1, static_cast<int>(std::ceil(dt / k_MaxCollisionStep - 1e-4f)));
		LastSubStepDt = dt / static_cast<float>(collisionSteps);
		const JPH::EPhysicsUpdateError error = System.Update(dt, collisionSteps,
			Runtime.TempAllocator.get(), Runtime.JobSystem.get());
		if (error != JPH::EPhysicsUpdateError::None) {
			FNK_CORE_WARN_TAG("Physics3D", "Step overflowed Jolt's limits (error flags {}); raise the body pair or contact limits",
				static_cast<uint32_t>(error));
		}
		ResolveContacts();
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
		Simulation& simulation = *m_Impl->Shared;
		std::vector<Simulation::PendingEvent> events;
		{
			std::lock_guard lock(simulation.ContactMutex);
			events.swap(simulation.PendingEvents);
		}
		// Resolved up front: a callback may destroy this world (scene unload), so the loop below
		// must not touch m_Impl.
		std::vector<std::pair<Collision3D, CollisionPhase3D>> resolved;
		resolved.reserve(events.size());
		for (const Simulation::PendingEvent& e : events) {
			const Simulation::BodyOwner* a = simulation.FindBodyOwner(e.A);
			const Simulation::BodyOwner* b = simulation.FindBodyOwner(e.B);
			if (!a && !b) continue;
			Collision3D collision;
			if (a) {
				collision.SceneA = a->World->OwningScene;
				collision.EntityA = a->Entity;
			}
			if (b) {
				collision.SceneB = b->World->OwningScene;
				collision.EntityB = b->Entity;
			}
			collision.ContactPoint = e.Point;
			collision.Normal = e.Normal;
			collision.RelativeVelocity = e.RelativeVelocity;
			collision.IsTrigger = e.IsTrigger;
			resolved.emplace_back(collision, e.Phase);
		}
		for (const auto& [collision, phase] : resolved) {
			callback(collision, phase);
		}
	}

	void PhysicsWorld3D::ForEachActiveContact(const std::function<void(const Vec3&, const Vec3&, bool)>& callback) const {
		Simulation& simulation = *m_Impl->Shared;
		std::vector<Simulation::ActivePair> pairs;
		{
			std::lock_guard lock(simulation.ContactMutex);
			pairs.reserve(simulation.ActivePairs.size());
			for (const Simulation::ActivePair& pair : simulation.ActivePairs | std::views::values) {
				const Simulation::BodyOwner* owner = simulation.FindBodyOwner(pair.A);
				if (pair.Count > 0 && owner && owner->World == m_Impl.get()) pairs.push_back(pair);
			}
		}
		for (const Simulation::ActivePair& pair : pairs) {
			callback(pair.Point, pair.Normal, pair.IsTrigger);
		}
	}

	Vec3 PhysicsWorld3D::GetGravity() const { return FromJolt(m_Impl->System.GetGravity()); }
	void PhysicsWorld3D::SetGravity(const Vec3& gravity) {
		if (!std::isfinite(gravity.x) || !std::isfinite(gravity.y) || !std::isfinite(gravity.z)) return;
		m_Impl->System.SetGravity(ToJolt(gravity));
		for (const Impl* world : m_Impl->Shared->Worlds)
			for (const auto& [owner, record] : world->Bodies)
				if (record.Motion != JPH::EMotionType::Static) m_Impl->System.GetBodyInterface().ActivateBody(record.Id);
	}

	size_t PhysicsWorld3D::GetBodyCount() const { return m_Impl->Bodies.size(); }

	EntityHandle PhysicsWorld3D::FindBodyOwner(Scene& scene, EntityHandle entity) const {
		const entt::registry& registry = scene.GetRegistry();
		return registry.valid(entity) ? m_Impl->FindOwner(registry, entity) : entt::null;
	}

	bool PhysicsWorld3D::EnsureBody(Scene& scene, EntityHandle owner) {
		const auto& registry = scene.GetRegistry();
		// The hierarchy cascade sets DisabledTag on children too. A body can still
		// have a record between disabling its entity and the next physics step.
		if (registry.all_of<DisabledTag>(owner)) return false;
		if (m_Impl->Bodies.contains(owner)) return true;
		if (registry.all_of<InheritedDisabledTag>(owner)) return false;
		if (!registry.all_of<Transform3DComponent>(owner)) return false;
		if (!registry.all_of<Rigidbody3DComponent>(owner)
			&& (!registry.any_of<BoxCollider3DComponent, SphereCollider3DComponent, CapsuleCollider3DComponent, MeshCollider3DComponent>(owner)
				|| m_Impl->FindOwner(registry, owner) != owner)) return false;
		// Creation already failed (e.g. Jolt's body limit). The next normal sync retries it.
		if (m_Impl->OwningScene == &scene && m_Impl->Desired.contains(owner)) return false;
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
} // namespace Funke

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

	PhysicsWorld3D::Impl::Impl() : Runtime(AcquireRuntime()) {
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

	PhysicsWorld3D::Impl::~Impl() {
		Characters.clear();
		System.SetContactListener(nullptr);
		System.SetBodyActivationListener(nullptr);
		// Constraints point at their bodies and must leave the system first.
		for (JointRecord& joint : Joints | std::views::values) ReleaseJoint(joint);
		Joints.clear();
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		for (auto& [entity, record] : Bodies) {
			bodies.RemoveBody(record.Id);
			bodies.DestroyBody(record.Id);
		}
		Bodies.clear();
		ReleaseRuntime();
	}

	void PhysicsWorld3D::Impl::OnBodyActivated(const JPH::BodyID& bodyId, JPH::uint64) {
		ActivatedSinceWriteBack[bodyId.GetIndex()].store(true, std::memory_order_release);
	}

	void PhysicsWorld3D::Impl::OnBodyDeactivated(const JPH::BodyID&, JPH::uint64) {}

	JPH::ValidateResult PhysicsWorld3D::Impl::OnContactValidate(const JPH::Body& a, const JPH::Body& b,
		JPH::RVec3Arg, const JPH::CollideShapeResult&) {
		if (!NoCollidePairs.empty() && NoCollidePairs.contains(SortedPairKey(a.GetID(), b.GetID()))) {
			return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
		}
		return (LayerSettings.GetCollisionMask(BodyLayers[a.GetID().GetIndex()]) & BodyLayers[b.GetID().GetIndex()]) != 0
			? JPH::ValidateResult::AcceptAllContactsForThisBodyPair
			: JPH::ValidateResult::RejectAllContactsForThisBodyPair;
	}

	void PhysicsWorld3D::Impl::OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) {
		RecordContact(body1, body2, manifold);
	}

	void PhysicsWorld3D::Impl::OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings&) {
		// Persisted contacts only refresh the reported point; pairing is driven by add/remove.
		RawContact contact = MakeContact(body1, body2, manifold);
		std::lock_guard lock(ContactMutex);
		if (auto it = ActivePairs.find(PairKey(contact.A, contact.B)); it != ActivePairs.end()) {
			it->second.Point = contact.Point;
			it->second.Normal = contact.Normal;
		}
	}

	void PhysicsWorld3D::Impl::OnContactRemoved(const JPH::SubShapeIDPair& pair) {
		RawContact contact;
		contact.A = pair.GetBody1ID();
		contact.B = pair.GetBody2ID();
		if (contact.B < contact.A) std::swap(contact.A, contact.B);
		std::lock_guard lock(ContactMutex);
		RawContacts.push_back(contact);
	}

	PhysicsWorld3D::Impl::RawContact PhysicsWorld3D::Impl::MakeContact(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold) {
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

	void PhysicsWorld3D::Impl::RecordContact(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold) {
		RawContact contact = MakeContact(body1, body2, manifold);
		std::lock_guard lock(ContactMutex);
		RawContacts.push_back(contact);
	}

	bool PhysicsWorld3D::Impl::IsAsleep(JPH::BodyID id) const {
		const auto owner = Owners.find(id.GetIndexAndSequenceNumber());
		if (owner == Owners.end()) return false;
		const auto record = Bodies.find(owner->second);
		return record != Bodies.end() && record->second.Motion != JPH::EMotionType::Static
			&& !System.GetBodyInterface().IsActive(id);
	}

	bool PhysicsWorld3D::Impl::Exists(JPH::BodyID id) const { return Owners.contains(id.GetIndexAndSequenceNumber()); }

	// Main thread, after a step: fold sub-shape contacts into per-body-pair enter/stay/exit events.
	void PhysicsWorld3D::Impl::ResolveContacts() {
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
	void PhysicsWorld3D::Impl::ForgetBodyContacts(JPH::BodyID id, bool notifyExit) {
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

	void PhysicsWorld3D::Impl::DestroyBody(BodyRecord& record, bool notifyExit) {
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		// Jolt constraints hold raw body pointers; SyncJoints rebuilds them on the new body.
		for (JointRecord& joint : Joints | std::views::values) {
			if (joint.Constraint && (joint.BodyA == record.Id || joint.BodyB == record.Id)) ReleaseJoint(joint);
		}
		Owners.erase(record.Id.GetIndexAndSequenceNumber());
		ForgetBodyContacts(record.Id, notifyExit);
		bodies.RemoveBody(record.Id);
		bodies.DestroyBody(record.Id);
		record.Id = JPH::BodyID();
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
		m_Impl->LastSubStepDt = dt / static_cast<float>(collisionSteps);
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
} // namespace Funke

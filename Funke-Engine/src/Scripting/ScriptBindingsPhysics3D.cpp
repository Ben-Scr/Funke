#include "pch.hpp"
#include "Scripting/ScriptBindingModuleSlots.hpp"
#include "Scripting/ScriptBindingGuard.hpp"
#include "Scripting/ScriptGlue.hpp"

#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Physics3D/PhysicsSystem3D.hpp"
#include "Scene/Scene.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <unordered_map>
#include <vector>

// C# bindings for Jolt 3D physics. Packed layouts:
//   Rigidbody3D_Get/Set:  [type, mass, linearDrag, angularDrag, gravityScale, continuous, freezeMask]
//                         freezeMask bits: 0..2 = position XYZ, 3..5 = rotation XYZ
//   Collider3D_Get/Set:   kind 0 = Box, 1 = Sphere, 2 = Capsule, 3 = Mesh
//                         [centerX, centerY, centerZ, isTrigger, friction, bounciness, p0, p1, p2]
//                         Box p = size XYZ; Sphere p0 = radius; Capsule p = radius, height, direction;
//                         Mesh p = useMeshRenderer, mesh, convex
//   Rigidbody3D_AddForce: kind 0 = force, 1 = force at position (px,py,pz), 2 = torque; mode = ForceMode3D
//   Physics3D_Raycast:    hitValues = [pointX, pointY, pointZ, normalX, normalY, normalZ, distance]
//   Physics3D_Cast/Overlap: shape floats per kind at DecodeQueryShape; casts write PackedHit3D records
//   CharacterController3D_Get/Set: [radius, height, centerX, centerY, centerZ, maxSlope, stepHeight, skinWidth, gravityScale, interpolate, hasBody, pushStrength]
//   CharacterController3D_GetState: returns bit 0 grounded, bit 1 steep ground;
//                         values = [velocityXYZ, groundNormalXYZ, moveVelocityXYZ]
//   Rigidbody3D_ReadBatch/WriteBatch: arrays hold XYZ per id. Read fills every non-null output (position, linear,
//                         angular velocity) in one pass; ids without a body read zero. Write op 0 = set linear,
//                         1 = set angular velocity, 2 = AddForce with mode. Both return how many ids had a body.
//   Joint3D_Get/Set:      kind = JointKind3D (0 Fixed, 1 Hinge, 2 Distance)
//                         [anchor xyz, connectedAnchor xyz, autoConnectedAnchor, collideConnected, own...]
//                         Hinge own = axis xyz, enableLimit, lowerAngle, upperAngle, enableMotor, motorSpeed, maxMotorTorque
//                         Distance own = autoDistance, minDistance, maxDistance, springFrequency, springDamping
//   Joint3D_GetState:     see Funke_Joint3D_GetState
namespace Funke {
	bool ResolveEntityReference(uint64_t entityID, Scene*& outScene, EntityHandle& outHandle);
	uint64_t GetEntityScriptId(const Scene& scene, EntityHandle handle);
	Scene* GetScene();

	namespace {
		constexpr int k_RigidbodyValueCount = 7;
		constexpr int k_ColliderValueCount = 9;
		constexpr int k_RaycastValueCount = 7;

		template <typename TComponent>
		TComponent* Resolve(uint64_t entityID, Scene** outScene = nullptr, EntityHandle* outHandle = nullptr) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(entityID, scene, handle) || !scene->IsValid(handle) || !scene->HasComponent<TComponent>(handle)) {
				return nullptr;
			}
			if (outScene) *outScene = scene;
			if (outHandle) *outHandle = handle;
			return &scene->GetComponent<TComponent>(handle);
		}

		PhysicsWorld3D* LiveBody(PhysicsWorld3D* world, Scene& scene, EntityHandle owner, uint64_t id, bool writing) {
			if (!world) return nullptr;
			if (world->EnsureBody(scene, owner)) return world;
#ifndef FNK_DIST
			auto& registry = scene.GetRegistry();
			if (writing && registry.any_of<DisabledTag, InheritedDisabledTag>(owner)) {
				// One warning per entity lifetime, bounded by the scene's entity slots.
				struct DisabledWrites { std::unordered_map<size_t, EntityHandle> Warned; };
				auto* state = registry.ctx().find<DisabledWrites>();
				if (!state) state = &registry.ctx().emplace<DisabledWrites>();
				auto [it, added] = state->Warned.try_emplace(entt::to_entity(owner), owner);
				if (added || it->second != owner) {
					it->second = owner;
					FNK_CORE_WARN_TAG("Physics3D", "Ignoring a runtime write to disabled Rigidbody3D on entity {}. Enable it before applying velocities or forces.", id);
				}
			}
#else
			(void)id;
			(void)writing;
#endif
			return nullptr;
		}

		// The live body behind a Rigidbody3D; null outside play mode.
		PhysicsWorld3D* ResolveBody(uint64_t entityID, EntityHandle& outOwner, bool writing = false) {
			Scene* scene = nullptr;
			if (!Resolve<Rigidbody3DComponent>(entityID, &scene, &outOwner)) return nullptr;
			return LiveBody(PhysicsSystem3D::FindWorld(*scene), *scene, outOwner, entityID, writing);
		}

		void Funke_Rigidbody3D_Get(uint64_t id, float* values, int count) {
			const Rigidbody3DComponent c = [&] {
				const auto* rb = Resolve<Rigidbody3DComponent>(id);
				return rb ? *rb : Rigidbody3DComponent{};
			}();
			const int freezeMask = (c.FreezePositionX ? 1 : 0) | (c.FreezePositionY ? 2 : 0) | (c.FreezePositionZ ? 4 : 0)
				| (c.FreezeRotationX ? 8 : 0) | (c.FreezeRotationY ? 16 : 0) | (c.FreezeRotationZ ? 32 : 0);
			const float packed[k_RigidbodyValueCount] = {
				static_cast<float>(c.Type), c.Mass, c.LinearDrag, c.AngularDrag, c.GravityScale,
				c.ContinuousCollision ? 1.0f : 0.0f, static_cast<float>(freezeMask) };
			std::copy_n(packed, std::clamp(count, 0, k_RigidbodyValueCount), values);
		}

		void Funke_Rigidbody3D_Set(uint64_t id, const float* values, int count) {
			auto* c = Resolve<Rigidbody3DComponent>(id);
			if (!c || count < k_RigidbodyValueCount) return;
			const int type = static_cast<int>(values[0]);
			if (type >= static_cast<int>(BodyType::Static) && type <= static_cast<int>(BodyType::Dynamic)) {
				c->Type = static_cast<BodyType>(type);
			}
			c->Mass = std::max(values[1], 0.0001f);
			c->LinearDrag = std::max(values[2], 0.0f);
			c->AngularDrag = std::max(values[3], 0.0f);
			c->GravityScale = values[4];
			c->ContinuousCollision = values[5] != 0.0f;
			const int freezeMask = static_cast<int>(values[6]);
			c->FreezePositionX = (freezeMask & 1) != 0;
			c->FreezePositionY = (freezeMask & 2) != 0;
			c->FreezePositionZ = (freezeMask & 4) != 0;
			c->FreezeRotationX = (freezeMask & 8) != 0;
			c->FreezeRotationY = (freezeMask & 16) != 0;
			c->FreezeRotationZ = (freezeMask & 32) != 0;
		}

		void Funke_Rigidbody3D_GetVelocity(uint64_t id, int angular, float* x, float* y, float* z) {
			EntityHandle owner = entt::null;
			Vec3 velocity(0.0f);
			if (PhysicsWorld3D* world = ResolveBody(id, owner)) {
				velocity = angular ? world->GetAngularVelocity(owner) : world->GetLinearVelocity(owner);
			}
			*x = velocity.x; *y = velocity.y; *z = velocity.z;
		}

		void Funke_Rigidbody3D_SetVelocity(uint64_t id, int angular, float x, float y, float z) {
			EntityHandle owner = entt::null;
			PhysicsWorld3D* world = ResolveBody(id, owner, true);
			if (!world) return;
			if (angular) world->SetAngularVelocity(owner, { x, y, z });
			else world->SetLinearVelocity(owner, { x, y, z });
		}

		void Funke_Rigidbody3D_AddForce(uint64_t id, int kind, int mode, float x, float y, float z, float px, float py, float pz) {
			if (mode < 0 || mode > static_cast<int>(ForceMode3D::VelocityChange)) return;
			EntityHandle owner = entt::null;
			PhysicsWorld3D* world = ResolveBody(id, owner, true);
			if (!world) return;
			const ForceMode3D forceMode = static_cast<ForceMode3D>(mode);
			switch (kind) {
			case 0: world->AddForce(owner, { x, y, z }, forceMode); break;
			case 1: world->AddForceAtPosition(owner, { x, y, z }, { px, py, pz }, forceMode); break;
			case 2: world->AddTorque(owner, { x, y, z }, forceMode); break;
			default: break;
			}
		}

		int Funke_Rigidbody3D_IsSleeping(uint64_t id) {
			EntityHandle owner = entt::null;
			PhysicsWorld3D* world = ResolveBody(id, owner);
			return world && world->IsSleeping(owner) ? 1 : 0;
		}

		void Funke_Rigidbody3D_SetSleeping(uint64_t id, int sleeping) {
			EntityHandle owner = entt::null;
			PhysicsWorld3D* world = ResolveBody(id, owner, true);
			if (!world) return;
			if (sleeping) world->Sleep(owner);
			else world->WakeUp(owner);
		}

		Collider3DBase* ResolveCollider(uint64_t id, int kind) {
			switch (kind) {
			case 0: return Resolve<BoxCollider3DComponent>(id);
			case 1: return Resolve<SphereCollider3DComponent>(id);
			case 2: return Resolve<CapsuleCollider3DComponent>(id);
			case 3: return Resolve<MeshCollider3DComponent>(id);
			default: return nullptr;
			}
		}

		void Funke_Collider3D_Get(uint64_t id, int kind, float* values, int count) {
			float packed[k_ColliderValueCount] = {};
			if (const Collider3DBase* c = ResolveCollider(id, kind)) {
				packed[0] = c->Center.x; packed[1] = c->Center.y; packed[2] = c->Center.z;
				packed[3] = c->IsTrigger ? 1.0f : 0.0f;
				packed[4] = c->Friction;
				packed[5] = c->Bounciness;
				switch (kind) {
				case 0: {
					const auto* box = static_cast<const BoxCollider3DComponent*>(c);
					packed[6] = box->Size.x; packed[7] = box->Size.y; packed[8] = box->Size.z;
					break;
				}
				case 1: packed[6] = static_cast<const SphereCollider3DComponent*>(c)->Radius; break;
				case 2: {
					const auto* capsule = static_cast<const CapsuleCollider3DComponent*>(c);
					packed[6] = capsule->Radius; packed[7] = capsule->Height; packed[8] = static_cast<float>(capsule->Direction);
					break;
				}
				case 3: {
					const auto* mesh = static_cast<const MeshCollider3DComponent*>(c);
					packed[6] = mesh->UseMeshRenderer ? 1.0f : 0.0f; packed[7] = static_cast<float>(mesh->Mesh); packed[8] = mesh->Convex ? 1.0f : 0.0f;
					break;
				}
				default: break;
				}
			}
			std::copy_n(packed, std::clamp(count, 0, k_ColliderValueCount), values);
		}

		void Funke_Collider3D_Set(uint64_t id, int kind, const float* values, int count) {
			Collider3DBase* c = ResolveCollider(id, kind);
			if (!c || count < k_ColliderValueCount) return;
			c->Center = { values[0], values[1], values[2] };
			c->IsTrigger = values[3] != 0.0f;
			c->Friction = std::max(values[4], 0.0f);
			c->Bounciness = std::clamp(values[5], 0.0f, 1.0f);
			switch (kind) {
			case 0: static_cast<BoxCollider3DComponent*>(c)->Size = { values[6], values[7], values[8] }; break;
			case 1: static_cast<SphereCollider3DComponent*>(c)->Radius = std::max(values[6], 0.0f); break;
			case 2: {
				auto* capsule = static_cast<CapsuleCollider3DComponent*>(c);
				capsule->Radius = std::max(values[6], 0.0f);
				capsule->Height = std::max(values[7], 0.0f);
				const int direction = static_cast<int>(values[8]);
				if (direction >= 0 && direction <= static_cast<int>(CapsuleAxis::Z)) capsule->Direction = static_cast<CapsuleAxis>(direction);
				break;
			}
			case 3: {
				auto* mesh = static_cast<MeshCollider3DComponent*>(c);
				mesh->UseMeshRenderer = values[6] != 0.0f;
				const int type = static_cast<int>(values[7]);
				if (type >= 0 && type < static_cast<int>(k_PrimitiveMeshTypeCount)) mesh->Mesh = static_cast<PrimitiveMeshType>(type);
				mesh->Convex = values[8] != 0.0f;
				break;
			}
			default: break;
			}
		}

		PhysicsWorld3D* FindActiveQueryWorld() {
			Scene* scene = GetScene();
			return scene ? PhysicsSystem3D::FindQueryWorld(*scene) : nullptr;
		}

		uint64_t HitEntityId(Scene* scene, EntityHandle entity) {
			return scene && scene->IsValid(entity) ? GetEntityScriptId(*scene, entity) : 0;
		}

		int Funke_Physics3D_Raycast(float ox, float oy, float oz, float dx, float dy, float dz, float maxDistance,
			uint64_t* hitEntityID, float* hitValues, int count)
		{
			*hitEntityID = 0;
			PhysicsWorld3D* world = FindActiveQueryWorld();
			RaycastHit3D hit;
			if (!world || !world->Raycast({ ox, oy, oz }, { dx, dy, dz }, maxDistance, hit)) return 0;
			*hitEntityID = HitEntityId(hit.OwningScene, hit.Entity);
			const float packed[k_RaycastValueCount] = {
				hit.Point.x, hit.Point.y, hit.Point.z, hit.Normal.x, hit.Normal.y, hit.Normal.z, hit.Distance };
			std::copy_n(packed, std::clamp(count, 0, k_RaycastValueCount), hitValues);
			return 1;
		}

		int Funke_Physics3D_RaycastMasked(float ox, float oy, float oz, float dx, float dy, float dz, float distance,
			uint64_t mask, int includeTriggers, uint64_t* id, float* values, int count) {
			if (!id || !values || count < k_RaycastValueCount) return 0;
			*id = 0;
			PhysicsWorld3D* world = FindActiveQueryWorld();
			RaycastHit3D hit;
			if (!world || !world->Raycast({ox, oy, oz}, {dx, dy, dz}, distance, hit, mask, includeTriggers != 0)) return 0;
			*id = HitEntityId(hit.OwningScene, hit.Entity);
			const float packed[] = {hit.Point.x, hit.Point.y, hit.Point.z, hit.Normal.x, hit.Normal.y, hit.Normal.z, hit.Distance};
			std::copy_n(packed, k_RaycastValueCount, values);
			return 1;
		}

		int Funke_Physics3D_CheckSphere(float x, float y, float z, float radius, uint64_t mask, int includeTriggers) {
			PhysicsWorld3D* world = FindActiveQueryWorld();
			return world && world->CheckSphere({x, y, z}, radius, mask, includeTriggers != 0) ? 1 : 0;
		}

		void Funke_Physics3D_GetGravity(float* x, float* y, float* z) {
			PhysicsWorld3D* world = FindActiveQueryWorld();
			const Vec3 gravity = world ? world->GetGravity() : Vec3(0.0f, -9.81f, 0.0f);
			*x = gravity.x; *y = gravity.y; *z = gravity.z;
		}

		uint64_t Funke_MeshCollider3D_GetCustomMesh(uint64_t id) {
			const auto* c = Resolve<MeshCollider3DComponent>(id);
			return c ? c->CustomMesh : 0;
		}
		void Funke_MeshCollider3D_SetCustomMesh(uint64_t id, uint64_t meshGuid) {
			if (auto* c = Resolve<MeshCollider3DComponent>(id)) c->CustomMesh = meshGuid;
		}

		void Funke_Physics3D_SetGravity(float x, float y, float z) {
			if (PhysicsWorld3D* world = FindActiveQueryWorld()) {
				world->SetGravity({ x, y, z });
			}
		}

		// Mirrors C# RaycastHit3D (sequential: ulong, Vector3, Vector3, float), written in place into the caller's span.
		struct PackedHit3D {
			uint64_t Entity;
			float Point[3];
			float Normal[3];
			float Distance;
		};
		static_assert(sizeof(PackedHit3D) == 40 && offsetof(PackedHit3D, Point) == 8 && offsetof(PackedHit3D, Normal) == 20
			&& offsetof(PackedHit3D, Distance) == 32, "PackedHit3D must match C# RaycastHit3D");

		constexpr int k_QueryRay = 0;

		// kind 1 sphere [cx, cy, cz, radius]; 2 capsule [p1xyz, p2xyz, radius]; 3 box [cx, cy, cz, hx, hy, hz, qx, qy, qz, qw].
		bool DecodeQueryShape(int kind, const float* s, QueryShape3D& out) {
			switch (kind) {
			case 1: out = QueryShape3D::Sphere({ s[0], s[1], s[2] }, s[3]); return true;
			case 2: out = QueryShape3D::Capsule({ s[0], s[1], s[2] }, { s[3], s[4], s[5] }, s[6]); return true;
			case 3: out = QueryShape3D::Box({ s[0], s[1], s[2] }, { s[3], s[4], s[5] }, glm::quat(s[9], s[6], s[7], s[8])); return true;
			default: return false;
			}
		}

		PhysicsWorld3D* ResolveQuery(uint64_t mask, int flags, uint64_t ignoreEntity, PhysicsQueryFilter3D& filter) {
			PhysicsWorld3D* world = FindActiveQueryWorld();
			if (!world) return nullptr;
			filter.LayerMask = mask;
			filter.IncludeTriggers = (flags & 1) != 0;
			Scene* ignoreScene = nullptr;
			EntityHandle ignore = entt::null;
			if (ignoreEntity != 0 && ResolveEntityReference(ignoreEntity, ignoreScene, ignore)) {
				filter.IgnoreEntity = ignore;
				filter.IgnoreScene = ignoreScene;
			}
			return world;
		}

		int Funke_Physics3D_Cast(int kind, const float* shape, float dx, float dy, float dz, float maxDistance,
			uint64_t mask, int flags, uint64_t ignoreEntity, void* hits, int capacity) {
			if (!shape || capacity < 0 || (capacity > 0 && !hits)) return 0;
			PhysicsQueryFilter3D filter;
			PhysicsWorld3D* world = ResolveQuery(mask, flags, ignoreEntity, filter);
			if (!world) return 0;
			const Vec3 direction(dx, dy, dz);
			thread_local std::vector<RaycastHit3D> results;
			size_t total = 0;
			if ((flags & 2) == 0) {
				results.resize(1);
				RaycastHit3D& hit = results.front();
				QueryShape3D query;
				const bool found = kind == k_QueryRay
					? world->Raycast({ shape[0], shape[1], shape[2] }, direction, maxDistance, hit, filter)
					: DecodeQueryShape(kind, shape, query) && world->ShapeCast(query, direction, maxDistance, hit, filter);
				total = found ? 1 : 0;
			}
			else {
				results.resize(static_cast<size_t>(capacity));
				QueryShape3D query;
				if (kind == k_QueryRay) total = world->RaycastAll({ shape[0], shape[1], shape[2] }, direction, maxDistance, results, filter);
				else if (DecodeQueryShape(kind, shape, query)) total = world->ShapeCastAll(query, direction, maxDistance, results, filter);
			}
			auto* out = static_cast<PackedHit3D*>(hits);
			const size_t written = std::min(total, static_cast<size_t>(capacity));
			for (size_t i = 0; i < written; ++i) {
				const RaycastHit3D& hit = results[i];
				out[i] = { HitEntityId(hit.OwningScene, hit.Entity),
					{ hit.Point.x, hit.Point.y, hit.Point.z }, { hit.Normal.x, hit.Normal.y, hit.Normal.z }, hit.Distance };
			}
			return static_cast<int>(std::min<size_t>(total, std::numeric_limits<int>::max()));
		}

		constexpr int k_CharacterValueCount = 12;
		constexpr int k_CharacterStateCount = 9;

		void Funke_CharacterController3D_Get(uint64_t id, float* values, int count) {
			if (!values || count <= 0) return;
			const CharacterController3DComponent c = [&] {
				const auto* found = Resolve<CharacterController3DComponent>(id);
				return found ? *found : CharacterController3DComponent{};
			}();
			const float packed[k_CharacterValueCount] = { c.Radius, c.Height, c.Center.x, c.Center.y, c.Center.z,
				c.MaxSlope, c.StepHeight, c.SkinWidth, c.GravityScale, c.Interpolate ? 1.0f : 0.0f, c.HasBody ? 1.0f : 0.0f, c.PushStrength };
			std::copy_n(packed, std::min(count, k_CharacterValueCount), values);
		}

		void Funke_CharacterController3D_Set(uint64_t id, const float* values, int count) {
			auto* c = Resolve<CharacterController3DComponent>(id);
			if (!c || !values || count < k_CharacterValueCount) return;
			c->Radius = std::max(values[0], 0.01f);
			c->Height = std::max(values[1], 0.02f);
			c->Center = { values[2], values[3], values[4] };
			c->MaxSlope = std::clamp(values[5], 0.0f, 89.0f);
			c->StepHeight = std::max(values[6], 0.0f);
			c->SkinWidth = std::clamp(values[7], 0.001f, 1.0f);
			c->GravityScale = values[8];
			c->Interpolate = values[9] != 0.0f;
			c->HasBody = values[10] != 0.0f;
			c->PushStrength = std::isfinite(values[11]) ? std::max(values[11], 0.0f) : 0.0f;
		}

		void Funke_CharacterController3D_Move(uint64_t id, float x, float y, float z) {
			if (auto* c = Resolve<CharacterController3DComponent>(id)) c->MoveVelocity = { x, y, z };
		}

		int Funke_CharacterController3D_Jump(uint64_t id, float speed) {
			auto* c = Resolve<CharacterController3DComponent>(id);
			if (!c || !c->IsGrounded || !(speed > 0.0f) || !std::isfinite(speed)) return 0;
			c->PendingJumpSpeed = speed;
			return 1;
		}

		int Funke_CharacterController3D_GetState(uint64_t id, float* values, int count) {
			const auto* c = Resolve<CharacterController3DComponent>(id);
			if (values && count > 0) std::fill_n(values, count, 0.0f);
			if (!c) return 0;
			const float packed[k_CharacterStateCount] = { c->Velocity.x, c->Velocity.y, c->Velocity.z,
				c->GroundNormal.x, c->GroundNormal.y, c->GroundNormal.z, c->MoveVelocity.x, c->MoveVelocity.y, c->MoveVelocity.z };
			if (values && count > 0) std::copy_n(packed, std::min(count, k_CharacterStateCount), values);
			return (c->IsGrounded ? 1 : 0) | (c->IsOnSteepGround ? 2 : 0);
		}

		// Cache the world, but use the same eligibility checks as scalar calls even before the next step.
		class BodyBatch3D {
		public:
			PhysicsWorld3D* Find(uint64_t id, EntityHandle& owner, bool writing = false) {
				Scene* scene = nullptr;
				if (!Resolve<Rigidbody3DComponent>(id, &scene, &owner)) return nullptr;
				if (scene != m_Scene) {
					m_Scene = scene;
					m_World = PhysicsSystem3D::FindWorld(*scene);
				}
				return LiveBody(m_World, *scene, owner, id, writing);
			}

		private:
			Scene* m_Scene = nullptr;
			PhysicsWorld3D* m_World = nullptr;
		};

		void StoreVec3(float* values, int index, const Vec3& value) {
			if (!values) return;
			values[3 * index] = value.x;
			values[3 * index + 1] = value.y;
			values[3 * index + 2] = value.z;
		}

		int Funke_Rigidbody3D_ReadBatch(const uint64_t* ids, int count, float* positions, float* linear, float* angular) {
			if (!ids || count <= 0 || (!positions && !linear && !angular)) return 0;
			BodyBatch3D batch;
			int found = 0;
			for (int i = 0; i < count; ++i) {
				EntityHandle owner = entt::null;
				Vec3 position(0.0f), linearVelocity(0.0f), angularVelocity(0.0f);
				if (const PhysicsWorld3D* world = batch.Find(ids[i], owner)) {
					if (positions) position = world->GetPosition(owner);
					if (linear) linearVelocity = world->GetLinearVelocity(owner);
					if (angular) angularVelocity = world->GetAngularVelocity(owner);
					++found;
				}
				StoreVec3(positions, i, position);
				StoreVec3(linear, i, linearVelocity);
				StoreVec3(angular, i, angularVelocity);
			}
			return found;
		}

		int Funke_Rigidbody3D_WriteBatch(const uint64_t* ids, int count, int op, int mode, const float* values) {
			if (!ids || !values || count <= 0 || op < 0 || op > 2) return 0;
			if (op == 2 && (mode < 0 || mode > static_cast<int>(ForceMode3D::VelocityChange))) return 0;
			BodyBatch3D batch;
			int written = 0;
			for (int i = 0; i < count; ++i) {
				EntityHandle owner = entt::null;
				PhysicsWorld3D* world = batch.Find(ids[i], owner, true);
				if (!world) continue;
				const Vec3 value(values[3 * i], values[3 * i + 1], values[3 * i + 2]);
				switch (op) {
				case 0: world->SetLinearVelocity(owner, value); break;
				case 1: world->SetAngularVelocity(owner, value); break;
				default: world->AddForce(owner, value, static_cast<ForceMode3D>(mode)); break;
				}
				++written;
			}
			return written;
		}

		int Funke_Physics3D_Overlap(int kind, const float* shape, uint64_t mask, int flags, uint64_t ignoreEntity,
			uint64_t* hitEntityIDs, int capacity) {
			if (!shape || capacity < 0 || (capacity > 0 && !hitEntityIDs)) return 0;
			PhysicsQueryFilter3D filter;
			PhysicsWorld3D* world = ResolveQuery(mask, flags, ignoreEntity, filter);
			QueryShape3D query;
			if (!world || !DecodeQueryShape(kind, shape, query)) return 0;
			thread_local std::vector<OverlapHit3D> colliders;
			colliders.resize(static_cast<size_t>(capacity));
			const size_t total = world->Overlap(query, std::span<OverlapHit3D>(colliders), filter);
			const size_t written = std::min(total, colliders.size());
			for (size_t i = 0; i < written; ++i) {
				hitEntityIDs[i] = HitEntityId(colliders[i].OwningScene, colliders[i].Entity);
			}
			return static_cast<int>(std::min<size_t>(total, std::numeric_limits<int>::max()));
		}

		// ── 3D joints ───────────────────────────────────────────────
		constexpr int k_JointSharedValues = 8;
		constexpr int k_JointMaxValues = 17;
		constexpr int k_JointStateValues = 11;

		Joint3DBase* FindJoint(uint64_t id, int kind, Scene*& scene, EntityHandle& handle) {
			if (!ResolveEntityReference(id, scene, handle) || !scene->IsValid(handle)) return nullptr;
			auto& registry = scene->GetRegistry();
			switch (static_cast<JointKind3D>(kind)) {
			case JointKind3D::Fixed: return registry.try_get<FixedJoint3DComponent>(handle);
			case JointKind3D::Hinge: return registry.try_get<HingeJoint3DComponent>(handle);
			case JointKind3D::Distance: return registry.try_get<DistanceJoint3DComponent>(handle);
			}
			return nullptr;
		}

		int PackJoint(const Joint3DBase& joint, int kind, float* v) {
			v[0] = joint.Anchor.x; v[1] = joint.Anchor.y; v[2] = joint.Anchor.z;
			v[3] = joint.ConnectedAnchor.x; v[4] = joint.ConnectedAnchor.y; v[5] = joint.ConnectedAnchor.z;
			v[6] = joint.AutoConfigureConnectedAnchor ? 1.0f : 0.0f;
			v[7] = joint.CollideConnected ? 1.0f : 0.0f;
			int n = k_JointSharedValues;
			if (kind == static_cast<int>(JointKind3D::Hinge)) {
				const auto& j = static_cast<const HingeJoint3DComponent&>(joint);
				v[n++] = j.Axis.x; v[n++] = j.Axis.y; v[n++] = j.Axis.z;
				v[n++] = j.EnableLimit ? 1.0f : 0.0f; v[n++] = j.LowerAngle; v[n++] = j.UpperAngle;
				v[n++] = j.EnableMotor ? 1.0f : 0.0f; v[n++] = j.MotorSpeed; v[n++] = j.MaxMotorTorque;
			}
			else if (kind == static_cast<int>(JointKind3D::Distance)) {
				const auto& j = static_cast<const DistanceJoint3DComponent&>(joint);
				v[n++] = j.AutoConfigureDistance ? 1.0f : 0.0f; v[n++] = j.MinDistance; v[n++] = j.MaxDistance;
				v[n++] = j.SpringFrequency; v[n++] = j.SpringDamping;
			}
			return n;
		}

		int Funke_Joint3D_Get(uint64_t id, int kind, float* values, int count) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			const Joint3DBase* joint = FindJoint(id, kind, scene, handle);
			if (!joint || !values || count <= 0) return 0;
			float packed[k_JointMaxValues] = {};
			const int n = std::min(PackJoint(*joint, kind, packed), count);
			std::copy_n(packed, n, values);
			return n;
		}

		// Fields are plain data: the physics world rebuilds or updates the constraint on its next step.
		void Funke_Joint3D_Set(uint64_t id, int kind, const float* values, int count) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			Joint3DBase* joint = FindJoint(id, kind, scene, handle);
			if (!joint || !values || count <= 0) return;
			float v[k_JointMaxValues] = {};
			const int total = PackJoint(*joint, kind, v);
			std::copy_n(values, std::min(count, total), v);
			joint->Anchor = { v[0], v[1], v[2] };
			joint->ConnectedAnchor = { v[3], v[4], v[5] };
			joint->AutoConfigureConnectedAnchor = v[6] != 0.0f;
			joint->CollideConnected = v[7] != 0.0f;
			int n = k_JointSharedValues;
			if (kind == static_cast<int>(JointKind3D::Hinge)) {
				auto& j = static_cast<HingeJoint3DComponent&>(*joint);
				j.Axis = { v[n], v[n + 1], v[n + 2] };
				n += 3;
				j.EnableLimit = v[n++] != 0.0f; j.LowerAngle = v[n++]; j.UpperAngle = v[n++];
				j.EnableMotor = v[n++] != 0.0f; j.MotorSpeed = v[n++]; j.MaxMotorTorque = v[n++];
			}
			else if (kind == static_cast<int>(JointKind3D::Distance)) {
				auto& j = static_cast<DistanceJoint3DComponent&>(*joint);
				j.AutoConfigureDistance = v[n++] != 0.0f; j.MinDistance = v[n++]; j.MaxDistance = v[n++];
				j.SpringFrequency = v[n++]; j.SpringDamping = v[n++];
			}
		}

		uint64_t Funke_Joint3D_GetConnectedBody(uint64_t id, int kind) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			const Joint3DBase* joint = FindJoint(id, kind, scene, handle);
			if (!joint || joint->ConnectedBody == entt::null || !scene->IsValid(joint->ConnectedBody)) return 0;
			return GetEntityScriptId(*scene, joint->ConnectedBody);
		}

		void Funke_Joint3D_SetConnectedBody(uint64_t id, int kind, uint64_t connectedID) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			Joint3DBase* joint = FindJoint(id, kind, scene, handle);
			if (!joint) return;
			EntityHandle connected = entt::null;
			if (connectedID != 0) {
				Scene* otherScene = nullptr;
				if (!ResolveEntityReference(connectedID, otherScene, connected) || otherScene != scene) {
					FNK_CORE_WARN_TAG("Physics3D", "Joint ConnectedBody must be an entity of the same scene; keeping the old one");
					return;
				}
			}
			joint->ConnectedBody = connected;
		}

		// [created, reactionForce xyz, reactionTorque xyz, angle, angularSpeed, motorTorque, currentDistance]
		void Funke_Joint3D_GetState(uint64_t id, int kind, float* values, int count) {
			if (!values || count <= 0) return;
			std::fill_n(values, count, 0.0f);
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!FindJoint(id, kind, scene, handle)) return;
			PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(*scene, false);
			JointState3D s;
			if (!world || !world->GetJointState(handle, static_cast<JointKind3D>(kind), s)) return;
			const float packed[k_JointStateValues] = { 1.0f,
				s.ReactionForce.x, s.ReactionForce.y, s.ReactionForce.z,
				s.ReactionTorque.x, s.ReactionTorque.y, s.ReactionTorque.z,
				s.Angle, s.AngularSpeed, s.MotorTorque, s.CurrentDistance };
			std::copy_n(packed, std::min(count, k_JointStateValues), values);
		}
	}

	void PopulatePhysics3DBindings(NativeBindings& b) {
#define FNK_ASSIGN_BINDING(slot) b.slot = FNK_GUARDED_BINDING(Funke_##slot);
		FNK_FOR_EACH_PHYSICS3D_BINDING(FNK_ASSIGN_BINDING)
#undef FNK_ASSIGN_BINDING
	}
}

#include "pch.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Physics3D/PhysicsWorld3DInternal.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Core/Time.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <ranges>

namespace Funke {
	using namespace PhysicsWorldDetail;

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
		settings.mMass = 0.0f;
		settings.mMaxStrength = 0.0f; // PushStrength, set every step
		if (controller.HasBody) {
			settings.mInnerBodyShape = shape;
			settings.mInnerBodyLayer = Layers::Moving;
		}
		settings.mEnhancedInternalEdgeRemoval = true;
		settings.mPenetrationRecoverySpeed = 1.0f;

		const JPH::RVec3 start = record.Character ? record.Character->GetPosition() : JPH::RVec3(ToJolt(position));
		const JPH::Vec3 velocity = record.Character ? record.Character->GetLinearVelocity() : JPH::Vec3::sZero();
		ReleaseCharacter(record, !controller.HasBody);
		record.Character = new JPH::CharacterVirtual(&settings, start, JPH::Quat::sIdentity(), EntityToUserData(entity), &System);
		record.Character->SetLinearVelocity(velocity);
		record.Radius = controller.Radius;
		record.Height = controller.Height;
		record.Center = controller.Center;
		record.SkinWidth = controller.SkinWidth;
		record.WantsBody = record.HasBody = controller.HasBody;
		if (const JPH::BodyID body = record.Character->GetInnerBodyID(); !body.IsInvalid()) {
			Shared->SetBodyOwner(body, *this, entity, Simulation::BodyOwner::Motion::Unknown);
			record.Layer = 0;
		}
		else if (controller.HasBody) {
			record.HasBody = false;
			FNK_CORE_WARN_TAG("Physics3D", "Body limit reached; the character controller of entity {} gets no body", static_cast<uint32_t>(entt::to_integral(entity)));
		}
		return true;
	}

	void PhysicsWorld3D::Impl::ReleaseCharacter(CharacterRecord& record, bool notifyExit) {
		for (uint64_t pair : record.OwnPairs) Shared->OwnPairs.erase(pair);
		record.OwnPairs.clear();
		if (!record.Character) return;
		if (const JPH::BodyID body = record.Character->GetInnerBodyID(); !body.IsInvalid()) {
			Shared->ForgetBodyOwner(body);
			Shared->ForgetBodyContacts(body, notifyExit);
		}
		record.Character = nullptr;
	}

	void PhysicsWorld3D::Impl::SyncCharacterBody(CharacterRecord& record, uint64_t layer) {
		if (!record.HasBody) return;
		const JPH::BodyID body = record.Character->GetInnerBodyID();
		JPH::BodyInterface& bodies = System.GetBodyInterface();
		if (record.Layer != layer) {
			BodyLayers[body.GetIndex()] = record.Layer = layer;
			bodies.InvalidateContactCache(body);
		}
		thread_local std::vector<uint64_t> pairs;
		pairs.clear();
		for (JPH::BodyID ignored : CharacterIgnoredBodies) pairs.push_back(SortedPairKey(body, ignored));
		if (pairs == record.OwnPairs) return;
		for (uint64_t pair : record.OwnPairs) Shared->OwnPairs.erase(pair);
		Shared->OwnPairs.insert(pairs.begin(), pairs.end());
		record.OwnPairs = pairs;
		bodies.InvalidateContactCache(body);
	}

	void PhysicsWorld3D::Impl::CollectCharacterIgnoredBodies(const entt::registry& registry, EntityHandle character) {
		CharacterIgnoredBodies.clear();
		const auto ignore = [this](const BodyRecord& record) {
			CharacterIgnoredBodies.push_back(record.Id);
			if (!record.Sensor.IsInvalid()) CharacterIgnoredBodies.push_back(record.Sensor);
		};
		if (const BodyRecord* own = FindRecord(character)) ignore(*own);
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
					ignore(record);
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
			if (keep) {
				++it;
				continue;
			}
			ReleaseCharacter(it->second, true);
			it = Characters.erase(it);
		}
		if (!(dt > 0.0f)) return;

		const JPH::Vec3 up = JPH::Vec3::sAxisY();
		auto view = registry.view<CharacterController3DComponent, Transform3DComponent>(entt::exclude<DisabledTag, InheritedDisabledTag>);
		for (auto [entity, controller, transform] : view.each()) {
			const Vec3 worldPosition = transform.GetWorldPosition();
			CharacterRecord& record = Characters[entity];
			const bool shapeChanged = !record.Character || !Near(record.Radius, controller.Radius) || !Near(record.Height, controller.Height)
				|| !Near(record.Center, controller.Center) || !Near(record.SkinWidth, controller.SkinWidth) || record.WantsBody != controller.HasBody;
			const bool created = !record.Character;
			if (shapeChanged && !BuildCharacter(entity, controller, worldPosition, record)) {
				ReleaseCharacter(record, true);
				Characters.erase(entity);
				continue;
			}
			if (created) {
				record.ResetInterpolation(worldPosition);
			}
			else if (!SamePosition(worldPosition, record.LastWorldPosition) && !(record.Presented && SamePosition(worldPosition, record.PresentedPosition))) {
				// Moved by a script, the inspector or a parent: teleport without a sweep.
				++SyncStats.ExternalPoseChanges;
				record.Character->SetPosition(JPH::RVec3(ToJolt(worldPosition)));
				record.ResetInterpolation(worldPosition);
			}
			record.Interpolate = controller.Interpolate;
			JPH::CharacterVirtual& character = *record.Character;
			character.SetMaxSlopeAngle(glm::radians(std::clamp(std::isfinite(controller.MaxSlope) ? controller.MaxSlope : 45.0f, 0.0f, 89.0f)));

			character.SetMaxStrength(std::isfinite(controller.PushStrength) ? std::max(controller.PushStrength, 0.0f) : 0.0f);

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
			const uint64_t layer = GetEntityPhysicsLayer(registry, entity);
			SyncCharacterBody(record, layer);
			const CharacterBodyFilter bodyFilter(BodyLayers, LayerSettings.GetCollisionMask(layer), CharacterIgnoredBodies);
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

	void PhysicsWorld3D::Impl::ShiftCharacters(entt::registry& registry, const glm::dvec3& delta) {
		const auto moved = [&delta](const Vec3& position) { return Vec3(glm::dvec3(position) - delta); };
		for (auto& [entity, record] : Characters) {
			record.LastWorldPosition = moved(record.LastWorldPosition);
			record.PresentedPosition = moved(record.PresentedPosition);
			record.PreviousPosition = moved(record.PreviousPosition);
			record.CurrentPosition = moved(record.CurrentPosition);
			if (!record.Character || !registry.valid(entity)) continue;
			JPH::CharacterVirtual& character = *record.Character;
			character.SetPosition(JPH::RVec3(ToJolt(moved(FromJolt(JPH::Vec3(character.GetPosition()))))));
			// Its contacts hold world positions, which decide what a turning platform does to it.
			CollectCharacterIgnoredBodies(registry, entity);
			const CharacterBodyFilter bodyFilter(BodyLayers, LayerSettings.GetCollisionMask(GetEntityPhysicsLayer(registry, entity)), CharacterIgnoredBodies);
			character.RefreshContacts({}, {}, bodyFilter, {}, *Runtime.TempAllocator);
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
			if (!SamePosition(world, record.LastWorldPosition) && !(record.Presented && SamePosition(world, record.PresentedPosition))) {
				++SyncStats.PresentSkips;
				continue;
			}
			SetWorldPosition(registry, entity, *transform, glm::mix(record.PreviousPosition, record.CurrentPosition, alpha));
			record.PresentedPosition = transform->GetWorldPosition();
			record.Presented = true;
		}
	}
} // namespace Funke

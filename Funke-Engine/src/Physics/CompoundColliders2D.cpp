#include "pch.hpp"
#include "Physics/CompoundColliders2D.hpp"
#include "Physics/PhysicsScene2D.hpp"
#include "Physics/PhysicsSystem2D.hpp"

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Scene/Scene.hpp"

#include <algorithm>
#include <vector>

namespace Funke {
	namespace {
		constexpr int k_MaxDepth = 1024;

		// Sticky per scene: once a part existed, Refresh keeps running so parts are detached when the flag goes away.
		struct CompoundUsage2D {
			bool Used = false;
			std::vector<EntityHandle> Released;     // parts whose owner body went away; Refresh rebuilds them
		};

		EntityHandle ParentOf(const entt::registry& registry, EntityHandle entity) {
			const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(entity);
			return hierarchy && registry.valid(hierarchy->Parent) ? hierarchy->Parent : entt::null;
		}

		bool SameFrame(const CompoundColliders2D::Frame& frame, const Collider2D& collider) {
			return frame.Position == collider.m_FramePosition && frame.Rotation == collider.m_FrameRotation
				&& frame.Scale == collider.m_FrameScale;
		}

		void StoreFrame(Collider2D& collider, const CompoundColliders2D::Frame& frame) {
			collider.m_FramePosition = frame.Position;
			collider.m_FrameRotation = frame.Rotation;
			collider.m_FrameScale = frame.Scale;
		}

		// The live shape was made by this scene's collider entity (not a byte copy of another entity's part).
		bool OwnsShape(const Scene& scene, EntityHandle collider, b2ShapeId shape) {
			if (!PhysicsSystem2D::IsInitialized() || !b2Shape_IsValid(shape)) return false;
			const CollisionBodyRef ref = PhysicsSystem2D::GetMainPhysicsWorld().ResolveShape(shape);
			return ref.OwningScene == &scene && ref.Collider == collider;
		}

		PhysicsScene2D* FindPhysicsScene(Scene& scene) {
			auto* state = scene.GetRegistry().ctx().find<std::unique_ptr<PhysicsScene2D>>();
			return state ? state->get() : nullptr;
		}
	}

	EntityHandle CompoundColliders2D::FindOwner(const Scene& scene, EntityHandle collider) {
		const entt::registry& registry = const_cast<Scene&>(scene).GetRegistry();
		if (!registry.valid(collider) || registry.all_of<DisabledTag>(collider)
			|| registry.all_of<Rigidbody2DComponent>(collider)) return entt::null;
		EntityHandle current = ParentOf(registry, collider);
		for (int depth = 0; current != entt::null && depth < k_MaxDepth; ++depth) {
			if (const Rigidbody2DComponent* rigidbody = registry.try_get<Rigidbody2DComponent>(current)) {
				return rigidbody->m_CompoundChildren && rigidbody->IsValid() ? current : entt::null;
			}
			current = ParentOf(registry, current);
		}
		return entt::null;
	}

	CompoundColliders2D::Frame CompoundColliders2D::ComputeFrame(const Scene& scene, EntityHandle collider, EntityHandle owner) {
		const entt::registry& registry = const_cast<Scene&>(scene).GetRegistry();
		Frame frame;
		const Transform2DComponent* transform = registry.try_get<Transform2DComponent>(collider);
		if (!transform) return frame;

		// Same composition as PhysicsSystem2D::ComposeWorldFromLocal, stopped at the owner.
		Vec2 position = transform->LocalPosition;
		float rotation = transform->LocalRotation;
		Vec2 scale = transform->LocalScale;
		EntityHandle current = ParentOf(registry, collider);
		for (int depth = 0; current != entt::null && current != owner && depth < k_MaxDepth; ++depth) {
			if (const Transform2DComponent* parent = registry.try_get<Transform2DComponent>(current)) {
				position = parent->LocalPosition + Rotate(Hadamard(position, parent->LocalScale), parent->LocalRotation);
				rotation += parent->LocalRotation;
				scale = Hadamard(scale, parent->LocalScale);
			}
			current = ParentOf(registry, current);
		}

		// The body frame carries the owner's position and rotation but not its world scale.
		Vec2 ownerScale{ 1.0f, 1.0f };
		current = owner;
		for (int depth = 0; current != entt::null && depth < k_MaxDepth; ++depth) {
			if (const Transform2DComponent* ancestor = registry.try_get<Transform2DComponent>(current)) {
				ownerScale = Hadamard(ownerScale, ancestor->LocalScale);
			}
			current = ParentOf(registry, current);
		}
		frame.Position = Hadamard(position, ownerScale);
		frame.Rotation = rotation;
		frame.Scale = Hadamard(scale, ownerScale);
		return frame;
	}

	void CompoundColliders2D::AttachNew(Scene& scene, Collider2D& part, EntityHandle collider, EntityHandle owner) {
		auto& registry = scene.GetRegistry();
		part.m_BodyId = registry.get<Rigidbody2DComponent>(owner).GetBodyHandle();
		part.m_CompoundOwner = owner;
		StoreFrame(part, ComputeFrame(scene, collider, owner));
		registry.ctx().emplace<CompoundUsage2D>().Used = true;
	}

	void CompoundColliders2D::ForgetForeignIds(Collider2D& collider) {
		collider.m_CompoundOwner = entt::null;
		collider.m_BodyId = b2_nullBodyId;
		collider.m_ShapeId = b2_nullShapeId;
	}

	void CompoundColliders2D::ForgetForeignIds(PolygonCollider2DComponent& collider) {
		ForgetForeignIds(static_cast<Collider2D&>(collider));
		collider.m_ExtraShapeIds.clear();
		collider.m_ChainIds.clear();
	}

	void CompoundColliders2D::RebuildGeometry(Scene& scene, EntityHandle collider) {
		auto& registry = scene.GetRegistry();
		const Transform2DComponent* transform = registry.try_get<Transform2DComponent>(collider);
		if (!transform) return;
		if (auto* box = registry.try_get<BoxCollider2DComponent>(collider); box && box->IsCompoundPart() && box->IsValid()) {
			box->ApplyBox(*transform, box->m_Center, scene);
		}
		if (auto* circle = registry.try_get<CircleCollider2DComponent>(collider); circle && circle->IsCompoundPart() && circle->IsValid()) {
			circle->ApplyCircle(*transform, circle->m_Center, scene);
		}
		if (auto* polygon = registry.try_get<PolygonCollider2DComponent>(collider); polygon && polygon->IsCompoundPart() && polygon->IsValid()) {
			polygon->RebuildAndRefreshMass(scene, "CompoundColliders2D");
		}
	}

	void CompoundColliders2D::ReleaseParts(Scene& scene, EntityHandle owner) {
		auto& registry = scene.GetRegistry();
		CompoundUsage2D* usage = registry.ctx().find<CompoundUsage2D>();
		if (!usage || !usage->Used) return;
		const auto release = [&](auto& storageView) {
			for (auto [entity, collider] : storageView.each()) {
				if (collider.m_CompoundOwner != owner) continue;
				if (OwnsShape(scene, entity, collider.m_ShapeId)) collider.ReleaseCompoundPart();
				ForgetForeignIds(collider);
				usage->Released.push_back(entity);
			}
		};
		auto boxes = registry.view<BoxCollider2DComponent>();
		auto circles = registry.view<CircleCollider2DComponent>();
		auto polygons = registry.view<PolygonCollider2DComponent>();
		release(boxes);
		release(circles);
		release(polygons);
	}

	void CompoundColliders2D::Refresh(Scene& scene) {
		if (!PhysicsSystem2D::IsInitialized()) return;
		PhysicsScene2D* physicsScene = FindPhysicsScene(scene);
		if (!physicsScene) return;
		auto& registry = scene.GetRegistry();

		const CompoundUsage2D* usage = registry.ctx().find<CompoundUsage2D>();
		if (!usage || !usage->Used) {
			bool anyOwner = false;
			for (auto [entity, rigidbody] : registry.view<Rigidbody2DComponent>().each()) {
				if (rigidbody.m_CompoundChildren) { anyOwner = true; break; }
			}
			if (!anyOwner) return;
		}

		std::vector<EntityHandle> rebind;
		if (CompoundUsage2D* released = registry.ctx().find<CompoundUsage2D>()) {
			rebind = std::move(released->Released);
			released->Released.clear();
		}
		const auto collect = [&](auto view) {
			for (auto [entity, collider] : view.each()) {
				const EntityHandle owner = FindOwner(scene, entity);
				bool moved = owner != collider.m_CompoundOwner;
				if (!moved && owner != entt::null) {
					const b2BodyId body = registry.get<Rigidbody2DComponent>(owner).GetBodyHandle();
					moved = !OwnsShape(scene, entity, collider.m_ShapeId) || !B2_ID_EQUALS(collider.m_BodyId, body)
						|| !B2_ID_EQUALS(b2Shape_GetBody(collider.m_ShapeId), body);
				}
				if (moved) {
					rebind.push_back(entity);
					continue;
				}
				if (owner == entt::null) continue;
				const Frame frame = ComputeFrame(scene, entity, owner);
				if (SameFrame(frame, collider)) continue;
				StoreFrame(collider, frame);
				RebuildGeometry(scene, entity);
			}
		};
		collect(registry.view<BoxCollider2DComponent>(entt::exclude<Rigidbody2DComponent>));
		collect(registry.view<CircleCollider2DComponent>(entt::exclude<Rigidbody2DComponent>));
		collect(registry.view<PolygonCollider2DComponent>(entt::exclude<Rigidbody2DComponent>));
		if (rebind.empty()) return;
		std::sort(rebind.begin(), rebind.end());
		rebind.erase(std::unique(rebind.begin(), rebind.end()), rebind.end());

		for (const EntityHandle entity : rebind) Rehome(scene, entity);
	}

	void CompoundColliders2D::Rehome(Scene& scene, EntityHandle entity) {
		PhysicsScene2D* physicsScene = FindPhysicsScene(scene);
		if (!physicsScene || !PhysicsSystem2D::IsInitialized()) return;
		auto& registry = scene.GetRegistry();
		if (!registry.valid(entity)) return;
		auto& dispatcher = PhysicsSystem2D::GetMainPhysicsWorld().GetDispatcher();
		const auto rehome = [&]<typename TCollider>(void (PhysicsScene2D::*construct)(entt::registry&, EntityHandle)) {
			TCollider* collider = registry.try_get<TCollider>(entity);
			if (!collider) return;
			const bool owned = OwnsShape(scene, entity, collider->m_ShapeId);
			// C++ contact callbacks are keyed by shape id; carry them to the new shape.
			auto callbacks = owned ? dispatcher.SnapshotCallbacks(collider->m_ShapeId) : CollisionDispatcher::CallbackSnapshot{};
			const EntityHandle previousOwner = collider->m_CompoundOwner;
			if (collider->IsCompoundPart()) {
				if (owned) collider->ReleaseCompoundPart();
				ForgetForeignIds(*collider);
				if (registry.valid(previousOwner)) {
					if (auto* rigidbody = registry.try_get<Rigidbody2DComponent>(previousOwner)) rigidbody->ApplyMassFromState();
				}
			}
			else if (registry.all_of<Rigidbody2DComponent>(entity)) {
				collider->DestroyShape(true);
			}
			else if (PhysicsSystem2D::GetMainPhysicsWorld().OwnsBody(collider->m_BodyId, scene, entity)) {
				collider->Destroy();
			}
			else {
				ForgetForeignIds(*collider);
			}
			(physicsScene->*construct)(registry, entity);
			collider = registry.try_get<TCollider>(entity);
			if (!collider || !collider->IsValid()) return;
			collider->RestoreShapeFromState(scene);
			dispatcher.RestoreCallbacks(collider->m_ShapeId, std::move(callbacks));
		};
		rehome.operator()<BoxCollider2DComponent>(&PhysicsScene2D::OnBoxCollider2DComponentConstruct);
		rehome.operator()<CircleCollider2DComponent>(&PhysicsScene2D::OnCircleCollider2DComponentConstruct);
		rehome.operator()<PolygonCollider2DComponent>(&PhysicsScene2D::OnPolygonCollider2DComponentConstruct);
	}
}

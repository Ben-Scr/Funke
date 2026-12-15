#include "pch.hpp"

#include <Components/Physics/Rigidbody2DComponent.hpp>
#include <Components/Physics/BoxCollider2DComponent.hpp>
#include <Components/Physics/CircleCollider2DComponent.hpp>
#include <Components/Physics/PolygonCollider2DComponent.hpp>
#include <Components/General/Transform2DComponent.hpp>
#include <Components/General/HierarchyComponent.hpp>
#include <Components/Tags.hpp>

#include "Physics/PhysicsSystem2D.hpp"
#include "Physics/Box2DWorld.hpp"
#include "Physics/PhysicsLayers.hpp"
#include "Physics/Collision2D.hpp"
#include "Physics/Joints2D.hpp"
#include "Physics/CompoundColliders2D.hpp"

#include "Core/Application.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"


namespace Funke {
	bool PhysicsSystem2D::s_IsEnabled = true;
	std::optional<Box2DWorld> PhysicsSystem2D::s_MainWorld;

	namespace {
		std::vector<PhysicsExtension2D>& Extensions() {
			static std::vector<PhysicsExtension2D> s_Extensions;
			return s_Extensions;
		}

		constexpr float k_Pi = 3.14159265358979323846f;

		// Shortest way from one angle to another; body angles wrap at +/-pi.
		float LerpAngle(float from, float to, float t) {
			float delta = std::fmod(to - from, 2.0f * k_Pi);
			if (delta > k_Pi) delta -= 2.0f * k_Pi;
			else if (delta < -k_Pi) delta += 2.0f * k_Pi;
			return from + delta * t;
		}

		bool OwnedByExtension(const entt::registry& registry, EntityHandle entity) {
			for (const PhysicsExtension2D& extension : Extensions()) {
				if (extension.BodyComponent == 0) continue;
				const auto* storage = registry.storage(extension.BodyComponent);
				if (storage && storage->contains(entity)) return true;
			}
			return false;
		}
	}

	void PhysicsSystem2D::RegisterExtension(PhysicsExtension2D extension) {
		UnregisterExtension(extension.Name);
		Extensions().push_back(std::move(extension));
	}

	void PhysicsSystem2D::UnregisterExtension(std::string_view name) {
		auto& extensions = Extensions();
		const auto it = std::find_if(extensions.begin(), extensions.end(),
			[&](const PhysicsExtension2D& e) { return e.Name == name; });
		if (it == extensions.end()) return;
		if (it->Shutdown) it->Shutdown();
		extensions.erase(it);
	}

	const std::vector<PhysicsExtension2D>& PhysicsSystem2D::GetExtensions() {
		return Extensions();
	}

	bool PhysicsSystem2D::IsTransformOwnedByPhysics(const entt::registry& registry, EntityHandle entity) {
		return registry.all_of<Rigidbody2DComponent>(entity) || OwnedByExtension(registry, entity);
	}

	void PhysicsSystem2D::RegisterTransformAdapter(Scene& scene) {
		Transform2DExternalAdapter adapter;
		adapter.GetState = [](const entt::registry& registry, EntityHandle entity) {
			return Transform2DExternalState{
				IsTransformOwnedByPhysics(registry, entity),
				registry.any_of<BoxCollider2DComponent, CircleCollider2DComponent, PolygonCollider2DComponent>(entity)
			};
		};
		adapter.CollectDrivenRoots = [](entt::registry& registry, std::vector<EntityHandle>& roots) {
			auto rigidbodyView = registry.view<Rigidbody2DComponent, HierarchyComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
			for (auto entity : rigidbodyView) {
				if (!registry.get<HierarchyComponent>(entity).Children.empty()) roots.push_back(entity);
			}
			for (const PhysicsExtension2D& extension : GetExtensions()) {
				const auto* bodies = extension.BodyComponent != 0 ? registry.storage(extension.BodyComponent) : nullptr;
				if (!bodies) continue;
				for (const EntityHandle entity : *bodies) {
					if (registry.all_of<DisabledTag>(entity) || !registry.all_of<Transform2DComponent>(entity)) continue;
					const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(entity);
					if (hierarchy && !hierarchy->Children.empty()) roots.push_back(entity);
				}
			}
		};
		scene.GetRegistry().ctx().insert_or_assign(adapter);
	}

	void PhysicsSystem2D::ComposeWorldFromLocal(entt::registry& registry, EntityHandle entity, Transform2DComponent& tf) {
		const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(entity);
		const EntityHandle parent = hierarchy ? hierarchy->Parent : entt::null;
		const Transform2DComponent* parentTf = (parent != entt::null)
			? registry.try_get<Transform2DComponent>(parent) : nullptr;
		if (!parentTf) {
			tf.Position = tf.LocalPosition;
			tf.Rotation = tf.LocalRotation;
			tf.Scale = tf.LocalScale;
			return;
		}
		tf.Position = parentTf->TransformPoint(tf.LocalPosition);
		tf.Rotation = parentTf->Rotation + tf.LocalRotation;
		tf.Scale = { parentTf->Scale.x * tf.LocalScale.x,
					 parentTf->Scale.y * tf.LocalScale.y };
	}

	void PhysicsSystem2D::ComposeWorldFromLocalChain(entt::registry& registry, EntityHandle entity, Transform2DComponent& tf) {
		constexpr int k_MaxDepth = 1024;
		std::vector<std::pair<EntityHandle, Transform2DComponent*>> chain;
		EntityHandle current = entity;
		Transform2DComponent* currentTf = &tf;
		while (currentTf && static_cast<int>(chain.size()) < k_MaxDepth) {
			chain.emplace_back(current, currentTf);
			const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(current);
			current = hierarchy ? hierarchy->Parent : entt::null;
			currentTf = current != entt::null ? registry.try_get<Transform2DComponent>(current) : nullptr;
			if (currentTf && !currentTf->IsDirty()) break;          // a clean parent already holds its world pose
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
			ComposeWorldFromLocal(registry, it->first, *it->second);
		}
	}

	void PhysicsSystem2D::DecomposeWorldToLocal(entt::registry& registry, EntityHandle entity, Transform2DComponent& tf) {
		const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(entity);
		const EntityHandle parent = hierarchy ? hierarchy->Parent : entt::null;
		const Transform2DComponent* parentTf = (parent != entt::null)
			? registry.try_get<Transform2DComponent>(parent) : nullptr;
		if (!parentTf) {
			tf.LocalPosition = tf.Position;
			tf.LocalRotation = tf.Rotation;
			tf.LocalScale = tf.Scale;
			return;
		}
		const Vec2 translated{ tf.Position.x - parentTf->Position.x,
							   tf.Position.y - parentTf->Position.y };
		const Vec2 unrotated = Rotate(translated, -parentTf->Rotation);
		tf.LocalPosition = {
			std::abs(parentTf->Scale.x) > 0.00001f ? unrotated.x / parentTf->Scale.x : unrotated.x,
			std::abs(parentTf->Scale.y) > 0.00001f ? unrotated.y / parentTf->Scale.y : unrotated.y };
		tf.LocalRotation = tf.Rotation - parentTf->Rotation;
		tf.LocalScale = {
			std::abs(parentTf->Scale.x) > 0.00001f ? tf.Scale.x / parentTf->Scale.x : tf.Scale.x,
			std::abs(parentTf->Scale.y) > 0.00001f ? tf.Scale.y / parentTf->Scale.y : tf.Scale.y };
	}

	void PhysicsSystem2D::Initialize() {
		s_MainWorld.emplace();
		FNK_CORE_INFO_TAG("PhysicsSystem", "Box2D initialized");
	}

	void PhysicsSystem2D::SyncTransformsToPhysics() {
		FUNKE_PROFILE_SCOPE("Physics2D.Sync");
		// Collider shape rebuild FIRST: body loops clear the dirty flag, so shape sync must read it before they do.
		SceneManager::ForeachLoadedScene([](Scene& scene) {
			auto& registry = scene.GetRegistry();
			// Owner changes first: the loops below must see each collider on the body it belongs to now.
			CompoundColliders2D::Refresh(scene);
			const bool anyExtension = !Extensions().empty();
			const auto syncLayer = [&registry](EntityHandle entity, Collider2D& collider) {
				const uint64_t layer = GetEntityPhysicsLayer(registry, entity, collider.m_Layer);
				if (collider.GetLayer() != layer) collider.SetLayer(collider.m_Layer);
			};

			for (auto [ent, tf] : registry.view<Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				if (!tf.IsDirty()) continue;
				if (!registry.all_of<Rigidbody2DComponent>(ent) && !(anyExtension && OwnedByExtension(registry, ent))) continue;
				ComposeWorldFromLocal(registry, ent, tf);
			}

			for (auto [ent, box, tf] : registry.view<BoxCollider2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				syncLayer(ent, box);
				if (tf.IsDirty() && box.IsValid()) {
					box.SyncWithTransform(scene);
				}
			}

			for (auto [ent, circle, tf] : registry.view<CircleCollider2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				syncLayer(ent, circle);
				if (tf.IsDirty() && circle.IsValid()) {
					circle.SyncWithTransform(scene);
				}
			}

			for (auto [ent, poly, tf] : registry.view<PolygonCollider2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				syncLayer(ent, poly);
				if (tf.IsDirty() && poly.IsValid()) {
					poly.SyncWithTransform(scene);
				}
			}

			// Extensions read the dirty flags before the Box2D body loop clears them.
			for (const PhysicsExtension2D& extension : Extensions()) {
				if (extension.SyncToPhysics) extension.SyncToPhysics(scene);
			}

			{
				FUNKE_PROFILE_SCOPE("Physics2D.BodyTransforms");
				for (auto [ent, rb, tf] : registry.view<Rigidbody2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
					if (tf.IsDirty() && rb.IsValid()) {
						rb.SetTransform(tf);
						tf.ClearDirty();
					}
				}
			}

			// A collider without a Rigidbody2D owns a static body: it follows its transform (prefabs spawned at a
			// position, moved parents, scripts), then the dirty flag is consumed.
			const auto moveStaticBody = [&registry](EntityHandle ent, Collider2D& collider, Transform2DComponent& tf) {
				if (!tf.IsDirty()) return;
				// A compound part rides on its owner's body; CompoundColliders2D::Refresh placed its shapes.
				if (collider.IsValid() && !collider.IsCompoundPart()) {
					ComposeWorldFromLocalChain(registry, ent, tf);
					collider.SetTransform(tf);
				}
				tf.ClearDirty();
			};
			for (auto [ent, box, tf] : registry.view<BoxCollider2DComponent, Transform2DComponent>(entt::exclude<DisabledTag, Rigidbody2DComponent>).each()) {
				moveStaticBody(ent, box, tf);
			}
			for (auto [ent, circle, tf] : registry.view<CircleCollider2DComponent, Transform2DComponent>(entt::exclude<DisabledTag, Rigidbody2DComponent>).each()) {
				moveStaticBody(ent, circle, tf);
			}
			for (auto [ent, poly, tf] : registry.view<PolygonCollider2DComponent, Transform2DComponent>(entt::exclude<DisabledTag, Rigidbody2DComponent>).each()) {
				moveStaticBody(ent, poly, tf);
			}

			// Joints only exist during play: their reference poses come from the bodies when they are built.
			if (Application::GetIsPlaying() && s_MainWorld) {
				Joints2D::Sync(scene, *s_MainWorld);
			}
		});
	}

	void PhysicsSystem2D::Update() {
		if (!s_IsEnabled) return;
		// Editor mode needs this; in play mode FixedUpdate already covers the sync so skip to avoid double-walking dirty flags.
		if (Application::GetIsPlaying() && !Application::IsPaused()) {
			return;
		}
		SyncTransformsToPhysics();
	}

	/* static */ void PhysicsSystem2D::WakeAllBodies() {
		SceneManager::ForeachLoadedScene([](Scene& scene) {
			auto& registry = scene.GetRegistry();
			for (auto [ent, rb] : registry.view<Rigidbody2DComponent>(entt::exclude<DisabledTag>).each()) {
				if (rb.IsValid()) {
					b2Body_SetAwake(rb.GetBodyHandle(), true);
				}
			}
		});
	}

	void PhysicsSystem2D::PresentInterpolated(float alpha) {
		if (!s_IsEnabled || !s_MainWorld) return;
		FUNKE_PROFILE_SCOPE("Physics2D.Interpolate");
		alpha = std::clamp(alpha, 0.0f, 1.0f);
		SceneManager::ForeachLoadedScene([alpha](Scene& scene) {
			auto& registry = scene.GetRegistry();
			for (auto [ent, rb, tf] : registry.view<Rigidbody2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				if (!rb.m_Interpolate || !rb.m_HasStepPose || rb.m_BodyType == BodyType::Static) continue;
				// A script moved it since the last step: show that, don't blend over it.
				if (rb.m_ResetInterpolation || tf.IsDirty()) continue;
				if (!B2_ID_EQUALS(rb.m_PoseBodyId, rb.m_BodyId)) continue;
				const bool moving = rb.m_PreviousPosition != rb.m_StepPosition || rb.m_PreviousRotation != rb.m_StepRotation;
				if (!moving && !rb.m_Presented) continue;          // at rest on its physics pose
				const bool blend = moving && alpha < 1.0f;
				tf.Position = blend ? rb.m_PreviousPosition + (rb.m_StepPosition - rb.m_PreviousPosition) * alpha : rb.m_StepPosition;
				tf.Rotation = blend ? LerpAngle(rb.m_PreviousRotation, rb.m_StepRotation, alpha) : rb.m_StepRotation;
				DecomposeWorldToLocal(registry, ent, tf);
				rb.m_Presented = blend;
			}
		});
	}

	void PhysicsSystem2D::RestoreStepPoses() {
		if (!s_IsEnabled || !s_MainWorld) return;
		SceneManager::ForeachLoadedScene([](Scene& scene) {
			auto& registry = scene.GetRegistry();
			for (auto [ent, rb, tf] : registry.view<Rigidbody2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				if (!rb.m_Presented) continue;
				rb.m_Presented = false;
				if (tf.IsDirty() || !B2_ID_EQUALS(rb.m_PoseBodyId, rb.m_BodyId)) continue;
				tf.Position = rb.m_StepPosition;
				tf.Rotation = rb.m_StepRotation;
				DecomposeWorldToLocal(registry, ent, tf);
			}
		});
	}

	void PhysicsSystem2D::FixedUpdate(float dt) {
		FUNKE_PROFILE_SCOPE("Physics");
		if (!s_IsEnabled) return;
		if (!s_MainWorld) return;

		SyncTransformsToPhysics();

		{
			FUNKE_PROFILE_SCOPE("Physics2D.Step");
			s_MainWorld->Step(dt);
		}
		for (const PhysicsExtension2D& extension : Extensions()) {
			if (extension.Step) extension.Step(dt);
		}

		SceneManager::ForeachLoadedScene([](Scene& scene) {
			auto& registry = scene.GetRegistry();

			for (auto [ent, rb, tf] : registry.view<Rigidbody2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>).each()) {
				const b2BodyId body = rb.GetBodyHandle();
				if (B2_IS_NULL(body)) continue;
				const b2Transform pose = b2Body_GetTransform(body);
				const Vec2 position{ pose.p.x, pose.p.y };
				const float rotation = b2Rot_GetAngle(pose.q);
				// Interpolation history: the pose before this step and the pose after it.
				const bool restart = !rb.m_HasStepPose || rb.m_ResetInterpolation || !B2_ID_EQUALS(rb.m_PoseBodyId, body);
				rb.m_PreviousPosition = restart ? position : rb.m_StepPosition;
				rb.m_PreviousRotation = restart ? rotation : rb.m_StepRotation;
				rb.m_StepPosition = position;
				rb.m_StepRotation = rotation;
				rb.m_PoseBodyId = body;
				rb.m_HasStepPose = true;
				rb.m_ResetInterpolation = false;
				rb.m_Presented = false;
				const auto* hierarchy = registry.try_get<HierarchyComponent>(ent);
				if ((!hierarchy || !registry.valid(hierarchy->Parent))
					&& tf.Position == position && tf.Rotation == rotation
					&& tf.LocalPosition == position && tf.LocalRotation == rotation
					&& tf.LocalScale == tf.Scale && !tf.IsDirty()) continue;
				tf.Position = position;
				tf.Rotation = rotation;
				DecomposeWorldToLocal(registry, ent, tf);
				tf.ClearDirty();
			}

			for (const PhysicsExtension2D& extension : Extensions()) {
				if (extension.SyncFromPhysics) extension.SyncFromPhysics(scene);
			}
		});

		// Queued events carry raw Scene*; a callback calling LoadScene (Single) releases those scenes
		// mid-dispatch. Keep them alive until dispatch ends and skip events for scenes unloaded meanwhile.
		FUNKE_PROFILE_SCOPE("Physics2D.Callbacks");
		std::vector<std::shared_ptr<Scene>> sceneKeepAlive;
		for (const std::weak_ptr<Scene>& weakScene : SceneManager::GetLoadedScenes()) {
			if (auto scene = weakScene.lock()) sceneKeepAlive.push_back(std::move(scene));
		}
		const auto scenesStillLoaded = [](const Collision2D& collision) {
			return (!collision.sceneA || collision.sceneA->IsLoaded())
				&& (!collision.sceneB || collision.sceneB->IsLoaded());
		};
		const PhysicsExtension2D::CollisionHandler onEnter = [&](const Collision2D& collision) {
			FUNKE_PROFILE_VALUE("Physics2D.ContactEvents", 1);
			if (scenesStillLoaded(collision)) ScriptSystem::DispatchCollisionEnter2D(collision);
		};
		const PhysicsExtension2D::CollisionHandler onStay = [&](const Collision2D& collision) {
			FUNKE_PROFILE_VALUE("Physics2D.ContactEvents", 1);
			if (scenesStillLoaded(collision)) ScriptSystem::DispatchCollisionStay2D(collision);
		};
		const PhysicsExtension2D::CollisionHandler onExit = [&](const Collision2D& collision) {
			FUNKE_PROFILE_VALUE("Physics2D.ContactEvents", 1);
			if (scenesStillLoaded(collision)) ScriptSystem::DispatchCollisionExit2D(collision);
		};

		s_MainWorld->GetDispatcher().Process(
			s_MainWorld->GetWorldID(),
			[world = &*s_MainWorld](b2ShapeId shapeId) { return world->ResolveShape(shapeId); },
			onEnter, onExit, onStay);

		// Copy: a collision callback may install or remove a package.
		const std::vector<PhysicsExtension2D> extensions = Extensions();
		for (const PhysicsExtension2D& extension : extensions) {
			if (extension.DispatchCollisions) extension.DispatchCollisions(onEnter, onStay, onExit);
		}
	}

	void PhysicsSystem2D::Shutdown() {
		for (const PhysicsExtension2D& extension : Extensions()) {
			if (extension.Shutdown) extension.Shutdown();
		}
		s_MainWorld.reset();
	}
}

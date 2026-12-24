#include "pch.hpp"
#include "Scene/WorldOrigin.hpp"

#include "Core/Application.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptEngine.hpp"

#if FUNKE_WITH_3D
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/CameraFollowRigComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Systems/AudioUpdateSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#if FUNKE_WITH_RENDER
#include "Graphics/Renderer3D.hpp"
#endif
#if FUNKE_WITH_PHYSICS3D
#include "Components/Physics3D/Joint3DComponents.hpp"
#include "Physics3D/PhysicsSystem3D.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#endif
#endif

#include <cmath>
#include <map>
#include <optional>
#include <vector>

namespace Funke {
	namespace {
		glm::dvec3 s_Origin{ 0.0 };
		std::optional<glm::dvec3> s_Pending;
		uint32_t s_Epoch = 0;
		std::map<WorldOrigin::ListenerHandle, std::function<void(const WorldOriginShift&)>> s_Listeners;
		WorldOrigin::ListenerHandle s_NextListener = 1;

		bool IsValidOrigin(const glm::dvec3& origin) {
			for (int axis = 0; axis < 3; ++axis) {
				if (!std::isfinite(origin[axis]) || std::abs(origin[axis]) > WorldOrigin::k_MaxCoordinate) return false;
			}
			return true;
		}

#if FUNKE_WITH_3D
		bool HasTransformAncestor(const entt::registry& registry, EntityHandle entity) {
			const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
			for (int depth = 0; hierarchy && registry.valid(hierarchy->Parent) && depth < 1024; ++depth) {
				if (registry.all_of<Transform3DComponent>(hierarchy->Parent)) return true;
				hierarchy = registry.try_get<HierarchyComponent>(hierarchy->Parent);
			}
			return false;
		}

#if FUNKE_WITH_PHYSICS3D
		template <typename T>
		void MoveWorldAnchors(entt::registry& registry, const glm::dvec3& delta) {
			// Without a connected body the second anchor is a point in the world.
			for (auto [entity, joint] : registry.view<T>().each()) {
				if (joint.ConnectedBody == entt::null) joint.ConnectedAnchor = Vec3(glm::dvec3(joint.ConnectedAnchor) - delta);
			}
		}
#endif

		// What the components themselves hold in world space. Children keep their local values.
		void MoveComponents(Scene& scene, const glm::dvec3& delta) {
			entt::registry& registry = scene.GetRegistry();
			for (auto [entity, transform] : registry.view<Transform3DComponent>().each()) {
				if (HasTransformAncestor(registry, entity)) continue;
				transform.Position = Vec3(glm::dvec3(transform.Position) - delta);
				transform.WorldMatrix = transform.GetCachedLocalMatrix();
			}
			for (auto [entity, particles] : registry.view<ParticleSystem3DComponent>().each()) particles.ShiftOrigin(delta);
			for (auto [entity, rig] : registry.view<CameraFollowRigComponent>().each()) {
				if (rig.Initialized) rig.FollowPosition = Vec3(glm::dvec3(rig.FollowPosition) - delta);
			}
#if FUNKE_WITH_PHYSICS3D
			MoveWorldAnchors<FixedJoint3DComponent>(registry, delta);
			MoveWorldAnchors<HingeJoint3DComponent>(registry, delta);
			MoveWorldAnchors<DistanceJoint3DComponent>(registry, delta);
#endif
			Transform3DHierarchySystem::Propagate(scene);
			scene.MarkStaticRenderDataDirty();
		}
#endif
	}

	const glm::dvec3& WorldOrigin::Get() { return s_Origin; }
	uint32_t WorldOrigin::GetEpoch() { return s_Epoch; }

	bool WorldOrigin::Request(const glm::dvec3& origin) {
#if FUNKE_WITH_3D
		if (!Application::GetIsPlaying() || !IsValidOrigin(origin)) return false;
		s_Pending = glm::round(origin);
		return true;
#else
		(void)origin;
		return false;
#endif
	}

	bool WorldOrigin::ApplyPending() {
		if (!s_Pending) return false;
		const glm::dvec3 origin = *s_Pending;
		s_Pending.reset();
		if (!Application::GetIsPlaying()) return false;
		std::vector<std::shared_ptr<Scene>> alive;
		std::vector<Scene*> scenes;
		for (const std::weak_ptr<Scene>& loaded : SceneManager::GetLoadedScenes()) {
			std::shared_ptr<Scene> scene = loaded.lock();
			// A suspended scene still has its authored coordinates; it adopts the origin when it is activated.
			if (!scene || !scene->IsLoaded() || scene->IsLifecycleSuspended()) continue;
			scenes.push_back(scene.get());
			alive.push_back(std::move(scene));
		}
		return ShiftNow(scenes, origin);
	}

	bool WorldOrigin::ShiftNow(std::span<Scene* const> scenes, const glm::dvec3& requested) {
#if FUNKE_WITH_3D
		// Everything that can be refused is checked here. What follows writes numbers in place and cannot fail halfway.
		if (!IsValidOrigin(requested)) return false;
		const WorldOriginShift shift{ s_Origin, glm::round(requested), s_Epoch + 1 };
		const glm::dvec3 delta = shift.NewOrigin - shift.OldOrigin;
		if (delta == glm::dvec3(0.0)) return true;
		FUNKE_PROFILE_SCOPE("WorldOrigin.Shift");

		for (Scene* scene : scenes) MoveComponents(*scene, delta);
#if FUNKE_WITH_PHYSICS3D
		std::vector<std::pair<PhysicsWorld3D*, Scene*>> worlds;
		for (Scene* scene : scenes) {
			if (PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(*scene, false)) worlds.emplace_back(world, scene);
		}
		PhysicsWorld3D::ShiftOrigin(worlds, delta);
#endif
		AudioUpdateSystem::ShiftOrigin(scenes, delta);
#if FUNKE_WITH_RENDER
		if (Application* app = Application::GetInstance()) {
			if (Renderer3D* renderer = app->GetRenderer3D()) renderer->ShiftOrigin(delta);
		}
#endif
		s_Origin = shift.NewOrigin;
		s_Epoch = shift.Epoch;

		const auto listeners = s_Listeners; // one may add or remove another
		for (const auto& [handle, listener] : listeners) {
			if (s_Listeners.contains(handle)) FUNKE_TRY_CATCH_LOG(listener(shift));
		}
		ScriptEngine::RaiseWorldOriginShifted(shift);
		return true;
#else
		(void)scenes;
		(void)requested;
		return false;
#endif
	}

	void WorldOrigin::AdoptScene(Scene& scene) {
#if FUNKE_WITH_3D
		if (s_Origin != glm::dvec3(0.0)) MoveComponents(scene, s_Origin);
#else
		(void)scene;
#endif
	}

	void WorldOrigin::ReleaseScene(Scene& scene) {
#if FUNKE_WITH_3D
		if (s_Origin != glm::dvec3(0.0)) MoveComponents(scene, -s_Origin);
#else
		(void)scene;
#endif
	}

	void WorldOrigin::Reset() {
		s_Pending.reset();
		if (s_Origin != glm::dvec3(0.0)) ++s_Epoch;
		s_Origin = glm::dvec3(0.0);
	}

	WorldOrigin::ListenerHandle WorldOrigin::AddListener(std::function<void(const WorldOriginShift&)> listener) {
		const ListenerHandle handle = s_NextListener++;
		s_Listeners.emplace(handle, std::move(listener));
		return handle;
	}

	void WorldOrigin::RemoveListener(ListenerHandle handle) { s_Listeners.erase(handle); }
}

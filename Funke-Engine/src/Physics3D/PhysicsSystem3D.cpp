#include "pch.hpp"
#include "Core/EngineModules.hpp"
#include "Physics3D/PhysicsSystem3D.hpp"

#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

namespace Funke {

	bool PhysicsSystem3D::HasPhysicsComponents(Scene& scene) {
		const entt::registry& registry = scene.GetRegistry();
		return !registry.view<Rigidbody3DComponent>().empty()
			|| !registry.view<BoxCollider3DComponent>().empty()
			|| !registry.view<SphereCollider3DComponent>().empty()
			|| !registry.view<CapsuleCollider3DComponent>().empty()
			|| !registry.view<MeshCollider3DComponent>().empty()
			|| !registry.view<CharacterController3DComponent>().empty();
	}

	PhysicsWorld3D* PhysicsSystem3D::GetWorld(Scene& scene, bool create) {
		if (!EngineModules::IsActive(EngineModule::Physics3D)) return nullptr;
		if (!Application::GetIsPlaying()) return nullptr;
		if (!m_World && create && HasPhysicsComponents(scene)) {
			m_World = std::make_unique<PhysicsWorld3D>(scene.IsDetached() ? PhysicsSimulation3D::Own : PhysicsSimulation3D::Common);
		}
		return m_World.get();
	}

	PhysicsWorld3D* PhysicsSystem3D::FindWorld(Scene& scene, bool create) {
		PhysicsSystem3D* system = scene.GetSystem<PhysicsSystem3D>();
		return system ? system->GetWorld(scene, create) : nullptr;
	}

	PhysicsWorld3D* PhysicsSystem3D::FindQueryWorld(Scene& scene) {
		PhysicsWorld3D* world = FindWorld(scene);
		if (world || scene.IsDetached()) return world;
		SceneManager::ForeachLoadedScene([&](Scene& loaded) {
			if (!world) world = FindWorld(loaded);
		});
		return world;
	}

	void PhysicsSystem3D::FixedUpdateLoadedScenes() {
		if (!EngineModules::IsActive(EngineModule::Physics3D) || !Application::GetIsPlaying()) return;
		FUNKE_PROFILE_SCOPE("Physics3D");
		// A contact callback may unload scenes (LoadScene Single): they stay alive until every event is out.
		std::vector<std::shared_ptr<Scene>> alive;
		std::vector<std::pair<PhysicsWorld3D*, Scene*>> worlds;
		for (const std::weak_ptr<Scene>& weakScene : SceneManager::GetLoadedScenes()) {
			std::shared_ptr<Scene> scene = weakScene.lock();
			PhysicsSystem3D* system = scene ? scene->GetSystem<PhysicsSystem3D>() : nullptr;
			if (!system) continue;
			if (!scene->IsLoaded() || scene->IsLifecycleSuspended() || !system->IsEnabled()) {
				// Its bodies would keep moving in the common simulation without their entities.
				system->m_World.reset();
				continue;
			}
			if (PhysicsWorld3D* world = system->GetWorld(*scene, true)) worlds.emplace_back(world, scene.get());
			alive.push_back(std::move(scene));
		}
		if (worlds.empty()) return;

		// Scripts may have moved entities in their fixed update; bodies follow the fresh matrices.
		for (const auto& [world, scene] : worlds) Transform3DHierarchySystem::Propagate(*scene);
		PhysicsWorld3D::SimulateTogether(worlds, Time::GetUnscaledFixedDeltaTime());
		worlds.front().first->DispatchContacts([](const Collision3D& collision, CollisionPhase3D phase) {
			ScriptSystem::DispatchCollision3D(collision, phase);
		});
	}

	void PhysicsSystem3D::OnPreRender(Scene&) {
		// Stopping play restores the edit scene; its bodies and velocities must not leak into the next run.
		if (m_World && !Application::GetIsPlaying()) {
			m_World.reset();
		}
	}

	void PhysicsInterpolationSystem3D::Update(Scene& scene) {
		if (PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(scene, false)) {
			world->Present(scene, Application::GetFixedStepAlpha());
		}
	}

	void PhysicsSystem3D::OnDestroy(Scene&) {
		m_World.reset();
	}

}

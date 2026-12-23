#pragma once
#include "Core/Export.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Scene/SceneSystem.hpp"

#include <memory>

namespace Funke {

	// Owns the scene's part of the 3D simulation in play mode: created on the first fixed step that finds a 3D physics
	// component, dropped again outside play mode. All loaded scenes share one simulation; a detached scene has its own.
	class FUNKE_API PhysicsSystem3D final : public SceneSystem {
	public:
		// One step for all loaded scenes, after each of them ran its own fixed update.
		static void FixedUpdateLoadedScenes();
		void OnPreRender(Scene& scene) override;
		void OnDestroy(Scene& scene) override;

		// Null outside play mode, or before the scene had any 3D physics component when create is false.
		PhysicsWorld3D* GetWorld(Scene& scene, bool create);

		// The scene's world via its PhysicsSystem3D; null when the scene has none.
		static PhysicsWorld3D* FindWorld(Scene& scene, bool create = true);

		// A world to query from scene: its own, else that of any loaded scene, since they share the simulation.
		static PhysicsWorld3D* FindQueryWorld(Scene& scene);

		static bool HasPhysicsComponents(Scene& scene);

	private:
		std::unique_ptr<PhysicsWorld3D> m_World;
	};

	// Blends interpolating bodies between their last two physics steps. Registered before the script
	// system so scripts (a follow camera) read the same smooth pose that gets rendered.
	class FUNKE_API PhysicsInterpolationSystem3D : public SceneSystem {
	public:
		void Update(Scene& scene) override;
	};

}

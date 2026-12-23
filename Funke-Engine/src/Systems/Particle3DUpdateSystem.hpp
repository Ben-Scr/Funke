#pragma once
#include "Scene/SceneSystem.hpp"
#include "Core/GraphicsSettings.hpp"

namespace Funke {
	// Ticks every ParticleSystem3DComponent with its Transform3D world matrix (identity without one).
	class Particle3DUpdateSystem : public SceneSystem {
	public:
		void Awake(Scene& scene) override;
		void Update(Scene& scene) override;
		// One update with an explicit step and quality: simulation, collisions, then sub-emitters.
		FUNKE_API static void Step(Scene& scene, float deltaTime, ParticleQualityLevel quality);
	};
}

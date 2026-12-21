#pragma once
#include "Core/Export.hpp"

#include <cstdint>

namespace Funke {

	// A mirror plane through the entity's Transform3D position, facing its up axis (+Y): each camera renders the scene
	// mirrored at it once per frame, and Mesh3D shaders with `// @reflection` read that image (sampleReflection).
	// The first enabled one of a scene is used.
	struct FUNKE_API PlanarReflectionComponent {
		// Reflection image size relative to the camera viewport.
		float ResolutionScale = 0.5f;
		// World units below the plane that are still drawn, so geometry dipping under moving waves keeps its reflection.
		float ClipOffset = 0.05f;
		// Physics layers drawn into the reflection; an entity without a Physics Layer component is on layer 1.
		uint64_t LayerMask = ~uint64_t(0);
		bool IncludeParticles = true;

		static constexpr float MinResolutionScale = 0.1f;
		static constexpr float MaxResolutionScale = 1.0f;
	};

}

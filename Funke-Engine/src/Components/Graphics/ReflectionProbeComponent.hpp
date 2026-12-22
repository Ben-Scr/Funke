#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <glm/vec3.hpp>

namespace Funke {

	// Captures its surroundings from the entity's Transform3D position into a cube map; lit surfaces inside its box (which
	// turns with the entity) reflect that instead of the camera's environment, sky or flat ambient light.
	struct FUNKE_API ReflectionProbeComponent {
		// Full size of the box in world units.
		glm::vec3 BoxSize{ 10.0f };
		// The box's centre relative to the entity, along its axes: capture near the floor of a tall hall.
		glm::vec3 BoxOffset{ 0.0f };
		// World units from the box walls inwards over which the probe fades in.
		float BlendDistance = 1.0f;
		float Intensity = 1.0f;
		// Where boxes overlap, the higher priority covers the lower one; equal ones: the smaller box.
		int Priority = 0;
		// Seconds between captures; 0 = once, when the probe is first seen, moved, or asked to by script.
		float RefreshInterval = 0.0f;
		// Reflections hit the box walls instead of infinity, so they line up with the walls of a room of that size.
		bool BoxProjection = true;
		// Physics layers drawn into the capture; an entity without a Physics Layer component is on layer 1.
		uint64_t LayerMask = ~uint64_t(0);
		// Not saved: a change asks for a new capture.
		uint32_t CaptureRequest = 0;
	};

}

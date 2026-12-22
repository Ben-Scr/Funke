#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <glm/vec3.hpp>

namespace Funke {

	// A box of light probes around the entity: each captures the light arriving there from every direction, so lit
	// surfaces inside take their sky and bounced light from the nearest probes instead of the camera's environment or sky.
	struct FUNKE_API LightProbeVolumeComponent {
		// Full size of the box in world units; turns and scales with the entity.
		glm::vec3 BoxSize{ 20.0f, 8.0f, 20.0f };
		// World units between probes, which sit in the middle of their cells. Grows until the box fits the probe budget.
		float ProbeSpacing = 2.0f;
		// World units beyond the box walls over which the volume fades out.
		float BlendDistance = 1.0f;
		float Intensity = 1.0f;
		// How far the probes see geometry; everything beyond counts as sky.
		float CaptureDistance = 50.0f;
		// Seconds between updates of the whole box; 0 = until settled, then when moved or asked to by script.
		float RefreshInterval = 0.0f;
		// Probes captured per frame by a repeated update.
		int ProbesPerFrame = 2;
		// Where boxes overlap, the higher priority covers the lower one; equal ones: the smaller box.
		int Priority = 0;
		// Physics layers drawn into the capture; an entity without a Physics Layer component is on layer 1.
		uint64_t LayerMask = ~uint64_t(0);
		// Not saved: a change asks for a new capture.
		uint32_t CaptureRequest = 0;
	};

}

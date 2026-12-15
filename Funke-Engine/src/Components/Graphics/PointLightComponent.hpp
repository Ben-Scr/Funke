#pragma once
#include "Core/Export.hpp"
#include "Collections/Color.hpp"

namespace Funke {

	// Omnidirectional light at the entity's Transform3D position; inverse-square falloff that reaches zero at Range.
	struct FUNKE_API PointLightComponent {
		Funke::Color Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float Intensity = 4.0f;
		float Range = 10.0f;    // world units
		// Opt-in: takes six tiles of the view's local shadow budget (Lighting3D::k_LocalShadowTileBudget).
		bool CastShadows = false;
		// Scales the automatic depth and normal offsets: raise against acne, lower against detached shadows.
		float ShadowBias = 1.0f;
		// Casters closer to the light than this (world units) cast no shadow.
		float ShadowNearPlane = 0.1f;
	};

}

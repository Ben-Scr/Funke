#pragma once
#include "Core/Export.hpp"
#include "Collections/Color.hpp"

namespace Funke {

	// Cone light along the entity's Transform3D forward (-Z); same falloff as PointLight plus a soft cone edge.
	struct FUNKE_API SpotLightComponent {
		Funke::Color Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float Intensity = 6.0f;
		float Range = 15.0f;          // world units
		float InnerAngle = 20.0f;     // half angle in degrees, full intensity inside
		float OuterAngle = 30.0f;     // half angle in degrees, zero outside
		// Opt-in: takes one tile of the view's local shadow budget (Lighting3D::k_LocalShadowTileBudget).
		bool CastShadows = false;
		// Scales the automatic depth and normal offsets: raise against acne, lower against detached shadows.
		float ShadowBias = 1.0f;
		// Casters closer to the light than this (world units) cast no shadow.
		float ShadowNearPlane = 0.1f;
	};

}

#pragma once
#include <cstdint>

namespace Funke {
	// Lighting paths the "mesh" WGSL and the Mesh3D template can leave out. A frame's pipelines are compiled without the
	// paths it cannot reach: on mobile GPUs even a skipped branch costs registers, and with them threads.
	enum MeshFeature : uint32_t {
		MeshFeature_SunShadow = 1u << 0,
		MeshFeature_SoftShadow = 1u << 1,
		MeshFeature_Cascades = 1u << 2,
		MeshFeature_LocalLights = 1u << 3,
		MeshFeature_LocalShadows = 1u << 4,
		MeshFeature_Environment = 1u << 5,
		MeshFeature_LightVolumes = 1u << 6,
		MeshFeature_ReflectionProbes = 1u << 7,
		MeshFeature_AmbientOcclusion = 1u << 8,
		MeshFeature_IndirectDiffuse = 1u << 9,
		MeshFeature_Fog = 1u << 10,
		MeshFeature_All = 0xffffffffu,
	};
}

// Every use keeps its run-time test, so a feature that is compiled in but off draws the same.
#define FUNKE_MESH_FEATURES_WGSL R"WGSL(
override fnk_features: u32 = 0xffffffffu;
override fnk_hasSunShadow: bool = (fnk_features & 1u) != 0u;
override fnk_hasSoftShadow: bool = (fnk_features & 2u) != 0u;
override fnk_hasCascades: bool = (fnk_features & 4u) != 0u;
override fnk_hasLocalLights: bool = (fnk_features & 8u) != 0u;
override fnk_hasLocalShadows: bool = (fnk_features & 16u) != 0u;
override fnk_hasEnvironment: bool = (fnk_features & 32u) != 0u;
override fnk_hasLightVolumes: bool = (fnk_features & 64u) != 0u;
override fnk_hasReflectionProbes: bool = (fnk_features & 128u) != 0u;
override fnk_hasAmbientOcclusion: bool = (fnk_features & 256u) != 0u;
override fnk_hasIndirectDiffuse: bool = (fnk_features & 512u) != 0u;
override fnk_hasFog: bool = (fnk_features & 1024u) != 0u;
)WGSL"

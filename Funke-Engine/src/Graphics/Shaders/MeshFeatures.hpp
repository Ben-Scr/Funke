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
// One override and constant bits: Safari 26 evaluates override defaults in hash order, so an override whose default reads
// another one makes the whole pipeline invalid there.
#define FUNKE_MESH_FEATURES_WGSL R"WGSL(
override fnk_features: u32 = 0xffffffffu;
const FNK_HAS_SUN_SHADOW: u32 = 1u;
const FNK_HAS_SOFT_SHADOW: u32 = 2u;
const FNK_HAS_CASCADES: u32 = 4u;
const FNK_HAS_LOCAL_LIGHTS: u32 = 8u;
const FNK_HAS_LOCAL_SHADOWS: u32 = 16u;
const FNK_HAS_ENVIRONMENT: u32 = 32u;
const FNK_HAS_LIGHT_VOLUMES: u32 = 64u;
const FNK_HAS_REFLECTION_PROBES: u32 = 128u;
const FNK_HAS_AMBIENT_OCCLUSION: u32 = 256u;
const FNK_HAS_INDIRECT_DIFFUSE: u32 = 512u;
const FNK_HAS_FOG: u32 = 1024u;
)WGSL"

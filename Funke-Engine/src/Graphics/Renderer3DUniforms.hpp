#pragma once

#include "Graphics/Lighting3D.hpp"
#include <array>
#include <cstddef>

namespace Funke::Renderer3DDetail {
	struct FrameUniforms {
		glm::mat4 ViewProjection;
		glm::mat4 LightViewProjection;
		glm::vec4 CameraPosition;   // w = exposure
		glm::vec4 Ambient;          // w = sky ambient strength
		glm::vec4 SkyTop;
		glm::vec4 SkyHorizon;
		glm::vec4 SkyGround;
		glm::vec4 Params;
		glm::vec4 ShadowParams;
		glm::vec4 FogColor;         // linear rgb, w = 1 when fog is on
		glm::vec4 FogParams;        // x = start, y = end, z = soft shadow quality
		glm::vec4 WorldOrigin;
		glm::vec4 RelativeCameraPosition;
		// Shadow cascades of the main light: camera-relative world -> atlas clip, atlas uv bounds, and
		// x = depth bias, y = normal offset, z = far distance from the camera,
		// w = penumbra in texels per unit of map depth (0 = fixed filter).
		std::array<glm::mat4, Lighting3D::k_MaxShadowCascades> ShadowMatrices;
		std::array<glm::vec4, Lighting3D::k_MaxShadowCascades> CascadeRects;
		std::array<glm::vec4, Lighting3D::k_MaxShadowCascades> CascadeParams;
		// Screen-space ambient occlusion (Renderer3DAmbientOcclusion.cpp): x = 1 when the AO texture (group 0
		// binding 6) holds this view, yzw = camera forward; viewport: xy = origin in target pixels, zw = 1 / size.
		// Forward and viewport are also set when only indirect diffuse light runs the prepass.
		glm::vec4 AmbientOcclusion{ 0.0f };
		glm::vec4 AmbientOcclusionViewport{ 0.0f };
		// Screen-space indirect diffuse light (Renderer3DIndirect.cpp): x = 1 when the texture of group 0 binding 11
		// holds this view.
		glm::vec4 IndirectDiffuse{ 0.0f };
	};
	static_assert(sizeof(FrameUniforms) == 736);

	struct GpuLight {
		glm::vec4 PositionRange;
		glm::vec4 DirectionType;
		glm::vec4 Radiance;
		glm::vec4 Spot;
	};
	using LightUniforms = std::array<GpuLight, Lighting3D::k_MaxLights>;
	static_assert(sizeof(LightUniforms) == 64 * Lighting3D::k_MaxLights);

	// Group 0 binding 4 of the "mesh" WGSL and the Mesh3D prelude: one entry per tile of the point/spot shadow atlas.
	// A shadowed light's GpuLight::Spot.z holds its first tile (point lights use six in face order), else -1.
	constexpr size_t k_LocalShadowTiles = static_cast<size_t>(Lighting3D::k_LocalShadowTileBudget);
	struct LocalShadowUniforms {
		std::array<glm::mat4, k_LocalShadowTiles> Matrices;  // camera-relative world -> local atlas clip
		std::array<glm::vec4, k_LocalShadowTiles> Rects;     // atlas uv bounds: min.xy, max.xy
		std::array<glm::vec4, k_LocalShadowTiles> Params;    // x = texel size per unit of distance, y = depth bias, z = normal offset (texels)
		glm::vec4 Atlas;                                     // xy = atlas texel size in uv
	};
	static_assert(sizeof(LocalShadowUniforms) == 784);

	// Group 0 binding 10 of the "mesh" WGSL and the Mesh3D prelude (Renderer3DEnvironment.cpp).
	// Local reflection probes of the view (Renderer3DReflectionProbes.cpp), lowest priority first.
	constexpr size_t k_MaxReflectionProbes = 8;
	struct GpuReflectionProbe {
		std::array<glm::vec4, 3> ToLocal{};  // rows: camera-relative world -> box space (world units)
		glm::vec4 Box{ 0.0f };               // xyz = half size, w = blend distance
		glm::vec4 Capture{ 0.0f };           // xyz = capture point in box space
		glm::vec4 Params{ 0.0f };            // x = cube index, y = intensity, z = 1 with box projection, w = last mip
	};
	struct EnvironmentUniforms {
		glm::vec4 Params{ 0.0f };                    // x = 1 when on, y = intensity, z = last specular mip, w = local probes
		glm::vec4 Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };  // xy = cos, sin of the turn around +Y applied to lookups
		std::array<GpuReflectionProbe, k_MaxReflectionProbes> Probes{};
	};
	static_assert(sizeof(EnvironmentUniforms) == 32 + 96 * k_MaxReflectionProbes);

	// Group 0 binding 13 (Shaders/LightProbeVolume.hpp): this view's light probe volumes, lowest priority first, then the
	// probes of every volume. A uniform buffer: custom Mesh3D shaders may use all storage buffers and textures of a stage.
	// D3D binds it as a storage buffer from an extra slot (WebGPUBackend::UsesStorageLightVolumes).
	constexpr size_t k_MaxLightVolumes = 4;
	constexpr uint32_t k_MaxLightProbes = 1000;
	constexpr uint32_t k_LightProbeWords = 16;
	struct GpuLightVolume {
		std::array<glm::vec4, 3> ToLocal{};  // rows: camera-relative world -> box space (world units)
		glm::vec4 Grid{ 0.0f };              // xyz = probe counts, w = first probe
		glm::vec4 Box{ 0.0f };               // xyz = half size, w = blend distance
		glm::vec4 Params{ 0.0f };            // x = intensity
	};
	struct LightVolumeHeader {
		glm::vec4 Info{ 0.0f };              // x = volume count, y = 1 while probes are captured
		std::array<GpuLightVolume, k_MaxLightVolumes> Volumes{};
	};
	static_assert(sizeof(LightVolumeHeader) == 400);
	constexpr uint64_t k_LightVolumeBufferSize = sizeof(LightVolumeHeader) + uint64_t(k_MaxLightProbes) * k_LightProbeWords * 4;
	static_assert(k_LightVolumeBufferSize <= 65536);  // the guaranteed uniform binding size
} // namespace Funke::Renderer3DDetail

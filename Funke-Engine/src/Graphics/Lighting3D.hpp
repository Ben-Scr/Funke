#pragma once
#include "Core/Export.hpp"
#include "Collections/Color.hpp"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

// CPU side of the forward 3D lighting model. The "mesh" WGSL mirrors these formulas; tests pin them down.
namespace Funke::Lighting3D {

	// Hard cap of the per-frame light buffer; GraphicsSettings::MaxLights is clamped to it.
	inline constexpr int k_MaxLights = 64;

	enum class LightType : uint8_t {
		Directional = 0,
		Point = 1,
		Spot = 2
	};

	struct LightCandidate {
		LightType Type = LightType::Directional;
		glm::vec3 Position{ 0.0f };
		// Direction the light travels (world space, normalized).
		glm::vec3 Direction{ 0.0f, -1.0f, 0.0f };
		// Linear RGB already multiplied by intensity.
		glm::vec3 Radiance{ 1.0f };
		float Range = 10.0f;
		float CosInner = 1.0f;
		float CosOuter = 0.0f;
		bool CastsShadows = false;
		// Directional shadows only: apparent diameter in degrees; 0 = hard edges.
		float AngularSize = 0.0f;
		// Point/spot shadows only: scale of the automatic depth and normal offsets, and the light's near plane.
		float ShadowBias = 1.0f;
		float ShadowNearPlane = 0.1f;
	};

	// Directional lights first (in input order), then point/spot lights by how close their range sphere is to
	// the camera. Lights with no radiance or no range are dropped. Returns at most min(maxLights, k_MaxLights).
	FUNKE_API std::vector<LightCandidate> SelectLights(const std::vector<LightCandidate>& candidates,
		const glm::vec3& cameraPosition, int maxLights);

	// Inverse-square falloff windowed to reach exactly 0 at `range` (UE4/Frostbite form); 1 at distance 0.
	FUNKE_API float PointAttenuation(float distance, float range);

	// Smooth cone mask: 1 inside the inner angle, 0 outside the outer angle (cosines of the half angles).
	FUNKE_API float SpotConeFactor(float cosAngleToAxis, float cosInner, float cosOuter);

	// Half angles in degrees -> cosines, keeping outer >= inner and both inside (0, 90).
	FUNKE_API void SpotAnglesToCosines(float innerDegrees, float outerDegrees, float& outCosInner, float& outCosOuter);

	// Authoring colors are sRGB; lighting runs in linear space.
	FUNKE_API float SrgbToLinear(float value);
	FUNKE_API glm::vec3 SrgbToLinear(const Color& color);

	// Orthographic light matrix covering the camera frustum slice [near, shadowDistance], snapped to whole
	// shadow-map texels so the shadow does not shimmer while the camera moves. outTexelWorldSize receives the
	// world size of one texel, outDepthRange the light-space depth span (both feed the shader's biases).
	FUNKE_API glm::mat4 ComputeDirectionalShadowMatrix(const glm::mat4& cameraView, const glm::mat4& cameraProjection,
		const glm::vec3& lightDirection, float shadowDistance, uint32_t resolution,
		float* outTexelWorldSize = nullptr, float* outDepthRange = nullptr);

	// Cascaded shadow maps for the main directional light. Cascade i covers every visible point up to its far
	// distance from the camera, so a point is always inside the cascade its distance selects and inside the next
	// one. The "mesh" WGSL and the custom-shader preludes mirror SelectShadowCascade.
	inline constexpr int k_MaxShadowCascades = 4;
	// The last tenth of a cascade's reach blends linearly into the next cascade.
	inline constexpr float k_CascadeBlendFraction = 0.1f;

	// Far distance of each cascade as a share of the shadow distance: 1 | 0.25, 1 | 0.1, 0.3, 1 |
	// 0.067, 0.2, 0.467, 1. Unused entries are 1. count is clamped to [1, k_MaxShadowCascades].
	FUNKE_API std::array<float, k_MaxShadowCascades> GetCascadeSplitFractions(int count);

	struct ShadowCascade {
		// Camera-relative world -> light clip space of this cascade's own map.
		glm::mat4 ViewProjection{ 1.0f };
		// Distance from the camera where the cascade ends.
		float FarDistance = 0.0f;
		float TexelWorldSize = 0.0f;
		float DepthRange = 1.0f;
	};

	struct ShadowCascadeSet {
		int Count = 0;
		std::array<ShadowCascade, k_MaxShadowCascades> Cascades;
	};

	// Every cascade is a texel-snapped bounding sphere of the camera frustum from the near plane to its far
	// distance. The texel grid is snapped in absolute world space (cameraView is relative to worldOrigin), so it
	// stays put when the render origin moves. All cascades start at the same plane towards the light: a caster
	// that reaches the farthest cascade also reaches the nearer ones. One cascade equals
	// ComputeDirectionalShadowMatrix.
	FUNKE_API ShadowCascadeSet ComputeShadowCascades(const glm::mat4& cameraView, const glm::mat4& cameraProjection,
		const glm::vec3& lightDirection, float shadowDistance, int cascadeCount, uint32_t tileResolution,
		const glm::dvec3& worldOrigin = glm::dvec3(0.0));

	// Where a caster can be whose shadow one cascade shows in the camera's view: the part of the view the cascade covers,
	// extended towards the light. Boxes outside the light's own frustum are not rejected here.
	struct ShadowCasterRegion {
		// Outward plane normals; a box beyond any plane casts no visible shadow. Count 0 accepts everything.
		std::array<glm::vec4, 14> Planes;
		int Count = 0;

		bool Contains(const glm::vec3& center, const glm::vec3& extent) const {
			for (int i = 0; i < Count; ++i) {
				const glm::vec4& plane = Planes[static_cast<size_t>(i)];
				const float nearest = glm::dot(glm::vec3(plane), center) - glm::dot(glm::abs(glm::vec3(plane)), extent);
				if (nearest > plane.w) return false;
			}
			return true;
		}
	};

	// filterRadius: farthest world distance, across the light, at which the shadow filter still reads the map.
	// The arguments before it are those of ComputeShadowCascades.
	FUNKE_API ShadowCasterRegion ComputeShadowCasterRegion(const glm::mat4& cameraView, const glm::mat4& cameraProjection,
		const glm::vec3& lightDirection, const ShadowCascadeSet& cascades, int cascade, float filterRadius);

	// All cascades share one depth texture. One cascade uses the whole map of the shadow quality; two sit side by
	// side and three or four in a 2x2 grid, each at half that resolution, so cascades never need more memory
	// than the single map.
	struct ShadowAtlasLayout {
		uint32_t Width = 0;
		uint32_t Height = 0;
		uint32_t TileSize = 0;
		int Columns = 1;
		int Rows = 1;
	};
	FUNKE_API ShadowAtlasLayout GetShadowAtlasLayout(uint32_t qualityResolution, int cascadeCount);
	// Texel origin of a cascade's tile (x, y from the top-left corner).
	FUNKE_API glm::uvec2 GetShadowAtlasTileOrigin(const ShadowAtlasLayout& layout, int cascade);
	// Cascade matrix whose clip xy lands in the cascade's atlas tile (uv = ndc * 0.5 + 0.5, v flipped).
	FUNKE_API glm::mat4 ToShadowAtlasMatrix(const glm::mat4& cascadeViewProjection, const ShadowAtlasLayout& layout, int cascade);
	// Atlas uv bounds of a tile, half a texel inside it so filtering never reads the neighbor: min.xy, max.xy.
	FUNKE_API glm::vec4 GetShadowAtlasTileRect(const ShadowAtlasLayout& layout, int cascade);

	struct ShadowCascadeSelection {
		int Cascade = 0;
		// Second cascade to sample, or -1.
		int Next = -1;
		// Weight of Next.
		float Blend = 0.0f;
	};
	FUNKE_API ShadowCascadeSelection SelectShadowCascade(float cameraDistance,
		const std::array<float, k_MaxShadowCascades>& farDistances, int count);

	// Point and spot light shadows share one local shadow atlas per view, separate from the cascade atlas. A spot
	// light takes one tile (a perspective map), a point light six (cube faces +X, -X, +Y, -Y, +Z, -Z). The budget
	// fits one point light and two spot lights. The "mesh" WGSL and the Mesh3D prelude mirror the lookup.
	inline constexpr int k_LocalShadowTileBudget = 8;
	inline constexpr int k_PointShadowFaces = 6;
	inline constexpr int k_LocalShadowAtlasColumns = 4;
	// Highest spot cone a shadow map covers (half angle in degrees); wider cones get shadows only inside it.
	inline constexpr float k_MaxSpotShadowHalfAngle = 80.0f;

	// 4 x 2 tiles of a quarter of the shadow quality's resolution (Low 256, Medium 512, High 1024 per tile), shrunk
	// until the atlas fits maxTextureDimension. TileSize 0 when qualityResolution is 0 (shadows off).
	FUNKE_API ShadowAtlasLayout GetLocalShadowAtlasLayout(uint32_t qualityResolution, uint32_t maxTextureDimension);

	struct LocalShadowAssignment {
		// Index into the selected light list.
		int Light = -1;
		int FirstTile = 0;
		int TileCount = 0;
	};

	struct LocalShadowBudget {
		std::vector<LocalShadowAssignment> Assigned;
		int TilesUsed = 0;
		// Shadow-casting point/spot lights that wanted a map, and those left without one.
		int Requested = 0;
		int Dropped = 0;
	};

	// Walks the selected lights in their order (directional first, then nearest range sphere first) and gives each
	// shadow-casting point/spot light its tiles while they fit. A light that does not fit is dropped; a later spot
	// light can still take a remaining tile. Same input, same result.
	FUNKE_API LocalShadowBudget AllocateLocalShadows(const std::vector<LightCandidate>& selected,
		int tileBudget = k_LocalShadowTileBudget);

	struct LocalShadowView {
		glm::mat4 ViewProjection{ 1.0f };
		// World size of one texel at one world unit from the light; grows linearly with distance.
		float TexelSizePerDistance = 0.0f;
	};

	// Perspective map along the spot's direction covering its outer cone (capped at k_MaxSpotShadowHalfAngle) plus a
	// border of two texels for the filter, from the near plane to the range.
	FUNKE_API LocalShadowView ComputeSpotShadowView(const glm::vec3& position, const glm::vec3& direction,
		float cosOuter, float nearPlane, float range, uint32_t tileSize);
	// One face of a point light's cube; the field of view is a little over 90 degrees for the same filter border.
	FUNKE_API LocalShadowView ComputePointShadowView(const glm::vec3& position, int face, float nearPlane,
		float range, uint32_t tileSize);
	// Cube face that holds a point seen from the light (fromLight = point - light position). The shaders pass the
	// bias-offset receiver, so the offsets never push a lookup past the face border.
	FUNKE_API int SelectPointShadowFace(const glm::vec3& fromLight);
	// Near plane actually used: at least 0.01 and at most half the range.
	FUNKE_API float ClampShadowNearPlane(float nearPlane, float range);

}

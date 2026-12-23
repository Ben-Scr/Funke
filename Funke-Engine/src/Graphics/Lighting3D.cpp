#include "pch.hpp"
#include "Graphics/Lighting3D.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace Funke::Lighting3D {

	std::vector<LightCandidate> SelectLights(const std::vector<LightCandidate>& candidates,
		const glm::vec3& cameraPosition, int maxLights) {
		const size_t limit = static_cast<size_t>(std::clamp(maxLights, 0, k_MaxLights));
		std::vector<LightCandidate> selected;
		if (limit == 0) return selected;
		selected.reserve(std::min(limit, candidates.size()));

		auto contributes = [](const LightCandidate& light) {
			const float peak = std::max({ light.Radiance.x, light.Radiance.y, light.Radiance.z });
			return peak > 0.0f && (light.Type == LightType::Directional || light.Range > 0.0f);
		};

		for (const LightCandidate& light : candidates) {
			if (light.Type == LightType::Directional && contributes(light)) {
				selected.push_back(light);
				if (selected.size() == limit) return selected;
			}
		}

		struct RankedLight {
			const LightCandidate* Value;
			float Distance;
		};
		auto nearer = [](const RankedLight& a, const RankedLight& b) {
			if (a.Distance != b.Distance) return a.Distance < b.Distance;
			return a.Value < b.Value;
		};
		std::array<RankedLight, k_MaxLights> local;
		const size_t localLimit = limit - selected.size();
		size_t localCount = 0;
		for (const LightCandidate& light : candidates) {
			if (light.Type == LightType::Directional || !contributes(light)) continue;
			// Rank each range sphere once; the heap keeps only lights that can reach the GPU.
			const RankedLight ranked{ &light, glm::length(light.Position - cameraPosition) - light.Range };
			if (localCount < localLimit) {
				local[localCount++] = ranked;
				if (localCount == localLimit) std::make_heap(local.begin(), local.begin() + localCount, nearer);
			}
			else if (nearer(ranked, local.front())) {
				std::pop_heap(local.begin(), local.begin() + localCount, nearer);
				local[localCount - 1] = ranked;
				std::push_heap(local.begin(), local.begin() + localCount, nearer);
			}
		}
		std::sort(local.begin(), local.begin() + localCount, nearer);
		for (size_t i = 0; i < localCount; ++i) {
			selected.push_back(*local[i].Value);
		}
		return selected;
	}

	float PointAttenuation(float distance, float range) {
		if (range <= 0.0f || distance >= range) return 0.0f;
		const float ratio = distance / range;
		const float ratio4 = ratio * ratio * ratio * ratio;
		const float window = std::clamp(1.0f - ratio4, 0.0f, 1.0f);
		return (window * window) / (distance * distance + 1.0f);
	}

	float SpotConeFactor(float cosAngleToAxis, float cosInner, float cosOuter) {
		const float span = std::max(cosInner - cosOuter, 1e-4f);
		const float t = std::clamp((cosAngleToAxis - cosOuter) / span, 0.0f, 1.0f);
		return t * t;
	}

	void SpotAnglesToCosines(float innerDegrees, float outerDegrees, float& outCosInner, float& outCosOuter) {
		const float outer = std::clamp(outerDegrees, 0.1f, 89.9f);
		const float inner = std::clamp(innerDegrees, 0.0f, outer);
		outCosInner = std::cos(glm::radians(inner));
		outCosOuter = std::cos(glm::radians(outer));
	}

	float SrgbToLinear(float value) {
		if (value <= 0.04045f) return value / 12.92f;
		return std::pow((value + 0.055f) / 1.055f, 2.4f);
	}

	glm::vec3 SrgbToLinear(const Color& color) {
		return { SrgbToLinear(color.r), SrgbToLinear(color.g), SrgbToLinear(color.b) };
	}

	namespace {
		// Bounding spheres of the camera frustum from the near plane to a view depth. Fitted in view space, so
		// their size depends on the projection alone and the texel grid never changes with the camera pose.
		struct FrustumSlices {
			glm::vec3 Near[4];
			glm::vec3 Far[4];
			float NearDepth = 0.0f;
			float FarDepth = 1.0f;

			explicit FrustumSlices(const glm::mat4& projection) {
				const glm::mat4 inverseProjection = glm::inverse(projection);
				auto unproject = [&](float x, float y, float z) {
					const glm::vec4 p = inverseProjection * glm::vec4(x, y, z, 1.0f);
					return glm::vec3(p) / p.w;
				};
				NearDepth = -unproject(0.0f, 0.0f, 0.0f).z;
				FarDepth = -unproject(0.0f, 0.0f, 1.0f).z;
				int count = 0;
				for (float y : { -1.0f, 1.0f }) {
					for (float x : { -1.0f, 1.0f }) {
						Near[count] = unproject(x, y, 0.0f);
						Far[count++] = unproject(x, y, 1.0f);
					}
				}
			}

			void Fit(float distance, glm::vec3& outViewCenter, float& outRadius) const {
				// View-space depth is linear along each frustum edge for both projections, so the slice is a lerp.
				const float sliceDepth = std::clamp(distance, NearDepth + 0.01f, std::max(FarDepth, NearDepth + 0.01f));
				const float t = (sliceDepth - NearDepth) / std::max(FarDepth - NearDepth, 1e-4f);
				glm::vec3 corners[8];
				for (int i = 0; i < 4; ++i) {
					corners[i * 2] = Near[i];
					corners[i * 2 + 1] = glm::mix(Near[i], Far[i], t);
				}
				glm::vec3 center(0.0f);
				for (const glm::vec3& corner : corners) center += corner;
				center /= 8.0f;
				float radius = 0.0f;
				for (const glm::vec3& corner : corners) radius = std::max(radius, glm::length(corner - center));
				// Quantized so the projection size, and with it the texel grid, only changes on large FOV/aspect edits.
				outRadius = std::max(std::ceil(radius * 4.0f) / 4.0f, 0.5f);
				outViewCenter = center;
			}
		};
	}

	std::array<float, k_MaxShadowCascades> GetCascadeSplitFractions(int count) {
		switch (std::clamp(count, 1, k_MaxShadowCascades)) {
			case 2: return { 0.25f, 1.0f, 1.0f, 1.0f };
			case 3: return { 0.1f, 0.3f, 1.0f, 1.0f };
			case 4: return { 0.067f, 0.2f, 0.467f, 1.0f };
			default: return { 1.0f, 1.0f, 1.0f, 1.0f };
		}
	}

	ShadowCascadeSet ComputeShadowCascades(const glm::mat4& cameraView, const glm::mat4& cameraProjection,
		const glm::vec3& lightDirection, float shadowDistance, int cascadeCount, uint32_t tileResolution,
		const glm::dvec3& worldOrigin) {
		ShadowCascadeSet set;
		set.Count = std::clamp(cascadeCount, 1, k_MaxShadowCascades);
		const std::array<float, k_MaxShadowCascades> fractions = GetCascadeSplitFractions(set.Count);
		const FrustumSlices slices(cameraProjection);
		const glm::mat4 inverseView = glm::inverse(cameraView);

		const glm::vec3 direction = glm::length(lightDirection) > 1e-6f ? glm::normalize(lightDirection) : glm::vec3(0.0f, -1.0f, 0.0f);
		const glm::vec3 up = std::abs(direction.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
		const glm::dmat3 rotation(glm::mat3(glm::lookAtRH(glm::vec3(0.0f), direction, up)));
		const glm::dmat3 inverseRotation = glm::transpose(rotation);

		// Plane towards the light where every cascade starts; set by the farthest cascade, which is fitted first.
		float casterPlane = 0.0f;
		for (int i = set.Count - 1; i >= 0; --i) {
			ShadowCascade& cascade = set.Cascades[static_cast<size_t>(i)];
			cascade.FarDistance = shadowDistance * fractions[static_cast<size_t>(i)];
			glm::vec3 viewCenter;
			float radius;
			slices.Fit(cascade.FarDistance, viewCenter, radius);
			const glm::vec3 center = glm::vec3(inverseView * glm::vec4(viewCenter, 1.0f));

			const float texel = (2.0f * radius) / static_cast<float>(std::max(tileResolution, 1u));
			glm::dvec3 lightSpaceCenter = rotation * (glm::dvec3(center) + worldOrigin);
			lightSpaceCenter.x = std::floor(lightSpaceCenter.x / texel) * texel;
			lightSpaceCenter.y = std::floor(lightSpaceCenter.y / texel) * texel;
			const glm::vec3 snappedCenter = glm::vec3(inverseRotation * lightSpaceCenter - worldOrigin);

			// Casters up to two radii beyond the slice (towards the light) still land in the map.
			float eyeDistance = radius * 3.0f;
			const float along = glm::dot(snappedCenter, direction);
			if (i == set.Count - 1) casterPlane = along - eyeDistance;
			else eyeDistance = std::max(eyeDistance, along - casterPlane);
			const glm::vec3 eye = snappedCenter - direction * eyeDistance;
			const glm::mat4 lightView = glm::lookAtRH(eye, snappedCenter, up);
			cascade.DepthRange = eyeDistance + radius;
			cascade.TexelWorldSize = texel;
			cascade.ViewProjection = glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, cascade.DepthRange) * lightView;
		}
		return set;
	}

	ShadowCasterRegion ComputeShadowCasterRegion(const glm::mat4& cameraView, const glm::mat4& cameraProjection,
		const glm::vec3& lightDirection, const ShadowCascadeSet& cascades, int cascade, float filterRadius) {
		ShadowCasterRegion region;
		if (cascade < 0 || cascade >= cascades.Count || glm::length(lightDirection) <= 1e-6f) return region;
		const FrustumSlices slices(cameraProjection);
		const glm::mat4 toWorld = glm::inverse(cameraView);
		const float depthSpan = std::max(slices.FarDepth - slices.NearDepth, 1e-4f);
		const float end = cascades.Cascades[static_cast<size_t>(cascade)].FarDistance;
		// Shaded points are picked by their distance from the camera, which is never less than their depth.
		const float farBlend = std::clamp((end - slices.NearDepth) / depthSpan, 0.0f, 1.0f);
		// Near corners first, then far ones.
		glm::vec3 corners[8];
		for (int i = 0; i < 4; ++i) {
			corners[i] = glm::vec3(toWorld * glm::vec4(slices.Near[i], 1.0f));
			corners[i + 4] = glm::vec3(toWorld * glm::vec4(glm::mix(slices.Near[i], slices.Far[i], farBlend), 1.0f));
		}
		glm::vec3 center(0.0f);
		for (const glm::vec3& corner : corners) center += corner / 8.0f;
		if (!std::isfinite(center.x + center.y + center.z)) return region;

		const glm::vec3 direction = glm::normalize(lightDirection);
		auto add = [&](const glm::vec3& normal, float margin) {
			float limit = -std::numeric_limits<float>::max();
			for (const glm::vec3& corner : corners) limit = std::max(limit, glm::dot(normal, corner));
			region.Planes[static_cast<size_t>(region.Count++)] = glm::vec4(normal, limit + margin);
		};
		// Sides of the view that the way to the light does not cross. On a slope the filter follows the surface, so
		// blockers up to 7 times its radius beyond the receiver count (softShadow clamps the slope to 0.15).
		static constexpr int k_Faces[6][3] = { { 0, 1, 2 }, { 4, 5, 6 }, { 0, 1, 4 }, { 2, 3, 6 }, { 0, 2, 4 }, { 1, 3, 5 } };
		for (const auto& face : k_Faces) {
			glm::vec3 normal = glm::cross(corners[face[1]] - corners[face[0]], corners[face[2]] - corners[face[0]]);
			const float length = glm::length(normal);
			if (length <= 1e-6f) continue;
			normal /= length;
			if (glm::dot(normal, corners[face[0]] - center) < 0.0f) normal = -normal;
			const float along = glm::dot(normal, direction);
			if (along >= 0.0f) add(normal, filterRadius * (1.0f + 7.0f * along));
		}
		// The outline of the view as the light sees it: the convex hull of the corners on a plane across the light.
		const glm::vec3 side = glm::normalize(glm::cross(direction, std::abs(direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0)));
		const glm::vec3 up = glm::cross(side, direction);
		std::array<glm::vec2, 8> points;
		for (size_t i = 0; i < 8; ++i) points[i] = { glm::dot(corners[i] - center, side), glm::dot(corners[i] - center, up) };
		std::sort(points.begin(), points.end(), [](const glm::vec2& a, const glm::vec2& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
		std::array<glm::vec2, 17> hull;
		size_t count = 0;
		auto chain = [&](const glm::vec2& point, size_t floor) {
			while (count >= floor + 2) {
				const glm::vec2 a = hull[count - 1] - hull[count - 2], b = point - hull[count - 1];
				if (a.x * b.y - a.y * b.x > 0.0f) break;
				--count;
			}
			hull[count++] = point;
		};
		for (size_t i = 0; i < 8; ++i) chain(points[i], 0);
		const size_t upper = count - 1;
		for (size_t i = 7; i-- > 0;) chain(points[i], upper);
		for (size_t i = 0; i + 1 < count; ++i) {
			const glm::vec2 edge = hull[i + 1] - hull[i];
			const float length = glm::length(edge);
			if (length <= 1e-5f || region.Count == static_cast<int>(region.Planes.size())) continue;
			add((side * edge.y - up * edge.x) / length, filterRadius);
		}
		return region;
	}

	glm::mat4 ComputeDirectionalShadowMatrix(const glm::mat4& cameraView, const glm::mat4& cameraProjection,
		const glm::vec3& lightDirection, float shadowDistance, uint32_t resolution,
		float* outTexelWorldSize, float* outDepthRange) {
		const ShadowCascade cascade = ComputeShadowCascades(cameraView, cameraProjection, lightDirection,
			shadowDistance, 1, resolution).Cascades[0];
		if (outTexelWorldSize) *outTexelWorldSize = cascade.TexelWorldSize;
		if (outDepthRange) *outDepthRange = cascade.DepthRange;
		return cascade.ViewProjection;
	}

	ShadowAtlasLayout GetShadowAtlasLayout(uint32_t qualityResolution, int cascadeCount) {
		const int count = std::clamp(cascadeCount, 1, k_MaxShadowCascades);
		ShadowAtlasLayout layout;
		layout.Columns = count > 1 ? 2 : 1;
		layout.Rows = count > 2 ? 2 : 1;
		layout.TileSize = count > 1 ? std::max(qualityResolution / 2u, 1u) : qualityResolution;
		layout.Width = layout.TileSize * static_cast<uint32_t>(layout.Columns);
		layout.Height = layout.TileSize * static_cast<uint32_t>(layout.Rows);
		return layout;
	}

	glm::uvec2 GetShadowAtlasTileOrigin(const ShadowAtlasLayout& layout, int cascade) {
		const int index = std::clamp(cascade, 0, layout.Columns * layout.Rows - 1);
		return { static_cast<uint32_t>(index % layout.Columns) * layout.TileSize,
			static_cast<uint32_t>(index / layout.Columns) * layout.TileSize };
	}

	glm::mat4 ToShadowAtlasMatrix(const glm::mat4& cascadeViewProjection, const ShadowAtlasLayout& layout, int cascade) {
		const glm::vec2 origin = glm::vec2(GetShadowAtlasTileOrigin(layout, cascade));
		const glm::vec2 size(static_cast<float>(layout.Width), static_cast<float>(layout.Height));
		const glm::vec2 scale = glm::vec2(static_cast<float>(layout.TileSize)) / size;
		const glm::vec2 min = origin / size;
		glm::mat4 tile(1.0f);
		tile[0][0] = scale.x;
		tile[1][1] = scale.y;
		tile[3][0] = 2.0f * min.x + scale.x - 1.0f;
		// v grows downwards while clip y grows upwards.
		tile[3][1] = 1.0f - 2.0f * min.y - scale.y;
		return tile * cascadeViewProjection;
	}

	glm::vec4 GetShadowAtlasTileRect(const ShadowAtlasLayout& layout, int cascade) {
		const glm::vec2 origin = glm::vec2(GetShadowAtlasTileOrigin(layout, cascade));
		const glm::vec2 size(static_cast<float>(std::max(layout.Width, 1u)), static_cast<float>(std::max(layout.Height, 1u)));
		const glm::vec2 min = (origin + 0.5f) / size;
		const glm::vec2 max = (origin + static_cast<float>(layout.TileSize) - 0.5f) / size;
		return { min, max };
	}

	ShadowCascadeSelection SelectShadowCascade(float cameraDistance,
		const std::array<float, k_MaxShadowCascades>& farDistances, int count) {
		count = std::clamp(count, 1, k_MaxShadowCascades);
		ShadowCascadeSelection selection;
		selection.Cascade = count - 1;
		for (int i = 0; i < count - 1; ++i) {
			if (cameraDistance < farDistances[static_cast<size_t>(i)]) {
				selection.Cascade = i;
				break;
			}
		}
		if (selection.Cascade < count - 1) {
			const float end = farDistances[static_cast<size_t>(selection.Cascade)];
			const float blend = std::clamp((cameraDistance - end * (1.0f - k_CascadeBlendFraction))
				/ std::max(end * k_CascadeBlendFraction, 1e-6f), 0.0f, 1.0f);
			if (blend > 0.0f) {
				selection.Next = selection.Cascade + 1;
				selection.Blend = blend;
			}
		}
		return selection;
	}

	ShadowAtlasLayout GetLocalShadowAtlasLayout(uint32_t qualityResolution, uint32_t maxTextureDimension) {
		ShadowAtlasLayout layout;
		layout.Columns = k_LocalShadowAtlasColumns;
		layout.Rows = (k_LocalShadowTileBudget + k_LocalShadowAtlasColumns - 1) / k_LocalShadowAtlasColumns;
		uint32_t tile = qualityResolution / 4u;
		const uint32_t limit = std::max(maxTextureDimension, 1u);
		while (tile > 1u && tile * static_cast<uint32_t>(layout.Columns) > limit) tile /= 2u;
		layout.TileSize = tile;
		layout.Width = tile * static_cast<uint32_t>(layout.Columns);
		layout.Height = tile * static_cast<uint32_t>(layout.Rows);
		return layout;
	}

	LocalShadowBudget AllocateLocalShadows(const std::vector<LightCandidate>& selected, int tileBudget) {
		LocalShadowBudget budget;
		const int limit = std::clamp(tileBudget, 0, k_LocalShadowTileBudget);
		for (size_t i = 0; i < selected.size(); ++i) {
			const LightCandidate& light = selected[i];
			if (light.Type == LightType::Directional || !light.CastsShadows) continue;
			++budget.Requested;
			const int tiles = light.Type == LightType::Point ? k_PointShadowFaces : 1;
			if (budget.TilesUsed + tiles > limit) {
				++budget.Dropped;
				continue;
			}
			budget.Assigned.push_back({ static_cast<int>(i), budget.TilesUsed, tiles });
			budget.TilesUsed += tiles;
		}
		return budget;
	}

	float ClampShadowNearPlane(float nearPlane, float range) {
		const float maxNear = std::max(range * 0.5f, 0.01f);
		return std::clamp(nearPlane, 0.01f, maxNear);
	}

	namespace {
		LocalShadowView MakeLocalShadowView(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up,
			float halfAngleTangent, float nearPlane, float range, uint32_t tileSize) {
			const float tiles = static_cast<float>(std::max(tileSize, 4u));
			// Two extra texels on each side keep the 3x3 filter inside the covered cone.
			const float tangent = halfAngleTangent * tiles / (tiles - 4.0f);
			const float zNear = ClampShadowNearPlane(nearPlane, range);
			const float zFar = std::max(range, zNear * 2.0f);
			LocalShadowView view;
			view.ViewProjection = glm::perspectiveRH_ZO(2.0f * std::atan(tangent), 1.0f, zNear, zFar)
				* glm::lookAtRH(position, position + forward, up);
			view.TexelSizePerDistance = 2.0f * tangent / tiles;
			return view;
		}
	}

	LocalShadowView ComputeSpotShadowView(const glm::vec3& position, const glm::vec3& direction,
		float cosOuter, float nearPlane, float range, uint32_t tileSize) {
		const glm::vec3 forward = glm::length(direction) > 1e-6f ? glm::normalize(direction) : glm::vec3(0.0f, 0.0f, -1.0f);
		const glm::vec3 up = std::abs(forward.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
		const float halfAngle = std::min(std::acos(std::clamp(cosOuter, -1.0f, 1.0f)), glm::radians(k_MaxSpotShadowHalfAngle));
		return MakeLocalShadowView(position, forward, up, std::tan(std::max(halfAngle, glm::radians(0.5f))), nearPlane, range, tileSize);
	}

	LocalShadowView ComputePointShadowView(const glm::vec3& position, int face, float nearPlane, float range, uint32_t tileSize) {
		static const glm::vec3 k_Forward[k_PointShadowFaces] = {
			{ 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
		static const glm::vec3 k_Up[k_PointShadowFaces] = {
			{ 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, 1, 0 }, { 0, 1, 0 } };
		const int index = std::clamp(face, 0, k_PointShadowFaces - 1);
		return MakeLocalShadowView(position, k_Forward[index], k_Up[index], 1.0f, nearPlane, range, tileSize);
	}

	int SelectPointShadowFace(const glm::vec3& fromLight) {
		const glm::vec3 a = glm::abs(fromLight);
		if (a.x >= a.y && a.x >= a.z) return fromLight.x >= 0.0f ? 0 : 1;
		if (a.y >= a.z) return fromLight.y >= 0.0f ? 2 : 3;
		return fromLight.z >= 0.0f ? 4 : 5;
	}

}

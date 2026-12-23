#pragma once

#include <glm/glm.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace Funke {
	struct FrustumPlanes { glm::vec4 Planes[6]; };

	inline FrustumPlanes ExtractFrustum(const glm::mat4& viewProjection) {
		const glm::mat4 m = glm::transpose(viewProjection);
		FrustumPlanes f;
		f.Planes[0] = m[3] + m[0];
		f.Planes[1] = m[3] - m[0];
		f.Planes[2] = m[3] + m[1];
		f.Planes[3] = m[3] - m[1];
		// Camera and shadow projections use WebGPU's zero-to-one clip depth.
		f.Planes[4] = m[2];
		f.Planes[5] = m[3] - m[2];
		return f;
	}

	inline bool IntersectsFrustum(const FrustumPlanes& frustum, const glm::vec3& center, const glm::vec3& extent) {
		for (const glm::vec4& plane : frustum.Planes) {
			const float distance = plane.x * center.x + plane.y * center.y + plane.z * center.z + plane.w;
			const float radius = std::abs(plane.x) * extent.x + std::abs(plane.y) * extent.y + std::abs(plane.z) * extent.z;
			if (distance < -radius) return false;
		}
		return true;
	}

	// Bit n: a box around `center`, relative to a cube map's eye, can show up in face +x, -x, +y, -y, +z, -z. Conservative.
	inline uint8_t GetCubeFacesSeeingBox(const glm::vec3& center, const glm::vec3& extent, float farPlane) {
		uint8_t faces = 0;
		for (int axis = 0; axis < 3; ++axis) {
			const int b = (axis + 1) % 3, c = (axis + 2) % 3;
			// Rounding must not drop a box that touches the edge of a face.
			const float slack = 1e-4f * (std::abs(center[axis]) + std::abs(center[b]) + std::abs(center[c]) + 1.0f);
			for (int negative = 0; negative < 2; ++negative) {
				const float depth = (negative ? -center[axis] : center[axis]) + extent[axis] + slack;
				if (depth >= 0.0f && depth - 2.0f * (extent[axis] + slack) <= farPlane
					&& depth >= std::abs(center[b]) - extent[b] && depth >= std::abs(center[c]) - extent[c]) {
					faces |= static_cast<uint8_t>(1u << (axis * 2 + negative));
				}
			}
		}
		return faces;
	}

	inline bool IntersectsFrustumSphere(const FrustumPlanes& frustum, const glm::vec3& center, float radius) {
		for (const glm::vec4& plane : frustum.Planes) {
			const glm::vec3 normal(plane);
			const float distance = glm::dot(normal, center) + plane.w;
			if (distance < 0.0f && distance * distance > radius * radius * glm::dot(normal, normal)) return false;
		}
		return true;
	}

	struct MeshVisibility {
		bool Visible = false;
		bool CastsShadow = false;
		// Bit i: drawn into shadow cascade i.
		uint8_t Cascades = 0;
		bool IsNeeded() const { return Visible || CastsShadow; }
	};

	// shadows: one light frustum per cascade (at most 8), or null without a shadow pass.
	inline MeshVisibility ClassifyMeshVisibility(const FrustumPlanes& camera, const FrustumPlanes* shadows, size_t shadowCount,
		const glm::vec3& center, const glm::vec3& extent, bool cullable, bool castsShadow) {
		MeshVisibility visibility{ !cullable || IntersectsFrustum(camera, center, extent) };
		if (!shadows || !castsShadow) return visibility;
		for (size_t i = 0; i < shadowCount && i < 8; ++i) {
			if (!cullable || IntersectsFrustum(shadows[i], center, extent)) visibility.Cascades |= static_cast<uint8_t>(1u << i);
		}
		visibility.CastsShadow = visibility.Cascades != 0;
		return visibility;
	}

	inline MeshVisibility ClassifyMeshVisibility(const FrustumPlanes& camera, const FrustumPlanes* shadow,
		const glm::vec3& center, const glm::vec3& extent, bool cullable, bool castsShadow) {
		return ClassifyMeshVisibility(camera, shadow, 1, center, extent, cullable, castsShadow);
	}

	inline glm::vec3 BillboardBoundsExtent(const glm::vec3& cameraRight, const glm::vec3& cameraUp) {
		// Covers every rotation of a unit square, including non-orthogonal camera axes.
		return glm::sqrt((cameraRight * cameraRight + cameraUp * cameraUp) * 0.5f);
	}
}

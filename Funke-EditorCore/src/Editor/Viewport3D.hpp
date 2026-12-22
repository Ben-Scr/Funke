#pragma once

#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/EntityPicker3D.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace Funke::Viewport3D {
	inline bool SceneBounds(Scene& scene, glm::vec3& center, float& radius) {
		Transform3DHierarchySystem::Propagate(scene);
		glm::vec3 boundsMin(std::numeric_limits<float>::max());
		glm::vec3 boundsMax(std::numeric_limits<float>::lowest());
		bool any = false;
		const auto& registry = scene.GetRegistry();
		// Includes disabled entities, whose meshes the scene load leaves out.
		std::vector<uint64_t> meshes;
		for (auto [entity, renderer] : registry.view<const MeshRendererComponent>(entt::exclude<EditorHiddenTag>).each()) meshes.push_back(renderer.CustomMesh);
		for (auto [entity, renderer] : registry.view<const SkinnedMeshRendererComponent>(entt::exclude<EditorHiddenTag>).each()) meshes.push_back(renderer.Model);
		MeshLibrary::Preload(meshes);
		for (auto [entity, transform] : registry.view<const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
			if (!registry.any_of<MeshRendererComponent, SkinnedMeshRendererComponent>(entity)) continue;
			const LocalBounds3D bounds = EntityPicker3D::GetLocalBounds(scene, entity);
			const glm::vec3& halfExtents = bounds.HalfExtents;
			for (int corner = 0; corner < 8; ++corner) {
				const glm::vec3 local = bounds.Center + glm::vec3((corner & 1) ? halfExtents.x : -halfExtents.x,
					(corner & 2) ? halfExtents.y : -halfExtents.y,
					(corner & 4) ? halfExtents.z : -halfExtents.z);
				const glm::vec3 world(transform.WorldMatrix * glm::vec4(local, 1.0f));
				boundsMin = glm::min(boundsMin, world);
				boundsMax = glm::max(boundsMax, world);
				any = true;
			}
		}
		if (!any) return false;
		center = (boundsMin + boundsMax) * 0.5f;
		radius = glm::length(boundsMax - boundsMin) * 0.5f;
		return true;
	}

	inline const Color k_CameraColor{ 0.85f, 0.85f, 0.85f, 0.9f };
	inline const Color k_LightColor{ 1.0f, 0.86f, 0.35f, 0.9f };

	// Selected: the real view volume, near to far plane, at the Game View's aspect (what GetProjectionMatrix
	// covers). Otherwise a short section of it near the camera, with a triangle on top marking its up side.
	inline void DrawCameraMarker(Renderer3D& renderer, const glm::mat4& world, const Camera3DComponent& camera,
		float aspect, bool selected) {
		const glm::vec3 origin(world[3]);
		const glm::vec3 right = glm::normalize(glm::vec3(world[0]));
		const glm::vec3 up = glm::normalize(glm::vec3(world[1]));
		const glm::vec3 forward = -glm::normalize(glm::vec3(world[2]));
		const bool perspective = camera.Projection == CameraProjection::Perspective;
		const float nearClip = std::max(camera.NearClip, 0.0001f);
		const float farClip = std::max(camera.FarClip, nearClip + 0.001f);
		const float farDepth = selected ? farClip : std::min(farClip, nearClip + 2.0f);
		const float tanHalfFov = std::tan(glm::radians(std::clamp(camera.FieldOfView, 1.0f, 179.0f)) * 0.5f);
		const auto planeCorners = [&](float depth, glm::vec3 (&out)[4]) {
			const float halfHeight = perspective ? tanHalfFov * depth : std::max(camera.OrthographicSize, 0.001f);
			const float halfWidth = halfHeight * aspect;
			const glm::vec3 center = origin + forward * depth;
			out[0] = center + right * halfWidth + up * halfHeight;
			out[1] = center - right * halfWidth + up * halfHeight;
			out[2] = center - right * halfWidth - up * halfHeight;
			out[3] = center + right * halfWidth - up * halfHeight;
		};
		glm::vec3 nearCorners[4];
		glm::vec3 farCorners[4];
		planeCorners(nearClip, nearCorners);
		planeCorners(farDepth, farCorners);
		for (int i = 0; i < 4; ++i) {
			renderer.DrawLine(nearCorners[i], nearCorners[(i + 1) % 4], k_CameraColor);
			renderer.DrawLine(farCorners[i], farCorners[(i + 1) % 4], k_CameraColor);
			renderer.DrawLine(perspective && !selected ? origin : nearCorners[i], farCorners[i], k_CameraColor);
		}
		if (!selected) {
			const glm::vec3 topLeft = farCorners[1];
			const glm::vec3 topRight = farCorners[0];
			const float width = glm::length(topRight - topLeft);
			const glm::vec3 baseLeft = glm::mix(topLeft, topRight, 0.3f);
			const glm::vec3 baseRight = glm::mix(topLeft, topRight, 0.7f);
			const glm::vec3 apex = glm::mix(topLeft, topRight, 0.5f) + up * (width * 0.2f);
			renderer.DrawLine(baseLeft, apex, k_CameraColor);
			renderer.DrawLine(apex, baseRight, k_CameraColor);
			renderer.DrawLine(baseRight, baseLeft, k_CameraColor);
		}
	}

	inline void DrawLightMarker(Renderer3D& renderer, const glm::mat4& world) {
		const glm::vec3 origin(world[3]);
		const glm::vec3 forward = -glm::normalize(glm::vec3(world[2]));
		const glm::vec3 right = glm::normalize(glm::vec3(world[0]));
		const glm::vec3 up = glm::normalize(glm::vec3(world[1]));
		for (int i = 0; i < 4; ++i) {
			const float angle = static_cast<float>(i) * 1.5707963f;
			const glm::vec3 offset = (right * std::cos(angle) + up * std::sin(angle)) * 0.2f;
			renderer.DrawLine(origin + offset, origin + offset + forward * 1.5f, k_LightColor);
		}
		renderer.DrawWireBox(world, glm::vec3(0.15f), k_LightColor);
	}
}

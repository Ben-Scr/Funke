#pragma once

#include "Editor/Viewport3D.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/ReflectionProbeComponent.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/EngineModules.hpp"
#include "Graphics/CustomShader.hpp"
#include "Physics3D/PhysicsDebugDraw3D.hpp"
#include "Systems/UILayoutSystem.hpp"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <unordered_set>

namespace Funke::Viewport3D {
	inline const Color k_DisplacementBoundsColor{ 0.35f, 0.8f, 1.0f, 0.85f };
	inline const Color k_UnboundedDisplacementColor{ 1.0f, 0.3f, 0.25f, 0.9f };

	inline void DrawWireSphere(Renderer3D& renderer, const glm::vec3& center, float radius, const Color& color) {
		renderer.DrawWireCircle(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, radius, color);
		renderer.DrawWireCircle(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, radius, color);
		renderer.DrawWireCircle(center, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, radius, color);
	}

	// Small bulb for every point light; the range sphere only while selected (it would cover the view otherwise).
	inline void DrawPointLightMarker(Renderer3D& renderer, const glm::mat4& world, const PointLightComponent& light, bool selected) {
		const glm::vec3 origin(world[3]);
		DrawWireSphere(renderer, origin, 0.2f, k_LightColor);
		if (selected) {
			DrawWireSphere(renderer, origin, std::max(light.Range, 0.0f), Color(k_LightColor.r, k_LightColor.g, k_LightColor.b, 0.45f));
		}
	}

	inline const Color k_ParticleShapeColor{ 0.45f, 0.75f, 1.0f, 0.9f };

	// Circle in the emitter's local space, so the outline follows the transform's scale like the emission does.
	inline void DrawLocalArc(Renderer3D& renderer, const glm::mat4& world, const glm::vec3& center, const glm::vec3& axisA,
		const glm::vec3& axisB, float radius, float sweep, const Color& color) {
		constexpr int k_Segments = 48;
		const int segments = std::max(4, static_cast<int>(k_Segments * sweep / glm::two_pi<float>()));
		glm::vec3 previous(world * glm::vec4(center + axisA * radius, 1.0f));
		for (int i = 1; i <= segments; ++i) {
			const float angle = sweep * static_cast<float>(i) / static_cast<float>(segments);
			const glm::vec3 point(world * glm::vec4(center + (axisA * std::cos(angle) + axisB * std::sin(angle)) * radius, 1.0f));
			renderer.DrawLine(previous, point, color);
			previous = point;
		}
	}

	inline void DrawParticleShapeGizmo(Renderer3D& renderer, const glm::mat4& world, const ParticleSystem3DComponent& ps) {
		const glm::vec3 x(1.0f, 0.0f, 0.0f), y(0.0f, 1.0f, 0.0f), z(0.0f, 0.0f, 1.0f), origin(0.0f);
		const float radius = std::max(ps.Radius, 0.0f);
		constexpr float k_Full = glm::two_pi<float>();
		switch (ps.Shape) {
			case ParticleShape3D::Sphere:
				DrawLocalArc(renderer, world, origin, x, y, radius, k_Full, k_ParticleShapeColor);
				DrawLocalArc(renderer, world, origin, x, z, radius, k_Full, k_ParticleShapeColor);
				DrawLocalArc(renderer, world, origin, y, z, radius, k_Full, k_ParticleShapeColor);
				break;
			case ParticleShape3D::Hemisphere:
				DrawLocalArc(renderer, world, origin, x, z, radius, k_Full, k_ParticleShapeColor);
				DrawLocalArc(renderer, world, origin, x, y, radius, glm::pi<float>(), k_ParticleShapeColor);
				DrawLocalArc(renderer, world, origin, z, y, radius, glm::pi<float>(), k_ParticleShapeColor);
				break;
			case ParticleShape3D::Cone: {
				// One unit tall: shows the spread, not the travel distance.
				constexpr float k_Height = 1.0f;
				const float topRadius = radius + std::tan(glm::radians(std::clamp(ps.ConeAngle, 0.0f, 89.9f))) * k_Height;
				DrawLocalArc(renderer, world, origin, x, z, radius, k_Full, k_ParticleShapeColor);
				DrawLocalArc(renderer, world, y * k_Height, x, z, topRadius, k_Full, k_ParticleShapeColor);
				for (const glm::vec3& side : { x, -x, z, -z }) {
					renderer.DrawLine(glm::vec3(world * glm::vec4(side * radius, 1.0f)),
						glm::vec3(world * glm::vec4(y * k_Height + side * topRadius, 1.0f)), k_ParticleShapeColor);
				}
				break;
			}
			case ParticleShape3D::Box:
				renderer.DrawWireBox(world, glm::abs(glm::vec3(ps.BoxSize)) * 0.5f, k_ParticleShapeColor);
				break;
		}
	}

	inline void DrawSpotLightMarker(Renderer3D& renderer, const glm::mat4& world, const SpotLightComponent& light, bool selected) {
		const glm::vec3 origin(world[3]);
		const glm::vec3 forward = -glm::normalize(glm::vec3(world[2]));
		const glm::vec3 right = glm::normalize(glm::vec3(world[0]));
		const glm::vec3 up = glm::normalize(glm::vec3(world[1]));
		const float length = selected ? std::max(light.Range, 0.0f) : 1.0f;
		const float outer = glm::radians(std::clamp(light.OuterAngle, 0.1f, 89.9f));
		const float radius = std::tan(outer) * length;
		const glm::vec3 end = origin + forward * length;
		for (int i = 0; i < 4; ++i) {
			const float angle = static_cast<float>(i) * 1.5707963f;
			renderer.DrawLine(origin, end + (right * std::cos(angle) + up * std::sin(angle)) * radius, k_LightColor);
		}
		renderer.DrawWireCircle(end, right, up, radius, k_LightColor);
		if (selected) {
			const float inner = glm::radians(std::clamp(light.InnerAngle, 0.0f, 89.9f));
			renderer.DrawWireCircle(end, right, up, std::tan(inner) * length, Color(k_LightColor.r, k_LightColor.g, k_LightColor.b, 0.45f));
		}
		DrawWireSphere(renderer, origin, 0.15f, k_LightColor);
	}

	template<class IsSelected>
	inline void DrawLightAndParticleMarkers(Renderer3D& renderer, const Scene& scene, IsSelected isSelected) {
		const auto& registry = scene.GetRegistry();
		for (auto [entity, light, transform] : registry.view<const PointLightComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
			DrawPointLightMarker(renderer, transform.WorldMatrix, light, isSelected(entity));
		}
		for (auto [entity, light, transform] : registry.view<const SpotLightComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
			DrawSpotLightMarker(renderer, transform.WorldMatrix, light, isSelected(entity));
		}
		for (auto [entity, probe, transform] : registry.view<const ReflectionProbeComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
			const Color k_ProbeColor(0.45f, 0.75f, 1.0f, 1.0f);
			DrawWireSphere(renderer, glm::vec3(transform.WorldMatrix[3]), 0.2f, k_ProbeColor);
			if (isSelected(entity)) renderer.DrawWireBox(glm::translate(transform.WorldMatrix, probe.BoxOffset), glm::abs(probe.BoxSize) * 0.5f, k_ProbeColor);
		}
		for (auto [entity, volume, transform] : registry.view<const LightProbeVolumeComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
			const Color k_VolumeColor(1.0f, 0.85f, 0.4f, 1.0f);
			DrawWireSphere(renderer, glm::vec3(transform.WorldMatrix[3]), 0.2f, k_VolumeColor);
			if (isSelected(entity)) renderer.DrawWireBox(transform.WorldMatrix, glm::abs(volume.BoxSize) * 0.5f, k_VolumeColor);
		}
		// Idle emitters draw nothing in edit mode; a small marker keeps them findable.
		for (auto [entity, particles, transform] : registry.view<const ParticleSystem3DComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
			(void)particles;
			DrawWireSphere(renderer, glm::vec3(transform.WorldMatrix[3]), 0.15f, k_ParticleShapeColor);
		}
	}

	inline bool CollectMeshOutline(Scene& scene, EntityHandle selected, MeshOutline3D& outline) {
		const auto& registry = scene.GetRegistry();
		std::unordered_set<EntityHandle> visited;
		bool hasMesh = false;
		std::vector<EntityHandle> pending{ selected };
		while (!pending.empty()) {
			const EntityHandle entity = pending.back();
			pending.pop_back();
			if (!visited.insert(entity).second || !registry.valid(entity) || registry.all_of<DisabledTag>(entity) || EditorVisibility::IsHidden(registry, entity)) continue;
			if (registry.all_of<Transform3DComponent>(entity) && registry.any_of<MeshRendererComponent, SkinnedMeshRendererComponent>(entity)) {
				outline.Entities.insert(entity);
				hasMesh = true;
			}
			if (const auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
				pending.insert(pending.end(), hierarchy->Children.begin(), hierarchy->Children.end());
			}
		}
		return hasMesh;
	}

	inline bool DrawCanvasSelection(Renderer3D& renderer, Scene& scene, EntityHandle selected, Color color) {
		const auto& registry = scene.GetRegistry();
		const EntityHandle canvas = WorldUI::FindRoot(registry, selected);
		if (canvas != entt::null && registry.all_of<RectTransform2DComponent>(selected)) {
			const auto& rect = registry.get<RectTransform2DComponent>(selected);
			const Vec2 center = rect.GetCenter();
			const glm::mat4 rotation = glm::translate(glm::mat4(1.0f), glm::vec3(rect.ResolvedPivot.x, rect.ResolvedPivot.y, 0.0f))
				* glm::rotate(glm::mat4(1.0f), rect.Rotation, glm::vec3(0.0f, 0.0f, 1.0f))
				* glm::translate(glm::mat4(1.0f), glm::vec3(center.x - rect.ResolvedPivot.x, center.y - rect.ResolvedPivot.y, 0.0f));
			const Vec2 size = rect.GetSize();
			renderer.DrawWireBox(WorldUI::CanvasToWorld(registry, canvas) * rotation,
				{ std::abs(size.x) * 0.5f, std::abs(size.y) * 0.5f, 0.001f }, color);
			return true;
		}
		return false;
	}

	inline void DrawSelectionDetails(Renderer3D& renderer, Scene& scene, EntityHandle selected,
		const Transform3DComponent& transform, bool hasMesh, Color color) {
		const auto& registry = scene.GetRegistry();
		if (!hasMesh) {
			const LocalBounds3D bounds = EntityPicker3D::GetHierarchyBounds(scene, selected);
			renderer.DrawWireBox(transform.WorldMatrix * glm::translate(glm::mat4(1.0f), bounds.Center), bounds.HalfExtents, color);
		}
		// Keep the undeformed mesh bounds as a vertex displacement diagnostic.
		if (const ShaderDescription* shader = EntityPicker3D::GetVertexShader(scene, selected)) {
			const LocalBounds3D mesh = EntityPicker3D::GetMeshBounds(scene, selected);
			renderer.DrawWireBox(transform.WorldMatrix * glm::translate(glm::mat4(1.0f), mesh.Center), mesh.HalfExtents,
				shader->Displacement > 0.0f ? k_DisplacementBoundsColor : k_UnboundedDisplacementColor);
		}
		if (EngineModules::IsActive(EngineModule::Physics3D)) {
#if FUNKE_WITH_PHYSICS3D
			PhysicsDebugDraw3D::DrawColliders(renderer, scene, selected, transform.WorldMatrix);
#endif
		}
		if (const auto* particles = registry.try_get<ParticleSystem3DComponent>(selected)) {
			DrawParticleShapeGizmo(renderer, transform.WorldMatrix, *particles);
		}
	}
}

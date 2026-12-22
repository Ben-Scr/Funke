#pragma once

#include "Editor/Viewport3D.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Log.hpp"
#include "Graphics/CustomShader.hpp"
#include "Systems/UILayoutSystem.hpp"

#include <unordered_map>

namespace Funke::Viewport3D {
	inline bool NeedsSurfacePick(Scene& scene) {
		// Only a shader's fn vertex moves the drawn surface away from what the bounds describe.
		const auto& registry = scene.GetRegistry();
		bool displaced = false;
		auto check = [&](EntityHandle entity) {
			displaced = displaced || (!EditorVisibility::IsHidden(registry, entity) && EntityPicker3D::GetVertexShader(scene, entity));
		};
		for (EntityHandle entity : registry.view<const MeshRendererComponent, const Transform3DComponent>(entt::exclude<DisabledTag>)) check(entity);
		for (EntityHandle entity : registry.view<const SkinnedMeshRendererComponent, const Transform3DComponent>(entt::exclude<DisabledTag>)) check(entity);
		return displaced;
	}

	inline void ReportDisplacement(Scene& scene, const SurfacePickResult& result, std::unordered_map<uint64_t, float>& reportedDistances) {
		for (const SurfacePickHit& hit : result.Hits) {
			uint64_t shader = 0;
			const ShaderDescription* description = EntityPicker3D::GetVertexShader(scene, hit.Entity, &shader);
			if (!description) continue;
			// One point of the surface: proof that the declared value is too small, never that it is large enough.
			const float measured = EntityPicker3D::MeasureDisplacement(scene, hit.Entity, hit.WorldPosition);
			const float tolerance = 1e-3f + description->Displacement * 0.02f;
			if (measured <= description->Displacement + tolerance) continue;
			auto [reported, inserted] = reportedDistances.try_emplace(shader, 0.0f);
			if (!inserted && measured <= reported->second * 1.25f) continue;
			reported->second = measured;
			const std::string path = AssetRegistry::ResolvePath(shader);
			const std::string name = path.empty() ? description->Name : path;
			if (description->Displacement <= 0.0f) {
				FNK_WARN_TAG("Picking", "{}: fn vertex moves the surface at least {:.3f} units outside the mesh bounds and declares no "
					"@displacement, so meshes with it are never culled and their box misses the motion. Declare at least "
					"`// @displacement {:.3f}` (measured at one clicked point; the real maximum can be larger)", name, measured, measured);
			}
			else {
				FNK_WARN_TAG("Picking", "{}: fn vertex moves the surface at least {:.3f} units outside the mesh bounds, more than its "
					"@displacement {:.3f}; culling can drop the visible mesh and bounds picking misses it. Raise it to at least {:.3f} "
					"(measured at one clicked point; the real maximum can be larger)", name, measured, description->Displacement, measured);
			}
		}
	}

	// Only replace bounds for meshes that actually participated in the surface pass.
	inline std::string MergeSurfaceHits(Scene& scene, const SurfacePickResult& surface, SurfacePickStatus status,
		bool timedOut, const glm::vec3& origin, const glm::vec3& direction,
		std::vector<std::pair<float, EntityHandle>>& meshHits, std::vector<EntityHandle>& stack) {
		const auto& registry = scene.GetRegistry();
		const bool surfaceReady = status == SurfacePickStatus::Ready;
		if (surfaceReady) {
			// Drawn candidates are decided by what the GPU saw, not by their box.
			std::erase_if(meshHits, [&](const auto& hit) {
				return std::find(surface.Candidates.begin(), surface.Candidates.end(), hit.second) != surface.Candidates.end();
			});
			for (const SurfacePickHit& hit : surface.Hits) {
				if (!registry.valid(hit.Entity)) continue;
				const float t = glm::dot(hit.WorldPosition - origin, direction);
				auto existing = std::find_if(meshHits.begin(), meshHits.end(), [&](const auto& entry) { return entry.second == hit.Entity; });
				if (existing == meshHits.end()) meshHits.emplace_back(t, hit.Entity);
				else existing->first = std::min(existing->first, t);
			}
			EntityPicker3D::SortHits(meshHits);
		}
		std::string approximated;
		for (const auto& [t, entity] : meshHits) {
			if (!registry.valid(entity) || EditorVisibility::IsHidden(registry, entity) || WorldUI::FindRoot(registry, entity) != entt::null) continue;
			stack.push_back(entity);
			const bool fromBounds = !surfaceReady
				|| std::find(surface.Candidates.begin(), surface.Candidates.end(), entity) == surface.Candidates.end();
			if (fromBounds && approximated.empty() && EntityPicker3D::GetVertexShader(scene, entity)) {
				const auto* name = registry.try_get<NameComponent>(entity);
				approximated = name ? name->Name : std::to_string(static_cast<uint32_t>(entity));
			}
		}
		const char* reason = surfaceReady ? (surface.Truncated ? "too many moved meshes for one pick" : "drawn without its vertex stage in this view")
			: timedOut ? "the GPU readback took longer than 500 ms" : "the GPU readback failed";
		if (!approximated.empty()) {
			FNK_INFO_TAG("Picking", "Selected '{}' by its bounds grown by @displacement ({}); the visible surface may lie elsewhere", approximated, reason);
		}
		return surfaceReady ? "surface, " + std::to_string(surface.Candidates.size()) + " candidate(s), "
			+ std::to_string(surface.Hits.size()) + " hit(s)" : std::string("bounds (") + reason + ")";
	}

	inline EntityHandle CycleHit(const std::vector<EntityHandle>& stack, const Vec2& mouse, EntityHandle current,
		const std::vector<EntityHandle>& previous, const Vec2& position) {
		// Same cycling as the 2D view: a repeat click on the same spot steps to the next entity behind.
		EntityHandle pick = stack.front();
		const float dx = mouse.x - position.x;
		const float dy = mouse.y - position.y;
		constexpr float k_PickCycleTolPx = 3.0f;
		if (dx * dx + dy * dy <= k_PickCycleTolPx * k_PickCycleTolPx && stack == previous) {
			const auto it = std::find(stack.begin(), stack.end(), current);
			if (it != stack.end()) {
				pick = stack[(static_cast<size_t>(it - stack.begin()) + 1) % stack.size()];
			}
		}
		return pick;
	}
}

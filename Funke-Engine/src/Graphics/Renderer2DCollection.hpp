#pragma once

#include "Graphics/Renderer2D.hpp"
#include <entt/entity/sparse_set.hpp>
#include <vector>

namespace Funke::Renderer2DDetail {
	inline constexpr size_t k_ParallelCollectMinCandidates = 4096;

	void AppendSceneInstances(Scene& scene, const AABB& viewportAABB, size_t sceneIndex,
		ParticleQualityLevel particleQuality, std::vector<const Instance44*>& drawList);
	void ClearCollectionCache(const Scene* scene);

	// Reads surface tags for one scene from the registered Renderer2D::SurfaceTagSource. Read-only, so parallel
	// collect workers can share it; an absent or empty storage costs one branch per instance.
	class SurfaceTagReader {
	public:
		explicit SurfaceTagReader(const Scene& scene);
		uint32_t operator()(EntityHandle entity) const {
			return m_Storage && m_Storage->contains(entity) ? m_Read(m_Storage->value(entity)) : 0u;
		}

	private:
		const entt::sparse_set* m_Storage = nullptr;
		uint32_t (*m_Read)(const void*) = nullptr;
	};
} // namespace Funke::Renderer2DDetail

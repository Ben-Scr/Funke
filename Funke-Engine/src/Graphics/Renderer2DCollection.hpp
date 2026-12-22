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
		// Lets the source load what the workers read; main thread only.
		static void Prepare(Scene& scene);
		explicit SurfaceTagReader(const Scene& scene);
		uint32_t operator()(EntityHandle entity) const {
			return m_Storage && m_Storage->contains(entity) ? m_Read(m_Storage->value(entity)) : 0u;
		}
		// The tag and, when the entity has one, the normal map.
		void Apply(EntityHandle entity, Instance44& instance) const {
			if (!m_Storage || !m_Storage->contains(entity)) return;
			const void* component = m_Storage->value(entity);
			instance.SurfaceTag = m_Read(component);
			if (!m_ReadNormalMap) return;
			instance.MaskTextureHandle = m_ReadNormalMap(component);
			instance.HasNormalMap = instance.MaskTextureHandle.IsValid();
		}

	private:
		const entt::sparse_set* m_Storage = nullptr;
		uint32_t (*m_Read)(const void*) = nullptr;
		TextureHandle (*m_ReadNormalMap)(const void*) = nullptr;
	};
} // namespace Funke::Renderer2DDetail

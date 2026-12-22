#pragma once
#include "Physics/PhysicsLayers.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"

namespace Funke {
	// Layer masks store indices, so a reorder has to follow through to the entities that are loaded.
	inline void RemapLoadedSceneLayers(const PhysicsLayerSettings::IndexMap& map) {
		const ComponentRegistry& registry = SceneManager::GetComponentRegistry();
		SceneManager::ForeachLoadedScene([&](Scene& scene) {
			bool touched = false;
			for (EntityHandle handle : scene.GetRegistry().view<entt::entity>()) {
				if (!scene.IsValid(handle)) continue;
				Entity entity = scene.GetEntity(handle);
				registry.ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& info) {
					if (!info.has || !info.has(entity)) return;
					for (const PropertyDescriptor& property : info.properties) {
						if (!property.Metadata.IsPhysicsLayerMask || !property.Get || !property.Set) continue;
						PropertyValue value = property.Get(entity);
						const uint64_t before = static_cast<uint64_t>(value.IntValue);
						uint64_t after = PhysicsLayerSettings::RemapMask(before, map);
						// An entity whose only layer was deleted falls back to Default.
						if (after == 0 && before != 0 && property.Name != "CollisionMask") after = 1;
						if (after == before) continue;
						value.IntValue = static_cast<int64_t>(after);
						property.Set(entity, value);
						touched = true;
					}
				});
			}
			if (touched) scene.MarkDirty();
		});
	}
}

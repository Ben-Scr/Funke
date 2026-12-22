#pragma once

#include "Gui/ComponentIcons.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"

#include <algorithm>
#include <vector>

namespace Funke::ComponentIcons {

	// Prefer a recognizable role over supporting components such as a widget's image or transform.
	inline int Priority(std::string_view glyph) {
		if (glyph == "ui_camera") return 0;
		if (glyph.starts_with("ui_light_")) return 1;
		if (glyph == "ui_audio") return 2;
		if (glyph == "ui_particles") return 3;
		if (glyph == "ui_button" || glyph == "ui_input_field" || glyph == "ui_toggle" || glyph == "ui_dropdown"
			|| glyph == "ui_slider" || glyph == "ui_circular_slider" || glyph == "ui_scrollbar" || glyph == "ui_scroll_rect") return 4;
		if (glyph == "ui_text_renderer" || glyph == "image" || glyph == "sprite_layers" || glyph == "ui_mesh_2d"
			|| glyph == "ui_mesh_3d" || glyph == "ui_skinned_mesh" || glyph == "ui_planar_reflection"
			|| glyph == "terrain" || glyph == "play_outline") return 5;
		if (glyph == "ui_script") return 7;
		if (glyph == "pointer" || glyph == "ui_physics_layer") return 8;
		if (glyph == "bounding_box") return 9;
		return 6;
	}

	// Registration order breaks ties. Rebuild the list when scripts or native packages reload.
	inline std::string_view Dominant(const ComponentRegistry& components, const entt::registry& registry, EntityHandle entity) {
		static thread_local uint64_t generation = 0;
		static thread_local std::vector<const ComponentInfo*> candidates;
		if (generation != components.GetGeneration()) {
			candidates.clear();
			components.ForEachComponentInfoInRegistrationOrder([](const ComponentInfo& info) {
				if (info.category != ComponentCategory::Component || info.icon == "move" || info.displayName == "Name") return;
				candidates.push_back(&info);
			});
			std::stable_sort(candidates.begin(), candidates.end(), [](const ComponentInfo* a, const ComponentInfo* b) {
				return Priority(Resolve(a->icon, a->displayName)) < Priority(Resolve(b->icon, b->displayName));
			});
			generation = components.GetGeneration();
		}
		for (const ComponentInfo* info : candidates) {
			if (info->dynamicStorage) {
				if (!info->dynamicStorage->Contains(registry, entity)) continue;
			} else {
				const auto* pool = registry.storage(info->storageHash);
				if (!pool || !pool->contains(entity)) continue;
			}
			return Resolve(info->icon, info->displayName);
		}
		return "entity";
	}

	struct EntityIcon {
		std::string_view Glyph;
		bool MissingPrefab = false;
	};

	// Keep the hierarchy compact. Roles without a dedicated marker use the outlined entity cube.
	inline std::string_view HierarchyGlyph(const entt::registry& registry, EntityHandle entity) {
		if (registry.any_of<Camera2DComponent, Camera3DComponent>(entity)) return Glyph("camera");
		if (registry.all_of<DirectionalLightComponent>(entity)) return Glyph("light_sun");
		if (registry.all_of<PointLightComponent>(entity)) return Glyph("light_point");
		if (registry.all_of<SpotLightComponent>(entity)) return Glyph("light_spot");
		if (registry.all_of<AudioSourceComponent>(entity)) return Glyph("audio_source");
		return "entity";
	}

	inline EntityIcon ForHierarchy(const Scene& scene, EntityHandle entity, bool showPrefab = true) {
		if (showPrefab && scene.GetEntityOrigin(entity) == EntityOrigin::Prefab) {
			const auto guid = static_cast<uint64_t>(scene.GetPrefabGUID(entity));
			return { "ui_prefab", !guid || AssetRegistry::ResolvePath(guid).empty() };
		}
		return { HierarchyGlyph(scene.GetRegistry(), entity) };
	}

	inline EntityIcon ForInspector(const Scene& scene, EntityHandle entity, bool showPrefab = true) {
		const auto icon = ForHierarchy(scene, entity, showPrefab);
		if (icon.Glyph != "entity") return icon;
		return { Dominant(SceneManager::GetComponentRegistry(), scene.GetRegistry(), entity) };
	}
}

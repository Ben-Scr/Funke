#pragma once

#include <cstdint>
#include <string_view>

namespace Funke::ComponentIcons {

	// Keep package and registry identifiers stable while using line art in compact component rows.
	inline constexpr std::string_view Glyph(std::string_view name) {
		if (name == "camera") return "ui_camera";
		if (name == "audio_source") return "ui_audio";
		if (name == "script" || name == "script_cpp" || name == "script_bolt") return "ui_script";
		if (name == "animator") return "ui_animator";
		if (name == "mesh_2d") return "ui_mesh_2d";
		if (name == "particles") return "ui_particles";
		if (name == "light_point") return "ui_light_point";
		if (name == "light_spot") return "ui_light_spot";
		if (name == "light_sun") return "ui_light_sun";
		if (name == "rigidbody_2d") return "ui_rigidbody_2d";
		if (name == "rigidbody_3d") return "ui_rigidbody_3d";
		if (name == "collider_box_2d") return "ui_collider_box_2d";
		if (name == "collider_circle_2d") return "ui_collider_circle_2d";
		if (name == "collider_polygon_2d") return "ui_collider_polygon_2d";
		if (name == "collider_box_3d") return "ui_collider_box_3d";
		if (name == "collider_sphere_3d") return "ui_collider_sphere_3d";
		if (name == "collider_capsule_3d") return "ui_collider_capsule_3d";
		if (name == "collider_mesh_3d") return "ui_collider_mesh_3d";
		if (name == "link") return "ui_joint";
		if (name == "physics") return "ui_physics_layer";
		if (name == "move") return "ui_transform";
		if (name == "text") return "ui_text_renderer";
		if (name == "caret") return "ui_input_field";
		if (name == "play") return "play_outline";
		if (name == "prefab" || name == "prefab_missing") return "ui_prefab";
		return name;
	}

	// Fallback for components registered without ComponentInfo::icon (C# types, older packages).
	inline std::string_view FromLabel(std::string_view label) {
		auto has = [&](std::string_view s) { return label.find(s) != std::string_view::npos; };
		// C# types first: a script called "AudioManager" is still a script.
		if (has("(C# Script)") || has("(C# Component)") || has("(C# Native Component)") || label == "Script") return "script";
		if (has("Rect Transform")) return "bounding_box";
		if (has("Transform")) return "move";
		if (has("Camera")) return "camera";
		if (has("Post Processing")) return "post_processing";
		if (has("Reflection Probe")) return "ui_planar_reflection";
		if (has("Light Probe Volume")) return "light_point";
		if (has("Planar Reflection")) return "ui_planar_reflection";
		if (has("Physics Layer")) return "ui_physics_layer";
		if (has("Particle")) return "particles";
		if (has("Point Light")) return "light_point";
		if (has("Spot Light")) return "light_spot";
		if (has("Directional Light")) return "light_sun";
		if (has("Box Collider 3D")) return "collider_box_3d";
		if (has("Sphere Collider 3D")) return "collider_sphere_3d";
		if (has("Capsule Collider 3D")) return "collider_capsule_3d";
		if (has("Mesh Collider 3D")) return "collider_mesh_3d";
		if (has("Circle Collider")) return "collider_circle_2d";
		if (has("Polygon Collider")) return "collider_polygon_2d";
		if (has("Collider")) return "collider_box_2d";
		if (has("Rigidbody 3D")) return "rigidbody_3d";
		if (has("Rigidbody")) return "rigidbody_2d";
		if (has("Widget Canvas")) return "ui_layout";
		if (has("Sprite")) return "sprite_layers";
		if (has("Image")) return "image";
		if (has("Terrain")) return "terrain";
		if (has("Mesh Renderer 2D")) return "mesh_2d";
		if (has("Skinned Mesh Renderer")) return "ui_skinned_mesh";
		if (has("Mesh Renderer")) return "ui_mesh_3d";
		if (has("Tilemap") || has("Layout")) return "grid";
		if (has("Input")) return "caret";
		if (has("Text") || has("Label")) return "text";
		if (has("Audio")) return "audio_source";
		return label == "Name" ? "entity" : "script";
	}

	inline std::string_view Resolve(std::string_view icon, std::string_view label) {
		return Glyph(icon.empty() ? FromLabel(label) : icon);
	}

	// RGBA palette. Leave custom artwork untinted.
	inline uint32_t Tint(std::string_view glyph, bool dark, uint32_t mutedText) {
		if (glyph == "ui_audio") return dark ? 0xffa65cffu : 0xad4a0affu;
		if (glyph == "ui_script") return dark ? 0xccadffffu : 0x6b3ab8ffu;
		if (glyph.starts_with("ui_light_")) return dark ? 0xffd65effu : 0x916903ffu;
		if (glyph.starts_with("ui_collider_") || glyph.starts_with("ui_rigidbody_")
			|| glyph == "ui_joint" || glyph == "ui_physics_layer")
			return dark ? 0x85d685ffu : 0x217335ffu;
		if (glyph == "ui_camera" || glyph == "ui_particles" || glyph == "ui_animator"
			|| glyph == "sprite_layers" || glyph == "image" || glyph == "terrain" || glyph == "ui_mesh_2d"
			|| glyph == "ui_mesh_3d" || glyph == "ui_skinned_mesh" || glyph == "ui_planar_reflection"
			|| glyph == "play_outline" || glyph == "post_processing")
			return dark ? 0x75ccffffu : 0x0a5c9cffu;
		if (glyph == "entity" || glyph == "ui_transform") return mutedText;
		if (glyph == "ui_prefab") return dark ? 0x6ba8f2ffu : 0x1f6bc7ffu;
		if (glyph.starts_with("ui_") || glyph == "grid" || glyph == "pointer" || glyph == "bounding_box")
			return dark ? 0x75dbc2ffu : 0x056659ffu;
		return 0xffffffffu;
	}
}

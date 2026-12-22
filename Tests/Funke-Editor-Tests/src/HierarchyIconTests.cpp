#include <doctest/doctest.h>

#include "Gui/EntityIcons.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Gui/HierarchyOrder.hpp"
#include "Gui/SceneHierarchyTooltip.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Scene/Entity.hpp"

#include <random>

using namespace Funke;

TEST_CASE("Component icons resolve to the same outlines and category colors in both editors") {
	using namespace ComponentIcons;
	for (const auto* script : { "script", "script_cpp", "script_bolt" })
		CHECK(Glyph(script) == "ui_script");
	CHECK(Resolve("", "AudioManager (C# Script)") == "ui_script");
	CHECK(Resolve("", "Box Collider 3D") == "ui_collider_box_3d");
	CHECK(Resolve("", "Mesh Renderer 2D") == "ui_mesh_2d");
	CHECK(Resolve("", "Mesh Renderer") == "ui_mesh_3d");
	CHECK(Resolve("", "Skinned Mesh Renderer") == "ui_skinned_mesh");
	CHECK(Resolve("", "Planar Reflection") == "ui_planar_reflection");
	CHECK(Resolve("", "Physics Layer") == "ui_physics_layer");
	CHECK(Priority("ui_skinned_mesh") < Priority("ui_animator"));
	CHECK(Resolve("camera", "Camera") == "ui_camera");
	CHECK(Glyph("prefab") == "ui_prefab");
	CHECK(Glyph("file_scene") == "file_scene");
	CHECK(Glyph("file_prefab") == "file_prefab");
	for (bool dark : { true, false }) {
		const auto tint = [dark](std::string_view name) { return Tint(Glyph(name), dark, 0x888888ffu); };
		CHECK(tint("audio_source") == (dark ? 0xffa65cffu : 0xad4a0affu));
		CHECK(tint("script") == (dark ? 0xccadffffu : 0x6b3ab8ffu));
		CHECK(tint("light_spot") == tint("light_point"));
		CHECK(tint("rigidbody_2d") == tint("collider_capsule_3d"));
		CHECK(tint("terrain") == tint("camera"));
		CHECK(tint("ui_physics_layer") == tint("rigidbody_2d"));
		for (const char* mesh : { "mesh_2d", "ui_mesh_3d", "ui_skinned_mesh", "ui_planar_reflection" })
			CHECK(tint(mesh) == tint("camera"));
		CHECK(tint("file_scene") == 0xffffffffu);
	}
}

TEST_CASE("Inspector component icons follow additions and removals in priority order") {
	ComponentRegistry components;
	RegisterBuiltInComponents(components);
	entt::registry registry;
	const auto entity = registry.create();
	const auto icon = [&] { return ComponentIcons::Dominant(components, registry, entity); };
	registry.emplace<Transform2DComponent>(entity);
	CHECK(icon() == "entity");
	registry.emplace<BoxCollider2DComponent>(entity);
	CHECK(icon() == "ui_collider_box_2d");
	registry.emplace<AudioSourceComponent>(entity);
	CHECK(icon() == "ui_audio");
	registry.emplace<Camera2DComponent>(entity);
	CHECK(icon() == "ui_camera");
	registry.remove<Camera2DComponent>(entity);
	CHECK(icon() == "ui_audio");
}

TEST_CASE("Hierarchy icons fall back to the entity cube before and after specialized roles") {
	entt::registry registry;
	const auto entity = registry.create();
	const auto icon = [&] { return ComponentIcons::HierarchyGlyph(registry, entity); };
	CHECK(icon() == "entity");
	registry.emplace<Transform2DComponent>(entity);
	registry.emplace<BoxCollider2DComponent>(entity);
	CHECK(icon() == "entity");
	registry.emplace<AudioSourceComponent>(entity);
	CHECK(icon() == "ui_audio");
	registry.emplace<Camera2DComponent>(entity);
	CHECK(icon() == "ui_camera");
	registry.remove<Camera2DComponent>(entity);
	CHECK(icon() == "ui_audio");
	registry.remove<AudioSourceComponent>(entity);
	CHECK(icon() == "entity");

	const auto light = registry.create();
	registry.emplace<PointLightComponent>(light);
	CHECK(ComponentIcons::HierarchyGlyph(registry, light) == "ui_light_point");
	registry.remove<PointLightComponent>(light);
	registry.emplace<SpotLightComponent>(light);
	CHECK(ComponentIcons::HierarchyGlyph(registry, light) == "ui_light_spot");
	registry.remove<SpotLightComponent>(light);
	registry.emplace<DirectionalLightComponent>(light);
	CHECK(ComponentIcons::HierarchyGlyph(registry, light) == "ui_light_sun");
}

TEST_CASE("Hierarchy tooltip shows only the scene name and total entity count") {
	CHECK(SceneHierarchyTooltip("Empty", 0) == "Empty\n0 entities");
	CHECK(SceneHierarchyTooltip("Scene", 1) == "Scene\n1 entity");
	CHECK(SceneHierarchyTooltip("SampleScene", 8) == "SampleScene\n8 entities");
	CHECK(SceneHierarchyTooltip("Scene *", 1500) == "Scene *\n1500 entities");
}

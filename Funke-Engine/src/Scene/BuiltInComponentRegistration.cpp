#include "pch.hpp"
#include "Components/Graphics/VideoPlayerComponent.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/BuiltInComponentRegistrationShared.hpp"

#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/ComponentOrderComponent.hpp"
#include "Components/General/General.hpp"
#include "Components/General/PhysicsLayerComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/UI.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"

#if FUNKE_WITH_2D
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/TerrainRenderer2DComponent.hpp"
#include "Components/Graphics/MeshRenderer2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/BoxCollider2DComponent.hpp"
#endif
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/CircleCollider2DComponent.hpp"
#endif
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#endif
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/Joint2DComponents.hpp"
#endif
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/Rigidbody2DComponent.hpp"
#endif
#endif

#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/CameraFollowRigComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Components/Graphics/PlanarReflectionComponent.hpp"
#include "Components/Graphics/ReflectionProbeComponent.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#if FUNKE_WITH_PHYSICS3D
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"
#endif
#if FUNKE_WITH_PHYSICS3D
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#endif
#endif

// Single source of truth for built-in components — names, categories, properties.
//
// The registrations themselves live in one translation unit per category,
// BuiltInComponentRegistration<Category>.cpp. Every ComponentRegistry::Register<T>
// makes EnTT instantiate basic_storage<T>, storage_for<T>, their iterators and views,
// and every Properties::Make* call adds two std::function erasures — roughly 0.1s of
// compiler front-end time per component. As a single TU that was ~15s and ~1.25 GB in
// one cl.exe, the heaviest compile in the engine, and editing any one component's
// registration rebuilt all of it. Split, the slices compile in parallel and an edit
// only recompiles its own category. Add a new built-in to the slice for its category.
//
// ComponentRegistry assigns ComponentInfo::typeIdU32 sequentially in registration order;
// the ECB wire format and the in-memory PrefabTemplateCache name components by it, and the
// managed side asks for it at runtime. Ids are per process, never persisted, so a build
// without an engine module (whose components simply aren't registered) is consistent; the
// order is still kept stable for full builds.
//
// Engine feature modules (Funke.2D, Funke.3D) register inside a ModuleRegistrationScope so
// the editor can hide their components while the project leaves the module out.
//
// Conflicts and dependencies stay here because they span categories and must run after
// every component they mention has been registered.
namespace Funke {
	namespace {
		template <typename T>
		void SetIcon(ComponentRegistry& registry, const char* icon) {
			if (ComponentInfo* info = registry.GetInfo<T>()) info->icon = icon;
		}

		// Inspector header / hierarchy icons; names are files in FunkeAssets/Textures/Editor/General.
		void AssignBuiltInIcons(ComponentRegistry& registry) {
			SetIcon<ScriptComponent>(registry, "script");
			SetIcon<AnimatorComponent>(registry, "animator");
			SetIcon<RectTransform2DComponent>(registry, "bounding_box");
			SetIcon<ImageComponent>(registry, "image");
			SetIcon<TextRendererComponent>(registry, "text");
			SetIcon<InteractableComponent>(registry, "pointer");
			SetIcon<ButtonComponent>(registry, "ui_button");
			SetIcon<SliderComponent>(registry, "ui_slider");
			SetIcon<InputFieldComponent>(registry, "ui_input_field");
			SetIcon<DropdownComponent>(registry, "ui_dropdown");
			SetIcon<ToggleComponent>(registry, "ui_toggle");
			SetIcon<ScrollbarComponent>(registry, "ui_scrollbar");
			SetIcon<ScrollRectComponent>(registry, "ui_scroll_rect");
			SetIcon<MaskComponent>(registry, "ui_mask");
			SetIcon<CircularSliderComponent>(registry, "ui_circular_slider");
			SetIcon<ContentSizeFitterComponent>(registry, "ui_content_fit");
			SetIcon<WidthConstraintComponent>(registry, "ui_width_constraint");
			SetIcon<LocalizedTextComponent>(registry, "ui_localization");
			SetIcon<LocalizedUIComponent>(registry, "ui_localization");
			SetIcon<HorizontalLayoutGroupComponent>(registry, "ui_horizontal_layout");
			SetIcon<VerticalLayoutGroupComponent>(registry, "ui_vertical_layout");
			SetIcon<GridLayoutGroupComponent>(registry, "grid");
			SetIcon<PhysicsLayerComponent>(registry, "ui_physics_layer");
			SetIcon<VideoPlayerComponent>(registry, "play");
			SetIcon<AudioSourceComponent>(registry, "audio_source");
			SetIcon<PostProcessing2DComponent>(registry, "post_processing");
#if FUNKE_WITH_2D
			SetIcon<Transform2DComponent>(registry, "move");
			SetIcon<Camera2DComponent>(registry, "camera");
			SetIcon<SpriteRendererComponent>(registry, "sprite_layers");
			SetIcon<TerrainRenderer2DComponent>(registry, "terrain");
			SetIcon<MeshRenderer2DComponent>(registry, "mesh_2d");
			SetIcon<ParticleSystem2DComponent>(registry, "particles");
#if FUNKE_WITH_PHYSICS2D
			SetIcon<Rigidbody2DComponent>(registry, "rigidbody_2d");
			SetIcon<BoxCollider2DComponent>(registry, "collider_box_2d");
			SetIcon<CircleCollider2DComponent>(registry, "collider_circle_2d");
			SetIcon<PolygonCollider2DComponent>(registry, "collider_polygon_2d");
			SetIcon<RevoluteJoint2DComponent>(registry, "link");
			SetIcon<PrismaticJoint2DComponent>(registry, "link");
			SetIcon<WeldJoint2DComponent>(registry, "link");
			SetIcon<DistanceJoint2DComponent>(registry, "link");
			SetIcon<WheelJoint2DComponent>(registry, "link");
#endif
#endif
#if FUNKE_WITH_3D
			SetIcon<Transform3DComponent>(registry, "move");
			SetIcon<Camera3DComponent>(registry, "camera");
			SetIcon<CameraFollowRigComponent>(registry, "camera");
			SetIcon<MeshRendererComponent>(registry, "ui_mesh_3d");
			SetIcon<DirectionalLightComponent>(registry, "light_sun");
			SetIcon<PointLightComponent>(registry, "light_point");
			SetIcon<SpotLightComponent>(registry, "light_spot");
			SetIcon<PlanarReflectionComponent>(registry, "ui_planar_reflection");
			SetIcon<ReflectionProbeComponent>(registry, "ui_planar_reflection");
			SetIcon<LightProbeVolumeComponent>(registry, "light_point");
			SetIcon<ParticleSystem3DComponent>(registry, "particles");
			SetIcon<SkinnedMeshRendererComponent>(registry, "ui_skinned_mesh");
#if FUNKE_WITH_PHYSICS3D
			SetIcon<Rigidbody3DComponent>(registry, "rigidbody_3d");
			SetIcon<BoxCollider3DComponent>(registry, "collider_box_3d");
			SetIcon<SphereCollider3DComponent>(registry, "collider_sphere_3d");
			SetIcon<CapsuleCollider3DComponent>(registry, "collider_capsule_3d");
			SetIcon<MeshCollider3DComponent>(registry, "collider_mesh_3d");
			SetIcon<CharacterController3DComponent>(registry, "collider_capsule_3d");
			SetIcon<FixedJoint3DComponent>(registry, "link");
			SetIcon<HingeJoint3DComponent>(registry, "link");
			SetIcon<DistanceJoint3DComponent>(registry, "link");
#endif
#endif
		}
	}

	void RegisterBuiltInComponents(ComponentRegistry& registry) {
		using Funke::Codegen::RegisterComponent;
		using Funke::Codegen::DeclareConflict;
		using Funke::Codegen::DeclareDependency;
		namespace Internal = BuiltInComponentRegistrationInternal;

		Internal::RegisterGeneral(registry);
		Internal::RegisterRendering(registry);
#if FUNKE_WITH_PHYSICS2D
		{
			Internal::ModuleRegistrationScope module2D(registry, EngineModule::Physics2D);
			Internal::RegisterPhysics(registry);
		}
#endif
		Internal::RegisterAudio(registry);
		Internal::RegisterUIWidgets(registry);
		Internal::RegisterUILayout(registry);
#if FUNKE_WITH_2D
		Internal::Attach2DSerialization(registry);
#endif

		// HierarchyComponent is real but managed via Entity::SetParent;
		// users don't add it from the Add Component popup. Tagged so the
		// inspector hides it from the picker.
		RegisterComponent<HierarchyComponent>(registry, "Hierarchy", ComponentCategory::Tag);

		// ── Scripting ───────────────────────────────────────────────
		RegisterComponent<ScriptComponent>(registry, "Scripts",
			ComponentCategory::Component, "Scripting", "Scripts");

		// ── Conflicts ───────────────────────────────────────────────
#if FUNKE_WITH_2D
		// One renderer per entity (Tilemap2D adds its own conflicts in its package init).
		DeclareConflict<SpriteRendererComponent, ParticleSystem2DComponent>(registry);
		DeclareConflict<SpriteRendererComponent, ImageComponent>(registry);
		DeclareConflict<ImageComponent, ParticleSystem2DComponent>(registry);

		// One spatial transform per entity — UI rects and world-space transforms
		// occupy the same role and should not coexist on a single entity.


#endif
#if FUNKE_WITH_PHYSICS2D
		// One Box2D shape per entity — the rigidbody adopts whichever collider
		// is on the entity, and Scene::OnRigidBody2DComponentConstruct only
		// reaches for one. Layering two would leak a body.
		DeclareConflict<BoxCollider2DComponent, CircleCollider2DComponent>(registry);
		DeclareConflict<BoxCollider2DComponent, PolygonCollider2DComponent>(registry);
		DeclareConflict<CircleCollider2DComponent, PolygonCollider2DComponent>(registry);
#endif

		// Only one layout group per entity — they all rewrite the same
		// children's RectTransforms, so layering would produce frame-by-
		// frame fights between layout passes.
		DeclareConflict<HorizontalLayoutGroupComponent, VerticalLayoutGroupComponent>(registry);
		DeclareConflict<HorizontalLayoutGroupComponent, GridLayoutGroupComponent>(registry);
		DeclareConflict<VerticalLayoutGroupComponent, GridLayoutGroupComponent>(registry);

		// ── Dependencies ────────────────────────────────────────────
		DeclareDependency<ButtonComponent,     InteractableComponent>(registry);
		DeclareDependency<ButtonComponent,     RectTransform2DComponent>(registry);
		DeclareDependency<InputFieldComponent, InteractableComponent>(registry);
		DeclareDependency<InputFieldComponent, RectTransform2DComponent>(registry);
		DeclareDependency<ToggleComponent,     InteractableComponent>(registry);
		DeclareDependency<ToggleComponent,     RectTransform2DComponent>(registry);
		DeclareDependency<SliderComponent,     InteractableComponent>(registry);
		DeclareDependency<SliderComponent,     RectTransform2DComponent>(registry);
		DeclareDependency<DropdownComponent,   InteractableComponent>(registry);
		DeclareDependency<DropdownComponent,   RectTransform2DComponent>(registry);
		DeclareDependency<MaskComponent,       RectTransform2DComponent>(registry);

		// Tags (not user-addable)
		RegisterComponent<IdTag>(registry, "Id", ComponentCategory::Tag);
		RegisterComponent<StaticTag>(registry, "Static", ComponentCategory::Tag);
		RegisterComponent<DisabledTag>(registry, "Disabled", ComponentCategory::Tag);
		RegisterComponent<InheritedDisabledTag>(registry, "Inherited Disabled", ComponentCategory::Tag);
		RegisterComponent<DeadlyTag>(registry, "Deadly", ComponentCategory::Tag);

#if FUNKE_WITH_3D
		{
		// ── 3D ──────────────────────────────────────────────────────
		// Appended after the Tags so no older typeIdU32 shifts; a build without the module skips this block.
		Internal::ModuleRegistrationScope module3D(registry, EngineModule::ThreeD);
		Internal::Register3D(registry);
#if FUNKE_WITH_2D
		DeclareConflict<Transform3DComponent, Transform2DComponent>(registry);
#endif

		DeclareDependency<Camera3DComponent,         Transform3DComponent>(registry);
		DeclareDependency<MeshRendererComponent,     Transform3DComponent>(registry);
		DeclareDependency<DirectionalLightComponent, Transform3DComponent>(registry);
		DeclareDependency<PointLightComponent,       Transform3DComponent>(registry);
		DeclareDependency<SpotLightComponent,        Transform3DComponent>(registry);
		DeclareDependency<PlanarReflectionComponent, Transform3DComponent>(registry);
		DeclareDependency<ReflectionProbeComponent, Transform3DComponent>(registry);
		DeclareDependency<LightProbeVolumeComponent, Transform3DComponent>(registry);
		DeclareConflict<DirectionalLightComponent, PointLightComponent>(registry);
		DeclareConflict<DirectionalLightComponent, SpotLightComponent>(registry);
		DeclareConflict<PointLightComponent, SpotLightComponent>(registry);

#if FUNKE_WITH_PHYSICS3D
		// ── Physics 3D (Jolt) ───────────────────────────────────────
		// After the 3D slice for the same typeIdU32 reason. Transform3D already conflicts with
		// Transform2D, so these dependencies also keep the 2D and 3D physics stacks apart.
		{
			Internal::ModuleRegistrationScope physics3D(registry, EngineModule::Physics3D);
			Internal::RegisterPhysics3D(registry);
		}
		DeclareDependency<Rigidbody3DComponent,       Transform3DComponent>(registry);
		DeclareDependency<BoxCollider3DComponent,     Transform3DComponent>(registry);
		DeclareDependency<SphereCollider3DComponent,  Transform3DComponent>(registry);
		DeclareDependency<CapsuleCollider3DComponent, Transform3DComponent>(registry);
		DeclareDependency<MeshCollider3DComponent,    Transform3DComponent>(registry);
		DeclareDependency<CharacterController3DComponent, Transform3DComponent>(registry);
		DeclareDependency<FixedJoint3DComponent,      Transform3DComponent>(registry);
		DeclareDependency<HingeJoint3DComponent,      Transform3DComponent>(registry);
		DeclareDependency<DistanceJoint3DComponent,   Transform3DComponent>(registry);
		// The controller moves its own capsule; a body or collider on the same entity would block it.
		DeclareConflict<CharacterController3DComponent, Rigidbody3DComponent>(registry);
		DeclareConflict<CharacterController3DComponent, BoxCollider3DComponent>(registry);
		DeclareConflict<CharacterController3DComponent, SphereCollider3DComponent>(registry);
		DeclareConflict<CharacterController3DComponent, CapsuleCollider3DComponent>(registry);
		DeclareConflict<CharacterController3DComponent, MeshCollider3DComponent>(registry);
#endif

		// ── Particles 3D ────────────────────────────────────────────
		// After Physics3D for the same typeIdU32 reason.
		Internal::RegisterParticles3D(registry);
		DeclareDependency<ParticleSystem3DComponent, Transform3DComponent>(registry);
#if FUNKE_WITH_2D
		DeclareConflict<ParticleSystem3DComponent, ParticleSystem2DComponent>(registry);
#endif
		}
#endif

		// ── Animation ───────────────────────────────────────────────
		// Core (no module); after the 3D slices for the same typeIdU32 reason.
		Internal::RegisterAnimation(registry);

#if FUNKE_WITH_3D
		{
		// ── Skinned Mesh 3D ─────────────────────────────────────────
		// After Animation for the same typeIdU32 reason.
		Internal::ModuleRegistrationScope module3D(registry, EngineModule::ThreeD);
		Internal::RegisterSkinnedMesh3D(registry);
		DeclareDependency<SkinnedMeshRendererComponent, Transform3DComponent>(registry);
		DeclareConflict<SkinnedMeshRendererComponent, MeshRendererComponent>(registry);
		}
#endif

		// ── Localization ────────────────────────────────────────────
		// Core (no module); last for the same typeIdU32 reason.
		{
			PropertyDescriptor layer;
			layer.Name = "Mask";
			layer.DisplayName = "Layer";
			layer.Type = PropertyType::FlagEnum;
			layer.Metadata.IsPhysicsLayerMask = true;
			layer.Metadata.Tooltip = "Membership for this entity's physics body. Overrides individual 2D collider layers.";
			layer.Get = [](const Entity& e) {
				PropertyValue value;
				value.Type = PropertyType::FlagEnum;
				value.IntValue = static_cast<int64_t>(e.GetLayer());
				return value;
			};
			layer.Set = [](Entity& e, const PropertyValue& value) { e.SetLayer(static_cast<uint64_t>(value.IntValue)); };
			ComponentInfo info{ "Physics Layer", "Physics", ComponentCategory::Component };
			info.serializedName = "PhysicsLayer";
			info.properties.push_back(std::move(layer));
			info.serialize = [](Entity e) {
				Json::Value value = Json::Value::MakeObject();
				value.AddMember("mask", e.GetComponent<PhysicsLayerComponent>().Mask);
				return value;
			};
			info.deserialize = [](Entity e, const Json::Value& value) {
				if (const auto* mask = value.FindMember("mask")) e.SetLayer(mask->AsUInt64Or(1));
			};
			registry.Register<PhysicsLayerComponent>(std::move(info));
		}
		Internal::RegisterLocalization(registry);
		DeclareDependency<LocalizedTextComponent, TextRendererComponent>(registry);

		// ── Inspector order ─────────────────────────────────────────
		// Hidden data the editor writes when components are reordered by hand; last for the same typeIdU32 reason.
		{
			ComponentInfo info{ "Component Order", "General", ComponentCategory::Tag };
			info.serializedName = "ComponentOrder";
			info.serialize = [](Entity e) -> Json::Value {
				Json::Value order = Json::Value::MakeArray();
				for (const std::string& key : e.GetComponent<ComponentOrderComponent>().Order) order.Append(Json::Value(key));
				Json::Value value = Json::Value::MakeObject();
				value.AddMember("order", std::move(order));
				return value;
			};
			info.deserialize = [](Entity e, const Json::Value& value) {
				auto& component = e.GetComponent<ComponentOrderComponent>();
				component.Order.clear();
				const Json::Value* order = value.FindMember("order");
				if (!order || !order->IsArray()) return;
				for (const Json::Value& key : order->GetArray()) {
					if (key.IsString()) component.Order.push_back(key.AsStringOr());
				}
			};
			registry.Register<ComponentOrderComponent>(info);
		}

#if FUNKE_WITH_3D
		{
			Internal::ModuleRegistrationScope module3D(registry, EngineModule::ThreeD);
			Internal::RegisterCameraRig(registry);
			DeclareDependency<CameraFollowRigComponent, Camera3DComponent>(registry);
		}
#endif

		Internal::RegisterVideo(registry);

		// ── Module conflicts ────────────────────────────────────────
		// 2D and 3D components describe different worlds (Transform2D vs Transform3D, Box2D vs Jolt): one entity
		// carrying both would have half its components silently ignored. World transforms can host UI canvases.
		// Derived from the module tags so new module components inherit the rule.
		{
			std::vector<std::type_index> twoD;
			std::vector<std::type_index> threeD;
			registry.ForEachComponentInfo([&](const std::type_index& id, const ComponentInfo& info) {
				if (!info.engineModule || info.category != ComponentCategory::Component) return;
				(EngineModules::GetDimension(*info.engineModule) == EngineModule::TwoD ? twoD : threeD).push_back(id);
			});
			for (const std::type_index& a : twoD) {
				for (const std::type_index& b : threeD) {
					registry.DeclareConflict(a, b);
				}
			}
			const std::type_index rect = typeid(RectTransform2DComponent);
			#if FUNKE_WITH_2D
			for (const std::type_index& world : twoD)
				if (world != typeid(Transform2DComponent)) registry.DeclareConflict(world, rect);
#endif
			#if FUNKE_WITH_3D
			for (const std::type_index& world : threeD)
				if (world != typeid(Transform3DComponent)) registry.DeclareConflict(world, rect);
#endif
		}

		AssignBuiltInIcons(registry);

		// Debug check: conflict edges must be symmetric — asymmetry would silently break "Add Component" filtering.
		registry.ValidateConflictSymmetry();
	}
}

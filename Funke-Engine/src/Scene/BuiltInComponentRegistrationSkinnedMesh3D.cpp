#include "pch.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistrationHelpers.hpp"
#include "Scene/BuiltInComponentRegistrationShared.hpp"

#include "Assets/AssetKind.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Serialization/SceneSerializerShared.hpp"

#include <algorithm>
#include <cmath>
#include <string>

// SkinnedMeshRenderer. Its own slice, registered after Animation so no older typeIdU32 shifts.
namespace Funke::BuiltInComponentRegistrationInternal {
	namespace {
		using Json::Value;
		using SceneSerializerShared::GetBoolMember;
		using SceneSerializerShared::GetFloatMember;
		using SceneSerializerShared::GetIntMember;
		using SceneSerializerShared::GetStringMember;
		using SceneSerializerShared::GetUInt64Member;
		using SMR = SkinnedMeshRendererComponent;

		PropertyDescriptor MakeAssetRef(const char* name, const char* displayName, AssetKind kind, const char* tooltip,
			uint64_t SMR::* field, void (*invalidate)(uint64_t)) {
			PropertyDescriptor desc;
			desc.Name = name;
			desc.DisplayName = displayName;
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = kind;
			desc.Metadata.Tooltip = tooltip;
			desc.Get = [field](const Entity& e) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				v.UIntValue = e.GetComponent<SMR>().*field;
				return v;
			};
			desc.Set = [field, invalidate](Entity& e, const PropertyValue& v) {
				// Re-read on assignment so a file replaced moments ago is picked up.
				invalidate(v.UIntValue);
				auto& renderer = e.GetComponent<SMR>();
				renderer.*field = v.UIntValue;
			};
			return desc;
		}

		Value Serialize(Entity e) {
			const SMR& c = e.GetComponent<SMR>();
			Value v = Value::MakeObject();
			if (c.Model != 0) v.AddMember("model", Value(std::to_string(c.Model)));
			if (c.Material != 0) v.AddMember("material", Value(std::to_string(c.Material)));
			c.MaterialOverrides.Serialize(v);
			v.AddMember("color", UIColorToJson(c.Color));
			v.AddMember("lit", Value(c.Lit));
			v.AddMember("castShadows", Value(c.CastShadows));
			v.AddMember("clip", Value(c.Clip));
			v.AddMember("speed", Value(c.Speed));
			v.AddMember("loop", Value(c.Loop));
			v.AddMember("playOnAwake", Value(c.PlayOnAwake));
			v.AddMember("previewInEditMode", Value(c.PreviewInEditMode));
			// Only when changed: an older prefab without the keys would otherwise show every instance as overridden.
			const SMR d{};
			if (c.CullingMode != d.CullingMode) v.AddMember("cullingMode", Value(static_cast<int>(c.CullingMode)));
			if (c.DistanceRate != d.DistanceRate) v.AddMember("distanceRate", Value(static_cast<int>(c.DistanceRate)));
			if (c.HalfRateDistance != d.HalfRateDistance) v.AddMember("halfRateDistance", Value(c.HalfRateDistance));
			if (c.QuarterRateDistance != d.QuarterRateDistance) v.AddMember("quarterRateDistance", Value(c.QuarterRateDistance));
			if (c.RootMotion != d.RootMotion) v.AddMember("rootMotion", Value(static_cast<int>(c.RootMotion)));
			if (c.RootMotionBone != d.RootMotionBone) v.AddMember("rootMotionBone", Value(c.RootMotionBone));
			if (c.RootMotionXZ != d.RootMotionXZ) v.AddMember("rootMotionXZ", Value(c.RootMotionXZ));
			if (c.RootMotionY != d.RootMotionY) v.AddMember("rootMotionY", Value(c.RootMotionY));
			if (c.RootMotionYaw != d.RootMotionYaw) v.AddMember("rootMotionYaw", Value(c.RootMotionYaw));
			if (!c.MorphWeights.empty()) {
				Value weights = Value::MakeObject();
				for (const auto& weight : c.MorphWeights) weights.AddMember(weight.Name, Value(weight.Weight));
				v.AddMember("morphWeights", std::move(weights));
			}
			return v;
		}

		void Deserialize(Entity e, const Value& v) {
			SMR& c = e.GetComponent<SMR>();
			const SMR d{};
			c.Model = GetUInt64Member(v, "model", 0);
			c.Material = GetUInt64Member(v, "material", 0);
			c.MaterialOverrides.Deserialize(v, c.Model);
			const Value* color = v.FindMember("color");
			c.Color = color ? UIColorFromJson(*color, d.Color) : d.Color;
			c.Lit = GetBoolMember(v, "lit", d.Lit);
			c.CastShadows = GetBoolMember(v, "castShadows", d.CastShadows);
			c.Clip = GetStringMember(v, "clip", d.Clip);
			c.Speed = GetFloatMember(v, "speed", d.Speed);
			c.Loop = GetBoolMember(v, "loop", d.Loop);
			c.PlayOnAwake = GetBoolMember(v, "playOnAwake", d.PlayOnAwake);
			c.PreviewInEditMode = GetBoolMember(v, "previewInEditMode", d.PreviewInEditMode);
			const int culling = GetIntMember(v, "cullingMode", static_cast<int>(d.CullingMode));
			c.CullingMode = culling >= 0 && culling <= static_cast<int>(AnimationCullingMode::CullCompletely)
				? static_cast<AnimationCullingMode>(culling) : d.CullingMode;
			const int rate = GetIntMember(v, "distanceRate", static_cast<int>(d.DistanceRate));
			c.DistanceRate = rate >= 0 && rate <= static_cast<int>(AnimationDistanceRate::Custom)
				? static_cast<AnimationDistanceRate>(rate) : d.DistanceRate;
			c.HalfRateDistance = std::max(GetFloatMember(v, "halfRateDistance", d.HalfRateDistance), 0.0f);
			c.QuarterRateDistance = std::max(GetFloatMember(v, "quarterRateDistance", d.QuarterRateDistance), 0.0f);
			const int rootMotion = GetIntMember(v, "rootMotion", static_cast<int>(d.RootMotion));
			c.RootMotion = rootMotion >= 0 && rootMotion <= static_cast<int>(RootMotionMode::InPlace)
				? static_cast<RootMotionMode>(rootMotion) : d.RootMotion;
			c.RootMotionBone = GetStringMember(v, "rootMotionBone", d.RootMotionBone);
			c.RootMotionXZ = GetBoolMember(v, "rootMotionXZ", d.RootMotionXZ);
			c.RootMotionY = GetBoolMember(v, "rootMotionY", d.RootMotionY);
			c.RootMotionYaw = GetBoolMember(v, "rootMotionYaw", d.RootMotionYaw);
			c.MorphWeights.clear();
			if (const Value* weights = v.FindMember("morphWeights"); weights && weights->IsObject()) {
				for (const auto& [name, weight] : weights->GetObject()) {
					const float value = static_cast<float>(weight.AsDoubleOr(0.0));
					if (std::isfinite(value)) c.SetMorphWeight(name, value);
				}
			}
		}

		bool UsesRootMotion(const Entity& e) { return e.GetComponent<SMR>().RootMotion != RootMotionMode::Off; }
	}

	void RegisterSkinnedMesh3D(ComponentRegistry& registry) {
		ComponentInfo info{ "Skinned Mesh Renderer", "3D", ComponentCategory::Component };
		info.serializedName = "SkinnedMeshRenderer";
		info.properties = {
			MakeAssetRef("Model", "Model", AssetKind::Mesh,
				"An animated model (.fbx, .gltf, .glb) with a skin or node animation. Other meshes draw in their rest pose.",
				&SMR::Model, &MeshLibrary::Invalidate),
			MakeAssetRef("Material", "Material", AssetKind::Material,
				"A whole-model override. None uses slot overrides/imported materials.", &SMR::Material, &MaterialLibrary::Invalidate),
			Properties::Make("Color", "Color", &SMR::Color, Properties::Meta::Tooltip("Tint multiplied into the material's base color.")),
			Properties::Make("Lit", "Lit", &SMR::Lit,
				Properties::Meta::EnabledIf([](const Entity& e) { return e.GetComponent<SMR>().Material == 0; })
					.WithTooltip("Only used without a material; a material's own Lit flag wins.")),
			Properties::Make("CastShadows", "Cast Shadows", &SMR::CastShadows),

			Properties::Make("Clip", "Clip", &SMR::Clip,
				Properties::Meta::Header("Animation").WithTooltip("Name of the model's clip to play; empty plays its first clip.")),
			Properties::Make("Speed", "Speed", &SMR::Speed,
				Properties::Meta::DragSpeed(0.01f).WithTooltip("Playback rate; negative plays backwards.")),
			Properties::Make("Loop", "Loop", &SMR::Loop),
			Properties::Make("PlayOnAwake", "Play On Awake", &SMR::PlayOnAwake),
			Properties::Make("PreviewInEditMode", "Preview In Edit Mode", &SMR::PreviewInEditMode,
				Properties::Meta::Tooltip("Plays the clip in the editor outside Play mode.")),

			WithEnumLabels(Properties::Make("RootMotion", "Root Motion", &SMR::RootMotion,
				Properties::Meta::Header("Root Motion").WithTooltip("The root bone's animated movement: Off shows it in the pose. "
					"Apply moves the entity (a Character Controller 3D or Rigidbody 3D on it or a parent, else the Animator's entity, "
					"else this one) in FixedUpdate. Script only hands it to scripts (RootMotionDeltaPosition / Yaw). "
					"In Place drops it, so the clip plays on the spot. Also applies when an Animator plays the clips.")),
				{ "Off", "Apply", "Script", "In Place" }),
			Properties::Make("RootMotionBone", "Root Bone", &SMR::RootMotionBone,
				Properties::Meta::EnabledIf(UsesRootMotion).WithTooltip("Model node whose motion is extracted; empty uses the skeleton's top joint.")),
			Properties::Make("RootMotionXZ", "Horizontal (XZ)", &SMR::RootMotionXZ,
				Properties::Meta::EnabledIf(UsesRootMotion).WithTooltip("Extracts movement along the ground.")),
			Properties::Make("RootMotionY", "Vertical (Y)", &SMR::RootMotionY,
				Properties::Meta::EnabledIf(UsesRootMotion).WithTooltip("Extracts up/down movement (jumps, stairs). "
					"A Character Controller 3D ignores it: its gravity owns the height.")),
			Properties::Make("RootMotionYaw", "Turning (Yaw)", &SMR::RootMotionYaw,
				Properties::Meta::EnabledIf(UsesRootMotion).WithTooltip("Extracts turning about the up axis; the entity turns instead of the pose.")),

			WithEnumLabels(Properties::Make("CullingMode", "Culling Mode", &SMR::CullingMode,
				Properties::Meta::Header("Optimization").WithTooltip("Outside the game camera's view: Always Animate keeps going, "
					"Cull Pose keeps the play head running but skins no new pose, Cull Completely pauses.")),
				{ "Always Animate", "Cull Pose", "Cull Completely" }),
			WithEnumLabels(Properties::Make("DistanceRate", "Distance Rate", &SMR::DistanceRate,
				Properties::Meta::Tooltip("Skins a new pose only every 2nd / 4th frame far from the game camera; the play head keeps its "
					"exact time. Project Setting follows Project Settings > Graphics > Animation.")),
				{ "Project Setting", "Off", "Custom" }),
			Properties::Make("HalfRateDistance", "Half Rate From", &SMR::HalfRateDistance,
				Properties::Meta::DragSpeed(0.5f).WithDragMin(0.0).WithTooltip("World units from the camera from which the pose updates every 2nd frame.")
					.WithEnabledIf([](const Entity& e) { return e.GetComponent<SMR>().DistanceRate == AnimationDistanceRate::Custom; })),
			Properties::Make("QuarterRateDistance", "Quarter Rate From", &SMR::QuarterRateDistance,
				Properties::Meta::DragSpeed(0.5f).WithDragMin(0.0).WithTooltip("World units from the camera from which the pose updates every 4th frame.")
					.WithEnabledIf([](const Entity& e) { return e.GetComponent<SMR>().DistanceRate == AnimationDistanceRate::Custom; })),
		};
		info.serialize = Serialize;
		info.deserialize = Deserialize;
		registry.Register<SMR>(info);
		Codegen::RegisterPrefixByteEmplacer<SMR>(registry, offsetof(SMR, MaterialOverrides), false);
	}
}

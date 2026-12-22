#include "pch.hpp"
#include "Scene/CameraOutputRegistration.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistrationHelpers.hpp"
#include "Scene/BuiltInComponentRegistrationShared.hpp"

#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/PlanarReflectionComponent.hpp"
#include "Components/Graphics/ReflectionProbeComponent.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Assets/AssetKind.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Scene/SceneManager.hpp"

#include <charconv>
#include <string>

// 3D components: Transform3D, Camera3D, MeshRenderer, DirectionalLight, PointLight, SpotLight. Registered last so the
// sequential typeIdU32 of every older component stays unchanged (see BuiltInComponentRegistration.cpp).
namespace Funke::BuiltInComponentRegistrationInternal {
	namespace {
		void Vec3ToJson(const Vec3& v, const char* x, const char* y, const char* z, Json::Value& target) {
			target.AddMember(x, Json::Value(v.x));
			target.AddMember(y, Json::Value(v.y));
			target.AddMember(z, Json::Value(v.z));
		}

		Color ReadColor(const Json::Value& v, const char* key, const Color& fallback) {
			const Json::Value* m = v.FindMember(key);
			return m ? UIColorFromJson(*m, fallback) : fallback;
		}

		PropertyDescriptor MakeMaterialRef() {
			PropertyDescriptor desc;
			desc.Name = "Material";
			desc.DisplayName = "Material";
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = AssetKind::Material;
			desc.Metadata.Tooltip = "A whole-model override. None uses slot overrides/imported materials, or the default material for primitives.";
			desc.Get = [](const Entity& e) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				v.UIntValue = e.GetComponent<MeshRendererComponent>().Material;
				return v;
			};
			desc.Set = [](Entity& e, const PropertyValue& v) {
				// Re-read on assignment so a material created moments ago (or edited on disk) is picked up.
				MaterialLibrary::Invalidate(v.UIntValue);
				e.GetComponent<MeshRendererComponent>().Material = v.UIntValue;
			};
			return desc;
		}

		PropertyDescriptor MakeSkyboxMaterialRef() {
			PropertyDescriptor desc;
			desc.Name = "SkyboxMaterial";
			desc.DisplayName = "Skybox Material";
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = AssetKind::Material;
			desc.Metadata.Tooltip = "A .material whose shader targets Skybox (e.g. the built-in Gradient, 6-Sided or Panoramic "
				"sky shaders). None draws the gradient from the colors below.";
			desc.Metadata.EnabledIfFn = [](const Entity& e) {
				return e.GetComponent<Camera3DComponent>().Background == CameraBackground::Skybox;
			};
			desc.Get = [](const Entity& e) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				v.UIntValue = e.GetComponent<Camera3DComponent>().SkyboxMaterial;
				return v;
			};
			desc.Set = [](Entity& e, const PropertyValue& v) {
				MaterialLibrary::Invalidate(v.UIntValue);
				e.GetComponent<Camera3DComponent>().SkyboxMaterial = v.UIntValue;
			};
			return desc;
		}

		PropertyDescriptor MakeCustomMeshRef(bool useFar = false) {
			PropertyDescriptor desc;
			desc.Name = useFar ? "FarMesh" : "CustomMesh";
			desc.DisplayName = useFar ? "Far Mesh" : "Custom Mesh";
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = AssetKind::Mesh;
			desc.Metadata.Tooltip = "A mesh asset (.obj, .fbx, .gltf, .glb). Choose None to draw the primitive.";
			if (useFar) desc.Metadata.Tooltip = "Optional lower-detail mesh. None disables distance switching.";
			desc.Get = [useFar](const Entity& e) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				const auto& renderer = e.GetComponent<MeshRendererComponent>();
				v.UIntValue = useFar ? renderer.FarMesh : renderer.CustomMesh;
				return v;
			};
			desc.Set = [useFar](Entity& e, const PropertyValue& v) {
				// Re-read on assignment so a file replaced moments ago is picked up.
				MeshLibrary::Invalidate(v.UIntValue);
				auto& renderer = e.GetComponent<MeshRendererComponent>();
				if (useFar) renderer.FarMesh = v.UIntValue;
				else renderer.CustomMesh = v.UIntValue;
			};
			return desc;
		}

		bool IsSkybox(const Entity& e) {
			return e.GetComponent<Camera3DComponent>().Background == CameraBackground::Skybox;
		}

		bool IsFogOn(const Entity& e) {
			return e.GetComponent<Camera3DComponent>().FogEnabled;
		}

		bool IsVolumetricFogOn(const Entity& e) {
			return e.GetComponent<Camera3DComponent>().VolumetricFog;
		}

		bool IsEnvironmentLit(const Entity& e) {
			return e.GetComponent<Camera3DComponent>().EnvironmentLighting;
		}

		PropertyDescriptor MakeEnvironmentMapRef() {
			PropertyDescriptor desc;
			desc.Name = "EnvironmentMap";
			desc.DisplayName = "Environment Map";
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = AssetKind::Texture;
			desc.Metadata.Tooltip = "An equirectangular (2:1) panorama to light and reflect: .hdr is read as linear HDR, "
				"PNG/JPG as sRGB. None captures the camera's sky instead.";
			desc.Metadata.EnabledIfFn = IsEnvironmentLit;
			desc.Get = [](const Entity& e) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				v.UIntValue = e.GetComponent<Camera3DComponent>().EnvironmentMap;
				return v;
			};
			desc.Set = [](Entity& e, const PropertyValue& v) {
				e.GetComponent<Camera3DComponent>().EnvironmentMap = v.UIntValue;
			};
			return desc;
		}
	}

	void Register3D(ComponentRegistry& registry) {
		// ── Transform 3D ─────────────────────────────────────────────
		ComponentInfo transformInfo{ "Transform 3D", "3D", ComponentCategory::Component };
		transformInfo.serializedName = "Transform3D";
		transformInfo.properties = {
			Properties::Make("Position", "Position", &Transform3DComponent::Position),
			Properties::Make("Rotation", "Rotation", &Transform3DComponent::Rotation, Properties::Meta::DragSpeed(1.0f).WithRotation()),
			Properties::Make("Scale", "Scale", &Transform3DComponent::Scale),
		};
		transformInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<Transform3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			Vec3ToJson(c.Position, "posX", "posY", "posZ", v);
			Vec3ToJson(c.Rotation, "rotX", "rotY", "rotZ", v);
			Vec3ToJson(c.Scale, "scaleX", "scaleY", "scaleZ", v);
			return v;
		};
		transformInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<Transform3DComponent>();
			const Transform3DComponent d{};
			c.Position = { ReadFloat(v, "posX", d.Position.x), ReadFloat(v, "posY", d.Position.y), ReadFloat(v, "posZ", d.Position.z) };
			c.Rotation = { ReadFloat(v, "rotX", d.Rotation.x), ReadFloat(v, "rotY", d.Rotation.y), ReadFloat(v, "rotZ", d.Rotation.z) };
			c.Scale = { ReadFloat(v, "scaleX", d.Scale.x), ReadFloat(v, "scaleY", d.Scale.y), ReadFloat(v, "scaleZ", d.Scale.z) };
			c.WorldMatrix = c.GetLocalMatrix();
		};
		// Before other components, so 2D construct hooks see the entity is 3D instead of adopting a Transform2D.
		transformInfo.serializeFirst = true;
		registry.Register<Transform3DComponent>(transformInfo);
		// C# mirrors NativeTransform3D up to the local-matrix cache; payload adds rebuild the cache.
		Codegen::RegisterPrefixByteEmplacer<Transform3DComponent>(registry, offsetof(Transform3DComponent, CachedLocalMatrix));

		// ── Camera 3D ────────────────────────────────────────────────
		ComponentInfo cameraInfo{ "Camera 3D", "3D", ComponentCategory::Component };
		cameraInfo.serializedName = "Camera3D";
		cameraInfo.properties = {
			Properties::Make("PostProcessingEnabled", "Post Processing", &Camera3DComponent::PostProcessingEnabled),
			Properties::Make("Projection", "Projection", &Camera3DComponent::Projection),
			Properties::Make("FieldOfView", "Field Of View", &Camera3DComponent::FieldOfView,
				Properties::Meta::Clamp(1.0, 179.0, 0.5f).WithEnabledIf([](const Entity& e) {
					return e.GetComponent<Camera3DComponent>().Projection == CameraProjection::Perspective;
				})),
			Properties::Make("OrthographicSize", "Orthographic Size", &Camera3DComponent::OrthographicSize,
				Properties::Meta::Clamp(0.001, 100000.0, 0.05f).WithEnabledIf([](const Entity& e) {
					return e.GetComponent<Camera3DComponent>().Projection == CameraProjection::Orthographic;
				})),
			Properties::Make("NearClip", "Near Clip", &Camera3DComponent::NearClip, Properties::Meta::Clamp(0.0001, 100000.0, 0.01f)),
			Properties::Make("FarClip", "Far Clip", &Camera3DComponent::FarClip, Properties::Meta::Clamp(0.001, 1000000.0, 1.0f)),
			Properties::Make("Background", "Background", &Camera3DComponent::Background,
				Properties::Meta::Tooltip("Skybox draws the Skybox Material, or a procedural gradient sky without one; "
					"Solid Color clears to Clear Color.")),
			Properties::Make("ClearColor", "Clear Color", &Camera3DComponent::ClearColor,
				Properties::Meta::EnabledIf([](const Entity& e) { return !IsSkybox(e); })),
			MakeSkyboxMaterialRef(),
			Properties::Make("SkyTopColor", "Sky Top", &Camera3DComponent::SkyTopColor,
				Properties::Meta::EnabledIf(IsSkybox)),
			Properties::Make("SkyHorizonColor", "Sky Horizon", &Camera3DComponent::SkyHorizonColor,
				Properties::Meta::EnabledIf(IsSkybox)),
			Properties::Make("SkyGroundColor", "Sky Ground", &Camera3DComponent::SkyGroundColor,
				Properties::Meta::EnabledIf(IsSkybox)),
			Properties::Make("SunSize", "Sun Size", &Camera3DComponent::SunSize,
				Properties::Meta::Clamp(0.0, 45.0, 0.05f).WithEnabledIf(IsSkybox)
					.WithTooltip("Angular radius in degrees of the sun disc drawn towards the main Directional Light; 0 hides it.")),
			Properties::Make("SkyAmbient", "Sky Ambient", &Camera3DComponent::SkyAmbient,
				Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithEnabledIf(IsSkybox)
					.WithTooltip("How strongly the sky colors light meshes from all directions.")),
			Properties::Make("AmbientFromSkybox", "Ambient From Skybox", &Camera3DComponent::AmbientFromSkybox,
				Properties::Meta::Tooltip("Light meshes with the Skybox Material's colors (gradient colors, or the averaged "
					"panorama / cube faces) instead of Sky Top / Horizon / Ground.")
					.WithEnabledIf([](const Entity& e) { return IsSkybox(e) && e.GetComponent<Camera3DComponent>().SkyboxMaterial != 0; })),
			Properties::Make("EnvironmentLighting", "Environment Lighting", &Camera3DComponent::EnvironmentLighting,
				Properties::Meta::Tooltip("Image-based lighting: ambient light and reflections come from the Environment Map, "
					"or the camera's sky captured into a cubemap, blurred by each material's roughness. Replaces the "
					"Sky Ambient gradient. A Solid Color camera without a map keeps the gradient.")),
			MakeEnvironmentMapRef(),
			Properties::Make("EnvironmentIntensity", "Environment Intensity", &Camera3DComponent::EnvironmentIntensity,
				Properties::Meta::Clamp(0.0, 16.0, 0.01f).WithEnabledIf(IsEnvironmentLit)
					.WithTooltip("Multiplier on the environment's light (1 = the sky as drawn).")),
			Properties::Make("EnvironmentRotation", "Environment Rotation", &Camera3DComponent::EnvironmentRotation,
				Properties::Meta::Clamp(0.0, 360.0, 0.5f).WithEnabledIf([](const Entity& e) {
					return IsEnvironmentLit(e) && e.GetComponent<Camera3DComponent>().EnvironmentMap != 0;
				}).WithTooltip("Degrees around the vertical axis, like the Panoramic Sky's rotation.")),
			Properties::Make("EnvironmentRefreshInterval", "Environment Refresh", &Camera3DComponent::EnvironmentRefreshInterval,
				Properties::Meta::Clamp(0.0, 3600.0, 0.05f).WithEnabledIf(IsEnvironmentLit)
					.WithTooltip("Seconds between recaptures of a sky shader that animates on its own (clouds over time). "
						"0 recaptures only when the sky's colors, material, sun or map change.")),
			Properties::Make("FogEnabled", "Fog", &Camera3DComponent::FogEnabled,
				Properties::Meta::Tooltip("Meshes fade into Fog Color with distance; materials can opt out (a sky dome).")),
			Properties::Make("FogColor", "Fog Color", &Camera3DComponent::FogColor,
				Properties::Meta::EnabledIf(IsFogOn).WithTooltip("Match the sky's horizon so distant geometry dissolves into it.")),
			Properties::Make("FogStart", "Fog Start", &Camera3DComponent::FogStart,
				Properties::Meta::Clamp(0.0, 100000.0, 0.5f).WithEnabledIf(IsFogOn).WithTooltip("Distance where the fog begins.")),
			Properties::Make("FogEnd", "Fog End", &Camera3DComponent::FogEnd,
				Properties::Meta::Clamp(0.0, 100000.0, 0.5f).WithEnabledIf(IsFogOn).WithTooltip("Distance where meshes are fully fogged.")),
			Properties::Make("VolumetricFog", "Volumetric Fog", &Camera3DComponent::VolumetricFog,
				Properties::Meta::Tooltip("Air that catches light: sun shafts through shadows and a glow around point and spot lights. "
					"Quality is set in Project Settings, Graphics.")),
			Properties::Make("VolumetricFogColor", "Volumetric Color", &Camera3DComponent::VolumetricFogColor,
				Properties::Meta::EnabledIf(IsVolumetricFogOn)),
			Properties::Make("VolumetricDensity", "Volumetric Density", &Camera3DComponent::VolumetricDensity,
				Properties::Meta::Clamp(0.0, 10.0, 0.001f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("How much light the air catches per world unit. 0.02 to 0.05 is dusty air, 0.3 thick fog.")),
			Properties::Make("VolumetricHeight", "Volumetric Base Height", &Camera3DComponent::VolumetricHeight,
				Properties::Meta::Clamp(-100000.0, 100000.0, 0.1f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("World height up to which the fog has its full density.")),
			Properties::Make("VolumetricHeightFalloff", "Volumetric Height Falloff", &Camera3DComponent::VolumetricHeightFalloff,
				Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("How fast the fog thins out above Base Height; 0 keeps the same density everywhere.")),
			Properties::Make("VolumetricAnisotropy", "Volumetric Anisotropy", &Camera3DComponent::VolumetricAnisotropy,
				Properties::Meta::Clamp(-0.95, 0.95, 0.01f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("Above 0, fog glows most when looking towards the light; 0 scatters evenly; below 0 it glows with the light behind the camera.")),
			Properties::Make("VolumetricLightIntensity", "Volumetric Light Intensity", &Camera3DComponent::VolumetricLightIntensity,
				Properties::Meta::Clamp(0.0, 16.0, 0.01f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("Multiplier on the light of the sun, point and spot lights in the fog.")),
			Properties::Make("VolumetricAmbient", "Volumetric Ambient", &Camera3DComponent::VolumetricAmbient,
				Properties::Meta::Clamp(0.0, 16.0, 0.01f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("How much of the ambient light brightens the fog. Ambient light is not shadowed; keep it low indoors.")),
			Properties::Make("VolumetricDistance", "Volumetric Distance", &Camera3DComponent::VolumetricDistance,
				Properties::Meta::Clamp(1.0, 1000.0, 0.5f).WithEnabledIf(IsVolumetricFogOn).WithTooltip("World units from the camera that the fog covers.")),
		};
		AddCameraOutputProperties<Camera3DComponent>(cameraInfo);
		cameraInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<Camera3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			WriteCameraOutput(v, c.Output);
			v.AddMember("projection", Json::Value(static_cast<int>(c.Projection)));
			if (!c.PostProcessingEnabled) v.AddMember("postProcessing", Json::Value(false));
			v.AddMember("fov", Json::Value(c.FieldOfView));
			v.AddMember("orthoSize", Json::Value(c.OrthographicSize));
			v.AddMember("near", Json::Value(c.NearClip));
			v.AddMember("far", Json::Value(c.FarClip));
			v.AddMember("background", Json::Value(static_cast<int>(c.Background)));
			v.AddMember("clearColor", UIColorToJson(c.ClearColor));
			v.AddMember("skyTop", UIColorToJson(c.SkyTopColor));
			v.AddMember("skyHorizon", UIColorToJson(c.SkyHorizonColor));
			v.AddMember("skyGround", UIColorToJson(c.SkyGroundColor));
			v.AddMember("sunSize", Json::Value(c.SunSize));
			v.AddMember("skyAmbient", Json::Value(c.SkyAmbient));
			if (c.SkyboxMaterial != 0) {
				v.AddMember("skyboxMaterial", Json::Value(std::to_string(c.SkyboxMaterial)));
			}
			if (c.AmbientFromSkybox) {
				v.AddMember("ambientFromSkybox", Json::Value(true));
			}
			v.AddMember("fog", Json::Value(c.FogEnabled));
			v.AddMember("fogColor", UIColorToJson(c.FogColor));
			v.AddMember("fogStart", Json::Value(c.FogStart));
			v.AddMember("fogEnd", Json::Value(c.FogEnd));
			// Written only when set, so prefabs saved before environment lighting don't show overrides.
			const Camera3DComponent d{};
			if (c.EnvironmentLighting) v.AddMember("environmentLighting", Json::Value(true));
			if (c.EnvironmentMap != 0) v.AddMember("environmentMap", Json::Value(std::to_string(c.EnvironmentMap)));
			if (c.EnvironmentIntensity != d.EnvironmentIntensity) v.AddMember("environmentIntensity", Json::Value(c.EnvironmentIntensity));
			if (c.EnvironmentRotation != d.EnvironmentRotation) v.AddMember("environmentRotation", Json::Value(c.EnvironmentRotation));
			if (c.EnvironmentRefreshInterval != d.EnvironmentRefreshInterval) {
				v.AddMember("environmentRefreshInterval", Json::Value(c.EnvironmentRefreshInterval));
			}
			if (c.VolumetricFog) v.AddMember("volumetricFog", Json::Value(true));
			if (c.VolumetricFogColor != d.VolumetricFogColor) v.AddMember("volumetricColor", UIColorToJson(c.VolumetricFogColor));
			if (c.VolumetricDensity != d.VolumetricDensity) v.AddMember("volumetricDensity", Json::Value(c.VolumetricDensity));
			if (c.VolumetricHeight != d.VolumetricHeight) v.AddMember("volumetricHeight", Json::Value(c.VolumetricHeight));
			if (c.VolumetricHeightFalloff != d.VolumetricHeightFalloff) v.AddMember("volumetricHeightFalloff", Json::Value(c.VolumetricHeightFalloff));
			if (c.VolumetricAnisotropy != d.VolumetricAnisotropy) v.AddMember("volumetricAnisotropy", Json::Value(c.VolumetricAnisotropy));
			if (c.VolumetricLightIntensity != d.VolumetricLightIntensity) v.AddMember("volumetricLightIntensity", Json::Value(c.VolumetricLightIntensity));
			if (c.VolumetricAmbient != d.VolumetricAmbient) v.AddMember("volumetricAmbient", Json::Value(c.VolumetricAmbient));
			if (c.VolumetricDistance != d.VolumetricDistance) v.AddMember("volumetricDistance", Json::Value(c.VolumetricDistance));
			return v;
		};
		cameraInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<Camera3DComponent>();
			const Camera3DComponent d{};
			c.Output = ReadCameraOutput(v);
			c.Projection = ReadEnum(v, "projection", d.Projection, static_cast<int>(CameraProjection::Orthographic));
			c.PostProcessingEnabled = ReadBool(v, "postProcessing", d.PostProcessingEnabled);
			c.FieldOfView = ReadFloat(v, "fov", d.FieldOfView);
			c.OrthographicSize = ReadFloat(v, "orthoSize", d.OrthographicSize);
			c.NearClip = ReadFloat(v, "near", d.NearClip);
			c.FarClip = ReadFloat(v, "far", d.FarClip);
			c.ClearColor = ReadColor(v, "clearColor", d.ClearColor);
			// Cameras saved before the sky existed keep their solid clear color; an empty object (Reset) gets the defaults.
			const CameraBackground fallbackBackground = v.FindMember("clearColor") ? CameraBackground::SolidColor : d.Background;
			c.Background = ReadEnum(v, "background", fallbackBackground, static_cast<int>(CameraBackground::SolidColor));
			c.SkyTopColor = ReadColor(v, "skyTop", d.SkyTopColor);
			c.SkyHorizonColor = ReadColor(v, "skyHorizon", d.SkyHorizonColor);
			c.SkyGroundColor = ReadColor(v, "skyGround", d.SkyGroundColor);
			c.SunSize = ReadFloat(v, "sunSize", d.SunSize);
			c.SkyAmbient = ReadFloat(v, "skyAmbient", d.SkyAmbient);
			c.SkyboxMaterial = ReadGuid(v, "skyboxMaterial");
			const Json::Value* ambientFromSkybox = v.FindMember("ambientFromSkybox");
			c.AmbientFromSkybox = ambientFromSkybox && ambientFromSkybox->AsBoolOr(false);
			c.FogEnabled = ReadBool(v, "fog", d.FogEnabled);
			c.FogColor = ReadColor(v, "fogColor", d.FogColor);
			c.FogStart = ReadFloat(v, "fogStart", d.FogStart);
			c.FogEnd = ReadFloat(v, "fogEnd", d.FogEnd);
			c.EnvironmentLighting = ReadBool(v, "environmentLighting", d.EnvironmentLighting);
			c.EnvironmentMap = ReadGuid(v, "environmentMap");
			c.EnvironmentIntensity = std::max(ReadFloat(v, "environmentIntensity", d.EnvironmentIntensity), 0.0f);
			c.EnvironmentRotation = ReadFloat(v, "environmentRotation", d.EnvironmentRotation);
			c.EnvironmentRefreshInterval = std::max(ReadFloat(v, "environmentRefreshInterval", d.EnvironmentRefreshInterval), 0.0f);
			c.VolumetricFog = ReadBool(v, "volumetricFog", d.VolumetricFog);
			c.VolumetricFogColor = ReadColor(v, "volumetricColor", d.VolumetricFogColor);
			c.VolumetricDensity = std::clamp(ReadFloat(v, "volumetricDensity", d.VolumetricDensity), 0.0f, 10.0f);
			c.VolumetricHeight = std::clamp(ReadFloat(v, "volumetricHeight", d.VolumetricHeight), -100000.0f, 100000.0f);
			c.VolumetricHeightFalloff = std::clamp(ReadFloat(v, "volumetricHeightFalloff", d.VolumetricHeightFalloff), 0.0f, 10.0f);
			c.VolumetricAnisotropy = std::clamp(ReadFloat(v, "volumetricAnisotropy", d.VolumetricAnisotropy), -0.95f, 0.95f);
			c.VolumetricLightIntensity = std::clamp(ReadFloat(v, "volumetricLightIntensity", d.VolumetricLightIntensity), 0.0f, 16.0f);
			c.VolumetricAmbient = std::clamp(ReadFloat(v, "volumetricAmbient", d.VolumetricAmbient), 0.0f, 16.0f);
			c.VolumetricDistance = std::clamp(ReadFloat(v, "volumetricDistance", d.VolumetricDistance), 1.0f, 1000.0f);
		};
		registry.Register<Camera3DComponent>(cameraInfo);

		// ── Mesh Renderer ────────────────────────────────────────────
		ComponentInfo meshInfo{ "Mesh Renderer", "3D", ComponentCategory::Component };
		meshInfo.serializedName = "MeshRenderer";
		meshInfo.properties = {
			Properties::Make("Mesh", "Mesh", &MeshRendererComponent::Mesh,
				Properties::Meta::EnabledIf([](const Entity& e) { return e.GetComponent<MeshRendererComponent>().CustomMesh == 0; })
					.WithTooltip("Built-in primitive; only used without a Custom Mesh.")),
			MakeCustomMeshRef(),
			MakeMaterialRef(),
			Properties::Make("Color", "Color", &MeshRendererComponent::Color,
				Properties::Meta::Tooltip("Tint multiplied into the material's base color.")),
			Properties::Make("Lit", "Lit", &MeshRendererComponent::Lit,
				Properties::Meta::EnabledIf([](const Entity& e) { return e.GetComponent<MeshRendererComponent>().Material == 0; })
					.WithTooltip("Only used without a material; a material's own Lit flag wins.")),
			Properties::Make("CastShadows", "Cast Shadows", &MeshRendererComponent::CastShadows),
			MakeCustomMeshRef(true),
			Properties::Make("LodDistance", "LOD Distance", &MeshRendererComponent::LodDistance, Properties::Meta::Clamp(0.01, 1000000, 0.1f)),
			Properties::Make("LodHysteresis", "LOD Hysteresis", &MeshRendererComponent::LodHysteresis, Properties::Meta::Clamp(0, 1000000, 0.1f)),
			Properties::Make("DebugLod", "Show LOD Colors", &MeshRendererComponent::DebugLod,
				Properties::Meta::Tooltip("Green for the base mesh, orange for the distant mesh.")),
		};
		meshInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<MeshRendererComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("mesh", Json::Value(static_cast<int>(c.Mesh)));
			if (c.CustomMesh != 0) {
				v.AddMember("customMesh", Json::Value(std::to_string(c.CustomMesh)));
			}
			if (c.Material != 0) {
				v.AddMember("material", Json::Value(std::to_string(c.Material)));
			}
			c.MaterialOverrides.Serialize(v);
			if (c.FarMesh || c.LodDistance != 30.0f || c.LodHysteresis != 2.0f || c.DebugLod) {
				v.AddMember("farMesh", Json::Value(std::to_string(c.FarMesh)));
				v.AddMember("lodDistance", Json::Value(c.LodDistance));
				v.AddMember("lodHysteresis", Json::Value(c.LodHysteresis));
				v.AddMember("debugLod", Json::Value(c.DebugLod));
			}
			v.AddMember("color", UIColorToJson(c.Color));
			v.AddMember("lit", Json::Value(c.Lit));
			v.AddMember("castShadows", Json::Value(c.CastShadows));
			return v;
		};
		meshInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<MeshRendererComponent>();
			const MeshRendererComponent d{};
			c.Mesh = ReadEnum(v, "mesh", d.Mesh, static_cast<int>(k_PrimitiveMeshTypeCount) - 1);
			c.CustomMesh = ReadGuid(v, "customMesh");
			c.FarMesh = ReadGuid(v, "farMesh");
			c.LodDistance = std::clamp(ReadFloat(v, "lodDistance", d.LodDistance), 0.01f, 1000000.0f);
			c.LodHysteresis = std::clamp(ReadFloat(v, "lodHysteresis", d.LodHysteresis), 0.0f, 1000000.0f);
			c.DebugLod = ReadBool(v, "debugLod", false);
			c.Color = ReadColor(v, "color", d.Color);
			c.Material = ReadGuid(v, "material");
			c.MaterialOverrides.Deserialize(v, c.CustomMesh);
			c.Lit = ReadBool(v, "lit", d.Lit);
			c.CastShadows = ReadBool(v, "castShadows", d.CastShadows);
		};
		registry.Register<MeshRendererComponent>(meshInfo);
		// NativeMeshRenderer covers the slots before MaterialOverrides; Color and overrides stay authored-only.
		Codegen::RegisterPrefixByteEmplacer<MeshRendererComponent>(registry, offsetof(MeshRendererComponent, MaterialOverrides), false);

		// ── Directional Light ────────────────────────────────────────
		ComponentInfo lightInfo{ "Directional Light", "3D", ComponentCategory::Component };
		lightInfo.serializedName = "DirectionalLight";
		lightInfo.properties = {
			Properties::Make("Color", "Color", &DirectionalLightComponent::Color),
			Properties::Make("Intensity", "Intensity", &DirectionalLightComponent::Intensity, Properties::Meta::Clamp(0.0, 100.0, 0.01f)),
			Properties::Make("Ambient", "Ambient", &DirectionalLightComponent::Ambient,
				Properties::Meta::Tooltip("Flat light added everywhere; only the main (first) directional light's ambient is used.")),
			Properties::Make("CastShadows", "Cast Shadows", &DirectionalLightComponent::CastShadows,
				Properties::Meta::Tooltip("Only the main (first) directional light casts shadows; quality, distance and cascades are Graphics settings.")),
			Properties::Make("AngularSize", "Angular Size", &DirectionalLightComponent::AngularSize, Properties::Meta::Clamp(0.0, 20.0, 0.01f)
				.WithTooltip("Apparent diameter in degrees (the real sun: 0.53). Above 0, shadow edges soften with the distance to their caster; 0 = same edge everywhere.")),
		};
		lightInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<DirectionalLightComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("color", UIColorToJson(c.Color));
			v.AddMember("intensity", Json::Value(c.Intensity));
			v.AddMember("ambient", UIColorToJson(c.Ambient));
			v.AddMember("castShadows", Json::Value(c.CastShadows));
			if (c.AngularSize != 0.0f) v.AddMember("angularSize", Json::Value(c.AngularSize));
			return v;
		};
		lightInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<DirectionalLightComponent>();
			const DirectionalLightComponent d{};
			c.Color = ReadColor(v, "color", d.Color);
			c.Intensity = ReadFloat(v, "intensity", d.Intensity);
			c.Ambient = ReadColor(v, "ambient", d.Ambient);
			c.CastShadows = ReadBool(v, "castShadows", d.CastShadows);
			c.AngularSize = std::clamp(ReadFloat(v, "angularSize", d.AngularSize), 0.0f, 20.0f);
		};
		registry.Register<DirectionalLightComponent>(lightInfo);

		// ── Point Light ──────────────────────────────────────────────
		ComponentInfo pointInfo{ "Point Light", "3D", ComponentCategory::Component };
		pointInfo.serializedName = "PointLight";
		pointInfo.properties = {
			Properties::Make("Color", "Color", &PointLightComponent::Color),
			Properties::Make("Intensity", "Intensity", &PointLightComponent::Intensity, Properties::Meta::Clamp(0.0, 10000.0, 0.05f)),
			Properties::Make("Range", "Range", &PointLightComponent::Range,
				Properties::Meta::Clamp(0.01, 100000.0, 0.05f).WithTooltip("Distance in world units at which the light fades to zero.")),
			Properties::Make("CastShadows", "Cast Shadows", &PointLightComponent::CastShadows,
				Properties::Meta::Tooltip("Opt-in. Uses six of the view's 8 local shadow tiles; lights past the budget stay unshadowed (nearest first). Resolution follows the Shadow Quality setting.")),
			Properties::Make("ShadowBias", "Shadow Bias", &PointLightComponent::ShadowBias,
				Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithTooltip("Scales the depth and normal offsets: raise against shadow acne, lower when shadows detach from their casters.")
					.WithEnabledIf([](const Entity& e) { return e.GetComponent<PointLightComponent>().CastShadows; })),
			Properties::Make("ShadowNearPlane", "Shadow Near Plane", &PointLightComponent::ShadowNearPlane,
				Properties::Meta::Clamp(0.01, 100.0, 0.01f).WithTooltip("Casters closer to the light than this (world units) cast no shadow. Larger values give more depth precision.")
					.WithEnabledIf([](const Entity& e) { return e.GetComponent<PointLightComponent>().CastShadows; })),
		};
		pointInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<PointLightComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("color", UIColorToJson(c.Color));
			v.AddMember("intensity", Json::Value(c.Intensity));
			v.AddMember("range", Json::Value(c.Range));
			v.AddMember("castShadows", Json::Value(c.CastShadows));
			v.AddMember("shadowBias", Json::Value(c.ShadowBias));
			v.AddMember("shadowNearPlane", Json::Value(c.ShadowNearPlane));
			return v;
		};
		pointInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<PointLightComponent>();
			const PointLightComponent d{};
			c.Color = ReadColor(v, "color", d.Color);
			c.Intensity = ReadFloat(v, "intensity", d.Intensity);
			c.Range = ReadFloat(v, "range", d.Range);
			c.CastShadows = ReadBool(v, "castShadows", d.CastShadows);
			c.ShadowBias = std::clamp(ReadFloat(v, "shadowBias", d.ShadowBias), 0.0f, 10.0f);
			c.ShadowNearPlane = std::clamp(ReadFloat(v, "shadowNearPlane", d.ShadowNearPlane), 0.01f, 100.0f);
		};
		registry.Register<PointLightComponent>(pointInfo);

		// ── Spot Light ───────────────────────────────────────────────
		ComponentInfo spotInfo{ "Spot Light", "3D", ComponentCategory::Component };
		spotInfo.serializedName = "SpotLight";
		spotInfo.properties = {
			Properties::Make("Color", "Color", &SpotLightComponent::Color),
			Properties::Make("Intensity", "Intensity", &SpotLightComponent::Intensity, Properties::Meta::Clamp(0.0, 10000.0, 0.05f)),
			Properties::Make("Range", "Range", &SpotLightComponent::Range,
				Properties::Meta::Clamp(0.01, 100000.0, 0.05f).WithTooltip("Distance in world units at which the light fades to zero.")),
			Properties::Make("InnerAngle", "Inner Angle", &SpotLightComponent::InnerAngle,
				Properties::Meta::Clamp(0.0, 89.9, 0.1f).WithTooltip("Half angle in degrees with full intensity.")),
			Properties::Make("OuterAngle", "Outer Angle", &SpotLightComponent::OuterAngle,
				Properties::Meta::Clamp(0.1, 89.9, 0.1f).WithTooltip("Half angle in degrees where the cone fades to zero.")),
			Properties::Make("CastShadows", "Cast Shadows", &SpotLightComponent::CastShadows,
				Properties::Meta::Tooltip("Opt-in. Uses one of the view's 8 local shadow tiles; lights past the budget stay unshadowed (nearest first). Resolution follows the Shadow Quality setting.")),
			Properties::Make("ShadowBias", "Shadow Bias", &SpotLightComponent::ShadowBias,
				Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithTooltip("Scales the depth and normal offsets: raise against shadow acne, lower when shadows detach from their casters.")
					.WithEnabledIf([](const Entity& e) { return e.GetComponent<SpotLightComponent>().CastShadows; })),
			Properties::Make("ShadowNearPlane", "Shadow Near Plane", &SpotLightComponent::ShadowNearPlane,
				Properties::Meta::Clamp(0.01, 100.0, 0.01f).WithTooltip("Casters closer to the light than this (world units) cast no shadow. Larger values give more depth precision.")
					.WithEnabledIf([](const Entity& e) { return e.GetComponent<SpotLightComponent>().CastShadows; })),
		};
		spotInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<SpotLightComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("color", UIColorToJson(c.Color));
			v.AddMember("intensity", Json::Value(c.Intensity));
			v.AddMember("range", Json::Value(c.Range));
			v.AddMember("innerAngle", Json::Value(c.InnerAngle));
			v.AddMember("outerAngle", Json::Value(c.OuterAngle));
			v.AddMember("castShadows", Json::Value(c.CastShadows));
			v.AddMember("shadowBias", Json::Value(c.ShadowBias));
			v.AddMember("shadowNearPlane", Json::Value(c.ShadowNearPlane));
			return v;
		};
		spotInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<SpotLightComponent>();
			const SpotLightComponent d{};
			c.Color = ReadColor(v, "color", d.Color);
			c.Intensity = ReadFloat(v, "intensity", d.Intensity);
			c.Range = ReadFloat(v, "range", d.Range);
			c.InnerAngle = ReadFloat(v, "innerAngle", d.InnerAngle);
			c.OuterAngle = ReadFloat(v, "outerAngle", d.OuterAngle);
			c.CastShadows = ReadBool(v, "castShadows", d.CastShadows);
			c.ShadowBias = std::clamp(ReadFloat(v, "shadowBias", d.ShadowBias), 0.0f, 10.0f);
			c.ShadowNearPlane = std::clamp(ReadFloat(v, "shadowNearPlane", d.ShadowNearPlane), 0.01f, 100.0f);
		};
		registry.Register<SpotLightComponent>(spotInfo);

		// ── Planar Reflection ────────────────────────────────────────
		ComponentInfo reflectionInfo{ "Planar Reflection", "3D", ComponentCategory::Component };
		reflectionInfo.serializedName = "PlanarReflection";
		{
			PropertyDescriptor layers;
			layers.Name = "LayerMask";
			layers.DisplayName = "Layer Mask";
			layers.Type = PropertyType::FlagEnum;
			layers.Metadata.IsPhysicsLayerMask = true;
			layers.Metadata.Tooltip = "Physics layers drawn into the reflection. An entity without a Physics Layer component is on layer 1.";
			layers.Get = [](const Entity& e) {
				PropertyValue value;
				value.Type = PropertyType::FlagEnum;
				value.IntValue = static_cast<int64_t>(e.GetComponent<PlanarReflectionComponent>().LayerMask);
				return value;
			};
			layers.Set = [](Entity& e, const PropertyValue& value) {
				e.GetComponent<PlanarReflectionComponent>().LayerMask = static_cast<uint64_t>(value.IntValue);
			};
			reflectionInfo.properties = {
				Properties::Make("ResolutionScale", "Resolution Scale", &PlanarReflectionComponent::ResolutionScale,
					Properties::Meta::Clamp(PlanarReflectionComponent::MinResolutionScale, PlanarReflectionComponent::MaxResolutionScale, 0.01f)
						.WithTooltip("Size of the reflection image relative to the camera viewport. Lower is cheaper and blurrier.")),
				Properties::Make("ClipOffset", "Clip Offset", &PlanarReflectionComponent::ClipOffset,
					Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithTooltip("World units below the plane that are still reflected, so objects dipping under moving waves keep their reflection.")),
				std::move(layers),
				Properties::Make("IncludeParticles", "Include Particles", &PlanarReflectionComponent::IncludeParticles,
					Properties::Meta::Tooltip("Draw 3D particles into the reflection too.")),
			};
		}
		reflectionInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<PlanarReflectionComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("resolutionScale", Json::Value(c.ResolutionScale));
			v.AddMember("clipOffset", Json::Value(c.ClipOffset));
			v.AddMember("layerMask", c.LayerMask);
			v.AddMember("includeParticles", Json::Value(c.IncludeParticles));
			return v;
		};
		reflectionInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<PlanarReflectionComponent>();
			const PlanarReflectionComponent d{};
			c.ResolutionScale = std::clamp(ReadFloat(v, "resolutionScale", d.ResolutionScale),
				PlanarReflectionComponent::MinResolutionScale, PlanarReflectionComponent::MaxResolutionScale);
			c.ClipOffset = std::clamp(ReadFloat(v, "clipOffset", d.ClipOffset), 0.0f, 10.0f);
			const Json::Value* mask = v.FindMember("layerMask");
			c.LayerMask = mask ? mask->AsUInt64Or(d.LayerMask) : d.LayerMask;
			c.IncludeParticles = ReadBool(v, "includeParticles", d.IncludeParticles);
		};
		registry.Register<PlanarReflectionComponent>(reflectionInfo);

		// ── Reflection Probe ─────────────────────────────────────────
		ComponentInfo probeInfo{ "Reflection Probe", "3D", ComponentCategory::Component };
		probeInfo.serializedName = "ReflectionProbe";
		{
			PropertyDescriptor layers;
			layers.Name = "LayerMask";
			layers.DisplayName = "Layer Mask";
			layers.Type = PropertyType::FlagEnum;
			layers.Metadata.IsPhysicsLayerMask = true;
			layers.Metadata.Tooltip = "Physics layers drawn into the capture. An entity without a Physics Layer component is on layer 1.";
			layers.Get = [](const Entity& e) {
				PropertyValue value;
				value.Type = PropertyType::FlagEnum;
				value.IntValue = static_cast<int64_t>(e.GetComponent<ReflectionProbeComponent>().LayerMask);
				return value;
			};
			layers.Set = [](Entity& e, const PropertyValue& value) {
				e.GetComponent<ReflectionProbeComponent>().LayerMask = static_cast<uint64_t>(value.IntValue);
			};
			probeInfo.properties = {
				Properties::Make("BoxSize", "Box Size", &ReflectionProbeComponent::BoxSize,
					Properties::Meta::Clamp(0.0, 10000.0, 0.1f).WithTooltip("Size of the box in world units. Lit surfaces inside reflect what the probe sees.")),
				Properties::Make("BoxOffset", "Box Offset", &ReflectionProbeComponent::BoxOffset,
					Properties::Meta::Tooltip("Centre of the box relative to the entity. The capture is taken from the entity itself, so keep it inside the box and out of solid objects.")),
				Properties::Make("BlendDistance", "Blend Distance", &ReflectionProbeComponent::BlendDistance,
					Properties::Meta::Clamp(0.0, 1000.0, 0.05f).WithTooltip("World units from the box walls inwards over which the probe fades in.")),
				Properties::Make("BoxProjection", "Box Projection", &ReflectionProbeComponent::BoxProjection,
					Properties::Meta::Tooltip("Line reflections up with the walls of the box. Turn off for open surroundings without walls.")),
				Properties::Make("Intensity", "Intensity", &ReflectionProbeComponent::Intensity,
					Properties::Meta::Clamp(0.0, 10.0, 0.01f)),
				Properties::Make("Priority", "Priority", &ReflectionProbeComponent::Priority,
					Properties::Meta::Tooltip("Where boxes overlap, the higher priority covers the lower one; equal ones: the smaller box.")),
				Properties::Make("RefreshInterval", "Refresh Interval", &ReflectionProbeComponent::RefreshInterval,
					Properties::Meta::Clamp(0.0, 3600.0, 0.05f).WithTooltip("Seconds between captures. 0 captures once, and again when the probe is moved or a script asks.")),
				std::move(layers),
			};
		}
		probeInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<ReflectionProbeComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("boxSizeX", Json::Value(c.BoxSize.x));
			v.AddMember("boxSizeY", Json::Value(c.BoxSize.y));
			v.AddMember("boxSizeZ", Json::Value(c.BoxSize.z));
			v.AddMember("boxOffsetX", Json::Value(c.BoxOffset.x));
			v.AddMember("boxOffsetY", Json::Value(c.BoxOffset.y));
			v.AddMember("boxOffsetZ", Json::Value(c.BoxOffset.z));
			v.AddMember("blendDistance", Json::Value(c.BlendDistance));
			v.AddMember("boxProjection", Json::Value(c.BoxProjection));
			v.AddMember("intensity", Json::Value(c.Intensity));
			v.AddMember("priority", Json::Value(c.Priority));
			v.AddMember("refreshInterval", Json::Value(c.RefreshInterval));
			v.AddMember("layerMask", c.LayerMask);
			return v;
		};
		probeInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<ReflectionProbeComponent>();
			const ReflectionProbeComponent d{};
			c.BoxSize.x = std::max(ReadFloat(v, "boxSizeX", d.BoxSize.x), 0.0f);
			c.BoxSize.y = std::max(ReadFloat(v, "boxSizeY", d.BoxSize.y), 0.0f);
			c.BoxSize.z = std::max(ReadFloat(v, "boxSizeZ", d.BoxSize.z), 0.0f);
			c.BoxOffset.x = ReadFloat(v, "boxOffsetX", d.BoxOffset.x);
			c.BoxOffset.y = ReadFloat(v, "boxOffsetY", d.BoxOffset.y);
			c.BoxOffset.z = ReadFloat(v, "boxOffsetZ", d.BoxOffset.z);
			c.BlendDistance = std::max(ReadFloat(v, "blendDistance", d.BlendDistance), 0.0f);
			c.BoxProjection = ReadBool(v, "boxProjection", d.BoxProjection);
			c.Intensity = std::max(ReadFloat(v, "intensity", d.Intensity), 0.0f);
			const Json::Value* priority = v.FindMember("priority");
			c.Priority = priority ? priority->AsIntOr(d.Priority) : d.Priority;
			c.RefreshInterval = std::max(ReadFloat(v, "refreshInterval", d.RefreshInterval), 0.0f);
			const Json::Value* mask = v.FindMember("layerMask");
			c.LayerMask = mask ? mask->AsUInt64Or(d.LayerMask) : d.LayerMask;
		};
		registry.Register<ReflectionProbeComponent>(probeInfo);

		// ── Light Probe Volume ───────────────────────────────────────
		ComponentInfo volumeInfo{ "Light Probe Volume", "3D", ComponentCategory::Component };
		volumeInfo.serializedName = "LightProbeVolume";
		{
			PropertyDescriptor layers;
			layers.Name = "LayerMask";
			layers.DisplayName = "Layer Mask";
			layers.Type = PropertyType::FlagEnum;
			layers.Metadata.IsPhysicsLayerMask = true;
			layers.Metadata.Tooltip = "Physics layers the probes see. An entity without a Physics Layer component is on layer 1.";
			layers.Get = [](const Entity& e) {
				PropertyValue value;
				value.Type = PropertyType::FlagEnum;
				value.IntValue = static_cast<int64_t>(e.GetComponent<LightProbeVolumeComponent>().LayerMask);
				return value;
			};
			layers.Set = [](Entity& e, const PropertyValue& value) {
				e.GetComponent<LightProbeVolumeComponent>().LayerMask = static_cast<uint64_t>(value.IntValue);
			};
			using Volume = LightProbeVolumeComponent;
			volumeInfo.properties = {
				Properties::Make("BoxSize", "Box Size", &Volume::BoxSize,
					Properties::Meta::Clamp(0.0, 10000.0, 0.1f).WithTooltip("Size of the box in world units. Lit surfaces inside take sky and bounced light from its probes.")),
				Properties::Make("ProbeSpacing", "Probe Spacing", &Volume::ProbeSpacing,
					Properties::Meta::Clamp(0.05, 1000.0, 0.05f).WithTooltip("World units between probes. A camera uses at most 1000 probes; the spacing grows until the box fits.")),
				Properties::Make("BlendDistance", "Blend Distance", &Volume::BlendDistance,
					Properties::Meta::Clamp(0.0, 1000.0, 0.05f).WithTooltip("World units beyond the box walls over which the volume fades out.")),
				Properties::Make("Intensity", "Intensity", &Volume::Intensity,
					Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithTooltip("Brightness of the light from the probes. 1 is what they measured; each bounce multiplies it again, so values above 1 grow quickly.")),
				Properties::Make("CaptureDistance", "Capture Distance", &Volume::CaptureDistance,
					Properties::Meta::Clamp(1.0, 10000.0, 1.0f).WithTooltip("How far the probes see. Everything beyond counts as sky.")),
				Properties::Make("RefreshInterval", "Refresh Interval", &Volume::RefreshInterval,
					Properties::Meta::Clamp(0.0, 3600.0, 0.05f).WithTooltip("Seconds between updates of the whole box, for a moving sun or doors. 0 updates until settled, and again when the volume is moved or a script asks.")),
				Properties::Make("ProbesPerFrame", "Probes Per Frame", &Volume::ProbesPerFrame,
					Properties::Meta::Clamp(1.0, 32.0, 1.0f).WithTooltip("Probes captured per frame once all were seen. Each draws the scene around it in six small images.")),
				Properties::Make("Priority", "Priority", &Volume::Priority,
					Properties::Meta::Tooltip("Where boxes overlap, the higher priority covers the lower one; equal ones: the smaller box.")),
				std::move(layers),
			};
		}
		volumeInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<LightProbeVolumeComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("boxSizeX", Json::Value(c.BoxSize.x));
			v.AddMember("boxSizeY", Json::Value(c.BoxSize.y));
			v.AddMember("boxSizeZ", Json::Value(c.BoxSize.z));
			v.AddMember("probeSpacing", Json::Value(c.ProbeSpacing));
			v.AddMember("blendDistance", Json::Value(c.BlendDistance));
			v.AddMember("intensity", Json::Value(c.Intensity));
			v.AddMember("captureDistance", Json::Value(c.CaptureDistance));
			v.AddMember("refreshInterval", Json::Value(c.RefreshInterval));
			v.AddMember("probesPerFrame", Json::Value(c.ProbesPerFrame));
			v.AddMember("priority", Json::Value(c.Priority));
			v.AddMember("layerMask", c.LayerMask);
			return v;
		};
		volumeInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<LightProbeVolumeComponent>();
			const LightProbeVolumeComponent d{};
			c.BoxSize.x = std::max(ReadFloat(v, "boxSizeX", d.BoxSize.x), 0.0f);
			c.BoxSize.y = std::max(ReadFloat(v, "boxSizeY", d.BoxSize.y), 0.0f);
			c.BoxSize.z = std::max(ReadFloat(v, "boxSizeZ", d.BoxSize.z), 0.0f);
			c.ProbeSpacing = std::max(ReadFloat(v, "probeSpacing", d.ProbeSpacing), 0.05f);
			c.BlendDistance = std::max(ReadFloat(v, "blendDistance", d.BlendDistance), 0.0f);
			c.Intensity = std::max(ReadFloat(v, "intensity", d.Intensity), 0.0f);
			c.CaptureDistance = std::max(ReadFloat(v, "captureDistance", d.CaptureDistance), 1.0f);
			c.RefreshInterval = std::max(ReadFloat(v, "refreshInterval", d.RefreshInterval), 0.0f);
			const Json::Value* perFrame = v.FindMember("probesPerFrame");
			c.ProbesPerFrame = std::clamp(perFrame ? perFrame->AsIntOr(d.ProbesPerFrame) : d.ProbesPerFrame, 1, 32);
			const Json::Value* priority = v.FindMember("priority");
			c.Priority = priority ? priority->AsIntOr(d.Priority) : d.Priority;
			const Json::Value* mask = v.FindMember("layerMask");
			c.LayerMask = mask ? mask->AsUInt64Or(d.LayerMask) : d.LayerMask;
		};
		registry.Register<LightProbeVolumeComponent>(volumeInfo);
	}
}

namespace Funke {
	namespace {
		Entity Create3DEntity(Scene& scene, const std::string& name) {
			Entity entity = scene.CreateEmptyEntity();
			entity.AddComponent<NameComponent>(name);
			entity.AddComponent<Transform3DComponent>();
			return entity;
		}

		void RegisterMeshPreset(const char* label, PrimitiveMeshType mesh) {
			SceneManager::RegisterEntityPreset({ "3D Entity", label, label, [label, mesh](Scene& scene) {
				Entity entity = Create3DEntity(scene, label);
				entity.AddComponent<MeshRendererComponent>().Mesh = mesh;
				return entity;
			} });
		}
	}

	void RegisterBuiltIn3DEntityPresets() {
		SceneManager::RegisterEntityPreset({ "3D Entity", "Empty 3D", "Entity", [](Scene& scene) {
			return Create3DEntity(scene, "Entity");
		} });
		RegisterMeshPreset("Cube", PrimitiveMeshType::Cube);
		RegisterMeshPreset("Sphere", PrimitiveMeshType::Sphere);
		RegisterMeshPreset("Plane", PrimitiveMeshType::Plane);
		RegisterMeshPreset("Cylinder", PrimitiveMeshType::Cylinder);
		SceneManager::RegisterEntityPreset({ "3D Entity", "Camera 3D", "Camera", [](Scene& scene) {
			Entity entity = Create3DEntity(scene, "Camera");
			entity.GetComponent<Transform3DComponent>().Position = { 0.0f, 1.0f, 5.0f };
			entity.AddComponent<Camera3DComponent>();
			return entity;
		} });
		SceneManager::RegisterEntityPreset({ "3D Entity", "Directional Light", "Directional Light", [](Scene& scene) {
			Entity entity = Create3DEntity(scene, "Directional Light");
			entity.GetComponent<Transform3DComponent>().Rotation = { -50.0f, -30.0f, 0.0f };
			entity.AddComponent<DirectionalLightComponent>();
			return entity;
		} });
		SceneManager::RegisterEntityPreset({ "3D Entity", "Point Light", "Point Light", [](Scene& scene) {
			Entity entity = Create3DEntity(scene, "Point Light");
			entity.GetComponent<Transform3DComponent>().Position = { 0.0f, 2.0f, 0.0f };
			entity.AddComponent<PointLightComponent>();
			return entity;
		} });
		SceneManager::RegisterEntityPreset({ "3D Entity", "Spot Light", "Spot Light", [](Scene& scene) {
			Entity entity = Create3DEntity(scene, "Spot Light");
			auto& transform = entity.GetComponent<Transform3DComponent>();
			transform.Position = { 0.0f, 4.0f, 0.0f };
			transform.Rotation = { -90.0f, 0.0f, 0.0f };
			entity.AddComponent<SpotLightComponent>();
			return entity;
		} });
		SceneManager::RegisterEntityPreset({ "3D Entity", "Particle System 3D", "Particle System", [](Scene& scene) {
			Entity entity = Create3DEntity(scene, "Particle System");
			entity.AddComponent<ParticleSystem3DComponent>();
			return entity;
		} });
	}
}

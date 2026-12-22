#include "pch.hpp"
#include "Scripting/ScriptComponentLayout.hpp"

#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/MeshRenderer2DComponent.hpp"
#endif
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/PhysicsLayerComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Components/Graphics/PlanarReflectionComponent.hpp"
#include "Components/Graphics/ReflectionProbeComponent.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#endif
#if FUNKE_WITH_PHYSICS3D
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#endif

#include <typeindex>

namespace Funke {

	void ScriptComponentLayoutAccess::BuiltIn(const ComponentInfo& info, std::vector<ComponentLayoutField>& fields, size_t& size) {
#if FUNKE_WITH_2D
		if (info.typeId == typeid(Transform2DComponent)) {
			const Transform2DComponent value;
			size = sizeof(value);
			Add(fields, value, value.Position, "m_Position");
			Add(fields, value, value.Scale, "m_Scale");
			Add(fields, value, value.Rotation, "m_RotationRadians");
			Add(fields, value, value.LocalPosition, "m_LocalPosition");
			Add(fields, value, value.LocalScale, "m_LocalScale");
			Add(fields, value, value.LocalRotation, "m_LocalRotationRadians");
			Add(fields, value, value.m_Dirty, "m_Dirty");
			Add(fields, value, value.m_OwnerScene, "m_OwnerScene");
			Add(fields, value, value.m_OwnerEntity, "m_OwnerEntity");
			return;
		}
		if (info.typeId == typeid(SpriteRendererComponent)) {
			const SpriteRendererComponent value;
			size = OffsetOf(value, value.SpriteName);
			Add(fields, value, value.SortingOrder, "SortingOrder");
			Add(fields, value, value.SortingLayer, "SortingLayer");
			// The managed prefix names this native padding byte explicitly.
			fields.push_back({ "_pad", "u8", fields.back().Offset + 1, 1 });
			Add(fields, value, value.TextureHandle.index, "TextureHandle.Index");
			Add(fields, value, value.TextureHandle.generation, "TextureHandle.Generation");
			Add(fields, value, value.TextureAssetId, "TextureAssetId");
			Add(fields, value, value.Color, "Color");
			Add(fields, value, value.FilterMode, "FilterMode");
			Add(fields, value, value.Material, "Material");
			Add(fields, value, value.PixelsPerUnit, "PixelsPerUnit");
			Add(fields, value, value.FlipX, "FlipX");
			Add(fields, value, value.FlipY, "FlipY");
			return;
		}
		if (info.typeId == typeid(MeshRenderer2DComponent)) {
			const MeshRenderer2DComponent value;
			size = sizeof(value);
			Add(fields, value, value.Mesh, "Mesh");
			Add(fields, value, value.Texture, "Texture");
			Add(fields, value, value.Color, "Color");
			Add(fields, value, value.SortingOrder, "SortingOrder");
			Add(fields, value, value.SortingLayer, "SortingLayer");
			return;
		}
#endif
#if FUNKE_WITH_3D
		if (info.typeId == typeid(Transform3DComponent)) {
			// Prefix only: the local-matrix cache behind it is engine-private and validated against these fields.
			const Transform3DComponent value;
			size = OffsetOf(value, value.CachedLocalMatrix);
			Add(fields, value, value.Position, "Position");
			Add(fields, value, value.Rotation, "Rotation");
			Add(fields, value, value.Scale, "Scale");
			Add(fields, value, value.WorldMatrix, "m_WorldMatrix");
			return;
		}
		if (info.typeId == typeid(Camera3DComponent)) {
			const Camera3DComponent value;
			size = sizeof(value);
			Add(fields, value, value.Projection, "m_Projection");
			Add(fields, value, value.FieldOfView, "FieldOfView");
			Add(fields, value, value.OrthographicSize, "OrthographicSize");
			Add(fields, value, value.NearClip, "NearClip");
			Add(fields, value, value.FarClip, "FarClip");
			Add(fields, value, value.PostProcessingEnabled, "PostProcessingEnabled");
			Add(fields, value, value.Background, "m_Background");
			Add(fields, value, value.ClearColor, "ClearColor");
			Add(fields, value, value.SkyTopColor, "SkyTopColor");
			Add(fields, value, value.SkyHorizonColor, "SkyHorizonColor");
			Add(fields, value, value.SkyGroundColor, "SkyGroundColor");
			Add(fields, value, value.SunSize, "SunSize");
			Add(fields, value, value.SkyAmbient, "SkyAmbient");
			Add(fields, value, value.SkyboxMaterial, "SkyboxMaterial");
			Add(fields, value, value.AmbientFromSkybox, "AmbientFromSkybox");
			Add(fields, value, value.FogEnabled, "FogEnabled");
			Add(fields, value, value.FogColor, "FogColor");
			Add(fields, value, value.FogStart, "FogStart");
			Add(fields, value, value.FogEnd, "FogEnd");
			Add(fields, value, value.Output.Target, "m_RenderTarget");
			Add(fields, value, value.Output.Clear, "m_ClearMode");
			Add(fields, value, value.Output.Order, "m_RenderOrder");
			Add(fields, value, value.Output.X, "m_ViewportX");
			Add(fields, value, value.Output.Y, "m_ViewportY");
			Add(fields, value, value.Output.Width, "m_ViewportWidth");
			Add(fields, value, value.Output.Height, "m_ViewportHeight");
			Add(fields, value, value.EnvironmentLighting, "EnvironmentLighting");
			Add(fields, value, value.EnvironmentMap, "EnvironmentMap");
			Add(fields, value, value.EnvironmentIntensity, "EnvironmentIntensity");
			Add(fields, value, value.EnvironmentRotation, "EnvironmentRotation");
			Add(fields, value, value.EnvironmentRefreshInterval, "EnvironmentRefreshInterval");
			Add(fields, value, value.VolumetricFog, "VolumetricFog");
			Add(fields, value, value.VolumetricFogColor, "VolumetricFogColor");
			Add(fields, value, value.VolumetricDensity, "VolumetricDensity");
			Add(fields, value, value.VolumetricHeight, "VolumetricHeight");
			Add(fields, value, value.VolumetricHeightFalloff, "VolumetricHeightFalloff");
			Add(fields, value, value.VolumetricAnisotropy, "VolumetricAnisotropy");
			Add(fields, value, value.VolumetricLightIntensity, "VolumetricLightIntensity");
			Add(fields, value, value.VolumetricAmbient, "VolumetricAmbient");
			Add(fields, value, value.VolumetricDistance, "VolumetricDistance");
			return;
		}
		if (info.typeId == typeid(DirectionalLightComponent)) {
			const DirectionalLightComponent value;
			size = sizeof(value);
			Add(fields, value, value.Color, "Color");
			Add(fields, value, value.Intensity, "Intensity");
			Add(fields, value, value.Ambient, "Ambient");
			Add(fields, value, value.CastShadows, "CastShadows");
			Add(fields, value, value.AngularSize, "AngularSize");
			return;
		}
		if (info.typeId == typeid(PointLightComponent)) {
			const PointLightComponent value;
			size = sizeof(value);
			Add(fields, value, value.Color, "Color");
			Add(fields, value, value.Intensity, "Intensity");
			Add(fields, value, value.Range, "Range");
			Add(fields, value, value.CastShadows, "CastShadows");
			Add(fields, value, value.ShadowBias, "ShadowBias");
			Add(fields, value, value.ShadowNearPlane, "ShadowNearPlane");
			return;
		}
		if (info.typeId == typeid(SpotLightComponent)) {
			const SpotLightComponent value;
			size = sizeof(value);
			Add(fields, value, value.Color, "Color");
			Add(fields, value, value.Intensity, "Intensity");
			Add(fields, value, value.Range, "Range");
			Add(fields, value, value.InnerAngle, "InnerAngle");
			Add(fields, value, value.OuterAngle, "OuterAngle");
			Add(fields, value, value.CastShadows, "CastShadows");
			Add(fields, value, value.ShadowBias, "ShadowBias");
			Add(fields, value, value.ShadowNearPlane, "ShadowNearPlane");
			return;
		}
		if (info.typeId == typeid(ReflectionProbeComponent)) {
			const ReflectionProbeComponent value;
			size = sizeof(value);
			Add(fields, value, value.BoxSize, "BoxSize");
			Add(fields, value, value.BoxOffset, "BoxOffset");
			Add(fields, value, value.BlendDistance, "BlendDistance");
			Add(fields, value, value.Intensity, "Intensity");
			Add(fields, value, value.Priority, "Priority");
			Add(fields, value, value.RefreshInterval, "RefreshInterval");
			Add(fields, value, value.BoxProjection, "BoxProjection");
			Add(fields, value, value.LayerMask, "LayerMask");
			Add(fields, value, value.CaptureRequest, "CaptureRequest");
			return;
		}
		if (info.typeId == typeid(LightProbeVolumeComponent)) {
			const LightProbeVolumeComponent value;
			size = sizeof(value);
			Add(fields, value, value.BoxSize, "BoxSize");
			Add(fields, value, value.ProbeSpacing, "ProbeSpacing");
			Add(fields, value, value.BlendDistance, "BlendDistance");
			Add(fields, value, value.Intensity, "Intensity");
			Add(fields, value, value.CaptureDistance, "CaptureDistance");
			Add(fields, value, value.RefreshInterval, "RefreshInterval");
			Add(fields, value, value.ProbesPerFrame, "ProbesPerFrame");
			Add(fields, value, value.Priority, "Priority");
			Add(fields, value, value.LayerMask, "LayerMask");
			Add(fields, value, value.CaptureRequest, "CaptureRequest");
			return;
		}
		if (info.typeId == typeid(PlanarReflectionComponent)) {
			const PlanarReflectionComponent value;
			size = sizeof(value);
			Add(fields, value, value.ResolutionScale, "ResolutionScale");
			Add(fields, value, value.ClipOffset, "ClipOffset");
			Add(fields, value, value.LayerMask, "LayerMask");
			Add(fields, value, value.IncludeParticles, "IncludeParticles");
			return;
		}
		if (info.typeId == typeid(MeshRendererComponent)) {
			// Prefix: MaterialOverrides holds a std::map, so Color/Lit/CastShadows behind it stay wrapper-only.
			const MeshRendererComponent value;
			size = OffsetOf(value, value.MaterialOverrides);
			Add(fields, value, value.Mesh, "m_Mesh");
			Add(fields, value, value.CustomMesh, "CustomMesh");
			Add(fields, value, value.Material, "Material");
			return;
		}
		if (info.typeId == typeid(SkinnedMeshRendererComponent)) {
			const SkinnedMeshRendererComponent value;
			size = OffsetOf(value, value.MaterialOverrides);
			Add(fields, value, value.Model, "Model");
			Add(fields, value, value.Material, "Material");
			return;
		}
#endif
#if FUNKE_WITH_PHYSICS3D
		if (info.typeId == typeid(CharacterController3DComponent)) {
			const CharacterController3DComponent value;
			size = sizeof(value);
			Add(fields, value, value.Radius, "Radius");
			Add(fields, value, value.Height, "Height");
			Add(fields, value, value.Center, "Center");
			Add(fields, value, value.MaxSlope, "MaxSlope");
			Add(fields, value, value.StepHeight, "StepHeight");
			Add(fields, value, value.SkinWidth, "SkinWidth");
			Add(fields, value, value.GravityScale, "GravityScale");
			Add(fields, value, value.Interpolate, "Interpolate");
			Add(fields, value, value.HasBody, "HasBody");
			Add(fields, value, value.PushStrength, "PushStrength");
			Add(fields, value, value.MoveVelocity, "MoveVelocity");
			Add(fields, value, value.PendingJumpSpeed, "m_PendingJumpSpeed");
			Add(fields, value, value.IsGrounded, "m_IsGrounded");
			Add(fields, value, value.IsOnSteepGround, "m_IsOnSteepGround");
			Add(fields, value, value.Velocity, "m_Velocity");
			Add(fields, value, value.GroundNormal, "m_GroundNormal");
			return;
		}
#endif
		if (info.typeId == typeid(PhysicsLayerComponent)) {
			const PhysicsLayerComponent value;
			size = sizeof(value);
			Add(fields, value, value.Mask, "Mask");
			return;
		}
		if (info.typeId == typeid(AnimatorComponent)) {
			// Prefix: the runtime handle behind it owns a shared_ptr.
			const AnimatorComponent value;
			size = OffsetOf(value, value.Runtime);
			Add(fields, value, value.Controller, "Controller");
			Add(fields, value, value.Clip, "Clip");
			Add(fields, value, value.Speed, "Speed");
			Add(fields, value, value.UpdateMode, "m_UpdateMode");
			Add(fields, value, value.ApplyInEditMode, "ApplyInEditMode");
			Add(fields, value, value.CullingMode, "m_CullingMode");
			Add(fields, value, value.DistanceRate, "m_DistanceRate");
			Add(fields, value, value.HalfRateDistance, "HalfRateDistance");
			Add(fields, value, value.QuarterRateDistance, "QuarterRateDistance");
			return;
		}
		if (info.typeId == typeid(RectTransform2DComponent)) {
			const RectTransform2DComponent value;
			size = sizeof(value);
			Add(fields, value, value.AnchorMin, "AnchorMin");
			Add(fields, value, value.AnchorMax, "AnchorMax");
			Add(fields, value, value.Pivot, "Pivot");
			Add(fields, value, value.AnchoredPosition, "AnchoredPosition");
			Add(fields, value, value.SizeDelta, "SizeDelta");
			Add(fields, value, value.Rotation, "m_RotationRadians");
			Add(fields, value, value.Scale, "m_Scale");
			Add(fields, value, value.LocalRotation, "m_LocalRotationRadians");
			Add(fields, value, value.LocalScale, "LocalScale");
			Add(fields, value, value.IgnoreSafeArea, "IgnoreSafeArea");
			Add(fields, value, value.FillWidth, "FillWidth");
			Add(fields, value, value.FillHeight, "FillHeight");
			Add(fields, value, value.ResolvedMin, "m_ResolvedMin");
			Add(fields, value, value.ResolvedMax, "m_ResolvedMax");
			Add(fields, value, value.ResolvedPivot, "m_ResolvedPivot");
			Add(fields, value, value.ResolvedValid, "m_ResolvedValid");
			return;
		}
		if (info.typeId == typeid(ImageComponent)) {
			// Prefix: SpriteName is a std::string.
			const ImageComponent value;
			size = OffsetOf(value, value.SpriteName);
			Add(fields, value, value.TextureHandle.index, "m_TextureHandle.Index");
			Add(fields, value, value.TextureHandle.generation, "m_TextureHandle.Generation");
			Add(fields, value, value.TextureAssetId, "m_TextureAssetId");
			Add(fields, value, value.Color, "Color");
			Add(fields, value, value.SortingOrder, "SortingOrder");
			Add(fields, value, value.SortingLayer, "SortingLayer");
			Add(fields, value, value.FilterMode, "m_FilterMode");
			Add(fields, value, value.Type, "m_Type");
			Add(fields, value, value.BorderLeft, "BorderLeft");
			Add(fields, value, value.BorderBottom, "BorderBottom");
			Add(fields, value, value.BorderRight, "BorderRight");
			Add(fields, value, value.BorderTop, "BorderTop");
			Add(fields, value, value.BorderScale, "BorderScale");
			Add(fields, value, value.Material, "Material");
			return;
		}
		(void)info; (void)fields; (void)size;
	}

}

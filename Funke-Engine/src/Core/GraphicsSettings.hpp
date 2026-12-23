#pragma once

#include "Core/Export.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Funke {

	enum class UpscaleFilterMode : uint8_t {
		Point = 0,
		Linear = 1,
	};

	enum class PostProcessingQualityLevel : uint8_t {
		Low = 0,
		Medium = 1,
		High = 2,
	};

	enum class ParticleQualityLevel : uint8_t {
		Off = 0,
		Low = 1,
		Medium = 2,
		High = 3,
	};

	// Serialized by name in project.json; append only.
	enum class ShadowQualityLevel : uint8_t {
		Off = 0,
		Low = 1,     // 1024 px shadow map
		Medium = 2,  // 2048 px
		High = 3,    // 4096 px
	};

	// Serialized by name in project.json; append only. Screen-space ambient occlusion of the 3D renderer (GTAO at half
	// resolution); it darkens only ambient and sky light.
	enum class AmbientOcclusionQualityLevel : uint8_t {
		Off = 0,
		Low = 1,   // 2 directions x 4 steps per side
		High = 2,  // 3 directions x 8 steps per side
	};

	// Serialized by name in project.json; append only. Screen-space reflections of glossy opaque surfaces drawn with the
	// standard 3D shader: rays march over the scene depth; where they miss, the sky or environment reflection stays.
	enum class ScreenSpaceReflectionsQualityLevel : uint8_t {
		Off = 0,
		Low = 1,   // 24 steps over 30 world units
		High = 2,  // 48 steps over 80 world units
	};

	// Serialized by name in project.json; append only. Screen-space indirect diffuse light of the 3D renderer: one bounce
	// of the previous frame's lit colour, traced over the half-resolution depth/normal prepass of ambient occlusion.
	enum class IndirectDiffuseQualityLevel : uint8_t {
		Off = 0,
		Low = 1,   // 2 rays x 8 steps per half-resolution pixel
		High = 2,  // 4 rays x 12 steps
	};

	// Serialized by name in project.json; append only. Sun shadows whose edges widen with the distance to the caster; acts
	// only while the main directional light has an Angular Size.
	enum class SoftShadowsQualityLevel : uint8_t {
		Off = 0,
		Low = 1,   // 8 blocker + 16 filter samples
		High = 2,  // 16 + 32
	};

	// Serialized by name in project.json; append only. Acts only for cameras with Volumetric Fog.
	enum class VolumetricFogQualityLevel : uint8_t {
		Off = 0,
		Low = 1,   // 16 steps along each ray, 4 samples per point/spot light
		High = 2,  // 32 + 8
	};

	enum class ToneMappingMode : uint8_t {
		None = 0,
		Reinhard = 1,
		ACES = 2,
	};

	// Serialized by name in project.json; append only.
	enum class TextureQualityLevel : uint8_t {
		Full = 0,
		Half = 1,     // samplers start at mip 1
		Quarter = 2,  // samplers start at mip 2
	};

	// Serialized by name in project.json; append only.
	enum class AnisotropicFilteringLevel : uint8_t {
		Off = 0,
		X2 = 1,
		X4 = 2,
		X8 = 3,
		X16 = 4,
	};

	// Serialized by name in project.json; append only.
	enum class AntiAliasingMode : uint8_t {
		Off = 0,
		FXAA = 1,
		MSAA4x = 2,  // 3D geometry edges only; textures (pixel art) stay untouched
	};

	// Serialized by name in project.json; append only.
	enum class AntiAliasingQualityLevel : uint8_t {
		Low = 0,
		Medium = 1,
		High = 2,
	};

	// Mip levels the samplers skip; each one halves the sampled texture resolution.
	constexpr uint32_t GetTextureMipSkip(TextureQualityLevel quality) noexcept {
		return std::min<uint32_t>(static_cast<uint32_t>(quality), static_cast<uint32_t>(TextureQualityLevel::Quarter));
	}

	// Sampler maxAnisotropy; 1 = off.
	constexpr uint16_t GetMaxAnisotropy(AnisotropicFilteringLevel level) noexcept {
		return static_cast<uint16_t>(1u << std::min<uint32_t>(static_cast<uint32_t>(level), static_cast<uint32_t>(AnisotropicFilteringLevel::X16)));
	}

	// Samples per pixel of the 3D scene target; 1 = no multisampling. WebGPU guarantees 4 on every backend.
	constexpr uint32_t GetMultisampleCount(AntiAliasingMode mode) noexcept {
		return mode == AntiAliasingMode::MSAA4x ? 4u : 1u;
	}

	struct GraphicsSettings {
		static constexpr float MinRenderScale = 0.25f;
		static constexpr float MaxRenderScale = 1.0f;
		static constexpr float MinShadowDistance = 1.0f;
		static constexpr float MaxShadowDistance = 1000.0f;
		static constexpr int32_t MinShadowCascades = 1;
		static constexpr int32_t MaxShadowCascades = 4;   // Lighting3D::k_MaxShadowCascades
		static constexpr int32_t MinMaxLights = 1;
		static constexpr int32_t MaxMaxLights = 64;   // Lighting3D::k_MaxLights
		static constexpr float MinExposure = 0.01f;
		static constexpr float MaxExposure = 16.0f;
		static constexpr float MaxAnimationRateDistance = 100000.0f;
		static constexpr float MinAmbientOcclusionRadius = 0.05f;
		static constexpr float MaxAmbientOcclusionRadius = 10.0f;
		static constexpr float MinAmbientOcclusionIntensity = 0.0f;
		static constexpr float MaxAmbientOcclusionIntensity = 4.0f;
		static constexpr float MinIndirectDiffuseIntensity = 0.0f;
		static constexpr float MaxIndirectDiffuseIntensity = 4.0f;
		static constexpr float MinIndirectDiffuseRadius = 0.25f;
		static constexpr float MaxIndirectDiffuseRadius = 50.0f;

		float RenderScale = 1.0f;
		UpscaleFilterMode UpscaleFilter = UpscaleFilterMode::Linear;
		bool PostProcessingEnabled = true;
		PostProcessingQualityLevel PostProcessingQuality = PostProcessingQualityLevel::High;
		ParticleQualityLevel ParticleQuality = ParticleQualityLevel::High;

		// 3D (Renderer3D)
		ShadowQualityLevel ShadowQuality = ShadowQualityLevel::Medium;
		float ShadowDistance = 40.0f;   // world units from the camera covered by the directional shadow
		int32_t ShadowCascades = 1;     // maps the shadow distance is split into; 1 = one map (cheapest)
		SoftShadowsQualityLevel SoftShadows = SoftShadowsQualityLevel::High;  // for lights with an Angular Size
		int32_t MaxLights = 16;         // per frame, directional lights first, then the nearest point/spot lights
		float Exposure = 1.0f;          // linear multiplier before tone mapping
		ToneMappingMode ToneMapping = ToneMappingMode::ACES;
		VolumetricFogQualityLevel VolumetricFog = VolumetricFogQualityLevel::High;  // for cameras with Volumetric Fog
		bool HdrSceneColor = false;     // keep light brighter than white until post-processing
		AmbientOcclusionQualityLevel AmbientOcclusion = AmbientOcclusionQualityLevel::Off;
		float AmbientOcclusionRadius = 1.0f;     // world units an occluder may be away from the shaded point
		float AmbientOcclusionIntensity = 1.0f;  // exponent on the visibility; 1 = the physically based value
		ScreenSpaceReflectionsQualityLevel ScreenSpaceReflections = ScreenSpaceReflectionsQualityLevel::Off;
		IndirectDiffuseQualityLevel IndirectDiffuse = IndirectDiffuseQualityLevel::Off;
		float IndirectDiffuseIntensity = 1.0f;  // multiplier on the bounced light
		float IndirectDiffuseRadius = 5.0f;     // world units a ray travels to find a lit surface

		// Textures; Point-filtered textures (pixel art) ignore both.
		TextureQualityLevel TextureQuality = TextureQualityLevel::Full;
		AnisotropicFilteringLevel AnisotropicFiltering = AnisotropicFilteringLevel::X16;  // Trilinear and Anisotropic textures

		// Scene image only; UI and gizmos are drawn after it.
		AntiAliasingMode AntiAliasing = AntiAliasingMode::Off;
		AntiAliasingQualityLevel AntiAliasingQuality = AntiAliasingQualityLevel::High;

		// Animators and Skinned Mesh Renderers whose Distance Rate is Project Setting: every 2nd frame from the half and
		// every 4th from the quarter rate distance (world units from the camera).
		bool AnimationDistanceRateEnabled = false;
		float AnimationHalfRateDistance = 20.0f;
		float AnimationQuarterRateDistance = 40.0f;

		bool operator==(const GraphicsSettings&) const = default;
	};

	inline GraphicsSettings ClampGraphicsSettings(GraphicsSettings settings) noexcept {
		if (std::isnan(settings.RenderScale)) {
			settings.RenderScale = 1.0f;
		}
		settings.RenderScale = std::clamp(
			settings.RenderScale,
			GraphicsSettings::MinRenderScale,
			GraphicsSettings::MaxRenderScale);
		settings.UpscaleFilter = static_cast<UpscaleFilterMode>(std::min(
			static_cast<uint8_t>(settings.UpscaleFilter),
			static_cast<uint8_t>(UpscaleFilterMode::Linear)));
		settings.PostProcessingQuality = static_cast<PostProcessingQualityLevel>(std::min(
			static_cast<uint8_t>(settings.PostProcessingQuality),
			static_cast<uint8_t>(PostProcessingQualityLevel::High)));
		settings.ParticleQuality = static_cast<ParticleQualityLevel>(std::min(
			static_cast<uint8_t>(settings.ParticleQuality),
			static_cast<uint8_t>(ParticleQualityLevel::High)));
		settings.ShadowQuality = static_cast<ShadowQualityLevel>(std::min(
			static_cast<uint8_t>(settings.ShadowQuality),
			static_cast<uint8_t>(ShadowQualityLevel::High)));
		if (std::isnan(settings.ShadowDistance)) {
			settings.ShadowDistance = GraphicsSettings{}.ShadowDistance;
		}
		settings.ShadowDistance = std::clamp(settings.ShadowDistance,
			GraphicsSettings::MinShadowDistance, GraphicsSettings::MaxShadowDistance);
		settings.ShadowCascades = std::clamp(settings.ShadowCascades,
			GraphicsSettings::MinShadowCascades, GraphicsSettings::MaxShadowCascades);
		settings.SoftShadows = static_cast<SoftShadowsQualityLevel>(std::min(
			static_cast<uint8_t>(settings.SoftShadows),
			static_cast<uint8_t>(SoftShadowsQualityLevel::High)));
		settings.VolumetricFog = static_cast<VolumetricFogQualityLevel>(std::min(
			static_cast<uint8_t>(settings.VolumetricFog),
			static_cast<uint8_t>(VolumetricFogQualityLevel::High)));
		settings.MaxLights = std::clamp(settings.MaxLights, GraphicsSettings::MinMaxLights, GraphicsSettings::MaxMaxLights);
		if (std::isnan(settings.Exposure)) {
			settings.Exposure = 1.0f;
		}
		settings.Exposure = std::clamp(settings.Exposure, GraphicsSettings::MinExposure, GraphicsSettings::MaxExposure);
		settings.ToneMapping = static_cast<ToneMappingMode>(std::min(
			static_cast<uint8_t>(settings.ToneMapping),
			static_cast<uint8_t>(ToneMappingMode::ACES)));
		settings.AmbientOcclusion = static_cast<AmbientOcclusionQualityLevel>(std::min(
			static_cast<uint8_t>(settings.AmbientOcclusion),
			static_cast<uint8_t>(AmbientOcclusionQualityLevel::High)));
		settings.ScreenSpaceReflections = static_cast<ScreenSpaceReflectionsQualityLevel>(std::min(
			static_cast<uint8_t>(settings.ScreenSpaceReflections),
			static_cast<uint8_t>(ScreenSpaceReflectionsQualityLevel::High)));
		if (std::isnan(settings.AmbientOcclusionRadius)) settings.AmbientOcclusionRadius = GraphicsSettings{}.AmbientOcclusionRadius;
		if (std::isnan(settings.AmbientOcclusionIntensity)) settings.AmbientOcclusionIntensity = GraphicsSettings{}.AmbientOcclusionIntensity;
		settings.AmbientOcclusionRadius = std::clamp(settings.AmbientOcclusionRadius,
			GraphicsSettings::MinAmbientOcclusionRadius, GraphicsSettings::MaxAmbientOcclusionRadius);
		settings.AmbientOcclusionIntensity = std::clamp(settings.AmbientOcclusionIntensity,
			GraphicsSettings::MinAmbientOcclusionIntensity, GraphicsSettings::MaxAmbientOcclusionIntensity);
		settings.IndirectDiffuse = static_cast<IndirectDiffuseQualityLevel>(std::min(
			static_cast<uint8_t>(settings.IndirectDiffuse),
			static_cast<uint8_t>(IndirectDiffuseQualityLevel::High)));
		if (std::isnan(settings.IndirectDiffuseIntensity)) settings.IndirectDiffuseIntensity = GraphicsSettings{}.IndirectDiffuseIntensity;
		if (std::isnan(settings.IndirectDiffuseRadius)) settings.IndirectDiffuseRadius = GraphicsSettings{}.IndirectDiffuseRadius;
		settings.IndirectDiffuseIntensity = std::clamp(settings.IndirectDiffuseIntensity,
			GraphicsSettings::MinIndirectDiffuseIntensity, GraphicsSettings::MaxIndirectDiffuseIntensity);
		settings.IndirectDiffuseRadius = std::clamp(settings.IndirectDiffuseRadius,
			GraphicsSettings::MinIndirectDiffuseRadius, GraphicsSettings::MaxIndirectDiffuseRadius);
		settings.TextureQuality = static_cast<TextureQualityLevel>(std::min(
			static_cast<uint8_t>(settings.TextureQuality),
			static_cast<uint8_t>(TextureQualityLevel::Quarter)));
		settings.AnisotropicFiltering = static_cast<AnisotropicFilteringLevel>(std::min(
			static_cast<uint8_t>(settings.AnisotropicFiltering),
			static_cast<uint8_t>(AnisotropicFilteringLevel::X16)));
		settings.AntiAliasing = static_cast<AntiAliasingMode>(std::min(
			static_cast<uint8_t>(settings.AntiAliasing),
			static_cast<uint8_t>(AntiAliasingMode::MSAA4x)));
		settings.AntiAliasingQuality = static_cast<AntiAliasingQualityLevel>(std::min(
			static_cast<uint8_t>(settings.AntiAliasingQuality),
			static_cast<uint8_t>(AntiAliasingQualityLevel::High)));
		const GraphicsSettings defaults{};
		if (std::isnan(settings.AnimationHalfRateDistance)) settings.AnimationHalfRateDistance = defaults.AnimationHalfRateDistance;
		if (std::isnan(settings.AnimationQuarterRateDistance)) settings.AnimationQuarterRateDistance = defaults.AnimationQuarterRateDistance;
		settings.AnimationHalfRateDistance = std::clamp(settings.AnimationHalfRateDistance, 0.0f, GraphicsSettings::MaxAnimationRateDistance);
		settings.AnimationQuarterRateDistance = std::clamp(settings.AnimationQuarterRateDistance, 0.0f, GraphicsSettings::MaxAnimationRateDistance);
		return settings;
	}

	// What phones and tablets start with unless the project sets its own values: the project's look without the effects
	// that cost a phone GPU the most. Only ever lowers a setting.
	inline GraphicsSettings MakeMobileGraphicsSettings(GraphicsSettings settings) noexcept {
		if (settings.AntiAliasing == AntiAliasingMode::MSAA4x) settings.AntiAliasing = AntiAliasingMode::Off;
		settings.PostProcessingQuality = PostProcessingQualityLevel::Low;
		settings.ShadowQuality = std::min(settings.ShadowQuality, ShadowQualityLevel::Medium);
		settings.ShadowCascades = 1;
		settings.SoftShadows = SoftShadowsQualityLevel::Off;
		settings.VolumetricFog = VolumetricFogQualityLevel::Off;
		settings.HdrSceneColor = false;
		settings.AmbientOcclusion = AmbientOcclusionQualityLevel::Off;
		settings.ScreenSpaceReflections = ScreenSpaceReflectionsQualityLevel::Off;
		settings.IndirectDiffuse = IndirectDiffuseQualityLevel::Off;
		settings.AnisotropicFiltering = std::min(settings.AnisotropicFiltering, AnisotropicFilteringLevel::X2);
		return settings;
	}

	enum class GraphicsApplyStatus : uint8_t {
		Applied = 0,
		Unchanged = 1,
		InvalidValue = 2,
		NotInitialized = 3,
		WrongThread = 4,
		ShuttingDown = 5,
	};

} // namespace Funke

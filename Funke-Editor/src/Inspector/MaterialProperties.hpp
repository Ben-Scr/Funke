#pragma once
#include "Graphics/Material.hpp"
#include "Inspector/PropertyRegistration.hpp"
#include <functional>

namespace Funke {
	// The standard surface fields are shared by both editor front ends.
	inline std::vector<PropertyDescriptor> MaterialProperties(uint64_t guid, std::function<void()> onError = {}) {
		auto current = [guid]() -> Material {
			const Material* material = MaterialLibrary::Get(guid);
			return material ? *material : Material{};
		};
		auto edit = [guid, onError](auto change) {
			const Material* material = MaterialLibrary::Get(guid);
			if (!material) return;
			Material updated = *material;
			change(updated);
			if (!MaterialLibrary::Save(guid, updated) && onError) onError();
		};

		return {
			Properties::MakeWith<bool>("Lit", "Lit",
				[current](const Entity&) { return current().Lit; },
				[edit](Entity&, bool v) { edit([v](Material& m) { m.Lit = v; }); },
				Properties::Meta::Tooltip("Unlit materials ignore lights, exposure and tone mapping.")),
			Properties::MakeWith<bool>("Fog", "Fog",
				[current](const Entity&) { return current().Fog; },
				[edit](Entity&, bool v) { edit([v](Material& m) { m.Fog = v; }); },
				Properties::Meta::Tooltip("Fades into the camera's fog with distance. Turn off for a sky dome or other backdrop.")),
			Properties::MakeWith<MaterialSurface>("Surface", "Surface",
				[current](const Entity&) { return current().Surface; },
				[edit](Entity&, MaterialSurface v) { edit([v](Material& m) { m.Surface = v; }); },
				Properties::Meta::Tooltip("Transparent blends by the alpha of Base Color, texture and the renderer's Color, "
					"sorted back to front per object; it does not write depth. Cutout discards alpha below Alpha Cutoff in color and shadows.")),
			Properties::MakeWith<MaterialTransparency>("Transparency", "Transparency",
				[current](const Entity&) { return current().Transparency; },
				[edit](Entity&, MaterialTransparency v) { edit([v](Material& m) { m.Transparency = v; }); },
				Properties::Meta::Tooltip("Transparent surfaces only. Sorted: one draw per object, back to front. "
					"Sorted Back Faces First: a Double Sided mesh draws its back faces first (exact for convex meshes). "
					"Weighted Blended: order independent, no popping for intersecting or nested meshes, but overlapping layers are averaged.")),
			Properties::MakeWith<TransparentShadowMode>("TransparentShadows", "Transparent Shadows",
				[current](const Entity&) { return current().TransparentShadows; },
				[edit](Entity&, TransparentShadowMode v) { edit([v](Material& m) { m.TransparentShadows = v; }); },
				Properties::Meta::Tooltip("Transparent surfaces only, when the renderer casts shadows. Opaque: a full shadow. "
					"None: no shadow. Dithered: shadow density follows the alpha.")),
			Properties::MakeWith<Color>("BaseColor", "Base Color",
				[current](const Entity&) { return current().BaseColor; },
				[edit](Entity&, Color v) { edit([v](Material& m) { m.BaseColor = v; }); }),
			Properties::MakeTextureRef("BaseColorTexture", "Base Color Texture",
				[current](const Entity&) { return current().BaseColorTexture; },
				[edit](Entity&, uint64_t v) { edit([v](Material& m) { m.BaseColorTexture = v; }); },
				Properties::Meta::Tooltip("Multiplied into Base Color; uses the texture sampling settings.")),
            Properties::MakeTextureRef("NormalTexture", "Normal Texture",
                [current](const Entity&) { return current().NormalTexture; },
                [edit](Entity&, uint64_t v) { edit([v](Material& m) { m.NormalTexture = v; }); },
                Properties::Meta::Tooltip("Tangent-space normal map; RGB stores linear direction data.")),
            Properties::MakeTextureRef("MetallicRoughnessTexture", "Metallic / Roughness Texture",
                [current](const Entity&) { return current().MetallicRoughnessTexture; },
                [edit](Entity&, uint64_t v) { edit([v](Material& m) { m.MetallicRoughnessTexture = v; }); },
                Properties::Meta::Tooltip("Linear packed map: green = roughness, blue = metallic. Multiplied by the scalar factors.")),
            Properties::MakeTextureRef("EmissiveTexture", "Emissive Texture",
                [current](const Entity&) { return current().EmissiveTexture; },
                [edit](Entity&, uint64_t v) { edit([v](Material& m) { m.EmissiveTexture = v; }); },
                Properties::Meta::Tooltip("sRGB color multiplied by Emissive Color and Intensity.")),
            Properties::MakeTextureRef("OcclusionTexture", "Occlusion Texture",
                [current](const Entity&) { return current().OcclusionTexture; },
                [edit](Entity&, uint64_t v) { edit([v](Material& m) { m.OcclusionTexture = v; }); },
                Properties::Meta::Tooltip("Red channel reduces indirect lighting; sampled as linear data.")),
            Properties::MakeWith<float>("NormalScale", "Normal Strength",
                [current](const Entity&) { return current().NormalScale; },
                [edit](Entity&, float v) { edit([v](Material& m) { m.NormalScale = v; }); },
                Properties::Meta::Clamp(0.0, 10.0, 0.005f)),
            Properties::MakeWith<float>("OcclusionStrength", "Occlusion Strength",
                [current](const Entity&) { return current().OcclusionStrength; },
                [edit](Entity&, float v) { edit([v](Material& m) { m.OcclusionStrength = v; }); },
                Properties::Meta::Clamp(0.0, 1.0, 0.005f)),
            Properties::MakeWith<float>("AlphaCutoff", "Alpha Cutoff",
                [current](const Entity&) { return current().AlphaCutoff; },
                [edit](Entity&, float v) { edit([v](Material& m) { m.AlphaCutoff = v; }); },
                Properties::Meta::Clamp(0.0, 1.0, 0.005f)),
            Properties::MakeWith<bool>("DoubleSided", "Double Sided",
                [current](const Entity&) { return current().DoubleSided; },
                [edit](Entity&, bool v) { edit([v](Material& m) { m.DoubleSided = v; }); }),
			Properties::MakeWith<float>("Metallic", "Metallic",
				[current](const Entity&) { return current().Metallic; },
				[edit](Entity&, float v) { edit([v](Material& m) { m.Metallic = v; }); },
				Properties::Meta::Clamp(0.0, 1.0, 0.005f)),
			Properties::MakeWith<float>("Roughness", "Roughness",
				[current](const Entity&) { return current().Roughness; },
				[edit](Entity&, float v) { edit([v](Material& m) { m.Roughness = v; }); },
				Properties::Meta::Clamp(0.0, 1.0, 0.005f)),
			Properties::MakeWith<Color>("EmissiveColor", "Emissive Color",
				[current](const Entity&) { return current().EmissiveColor; },
				[edit](Entity&, Color v) { edit([v](Material& m) { m.EmissiveColor = v; }); }),
			Properties::MakeWith<float>("EmissiveIntensity", "Emissive Intensity",
				[current](const Entity&) { return current().EmissiveIntensity; },
				[edit](Entity&, float v) { edit([v](Material& m) { m.EmissiveIntensity = v; }); },
				Properties::Meta::Clamp(0.0, 1000.0, 0.01f)),
			Properties::MakeWith<glm::vec2>("Tiling", "Tiling",
				[current](const Entity&) { return current().Tiling; },
				[edit](Entity&, glm::vec2 v) { edit([v](Material& m) { m.Tiling = v; }); },
				Properties::Meta::DragSpeed(0.01f)),
			Properties::MakeWith<glm::vec2>("Offset", "Offset",
				[current](const Entity&) { return current().Offset; },
				[edit](Entity&, glm::vec2 v) { edit([v](Material& m) { m.Offset = v; }); },
				Properties::Meta::DragSpeed(0.01f)),
		};
	}
}

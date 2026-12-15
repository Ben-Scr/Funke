#pragma once
#include "Graphics/RenderApiTypes.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

// Per-pixel surface data Renderer2D writes next to the scene color when a scene effect asks for it
// (Renderer2D::SceneEffect::WantsSurface), e.g. light layers and emission for 2D lighting.
//
// A surface tag is 24 bits per instance: bits 0-15 hold the groups the surface belongs to, stored inverted so the
// default tag 0 means all 16 groups; bits 16-23 hold the emission share 0..255 (the part of the color that scene
// effects should leave unchanged). Tags travel to the GPU as -tag in SpriteInstance::Rot[3], which a float holds exactly.
namespace Funke::SceneSurface2D {
	inline constexpr uint32_t k_AllGroups = 0xFFFFu;
	inline constexpr uint32_t k_MaxTag = 0xFFFFFFu;

	// Emission target: RGBA16F, the emissive share of every fragment, blended exactly like the color target.
	inline constexpr TextureFormat k_EmissionFormat = TextureFormat::RGBA16F;
	// Groups target: RGBA8, r = groups & 0xFF and g = groups >> 8 of the topmost fragment that is at least half
	// opaque; cleared to all groups. Fainter fragments keep the groups below them.
	inline constexpr TextureFormat k_GroupsFormat = TextureFormat::RGBA8;

	constexpr uint32_t EncodeTag(uint32_t groups, float emission) {
		const float clamped = emission > 0.0f ? (emission < 1.0f ? emission : 1.0f) : 0.0f;
		const uint32_t share = static_cast<uint32_t>(clamped * 255.0f + 0.5f);
		return ((~groups) & k_AllGroups) | (share << 16);
	}
	constexpr uint32_t TagGroups(uint32_t tag) { return (~tag) & k_AllGroups; }
	constexpr float TagEmission(uint32_t tag) { return static_cast<float>((tag >> 16) & 0xFFu) / 255.0f; }

	// WGSL prepended to every shader that draws into a surface pass. `tag` is the raw -tag float; `claims` says
	// whether the blend mode lets the fragment take over the pixel's groups (false for additive blending).
	inline constexpr const char* k_SurfaceWGSL = R"WGSL(
struct FnkSurfaceOutput {
	@location(0) color: vec4<f32>,
	@location(1) emission: vec4<f32>,
	@location(2) groups: vec4<f32>,
};

fn fnk_surfaceOutput(color: vec4<f32>, tag: f32, claims: bool) -> FnkSurfaceOutput {
	// round, not + 0.5: the largest tags have no room for a fraction in f32.
	let bits = u32(round(max(-tag, 0.0)));
	let groups = ~bits & 0xFFFFu;
	let emission = f32((bits >> 16u) & 0xFFu) / 255.0;
	var out: FnkSurfaceOutput;
	out.color = color;
	out.emission = vec4<f32>(color.rgb * emission, color.a);
	// The groups target blends src * a + dst * (1 - a) with a of exactly 0 or 1: replace or keep, never a mix.
	out.groups = vec4<f32>(f32(groups & 0xFFu) / 255.0, f32(groups >> 8u) / 255.0, 0.0,
		select(0.0, 1.0, claims && color.a >= 0.5));
	return out;
}
)WGSL";
}

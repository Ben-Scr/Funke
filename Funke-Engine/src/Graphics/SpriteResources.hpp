#pragma once

#include "Core/Export.hpp"
#include "Graphics/Instance44.hpp"
#include "Graphics/SceneSurface2D.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <vector>


namespace Funke::WebGPUSpriteResources {

	// Filled blends normally; Additive, Multiply and Screen blend premultiplied color with what is behind.
	enum class SpritePipelineMode : std::uint8_t {
		Filled = 0,
		Wireframe = 1,
		Additive = 2,
		Multiply = 3,
		Screen = 4,
		Darken = 5,
		Lighten = 6
	};

	// What the shaders read of every sprite, 64 bytes. World sprites upload only this (SpriteStream::Plain).
	struct PlainSpriteInstance {
		float Pos[2];
		float Scale[2];
		float Color[4];
		float Rot[4];
		float Uv[4];
	};
	static_assert(sizeof(PlainSpriteInstance) == 64);

	// Per-instance layout written into the instance VBO; starts like PlainSpriteInstance.
	struct FUNKE_API SpriteInstance {
		float Pos[2];        // matches i_data0.xy in vs_main
		float Scale[2];      // matches i_data0.zw
		float Color[4];      // matches i_data1
		float Rot[4];        // matches i_data2 = (rotation, 0, 0, 0)
		float Uv[4];         // matches i_data3 = (u0, v0, u1, v1) — sprite slice rect
		float MaskRect[4];   // matches i_data4 = (minX, minY, invW, invH)
		float MaskRot[4];    // matches i_data5 = (pivotX, pivotY, cos(-rot), sin(-rot))
		float MaskUv[4];     // matches i_data6 = (u0, v0, u1, v1)
		std::uint32_t MaskSlice[4]; // matches i_data7 (MaskSlice::Packed)
	};

	// How a pipeline reads its instances. Plain ones have no texture mask, arc or normal map.
	enum class SpriteStream : std::uint8_t { Full, Plain };
	// Texture masks of the view being drawn (Renderer2D::AddTextureMask); Renderer2D clears them.
	FUNKE_API std::vector<SpriteTextureMask>& WorldTextureMasks();
	inline const SpriteTextureMask* FindWorldTextureMask(const Instance44& instance) {
		return instance.TextureMask != 0 && instance.TextureMask <= WorldTextureMasks().size()
			? &WorldTextureMasks()[instance.TextureMask - 1] : nullptr;
	}
	// Texture masks and normal maps need the second half of the instance; every other pass over world sprites does without.
	// Part of the key of every pipeline that reads the instances.
	inline SpriteStream WorldSpriteStream(SceneSurface2D::Targets surface) {
		return surface == SceneSurface2D::Targets::TagsAndNormals || !WorldTextureMasks().empty() ? SpriteStream::Full : SpriteStream::Plain;
	}

	FUNKE_API bool Acquire();
	FUNKE_API void Release();
	FUNKE_API bool IsReady();

	// Submit-side accessors. All valid only between Acquire / Release.

	FUNKE_API wgpu::ShaderModule GetSpriteModule();

	// Quad geometry — 4 vertices at [-0.5, 0.5]² (Z=0), 6 indices forming
	// two CCW triangles. Vertex stride = 12 bytes (3 floats).
	FUNKE_API wgpu::Buffer GetQuadVertexBuffer();
	FUNKE_API wgpu::Buffer GetQuadIndexBuffer(SpritePipelineMode mode = SpritePipelineMode::Filled);
	FUNKE_API std::uint32_t GetQuadIndexCount(SpritePipelineMode mode = SpritePipelineMode::Filled);

	FUNKE_API wgpu::BindGroupLayout GetBindGroupLayout();
	FUNKE_API wgpu::PipelineLayout  GetPipelineLayout();

	FUNKE_API wgpu::RenderPipeline GetSpritePipeline(
		wgpu::TextureFormat colorFormat,
		bool                hasDepth,
		SpritePipelineMode  mode = SpritePipelineMode::Filled,
		bool depthTest = false, uint32_t sampleCount = 1,
		SceneSurface2D::Targets surface = SceneSurface2D::Targets::None, SpriteStream stream = SpriteStream::Full);

	// The mask half of an unmasked SpriteInstance, for custom shaders over plain instances: bound with stride 0.
	FUNKE_API wgpu::Buffer GetUnmaskedBuffer();

	// Color states for the surface targets after the scene color (SceneSurface2D): emission blends like `color`,
	// groups replace or keep, normals blend by alpha. `blend` is the color target's blend (null for opaque).
	FUNKE_API void MakeSurfaceTargets(const wgpu::BlendState* blend,
		wgpu::ColorTargetState (&targets)[SceneSurface2D::k_MaxColorTargets]);

	FUNKE_API void EncodeInstance44(const Instance44& src, SpriteInstance& dst);
	FUNKE_API void EncodeInstance44(const Instance44& src, PlainSpriteInstance& dst);
	// Adds what only the interface draws: arcs and texture masks.
	FUNKE_API void EncodeInstance44(const GuiInstance& src, SpriteInstance& dst);

}  // namespace Funke::WebGPUSpriteResources

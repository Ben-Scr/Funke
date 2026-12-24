#pragma once
#include "Core/Export.hpp"
#include "Graphics/CustomShaderGpu.hpp"

#include "Graphics/SceneSurface2D.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <string>
#include <unordered_map>

namespace Funke {

	// Quads drawn through a material's Sprite2D or UI shader: the standard sprite vertex streams and group 0, the
	// material's group 1 on top. One per renderer, because the globals buffer is written once per pass.
	class FUNKE_API CustomSpriteDrawer {
	public:
		struct Draw {
			wgpu::RenderPipeline Pipeline;
			wgpu::BindGroup Group;
			// The shader drawn with. With InstanceFloats > 0 the pipeline reads a vec4 per instance from vertex buffer 2
			// (PackInstanceValues). Valid until the shader recompiles.
			const ShaderDescription* Shader = nullptr;
		};

		// sceneSamplers: see CustomMaterialBindings::Initialize.
		// worldSprites: the instances are Renderer2D's (WebGPUSpriteResources::WorldSpriteStream), else full SpriteInstances.
		// Plain ones need GetUnmaskedBuffer in vertex buffer 2.
		bool Initialize(const char* label, bool sceneSamplers = true, bool worldSprites = false);
		void Shutdown();
		bool IsInitialized() const { return m_Bindings.IsInitialized(); }

		void WriteGlobals(const ShaderGlobals& globals) { m_Bindings.WriteGlobals(globals); }
		// Empty Pipeline = draw with the standard sprite pipeline (no material or shader; a shader that never
		// compiles falls back to the magenta program first).
		// surface: draw into a Renderer2D surface pass (SceneSurface2D targets after the color).
		Draw Resolve(uint64_t materialGuid, ShaderTarget target, wgpu::TextureFormat colorFormat, bool hasDepth, bool depthTest = false, uint32_t sampleCount = 1,
			SceneSurface2D::Targets surface = SceneSurface2D::Targets::None);

	private:
		wgpu::RenderPipeline GetPipeline(const CustomShaderProgram& program, wgpu::TextureFormat colorFormat, bool hasDepth, bool depthTest, uint32_t sampleCount,
			SceneSurface2D::Targets surface);

		CustomMaterialBindings m_Bindings;
		// By program id, color format and depth; failed creations stay cached as null.
		std::unordered_map<uint64_t, wgpu::RenderPipeline> m_Pipelines;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> m_PipelineLayouts;
		std::string m_Label;
		bool m_WorldSprites = false;
	};

}

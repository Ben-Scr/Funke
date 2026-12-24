#include "pch.hpp"
#include "Graphics/CustomSpriteDrawer.hpp"

#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/SpriteResources.hpp"

namespace Funke {

	bool CustomSpriteDrawer::Initialize(const char* label, bool sceneSamplers, bool worldSprites) {
		m_WorldSprites = worldSprites;
		m_Label = label ? label : "custom-sprite";
		return m_Bindings.Initialize(m_Label.c_str(), sceneSamplers);
	}

	void CustomSpriteDrawer::Shutdown() {
		m_Pipelines.clear();
		m_PipelineLayouts.clear();
		m_Bindings.Shutdown();
	}

	wgpu::RenderPipeline CustomSpriteDrawer::GetPipeline(const CustomShaderProgram& program, wgpu::TextureFormat colorFormat, bool hasDepth, bool depthTest, uint32_t sampleCount,
		SceneSurface2D::Targets surface) {
		using namespace WebGPUSpriteResources;
		const bool plain = m_WorldSprites && WorldSpriteStream(surface) == SpriteStream::Plain;
		const uint64_t key = (program.Id << 24) ^ (static_cast<uint64_t>(colorFormat) << 8) ^ (static_cast<uint64_t>(surface) << 6) ^ (sampleCount << 2) ^ (depthTest ? 2u : 0u) ^ (hasDepth ? 1u : 0u)
			^ (plain ? 1u << 20 : 0u);
		if (auto it = m_Pipelines.find(key); it != m_Pipelines.end()) return it->second;
		// Recompiles leave old ids behind; rebuilding the few live ones is cheap.
		if (m_Pipelines.size() > 128) m_Pipelines.clear();

		const ShaderDescription& description = program.Description;
		wgpu::BindGroupLayout customLayout = m_Bindings.GetLayout(description);
		wgpu::PipelineLayout& layout = m_PipelineLayouts[description.TextureCount];
		if (!layout && customLayout) {
			const wgpu::BindGroupLayout layouts[2] = { WebGPUSpriteResources::GetBindGroupLayout(), customLayout };
			const std::string layoutLabel = m_Label + "-layout";
			wgpu::PipelineLayoutDescriptor layoutDesc{};
			layoutDesc.bindGroupLayoutCount = 2;
			layoutDesc.bindGroupLayouts = layouts;
			layoutDesc.label = layoutLabel.c_str();
			layout = WebGPUBackend::GetDevice().CreatePipelineLayout(&layoutDesc);
		}

		// Same streams as the "sprite" pipeline: a 12-byte quad vertex and the SpriteInstance (7 vec4 + the mask slice).
		wgpu::VertexAttribute vertexAttribute{};
		vertexAttribute.format = wgpu::VertexFormat::Float32x3;
		vertexAttribute.offset = 0;
		vertexAttribute.shaderLocation = 0;
		wgpu::VertexAttribute instanceAttributes[8] = {};
		for (uint32_t i = 0; i < 8; ++i) {
			instanceAttributes[i].format = i == 7 ? wgpu::VertexFormat::Uint32x4 : wgpu::VertexFormat::Float32x4;
			instanceAttributes[i].offset = static_cast<uint64_t>(i) * 16u;
			instanceAttributes[i].shaderLocation = 1u + i;
		}
		static_assert(offsetof(WebGPUSpriteResources::SpriteInstance, MaskSlice) == 7u * 16u);
		wgpu::VertexBufferLayout buffers[4] = {};
		buffers[0].arrayStride = sizeof(float) * 3;
		buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
		buffers[0].attributeCount = 1;
		buffers[0].attributes = &vertexAttribute;
		buffers[1].arrayStride = plain ? sizeof(PlainSpriteInstance) : sizeof(SpriteInstance);
		buffers[1].stepMode = wgpu::VertexStepMode::Instance;
		buffers[1].attributeCount = plain ? 4 : 8;
		buffers[1].attributes = instanceAttributes;
		uint32_t bufferCount = 2;
		if (plain) {
			for (uint32_t i = 4; i < 8; ++i) instanceAttributes[i].offset -= sizeof(PlainSpriteInstance);
			buffers[2].arrayStride = 0;
			buffers[2].stepMode = wgpu::VertexStepMode::Instance;
			buffers[2].attributeCount = 4;
			buffers[2].attributes = instanceAttributes + 4;
			++bufferCount;
		}
		wgpu::VertexAttribute valuesAttribute{};
		valuesAttribute.format = wgpu::VertexFormat::Float32x4;
		valuesAttribute.shaderLocation = k_SpriteInstanceValuesLocation;
		if (description.InstanceFloats > 0) {
			buffers[bufferCount].arrayStride = sizeof(glm::vec4);
			buffers[bufferCount].stepMode = wgpu::VertexStepMode::Instance;
			buffers[bufferCount].attributeCount = 1;
			buffers[bufferCount].attributes = &valuesAttribute;
			++bufferCount;
		}

		const wgpu::BlendState blend = CustomShaderGpu::MakeBlendState(description.Blend);
		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;
		if (description.Blend != ShaderBlend::Opaque) colorTarget.blend = &blend;

		wgpu::FragmentState fragment{};
		fragment.module = program.Module;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;
		wgpu::ColorTargetState surfaceTargets[SceneSurface2D::k_MaxColorTargets];
		if (surface != SceneSurface2D::Targets::None) {
			WebGPUSpriteResources::MakeSurfaceTargets(colorTarget.blend, surfaceTargets);
			surfaceTargets[0].format = colorFormat;
			fragment.entryPoint = "fs_surface";
			fragment.targetCount = SceneSurface2D::ColorTargetCount(surface);
			fragment.targets = surfaceTargets;
		}

		wgpu::DepthStencilState depth{};
		depth.format = wgpu::TextureFormat::Depth24PlusStencil8;
		depth.depthWriteEnabled = false;
		depth.depthCompare = depthTest ? wgpu::CompareFunction::LessEqual : wgpu::CompareFunction::Always;

		const std::string pipelineLabel = m_Label + "-pipeline";
		wgpu::RenderPipelineDescriptor desc{};
		desc.label = pipelineLabel.c_str();
		desc.layout = layout;
		desc.vertex.module = program.Module;
		desc.vertex.entryPoint = "vs_main";
		desc.vertex.bufferCount = bufferCount;
		desc.vertex.buffers = buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.frontFace = wgpu::FrontFace::CCW;
		desc.primitive.cullMode = CustomShaderGpu::ToCullMode(description.Cull);
		desc.depthStencil = hasDepth ? &depth : nullptr;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;

		wgpu::RenderPipeline pipeline = layout ? CustomShaderGpu::CreatePipeline(desc, program) : nullptr;
		m_Pipelines.emplace(key, pipeline);
		return pipeline;
	}

	CustomSpriteDrawer::Draw CustomSpriteDrawer::Resolve(uint64_t materialGuid, ShaderTarget target,
		wgpu::TextureFormat colorFormat, bool hasDepth, bool depthTest, uint32_t sampleCount, SceneSurface2D::Targets surface)
	{
		if (materialGuid == 0 || !IsInitialized()) return {};
		const Material* material = MaterialLibrary::Get(materialGuid);
		if (!material || material->Shader == 0) return {};
		const CustomShaderProgram* program = CustomShaderGpu::GetProgram(material->Shader, target);
		for (int attempt = 0; attempt < 2 && program; ++attempt) {
			Draw draw;
			draw.Pipeline = GetPipeline(*program, colorFormat, hasDepth, depthTest, sampleCount, surface);
			draw.Group = draw.Pipeline ? m_Bindings.GetGroup(materialGuid, material, *program) : nullptr;
			draw.Shader = &program->Description;
			if (draw.Pipeline && draw.Group) return draw;
			program = program->IsFallback ? nullptr : CustomShaderGpu::GetFallback(target);
		}
		return {};
	}

}

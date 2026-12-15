#include "pch.hpp"
#include "Graphics/PostProcessing/PostProcessorInternal.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Core/Log.hpp"
#include "Core/Time.hpp"
#include "Graphics/FramebufferCache.hpp"
#include <cstring>

namespace Funke {
	namespace PostProcessingDetail {
		wgpu::BindGroup GetSourceBinding(PostProcessor::Impl& impl, wgpu::TextureView source, bool pointFiltered) {
			for (const auto& cached : impl.SourceBindings) {
				if (cached.Group && cached.Source.Get() == source.Get() && cached.PointFiltered == pointFiltered) return cached.Group;
			}
			wgpu::BindGroupEntry entries[2]{};
			entries[0].binding = 0;
			entries[0].textureView = source;
			entries[1].binding = 1;
			entries[1].sampler = pointFiltered ? impl.PointSampler : impl.LinearSampler;
			wgpu::BindGroupDescriptor desc{};
			desc.label = "postprocess-source";
			desc.layout = pointFiltered ? impl.PointBindGroupLayout : impl.BindGroupLayout;
			desc.entryCount = 2;
			desc.entries = entries;
			const auto group = WebGPUBackend::GetDevice().CreateBindGroup(&desc);
			if (group) {
				impl.SourceBindings[impl.NextSourceBinding] = { group, source, pointFiltered };
				impl.NextSourceBinding = (impl.NextSourceBinding + 1) % impl.SourceBindings.size();
			}
			return group;
		}

		wgpu::BindGroup GetEffectBinding(PostProcessor::Impl& impl, wgpu::TextureView source,
			wgpu::TextureView bloom, wgpu::Buffer buffer, const void* data, size_t size)
		{
			auto& cached = impl.EffectBindings[buffer.Get()];
			if (size > cached.UniformData.size()) return nullptr;
			if (cached.UniformSize != size || std::memcmp(cached.UniformData.data(), data, size) != 0) {
				// A changed value must not overwrite an earlier pass still waiting for submission.
				if (cached.SubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
				WebGPUBackend::GetQueue().WriteBuffer(buffer, 0, data, size);
				std::memcpy(cached.UniformData.data(), data, size);
			}
			cached.SubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
			cached.UniformSize = size;
			for (const auto& group : cached.Groups) {
				if (group.Group && group.Source.Get() == source.Get() && group.Bloom.Get() == bloom.Get()
					&& group.UniformSize == size) return group.Group;
			}
			auto& group = cached.Groups[cached.NextGroup];
			cached.NextGroup = (cached.NextGroup + 1) % cached.Groups.size();
			{
				wgpu::BindGroupEntry entries[4]{};
				entries[0].binding = 0;
				entries[0].textureView = source;
				entries[1].binding = 1;
				entries[1].sampler = impl.LinearSampler;
				const uint32_t uniformSlot = bloom ? 3u : 2u;
				if (bloom) {
					entries[2].binding = 2;
					entries[2].textureView = bloom;
				}
				entries[uniformSlot].binding = uniformSlot;
				entries[uniformSlot].buffer = buffer;
				entries[uniformSlot].size = size;
				wgpu::BindGroupDescriptor desc{};
				desc.label = "postprocess-effect";
				desc.layout = bloom ? impl.CompositeBgl : impl.EffectBindGroupLayout;
				desc.entryCount = uniformSlot + 1;
				desc.entries = entries;
				group.Group = WebGPUBackend::GetDevice().CreateBindGroup(&desc);
				group.Source = source;
				group.Bloom = bloom;
				group.UniformSize = size;
				cached.Buffer = buffer;
			}
			return group.Group;
		}

		wgpu::RenderPipeline GetOrCreateBlitPipeline(
			PostProcessor::Impl& impl,
			const Shader& blitShader,
			wgpu::TextureFormat dstFormat,
			bool pointFiltered)
		{
			auto& pipelines = pointFiltered ? impl.PointBlitPipelines : impl.BlitPipelines;
			auto it = pipelines.find(dstFormat);
			if (it != pipelines.end()) return it->second;

			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return nullptr;

			WebGPUBackend::ShaderLookup look = WebGPUBackend::LookupShader(blitShader.GetHandle());
			if (!look.Valid) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"Blit shader module not resolvable (handle={})", blitShader.GetHandle());
				return nullptr;
			}

			wgpu::VertexState vertexState{};
			vertexState.module = look.Module;
			vertexState.entryPoint = "vs_main";
			vertexState.bufferCount = 0;
			vertexState.buffers = nullptr;

			wgpu::BlendState blend{};
			blend.color.srcFactor = wgpu::BlendFactor::One;
			blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.color.operation = wgpu::BlendOperation::Add;
			blend.alpha.srcFactor = wgpu::BlendFactor::One;
			blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.alpha.operation = wgpu::BlendOperation::Add;

			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = dstFormat;
			colorTarget.blend = &blend;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			wgpu::FragmentState fragmentState{};
			fragmentState.module = look.Module;
			fragmentState.entryPoint = "fs_main";
			fragmentState.targetCount = 1;
			fragmentState.targets = &colorTarget;

			wgpu::RenderPipelineDescriptor pipelineDesc{};
			pipelineDesc.label = "postprocess-blit-pipeline";
			pipelineDesc.layout = pointFiltered ? impl.PointPipelineLayout : impl.PipelineLayout;
			pipelineDesc.vertex = vertexState;
			pipelineDesc.fragment = &fragmentState;
			pipelineDesc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			pipelineDesc.primitive.stripIndexFormat = wgpu::IndexFormat::Undefined;
			pipelineDesc.primitive.frontFace = wgpu::FrontFace::CCW;
			pipelineDesc.primitive.cullMode = wgpu::CullMode::None;
			pipelineDesc.depthStencil = nullptr;  // no depth/stencil on blit
			pipelineDesc.multisample.count = 1;
			pipelineDesc.multisample.mask = 0xFFFFFFFFu;
			pipelineDesc.multisample.alphaToCoverageEnabled = false;

			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&pipelineDesc);
			if (!pipeline) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"CreateRenderPipeline failed for dstFormat={}", static_cast<int>(dstFormat));
				return nullptr;
			}

			pipelines.emplace(dstFormat, pipeline);
			return pipeline;
		}

		wgpu::RenderPipeline GetOrCreateFxaaPipeline(
			PostProcessor::Impl& impl,
			const Shader& fxaaShader,
			wgpu::TextureFormat dstFormat,
			AntiAliasingQualityLevel quality)
		{
			const uint32_t key = static_cast<uint32_t>(dstFormat) | (static_cast<uint32_t>(quality) << 24);
			if (auto it = impl.FxaaPipelines.find(key); it != impl.FxaaPipelines.end()) return it->second;

			wgpu::Device device = WebGPUBackend::GetDevice();
			WebGPUBackend::ShaderLookup look = WebGPUBackend::LookupShader(fxaaShader.GetHandle());
			if (!device || !look.Valid) return nullptr;

			// Premultiplied over, like Blit: an intermediate is cleared first, so there it is a plain copy.
			wgpu::BlendState blend{};
			blend.color.srcFactor = wgpu::BlendFactor::One;
			blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.color.operation = wgpu::BlendOperation::Add;
			blend.alpha = blend.color;

			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = dstFormat;
			colorTarget.blend = &blend;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			wgpu::FragmentState fragmentState{};
			fragmentState.module = look.Module;
			fragmentState.entryPoint = quality == AntiAliasingQualityLevel::Low ? "fs_low"
				: quality == AntiAliasingQualityLevel::Medium ? "fs_medium" : "fs_high";
			fragmentState.targetCount = 1;
			fragmentState.targets = &colorTarget;

			wgpu::RenderPipelineDescriptor desc{};
			desc.label = "postprocess-fxaa-pipeline";
			desc.layout = impl.PipelineLayout;
			desc.vertex.module = look.Module;
			desc.vertex.entryPoint = "vs_main";
			desc.fragment = &fragmentState;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.primitive.cullMode = wgpu::CullMode::None;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFFu;

			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
			if (!pipeline) {
				FNK_CORE_ERROR_TAG("PostProcessor", "FXAA CreateRenderPipeline failed for dstFormat={}", static_cast<int>(dstFormat));
			}
			impl.FxaaPipelines.emplace(key, pipeline);
			return pipeline;
		}

		wgpu::RenderPipeline BuildEffectPipeline(
			PostProcessor::Impl& impl,
			const Shader& shader,
			wgpu::TextureFormat dstFormat,
			const char* label)
		{
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return nullptr;

			WebGPUBackend::ShaderLookup look = WebGPUBackend::LookupShader(shader.GetHandle());
			if (!look.Valid) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"{} shader module not resolvable (handle={})", label, shader.GetHandle());
				return nullptr;
			}

			wgpu::VertexState vertexState{};
			vertexState.module = look.Module;
			vertexState.entryPoint = "vs_main";
			vertexState.bufferCount = 0;
			vertexState.buffers = nullptr;

			wgpu::BlendState blend{};
			// Scene intermediates already contain premultiplied color.
			blend.color.srcFactor = wgpu::BlendFactor::One;
			blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.color.operation = wgpu::BlendOperation::Add;
			blend.alpha.srcFactor = wgpu::BlendFactor::One;
			blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.alpha.operation = wgpu::BlendOperation::Add;

			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = dstFormat;
			colorTarget.blend = &blend;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			wgpu::FragmentState fragmentState{};
			fragmentState.module = look.Module;
			fragmentState.entryPoint = "fs_main";
			fragmentState.targetCount = 1;
			fragmentState.targets = &colorTarget;

			wgpu::RenderPipelineDescriptor pipelineDesc{};
			pipelineDesc.label = label;
			pipelineDesc.layout = impl.EffectPipelineLayout;
			pipelineDesc.vertex = vertexState;
			pipelineDesc.fragment = &fragmentState;
			pipelineDesc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			pipelineDesc.primitive.stripIndexFormat = wgpu::IndexFormat::Undefined;
			pipelineDesc.primitive.frontFace = wgpu::FrontFace::CCW;
			pipelineDesc.primitive.cullMode = wgpu::CullMode::None;
			pipelineDesc.depthStencil = nullptr;
			pipelineDesc.multisample.count = 1;
			pipelineDesc.multisample.mask = 0xFFFFFFFFu;
			pipelineDesc.multisample.alphaToCoverageEnabled = false;

			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&pipelineDesc);
			if (!pipeline) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"{} CreateRenderPipeline failed for dstFormat={}",
					label, static_cast<int>(dstFormat));
			}
			return pipeline;
		}

		wgpu::RenderPipeline GetOrCreateEffectPipeline(
			PostProcessor::Impl& impl,
			const Shader& shader,
			std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline>& cache,
			wgpu::TextureFormat dstFormat,
			const char* label)
		{
			auto it = cache.find(dstFormat);
			if (it != cache.end()) return it->second;
			wgpu::RenderPipeline pipeline = BuildEffectPipeline(impl, shader, dstFormat, label);
			if (pipeline) cache.emplace(dstFormat, pipeline);
			return pipeline;
		}

		void RunEffectPass(
			PostProcessor::Impl& impl,
			wgpu::RenderPipeline pipeline,
			wgpu::TextureView srcView,
			wgpu::TextureView dstView,
			wgpu::Buffer uniformBuffer,
			const void* uniformData,
			size_t uniformSize,
			const char* passLabel,
			bool clearTarget)
		{
			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue  queue  = WebGPUBackend::GetQueue();
			if (!device || !queue || !pipeline || !srcView || !dstView) return;

			wgpu::BindGroup bg = GetEffectBinding(impl, srcView, nullptr, uniformBuffer, uniformData, uniformSize);
			if (!bg) {
				FNK_CORE_WARN_TAG("PostProcessor", "{} CreateBindGroup failed", passLabel);
				return;
			}

			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return;

			wgpu::RenderPassColorAttachment colorAtt{};
			colorAtt.view       = dstView;
			colorAtt.loadOp     = clearTarget ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
			colorAtt.storeOp    = wgpu::StoreOp::Store;
			colorAtt.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 0.0 };
			colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label = passLabel;
			passDesc.colorAttachmentCount = 1;
			passDesc.colorAttachments = &colorAtt;
			passDesc.depthStencilAttachment = nullptr;
			GpuPassTrace passTrace(encoder, passDesc);

			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, bg);
			pass.Draw(/*vertexCount=*/3, /*instanceCount=*/1, /*firstVertex=*/0, /*firstInstance=*/0);
			pass.End();
			passTrace.Resolve();
		}

		wgpu::RenderPipeline GetCustomEffectPipeline(PostProcessor::Impl& impl, const CustomShaderProgram& program, wgpu::TextureFormat dstFormat) {
			const uint64_t key = (program.Id << 16) ^ static_cast<uint64_t>(dstFormat);
			if (auto it = impl.CustomPipelines.find(key); it != impl.CustomPipelines.end()) return it->second;
			// Recompiles leave old ids behind; rebuilding the few live ones is cheap.
			if (impl.CustomPipelines.size() > 64) impl.CustomPipelines.clear();

			wgpu::BindGroupLayout customLayout = impl.CustomBindings.GetLayout(program.Description);
			wgpu::PipelineLayout& layout = impl.CustomPipelineLayouts[program.Description.TextureCount];
			if (!layout && customLayout) {
				const wgpu::BindGroupLayout layouts[3] = { impl.BindGroupLayout, customLayout, impl.SceneLayout };
				wgpu::PipelineLayoutDescriptor layoutDesc{};
				layoutDesc.bindGroupLayoutCount = 3;
				layoutDesc.bindGroupLayouts = layouts;
				layoutDesc.label = "postprocess-custom-layout";
				layout = WebGPUBackend::GetDevice().CreatePipelineLayout(&layoutDesc);
			}

			// Same blend as the built-in effects, so a translucent result composites like theirs.
			const wgpu::BlendState blend = CustomShaderGpu::MakeBlendState(ShaderBlend::Alpha);
			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = dstFormat;
			colorTarget.blend = &blend;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			wgpu::FragmentState fragment{};
			fragment.module = program.Module;
			fragment.entryPoint = "fs_main";
			fragment.targetCount = 1;
			fragment.targets = &colorTarget;
			wgpu::ConstantEntry decodeOutput{};
			decodeOutput.key = "fnk_decodeOutput";
			decodeOutput.value = 1.0;
			if (WebGPUBackend::IsSrgbFormat(dstFormat)) {
				fragment.constantCount = 1;
				fragment.constants = &decodeOutput;
			}

			wgpu::RenderPipelineDescriptor desc{};
			desc.label = "postprocess-custom-pipeline";
			desc.layout = layout;
			desc.vertex.module = program.Module;
			desc.vertex.entryPoint = "vs_main";
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.primitive.cullMode = wgpu::CullMode::None;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFFu;

			wgpu::RenderPipeline pipeline = layout ? CustomShaderGpu::CreatePipeline(desc, program) : nullptr;
			impl.CustomPipelines.emplace(key, pipeline);
			return pipeline;
		}

		void RunCustomEffectPass(PostProcessor::Impl& impl, uint64_t materialGuid, const Material* material,
			const CustomShaderProgram* program, wgpu::TextureView srcView, wgpu::TextureView dstView, wgpu::TextureFormat dstFormat,
			bool clearTarget)
		{
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device || !srcView || !dstView) return;
			wgpu::RenderPipeline pipeline;
			wgpu::BindGroup materialGroup;
			for (int attempt = 0; attempt < 2 && program; ++attempt) {
				pipeline = GetCustomEffectPipeline(impl, *program, dstFormat);
				materialGroup = pipeline ? impl.CustomBindings.GetGroup(materialGuid, material, *program) : nullptr;
				if (pipeline && materialGroup) break;
				program = program->IsFallback ? nullptr : CustomShaderGpu::GetFallback(ShaderTarget::PostProcess);
			}
			if (!pipeline || !materialGroup) return;

			wgpu::BindGroup sourceGroup = GetSourceBinding(impl, srcView, false);
			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!sourceGroup || !encoder) return;

			wgpu::RenderPassColorAttachment colorAtt{};
			colorAtt.view       = dstView;
			colorAtt.loadOp     = clearTarget ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
			colorAtt.storeOp    = wgpu::StoreOp::Store;
			colorAtt.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 0.0 };
			colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label = "postprocess-custom";
			passDesc.colorAttachmentCount = 1;
			passDesc.colorAttachments = &colorAtt;
			GpuPassTrace passTrace(encoder, passDesc);

			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, sourceGroup);
			pass.SetBindGroup(1, materialGroup);
			pass.SetBindGroup(2, impl.SceneGroup);
			pass.Draw(3, 1, 0, 0);
			pass.End();
			passTrace.Resolve();
			impl.SceneSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
		}

		wgpu::TextureView ViewOf(const Framebuffer& fb) {
			WebGPUBackend::FramebufferLookup look =
				WebGPUBackend::LookupFramebufferByFboId(fb.GetBackendId());
			return look.Valid ? look.ColorView : nullptr;
		}

		// Clear a target to transparent via an empty load-clear render pass. Effect passes blend, so a
		// destination reused across frames must start at zero or a transparent background smears.
		void ClearViewTransparent(wgpu::TextureView view) {
			if (!view) return;
			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return;

			wgpu::RenderPassColorAttachment colorAtt{};
			colorAtt.view       = view;
			colorAtt.loadOp     = wgpu::LoadOp::Clear;
			colorAtt.storeOp    = wgpu::StoreOp::Store;
			colorAtt.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 0.0 };
			colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label                = "postprocess-pingpong-clear";
			passDesc.colorAttachmentCount = 1;
			passDesc.colorAttachments     = &colorAtt;
			GpuPassTrace passTrace(encoder, passDesc);

			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
			pass.End();
			passTrace.Resolve();
		}

		wgpu::RenderPipeline BuildCompositePipeline(
			PostProcessor::Impl& impl,
			const Shader& shader,
			wgpu::TextureFormat dstFormat)
		{
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return nullptr;

			WebGPUBackend::ShaderLookup look = WebGPUBackend::LookupShader(shader.GetHandle());
			if (!look.Valid) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"Composite shader module not resolvable");
				return nullptr;
			}

			wgpu::VertexState vertexState{};
			vertexState.module = look.Module;
			vertexState.entryPoint = "vs_main";
			vertexState.bufferCount = 0;

			wgpu::BlendState blend{};
			blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
			blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.color.operation = wgpu::BlendOperation::Add;
			blend.alpha.srcFactor = wgpu::BlendFactor::One;
			blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.alpha.operation = wgpu::BlendOperation::Add;

			wgpu::ColorTargetState colorTarget{};
			colorTarget.format = dstFormat;
			colorTarget.blend = &blend;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			wgpu::FragmentState fragmentState{};
			fragmentState.module = look.Module;
			fragmentState.entryPoint = "fs_main";
			fragmentState.targetCount = 1;
			fragmentState.targets = &colorTarget;

			wgpu::RenderPipelineDescriptor desc{};
			desc.label = "postprocess-composite-pipeline";
			desc.layout = impl.CompositePipelineLayout;
			desc.vertex = vertexState;
			desc.fragment = &fragmentState;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.primitive.frontFace = wgpu::FrontFace::CCW;
			desc.primitive.cullMode = wgpu::CullMode::None;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFFu;

			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
			if (!pipeline) {
				FNK_CORE_ERROR_TAG("PostProcessor",
					"CreateRenderPipeline (composite) failed for dstFormat={}",
					static_cast<int>(dstFormat));
			}
			return pipeline;
		}

		wgpu::RenderPipeline GetOrCreateCompositePipeline(
			PostProcessor::Impl& impl,
			const Shader& shader,
			wgpu::TextureFormat dstFormat)
		{
			auto it = impl.CompositePipelines.find(dstFormat);
			if (it != impl.CompositePipelines.end()) return it->second;
			wgpu::RenderPipeline p = BuildCompositePipeline(impl, shader, dstFormat);
			if (p) impl.CompositePipelines.emplace(dstFormat, p);
			return p;
		}

		void RunCompositePass(
			PostProcessor::Impl& impl,
			wgpu::RenderPipeline pipeline,
			wgpu::TextureView sceneView,
			wgpu::TextureView bloomView,
			wgpu::TextureView dstView,
			wgpu::Buffer uniformBuffer,
			const void* uniformData,
			size_t uniformSize,
			bool clearTarget)
		{
			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue  queue  = WebGPUBackend::GetQueue();
			if (!device || !queue || !pipeline
				|| !sceneView || !bloomView || !dstView) return;

			wgpu::BindGroup bg = GetEffectBinding(impl, sceneView, bloomView, uniformBuffer, uniformData, uniformSize);
			if (!bg) {
				FNK_CORE_WARN_TAG("PostProcessor",
					"Composite CreateBindGroup failed");
				return;
			}

			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return;

			wgpu::RenderPassColorAttachment colorAtt{};
			colorAtt.view = dstView;
			colorAtt.loadOp = clearTarget ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
			colorAtt.storeOp = wgpu::StoreOp::Store;
			colorAtt.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 0.0 };
			colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label = "postprocess-composite";
			passDesc.colorAttachmentCount = 1;
			passDesc.colorAttachments = &colorAtt;
			GpuPassTrace passTrace(encoder, passDesc);

			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, bg);
			pass.Draw(3, 1, 0, 0);
			pass.End();
			passTrace.Resolve();
		}
	}
} // namespace Funke

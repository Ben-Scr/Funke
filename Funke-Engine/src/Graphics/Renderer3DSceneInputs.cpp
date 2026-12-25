#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Profiling/Profiler.hpp"

// `// @sceneInputs` custom Mesh3D shaders read the scene behind them (refraction, depth fade). After the opaque and
// the ordinary blended surfaces, the colour target is resolved (MSAA) or copied (single sample) into a texture, and
// these surfaces draw in a final pass whose depth attachment is read-only, so the same depth can be sampled.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		struct SceneInputUniforms {
			glm::mat4 InvViewProjection{ 1.0f };
			glm::vec4 Params{ 0.0f };
		};

		constexpr const char* k_SceneCopyWGSL = R"WGSL(
@group(0) @binding(0) var source: texture_2d<f32>;

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}

@fragment
fn fs_main(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	return textureLoad(source, vec2<i32>(position.xy), 0);
}
)WGSL";

		wgpu::Texture CreateDummy(wgpu::Device device, wgpu::TextureFormat format, uint32_t samples, const char* label) {
			wgpu::TextureDescriptor desc{};
			desc.size = { 1, 1, 1 };
			desc.format = format;
			desc.sampleCount = samples;
			// Multisampled textures must be render attachments.
			desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment;
			desc.label = label;
			return device.CreateTexture(&desc);
		}
	}

	bool Renderer3D::GpuState::InitializeSceneInputs(wgpu::Device device) {
		wgpu::BindGroupLayoutEntry entries[5] = {};
		entries[0].binding = 0;
		entries[0].visibility = wgpu::ShaderStage::Fragment;
		entries[0].texture.sampleType = wgpu::TextureSampleType::Float;
		entries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		entries[1].binding = 1;
		entries[1].visibility = wgpu::ShaderStage::Fragment;
		entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
		for (uint32_t i = 2; i < 4; ++i) {
			entries[i].binding = i;
			entries[i].visibility = wgpu::ShaderStage::Fragment;
			entries[i].texture.sampleType = wgpu::TextureSampleType::Depth;
			entries[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[i].texture.multisampled = i == 3;
		}
		entries[4] = UniformEntry(4, sizeof(SceneInputUniforms), wgpu::ShaderStage::Fragment);
		SceneInputLayout = CreateLayout(device, entries, 5, "renderer3d-scene-inputs-bgl");
		SceneInputUniformBuffer = CreateUniformBuffer(device, sizeof(SceneInputUniforms), "renderer3d-scene-inputs-ubo");

		wgpu::SamplerDescriptor sampler{};
		sampler.addressModeU = wgpu::AddressMode::ClampToEdge;
		sampler.addressModeV = wgpu::AddressMode::ClampToEdge;
		sampler.magFilter = wgpu::FilterMode::Linear;
		sampler.minFilter = wgpu::FilterMode::Linear;
		sampler.label = "renderer3d-scene-inputs-sampler";
		SceneInputSampler = device.CreateSampler(&sampler);

		SceneInputDummyColor = CreateDummy(device, wgpu::TextureFormat::RGBA8Unorm, 1, "renderer3d-scene-color-dummy");
		SceneInputDummyDepth = CreateDummy(device, wgpu::TextureFormat::Depth32Float, 1, "renderer3d-scene-depth-dummy");
		SceneInputDummyDepthMs = CreateDummy(device, wgpu::TextureFormat::Depth32Float, 4, "renderer3d-scene-depth-dummy-ms");
		SceneInputDummyColorView = SceneInputDummyColor ? SceneInputDummyColor.CreateView() : nullptr;
		SceneInputDummyDepthView = SceneInputDummyDepth ? SceneInputDummyDepth.CreateView() : nullptr;
		SceneInputDummyDepthMsView = SceneInputDummyDepthMs ? SceneInputDummyDepthMs.CreateView() : nullptr;
		if (!SceneInputLayout || !SceneInputUniformBuffer || !SceneInputSampler || !SceneInputDummyColorView
			|| !SceneInputDummyDepthView || !SceneInputDummyDepthMsView) {
			return false;
		}

		wgpu::BindGroupEntry groupEntries[5] = {};
		groupEntries[0].binding = 0;
		groupEntries[0].textureView = SceneInputDummyColorView;
		groupEntries[1].binding = 1;
		groupEntries[1].sampler = SceneInputSampler;
		groupEntries[2].binding = 2;
		groupEntries[2].textureView = SceneInputDummyDepthView;
		groupEntries[3].binding = 3;
		groupEntries[3].textureView = SceneInputDummyDepthMsView;
		groupEntries[4].binding = 4;
		groupEntries[4].buffer = SceneInputUniformBuffer;
		groupEntries[4].size = sizeof(SceneInputUniforms);
		wgpu::BindGroupDescriptor groupDesc{};
		groupDesc.label = "renderer3d-scene-inputs-dummy-bg";
		groupDesc.layout = SceneInputLayout;
		groupDesc.entryCount = 5;
		groupDesc.entries = groupEntries;
		SceneInputDummyGroup = device.CreateBindGroup(&groupDesc);

		wgpu::ShaderSourceWGSL source{};
		source.code = k_SceneCopyWGSL;
		wgpu::ShaderModuleDescriptor moduleDesc{};
		moduleDesc.nextInChain = &source;
		moduleDesc.label = "renderer3d-scene-copy";
		SceneCopyModule = device.CreateShaderModule(&moduleDesc);
		if (!WebGPUBackend::ShaderModuleCompiled(SceneCopyModule)) SceneCopyModule = nullptr;
		wgpu::BindGroupLayoutEntry copyEntry{};
		copyEntry.binding = 0;
		copyEntry.visibility = wgpu::ShaderStage::Fragment;
		copyEntry.texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
		copyEntry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
		SceneCopyLayout = CreateLayout(device, &copyEntry, 1, "renderer3d-scene-copy-bgl");
		SceneCopyPipelineLayout = SceneCopyLayout ? CreatePipelineLayout(device, &SceneCopyLayout, 1, "renderer3d-scene-copy-layout") : nullptr;

		SceneInputsReady = static_cast<bool>(SceneInputDummyGroup);
		return SceneInputsReady;
	}

	wgpu::PipelineLayout Renderer3D::GpuState::GetSceneInputPipelineLayout(uint32_t textureCount, const wgpu::BindGroupLayout& customLayout) {
		if (!SceneInputsReady || !customLayout) return nullptr;
		wgpu::PipelineLayout& layout = SceneInputPipelineLayouts[textureCount];
		if (!layout) {
			const wgpu::BindGroupLayout layouts[3] = { FrameLayout, customLayout, SceneInputLayout };
			layout = CreatePipelineLayout(WebGPUBackend::GetDevice(), layouts, 3, "renderer3d-custom-scene-layout");
		}
		return layout;
	}

	wgpu::TextureView Renderer3D::GpuState::CaptureSceneColor(wgpu::Device device, wgpu::CommandEncoder& encoder,
		const WebGPUBackend::CurrentTargetInfo& target) {
		// The swap chain allows neither sampling nor a resolve; there the surfaces draw with hasSceneInputs() false.
		const bool msaa = target.SampleCount > 1;
		const bool canCapture = msaa || !target.IsSwapChain;
		wgpu::TextureView colorCopy;
		if (canCapture) {
			SceneCopy& copy = PickSceneCopy(SceneColorCopies, target.Width, target.Height, target.ColorFormat, 1);
			if (!copy.Matches(target.Width, target.Height, target.ColorFormat, 1)) {
				wgpu::TextureDescriptor desc{};
				desc.size = { target.Width, target.Height, 1 };
				desc.format = target.ColorFormat;
				desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
				desc.label = "renderer3d-scene-color-copy";
				copy.Texture = device.CreateTexture(&desc);
				copy.View = copy.Texture ? copy.Texture.CreateView() : nullptr;
				SceneInputGroup = nullptr;
			}
			colorCopy = copy.View;
		}
		if (msaa && ScenePass) ScenePass->Flush(colorCopy);
		else if (colorCopy && msaa) {
			// A pass without draws resolves the multisampled colour into the copy and keeps the samples.
			wgpu::RenderPassColorAttachment resolve{};
			resolve.view = target.ColorView;
			resolve.resolveTarget = colorCopy;
			resolve.loadOp = wgpu::LoadOp::Load;
			resolve.storeOp = wgpu::StoreOp::Store;
			resolve.depthSlice = wgpu::kDepthSliceUndefined;
			wgpu::RenderPassDescriptor desc{};
			desc.label = "renderer3d-scene-color-resolve";
			desc.colorAttachmentCount = 1;
			desc.colorAttachments = &resolve;
			encoder.BeginRenderPass(&desc).End();
		}
		else if (colorCopy) {
			wgpu::RenderPipeline& pipeline = SceneCopyPipelines[static_cast<uint32_t>(target.ColorFormat)];
			if (!pipeline && SceneCopyModule && SceneCopyPipelineLayout) {
				wgpu::ColorTargetState colorTarget{};
				colorTarget.format = target.ColorFormat;
				colorTarget.writeMask = wgpu::ColorWriteMask::All;
				wgpu::FragmentState fragment{};
				fragment.module = SceneCopyModule;
				fragment.entryPoint = "fs_main";
				fragment.targetCount = 1;
				fragment.targets = &colorTarget;
				wgpu::RenderPipelineDescriptor desc{};
				desc.label = "renderer3d-scene-color-copy-pipeline";
				desc.layout = SceneCopyPipelineLayout;
				desc.vertex.module = SceneCopyModule;
				desc.vertex.entryPoint = "vs_main";
				desc.fragment = &fragment;
				desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
				desc.multisample.count = 1;
				desc.multisample.mask = 0xFFFFFFFF;
				pipeline = device.CreateRenderPipeline(&desc);
			}
			wgpu::BindGroupEntry entry{};
			entry.binding = 0;
			entry.textureView = target.ColorView;
			wgpu::BindGroupDescriptor groupDesc{};
			groupDesc.label = "renderer3d-scene-copy-bg";
			groupDesc.layout = SceneCopyLayout;
			groupDesc.entryCount = 1;
			groupDesc.entries = &entry;
			wgpu::BindGroup group = pipeline ? device.CreateBindGroup(&groupDesc) : nullptr;
			if (group) {
				wgpu::RenderPassColorAttachment copy{};
				copy.view = colorCopy;
				copy.loadOp = wgpu::LoadOp::Clear;
				copy.storeOp = wgpu::StoreOp::Store;
				copy.depthSlice = wgpu::kDepthSliceUndefined;
				wgpu::RenderPassDescriptor desc{};
				desc.label = "renderer3d-scene-color-copy";
				desc.colorAttachmentCount = 1;
				desc.colorAttachments = &copy;
				wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
				pass.SetPipeline(pipeline);
				pass.SetBindGroup(0, group);
				pass.Draw(3);
				pass.End();
			}
			else {
				colorCopy = nullptr;
			}
		}
		return colorCopy;
	}

	wgpu::TextureView Renderer3D::GpuState::CaptureSceneDepth(wgpu::Device device, wgpu::CommandEncoder& encoder, const wgpu::Texture& source) {
		if (!source) return nullptr;
		const wgpu::Extent3D size{ source.GetWidth(), source.GetHeight(), 1 };
		SceneCopy& copy = PickSceneCopy(SceneDepthCopies, size.width, size.height, source.GetFormat(), source.GetSampleCount());
		if (!copy.Matches(size.width, size.height, source.GetFormat(), source.GetSampleCount())) {
			wgpu::TextureDescriptor desc{};
			desc.size = size;
			desc.format = source.GetFormat();
			desc.sampleCount = source.GetSampleCount();
			desc.usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding;
			// Multisampled textures must also be attachments.
			if (desc.sampleCount > 1) desc.usage |= wgpu::TextureUsage::RenderAttachment;
			desc.label = "renderer3d-scene-depth-copy";
			copy.Texture = device.CreateTexture(&desc);
			wgpu::TextureViewDescriptor viewDesc{};
			viewDesc.aspect = wgpu::TextureAspect::DepthOnly;
			copy.View = copy.Texture ? copy.Texture.CreateView(&viewDesc) : nullptr;
			SceneInputGroup = nullptr;
		}
		if (!copy.View) return nullptr;
		wgpu::TexelCopyTextureInfo from{};
		from.texture = source;
		wgpu::TexelCopyTextureInfo to{};
		to.texture = copy.Texture;
		encoder.CopyTextureToTexture(&from, &to, &size);
		return copy.View;
	}

	uint32_t Renderer3D::GpuState::DrawSceneInputs(wgpu::Device device, wgpu::CommandEncoder& encoder,
		const WebGPUBackend::CurrentTargetInfo& target, const wgpu::TextureView& depthView, const glm::mat4& relativeViewProjection) {
		if (SceneInputDraws.empty() || !SceneInputsReady) return 0;
		FUNKE_PROFILE_SCOPE("Renderer3D.SceneInputs");

		const bool msaa = target.SampleCount > 1;
		wgpu::TextureView colorCopy = CaptureSceneColor(device, encoder, target);

		// Depth: sampled through a depth-only view while the pass keeps the attachment read-only, or from a copy when a
		// surface writes it.
		wgpu::TextureView sceneDepth = target.HasDepth ? WebGPUBackend::LookupFramebufferDepthSampleViewForAttachment(target.DepthView)
			: GetOwnDepthSampleView();
		if (SceneInputWritesDepth) {
			sceneDepth = CaptureSceneDepth(device, encoder,
				target.HasDepth ? WebGPUBackend::LookupFramebufferDepthTextureForAttachment(target.DepthView) : OwnDepthTexture);
		}
		const bool depthMs = sceneDepth && target.HasDepth && msaa;

		SceneInputUniforms uniforms{};
		uniforms.InvViewProjection = glm::inverse(relativeViewProjection);
		uniforms.Params = glm::vec4(colorCopy ? 1.0f : 0.0f, sceneDepth ? (depthMs ? static_cast<float>(target.SampleCount) : 1.0f) : 0.0f, 0.0f, 0.0f);
		device.GetQueue().WriteBuffer(SceneInputUniformBuffer, 0, &uniforms, sizeof(uniforms));

		const WGPUTextureView colorKey = colorCopy ? colorCopy.Get() : SceneInputDummyColorView.Get();
		const WGPUTextureView depthKey = sceneDepth ? sceneDepth.Get() : nullptr;
		if (!SceneInputGroup || SceneInputGroupColor != colorKey || SceneInputGroupDepth != depthKey || SceneInputGroupMs != depthMs) {
			wgpu::BindGroupEntry entries[5] = {};
			entries[0].binding = 0;
			entries[0].textureView = colorCopy ? colorCopy : SceneInputDummyColorView;
			entries[1].binding = 1;
			entries[1].sampler = SceneInputSampler;
			entries[2].binding = 2;
			entries[2].textureView = sceneDepth && !depthMs ? sceneDepth : SceneInputDummyDepthView;
			entries[3].binding = 3;
			entries[3].textureView = sceneDepth && depthMs ? sceneDepth : SceneInputDummyDepthMsView;
			entries[4].binding = 4;
			entries[4].buffer = SceneInputUniformBuffer;
			entries[4].size = sizeof(SceneInputUniforms);
			wgpu::BindGroupDescriptor desc{};
			desc.label = "renderer3d-scene-inputs-bg";
			desc.layout = SceneInputLayout;
			desc.entryCount = 5;
			desc.entries = entries;
			SceneInputGroup = device.CreateBindGroup(&desc);
			SceneInputGroupColor = colorKey;
			SceneInputGroupDepth = depthKey;
			SceneInputGroupMs = depthMs;
		}
		if (!SceneInputGroup) return 0;

		const auto drawSurfaces = [this, format = target.ColorFormat, samples = target.SampleCount](const wgpu::RenderPassEncoder& pass) {
			pass.SetBindGroup(2, SceneInputGroup);
			GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ pass.Get() },
				{ InstanceBuffer.Get(), format, k_DepthFormat, samples }, SceneInputDraws);
		};
		if (ScenePass) {
			using Reads = MultisampledScenePass::Reads;
			ScenePass->Add("renderer3d-scene-input-surfaces", drawSurfaces,
				Reads::ColorCopy | (sceneDepth && !SceneInputWritesDepth ? Reads::Depth : Reads::None));
			return static_cast<uint32_t>(SceneInputDraws.size());
		}

		wgpu::RenderPassColorAttachment colorAttachment{};
		colorAttachment.view = target.ColorView;
		colorAttachment.loadOp = wgpu::LoadOp::Load;
		colorAttachment.storeOp = wgpu::StoreOp::Store;
		colorAttachment.depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDepthStencilAttachment depthAttachment{};
		depthAttachment.view = depthView;
		// Ignored without a clear, but browsers reject the non-finite default.
		depthAttachment.depthClearValue = 1.0f;
		if (sceneDepth && !SceneInputWritesDepth) {
			depthAttachment.depthReadOnly = true;
			depthAttachment.stencilReadOnly = true;
		}
		else {
			depthAttachment.depthLoadOp = wgpu::LoadOp::Load;
			depthAttachment.depthStoreOp = wgpu::StoreOp::Store;
			depthAttachment.stencilLoadOp = wgpu::LoadOp::Load;
			depthAttachment.stencilStoreOp = wgpu::StoreOp::Store;
		}
		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "renderer3d-scene-input-surfaces";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAttachment;
		passDesc.depthStencilAttachment = &depthAttachment;
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		drawSurfaces(pass);
		pass.End();
		return static_cast<uint32_t>(SceneInputDraws.size());
	}
}

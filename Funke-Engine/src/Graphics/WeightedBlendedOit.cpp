#include "pch.hpp"
#include "Graphics/WeightedBlendedOit.hpp"

#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Profiling/GpuTimer.hpp"

namespace Funke {
	namespace {
		constexpr const char* k_CompositeWGSL = R"WGSL(
@group(0) @binding(0) var accumTexture: texture_2d<f32>;
@group(0) @binding(1) var revealTexture: texture_2d<f32>;

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}

// Weighted average color of every layer, covering 1 - product(1 - alpha). One layer reproduces plain alpha blending.
@fragment
fn fs_main(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let reveal = textureLoad(revealTexture, pixel, 0).r;
	if (reveal >= 0.999) { discard; }
	// An overflowed sum would turn the division into NaN.
	let accum = min(textureLoad(accumTexture, pixel, 0), vec4<f32>(65000.0));
	return vec4<f32>(accum.rgb / max(accum.a, 1e-5), 1.0 - reveal);
}
)WGSL";

		uint64_t BytesPerPixel(wgpu::TextureFormat format) {
			return format == WeightedBlendedOit::k_AccumFormat ? 8u : 1u;
		}
	}

	bool WeightedBlendedOit::EnsureShared(wgpu::Device device) {
		if (m_SharedAttempted) return static_cast<bool>(m_PipelineLayout);
		m_SharedAttempted = true;
		wgpu::ShaderSourceWGSL source{};
		source.code = k_CompositeWGSL;
		wgpu::ShaderModuleDescriptor moduleDesc{};
		moduleDesc.nextInChain = &source;
		moduleDesc.label = "renderer3d-oit-composite";
		m_Module = device.CreateShaderModule(&moduleDesc);
		if (!WebGPUBackend::ShaderModuleCompiled(m_Module)) {
			FNK_CORE_ERROR_TAG("Renderer3D", "Weighted blended transparency composite shader failed to compile");
			m_Module = nullptr;
			return false;
		}
		wgpu::BindGroupLayoutEntry entries[2] = {};
		for (uint32_t i = 0; i < 2; ++i) {
			entries[i].binding = i;
			entries[i].visibility = wgpu::ShaderStage::Fragment;
			entries[i].texture.sampleType = wgpu::TextureSampleType::UnfilterableFloat;
			entries[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		}
		wgpu::BindGroupLayoutDescriptor layoutDesc{};
		layoutDesc.entryCount = 2;
		layoutDesc.entries = entries;
		layoutDesc.label = "renderer3d-oit-composite-bgl";
		m_Layout = device.CreateBindGroupLayout(&layoutDesc);
		wgpu::PipelineLayoutDescriptor pipelineLayoutDesc{};
		pipelineLayoutDesc.bindGroupLayoutCount = 1;
		pipelineLayoutDesc.bindGroupLayouts = &m_Layout;
		pipelineLayoutDesc.label = "renderer3d-oit-composite-layout";
		m_PipelineLayout = m_Layout ? device.CreatePipelineLayout(&pipelineLayoutDesc) : nullptr;
		return static_cast<bool>(m_PipelineLayout);
	}

	const WeightedBlendedOit::Targets* WeightedBlendedOit::Acquire(wgpu::Device device, uint32_t width, uint32_t height, uint32_t sampleCount) {
		if (!device || width == 0 || height == 0 || !EnsureShared(device)) return nullptr;
		++m_Use;
		for (Targets& slot : m_Slots) {
			if (slot.CompositeGroup && slot.Width == width && slot.Height == height && slot.SampleCount == sampleCount) {
				slot.LastUse = m_Use;
				return &slot;
			}
		}
		Targets& slot = m_Slots[0].LastUse <= m_Slots[1].LastUse ? m_Slots[0] : m_Slots[1];
		slot = Targets{};

		auto create = [&](wgpu::TextureFormat format, uint32_t samples, wgpu::TextureUsage usage, const char* label) {
			wgpu::TextureDescriptor desc{};
			desc.size = { width, height, 1 };
			desc.format = format;
			desc.sampleCount = samples;
			desc.usage = usage;
			desc.label = label;
			wgpu::Texture texture = device.CreateTexture(&desc);
			if (texture) slot.Bytes += uint64_t(width) * height * samples * BytesPerPixel(format);
			return texture;
		};
		const wgpu::TextureUsage sampled = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
		if (sampleCount > 1) {
			slot.Textures[0] = create(k_AccumFormat, sampleCount, wgpu::TextureUsage::RenderAttachment, "renderer3d-oit-accum-msaa");
			slot.Textures[1] = create(k_RevealFormat, sampleCount, wgpu::TextureUsage::RenderAttachment, "renderer3d-oit-reveal-msaa");
			slot.Textures[2] = create(k_AccumFormat, 1, sampled, "renderer3d-oit-accum");
			slot.Textures[3] = create(k_RevealFormat, 1, sampled, "renderer3d-oit-reveal");
			if (!slot.Textures[0] || !slot.Textures[1] || !slot.Textures[2] || !slot.Textures[3]) { slot = Targets{}; return nullptr; }
			slot.Accum = slot.Textures[0].CreateView();
			slot.Reveal = slot.Textures[1].CreateView();
			slot.AccumResolve = slot.Textures[2].CreateView();
			slot.RevealResolve = slot.Textures[3].CreateView();
		}
		else {
			slot.Textures[0] = create(k_AccumFormat, 1, sampled, "renderer3d-oit-accum");
			slot.Textures[1] = create(k_RevealFormat, 1, sampled, "renderer3d-oit-reveal");
			if (!slot.Textures[0] || !slot.Textures[1]) { slot = Targets{}; return nullptr; }
			slot.Accum = slot.Textures[0].CreateView();
			slot.Reveal = slot.Textures[1].CreateView();
		}

		wgpu::BindGroupEntry entries[2] = {};
		entries[0].binding = 0;
		entries[0].textureView = slot.AccumResolve ? slot.AccumResolve : slot.Accum;
		entries[1].binding = 1;
		entries[1].textureView = slot.RevealResolve ? slot.RevealResolve : slot.Reveal;
		wgpu::BindGroupDescriptor groupDesc{};
		groupDesc.layout = m_Layout;
		groupDesc.entryCount = 2;
		groupDesc.entries = entries;
		groupDesc.label = "renderer3d-oit-composite-bg";
		slot.CompositeGroup = device.CreateBindGroup(&groupDesc);
		if (!slot.CompositeGroup) { slot = Targets{}; return nullptr; }
		slot.Width = width;
		slot.Height = height;
		slot.SampleCount = sampleCount;
		slot.LastUse = m_Use;
		return &slot;
	}

	void WeightedBlendedOit::FillAttachments(const Targets& targets, wgpu::RenderPassColorAttachment (&out)[2]) const {
		const bool msaa = static_cast<bool>(targets.AccumResolve);
		for (int i = 0; i < 2; ++i) {
			out[i] = {};
			out[i].view = i == 0 ? targets.Accum : targets.Reveal;
			out[i].resolveTarget = msaa ? (i == 0 ? targets.AccumResolve : targets.RevealResolve) : nullptr;
			out[i].loadOp = wgpu::LoadOp::Clear;
			out[i].storeOp = msaa ? wgpu::StoreOp::Discard : wgpu::StoreOp::Store;
			out[i].clearValue = i == 0 ? wgpu::Color{ 0.0, 0.0, 0.0, 0.0 } : wgpu::Color{ 1.0, 1.0, 1.0, 1.0 };
			out[i].depthSlice = wgpu::kDepthSliceUndefined;
		}
	}

	wgpu::RenderPipeline WeightedBlendedOit::GetCompositePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount) {
		const uint64_t key = static_cast<uint64_t>(static_cast<uint32_t>(colorFormat)) | (static_cast<uint64_t>(sampleCount) << 32);
		if (auto it = m_Pipelines.find(key); it != m_Pipelines.end()) return it->second;

		wgpu::BlendState blend{};
		blend.color.operation = wgpu::BlendOperation::Add;
		blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
		blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
		// Same alpha rule as the sorted transparent pipeline: the target's alpha stays opaque.
		blend.alpha.operation = wgpu::BlendOperation::Add;
		blend.alpha.srcFactor = wgpu::BlendFactor::One;
		blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;
		colorTarget.blend = &blend;
		wgpu::FragmentState fragment{};
		fragment.module = m_Module;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-oit-composite-pipeline";
		desc.layout = m_PipelineLayout;
		desc.vertex.module = m_Module;
		desc.vertex.entryPoint = "vs_main";
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;
		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
		m_Pipelines.emplace(key, pipeline);
		return pipeline;
	}

	void WeightedBlendedOit::Composite(wgpu::Device device, wgpu::CommandEncoder encoder, const Targets& targets,
		wgpu::TextureView colorView, wgpu::TextureFormat colorFormat, uint32_t sampleCount) {
		wgpu::RenderPipeline pipeline = GetCompositePipeline(device, colorFormat, sampleCount);
		if (!pipeline || !colorView) return;
		wgpu::RenderPassColorAttachment color{};
		color.view = colorView;
		color.loadOp = wgpu::LoadOp::Load;
		color.storeOp = wgpu::StoreOp::Store;
		color.depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDescriptor desc{};
		desc.label = "renderer3d-oit-composite";
		desc.colorAttachmentCount = 1;
		desc.colorAttachments = &color;
		GpuPassTrace trace(encoder, desc);
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		pass.SetPipeline(pipeline);
		pass.SetBindGroup(0, targets.CompositeGroup);
		pass.Draw(3);
		pass.End();
		trace.Resolve();
	}

	uint64_t WeightedBlendedOit::GetTargetBytes() const {
		uint64_t bytes = 0;
		for (const Targets& slot : m_Slots) bytes += slot.Bytes;
		return bytes;
	}

	void WeightedBlendedOit::Shutdown() {
		m_Slots = {};
		m_Pipelines.clear();
		m_PipelineLayout = nullptr;
		m_Layout = nullptr;
		m_Module = nullptr;
		m_SharedAttempted = false;
	}

}

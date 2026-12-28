#include "pch.hpp"
#include "Graphics/FullscreenEffect.hpp"

#include "Core/Log.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Backend/WebValidation.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Profiling/GpuTimer.hpp"
#include <cstring>
#include <string>

namespace Funke {

	struct FullscreenEffect::Impl {
#if defined(FNK_PLATFORM_WEB)
		std::shared_ptr<WebValidation> Validation;
#endif
		wgpu::BindGroupLayout Layout;
		wgpu::RenderPipeline Pipeline;
		wgpu::Buffer Uniforms;
		wgpu::Sampler Sampler;
		Framebuffer Output;
		uint32_t UniformBytes = 0;
		uint32_t ExtraTextures = 0;
	};
	namespace {
		constexpr uint32_t k_MaxExtraTextures = 4;
	}

	FullscreenEffect::FullscreenEffect() = default;
	FullscreenEffect::~FullscreenEffect() = default;

	bool FullscreenEffect::IsInitialized() const {
#if defined(FNK_PLATFORM_WEB)
		if (m_Impl && m_Impl->Validation) {
			if (!m_Impl->Validation->Complete) return false;
			if (!m_Impl->Validation->Error.empty()) {
				FNK_CORE_ERROR_TAG("FullscreenEffect", "{}", m_Impl->Validation->Error);
				m_Impl->Pipeline = nullptr;
			}
			m_Impl->Validation.reset();
		}
#endif
		return m_Impl && m_Impl->Pipeline;
	}

	void FullscreenEffect::Shutdown() {
		m_Impl.reset();
	}

	bool FullscreenEffect::Initialize(std::string_view wgsl, uint32_t uniformBytes) {
		return Initialize(wgsl, uniformBytes, 0);
	}

	bool FullscreenEffect::Initialize(std::string_view wgsl, uint32_t uniformBytes, uint32_t extraTextures) {
		if (IsInitialized()) return true;
#if defined(FNK_PLATFORM_WEB)
		if (m_Impl) return false;
#endif
		if (wgsl.empty() || uniformBytes == 0 || uniformBytes % 16 != 0 || uniformBytes > 16384
			|| extraTextures > k_MaxExtraTextures) return false;
		const auto device = WebGPUBackend::GetDevice();
		if (!device) return false;
		auto impl = std::make_unique<Impl>();
		const std::string source(wgsl);
		wgpu::ShaderSourceWGSL shaderSource{};
		shaderSource.code = source.c_str();
		wgpu::ShaderModuleDescriptor shaderDesc{};
		shaderDesc.nextInChain = &shaderSource;
		shaderDesc.label = "package-fullscreen-effect";
#if defined(FNK_PLATFORM_WEB)
		device.PushErrorScope(wgpu::ErrorFilter::Validation);
#endif
		const auto shader = device.CreateShaderModule(&shaderDesc);
		std::string error;
#if !defined(FNK_PLATFORM_WEB)
		if (!WebGPUBackend::ShaderModuleCompiled(shader, &error)) {
			FNK_CORE_ERROR_TAG("FullscreenEffect", "{}", error);
			return false;
		}
#endif
		wgpu::BindGroupLayoutEntry entries[3 + k_MaxExtraTextures]{};
		entries[0].binding = 0;
		entries[0].visibility = wgpu::ShaderStage::Fragment;
		entries[0].texture.sampleType = wgpu::TextureSampleType::Float;
		entries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
		entries[1].binding = 1;
		entries[1].visibility = wgpu::ShaderStage::Fragment;
		entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
		entries[2].binding = 2;
		entries[2].visibility = wgpu::ShaderStage::Fragment;
		entries[2].buffer.type = wgpu::BufferBindingType::Uniform;
		entries[2].buffer.minBindingSize = uniformBytes;
		for (uint32_t i = 0; i < extraTextures; ++i) {
			auto& entry = entries[3 + i];
			entry.binding = 3 + i;
			entry.visibility = wgpu::ShaderStage::Fragment;
			entry.texture.sampleType = wgpu::TextureSampleType::Float;
			entry.texture.viewDimension = wgpu::TextureViewDimension::e2D;
		}
		wgpu::BindGroupLayoutDescriptor layoutDesc{};
		layoutDesc.entryCount = 3 + extraTextures;
		layoutDesc.entries = entries;
		impl->Layout = device.CreateBindGroupLayout(&layoutDesc);
		wgpu::PipelineLayoutDescriptor pipelineLayoutDesc{};
		pipelineLayoutDesc.bindGroupLayoutCount = 1;
		pipelineLayoutDesc.bindGroupLayouts = &impl->Layout;
		const auto pipelineLayout = device.CreatePipelineLayout(&pipelineLayoutDesc);
		wgpu::ColorTargetState color{};
		color.format = wgpu::TextureFormat::RGBA16Float;
		color.writeMask = wgpu::ColorWriteMask::All;
		wgpu::FragmentState fragment{};
		fragment.module = shader;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &color;
		wgpu::RenderPipelineDescriptor pipelineDesc{};
		pipelineDesc.layout = pipelineLayout;
		pipelineDesc.vertex.module = shader;
		pipelineDesc.vertex.entryPoint = "vs_main";
		pipelineDesc.fragment = &fragment;
		pipelineDesc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		pipelineDesc.multisample.count = 1;
#if !defined(FNK_PLATFORM_WEB)
		device.PushErrorScope(wgpu::ErrorFilter::Validation);
#endif
		impl->Pipeline = device.CreateRenderPipeline(&pipelineDesc);
#if defined(FNK_PLATFORM_WEB)
		impl->Validation = WebValidation::End(device);
#else
		const auto future = device.PopErrorScope(wgpu::CallbackMode::WaitAnyOnly,
			[&error](wgpu::PopErrorScopeStatus status, wgpu::ErrorType type, wgpu::StringView message) {
				if (status == wgpu::PopErrorScopeStatus::Success && type != wgpu::ErrorType::NoError && message.data)
					error.assign(message.data, message.length == WGPU_STRLEN ? std::strlen(message.data) : message.length);
			});
		wgpu::FutureWaitInfo wait{ future };
		WebGPUBackend::GetInstance().WaitAny(1, &wait, UINT64_MAX);
#endif
		if (!impl->Pipeline || !error.empty()) {
			FNK_CORE_ERROR_TAG("FullscreenEffect", "Invalid pipeline: {}", error);
			return false;
		}
		wgpu::BufferDescriptor bufferDesc{};
		bufferDesc.size = uniformBytes;
		bufferDesc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
		impl->Uniforms = device.CreateBuffer(&bufferDesc);
		wgpu::SamplerDescriptor samplerDesc{};
		samplerDesc.magFilter = wgpu::FilterMode::Nearest;
		samplerDesc.minFilter = wgpu::FilterMode::Nearest;
		samplerDesc.mipmapFilter = wgpu::MipmapFilterMode::Nearest;
		impl->Sampler = device.CreateSampler(&samplerDesc);
		impl->UniformBytes = uniformBytes;
		impl->ExtraTextures = extraTextures;
		m_Impl = std::move(impl);
		return IsInitialized();
	}

	const Framebuffer* FullscreenEffect::Render(const Framebuffer& source, const void* uniforms, size_t uniformBytes) {
		return Render(source, {}, uniforms, uniformBytes);
	}

	const Framebuffer* FullscreenEffect::Render(const Framebuffer& source, std::span<const Framebuffer* const> extras,
		const void* uniforms, size_t uniformBytes) {
		if (!IsInitialized() || !uniforms || uniformBytes != m_Impl->UniformBytes || !source.IsValid()
			|| source.GetSampleCount() != 1 || &source == &m_Impl->Output || extras.size() > m_Impl->ExtraTextures) return nullptr;
		if (!m_Impl->Output.Recreate(source.GetWidth(), source.GetHeight(), TextureFormat::RGBA16F)) return nullptr;
		const auto input = WebGPUBackend::LookupFramebufferByFboId(source.GetBackendId());
		const auto output = WebGPUBackend::LookupFramebufferByFboId(m_Impl->Output.GetBackendId());
		if (!input.Valid || !output.Valid) return nullptr;
		// Shared pass buffers can be reused by Editor View and Game View in the same frame.
		WebGPUBackend::FlushCommands();
		const auto device = WebGPUBackend::GetDevice();
		WebGPUBackend::GetQueue().WriteBuffer(m_Impl->Uniforms, 0, uniforms, uniformBytes);
		wgpu::BindGroupEntry entries[3 + k_MaxExtraTextures]{};
		entries[0].binding = 0;
		entries[0].textureView = input.ColorView;
		entries[1].binding = 1;
		entries[1].sampler = m_Impl->Sampler;
		entries[2].binding = 2;
		entries[2].buffer = m_Impl->Uniforms;
		entries[2].size = uniformBytes;
		for (uint32_t i = 0; i < m_Impl->ExtraTextures; ++i) {
			const Framebuffer* extra = i < extras.size() ? extras[i] : nullptr;
			if (extra && (!extra->IsValid() || extra == &m_Impl->Output || extra->GetSampleCount() != 1
				|| extra->GetWidth() != source.GetWidth() || extra->GetHeight() != source.GetHeight())) return nullptr;
			const auto view = extra ? WebGPUBackend::LookupFramebufferByFboId(extra->GetBackendId()) : input;
			if (!view.Valid) return nullptr;
			entries[3 + i].binding = 3 + i;
			entries[3 + i].textureView = view.ColorView;
		}
		wgpu::BindGroupDescriptor bindDesc{};
		bindDesc.layout = m_Impl->Layout;
		bindDesc.entryCount = 3 + m_Impl->ExtraTextures;
		bindDesc.entries = entries;
		const auto bindings = device.CreateBindGroup(&bindDesc);
		wgpu::RenderPassColorAttachment color{};
		color.view = output.ColorView;
		color.loadOp = wgpu::LoadOp::Clear;
		color.storeOp = wgpu::StoreOp::Store;
		color.depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "package-fullscreen-effect";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &color;
		auto encoder = WebGPUBackend::GetFrameEncoder();
		GpuPassTrace passTrace(encoder, passDesc);
		auto pass = encoder.BeginRenderPass(&passDesc);
		pass.SetPipeline(m_Impl->Pipeline);
		pass.SetBindGroup(0, bindings);
		pass.Draw(3);
		pass.End();
		passTrace.Resolve();
		WebGPUBackend::FlushCommands();
		return &m_Impl->Output;
	}
}

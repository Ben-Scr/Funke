#include "pch.hpp"
#include "Graphics/Renderer3DScenePass.hpp"
#include "Profiling/GpuTimer.hpp"

#include <algorithm>
#include <string_view>

namespace Funke {
	void MultisampledScenePass::Begin(const WebGPUBackend::CurrentTargetInfo& target, const Color& clearColor,
		std::function<void()> beforeUse) {
		m_Target = target;
		m_ClearColor = clearColor;
		m_Clear = true;
		m_ReadOnlyDepth = false;
		m_Draws.clear();
		WebGPUBackend::SetQueuedPass(target.ColorView, [this, beforeUse = std::move(beforeUse)](bool targetUsed) {
			if (targetUsed) beforeUse();
			// A clear alone reads nothing a submit could change.
			if (targetUsed || !m_Draws.empty()) Encode(nullptr, true, true);
		});
	}

	void MultisampledScenePass::Add(const char* label, Draw draw, Reads reads) {
		const bool readOnlyDepth = Has(reads, Reads::Depth);
		if (readOnlyDepth != m_ReadOnlyDepth) Flush();
		m_ReadOnlyDepth = readOnlyDepth;
		QueuedDraw& queued = m_Draws.emplace_back();
		queued.Label = label;
		queued.Read = reads;
		queued.HasViewport = WebGPUBackend::GetCachedViewport(queued.X, queued.Y, queued.Width, queued.Height);
		queued.Encode = std::move(draw);
	}

	void MultisampledScenePass::Flush(const wgpu::TextureView& colorCopy) {
		if (!m_Target.ColorView) return;
		// A pass cannot resolve into the copy it samples.
		if (colorCopy && std::any_of(m_Draws.begin(), m_Draws.end(),
			[](const QueuedDraw& draw) { return Has(draw.Read, Reads::ColorCopy); })) Encode(nullptr, true, true);
		Encode(colorCopy, true, true);
	}

	void MultisampledScenePass::Resolve(const wgpu::TextureView& destination, bool keepDepth) {
		if (!m_Target.ColorView) return;
		WebGPUBackend::SetQueuedPass(nullptr, nullptr);
		if (destination) Encode(destination, false, keepDepth);
		m_Draws.clear();
		m_Target = {};
	}

	void MultisampledScenePass::Encode(const wgpu::TextureView& resolve, bool keepColor, bool keepDepth) {
		if (!resolve && !m_Clear && m_Draws.empty()) return;
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!encoder) return;
		// Load and store operations are fixed when a pass opens, which is why the draws wait until here.
		wgpu::RenderPassColorAttachment color{};
		color.view = m_Target.ColorView;
		color.resolveTarget = resolve;
		color.loadOp = m_Clear ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
		color.storeOp = keepColor ? wgpu::StoreOp::Store : wgpu::StoreOp::Discard;
		color.clearValue = wgpu::Color{ m_ClearColor.r, m_ClearColor.g, m_ClearColor.b, m_ClearColor.a };
		color.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDepthStencilAttachment depth{};
		depth.view = m_Target.DepthView;
		// Ignored without a clear, but browsers reject the non-finite default.
		depth.depthClearValue = 1.0f;
		if (m_ReadOnlyDepth) {
			depth.depthReadOnly = true;
			depth.stencilReadOnly = true;
		}
		else {
			depth.depthLoadOp = depth.stencilLoadOp = color.loadOp;
			depth.depthStoreOp = depth.stencilStoreOp = keepDepth ? wgpu::StoreOp::Store : wgpu::StoreOp::Discard;
		}

		wgpu::RenderPassDescriptor desc{};
		const auto meshes = std::find_if(m_Draws.begin(), m_Draws.end(),
			[](const QueuedDraw& draw) { return std::string_view(draw.Label) == "renderer3d-meshes"; });
		desc.label = meshes != m_Draws.end() ? meshes->Label : !m_Draws.empty() ? m_Draws.front().Label
			: resolve ? "renderer3d-msaa-resolve" : "renderer3d-clear";
		desc.colorAttachmentCount = 1;
		desc.colorAttachments = &color;
		// Only a resolve is left: the depth stays as it is.
		if (m_Target.DepthView && (m_Clear || !m_Draws.empty())) desc.depthStencilAttachment = &depth;
		GpuPassTrace trace(encoder, desc);
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
		for (const QueuedDraw& draw : m_Draws) {
			if (draw.HasViewport) {
				pass.SetViewport(static_cast<float>(draw.X), static_cast<float>(draw.Y),
					static_cast<float>(draw.Width), static_cast<float>(draw.Height), 0.0f, 1.0f);
			}
			draw.Encode(pass);
		}
		pass.End();
		trace.Resolve();
		m_Draws.clear();
		m_Clear = false;
	}
} // namespace Funke

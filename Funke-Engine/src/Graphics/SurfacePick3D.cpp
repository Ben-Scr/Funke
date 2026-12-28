#include "pch.hpp"
#include "Graphics/SurfacePick3D.hpp"

#include "Graphics/Backend/WebGPUBackend.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Funke {
	namespace {
		// One row of k_MaxDraws texels at 4 bytes each: already a multiple of the 256-byte copy row alignment.
		constexpr uint32_t k_RowBytes = SurfacePick3D::k_MaxDraws * 4;
		static_assert(k_RowBytes % 256 == 0);
	}

	void SurfacePick3D::Arm(const Scene& scene, const glm::vec2& ndc) {
		Cancel();
		m_Scene = &scene;
		m_Ndc = ndc;
		m_State = State::Armed;
	}

	glm::mat4 SurfacePick3D::PreparePixel(uint32_t targetWidth, uint32_t targetHeight) {
		const float width = static_cast<float>(std::max(targetWidth, 1u));
		const float height = static_cast<float>(std::max(targetHeight, 1u));
		// Rows run top-down while NDC y points up.
		const float column = std::clamp(std::floor((m_Ndc.x * 0.5f + 0.5f) * width), 0.0f, width - 1.0f);
		const float row = std::clamp(std::floor((0.5f - m_Ndc.y * 0.5f) * height), 0.0f, height - 1.0f);
		m_Ndc = { (column + 0.5f) / width * 2.0f - 1.0f, 1.0f - (row + 0.5f) / height * 2.0f };
		// x' = (x - cx * w) * width: the pixel's footprint becomes the whole one-texel viewport.
		return glm::scale(glm::mat4(1.0f), glm::vec3(width, height, 1.0f))
			* glm::translate(glm::mat4(1.0f), glm::vec3(-m_Ndc.x, -m_Ndc.y, 0.0f));
	}

	bool SurfacePick3D::EnsureTargets(wgpu::Device device) {
		if (m_ColorView && m_DepthView) return true;
		wgpu::TextureDescriptor desc{};
		desc.size = { k_MaxDraws, 1, 1 };
		desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
		desc.format = k_ColorFormat;
		desc.label = "renderer3d-surface-pick-color";
		m_Color = device.CreateTexture(&desc);
		desc.format = k_DepthFormat;
		desc.label = "renderer3d-surface-pick-depth";
		m_Depth = device.CreateTexture(&desc);
		m_ColorView = m_Color ? m_Color.CreateView() : nullptr;
		m_DepthView = m_Depth ? m_Depth.CreateView() : nullptr;
		return m_ColorView && m_DepthView;
	}

	wgpu::RenderPassEncoder SurfacePick3D::Begin(wgpu::Device device, wgpu::CommandEncoder encoder) {
		if (!IsArmed() || !device || !encoder || !EnsureTargets(device)) return nullptr;
		wgpu::RenderPassColorAttachment color{};
		color.view = m_ColorView;
		color.loadOp = wgpu::LoadOp::Clear;
		color.storeOp = wgpu::StoreOp::Store;
		color.clearValue = { 0.0, 0.0, 0.0, 0.0 };
		color.depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDepthStencilAttachment depth{};
		depth.view = m_DepthView;
		depth.depthLoadOp = wgpu::LoadOp::Clear;
		depth.depthClearValue = 1.0f;
		depth.depthStoreOp = wgpu::StoreOp::Store;
		wgpu::RenderPassDescriptor desc{};
		desc.label = "renderer3d-surface-pick";
		desc.colorAttachmentCount = 1;
		desc.colorAttachments = &color;
		desc.depthStencilAttachment = &depth;
		return encoder.BeginRenderPass(&desc);
	}

	void SurfacePick3D::End(wgpu::Device device, wgpu::CommandEncoder encoder, wgpu::RenderPassEncoder pass, std::vector<EntityHandle> entities,
		bool truncated, const glm::mat4& inverseViewProjection, const glm::vec3& origin, uint64_t submitSerial) {
		pass.End();
		wgpu::BufferDescriptor bufferDesc{};
		bufferDesc.size = k_RowBytes * 2;
		bufferDesc.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
		bufferDesc.label = "renderer3d-surface-pick-readback";
		m_Staging = device.CreateBuffer(&bufferDesc);
		if (!m_Staging) {
			m_State = State::Failed;
			return;
		}
		const wgpu::Extent3D extent{ k_MaxDraws, 1, 1 };
		wgpu::TexelCopyTextureInfo source{};
		wgpu::TexelCopyBufferInfo destination{};
		destination.buffer = m_Staging;
		destination.layout.bytesPerRow = k_RowBytes;
		destination.layout.rowsPerImage = 1;
		source.texture = m_Depth;
		source.aspect = wgpu::TextureAspect::DepthOnly;
		encoder.CopyTextureToBuffer(&source, &destination, &extent);
		source.texture = m_Color;
		source.aspect = wgpu::TextureAspect::All;
		destination.layout.offset = k_RowBytes;
		encoder.CopyTextureToBuffer(&source, &destination, &extent);

		m_Entities = std::move(entities);
		m_Result = {};
		m_Result.Truncated = truncated;
		m_InverseViewProjection = inverseViewProjection;
		m_Origin = origin;
		m_SubmitSerial = submitSerial;
		m_State = State::AwaitingSubmit;
	}

	void SurfacePick3D::CompleteWithoutDraws() {
		if (!IsArmed()) return;
		m_Result = {};
		m_State = State::Ready;
	}

	void SurfacePick3D::OnSubmitted(uint64_t submitSerial) {
		// Mapping a buffer that an unsubmitted command buffer still copies into would invalidate that submit.
		if (m_State != State::AwaitingSubmit || submitSerial == m_SubmitSerial || !m_Staging) return;
		m_Map = std::make_shared<MapResult>();
		m_State = State::Mapping;
		m_Staging.MapAsync(wgpu::MapMode::Read, 0, k_RowBytes * 2, wgpu::CallbackMode::AllowProcessEvents,
			[result = m_Map](wgpu::MapAsyncStatus status, wgpu::StringView) {
				result->Ok = status == wgpu::MapAsyncStatus::Success;
				result->Done.store(true, std::memory_order_release);
			});
	}

	void SurfacePick3D::Decode(const uint8_t* bytes) {
		for (size_t i = 0; i < m_Entities.size() && i < k_MaxDraws; ++i) {
			const EntityHandle entity = m_Entities[i];
			if (std::find(m_Result.Candidates.begin(), m_Result.Candidates.end(), entity) == m_Result.Candidates.end()) {
				m_Result.Candidates.push_back(entity);
			}
			float depth = 1.0f;
			std::memcpy(&depth, bytes + i * 4, sizeof(float));
			const uint8_t alpha = bytes[k_RowBytes + i * 4 + 3];
			// Cleared texels stay at depth 1 and alpha 0; a fragment that discards or returns zero alpha is not a surface.
			if (!(depth < 1.0f) || alpha == 0) continue;
			glm::vec4 point = m_InverseViewProjection * glm::vec4(m_Ndc, depth, 1.0f);
			if (std::abs(point.w) < 1e-12f) continue;
			const glm::vec3 world = glm::vec3(point) / point.w + m_Origin;
			m_Result.Hits.push_back({ entity, world, depth });
		}
	}

	SurfacePickStatus SurfacePick3D::Poll(SurfacePickResult& outResult) {
		switch (m_State) {
		case State::Idle:
			return SurfacePickStatus::None;
		case State::WaitingForPipeline:
			return SurfacePickStatus::Pending;
		case State::Armed:
			// The frame's RenderScene calls are over without drawing the armed scene's displaced meshes.
			CompleteWithoutDraws();
			break;
		case State::AwaitingSubmit:
			OnSubmitted(WebGPUBackend::GetFrameSubmitSerial());
			if (m_State == State::AwaitingSubmit) return SurfacePickStatus::Pending;
			[[fallthrough]];
		case State::Mapping: {
			if (wgpu::Instance instance = WebGPUBackend::GetInstance()) instance.ProcessEvents();
			if (!m_Map || !m_Map->Done.load(std::memory_order_acquire)) return SurfacePickStatus::Pending;
			const void* mapped = m_Map->Ok ? m_Staging.GetConstMappedRange(0, k_RowBytes * 2) : nullptr;
			if (!mapped) {
				m_State = State::Failed;
				break;
			}
			Decode(static_cast<const uint8_t*>(mapped));
			m_Staging.Unmap();
			m_State = State::Ready;
			break;
		}
		case State::Ready:
		case State::Failed:
			break;
		}
		const SurfacePickStatus status = m_State == State::Ready ? SurfacePickStatus::Ready : SurfacePickStatus::Failed;
		outResult = std::move(m_Result);
		Cancel();
		return status;
	}

	void SurfacePick3D::Cancel() {
		// A map still in flight completes as aborted; its callback only touches the shared result.
		m_Staging = nullptr;
		m_Map.reset();
		m_Entities.clear();
		m_Result = {};
		m_Scene = nullptr;
		m_State = State::Idle;
	}

	void SurfacePick3D::Release() {
		Cancel();
		m_ColorView = nullptr;
		m_Color = nullptr;
		m_DepthView = nullptr;
		m_Depth = nullptr;
	}
}

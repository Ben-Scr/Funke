#pragma once

#include "Collections/Viewport.hpp"
#include "Core/Export.hpp"
#include "Graphics/RenderApiTypes.hpp"

#include <cstdint>
#include <vector>

// Framebuffer: RAII offscreen render target used by editor panel viewports. GetColorTextureBackendId() returns the raw WGPUTextureView pointer as uint64_t for ImGui::Image.

namespace Funke {

	class FUNKE_API Framebuffer {
	public:
		Framebuffer() = default;
		Framebuffer(int width, int height,
			TextureFormat colorFormat = TextureFormat::RGBA8,
			TextureFilter filter = TextureFilter::Linear);

		// Move-only — backend handles are unique resources; copying would
		// double-free on destruction.
		Framebuffer(const Framebuffer&) = delete;
		Framebuffer& operator=(const Framebuffer&) = delete;
		Framebuffer(Framebuffer&& other) noexcept;
		Framebuffer& operator=(Framebuffer&& other) noexcept;

		~Framebuffer();

		bool Recreate(int width, int height,
			TextureFormat colorFormat = TextureFormat::RGBA8,
			TextureFilter filter = TextureFilter::Linear);
		// sampleCount > 1: multisampled colour and depth to render into only (no ImGui::Image, no readback);
		// a pass resolves them into a single-sampled target of the same size and format.
		bool Recreate(int width, int height, TextureFormat colorFormat, TextureFilter filter, uint32_t sampleCount,
			bool withDepth = true);

		// Dawn resources are NOT freed immediately — moved to a two-frame deferred-destroy queue so ImGui frames still holding the WGPUTextureView pointer finish before the handle releases.
		void Destroy();

		static void ProcessFrameEndDeferredDestroy();
		// Drops every Dawn resource (live + deferred) before the device goes away; otherwise the last refs die in DLL-unload statics and the D3D12 driver aborts.
		static void ReleaseAllBackendResources();

		bool IsValid() const { return m_BackendId != 0; }

		// Backend identifier for the framebuffer object itself. Required by
		// `RenderApi::BindFramebuffer`; callers shouldn't interpret the
		// integer otherwise.
		uint32_t GetBackendId() const { return m_BackendId; }

		// Returns raw WGPUTextureView pointer as uint64_t — imgui_impl_wgpu casts ImTextureID back to WGPUTextureView and dereferences it directly.
		uint64_t GetColorTextureBackendId() const { return m_ColorTextureId; }

		// Blocking readback of the colour attachment as tight RGBA8 (top row first). RGBA8 framebuffers only.
		// Web returns false without submitting a copy. Use a canvas capture for browser tests.
		bool ReadPixelsRGBA8(std::vector<uint8_t>& outRgba) const;

		// Queue a GPU copy into a same-size RGBA8 runtime texture after ending the render pass.
		bool CopyToRuntimeTexture(uint64_t textureId) const;

		int GetWidth() const { return m_Viewport.GetWidth(); }
		int GetHeight() const { return m_Viewport.GetHeight(); }
		const Viewport& GetViewport() const { return m_Viewport; }
		TextureFormat GetColorFormat() const { return m_ColorFormat; }
		uint32_t GetSampleCount() const { return m_SampleCount; }
		bool HasDepth() const { return IsValid() && m_WithDepth; }

	private:
		// m_ColorTextureId stores raw WGPUTextureView pointer (uint64_t) so ImGui passes it straight to imgui_impl_wgpu without a pool lookup. m_BackendId is a 32-bit Framebuffer_WebGPU.cpp pool key.
		uint32_t m_BackendId       = 0;
		uint64_t m_ColorTextureId  = 0;
		uint32_t m_DepthRenderbuffer = 0;
		// Tracked so Recreate's same-size fast-path also catches FORMAT changes (e.g. RGBA8 -> RGBA16F at equal size).
		TextureFormat m_ColorFormat = TextureFormat::RGBA8;
		uint32_t m_SampleCount = 1;
		bool m_WithDepth = true;

		Viewport m_Viewport{ 0, 0 };
	};

} // namespace Funke

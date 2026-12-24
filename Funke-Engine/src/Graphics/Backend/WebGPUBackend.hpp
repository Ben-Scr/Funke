#pragma once

// WebGPUBackend — internal wgpu Device/Queue/surface access for resource TUs (Texture2D, Framebuffer, Shader, etc.).
// Pool storage lives in each resource's .cpp TU; this header is the lookup surface only. Include RenderApi.hpp for backend-neutral types.

#include "Core/Export.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

struct SDL_Window;

namespace Funke::WebGPUBackend {

	// ── Frame lifecycle (defined in WebGPUApiFrame.cpp) ───────────────────

	// Submit the frame and present; issues a touch-clear when nothing was rendered so the swap chain still advances.
	void Present();

	// Exported for the GPU tests, which link the engine DLL.
	FUNKE_API wgpu::Device GetDevice();
	wgpu::Queue         GetQueue();
	wgpu::TextureFormat GetSurfaceFormat();
	// True for formats whose views encode linear shader output to sRGB on write.
	FUNKE_API bool      IsSrgbFormat(wgpu::TextureFormat format);
	bool                IsInitialized();
	// True once Dawn reports the device lost (driver reset, adapter removal, ForceDeviceLoss). The engine does not
	// recreate the device: existing objects stay alive, but every later GPU command and upload is a silent no-op.
	FUNKE_API bool      IsDeviceLost();
	// Test hook: a real Dawn device loss (Device::ForceLoss) on the engine's device.
	FUNKE_API void      ForceDeviceLoss(std::string_view message);

	// False on Metal/older Vulkan; GpuTimer shows "N/A" when false.
	bool                HasTimestampQuery();

	// Currently always false — baseline WebGPU has no stable bindless feature; hook exists for future enablement.
	bool                HasBindlessTextures();

	// Device limits (spec defaults before the device exists). Dawn never returns null for an over-limit
	// texture/buffer: it returns an error object that invalidates every pass using it, dropping the whole
	// frame's submission. Check sizes against these before creating.
	uint32_t            GetMaxTextureDimension2D();
	uint64_t            GetMaxBufferSize();

	// D3D only: the light probe volumes (group 0 binding 13) are bound as a storage buffer. FXC needs seconds per lit
	// shader when it indexes their 64 KB as a uniform array. The slot is requested on top of the eight storage buffers
	// custom shaders may use, so it stays off on adapters without a ninth.
	FUNKE_API bool      UsesStorageLightVolumes();
	// Mesh WGSL (built-in or composed) as this device's layouts expect it. Every module with the mesh frame group needs it.
	std::string         AdaptMeshWGSL(std::string wgsl);

	// Blocks until Dawn reports the module's WGSL diagnostics. CreateShaderModule never returns null on a
	// compile error, so this is the only way to tell a broken module from a good one.
	bool                ShaderModuleCompiled(const wgpu::ShaderModule& module, std::string* outErrors = nullptr);

	// Queue::WriteTexture, except in headless runs: nobody samples the texels there, and the Null device's staging
	// memory is capped at 512 MB.
	void WriteTexture(const wgpu::TexelCopyTextureInfo& destination, const void* data, size_t byteCount,
		const wgpu::TexelCopyBufferLayout& layout, const wgpu::Extent3D& size);

	// Blocking GPU→CPU copy of an 8-bit RGBA/BGRA texture (needs CopySrc usage). Submits pending frame
	// commands first so earlier draws into the texture are included. Output: tight RGBA8, top row first.
	FUNKE_API bool ReadTextureRGBA8(const wgpu::Texture& texture, wgpu::TextureFormat format,
		uint32_t width, uint32_t height, std::vector<uint8_t>& outRgba);
	// The frame about to be presented. False before anything was drawn to the swap chain this frame,
	// or when the surface doesn't allow copies (then it was configured without CopySrc).
	// outReason (optional) names the failure for logs.
	bool ReadSwapChainRGBA8(uint32_t& outWidth, uint32_t& outHeight, std::vector<uint8_t>& outRgba,
		const char** outReason = nullptr);

	// ── Texture2D pool (defined in Graphics/Texture2D_WebGPU.cpp) ────────────

	// backendId is the raw WGPUTextureView pointer so it doubles as ImTextureID for imgui_impl_wgpu.
	struct TextureLookup {
		wgpu::TextureView View;
		wgpu::Sampler     Sampler;
		// Sampler plus the texture quality and anisotropy settings, for world rendering; UI keeps Sampler.
		wgpu::Sampler     SceneSampler;
		uint32_t          Width  = 0;
		uint32_t          Height = 0;
		bool              Valid  = false;
	};
	TextureLookup LookupTexture2D(uint64_t backendId);
	// Changes whenever a texture or font atlas is created, freed or gets another sampler. While it stays the same,
	// every handle, view and bind group resolved before is still right (new pixels in a texture do not count).
	uint64_t GetTextureRevision();
	void BumpTextureRevision();
	// The texture itself, for copies into it (web video frames); null for unknown ids.
	wgpu::Texture LookupTexture2DTexture(uint64_t backendId);

	// ── Framebuffer pool (defined in Graphics/Framebuffer_WebGPU.cpp) ────────

	struct FramebufferLookup {
		wgpu::TextureView ColorView;
		wgpu::TextureView DepthView;
		wgpu::TextureFormat ColorFormat = wgpu::TextureFormat::Undefined;
		uint32_t          Width  = 0;
		uint32_t          Height = 0;
		uint32_t          SampleCount = 1;
		bool              Valid  = false;
		// The color texture itself; null on multisampled framebuffers, which cannot be copied from.
		wgpu::Texture     ColorTexture;
	};
	FramebufferLookup LookupFramebufferByFboId(uint32_t fboBackendId);
	// Depth-only view for post effects; never sample the combined depth/stencil attachment view.
	wgpu::TextureView LookupFramebufferDepthSampleView(uint32_t fboBackendId);
	// Same view, found by the Framebuffer's depth attachment view (CurrentTargetInfo::DepthView); null for other views.
	wgpu::TextureView LookupFramebufferDepthSampleViewForAttachment(const wgpu::TextureView& depthView);
	wgpu::Texture LookupFramebufferDepthTextureForAttachment(const wgpu::TextureView& depthView);

	// colorTextureViewPtr IS a WGPUTextureView pointer; non-ImGui consumers use this to get the wgpu wrapper back.
	wgpu::TextureView LookupFramebufferColorViewByTextureId(uint64_t colorTextureViewPtr);

	enum class FilterMode : uint8_t { Point, Bilinear, Trilinear, Anisotropic };
	enum class WrapMode   : uint8_t { Repeat, Clamp, Mirror, Border };
	wgpu::Sampler CreateSampler(FilterMode filter, WrapMode wrapU, WrapMode wrapV);
	// Point ignores both; maxAnisotropy only applies to Trilinear and Anisotropic (WebGPU needs linear mip filtering for it).
	wgpu::Sampler CreateSampler(FilterMode filter, WrapMode wrapU, WrapMode wrapV, float lodMinClamp, uint16_t maxAnisotropy);

	// ── Shader pool (defined in Graphics/Shader_WebGPU.cpp) ──────────────────

	struct ShaderLookup {
		wgpu::ShaderModule Module;
		bool               Valid = false;
	};
	ShaderLookup LookupShader(unsigned shaderHandleId);

	// ── Font atlas pool (defined in Graphics/Text/Font_WebGPU.cpp) ───────────

	wgpu::TextureView LookupFontAtlas(unsigned atlasId);

	// ── Render-pass plumbing (defined in WebGPUApiFrame.cpp) ──────────────

	struct CurrentTargetInfo {
		wgpu::TextureView   ColorView;
		wgpu::TextureView   DepthView;
		wgpu::TextureFormat ColorFormat = wgpu::TextureFormat::Undefined;
		uint32_t            Width      = 0;
		uint32_t            Height     = 0;
		// > 1 on a multisampled Framebuffer: pipelines drawing into it need the same multisample.count.
		uint32_t            SampleCount = 1;
		bool                IsSwapChain= true;
		bool                HasDepth   = false;
		bool                Valid      = false; // false = backend can't render this frame; caller must skip submit.
		// The color texture when it allows copies (CopySrc, single sample), for effects that read what is drawn so far; else null.
		wgpu::Texture       CopySource;
	};

	// Returns Valid=false on failure — caller must skip submit rather than open a pass on a null view.
	// keepQueued: the caller adds to the queued pass (below) or does not touch the target.
	CurrentTargetInfo BeginRenderToCurrentTarget(bool keepQueued = false);

	// A pass a renderer holds back for the target with this colour view. `encode` runs before the commands are submitted
	// (targetUsed false) and before anything else draws into the target (true). A null view ends it.
	void SetQueuedPass(const wgpu::TextureView& colorView, std::function<void(bool targetUsed)> encode);

	// MUST be called after BeginRenderPass on every engine pass (WebGPU viewport is per-pass).
	// Do NOT call from ImGui passes — ImGui drives its own viewport per draw command.
	void ApplyCachedViewportToPass(wgpu::RenderPassEncoder& pass);

	// The viewport ApplyCachedViewportToPass sets, in target pixels (top-left origin). Scissor rects derived
	// from NDC must map through it, or they land offset/scaled in letterboxed (aspect-locked) output.
	// Returns false when no viewport is cached (the pass then covers the full target).
	bool GetCachedViewport(uint32_t& x, uint32_t& y, uint32_t& width, uint32_t& height);

	// RestoreBoundTarget flushes commands so WriteBuffer copies to the intermediate target resolve before the next pass.
	struct BoundTargetSnapshot {
		wgpu::TextureView   ColorView;
		wgpu::TextureView   DepthView;
		wgpu::TextureFormat ColorFormat = wgpu::TextureFormat::Undefined;
		uint32_t            Width       = 0;
		uint32_t            Height      = 0;
		uint32_t            SampleCount = 1;
		bool                IsSwapChain = true;
		wgpu::Texture       ColorTexture;
	};
	BoundTargetSnapshot SaveBoundTarget();
	void RestoreBoundTarget(const BoundTargetSnapshot& snap);

	wgpu::CommandEncoder GetFrameEncoder(); // lazy-created; null when uninitialised.

	// MUST be called when a pass targets IsSwapChain==true; prevents Present() from issuing a double-clear.
	void MarkSwapChainRendered();

	// MUST be called between sequences that share a WriteBuffer target: Dawn collapses multiple WriteBuffer calls
	// to the same buffer into the last value, so the first pass would read stale data without an explicit flush.
	void FlushCommands();

	// Bumps on every frame-encoder submit. Lets a renderer sub-allocate one buffer across several passes:
	// ranges written since the last submit are still pending, so it must not overwrite them until this changes.
	uint64_t GetFrameSubmitSerial();

	// Hosts that cannot block on WaitAny (the browser) request the adapter and device asynchronously
	// before the engine starts and hand them over; RenderApi::Init then skips its own requests.
	void ProvideDevice(wgpu::Instance instance, wgpu::Adapter adapter, wgpu::Device device);

	// ── Multi-viewport surface support ───────────────────────────────────

	struct ViewportSurface;

	// Returns nullptr on failure.
	ViewportSurface* CreateViewportSurface(SDL_Window* window,
		uint32_t width, uint32_t height);

	void DestroyViewportSurface(ViewportSurface* vs); // safe with null.
	void ResizeViewportSurface(ViewportSurface* vs,
		uint32_t width, uint32_t height);

	// Returns null on failure; caller must skip rendering but still call PresentViewportSurface (no-op on null).
	wgpu::TextureView AcquireViewportSurfaceView(ViewportSurface* vs);

	void PresentViewportSurface(ViewportSurface* vs);

	// Matches the main swap-chain format so one ImGui_ImplWGPU pipeline covers all viewport surfaces.
	wgpu::TextureFormat GetViewportSurfaceFormat();
	// The acquired texture when the surface allows copies from it (glass, captures); null otherwise or before Acquire.
	wgpu::Texture GetViewportSurfaceCopyTexture(ViewportSurface* vs);

	wgpu::Instance GetInstance(); // do not Release — engine owns lifetime.

}  // namespace Funke::WebGPUBackend

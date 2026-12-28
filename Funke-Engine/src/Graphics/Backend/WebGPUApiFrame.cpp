#include "pch.hpp"
#include "Graphics/Backend/WebGPUApiInternal.hpp"
#include "Core/Application.hpp"
#include "Core/Log.hpp"
#include "Graphics/Backend/PipelineDiskCache.hpp"
#include "Graphics/Backend/WebGPUSurfaceSource.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/Texture2D.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Utils/Timer.hpp"
#include <algorithm>
#include <cstring>
#include <vector>

namespace Funke {
	using namespace WebGPUDetail;

	namespace WebGPUDetail {
		void PumpEvents() {
			if (g_Instance) g_Instance.ProcessEvents();
		}

		void EnsureFrameEncoder() {
			if (g_Frame.HasEncoder) return;
			wgpu::CommandEncoderDescriptor desc{};
			g_Frame.Encoder = g_Device.CreateCommandEncoder(&desc);
			g_Frame.HasEncoder = true;
		}

		bool EnsureSurfaceTexture() {
			if (g_Frame.HasSurfaceTexture) return true;
			if (!g_Surface) return false;
			FUNKE_PROFILE_SCOPE("GPU.SurfaceAcquire");

			bool replaced = false;
			if (g_SurfaceWindow && !RefreshSurfaceIfReplaced(replaced)) return false;
			if (replaced) ConfigureSurface(g_BackbufferWidth, g_BackbufferHeight);

			wgpu::SurfaceTexture surfaceTex{};
			g_Surface.GetCurrentTexture(&surfaceTex);

			// Android replaces its native window when the app returns from the background (or the system
			// bars toggle); the old surface then reports Lost. Rebuild it from the window SDL has now.
			if (surfaceTex.status == wgpu::SurfaceGetCurrentTextureStatus::Lost && g_SurfaceWindow) {
				if (wgpu::Surface replacement = WebGPUSurfaceSource::Create(g_Instance, g_SurfaceWindow)) {
					g_Surface = std::move(replacement);
					g_SurfaceNativeHandle = WebGPUSurfaceSource::CurrentNativeHandle(g_SurfaceWindow);
					ConfigureSurface(g_BackbufferWidth, g_BackbufferHeight);
					surfaceTex = wgpu::SurfaceTexture{};
					g_Surface.GetCurrentTexture(&surfaceTex);
				}
			}
			else if (surfaceTex.status == wgpu::SurfaceGetCurrentTextureStatus::Outdated) {
				ConfigureSurface(g_BackbufferWidth, g_BackbufferHeight);
				surfaceTex = wgpu::SurfaceTexture{};
				g_Surface.GetCurrentTexture(&surfaceTex);
			}

			// SuboptimalConfiguration is non-fatal — the surface still has a
			// usable texture, we just want to re-configure on next resize.
			const bool ok =
				surfaceTex.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal ||
				surfaceTex.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal;
			static wgpu::SurfaceGetCurrentTextureStatus s_LastFailure{};
			if (!ok) {
				// Once per failure kind: a backgrounded app fails every frame.
				if (surfaceTex.status != s_LastFailure) {
					FNK_CORE_WARN_TAG("WebGPUApi", "GetCurrentTexture: status={} — skipping frames",
						static_cast<int>(surfaceTex.status));
				}
				s_LastFailure = surfaceTex.status;
				return false;
			}
			s_LastFailure = {};

			g_Frame.SurfaceTexture = wgpu::Texture(surfaceTex.texture);

			wgpu::TextureViewDescriptor viewDesc{};
			viewDesc.format          = g_SurfaceFormat;
			viewDesc.dimension       = wgpu::TextureViewDimension::e2D;
			viewDesc.mipLevelCount   = 1;
			viewDesc.arrayLayerCount = 1;
			viewDesc.aspect          = wgpu::TextureAspect::All;
			g_Frame.SurfaceView = g_Frame.SurfaceTexture.CreateView(&viewDesc);

			g_Frame.HasSurfaceTexture = true;
			return true;
		}

		void EndActivePassIfAny() {
			if (!g_Frame.HasActivePass) return;
			g_Frame.ActivePass.End();
			g_Frame.ActivePass = nullptr;
			g_Frame.HasActivePass = false;
		}

		std::function<void(bool)> g_EncodeQueuedPass;
		WGPUTextureView g_QueuedPassTarget = nullptr;

		void EncodeQueuedPass(bool targetUsed) {
			static bool s_Encoding = false;
			if (!g_EncodeQueuedPass || s_Encoding) return;
			s_Encoding = true;
			g_EncodeQueuedPass(targetUsed);
			s_Encoding = false;
		}

		void EncodeQueuedPassFor(const wgpu::TextureView& colorView) {
			if (colorView && colorView.Get() == g_QueuedPassTarget) EncodeQueuedPass(true);
		}

		// MUST submit between target switches: Dawn flushes ALL WriteBuffer calls before ANY pass executes,
		// so a second WriteBuffer(uniform) on the same buffer overwrites the first before the first pass runs.
		// Separate submissions give each FBO its own atomic WriteBuffer+pass unit.
		void FlushFrameCommands() {
			EncodeQueuedPass(false);
			EndActivePassIfAny();
			if (!g_Frame.HasEncoder) return;

			FUNKE_PROFILE_SCOPE("GPU.FrameSubmit");
			wgpu::CommandBufferDescriptor cbDesc{};
			wgpu::CommandBuffer cmd = g_Frame.Encoder.Finish(&cbDesc);
			g_Queue.Submit(1, &cmd);
			FUNKE_PROFILE_VALUE("GPU.QueueSubmits", 1);
			++g_FrameSubmitSerial;

			g_Frame.Encoder    = nullptr;
			g_Frame.HasEncoder = false;
			// Surface texture/view and PresentedSwapChain stay alive — ImGui pass still needs them.
		}
	}

	namespace WebGPUBackend {
		void WriteTexture(const wgpu::TexelCopyTextureInfo& destination, const void* data, size_t byteCount,
			const wgpu::TexelCopyBufferLayout& layout, const wgpu::Extent3D& size)
		{
			if (!g_Headless) g_Queue.WriteTexture(&destination, data, byteCount, &layout, &size);
		}

		bool ReadTextureRGBA8(const wgpu::Texture& texture, wgpu::TextureFormat format,
			uint32_t width, uint32_t height, std::vector<uint8_t>& outRgba)
		{
#if defined(FNK_PLATFORM_WEB)
			// A browser cannot finish MapAsync before this synchronous call returns.
			return false;
#else
			const bool bgra = format == wgpu::TextureFormat::BGRA8Unorm || format == wgpu::TextureFormat::BGRA8UnormSrgb;
			const bool rgba = format == wgpu::TextureFormat::RGBA8Unorm || format == wgpu::TextureFormat::RGBA8UnormSrgb;
			if (!g_Initialized || !texture || width == 0 || height == 0 || (!bgra && !rgba)) {
				return false;
			}

			FlushFrameCommands();

			// Buffer rows must be 256-byte aligned for CopyTextureToBuffer.
			const uint32_t tightRow = width * 4;
			const uint32_t paddedRow = (tightRow + 255u) & ~255u;

			wgpu::BufferDescriptor bufDesc{};
			bufDesc.size  = static_cast<uint64_t>(paddedRow) * height;
			bufDesc.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
			wgpu::Buffer buffer = g_Device.CreateBuffer(&bufDesc);
			if (!buffer) return false;

			wgpu::TexelCopyTextureInfo src{};
			src.texture = texture;
			wgpu::TexelCopyBufferInfo dst{};
			dst.buffer              = buffer;
			dst.layout.bytesPerRow  = paddedRow;
			dst.layout.rowsPerImage = height;
			wgpu::Extent3D extent{ width, height, 1 };

			wgpu::CommandEncoder encoder = g_Device.CreateCommandEncoder();
			encoder.CopyTextureToBuffer(&src, &dst, &extent);
			wgpu::CommandBuffer cmd = encoder.Finish();
			g_Queue.Submit(1, &cmd);
			FUNKE_PROFILE_VALUE("GPU.QueueSubmits", 1);

			bool mapped = false;
			wgpu::Future future = buffer.MapAsync(wgpu::MapMode::Read, 0, bufDesc.size,
				wgpu::CallbackMode::WaitAnyOnly,
				[&mapped](wgpu::MapAsyncStatus status, wgpu::StringView) {
					mapped = (status == wgpu::MapAsyncStatus::Success);
				});
			wgpu::FutureWaitInfo wait{ future };
			g_Instance.WaitAny(1, &wait, UINT64_MAX);
			if (!mapped) return false;

			const auto* data = static_cast<const uint8_t*>(buffer.GetConstMappedRange(0, bufDesc.size));
			if (!data) {
				buffer.Unmap();
				return false;
			}
			outRgba.resize(static_cast<size_t>(tightRow) * height);
			for (uint32_t y = 0; y < height; ++y) {
				const uint8_t* row = data + static_cast<size_t>(y) * paddedRow;
				uint8_t* out = outRgba.data() + static_cast<size_t>(y) * tightRow;
				std::memcpy(out, row, tightRow);
				if (bgra) {
					for (uint32_t x = 0; x < width; ++x) std::swap(out[x * 4 + 0], out[x * 4 + 2]);
				}
			}
			buffer.Unmap();
			return true;
#endif
		}

		bool ReadSwapChainRGBA8(uint32_t& outWidth, uint32_t& outHeight, std::vector<uint8_t>& outRgba, const char** outReason) {
			const char* ignored = nullptr;
			const char*& reason = outReason ? *outReason : ignored;
#if defined(FNK_PLATFORM_WEB)
			reason = "synchronous screen capture is unavailable on Web";
			return false;
#else
			if (!g_Initialized) { reason = "the renderer is not initialized"; return false; }
			if (!g_SurfaceCopySrc) { reason = "the surface does not allow copies on this backend"; return false; }
			if (!g_Frame.HasSurfaceTexture || !g_Frame.SurfaceTexture) {
				reason = "nothing was drawn to the window this frame";
				return false;
			}
			outWidth = g_Frame.SurfaceTexture.GetWidth();
			outHeight = g_Frame.SurfaceTexture.GetHeight();
			if (ReadTextureRGBA8(g_Frame.SurfaceTexture, g_SurfaceFormat, outWidth, outHeight, outRgba)) return true;
			reason = "the GPU copy of the frame failed";
			return false;
#endif
		}

		void Present() {
			if (!g_Initialized) return;

			if (!g_Frame.PresentedSwapChain) {
				// Headless too: the submit below is what lets the Null device free finished resources.
				EnsureFrameEncoder();
				if (EnsureSurfaceTexture()) {
					wgpu::RenderPassColorAttachment colorAtt{};
					colorAtt.view       = g_Frame.SurfaceView;
					colorAtt.loadOp     = wgpu::LoadOp::Clear;
					colorAtt.storeOp    = wgpu::StoreOp::Store;
					colorAtt.clearValue = wgpu::Color{
						g_ClearColor.r, g_ClearColor.g, g_ClearColor.b, g_ClearColor.a };
					colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

					wgpu::RenderPassDescriptor passDesc{};
					passDesc.colorAttachmentCount = 1;
					passDesc.colorAttachments     = &colorAtt;

					wgpu::RenderPassEncoder pass = g_Frame.Encoder.BeginRenderPass(&passDesc);
					pass.End();
					g_Frame.PresentedSwapChain = true;
				}
			} else {
				EndActivePassIfAny();
			}

			if (g_Frame.HasEncoder) {
				FUNKE_PROFILE_SCOPE("GPU.FrameSubmit");
				wgpu::CommandBufferDescriptor cbDesc{};
				wgpu::CommandBuffer cmd = g_Frame.Encoder.Finish(&cbDesc);
				g_Queue.Submit(1, &cmd);
				FUNKE_PROFILE_VALUE("GPU.QueueSubmits", 1);
				++g_FrameSubmitSerial;
			}

#if !defined(FNK_PLATFORM_WEB)
			// The browser presents the canvas itself when the requestAnimationFrame callback returns.
			if (g_Frame.HasSurfaceTexture) {
				FUNKE_PROFILE_SCOPE("GPU.SurfacePresent");
				g_Surface.Present();
			}
#endif

			Framebuffer::ProcessFrameEndDeferredDestroy();
			Texture2D::TrimReusable();
			GpuPassTrace::AfterSubmit();
			g_Frame = FrameState{};
			PumpEvents();
		}

		wgpu::Device GetDevice() { return g_Device; }
		wgpu::Queue  GetQueue()  { return g_Queue; }
		wgpu::TextureFormat GetSurfaceFormat() { return g_SurfaceFormat; }
		bool IsSrgbFormat(wgpu::TextureFormat format) {
			return format == wgpu::TextureFormat::BGRA8UnormSrgb || format == wgpu::TextureFormat::RGBA8UnormSrgb;
		}
		bool HasTimestampQuery() { return g_HasTimestampQuery; }
		bool HasBindlessTextures() { return g_HasBindlessTextures; }
		bool IsInitialized() { return g_Initialized; }

		bool IsDeviceLost() {
			if (!g_Device || !g_Instance) return false;
			wgpu::FutureWaitInfo wait{ g_Device.GetLostFuture() };
			return g_Instance.WaitAny(1, &wait, 0) == wgpu::WaitStatus::Success && wait.completed;
		}

		void ForceDeviceLoss(std::string_view message) {
#if defined(__EMSCRIPTEN__)
			// Browsers' WebGPU has no forced loss (Dawn-only test hook).
			(void)message;
#else
			if (g_Device) g_Device.ForceLoss(wgpu::DeviceLostReason::Unknown, wgpu::StringView{ message.data(), message.size() });
#endif
		}

		uint32_t GetMaxTextureDimension2D() {
			wgpu::Limits limits{};
			if (g_Device && g_Device.GetLimits(&limits) == wgpu::Status::Success && limits.maxTextureDimension2D != 0) {
				return limits.maxTextureDimension2D;
			}
			return 8192u;
		}

		uint64_t GetMaxBufferSize() {
			wgpu::Limits limits{};
			if (g_Device && g_Device.GetLimits(&limits) == wgpu::Status::Success && limits.maxBufferSize != 0) {
				return limits.maxBufferSize;
			}
			return 256ull * 1024ull * 1024ull;
		}

		bool UsesStorageLightVolumes() { return g_StorageLightVolumes; }

		std::string AdaptMeshWGSL(std::string wgsl) {
			constexpr std::string_view k_Uniform = "var<uniform> fnk_lightVolumes:";
			if (!g_StorageLightVolumes) return wgsl;
			if (const size_t at = wgsl.find(k_Uniform); at != std::string::npos) {
				wgsl.replace(at, k_Uniform.size(), "var<storage, read> fnk_lightVolumes:");
			}
			return wgsl;
		}

		bool ShaderModuleCompiled(const wgpu::ShaderModule& module, std::string* outErrors) {
			if (!module) return false;
#if defined(FNK_PLATFORM_WEB)
			// No synchronous waits in the browser; errors still reach the uncaptured-error callback.
			(void)outErrors;
			return true;
#endif
			if (!g_Instance) return true;  // no way to wait; assume the caller's module is usable
			bool ok = true;
			std::string errors;
			wgpu::Future future = module.GetCompilationInfo(wgpu::CallbackMode::WaitAnyOnly,
				[&ok, &errors](wgpu::CompilationInfoRequestStatus status, const wgpu::CompilationInfo* info) {
					if (status != wgpu::CompilationInfoRequestStatus::Success || !info) return;
					for (size_t i = 0; i < info->messageCount; ++i) {
						const wgpu::CompilationMessage& message = info->messages[i];
						if (message.type != wgpu::CompilationMessageType::Error) continue;
						ok = false;
						errors += "line " + std::to_string(message.lineNum) + ": ";
						if (message.message.data) {
							const size_t length = message.message.length == WGPU_STRLEN
								? std::strlen(message.message.data) : message.message.length;
							errors.append(message.message.data, length);
						}
						errors += '\n';
					}
				});
			wgpu::FutureWaitInfo wait{ future };
			g_Instance.WaitAny(1, &wait, UINT64_MAX);
			if (outErrors) *outErrors = std::move(errors);
			return ok;
		}

		wgpu::CommandEncoder GetFrameEncoder() {
			if (!g_Initialized) return nullptr;
			EnsureFrameEncoder();
			return g_Frame.Encoder;
		}

		void ApplyCachedViewportToPass(wgpu::RenderPassEncoder& pass) {
			if (!pass) return;
			if (g_ViewportW == 0 || g_ViewportH == 0) return; // Dawn validation errors on zero w/h
			pass.SetViewport(
				static_cast<float>(g_ViewportX),
				static_cast<float>(g_ViewportY),
				static_cast<float>(g_ViewportW),
				static_cast<float>(g_ViewportH),
				0.0f, 1.0f);
		}

		bool GetCachedViewport(uint32_t& x, uint32_t& y, uint32_t& width, uint32_t& height) {
			if (g_ViewportW == 0 || g_ViewportH == 0) return false;
			x = g_ViewportX;
			y = g_ViewportY;
			width = g_ViewportW;
			height = g_ViewportH;
			return true;
		}

		void SetQueuedPass(const wgpu::TextureView& colorView, std::function<void(bool)> encode) {
			g_QueuedPassTarget = colorView.Get();
			g_EncodeQueuedPass = colorView ? std::move(encode) : nullptr;
		}

		CurrentTargetInfo BeginRenderToCurrentTarget(bool keepQueued) {
			CurrentTargetInfo out;
			if (!g_Initialized) return out;

			EnsureFrameEncoder();

			if (g_CurrentTarget.IsSwapChain) {
				if (!EnsureSurfaceTexture()) return out;
				out.ColorView   = g_Frame.SurfaceView;
				out.DepthView   = nullptr;
				out.ColorFormat = g_SurfaceFormat;
				out.HasDepth    = false;
				out.IsSwapChain = true;
				out.Width       = g_BackbufferWidth;
				out.Height      = g_BackbufferHeight;
				if (g_SurfaceCopySrc) out.CopySource = g_Frame.SurfaceTexture;
			} else {
				if (!g_CurrentTarget.ColorView) return out;
				if (!keepQueued) EncodeQueuedPassFor(g_CurrentTarget.ColorView);
				out.ColorView   = g_CurrentTarget.ColorView;
				out.DepthView   = g_CurrentTarget.DepthView;
				out.ColorFormat = g_CurrentTarget.ColorFormat;
				out.HasDepth    = static_cast<bool>(g_CurrentTarget.DepthView);
				out.IsSwapChain = false;
				out.Width       = g_CurrentTarget.Width;
				out.Height      = g_CurrentTarget.Height;
				out.SampleCount = g_CurrentTarget.SampleCount;
				out.CopySource  = g_CurrentTarget.ColorTexture;
			}

			EndActivePassIfAny();

			out.Valid = true;
			return out;
		}

		void MarkSwapChainRendered() {
			g_Frame.PresentedSwapChain = true;
		}

		void FlushCommands() {
			FlushFrameCommands();
		}

		uint64_t GetFrameSubmitSerial() {
			return g_FrameSubmitSerial;
		}

		BoundTargetSnapshot SaveBoundTarget() {
			BoundTargetSnapshot snap;
			snap.ColorView   = g_CurrentTarget.ColorView;
			snap.DepthView   = g_CurrentTarget.DepthView;
			snap.ColorFormat = g_CurrentTarget.ColorFormat;
			snap.Width       = g_CurrentTarget.Width;
			snap.Height      = g_CurrentTarget.Height;
			snap.SampleCount = g_CurrentTarget.SampleCount;
			snap.IsSwapChain = g_CurrentTarget.IsSwapChain;
			snap.ColorTexture = g_CurrentTarget.ColorTexture;
			return snap;
		}

		void RestoreBoundTarget(const BoundTargetSnapshot& snap) {
			FlushFrameCommands();

			g_CurrentTarget = TargetState{};
			g_CurrentTarget.ColorView   = snap.ColorView;
			g_CurrentTarget.DepthView   = snap.DepthView;
			g_CurrentTarget.ColorFormat = snap.ColorFormat;
			g_CurrentTarget.Width       = snap.Width;
			g_CurrentTarget.Height      = snap.Height;
			g_CurrentTarget.SampleCount = snap.SampleCount;
			g_CurrentTarget.IsSwapChain = snap.IsSwapChain;
			g_CurrentTarget.ColorTexture = snap.ColorTexture;
		}
	}
} // namespace Funke

#include "pch.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Backend/WebGPUApiInternal.hpp"
#include "Core/Application.hpp"
#include "Core/Engine.hpp"
#include "Core/Log.hpp"
#include "Core/PlatformDetection.hpp"
#include "Graphics/Backend/PipelineDiskCache.hpp"
#include "Graphics/Backend/WebGPUSurfaceSource.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/ComputeShader.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/GameViews.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Graphics/GLInitSpecifications.hpp"
#include "Graphics/Texture2D.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Utils/Timer.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace Funke {
	using namespace WebGPUDetail;

	namespace WebGPUDetail {
		// ── Backend lifecycle state ─────────────────────────────────────────
		bool        g_Initialized = false;
		bool        g_Headless = false;
		std::string g_VersionString;
		std::string g_VendorString;
		std::string g_RendererString;
		std::string g_DriverDescription;
		GraphicsApi g_GraphicsApi = GraphicsApi::Unknown;
		GpuVendor   g_GpuVendor = GpuVendor::Unknown;

		Color    g_ClearColor{ 0.0f, 0.0f, 0.0f, 1.0f };
		uint32_t g_BackbufferWidth = 0;
		uint32_t g_BackbufferHeight = 0;
		bool     g_VsyncEnabled = true;

		// ── WebGPU objects ──────────────────────────────────────────────────
		wgpu::Instance      g_Instance;
		wgpu::Adapter       g_Adapter;
		bool                g_StorageLightVolumes = false;
		wgpu::Device        g_Device;
		wgpu::Queue         g_Queue;
		wgpu::Surface       g_Surface;
		SDL_Window*         g_SurfaceWindow = nullptr;
		// What g_Surface was built on; Android hands out a new ANativeWindow after the app was backgrounded.
		void*               g_SurfaceNativeHandle = nullptr;
		uint32_t            g_SurfaceGeneration = 0;
		wgpu::TextureFormat g_SurfaceFormat = wgpu::TextureFormat::Undefined;
		bool g_SurfaceCopySrc = false;

		bool g_HasTimestampQuery = false;

		// Set by hosts that cannot block on WaitAny (the browser): adapter and device were requested
		// asynchronously before the engine started.
		wgpu::Instance g_ProvidedInstance;
		wgpu::Adapter  g_ProvidedAdapter;
		wgpu::Device   g_ProvidedDevice;

		// Always false until Dawn stabilises a portable bindless feature name; gate kept ready for when it does.
		bool g_HasBindlessTextures = false;

		FrameState g_Frame;
		uint64_t   g_FrameSubmitSerial = 0;

		TargetState g_CurrentTarget;

		uint32_t g_ViewportX = 0, g_ViewportY = 0, g_ViewportW = 0, g_ViewportH = 0;
		uint32_t g_ScissorX  = 0, g_ScissorY  = 0, g_ScissorW  = 0, g_ScissorH  = 0;
		bool     g_ScissorActive = false;
		PolygonMode g_PolygonMode = PolygonMode::Filled;

		bool SupportsPresentMode(const wgpu::SurfaceCapabilities& caps, wgpu::PresentMode mode) {
			for (size_t i = 0; i < caps.presentModeCount; ++i) {
				if (caps.presentModes[i] == mode) return true;
			}
			return false;
		}

		const char* PresentModeName(wgpu::PresentMode mode) {
			switch (mode) {
			case wgpu::PresentMode::Fifo:        return "Fifo";
			case wgpu::PresentMode::FifoRelaxed: return "FifoRelaxed";
			case wgpu::PresentMode::Immediate:   return "Immediate";
			case wgpu::PresentMode::Mailbox:     return "Mailbox";
			default:                             return "Undefined";
			}
		}

		void LogPresentModeChoice(const char* surfaceName, const wgpu::SurfaceCapabilities& caps, wgpu::PresentMode chosen) {
			std::string supported;
			for (size_t i = 0; i < caps.presentModeCount; ++i) {
				if (!supported.empty()) supported += ", ";
				supported += PresentModeName(caps.presentModes[i]);
			}
			FNK_CORE_INFO_TAG("WebGPUApi", "{} surface: vsync={}, supported present modes [{}] -> {}",
				surfaceName, g_VsyncEnabled, supported, PresentModeName(chosen));
		}

		const char* SurfaceFormatName(wgpu::TextureFormat format) {
			switch (format) {
				case wgpu::TextureFormat::BGRA8Unorm:     return "BGRA8Unorm";
				case wgpu::TextureFormat::BGRA8UnormSrgb: return "BGRA8UnormSrgb";
				case wgpu::TextureFormat::RGBA8Unorm:     return "RGBA8Unorm";
				case wgpu::TextureFormat::RGBA8UnormSrgb: return "RGBA8UnormSrgb";
				case wgpu::TextureFormat::RGBA16Float:    return "RGBA16Float";
				case wgpu::TextureFormat::RGB10A2Unorm:   return "RGB10A2Unorm";
				default:                                  return "other";
			}
		}

		// Every pass writes display-encoded colour, as the editor's RGBA8 Unorm Game View expects. An sRGB swap chain
		// would encode it a second time wherever a pass does not compensate, so take the Unorm twin when one is offered.
		wgpu::TextureFormat ChooseSurfaceFormat(const wgpu::SurfaceCapabilities& caps) {
			if (caps.formatCount == 0) return wgpu::TextureFormat::BGRA8Unorm;
			const wgpu::TextureFormat first = caps.formats[0];
			if (!WebGPUBackend::IsSrgbFormat(first)) return first;
			const wgpu::TextureFormat twin = first == wgpu::TextureFormat::BGRA8UnormSrgb
				? wgpu::TextureFormat::BGRA8Unorm : wgpu::TextureFormat::RGBA8Unorm;
			for (const wgpu::TextureFormat preferred : { twin, wgpu::TextureFormat::BGRA8Unorm, wgpu::TextureFormat::RGBA8Unorm }) {
				for (size_t i = 0; i < caps.formatCount; ++i) {
					if (caps.formats[i] == preferred) return preferred;
				}
			}
			return first;
		}

		void LogSurfaceFormatChoice(const wgpu::SurfaceCapabilities& caps, wgpu::TextureFormat chosen) {
			std::string supported;
			for (size_t i = 0; i < caps.formatCount; ++i) {
				if (!supported.empty()) supported += ", ";
				supported += SurfaceFormatName(caps.formats[i]);
			}
			FNK_CORE_INFO_TAG("WebGPUApi", "Main surface: formats [{}] -> {} ({})", supported, SurfaceFormatName(chosen),
				static_cast<uint32_t>(chosen));
		}

		wgpu::PresentMode ChoosePresentMode(const wgpu::SurfaceCapabilities& caps) {
			if (g_VsyncEnabled) {
				if (SupportsPresentMode(caps, wgpu::PresentMode::Fifo)) {
					return wgpu::PresentMode::Fifo;
				}
				return caps.presentModeCount > 0 ? caps.presentModes[0] : wgpu::PresentMode::Fifo;
			}

			if (SupportsPresentMode(caps, wgpu::PresentMode::Immediate)) {
				return wgpu::PresentMode::Immediate;
			}
			if (SupportsPresentMode(caps, wgpu::PresentMode::Mailbox)) {
				return wgpu::PresentMode::Mailbox;
			}
			return caps.presentModeCount > 0 ? caps.presentModes[0] : wgpu::PresentMode::Fifo;
		}

		bool CreateSurface() {
			Window* win = Application::GetWindow();
			if (!win) {
				FNK_CORE_ERROR_TAG("WebGPUApi", "No engine window available for surface creation");
				return false;
			}
			g_SurfaceWindow = win->GetNativeWindow();
			if (!g_SurfaceWindow) {
				FNK_CORE_ERROR_TAG("WebGPUApi", "SDL window handle is null");
				return false;
			}

			g_Surface = WebGPUSurfaceSource::Create(g_Instance, g_SurfaceWindow);
			if (!g_Surface) {
				FNK_CORE_ERROR_TAG("WebGPUApi", "wgpu::Instance::CreateSurface returned null");
				return false;
			}
			g_SurfaceNativeHandle = WebGPUSurfaceSource::CurrentNativeHandle(g_SurfaceWindow);
			g_SurfaceGeneration = Window::GetNativeSurfaceGeneration();
			return true;
		}

		// False while there is nothing to draw to (Android paused). Touching a surface whose native window
		// is gone fails with VK_ERROR_SURFACE_LOST, which Dawn escalates to device loss: black until restart.
		bool RefreshSurfaceIfReplaced(bool& replaced) {
			replaced = false;
			void* handle = WebGPUSurfaceSource::CurrentNativeHandle(g_SurfaceWindow);
			if (!handle) return false;
			const uint32_t generation = Window::GetNativeSurfaceGeneration();
			if (handle == g_SurfaceNativeHandle && generation == g_SurfaceGeneration) return true;
			wgpu::Surface replacement = WebGPUSurfaceSource::Create(g_Instance, g_SurfaceWindow);
			if (!replacement) return false;
			g_Surface = std::move(replacement);
			g_SurfaceNativeHandle = handle;
			g_SurfaceGeneration = generation;
			replaced = true;
			return true;
		}

		void ConfigureSurface(uint32_t width, uint32_t height) {
			if (g_Headless) {
				g_SurfaceFormat = wgpu::TextureFormat::BGRA8Unorm;
				g_BackbufferWidth  = width;
				g_BackbufferHeight = height;
				return;
			}
			bool replaced = false;
			if (g_SurfaceWindow && !RefreshSurfaceIfReplaced(replaced)) {
				// Remember the size; the first frame after resume configures the new surface with it.
				g_BackbufferWidth  = width;
				g_BackbufferHeight = height;
				return;
			}

			wgpu::SurfaceCapabilities caps{};
			g_Surface.GetCapabilities(g_Adapter, &caps);

			const wgpu::TextureFormat previousFormat = g_SurfaceFormat;
			g_SurfaceFormat = ChooseSurfaceFormat(caps);
			if (g_SurfaceFormat != previousFormat) LogSurfaceFormatChoice(caps, g_SurfaceFormat);

			wgpu::SurfaceConfiguration config{};
			config.device      = g_Device;
			config.format      = g_SurfaceFormat;
			config.usage       = wgpu::TextureUsage::RenderAttachment;
			// CopySrc lets ScreenCapture read the finished frame (screenshot command, --screenshot-at).
#if defined(FNK_PLATFORM_WEB)
			// Browsers accept CopySrc on canvas textures, but emdawnwebgpu reports no usages; without it UI glass and
			// filters read a blank backdrop.
			g_SurfaceCopySrc = true;
#else
			g_SurfaceCopySrc = (caps.usages & wgpu::TextureUsage::CopySrc) != wgpu::TextureUsage::None;
#endif
			if (g_SurfaceCopySrc) config.usage |= wgpu::TextureUsage::CopySrc;
			config.width       = width;
			config.height      = height;
			config.presentMode = ChoosePresentMode(caps);
			LogPresentModeChoice("Main", caps, config.presentMode);
			// Opaque where offered; Android (Mali, Adreno) often only offers Inherit, and an unsupported mode
			// makes Configure fail, leaving the screen black.
			config.alphaMode   = caps.alphaModeCount > 0 ? caps.alphaModes[0] : wgpu::CompositeAlphaMode::Auto;
			for (size_t i = 0; i < caps.alphaModeCount; ++i) {
				if (caps.alphaModes[i] == wgpu::CompositeAlphaMode::Opaque) config.alphaMode = wgpu::CompositeAlphaMode::Opaque;
			}
			config.viewFormatCount = 0;

			g_Surface.Configure(&config);

			g_BackbufferWidth  = width;
			g_BackbufferHeight = height;

			// Initial render target = swap chain.
			g_CurrentTarget = TargetState{};
			g_CurrentTarget.IsSwapChain = true;
			g_CurrentTarget.Width  = width;
			g_CurrentTarget.Height = height;

			// Viewport defaults to full surface so callers don't have to
			// set one before the first Clear.
			g_ViewportX = 0; g_ViewportY = 0;
			g_ViewportW = width; g_ViewportH = height;
		}
	}

	namespace WebGPUBackend {
		// ── Multi-viewport surface support ─────────────────────────────────
		// See WebGPUBackend.hpp for the rationale. Each ViewportSurface is
		// self-contained and presents independently of the main surface.

		struct ViewportSurface {
			wgpu::Surface            Surface;
			wgpu::Texture            CurrentTexture;
			wgpu::TextureView        CurrentView;
			uint32_t                 Width  = 0;
			uint32_t                 Height = 0;
			wgpu::PresentMode        PresentMode = wgpu::PresentMode::Fifo;
			wgpu::CompositeAlphaMode AlphaMode   = wgpu::CompositeAlphaMode::Opaque;
			bool                     HasCurrent  = false;
			// Copies of the presented frame: glass reads what is drawn so far, captures read the result.
			bool                     CopySrc     = false;
			SDL_Window*              Window      = nullptr;
		};

		std::vector<ViewportSurface*> g_LiveViewportSurfaces;

		namespace {
			bool ConfigureViewportSurface(ViewportSurface* vs,
				uint32_t width, uint32_t height)
			{
				if (!vs || !vs->Surface || width == 0 || height == 0) return false;

				wgpu::SurfaceCapabilities caps{};
				vs->Surface.GetCapabilities(g_Adapter, &caps);

				vs->PresentMode = ChoosePresentMode(caps);
				LogPresentModeChoice("Viewport", caps, vs->PresentMode);
				vs->AlphaMode   = wgpu::CompositeAlphaMode::Opaque;
				for (size_t i = 0; i < caps.alphaModeCount; ++i) {
					if (caps.alphaModes[i] == wgpu::CompositeAlphaMode::Premultiplied) {
						vs->AlphaMode = wgpu::CompositeAlphaMode::Premultiplied;
						break;
					}
				}

				wgpu::SurfaceConfiguration config{};
				config.device          = g_Device;
				config.format          = g_SurfaceFormat;
				config.usage           = wgpu::TextureUsage::RenderAttachment;
				vs->CopySrc = (caps.usages & wgpu::TextureUsage::CopySrc) != wgpu::TextureUsage::None;
				if (vs->CopySrc) config.usage |= wgpu::TextureUsage::CopySrc;
				config.width           = width;
				config.height          = height;
				config.presentMode     = vs->PresentMode;
				config.alphaMode       = vs->AlphaMode;
				config.viewFormatCount = 0;

				vs->Surface.Configure(&config);
				vs->Width  = width;
				vs->Height = height;
				return true;
			}
		}

		// Re-Configure requires Unconfigure first on D3D12; called by SetVsync to propagate mode change to all viewport surfaces.
		void ReconfigureAllViewportSurfaces() {
			for (ViewportSurface* vs : g_LiveViewportSurfaces) {
				if (!vs || !vs->Surface || vs->Width == 0 || vs->Height == 0) continue;
				vs->CurrentView    = nullptr;
				vs->CurrentTexture = nullptr;
				vs->HasCurrent     = false;
				vs->Surface.Unconfigure();
				ConfigureViewportSurface(vs, vs->Width, vs->Height);
			}
		}

		void ProvideDevice(wgpu::Instance instance, wgpu::Adapter adapter, wgpu::Device device) {
			g_ProvidedInstance = std::move(instance);
			g_ProvidedAdapter  = std::move(adapter);
			g_ProvidedDevice   = std::move(device);
		}

		ViewportSurface* CreateViewportSurface(SDL_Window* window,
			uint32_t width, uint32_t height)
		{
			if (!g_Initialized || !g_Instance || !window) return nullptr;
			if (g_Headless) {
				auto* undrawn = new ViewportSurface{};
				undrawn->Window = window;
				g_LiveViewportSurfaces.push_back(undrawn);
				return undrawn;
			}

			wgpu::Surface surface = WebGPUSurfaceSource::Create(g_Instance, window);
			if (!surface) {
				FNK_CORE_ERROR_TAG("WebGPUApi",
					"CreateViewportSurface: instance.CreateSurface returned null");
				WebGPUSurfaceSource::Release(window);
				return nullptr;
			}

			auto* vs = new ViewportSurface{};
			vs->Surface = std::move(surface);
			vs->Window  = window;
			if (!ConfigureViewportSurface(vs, width, height)) {
				FNK_CORE_ERROR_TAG("WebGPUApi",
					"CreateViewportSurface: ConfigureViewportSurface failed at {}x{}",
					width, height);
				vs->Surface = nullptr;
				WebGPUSurfaceSource::Release(window);
				delete vs;
				return nullptr;
			}
			g_LiveViewportSurfaces.push_back(vs);
			return vs;
		}

		void DestroyViewportSurface(ViewportSurface* vs) {
			if (!vs) return;
			g_LiveViewportSurfaces.erase(
				std::remove(g_LiveViewportSurfaces.begin(), g_LiveViewportSurfaces.end(), vs),
				g_LiveViewportSurfaces.end());
			vs->CurrentView    = nullptr;
			vs->CurrentTexture = nullptr;
			if (vs->Surface) vs->Surface.Unconfigure();
			vs->Surface = nullptr;
			WebGPUSurfaceSource::Release(vs->Window);
			delete vs;
		}

		void ResizeViewportSurface(ViewportSurface* vs,
			uint32_t width, uint32_t height)
		{
			if (!vs || !vs->Surface || width == 0 || height == 0) return;
			if (vs->Width == width && vs->Height == height) return;
			vs->CurrentView    = nullptr;
			vs->CurrentTexture = nullptr;
			vs->HasCurrent     = false;
			ConfigureViewportSurface(vs, width, height);
		}

		wgpu::TextureView AcquireViewportSurfaceView(ViewportSurface* vs) {
			if (!vs || !vs->Surface) return nullptr;
			if (vs->HasCurrent) return vs->CurrentView;

			wgpu::SurfaceTexture st{};
			vs->Surface.GetCurrentTexture(&st);
			const bool ok =
				st.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal ||
				st.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal;
			if (!ok) {
				return nullptr;
			}
			vs->CurrentTexture = wgpu::Texture(st.texture);

			wgpu::TextureViewDescriptor viewDesc{};
			viewDesc.format          = g_SurfaceFormat;
			viewDesc.dimension       = wgpu::TextureViewDimension::e2D;
			viewDesc.mipLevelCount   = 1;
			viewDesc.arrayLayerCount = 1;
			viewDesc.aspect          = wgpu::TextureAspect::All;
			vs->CurrentView = vs->CurrentTexture.CreateView(&viewDesc);
			vs->HasCurrent  = true;
			return vs->CurrentView;
		}

		void PresentViewportSurface(ViewportSurface* vs) {
			if (!vs || !vs->Surface || !vs->HasCurrent) return;
			vs->Surface.Present();
			vs->CurrentView    = nullptr;
			vs->CurrentTexture = nullptr;
			vs->HasCurrent     = false;
		}

		wgpu::TextureFormat GetViewportSurfaceFormat() { return g_SurfaceFormat; }

		wgpu::Texture GetViewportSurfaceCopyTexture(ViewportSurface* vs) {
			return vs && vs->HasCurrent && vs->CopySrc ? vs->CurrentTexture : nullptr;
		}

		wgpu::Instance GetInstance() { return g_Instance; }
	}

	void RenderApi::Present() {
		WebGPUBackend::Present();
	}

	void RenderApi::Shutdown() {
		WebGPUDetail::FinishDeviceCreation();
		if (PipelineDiskCache::IsEnabled()) {
			const auto stats = PipelineDiskCache::GetStats();
			FNK_CORE_INFO_TAG("ShaderCache", "{} hits, {} misses, {} stored ({})",
				stats.Hits, stats.Misses, stats.Stores, PipelineDiskCache::GetDirectory());
		}
		if (!g_Initialized && !g_Instance) return;
		GpuPassTrace::Shutdown();

		g_Frame = FrameState{};
		// Standalone post-processing can compile shaders without either scene renderer owning their lifetime.
		CameraTextures::Shutdown();
		GameViews::Shutdown();
		CustomShaderLibrary::Clear();
		ComputeShaders::Shutdown();
		Framebuffer::ReleaseAllBackendResources();
		Texture2D::ReleaseMipGenResources();
		if (g_Surface) g_Surface.Unconfigure();
		g_CurrentTarget = TargetState{};
		// Surface before device: Dawn's Vulkan swapchain detaches through the device when the surface dies.
		g_Surface = nullptr;
		g_Queue   = nullptr;
		g_Device  = nullptr;
		g_Adapter = nullptr;
		WebGPUSurfaceSource::Release(g_SurfaceWindow);
		g_SurfaceWindow = nullptr;
		g_SurfaceNativeHandle = nullptr;
		g_Instance = nullptr;

		g_VersionString.clear();
		g_VendorString.clear();
		g_RendererString.clear();
		g_DriverDescription.clear();
		g_GraphicsApi = GraphicsApi::Unknown;
		g_GpuVendor = GpuVendor::Unknown;
		g_SurfaceFormat = wgpu::TextureFormat::Undefined;
		// Headless shader validation can follow a device with a larger storage budget.
		g_StorageLightVolumes = false;
		g_HasTimestampQuery = false;

		g_Initialized = false;
		g_Headless = false;
	}

	bool RenderApi::IsInitialized() {
		return g_Initialized;
	}

	bool RenderApi::IsHeadless() {
		return g_Headless && g_Initialized;
	}

	std::string_view RenderApi::BackendName() {
		return "webgpu";
	}

	GraphicsApi RenderApi::GetGraphicsApi() noexcept { return g_GraphicsApi; }
	GpuVendor RenderApi::GetGpuVendor() noexcept { return g_GpuVendor; }
	const std::string& RenderApi::GetVersionString() noexcept  { return g_VersionString; }
	const std::string& RenderApi::GetVendorString() noexcept   { return g_VendorString; }
	const std::string& RenderApi::GetRendererString() noexcept { return g_RendererString; }
	const std::string& RenderApi::GetDriverDescription() noexcept { return g_DriverDescription; }

	// ── Per-frame state ─────────────────────────────────────────────────────

	void RenderApi::Clear(ClearFlags /*flags*/) {
		// Encodes a pass queued for this target.
		if (!g_CurrentTarget.IsSwapChain) WebGPUBackend::BeginRenderToCurrentTarget();
		EnsureFrameEncoder();

		wgpu::TextureView targetColorView;
		if (g_CurrentTarget.IsSwapChain) {
			if (!EnsureSurfaceTexture()) return;
			targetColorView = g_Frame.SurfaceView;
		} else {
			targetColorView = g_CurrentTarget.ColorView;
			if (!targetColorView) {
				FNK_CORE_WARN_TAG("WebGPUApi", "Clear on FBO target with no colour view bound");
				return;
			}
		}

		EndActivePassIfAny();

		wgpu::RenderPassColorAttachment colorAtt{};
		colorAtt.view       = targetColorView;
		colorAtt.loadOp     = wgpu::LoadOp::Clear;
		colorAtt.storeOp    = wgpu::StoreOp::Store;
		colorAtt.clearValue = wgpu::Color{
			g_ClearColor.r, g_ClearColor.g, g_ClearColor.b, g_ClearColor.a };
		colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments     = &colorAtt;

		wgpu::RenderPassDepthStencilAttachment depthAtt{};
		if (!g_CurrentTarget.IsSwapChain && g_CurrentTarget.DepthView) {
			depthAtt.view              = g_CurrentTarget.DepthView;
			depthAtt.depthLoadOp       = wgpu::LoadOp::Clear;
			depthAtt.depthStoreOp      = wgpu::StoreOp::Store;
			depthAtt.depthClearValue   = 1.0f;
			depthAtt.stencilLoadOp     = wgpu::LoadOp::Clear;
			depthAtt.stencilStoreOp    = wgpu::StoreOp::Store;
			depthAtt.stencilClearValue = 0;
			passDesc.depthStencilAttachment = &depthAtt;
		}

		wgpu::RenderPassEncoder pass = g_Frame.Encoder.BeginRenderPass(&passDesc);
		pass.End();

		if (g_CurrentTarget.IsSwapChain) {
			g_Frame.PresentedSwapChain = true;
		}
	}

	void RenderApi::SetClearColor(const Color& color) {
		g_ClearColor = color;
		// No GPU work — value picked up on next Clear / next render pass.
	}

	Color RenderApi::GetClearColor() {
		return g_ClearColor;
	}

	void RenderApi::SetViewport(int x, int y, int width, int height) {
		g_ViewportX = static_cast<uint32_t>(x < 0 ? 0 : x);
		g_ViewportY = static_cast<uint32_t>(y < 0 ? 0 : y);
		g_ViewportW = static_cast<uint32_t>(width  > 0 ? width  : 1);
		g_ViewportH = static_cast<uint32_t>(height > 0 ? height : 1);
	}

	void RenderApi::OnWindowResize(int width, int height) {
		if (!g_Initialized) return;
		if (width <= 0 || height <= 0) return;

		const uint32_t uw = static_cast<uint32_t>(width);
		const uint32_t uh = static_cast<uint32_t>(height);
		if (uw == g_BackbufferWidth && uh == g_BackbufferHeight) return;

#ifdef FNK_DEBUG
		FNK_CORE_INFO_TAG("WebGPUApi",
			"OnWindowResize: {}x{} -> {}x{} (surface.Configure)",
			g_BackbufferWidth, g_BackbufferHeight, uw, uh);
#endif

		g_Frame = FrameState{};
		// Unconfigure before Configure: D3D12 re-Configure reuses the swap chain and can preserve stale flags; clean teardown forces a fresh one.
		if (g_Surface) g_Surface.Unconfigure();
		ConfigureSurface(uw, uh);
	}

	void RenderApi::SetVsync(bool enabled) {
		// Rebuilding the swap chain for the same mode costs a frame (games apply their settings on every scene load).
		if (g_Initialized && g_Surface && enabled == g_VsyncEnabled) return;
		g_VsyncEnabled = enabled;
		if (!g_Initialized || !g_Surface) return;
		if (g_BackbufferWidth == 0 || g_BackbufferHeight == 0) return;

		FNK_CORE_INFO_TAG("WebGPUApi",
			"SetVsync: enabled={} -> unconfigure + reconfigure", enabled);

		// g_Frame MUST reset before Unconfigure (Dawn rejects views that outlive the surface).
		g_Frame = FrameState{};
		g_Surface.Unconfigure();
		ConfigureSurface(g_BackbufferWidth, g_BackbufferHeight);
		WebGPUBackend::ReconfigureAllViewportSurfaces();
	}

	void RenderApi::SetScissor(int x, int y, int width, int height) {
		g_ScissorX = static_cast<uint32_t>(x < 0 ? 0 : x);
		g_ScissorY = static_cast<uint32_t>(y < 0 ? 0 : y);
		g_ScissorW = static_cast<uint32_t>(width  > 0 ? width  : 0);
		g_ScissorH = static_cast<uint32_t>(height > 0 ? height : 0);
		g_ScissorActive = (g_ScissorW > 0 && g_ScissorH > 0);
	}

	void RenderApi::EnableScissorTest()  { g_ScissorActive = (g_ScissorW > 0 && g_ScissorH > 0); }
	void RenderApi::DisableScissorTest() { g_ScissorActive = false; }

	void RenderApi::SetPolygonMode(PolygonMode mode)             { g_PolygonMode = mode; }
	PolygonMode RenderApi::GetPolygonMode()                     { return g_PolygonMode; }

	void RenderApi::BindFramebuffer(const Framebuffer& fbo) {
		const uint32_t backendId = fbo.GetBackendId();
		if (backendId == 0) {
			BindDefaultFramebuffer();
			return;
		}

		const auto lookup = WebGPUBackend::LookupFramebufferByFboId(backendId);
		if (!lookup.Valid) {
			FNK_CORE_WARN_TAG("WebGPUApi",
				"BindFramebuffer: no GPU resources for fboId={} — falling back to swap chain",
				backendId);
			BindDefaultFramebuffer();
			return;
		}

		const bool sameTarget = !g_CurrentTarget.IsSwapChain
			&& g_CurrentTarget.ColorView.Get() == lookup.ColorView.Get();
		if (!sameTarget) {
			FlushFrameCommands();
		} else {
			EndActivePassIfAny();
		}

		g_CurrentTarget = TargetState{};
		g_CurrentTarget.ColorView   = lookup.ColorView;
		g_CurrentTarget.DepthView   = lookup.DepthView;
		g_CurrentTarget.ColorFormat = lookup.ColorFormat;
		g_CurrentTarget.IsSwapChain = false;
		g_CurrentTarget.Width       = lookup.Width;
		g_CurrentTarget.Height      = lookup.Height;
		g_CurrentTarget.SampleCount = lookup.SampleCount;
		g_CurrentTarget.ColorTexture = lookup.ColorTexture;
	}

	void RenderApi::BindDefaultFramebuffer() {
		if (!g_CurrentTarget.IsSwapChain) {
			FlushFrameCommands();
		} else {
			EndActivePassIfAny();
		}

		g_CurrentTarget = TargetState{};
		g_CurrentTarget.IsSwapChain = true;
		g_CurrentTarget.ColorFormat = g_SurfaceFormat;
		g_CurrentTarget.Width       = g_BackbufferWidth;
		g_CurrentTarget.Height      = g_BackbufferHeight;
	}
} // namespace Funke

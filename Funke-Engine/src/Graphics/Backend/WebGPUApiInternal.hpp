#pragma once

#include "Graphics/RenderApi.hpp"
#include "Core/Window.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include <webgpu/webgpu_cpp.h>
#include <cstdint>
#include <string>

namespace Funke {
	namespace WebGPUDetail {
		struct FrameState {
			wgpu::CommandEncoder    Encoder;
			wgpu::Texture           SurfaceTexture;
			wgpu::TextureView       SurfaceView;
			wgpu::RenderPassEncoder ActivePass;
			bool HasEncoder = false;
			bool HasSurfaceTexture = false;
			bool HasActivePass = false;
			bool PresentedSwapChain = false;
		};

		struct TargetState {
			wgpu::TextureView ColorView;       // null -> use swap chain's per-frame view
			wgpu::TextureView DepthView;       // null -> no depth attachment
			wgpu::TextureFormat ColorFormat = wgpu::TextureFormat::Undefined;
			bool IsSwapChain = true;
			uint32_t Width  = 0;
			uint32_t Height = 0;
			uint32_t SampleCount = 1;
			// Copyable color texture of an offscreen target; null for the swap chain and multisampled targets.
			wgpu::Texture ColorTexture;
		};

		extern bool g_Initialized;
		extern bool g_Headless;
		extern std::string g_VersionString;
		extern std::string g_VendorString;
		extern std::string g_RendererString;
		extern std::string g_DriverDescription;
		extern GraphicsApi g_GraphicsApi;
		extern GpuVendor g_GpuVendor;
		extern Color g_ClearColor;
		extern uint32_t g_BackbufferWidth;
		extern uint32_t g_BackbufferHeight;
		extern bool g_VsyncEnabled;
		extern wgpu::Instance g_Instance;
		extern wgpu::Adapter g_Adapter;
		extern bool g_StorageLightVolumes;
		extern wgpu::Device g_Device;
		extern wgpu::Queue g_Queue;
		extern wgpu::Surface g_Surface;
		extern SDL_Window* g_SurfaceWindow;
		extern void* g_SurfaceNativeHandle;
		extern wgpu::TextureFormat g_SurfaceFormat;
		extern bool g_SurfaceCopySrc;
		extern bool g_HasTimestampQuery;
		extern wgpu::Instance g_ProvidedInstance;
		extern wgpu::Adapter g_ProvidedAdapter;
		extern wgpu::Device g_ProvidedDevice;
		extern bool g_HasBindlessTextures;
		extern FrameState g_Frame;
		extern uint64_t g_FrameSubmitSerial;
		extern TargetState g_CurrentTarget;
		extern uint32_t g_ViewportX, g_ViewportY, g_ViewportW, g_ViewportH;

		// Joins the thread BeginDeviceCreation started, if any.
		void FinishDeviceCreation();
		bool CreateSurface();
		bool RefreshSurfaceIfReplaced(bool& replaced);
		void ConfigureSurface(uint32_t width, uint32_t height);
		void EnsureFrameEncoder();
		bool EnsureSurfaceTexture();
		void EndActivePassIfAny();
		void FlushFrameCommands();
	}
} // namespace Funke

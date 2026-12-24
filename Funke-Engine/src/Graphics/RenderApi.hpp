#pragma once

#include "Collections/Color.hpp"
#include "Core/EngineTypes.hpp"
#include "Core/Export.hpp"
#include "Graphics/RenderApiTypes.hpp"

#include <string>
#include <string_view>


namespace Funke {

	struct GLInitSpecifications;
	class Framebuffer;

	class FUNKE_API RenderApi {
	public:
		RenderApi() = delete;

		static bool Init(const GLInitSpecifications& spec);
		// Optional, before the window exists: creates the GPU device on another thread, which Init then takes over.
		// Does nothing where the device depends on the window's surface. End it with Init or Shutdown.
		static void BeginDeviceCreation();

		// Tear down any backend-owned global state. Resource wrappers handle
		// their own cleanup; this handles backend-init mirror image.
		static void Shutdown();

		static void Present();

		static bool IsInitialized();
		// Initialized, but nothing is ever drawn (GLInitSpecifications::Headless).
		static bool IsHeadless();

		// Identifier of the active backend ("WebGPU", etc.) — shown in
		// the editor's About / Stats overlay.
		static std::string_view BackendName();

		// Cached GPU info (filled in by Init). Empty strings if Init never
		// succeeded. The build / about UI surfaces these.
		static GraphicsApi GetGraphicsApi() noexcept;
		static GpuVendor GetGpuVendor() noexcept;
		static const std::string& GetVersionString() noexcept;
		static const std::string& GetVendorString() noexcept;
		static const std::string& GetRendererString() noexcept;
		static const std::string& GetDriverDescription() noexcept;


		static void Clear(ClearFlags flags);
		static void SetClearColor(const Color& color);
		static Color GetClearColor();

		static void SetViewport(int x, int y, int width, int height);
		static void SetScissor(int x, int y, int width, int height);

		// Triggers swap-chain reset; distinct from SetViewport which also fires for FBO binds.
		static void OnWindowResize(int width, int height);
		static void SetVsync(bool enabled);
		static void EnableScissorTest();
		static void DisableScissorTest();

		// Depth, cull, blend and colour-mask state belong to each pipeline (material/shader), not to this facade.
		static void SetPolygonMode(PolygonMode mode);
		static PolygonMode GetPolygonMode();

		// ── Framebuffer binding ──────────────────────────────────────
		// Bind one of the engine's Framebuffer wrappers as the current
		// render target, or restore the window's default framebuffer.
		static void BindFramebuffer(const Framebuffer& fbo);
		static void BindDefaultFramebuffer();
	};

} // namespace Funke

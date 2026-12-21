#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Funke {

	// PNG of the window's final frame: scene, game UI and overlays. Requests are served right before present.
	class FUNKE_API ScreenCapture {
	public:
		// Captures the next presented frame. A relative path (or bare file name) lands in GetDirectory().
		static void Request(const std::string& path);
		// In-memory readback of the next frame, ready after presentation.
		struct Frame {
			uint32_t Width = 0, Height = 0;
			std::vector<uint8_t> RGBA;
		};
		static std::shared_ptr<const Frame> RequestFrame();
		static bool HasPending();
		// Read the pending frame before SwapBuffers. Threaded builds write PNGs in the background.
		static void ProcessPending();
		// Wait for file output before teardown or reading the last capture from disk.
		static void WaitForWrites();

		// Default: %LOCALAPPDATA%/Funke/Screenshots (the platform's user data root elsewhere).
		static std::string GetDirectory();
		static void SetDirectory(const std::string& directory);
		static std::string ResolvePath(const std::string& path);

		static bool WritePng(const std::string& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba);
	};

} // namespace Funke

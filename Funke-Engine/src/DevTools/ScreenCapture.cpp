#include "pch.hpp"
#include "DevTools/ScreenCapture.hpp"

#include "Core/Log.hpp"
#include "Core/Platform.hpp"
#include "Serialization/Path.hpp"
#if FUNKE_WITH_RENDER
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/RenderApi.hpp"
#include "Profiling/Profiler.hpp"
#if FNK_PLATFORM_HAS_THREADS
#include "Utils/OwnedTask.hpp"
#endif
#endif

// Static: the editor and CLI link their own stb_image_write implementation.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <climits>
#include <filesystem>
#include <memory>
#include <system_error>
#include <fstream>

namespace Funke {

	namespace {
		std::vector<std::string> g_Pending;
		std::string g_Directory;
		std::weak_ptr<ScreenCapture::Frame> g_FrameRequest;
	}

	void ScreenCapture::Request(const std::string& path) {
		g_Pending.push_back(ResolvePath(path));
	}

	std::shared_ptr<const ScreenCapture::Frame> ScreenCapture::RequestFrame() {
		auto frame = g_FrameRequest.lock();
		if (!frame) g_FrameRequest = frame = std::make_shared<Frame>();
		return frame;
	}

	bool ScreenCapture::HasPending() {
		return !g_Pending.empty();
	}

	std::string ScreenCapture::GetDirectory() {
		if (!g_Directory.empty()) return g_Directory;
		return Path::ToUtf8(Platform::GetUserDataRoot() / "Funke" / "Screenshots");
	}

	void ScreenCapture::SetDirectory(const std::string& directory) {
		g_Directory = directory;
	}

	std::string ScreenCapture::ResolvePath(const std::string& path) {
		std::filesystem::path resolved = Path::FromUtf8(path.empty() ? std::string("screenshot.png") : path);
		if (resolved.extension().empty()) resolved += ".png";
		if (resolved.is_relative()) resolved = Path::FromUtf8(GetDirectory()) / resolved;
		return Path::ToUtf8(resolved.lexically_normal());
	}

	namespace {
		std::vector<uint8_t> EncodePng(uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba) {
			if (!width || !height || width > INT_MAX / 4 || height > INT_MAX / (width * 4 + 1)
				|| rgba.size() < static_cast<size_t>(width) * height * 4) return {};
			std::vector<uint8_t> bytes;
			const auto append = [](void* context, void* data, int length) {
				auto* out = static_cast<std::vector<uint8_t>*>(context);
				out->insert(out->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + length);
			};
			if (!stbi_write_png_to_func(append, &bytes, static_cast<int>(width), static_cast<int>(height), 4,
					rgba.data(), static_cast<int>(width * 4))) return {};
			return bytes;
		}

		bool SavePng(const std::string& path, const std::vector<uint8_t>& bytes) {
			if (bytes.empty()) return false;
			const std::filesystem::path target = Path::FromUtf8(path);
			std::error_code ec;
			if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), ec);
			std::ofstream out(target, std::ios::binary | std::ios::trunc);
			out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			out.close();
			return out.good();
		}

#if FUNKE_WITH_RENDER && FNK_PLATFORM_HAS_THREADS
		OwnedTask g_Writer;
#endif
	}

	bool ScreenCapture::WritePng(const std::string& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba) {
		return SavePng(path, EncodePng(width, height, rgba));
	}

	void ScreenCapture::WaitForWrites() {
#if FUNKE_WITH_RENDER && FNK_PLATFORM_HAS_THREADS
		g_Writer.Join();
#endif
	}

	void ScreenCapture::ProcessPending() {
		auto frame = g_FrameRequest.lock();
		if (g_Pending.empty() && !frame) return;
		g_FrameRequest.reset();
		std::vector<std::string> pending;
		pending.swap(g_Pending);
#if FUNKE_WITH_RENDER
		if (RenderApi::IsHeadless()) {
			for (const auto& path : pending)
				FNK_CORE_WARN_TAG("Screenshot", "A --headless run draws nothing: {} was not saved. Run without --headless for pictures.", path);
			return;
		}
		FUNKE_PROFILE_SCOPE("Screenshot.Capture");
		uint32_t width = 0;
		uint32_t height = 0;
		std::vector<uint8_t> rgba;
		const char* reason = "unknown error";
		if (!WebGPUBackend::ReadSwapChainRGBA8(width, height, rgba, &reason)) {
			FNK_CORE_WARN_TAG("Screenshot", "Could not read the frame: {}.", reason);
			return;
		}
		if (frame) {
			frame->Width = width;
			frame->Height = height;
			if (pending.empty()) {
				frame->RGBA = std::move(rgba);
				return;
			}
			frame->RGBA = rgba;
		}
		// Copy the frame on the render thread. Only owned CPU data crosses to the writer.
		auto save = [width, height, pixels = std::move(rgba), paths = std::move(pending)]() mutable {
			// Swap chain alpha is undefined behind UI. Screenshots are opaque.
			for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
			const auto bytes = EncodePng(width, height, pixels);
			for (const auto& path : paths) {
				if (SavePng(path, bytes)) FNK_CORE_INFO_TAG("Screenshot", "Saved {} ({}x{})", path, width, height);
				else FNK_CORE_WARN_TAG("Screenshot", "Could not write {}", path);
			}
		};
#if FNK_PLATFORM_HAS_THREADS
		// A single writer bounds memory and preserves request order for repeated paths.
		WaitForWrites();
		auto work = std::make_shared<decltype(save)>(std::move(save));
		try {
			g_Writer.Start([work] { (*work)(); });
		}
		catch (const std::system_error&) {
			(*work)();
		}
#else
		save();
#endif
#else
		FNK_CORE_WARN_TAG("Screenshot", "Screenshots need the render module.");
#endif
	}

} // namespace Funke

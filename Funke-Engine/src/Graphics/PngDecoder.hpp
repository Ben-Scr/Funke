#pragma once
#include "Core/Export.hpp"
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace Funke {

	// Decodes the PNG files games are made of (8 bits per channel, not interlaced) straight to RGBA, several times
	// faster than stb_image and with the same pixels. False for anything else, damaged files included: ask stb_image then.
	bool DecodePngFast(std::span<const uint8_t> bytes, bool flipVertical, std::vector<unsigned char>& rgba, int& width, int& height);

	// The caller keeps the source bytes alive. Step finishes one bounded part of
	// decompression or row reconstruction. An empty result requests the stb fallback.
	struct PngDecodeJob {
		static constexpr uint32_t MinPixels = 256 * 256;
		static FUNKE_API std::unique_ptr<PngDecodeJob> Start(std::span<const uint8_t> bytes, int width, int height);
		virtual ~PngDecodeJob() = default;
		virtual bool Step() = 0;
		std::vector<uint8_t> Pixels;
		int Width = 0;
		int Height = 0;
	};

	struct ImageData;
	std::unique_ptr<ImageData> DecodeTextureStep(std::span<const uint8_t> bytes, std::unique_ptr<PngDecodeJob>& job);

}

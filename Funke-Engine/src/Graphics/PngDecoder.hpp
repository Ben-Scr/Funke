#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace Funke {

	// Decodes the PNG files games are made of (8 bits per channel, not interlaced) straight to RGBA, several times
	// faster than stb_image and with the same pixels. False for anything else, damaged files included: ask stb_image then.
	bool DecodePngFast(std::span<const uint8_t> bytes, bool flipVertical, std::vector<unsigned char>& rgba, int& width, int& height);

}

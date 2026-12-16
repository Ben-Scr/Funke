#pragma once

#include <istream>
#include <string>

namespace Funke {
	// Read in blocks without requiring a seekable input or a separate stat for short files.
	inline std::string ReadStreamText(std::istream& input, std::size_t sizeHint = 0) {
		std::string text;
		if (sizeHint) text.reserve(sizeHint);
		char block[16384];
		while (input.read(block, sizeof(block))) text.append(block, sizeof(block));
		text.append(block, static_cast<std::size_t>(input.gcount()));
		return text;
	}
}

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string_view>

namespace Funke::ScriptInterop {

	// Native -> managed string contract shared by every "...Buffer(char* outBuffer, int capacity)" binding:
	// C# calls once with (null, 0) to learn the size, then again with a sized buffer. Returns the full byte
	// length (clamped to int); with a buffer, copies at most capacity - 1 bytes and always NUL-terminates.
	inline int CopyStringToBuffer(std::string_view value, char* outBuffer, int capacity) {
		const int requiredBytes = static_cast<int>(std::min(
			value.size(),
			static_cast<std::size_t>(std::numeric_limits<int>::max())));
		if (outBuffer && capacity > 0) {
			const int bytesToCopy = std::min(requiredBytes, capacity - 1);
			if (bytesToCopy > 0) {
				std::memcpy(outBuffer, value.data(), static_cast<std::size_t>(bytesToCopy));
			}
			outBuffer[bytesToCopy] = '\0';
		}
		return requiredBytes;
	}

}

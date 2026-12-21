#pragma once
#include <string_view>

namespace Funke {
	// Lowercase extension including the dot. Playback depends on the platform decoder.
	inline bool IsVideoFileExtension(std::string_view ext) {
		return ext == ".mp4" || ext == ".m4v" || ext == ".webm" || ext == ".mov" || ext == ".avi" || ext == ".mkv"
			|| ext == ".wmv" || ext == ".mpg" || ext == ".mpeg" || ext == ".ogv" || ext == ".flv" || ext == ".3gp";
	}
}

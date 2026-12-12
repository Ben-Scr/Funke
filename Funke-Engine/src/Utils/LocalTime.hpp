#pragma once

#include <cstddef>
#include <ctime>
#include <string>

namespace Funke::LocalTime {

	// Thread-safe std::localtime: localtime_s on Windows, localtime_r elsewhere.
	inline bool TryConvert(std::time_t value, std::tm& outTime) {
#if defined(_WIN32)
		return localtime_s(&outTime, &value) == 0;
#else
		return localtime_r(&value, &outTime) != nullptr;
#endif
	}

	// std::strftime of `value` in local time; empty when the conversion fails.
	inline std::string Format(std::time_t value, const char* format) {
		std::tm local{};
		if (!TryConvert(value, local)) return {};
		char buffer[64];
		const std::size_t length = std::strftime(buffer, sizeof(buffer), format, &local);
		return std::string(buffer, length);
	}

	// "2026-12-12T16:15:58" (local time, no zone suffix): the format project.json and the launcher registry store.
	inline std::string NowIso8601() {
		return Format(std::time(nullptr), "%Y-%m-%dT%H:%M:%S");
	}

}

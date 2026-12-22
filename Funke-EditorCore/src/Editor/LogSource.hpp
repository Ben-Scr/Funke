#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace Funke::LogSource {
	struct Location {
		std::string FilePath;
		std::string LinkText;
		int Line = 0;
		// Byte offsets of the "<path>:N" link substring in the message; console renderer styles that span inline as the clickable link.
		size_t MessageStart = 0;
		size_t MessageEnd = 0;
	};

	// Prefer a compiler diagnostic or stack frame when it identifies a local source file.
	std::optional<Location> Resolve(std::string_view message, const std::string& sourceFile, int sourceLine, bool diagnostic);
}

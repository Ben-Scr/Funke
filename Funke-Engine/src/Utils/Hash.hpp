#pragma once

#include "Core/Export.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace Funke::Hash {

	// Streaming SHA-256 with a portable fallback. Returns false (with outError) only when the file can't be read.
	FUNKE_API bool Sha256OfFile(const std::filesystem::path& filePath,
		std::string& outHexLower,
		std::string& outError,
		// Called with the size of each chunk read; returning false stops with the error "canceled".
		const std::function<bool(size_t)>& onChunk = {});

	// Lowercase hex SHA-256 of an in-memory buffer.
	FUNKE_API std::string Sha256OfBytes(const void* data, size_t size);

	// Returns `s` with ASCII letters lowered. Used to normalize user-supplied
	// expected-hash strings before equality compare.
	FUNKE_API std::string ToLowerHex(std::string_view s);

	// 64 hex digits (either case): the shape of a SHA-256 digest string.
	FUNKE_API bool IsSha256Hex(std::string_view value);

} // namespace Funke::Hash

#pragma once
// Windows only: the exported game's .exe gets the project icon written into its resources.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Funke { struct ImageData; }

#ifdef FNK_PLATFORM_WINDOWS
namespace Funke::GameBuilder::WindowsExecutableIcon {
	// Each function returns an error message, empty on success.
	std::string BuildIcoBytesFromImage(const ImageData& source, std::vector<std::uint8_t>& outIcoBytes);
	std::string ReadIcoFileBytes(const std::filesystem::path& icoPath, std::vector<std::uint8_t>& outIcoBytes);
	std::string EmbedIconIntoExecutable(const std::string& exePath, const std::vector<std::uint8_t>& icoBytes);
}
#endif

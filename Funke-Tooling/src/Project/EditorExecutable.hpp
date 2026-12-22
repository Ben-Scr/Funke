#pragma once
#include <filesystem>
#include <system_error>

namespace Funke {
	// The editor to start for a project. Looks beside the caller (installed bundle), then in the sibling build folder.
	// Empty when it exists in neither.
	inline std::filesystem::path FindEditorExecutable(const std::filesystem::path& directory) {
		const std::filesystem::path folder = "Funke-UIEditor";
#ifdef FNK_PLATFORM_WINDOWS
		const std::filesystem::path file = "Funke-UIEditor.exe";
#else
		const std::filesystem::path file = "Funke-UIEditor";
#endif
		for (const std::filesystem::path& candidate : { directory / file, directory.parent_path() / folder / file, directory / folder / file }) {
			std::error_code error;
			if (std::filesystem::is_regular_file(candidate, error)) return candidate.lexically_normal();
		}
		return {};
	}
}

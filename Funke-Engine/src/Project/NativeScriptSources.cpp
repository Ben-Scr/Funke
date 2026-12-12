#include "pch.hpp"
#include "Project/NativeScriptSources.hpp"

#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"

#include <system_error>

namespace Funke::NativeScriptSources {

	bool IsBootstrapFile(const std::filesystem::path& path) {
		return Path::ToUtf8(path.filename()) == "NativeScriptExports.cpp";
	}

	bool IsSourceFile(const std::filesystem::path& path) {
		const std::string extension = StringHelper::ToLower(Path::ToUtf8(path.extension()));
		return extension == ".c" || extension == ".cc" || extension == ".cpp" || extension == ".cxx";
	}

	bool HasSourceFiles(const std::filesystem::path& sourceDirectory) {
		std::error_code ec;
		if (sourceDirectory.empty() || !std::filesystem::exists(sourceDirectory, ec) || ec) {
			return false;
		}

		for (std::filesystem::recursive_directory_iterator it(sourceDirectory, std::filesystem::directory_options::skip_permission_denied, ec), end;
			 it != end;
			 it.increment(ec)) {
			if (ec) {
				ec.clear();
				continue;
			}

			if (!it->is_regular_file(ec) || ec) {
				ec.clear();
				continue;
			}

			const std::filesystem::path& path = it->path();
			if (!IsBootstrapFile(path) && IsSourceFile(path)) {
				return true;
			}
		}

		return false;
	}

}

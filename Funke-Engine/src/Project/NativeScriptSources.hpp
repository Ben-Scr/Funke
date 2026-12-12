#pragma once

#include <filesystem>

// Engine-internal: shared by project native-build setup and the native script host.
namespace Funke::NativeScriptSources {

	// The generated export shim; it exists in every native project, so it never counts as user code.
	bool IsBootstrapFile(const std::filesystem::path& path);

	// C/C++ translation units (.c/.cc/.cpp/.cxx, any case); headers do not count.
	bool IsSourceFile(const std::filesystem::path& path);

	// True when the directory tree holds at least one user translation unit.
	bool HasSourceFiles(const std::filesystem::path& sourceDirectory);

}

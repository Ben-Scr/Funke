#pragma once
#include "Core/Export.hpp"

#include <filesystem>
#include <string>
#include <vector>

// Package C# assemblies (Pkg.*.dll + .pdb) are copied next to the game assembly, which loads them from there.
// A package rebuild that keeps its public API leaves the game assembly and its reference inputs unchanged, so
// nothing used to refresh those copies and the game silently ran the old package code.
namespace Funke::PackageAssemblyCopies {

	struct Copy {
		std::filesystem::path Source;      // the project's package build output
		std::filesystem::path Destination; // the copy beside the game assembly
	};

	// Pkg.* copies in assemblyDirectory whose package build output for configuration exists and differs from them
	// (size or write time; copies keep the source's write time). Never lists files the directory does not have.
	FUNKE_API std::vector<Copy> FindStale(const std::string& projectRootDir, const std::filesystem::path& assemblyDirectory,
		const std::string& configuration);

	// Overwrites the stale copies; returns the ones it could not replace (in use) with the reason in errorMessage.
	FUNKE_API std::vector<Copy> Refresh(const std::string& projectRootDir, const std::filesystem::path& assemblyDirectory,
		const std::string& configuration, std::string* errorMessage = nullptr);

} // namespace Funke::PackageAssemblyCopies

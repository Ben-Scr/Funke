#pragma once
#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"
#include <filesystem>

namespace Funke::BridgePaths {
	// A project-relative or absolute .prefab path inside the project; empty when it is neither.
	inline std::filesystem::path ResolveBridgePrefabTarget(const FunkeProject& project, const std::string& requested, std::string& outError) {
		std::filesystem::path path = Path::FromUtf8(requested);
		if (path.is_relative()) path = Path::FromUtf8(project.RootDirectory) / path;
		path = path.lexically_normal();
		if (path.extension() != ".prefab") {
			outError = "the path must end in .prefab: " + requested;
			return {};
		}
		const std::filesystem::path relative = path.lexically_relative(Path::FromUtf8(project.RootDirectory).lexically_normal());
		if (relative.empty() || *relative.begin() == "..") {
			outError = "the path must lie inside the project: " + requested;
			return {};
		}
		std::error_code ec;
		if (std::filesystem::exists(path, ec)) {
			outError = "a file already exists at " + Path::ToUtf8(relative.generic_u8string()) + "; pick another path";
			return {};
		}
		return path;
	}

	// The first free "<stem>.prefab", "<stem> (1).prefab", ... in directory.
	inline std::filesystem::path FreePrefabPath(const std::filesystem::path& directory, const std::string& stem) {
		std::filesystem::path path = directory / Path::FromUtf8(stem + ".prefab");
		std::error_code ec;
		for (int n = 1; std::filesystem::exists(path, ec) && n < 10000; ++n) {
			path = directory / Path::FromUtf8(stem + " (" + std::to_string(n) + ").prefab");
		}
		return path;
	}
}

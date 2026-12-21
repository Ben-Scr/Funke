#pragma once

#include "Project/ProjectTooling.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	struct FunkeProject;
}

// Rebuilds a project's stale package workspace without a manual `funke package build`: the editor on open, the
// Launcher before it starts the editor, and `funke run`. Never linked into shipped players.
namespace Funke::PackageAutoRebuild {

	struct Inspection {
		std::vector<std::string> Stale; // native or managed layers that need the workspace rebuilt, in load order
		// The last automatic rebuild for this engine binary and these sources failed; retrying would fail the same
		// way on every open, so it waits for a source or engine change or a manual build.
		bool Blocked = false;
		std::vector<std::string> LastErrors;
		std::string LogPath;
	};
	Inspection Inspect(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256);

	struct Result {
		bool Succeeded = false;
		std::vector<std::string> Rebuilt;
		std::vector<std::string> StillStale;
		std::vector<std::string> Errors; // first error lines, or why a successful build still does not load
		std::string LogPath;
		std::string Output;
		double Seconds = 0.0;
	};
	// Regenerates and builds the package workspace, then records the attempt for Inspect's Blocked.
	Result Rebuild(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256,
		const ProjectTooling::CreateProgressCallback& progress = {});
	// For callers that build through PrepareProjectPackages (Launcher): records that attempt the same way.
	void RecordAttempt(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256,
		bool succeeded, const std::string& output);

	// Packages with a C# layer and sources whose workspace assembly is missing or older than those sources.
	std::vector<std::string> FindStaleManagedPackages(const FunkeProject& project, const std::string& configuration);

	// Error lines of an MSBuild, dotnet or make log; lines naming Pkg.<packageName>. come first.
	std::vector<std::string> FirstErrorLines(std::string_view output, std::string_view packageName, std::size_t maxLines);

	std::filesystem::path GetRecordPath(const std::string& projectRootDir, const std::string& configuration);
	std::filesystem::path GetLogPath(const std::string& projectRootDir, const std::string& configuration);

	// A running editor, game or test keeps package libraries open, and the linker cannot replace them (LNK1104).
	// Libraries and symbol files under directory that cannot be opened for writing are renamed to
	// <name>.locked-<time>; the process keeps its copy. Returns the renamed files.
	std::vector<std::filesystem::path> MoveLockedFilesAside(const std::filesystem::path& directory);
	// Deletes earlier *.locked-* leftovers that no process holds any more; returns how many.
	std::size_t RemoveFreedLeftovers(const std::filesystem::path& directory);

} // namespace Funke::PackageAutoRebuild

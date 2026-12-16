#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	struct FunkeProject;
}

// `funke package build`: which project packages need their native layer rebuilt for a given Funke-Engine binary.
namespace Funke::Cli::PackageBuild {

	struct Entry {
		std::string Name;
		bool Stale = false;
		std::string Reason; // why no build loads; empty when up to date
	};

	// Listed packages (and dependencies) whose sources live in the project's Packages/ and that have a native layer,
	// in load order. The same set the editor rebuilds on open; engine packages build with the engine.
	std::vector<Entry> Plan(const FunkeProject& project, std::string_view configuration, std::string_view engineSha256);

	// Error lines of an MSBuild, dotnet or make log; lines naming Pkg.<packageName>. come first.
	std::vector<std::string> FirstErrorLines(std::string_view output, std::string_view packageName, std::size_t maxLines);

} // namespace Funke::Cli::PackageBuild

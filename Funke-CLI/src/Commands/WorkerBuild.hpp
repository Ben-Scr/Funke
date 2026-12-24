#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Exports a desktop game for another desktop system by handing the project to a Funke installation that runs there.
// The one implemented worker is a WSL distribution on Windows, which builds Linux games. Nothing is cross-compiled.
// Documentation: Github-Docs/Documentation/Editor/Building-and-Shipping.md (Linux games from Windows).
namespace Funke::Cli::WorkerBuild {

	struct Worker {
		std::string Distribution; // empty: the default WSL distribution
	};

	// "wsl" or "wsl:<distribution>"; anything else is refused by name in outError.
	std::optional<Worker> Parse(std::string_view spec, std::string& outError);

	struct Probe {
		std::string Os, Arch, Funke, Dotnet, Compiler;
	};
	// Reads the "key=value" lines of the worker script's probe step; other lines are ignored.
	Probe ParseProbe(std::string_view output);

	// Why this worker cannot build a Linux x64 game for this engine; empty when it can. `hostFunke` and the worker's
	// answer are `funke --version` lines.
	std::string BlockedReason(const Probe& probe, std::string_view hostFunke, bool acceptOtherEngine);

	struct ProjectFile {
		std::string RelativePath; // UTF-8, forward slashes
		std::string Sha256;
	};
	// Everything the worker needs, sorted by path: sources, not caches, build outputs or engine files it has itself.
	bool CollectProject(const std::filesystem::path& root, std::vector<ProjectFile>& outFiles, std::string& outError);
	// The format `sha256sum --check` reads.
	std::string FormatManifest(const std::vector<ProjectFile>& files);

	struct Request {
		Worker Target;
		std::string WorkerEngine; // folder on the worker; empty: ~/Funke
		std::filesystem::path ProjectRoot;
		std::string ProjectName;
		std::string ProfileName;
		std::string Configuration; // release, development, debug, or default for what the project and profile say
		std::filesystem::path OutputDirectory;
		std::string HostFunke;
		bool AcceptOtherEngine = false;
		bool Verify = false;
	};
	struct Result {
		bool Succeeded = false;
		bool Blocked = false;      // a missing or unsuitable worker, not a failed build
		std::string Message;       // the reason when it did not succeed
		std::filesystem::path Archive, Report;
	};
	Result Run(const Request& request);

} // namespace Funke::Cli::WorkerBuild

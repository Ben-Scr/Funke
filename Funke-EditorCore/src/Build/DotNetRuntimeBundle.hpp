#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace Funke::DotNetRuntimeBundle {
	struct Runtime {
		std::string Version;
		std::filesystem::path Root;
		std::filesystem::path FrameworkDirectory;
	};

	bool SelectRuntime(std::string_view installedRuntimes, std::string_view requiredVersion,
		Runtime& runtime, std::string& error);
	bool Stage(const Runtime& runtime, const std::filesystem::path& destination, std::string& error);
	bool StageInstalled(const std::filesystem::path& runtimeConfig,
		const std::filesystem::path& destination, std::string& error);

	struct TrimOptions {
		// Debug exports keep the debugger and dump support (mscordbi, mscordaccore, createdump).
		bool KeepDiagnostics = false;
	};

	struct TrimResult {
		uint64_t BytesBefore = 0;
		uint64_t BytesAfter = 0;
		size_t RootAssemblies = 0;
		bool FromCache = false;
	};

	// Replaces the staged framework (dotnetRoot/shared/Microsoft.NETCore.App/<version>) with one trimmed to what
	// the managed assemblies of the export reach. ILLink runs with TrimMode=partial: those assemblies stay whole and
	// only framework code nothing reaches is removed. workDirectory holds the generated publish project and a cache
	// keyed by the assemblies, so an unchanged game is not trimmed again. Needs the .NET SDK and its runtime pack
	// (NuGet, once); on failure the staged framework is left as it was.
	bool TrimFramework(const std::filesystem::path& contentDirectory, const std::filesystem::path& dotnetRoot,
		const std::filesystem::path& workDirectory, const TrimOptions& options, TrimResult& result, std::string& error);

	// A PE file with a CLI header, i.e. a .NET assembly rather than a native DLL.
	bool IsManagedAssembly(const std::filesystem::path& path);
	// .NET runtime identifier of the editor's own platform (win-x64, linux-arm64, osx-arm64, ...).
	std::string HostRuntimeIdentifier();
}

#pragma once

#include "Core/Export.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	struct FunkeProject;

	struct PackageManifest;
	struct PackageResolution;

	struct LoadedPackage {
		std::string Name;          // Without the "Pkg." prefix or ".Native" suffix, e.g. "Funke.Hello".
		std::string Version;       // From funke-package.lua; empty when the package shipped without one.
		std::string ModulePath;    // Absolute path to the loaded shared library.
		void*       ModuleHandle = nullptr; // HMODULE on Windows; void* dlopen handle on POSIX.
		uint32_t    OwnerId = 0;            // Tags this package's ComponentRegistry / entity-preset entries.
	};

	// A native package that was found but is not in GetLoaded(): its library did not load, FunkePackage_OnLoad
	// crashed, or it returned non-zero. Library failures are re-evaluated by every load pass; linked ones last
	// until a later load of the package succeeds.
	struct PackageLoadFailure {
		std::string Name;
		std::string Version;
		std::string Reason;
		bool Linked = false; // statically linked package layer (no library to load)
	};

	class FUNKE_API PackageHost {
	public:
		// Scan and load all packages reachable from the current executable.
		// Idempotent — calling twice is a no-op.
		static void LoadAll();

		static size_t LoadInstalled();

		// Main thread. Skip stale workspace DLLs and their dependents even when their engine ABI still matches.
		static void SetPendingRebuild(const std::vector<std::string>& names);

		// Unload all packages in reverse order. Safe to call even if LoadAll() never ran.
		static void UnloadAll();

		// Packages whose FunkePackage_OnLoad succeeded (or that have none).
		static const std::vector<LoadedPackage>& GetLoaded();

		// True only once the package initialized: a non-zero FunkePackage_OnLoad unloads it again.
		static bool IsPackageLoaded(const std::string& packageName);

		static const std::vector<PackageLoadFailure>& GetLoadFailures();
		static const PackageLoadFailure* FindLoadFailure(const std::string& packageName);

		// Active project's source packages under <project>/Packages/ with no native build loadable by this engine
		// (never built, or built against another Funke-Engine binary). Rebuilding the package workspace fixes them.
		static std::vector<std::string> FindStaleProjectNativePackages();
	};

	namespace PackageHostDetail {
		FUNKE_API void* LoadNativeModule(const std::filesystem::path& path);
		FUNKE_API void UnloadNativeModule(void* module);
		FUNKE_API std::filesystem::path GetNativePackageAbiMetadataPath(
			const std::filesystem::path& packageLibrary);
		// Reads only the PE/ELF/Mach-O header. Empty when it matches this process or names no known format (the OS
		// loader decides those); otherwise why the binary can never load here.
		FUNKE_API std::string DescribeNativeLibraryArchitectureMismatch(const std::filesystem::path& library);
		// The loaded Funke-Engine library whose SHA-256 engine_cpp sidecars must name (GetModuleFileName on Windows,
		// dladdr on Linux/macOS). Empty on platforms that link packages statically.
		FUNKE_API std::filesystem::path GetRunningEngineLibraryPath(std::string* outSha256 = nullptr,
			std::string* outError = nullptr);
		// Architecture first, then the .funkeabi sidecar; nothing from the library runs.
		FUNKE_API bool ValidateNativePackageCompatibility(
			const std::filesystem::path& packageLibrary,
			std::string_view runningEngineSha256,
			std::string& outReason);
		FUNKE_API void AppendProjectNativeCandidates(const FunkeProject& project,
			std::string_view configuration,
			std::vector<std::filesystem::path>& outCandidates);
		FUNKE_API void AppendProjectNativeCandidates(const FunkeProject& project,
			std::string_view configuration,
			const std::vector<std::string>& packageNames,
			std::vector<std::filesystem::path>& outCandidates);

		// Manifests under <engine root>/packages/ and <project>/Packages/; unreadable ones are logged and skipped.
		FUNKE_API std::vector<PackageManifest> DiscoverPackageManifests(const FunkeProject& project);
		FUNKE_API std::vector<PackageManifest> DiscoverPackageManifests(const FunkeProject& project,
			const std::filesystem::path& enginePackagesRoot);
		// Native load order: resolved packages dependencies-first, then listed packages that have no manifest
		// (shipped games stage only the DLLs) in project.json order. Blocked packages are left out.
		FUNKE_API std::vector<std::string> BuildNativeLoadOrder(const PackageResolution& resolution,
			const std::vector<std::string>& requested, const std::vector<PackageManifest>& manifests);
		// Where a shipped game keeps its native packages: <exe dir>/Packages, preceded inside a macOS app bundle
		// (<Name>.app/Contents/MacOS) by Contents/Resources/Packages, where the macOS export puts them.
		FUNKE_API std::vector<std::filesystem::path> GetShippedPackageDirectories(
			const std::filesystem::path& executableDir);
		// Resolved packages with sources (project or engine packages the project workspace builds) whose native layer
		// has no build this engine loads, or whose workspace build is older than its sources. An empty
		// runningEngineSha256 skips the engine identity check.
		FUNKE_API std::vector<std::string> FindStaleProjectNativePackages(const FunkeProject& project,
			std::string_view configuration, std::string_view runningEngineSha256);
		// Touched by every successful workspace build, so sources that a build left unchanged on disk stay current.
		FUNKE_API std::filesystem::path GetProjectPackageBuildStampPath(const std::string& projectRootDir,
			std::string_view configuration);
		// Newest native (C/C++, manifest) or managed (C#, MSBuild, manifest) input under a package folder, skipping
		// bin/, obj/, tests/, examples/ and dot folders; file_time_type::min() when there is none.
		FUNKE_API std::filesystem::file_time_type GetNewestPackageSourceTime(const std::filesystem::path& packageDir,
			bool managed);
	}

}

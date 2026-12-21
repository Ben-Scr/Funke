#include <doctest/doctest.h>

#include "Core/PackageHost.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/PackageAutoRebuild.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// The editor, Launcher and `funke run` rebuild stale package workspaces on their own (EDT-058).
using namespace Funke;

namespace {
	using namespace std::chrono_literals;

	struct TempProject {
		std::filesystem::path Root;
		FunkeProject Project;

		TempProject() {
			Root = std::filesystem::temp_directory_path()
				/ ("funke-auto-rebuild-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "Packages");
			Project.RootDirectory = Root.string();
			Project.PackagesDirectory = (Root / "Packages").string();
			WriteManifest("Game.Tools", "native = { sources = { \"src/**.cpp\" } }");
			WriteSource("Game.Tools", "src/Tools.cpp");
			Project.Packages = { "Game.Tools" };
		}
		~TempProject() {
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}

		void WriteManifest(const std::string& name, const std::string& layers) const {
			std::filesystem::create_directories(Root / "Packages" / name);
			std::ofstream(Root / "Packages" / name / "funke-package.lua", std::ios::binary)
				<< "return { name = \"" << name << "\", version = \"1.0.0\", layers = { " << layers << " } }\n";
		}

		std::filesystem::path WriteSource(const std::string& name, const std::string& relative) const {
			const std::filesystem::path path = Root / "Packages" / name / relative;
			std::filesystem::create_directories(path.parent_path());
			std::ofstream(path, std::ios::binary) << "// source\n";
			return path;
		}

		std::filesystem::path BuildToolsAgainst(char engineHashDigit) const {
			const std::filesystem::path library = FunkeProject::GetProjectNativePackageLibraryPath(Project.RootDirectory, "Game.Tools", "Release");
			std::filesystem::create_directories(library.parent_path());
			std::ofstream(library, std::ios::binary).put('\0');
			std::ofstream(PackageHostDetail::GetNativePackageAbiMetadataPath(library), std::ios::binary)
				<< "schema=1\nboundary=engine_cpp\nengine_sha256=" << std::string(64, engineHashDigit) << "\n";
			return library;
		}
	};

	void SetAge(const std::filesystem::path& path, std::chrono::seconds age) {
		std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - age);
	}

	const std::string k_EngineA(64, 'a');
	const std::string k_EngineB(64, 'b');
}

TEST_CASE("Package auto rebuild does nothing while the build matches the engine and is newer than its sources") {
	TempProject temp;
	SetAge(temp.Root / "Packages/Game.Tools/funke-package.lua", 120s);
	SetAge(temp.Root / "Packages/Game.Tools/src/Tools.cpp", 120s);
	temp.BuildToolsAgainst('a');

	const auto inspection = PackageAutoRebuild::Inspect(temp.Project, "Release", k_EngineA);
	CHECK(inspection.Stale.empty());
	CHECK_FALSE(inspection.Blocked);
}

TEST_CASE("Package auto rebuild sees an engine rebuild and edited sources") {
	TempProject temp;
	const auto source = temp.Root / "Packages/Game.Tools/src/Tools.cpp";
	SetAge(temp.Root / "Packages/Game.Tools/funke-package.lua", 120s);
	SetAge(source, 120s);
	const auto library = temp.BuildToolsAgainst('a');
	SetAge(library, 60s);

	CHECK(PackageAutoRebuild::Inspect(temp.Project, "Release", k_EngineB).Stale == std::vector<std::string>{ "Game.Tools" });

	// A source edited after the build makes the loadable build stale too.
	SetAge(source, 10s);
	CHECK(PackageHostDetail::FindStaleProjectNativePackages(temp.Project, "Release", k_EngineA) == std::vector<std::string>{ "Game.Tools" });

	// MSBuild leaves an unaffected output alone; the build stamp then marks the sources as built.
	const auto stamp = PackageHostDetail::GetProjectPackageBuildStampPath(temp.Project.RootDirectory, "Release");
	std::ofstream(stamp, std::ios::binary) << "built\n";
	CHECK(PackageHostDetail::FindStaleProjectNativePackages(temp.Project, "Release", k_EngineA).empty());

	// Files outside the package's inputs (docs, tests) never count.
	temp.WriteSource("Game.Tools", "README.md");
	temp.WriteSource("Game.Tools", "tests/ToolsTests.cpp");
	CHECK(PackageHostDetail::FindStaleProjectNativePackages(temp.Project, "Release", k_EngineA).empty());
}

TEST_CASE("Package auto rebuild does not retry a failed rebuild until the engine or sources change") {
	TempProject temp;
	temp.BuildToolsAgainst('a');
	PackageAutoRebuild::RecordAttempt(temp.Project, "Release", k_EngineB, false,
		"C:\\p\\Tools.cpp(9,4): error C2065: 'x': undeclared identifier [C:\\p\\Pkg.Game.Tools.Native.vcxproj]\n");

	const auto blocked = PackageAutoRebuild::Inspect(temp.Project, "Release", k_EngineB);
	CHECK(blocked.Stale == std::vector<std::string>{ "Game.Tools" });
	CHECK(blocked.Blocked);
	REQUIRE(blocked.LastErrors.size() == 1);
	CHECK(blocked.LastErrors[0].find("C2065") != std::string::npos);
	CHECK(std::filesystem::exists(PackageAutoRebuild::GetLogPath(temp.Project.RootDirectory, "Release")));

	// Another engine binary is a new attempt.
	CHECK_FALSE(PackageAutoRebuild::Inspect(temp.Project, "Release", std::string(64, 'c')).Blocked);

	// So is an edited source.
	std::filesystem::last_write_time(temp.WriteSource("Game.Tools", "src/Tools.cpp"), std::filesystem::file_time_type::clock::now() + 5s);
	CHECK_FALSE(PackageAutoRebuild::Inspect(temp.Project, "Release", k_EngineB).Blocked);

	// A build that succeeded but still does not load counts as failed for that engine.
	PackageAutoRebuild::RecordAttempt(temp.Project, "Release", k_EngineB, true, {});
	CHECK(PackageAutoRebuild::Inspect(temp.Project, "Release", k_EngineB).Blocked);

	// A build that loads clears it.
	std::filesystem::last_write_time(temp.BuildToolsAgainst('b'), std::filesystem::file_time_type::clock::now() + 10s);
	PackageAutoRebuild::RecordAttempt(temp.Project, "Release", k_EngineB, true, {});
	const auto rebuilt = PackageAutoRebuild::Inspect(temp.Project, "Release", k_EngineB);
	CHECK(rebuilt.Stale.empty());
	CHECK_FALSE(rebuilt.Blocked);
}

TEST_CASE("Package auto rebuild finds C# packages whose assembly is missing or older than its sources") {
	TempProject temp;
	temp.WriteManifest("Game.Scripts", "csharp = { sources = { \"Source/**.cs\" } }");
	const auto source = temp.WriteSource("Game.Scripts", "Source/Scripts.cs");
	SetAge(temp.Root / "Packages/Game.Scripts/funke-package.lua", 120s);
	SetAge(source, 120s);
	temp.Project.Packages = { "Game.Scripts" };

	CHECK(PackageAutoRebuild::FindStaleManagedPackages(temp.Project, "Release") == std::vector<std::string>{ "Game.Scripts" });

	const std::filesystem::path assembly = std::filesystem::path(
		FunkeProject::GetProjectPackageOutputDirectory(temp.Project.RootDirectory, "Pkg.Game.Scripts", "Release")) / "Pkg.Game.Scripts.dll";
	std::filesystem::create_directories(assembly.parent_path());
	std::ofstream(assembly, std::ios::binary).put('\0');
	CHECK(PackageAutoRebuild::FindStaleManagedPackages(temp.Project, "Release").empty());

	SetAge(assembly, 60s);
	SetAge(source, 10s);
	CHECK(PackageAutoRebuild::FindStaleManagedPackages(temp.Project, "Release") == std::vector<std::string>{ "Game.Scripts" });
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Package auto rebuild moves a library another process holds aside and deletes it once free") {
	TempProject temp;
	const std::filesystem::path directory = temp.Root / "bin" / "Pkg.Game.Tools.Native";
	std::filesystem::create_directories(directory);
	wchar_t systemDirectory[MAX_PATH]{};
	REQUIRE(::GetSystemDirectoryW(systemDirectory, MAX_PATH) > 0);
	const std::filesystem::path library = directory / "Pkg.Game.Tools.Native.dll";
	std::filesystem::copy_file(std::filesystem::path(systemDirectory) / "version.dll", library);
	const std::filesystem::path idle = directory / "Pkg.Game.Other.Native.dll";
	std::filesystem::copy_file(library, idle);

	const HMODULE module = ::LoadLibraryExW(library.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	REQUIRE(module != nullptr);
	const auto moved = PackageAutoRebuild::MoveLockedFilesAside(directory);
	REQUIRE(moved.size() == 1);
	CHECK(moved[0].filename().string().rfind("Pkg.Game.Tools.Native.dll.locked-", 0) == 0);
	CHECK_FALSE(std::filesystem::exists(library));
	CHECK(std::filesystem::exists(idle)); // free files stay where the linker overwrites them

	// Still mapped: the leftover stays; once released, the next build deletes it.
	CHECK(PackageAutoRebuild::RemoveFreedLeftovers(directory) == 0);
	::FreeLibrary(module);
	CHECK(PackageAutoRebuild::RemoveFreedLeftovers(directory) == 1);
	CHECK_FALSE(std::filesystem::exists(moved[0]));
	CHECK(PackageAutoRebuild::MoveLockedFilesAside(directory).empty());
}
#endif

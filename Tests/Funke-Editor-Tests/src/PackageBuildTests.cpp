#include <doctest/doctest.h>
#include "../../../Funke-CLI/src/Commands/PackageBuild.hpp"

#include "Core/PackageHost.hpp"
#include "Project/FunkeProject.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>

// `funke package build` rebuilds exactly the project packages the editor would rebuild on open.
using namespace Funke;

namespace {
	struct TempProject {
		std::filesystem::path Root;
		FunkeProject Project;

		TempProject() {
			Root = std::filesystem::temp_directory_path()
				/ ("funke-package-build-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "Packages");
			Project.RootDirectory = Root.string();
			Project.PackagesDirectory = (Root / "Packages").string();
			WriteManifest("Game.Tools", "native = { sources = { \"src/**.cpp\" } }");
			WriteManifest("Game.Scripts", "csharp = { sources = { \"csharp/**.cs\" } }");
			WriteManifest("Game.Unlisted", "native = { sources = { \"src/**.cpp\" } }");
			Project.Packages = { "Game.Tools", "Game.Scripts" };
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

		void BuildToolsAgainst(char engineHashDigit) const {
			const std::filesystem::path library = FunkeProject::GetProjectNativePackageLibraryPath(Project.RootDirectory, "Game.Tools", "Release");
			std::filesystem::create_directories(library.parent_path());
			std::ofstream(library, std::ios::binary).put('\0');
			std::ofstream(PackageHostDetail::GetNativePackageAbiMetadataPath(library), std::ios::binary)
				<< "schema=1\nboundary=engine_cpp\nengine_sha256=" << std::string(64, engineHashDigit) << "\n";
		}
	};
}

TEST_CASE("funke package build plans listed native packages and C# packages without an assembly") {
	TempProject temp;
	const auto plan = Cli::PackageBuild::Plan(temp.Project, "Release", std::string(64, 'a'));
	REQUIRE(plan.size() == 2);
	CHECK(plan[0].Name == "Game.Tools");
	CHECK(plan[0].Stale);
	CHECK(plan[0].Reason.find("no native Release build") != std::string::npos);
	CHECK(plan[1].Name == "Game.Scripts");
	CHECK(plan[1].Stale);
	CHECK(plan[1].Reason.find("C# assembly") != std::string::npos);
}

TEST_CASE("funke package build sees a package built against another engine binary as stale") {
	TempProject temp;
	temp.BuildToolsAgainst('a');

	temp.Project.Packages = { "Game.Tools" };
	const auto current = Cli::PackageBuild::Plan(temp.Project, "Release", std::string(64, 'a'));
	REQUIRE(current.size() == 1);
	CHECK_FALSE(current[0].Stale);
	CHECK(current[0].Reason.empty());

	const auto rebuiltEngine = Cli::PackageBuild::Plan(temp.Project, "Release", std::string(64, 'b'));
	REQUIRE(rebuiltEngine.size() == 1);
	CHECK(rebuiltEngine[0].Stale);
	CHECK(rebuiltEngine[0].Reason.find("different Funke-Engine") != std::string::npos);

	// Another configuration has its own build.
	CHECK(Cli::PackageBuild::Plan(temp.Project, "Debug", std::string(64, 'a'))[0].Stale);
}

TEST_CASE("funke package build plans nothing for a project without packages") {
	TempProject temp;
	temp.Project.Packages.clear();
	CHECK(Cli::PackageBuild::Plan(temp.Project, "Release", std::string(64, 'a')).empty());
}

TEST_CASE("funke package build puts the package's own build errors first") {
	const std::string log =
		"  Pkg.Game.Other.Native.vcxproj -> C:\\p\\Pkg.Game.Other.Native.dll\r\n"
		"C:\\p\\Other.cpp(3,1): error C2059: syntax error [C:\\p\\Pkg.Game.Other.Native.vcxproj]\r\n"
		"C:\\p\\Tools.cpp(9,4): error C2065: 'x': undeclared identifier [C:\\p\\Pkg.Game.Tools.Native.vcxproj]\r\n"
		"C:\\p\\Tools.cpp(9,4): error C2065: 'x': undeclared identifier [C:\\p\\Pkg.Game.Tools.Native.vcxproj]\r\n"
		"    0 Warning(s)\r\n"
		"    2 Error(s)\r\n"
		"LINK : fatal error LNK1104: cannot open file 'Pkg.Game.Tools.Native.dll' [C:\\p\\Pkg.Game.Tools.Native.vcxproj]\n";

	const auto tools = Cli::PackageBuild::FirstErrorLines(log, "Game.Tools", 8);
	REQUIRE(tools.size() == 3);
	CHECK(tools[0].find("C2065") != std::string::npos);
	CHECK(tools[1].find("LNK1104") != std::string::npos);
	CHECK(tools[2].find("C2059") != std::string::npos);
	CHECK(tools[0].back() != '\r');

	CHECK(Cli::PackageBuild::FirstErrorLines(log, "Game.Tools", 1).size() == 1);
	CHECK(Cli::PackageBuild::FirstErrorLines("Build succeeded.\n    0 Error(s)\n", "Game.Tools", 8).empty());
}

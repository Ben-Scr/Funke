#include <doctest/doctest.h>

#include "Project/FunkeProject.hpp"
#include "Project/PackageAssemblyCopies.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

// A package rebuild with an unchanged public API must still replace the Pkg.*.dll the game loads from bin/<config>.
using namespace Funke;

namespace {
	struct TempGame {
		std::filesystem::path Root;
		std::filesystem::path Bin;

		TempGame() {
			Root = std::filesystem::temp_directory_path()
				/ ("funke-package-copies-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			Bin = Root / "bin" / "Release";
			std::filesystem::create_directories(Bin);
		}
		~TempGame() {
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}

		std::filesystem::path BuildOutput(const std::string& target, const std::string& file, const std::string& content) const {
			const std::filesystem::path directory = FunkeProject::GetProjectPackageOutputDirectory(Root.string(), target, "Release");
			REQUIRE_FALSE(directory.empty());
			std::filesystem::create_directories(directory);
			std::ofstream(directory / file, std::ios::binary) << content;
			return directory / file;
		}

		std::filesystem::path Write(const std::string& file, const std::string& content) const {
			std::ofstream(Bin / file, std::ios::binary) << content;
			return Bin / file;
		}
	};

	std::string ReadAll(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
	}
}

TEST_CASE("Package assembly copies beside the game assembly are refreshed when the package build differs") {
	TempGame game;
	// Same size and an older write time: an internal-only rebuild of the package (identical reference assembly).
	const auto rebuilt = game.BuildOutput("Pkg.Game.Ui.CSharp", "Pkg.Game.Ui.CSharp.dll", "new code");
	const auto rebuiltPdb = game.BuildOutput("Pkg.Game.Ui.CSharp", "Pkg.Game.Ui.CSharp.pdb", "newer symbols");
	// Written a while ago, so a refreshed copy that does not take over the write time is always noticed.
	for (const auto& path : { rebuilt, rebuiltPdb })
		std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) - std::chrono::minutes(2));
	const auto staleCopy = game.Write("Pkg.Game.Ui.CSharp.dll", "old code");
	const auto stalePdb = game.Write("Pkg.Game.Ui.CSharp.pdb", "old symbols");
	std::filesystem::last_write_time(staleCopy, std::filesystem::last_write_time(rebuilt) - std::chrono::minutes(4));

	// Up to date: copied the way MSBuild and the compiler copy (write time kept).
	const auto current = game.BuildOutput("Pkg.Game.Tween.CSharp", "Pkg.Game.Tween.CSharp.dll", "tween");
	std::filesystem::copy_file(current, game.Bin / "Pkg.Game.Tween.CSharp.dll");
	std::filesystem::last_write_time(game.Bin / "Pkg.Game.Tween.CSharp.dll", std::filesystem::last_write_time(current));
	// No package build output (prebuilt or removed package) and not a package: both left alone.
	game.Write("Pkg.Game.Prebuilt.CSharp.dll", "prebuilt");
	game.Write("Game.dll", "game");
	game.BuildOutput("Game", "Game.dll", "not a package");

	const auto stale = PackageAssemblyCopies::FindStale(game.Root.string(), game.Bin, "Release");
	REQUIRE(stale.size() == 2);
	CHECK(stale[0].Destination == staleCopy);
	CHECK(stale[0].Source == rebuilt);
	CHECK(stale[1].Destination == stalePdb);
	CHECK(stale[1].Source == rebuiltPdb);
	CHECK(PackageAssemblyCopies::FindStale(game.Root.string(), game.Bin, "Debug").empty());

	std::string error;
	CHECK(PackageAssemblyCopies::Refresh(game.Root.string(), game.Bin, "Release", &error).empty());
	CHECK(error.empty());
	CHECK(ReadAll(staleCopy) == "new code");
	CHECK(ReadAll(stalePdb) == "newer symbols");
	CHECK(ReadAll(game.Bin / "Pkg.Game.Prebuilt.CSharp.dll") == "prebuilt");
	CHECK(ReadAll(game.Bin / "Game.dll") == "game");
	// The refreshed copy keeps the build's write time, so the next check finds nothing.
	CHECK(PackageAssemblyCopies::FindStale(game.Root.string(), game.Bin, "Release").empty());
}

TEST_CASE("A package build older than its copy still replaces it") {
	TempGame game;
	const auto built = game.BuildOutput("Pkg.Game.Ui.CSharp", "Pkg.Game.Ui.CSharp.dll", "restored build");
	const auto copy = game.Write("Pkg.Game.Ui.CSharp.dll", "later build");
	std::filesystem::last_write_time(built, std::filesystem::last_write_time(copy) - std::chrono::hours(1));

	REQUIRE(PackageAssemblyCopies::FindStale(game.Root.string(), game.Bin, "Release").size() == 1);
	CHECK(PackageAssemblyCopies::Refresh(game.Root.string(), game.Bin, "Release").empty());
	CHECK(ReadAll(copy) == "restored build");
}

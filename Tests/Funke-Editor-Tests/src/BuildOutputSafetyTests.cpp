#include <doctest/doctest.h>

#include "Project/BuildOutputSafety.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>

using namespace Funke::BuildOutputSafety;

TEST_CASE("Game exports omit native script sources and their metadata") {
	for (const auto* path : {"Scripts/Player.cpp", "Mover.CXX.meta", "Player.hpp", "Util.inl", "Source.c", "Actor.cc"})
		CHECK(IsNativeScriptInput(path));
	for (const auto* path : {"Player.scene", "Map.png.meta", "Source.cpp.png", "Actors.prefab"})
		CHECK_FALSE(IsNativeScriptInput(path));
}

TEST_CASE("Game exports omit C# sources and their metadata") {
	for (const auto* path : {"Scripts/Player.cs", "Mover.CS.meta", "Assets/UI/Menu.cs"})
		CHECK(IsManagedScriptSource(path));
	for (const auto* path : {"Player.scene", "Map.png.meta", "Game.csproj", "Notes.cs.txt", "Level.bolt"})
		CHECK_FALSE(IsManagedScriptSource(path));
}

TEST_CASE("Game exports keep the runtime ScriptCore instead of the authoring copy") {
	for (const bool debugSymbols : { false, true }) {
		CHECK_FALSE(ShouldStageUserAssemblyArtifact("bin/Dist/Funke-ScriptCore.dll", debugSymbols));
		CHECK_FALSE(ShouldStageUserAssemblyArtifact("Funke-ScriptCore.pdb", debugSymbols));
		CHECK_FALSE(ShouldStageUserAssemblyArtifact("Funke-ScriptCore.deps.json", debugSymbols));
		CHECK_FALSE(ShouldStageUserAssemblyArtifact("Funke-ScriptCore.runtimeconfig.json", debugSymbols));
		CHECK(ShouldStageUserAssemblyArtifact("Game.dll", debugSymbols));
		CHECK(ShouldStageUserAssemblyArtifact("Pkg.Game.Tools.dll", debugSymbols));
		CHECK(ShouldStageUserAssemblyArtifact("Game.deps.json", debugSymbols));
		CHECK(ShouldStageUserAssemblyArtifact("Game.runtimeconfig.json", debugSymbols));
		CHECK(ShouldStageUserAssemblyArtifact("Game.pdb", debugSymbols) == debugSymbols);
		CHECK_FALSE(ShouldStageUserAssemblyArtifact("Game.dll.defines", debugSymbols));
	}
}

namespace {
	struct ScopedBuildOutputDirectory {
		std::filesystem::path Root;

		ScopedBuildOutputDirectory() {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = std::filesystem::temp_directory_path()
				/ ("FunkeBuildOutputSafety_" + std::to_string(suffix));
			std::filesystem::create_directories(Root / "Assets");
		}

		~ScopedBuildOutputDirectory() {
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}
	};
}

TEST_CASE("Build output accepts the default project Builds directory") {
	ScopedBuildOutputDirectory directory;
	const auto result = ValidateOutputPath(
		directory.Root,
		directory.Root / "Assets",
		directory.Root / "Builds" / "Windows");

	CHECK(result.IsValid());
	CHECK(result.Error == OutputPathError::None);
	CHECK(result.CanonicalOutput.is_absolute());
}

TEST_CASE("Build output rejects the project root after normalization") {
	ScopedBuildOutputDirectory directory;

	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", directory.Root).Error
		== OutputPathError::ProjectRoot);
	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets",
		directory.Root / "Builds" / "..").Error == OutputPathError::ProjectRoot);
}

TEST_CASE("Build output rejects project ancestors and source directories") {
	ScopedBuildOutputDirectory directory;

	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets",
		directory.Root.parent_path()).Error == OutputPathError::ContainsProject);
	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets",
		directory.Root / "Source").Error == OutputPathError::ProjectDirectory);
	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets",
		directory.Root / "NativeScripts" / "Build").Error == OutputPathError::ProjectDirectory);
}

TEST_CASE("Build output rejects a filesystem root") {
	ScopedBuildOutputDirectory directory;
	const auto filesystemRoot = directory.Root.root_path();

	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", filesystemRoot).Error
		== OutputPathError::FilesystemRoot);
}

TEST_CASE("Build output only replaces empty or Funke-owned directories") {
	ScopedBuildOutputDirectory directory;
	const auto output = directory.Root / "Builds" / "Windows";
	std::filesystem::create_directories(output);
	std::ofstream(output / "unrelated.txt") << "keep";

	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", output).Error
		== OutputPathError::UnownedExistingDirectory);
	std::ofstream(output / std::string(OwnershipMarkerFilename)) << "Funke build output";
	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", output).IsValid());
}

TEST_CASE("Build output accepts the ownership marker from before the Funke rename") {
	ScopedBuildOutputDirectory directory;
	const auto output = directory.Root / "Builds" / "Android";
	std::filesystem::create_directories(output);
	std::ofstream(output / "Marble_Run.apk") << "apk";

	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", output).Error
		== OutputPathError::UnownedExistingDirectory);
	std::ofstream(output / std::string(LegacyOwnershipMarkerFilename)) << "Index build output";
	CHECK(ValidateExistingOutput(output) == OutputPathError::None);
	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", output).IsValid());
}

TEST_CASE("Build output recognizes pre-marker Index builds") {
	ScopedBuildOutputDirectory directory;
	const auto output = directory.Root / "Builds" / "Windows";
	std::filesystem::create_directories(output / "Assets");
	std::ofstream(output / "project.json") << "{}";
	std::ofstream(output / "Index-Engine.dll") << "binary";

	CHECK(LooksLikeLegacyFunkeBuildOutput(output));
}

TEST_CASE("Build output recognizes pre-marker Funke builds") {
	ScopedBuildOutputDirectory directory;
	const auto output = directory.Root / "Builds" / "Windows";
	std::filesystem::create_directories(output / "Assets");
	std::ofstream(output / "project.json") << "{}";
	std::ofstream(output / "Funke-Engine.dll") << "binary";

	CHECK(LooksLikeLegacyFunkeBuildOutput(output));
	CHECK(ValidateOutputPath(directory.Root, directory.Root / "Assets", output).IsValid());
}

TEST_CASE("Build path segments reject traversal and platform separators") {
	CHECK(IsSafePathSegment("My Game"));
	CHECK(IsSafePathSegment("Pkg.Example"));
	CHECK_FALSE(IsSafePathSegment(".."));
	CHECK_FALSE(IsSafePathSegment("../escape"));
	CHECK_FALSE(IsSafePathSegment("..\\escape"));
	CHECK_FALSE(IsSafePathSegment("C:escape"));
#ifdef FNK_PLATFORM_WINDOWS
	CHECK_FALSE(IsSafePathSegment("CON"));
	CHECK_FALSE(IsSafePathSegment("nul.txt"));
	CHECK_FALSE(IsSafePathSegment("COM1"));
	CHECK_FALSE(IsSafePathSegment("Lpt9.log"));
#endif
}

TEST_CASE("Build relative paths reject destination escapes") {
	CHECK(IsSafeRelativePath(std::filesystem::path("Textures") / "player.png"));
	CHECK_FALSE(IsSafeRelativePath({}));
	CHECK_FALSE(IsSafeRelativePath("../outside.txt"));
	CHECK_FALSE(IsSafeRelativePath(std::filesystem::path("nested") / ".." / "outside.txt"));
	CHECK_FALSE(IsSafeRelativePath(std::filesystem::temp_directory_path() / "outside.txt"));
}

TEST_CASE("Build artifacts resolve only from the first complete candidate") {
	ScopedBuildOutputDirectory directory;
	const auto incomplete = directory.Root / "incomplete";
	const auto complete = directory.Root / "complete";
	std::filesystem::create_directories(incomplete);
	std::filesystem::create_directories(complete);
	std::ofstream(incomplete / "runtime.exe") << "runtime";
	std::ofstream(complete / "runtime.exe") << "runtime";
	std::ofstream(complete / "engine.dll") << "engine";

	CHECK_FALSE(ContainsRequiredFiles(incomplete, { "runtime.exe", "engine.dll" }));
	CHECK(ContainsRequiredFiles(complete, { "runtime.exe", "engine.dll" }));
	CHECK(FindFirstCompleteArtifactDirectory({ incomplete, complete },
		{ "runtime.exe", "engine.dll" }) == complete);
}

TEST_CASE("Native package artifact lookup requires compatibility metadata") {
	ScopedBuildOutputDirectory directory;
	const auto stalePrebuilt = directory.Root / "prebuilt";
	const auto rebuilt = directory.Root / "rebuilt";
	std::filesystem::create_directories(stalePrebuilt);
	std::filesystem::create_directories(rebuilt);
	std::ofstream(stalePrebuilt / "Pkg.Game.Tools.Native.dll") << "stale";
	std::ofstream(rebuilt / "Pkg.Game.Tools.Native.dll") << "rebuilt";
	std::ofstream(rebuilt / "Pkg.Game.Tools.Native.dll.funkeabi") << "schema=1";

	CHECK(FindFirstCompleteArtifactDirectory({ stalePrebuilt, rebuilt },
		{ "Pkg.Game.Tools.Native.dll", "Pkg.Game.Tools.Native.dll.funkeabi" }) == rebuilt);
}

TEST_CASE("Build artifact lookup fails closed for unsafe relative requirements") {
	ScopedBuildOutputDirectory directory;
	std::ofstream(directory.Root.parent_path() / "outside.dll") << "outside";

	CHECK_FALSE(ContainsRequiredFiles(directory.Root, { "../outside.dll" }));
	CHECK(FindFirstCompleteArtifactDirectory({ directory.Root },
		{ "../outside.dll" }).empty());
}

TEST_CASE("Release game exports do not require the profiler runtime library") {
	CHECK(IsProfilerRuntimeLibraryRequired(true, RuntimePayloadKind::Workspace));
	CHECK(IsProfilerRuntimeLibraryRequired(true, RuntimePayloadKind::BundledDevelopment));
	CHECK_FALSE(IsProfilerRuntimeLibraryRequired(true, RuntimePayloadKind::BundledDist));
	CHECK_FALSE(IsProfilerRuntimeLibraryRequired(false, RuntimePayloadKind::Workspace));
	CHECK_FALSE(IsProfilerRuntimeLibraryRequired(false, RuntimePayloadKind::BundledDevelopment));
	CHECK_FALSE(IsProfilerRuntimeLibraryRequired(false, RuntimePayloadKind::BundledDist));
}

TEST_CASE("Build input fingerprints detect source-tree changes") {
	ScopedBuildOutputDirectory directory;
	std::ofstream(directory.Root / "Assets" / "player.cs") << "first";
	const DirectoryFingerprint before = CaptureDirectoryFingerprint(directory.Root / "Assets");
	REQUIRE(before.Succeeded());

	std::ofstream(directory.Root / "Assets" / "enemy.cs") << "second";
	const DirectoryFingerprint after = CaptureDirectoryFingerprint(directory.Root / "Assets");
	REQUIRE(after.Succeeded());
	CHECK_FALSE(before == after);
	CHECK(after.Entries.size() == before.Entries.size() + 1);
}

TEST_CASE("Build input changes name the files") {
	DirectoryFingerprint before;
	before.Entries = { { "kept.png", 1 }, { "edited.png", 1 }, { "old.cs", 1 } };
	DirectoryFingerprint after;
	after.Entries = { { "kept.png", 1 }, { "edited.png", 2 }, { "new.cs", 1 } };
	CHECK(DescribeDirectoryChanges(before, before).empty());
	CHECK(DescribeDirectoryChanges(before, after) == "edited.png (changed), new.cs (added), old.cs (removed)");
	CHECK(DescribeDirectoryChanges(before, after, 1) == "edited.png (changed) and 2 more");
	after.Error = "disk unavailable";
	CHECK(DescribeDirectoryChanges(before, after) == "disk unavailable");
}

TEST_CASE("Build output rejects the Assets tree after normalization") {
	ScopedBuildOutputDirectory directory;
	const auto assets = directory.Root / "Assets";

	CHECK(ValidateOutputPath(directory.Root, assets, assets).Error
		== OutputPathError::AssetsDirectory);
	CHECK(ValidateOutputPath(directory.Root, assets, assets / "Build").Error
		== OutputPathError::AssetsDirectory);
	CHECK(ValidateOutputPath(directory.Root, assets,
		directory.Root / "Builds" / ".." / "Assets" / "Nested").Error
		== OutputPathError::AssetsDirectory);
	CHECK(ValidateOutputPath(directory.Root, assets, directory.Root / "AssetsBackup").Error
		== OutputPathError::ProjectDirectory);
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Build output comparison is case-insensitive on Windows") {
	ScopedBuildOutputDirectory directory;
	const auto assets = directory.Root / "Assets";
	const auto lowerCaseAssets = directory.Root / "assets" / "Build";

	CHECK(ValidateOutputPath(directory.Root, assets, lowerCaseAssets).Error
		== OutputPathError::AssetsDirectory);
}
#endif

TEST_CASE("Build output keeps Unicode filenames and rejects protected directories") {
	ScopedBuildOutputDirectory directory;
	const auto name = Funke::Path::FromUtf8("\xe7\x8c\xab");
	for (int mask = 1; mask <= 7; ++mask) {
		const auto root = directory.Root / std::to_string(mask) / ((mask & 1) ? name : std::filesystem::path("project"));
		const auto assets = root / "Assets";
		const auto output = root / "Builds" / ((mask & 2) ? name : std::filesystem::path("player"));
		const auto file = (mask & 4) ? name : std::filesystem::path("image");
		std::filesystem::create_directories(assets / file);
		std::ofstream(assets / file / "icon.png") << "data";
		const auto snapshot = CaptureDirectoryFingerprint(assets);
		REQUIRE(snapshot.Succeeded());
		REQUIRE(snapshot.Entries.size() == 1);
		CHECK(snapshot.Entries.front().RelativePath == Funke::Path::ToUtf8(file) + "/icon.png");
		CHECK(ValidateOutputPath(root, assets, output).IsValid());
		CHECK_FALSE(ValidateOutputPath(root, assets, assets / name).IsValid());
		std::filesystem::create_directories(output);
		std::ofstream(output / "unrelated") << "keep";
		CHECK(ValidateOutputPath(root, assets, output).Error == OutputPathError::UnownedExistingDirectory);
	}
}

#include <doctest/doctest.h>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
#include "Project/PackageBuildCache.hpp"
#include "Project/ScriptBuildStamp.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

namespace {
	struct PackageCacheFixture {
		std::filesystem::path Root = std::filesystem::temp_directory_path() / ("funke-package-cache-"
			+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		Funke::FunkeProject Project;
		PackageCacheFixture() {
			Project.RootDirectory = Funke::Path::ToUtf8(Root);
			Project.PackagesDirectory = Funke::Path::ToUtf8(Root / "Packages");
			std::filesystem::create_directories(Root);
		}
		~PackageCacheFixture() { std::error_code error; std::filesystem::remove_all(Root, error); }
		void Write(const std::filesystem::path& path, const std::string& text) {
			std::filesystem::create_directories(path.parent_path());
			REQUIRE(Funke::File::WriteAllText(Funke::Path::ToUtf8(path), text));
		}
	};
}

TEST_CASE("Project package preparation skips tools when there are no packages") {
	PackageCacheFixture fixture;
	const auto result = Funke::ProjectTooling::PrepareProjectPackages(fixture.Project, "Release");
	CHECK(result.Succeeded);
	CHECK_FALSE(std::filesystem::exists(fixture.Root / ".funke"));
	CHECK_FALSE(Funke::ProjectTooling::PrepareProjectPackages(fixture.Project, "../Release").Succeeded);
}

TEST_CASE("Project package input inventory detects additions deletions and same-stamp edits") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	const auto source = fixture.Root / "Source/Example.cs";
	fixture.Write(source, "class Example { const int Value = 1; }");
	const auto stamp = std::filesystem::last_write_time(source);
	Inventory before;
	before.Tree(fixture.Root / "Source", true);
	REQUIRE_FALSE(before.Digest().empty());
	SUBCASE("same size and timestamp still detect changed source") {
		fixture.Write(source, "class Example { const int Value = 2; }");
		std::filesystem::last_write_time(source, stamp);
	}
	SUBCASE("new source") { fixture.Write(fixture.Root / "Source/New.cs", "class New {}"); }
	SUBCASE("removed source") { std::filesystem::remove(source); }
	Inventory after;
	after.Tree(fixture.Root / "Source", true);
	CHECK(before.Digest() != after.Digest());
}

TEST_CASE("Project package cache retains subsecond file timestamp changes") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	const auto source = fixture.Root / "Source.cs";
	fixture.Write(source, "source");
	const auto stamp = std::filesystem::last_write_time(source);
	Inventory before;
	before.Add(source);
	REQUIRE(before.Valid);
	std::filesystem::last_write_time(source, stamp + std::chrono::milliseconds(1));
	REQUIRE(std::filesystem::last_write_time(source) != stamp);
	Inventory after;
	after.Add(source);
	REQUIRE(after.Valid);
	CHECK(after.Digest() != before.Digest());
	std::filesystem::last_write_time(source, stamp);
	Inventory restored;
	restored.Add(source);
	CHECK(restored.Digest() == before.Digest());
}

TEST_CASE("Project package cache rejects missing changed and malformed artifacts") {
	using namespace Funke;
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	Snapshot snapshot;
	snapshot.Inputs = "source-fingerprint";
	snapshot.ManagedTargets = { "Pkg.Bench.Managed" };
	const auto workspace = fixture.Root / ".funke/build/packages";
	const auto generated = workspace / "generated/Pkg.Bench.Managed/Pkg.Bench.Managed.csproj";
	const auto output = Path::FromUtf8(FunkeProject::GetProjectPackageOutputDirectory(fixture.Project.RootDirectory, "Pkg.Bench.Managed", "Release"));
	const auto library = output / "Pkg.Bench.Managed.dll";
	fixture.Write(generated, "<Project />");
	fixture.Write(library, "assembly");
	fixture.Write(output / "Pkg.Bench.Managed.deps.json", "{}");
	const auto cache = CachePath(fixture.Project, "Release", "x64");
	Store(cache, fixture.Project, snapshot, "Release");
	REQUIRE(Matches(cache, fixture.Project, snapshot, "Release"));
	SUBCASE("missing assembly") { std::filesystem::remove(library); }
	SUBCASE("changed assembly") { fixture.Write(library, "different assembly"); }
	SUBCASE("missing dependency manifest") { std::filesystem::remove(output / "Pkg.Bench.Managed.deps.json"); }
	SUBCASE("missing generated project") { std::filesystem::remove(generated); }
	SUBCASE("edited generated project") { fixture.Write(generated, "<Project><PropertyGroup /></Project>"); }
	SUBCASE("corrupt stamp") { fixture.Write(cache, "{partial"); }
	SUBCASE("different inputs") { snapshot.Inputs = "changed-source"; }
	CHECK_FALSE(Matches(cache, fixture.Project, snapshot, "Release"));
}

TEST_CASE("Project package cache refuses untracked external build inputs") {
	using Funke::PackageManifest;
	CHECK(PackageManifest::HasLocalBuildInputs("return { layers = { csharp = { sources = { 'Source/**.cs' } } } }"));
	CHECK(PackageManifest::HasLocalBuildInputs("return { layers = { native = { sources = { 'src/**.cpp' }, includes = { 'include' } } } }"));
	CHECK_FALSE(PackageManifest::HasLocalBuildInputs("return { layers = { csharp = { sources = { '../shared/**.cs' } } } }"));
	CHECK_FALSE(PackageManifest::HasLocalBuildInputs("return { layers = { native = { sources = { 'src/**.cpp' }, includes = { 'C:/shared' } } } }"));
	CHECK_FALSE(PackageManifest::HasLocalBuildInputs("return { layers = { native = { sources = { 'src/**.cpp' }, includes = { '%{workspace.location}' } } } }"));
	CHECK_FALSE(PackageManifest::HasLocalBuildInputs("return { layers = { csharp = { sources = { 'Source/**.cs' }, nuget = { 'Example:1.0.0' } } } }"));
}

TEST_CASE("Project package output paths are deterministic and traversal-safe") {
	const std::string root = (std::filesystem::path("FixtureProject") / "Root").string();
	const std::filesystem::path output =
		Funke::FunkeProject::GetProjectPackageOutputDirectory(
			root, "Pkg.Game.Tools", "Dist");

	REQUIRE_FALSE(output.empty());
	CHECK(output.filename() == "Pkg.Game.Tools");
#if defined(FNK_PLATFORM_WINDOWS)
	CHECK(output.parent_path().filename() == "Dist-windows-x86_64");
#elif defined(FNK_PLATFORM_LINUX) && (defined(__x86_64__) || defined(_M_X64))
	CHECK(output.parent_path().filename() == "Dist-linux-x86_64");
#elif defined(FNK_PLATFORM_MACOS) && defined(__aarch64__)
	CHECK(output.parent_path().filename() == "Dist-macosx-arm64");
#endif

	for (const std::string_view invalidTarget : {
		"", ".", "..", ".Pkg.Game", "Pkg.Game.", "Pkg..Game",
		"../Pkg.Game", "Pkg/Game", "Pkg\\Game", "Pkg Game" }) {
		CHECK(Funke::FunkeProject::GetProjectPackageOutputDirectory(
			root, std::string(invalidTarget), "Release").empty());
	}
	CHECK(Funke::FunkeProject::GetProjectPackageOutputDirectory(
		root, "Pkg.Game.Tools", "../Release").empty());
}

TEST_CASE("Project native package paths use platform library names") {
	const std::filesystem::path library =
		Funke::FunkeProject::GetProjectNativePackageLibraryPath(
			"FixtureProject", "Game.Tools", "Release");

#if defined(FNK_PLATFORM_WINDOWS)
	CHECK(library.filename() == "Pkg.Game.Tools.Native.dll");
#elif defined(__APPLE__)
	CHECK(library.filename() == "libPkg.Game.Tools.Native.dylib");
#else
	CHECK(library.filename() == "libPkg.Game.Tools.Native.so");
#endif

	CHECK(Funke::FunkeProject::GetProjectNativePackageLibraryPath(
		"FixtureProject", "../Game.Tools", "Release").empty());
}

TEST_CASE("Project package cache accepts stock repository build settings") {
	using namespace Funke::PackageBuildCache;
	std::filesystem::path repository;
	for (auto candidate : { std::filesystem::current_path(), Funke::Path::FromUtf8(Funke::Path::ExecutableDir()) }) {
		while (!candidate.empty()) {
			if (std::filesystem::exists(candidate / "premake5.lua") && std::filesystem::exists(candidate / "Directory.Build.props")) {
				repository = candidate;
				break;
			}
			const auto parent = candidate.parent_path();
			if (parent == candidate) break;
			candidate = parent;
		}
		if (!repository.empty()) break;
	}
	REQUIRE_FALSE(repository.empty());
	Inventory files;
	AddBuildSettings(files, repository);
	CHECK(files.Valid);
	CHECK_FALSE(files.Digest().empty());
}

TEST_CASE("Project package cache rejects custom MSBuild inputs") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	std::string settings;
	SUBCASE("custom import") { settings = R"(<Import Project="custom.props" />)"; }
	SUBCASE("custom source") { settings = R"(<ItemGroup><Compile Include="../Shared.cs" /></ItemGroup>)"; }
	SUBCASE("custom reference") { settings = R"(<ItemGroup><Reference Include="Shared"><HintPath>../Shared.dll</HintPath></Reference></ItemGroup>)"; }
	SUBCASE("custom analyzer") { settings = R"(<ItemGroup><Analyzer Include="../Analyzer.dll" /></ItemGroup>)"; }
	SUBCASE("custom task") { settings = R"(<UsingTask TaskName="Prepare" AssemblyFile="../Task.dll" />)"; }
	SUBCASE("custom target") { settings = R"(<Target Name="Prepare" BeforeTargets="Build"><Exec Command="prepare" /></Target>)"; }
	SUBCASE("vcpkg dependencies") { settings = R"(<PropertyGroup><VcpkgEnabled>true</VcpkgEnabled></PropertyGroup>)"; }
	fixture.Write(fixture.Root / "Directory.Build.props", "<Project>" + settings + "</Project>");
	Inventory files;
	AddBuildSettings(files, fixture.Root);
	CHECK_FALSE(files.Valid);
	CHECK(files.Digest().empty());
}

TEST_CASE("Project package cache tracks and validates supported imported settings") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	fixture.Write(fixture.Root / "Directory.Build.props", R"(<Project><Import Project="$(MSBuildThisFileDirectory)Version.props" /></Project>)");
	const auto imported = fixture.Root / "Version.props";
	fixture.Write(imported, "<Project><PropertyGroup><FunkeVersion>1.0.0</FunkeVersion></PropertyGroup></Project>");
	const auto stamp = std::filesystem::last_write_time(imported);
	Inventory before;
	AddBuildSettings(before, fixture.Root);
	REQUIRE(before.Valid);
	REQUIRE_FALSE(before.Digest().empty());
	bool supported = false;
	SUBCASE("same stamp imported property edit invalidates cache") {
		fixture.Write(imported, "<Project><PropertyGroup><FunkeVersion>2.0.0</FunkeVersion></PropertyGroup></Project>");
		std::filesystem::last_write_time(imported, stamp);
		supported = true;
	}
	SUBCASE("nested custom import disables cache") {
		fixture.Write(imported, R"(<Project><Import Project="custom.props" /></Project>)");
	}
	SUBCASE("imported custom task disables cache") {
		fixture.Write(imported, R"(<Project><UsingTask TaskName="Prepare" AssemblyFile="../Task.dll" /></Project>)");
	}
	Inventory after;
	AddBuildSettings(after, fixture.Root);
	CHECK(after.Valid == supported);
	CHECK(after.Digest() != before.Digest());
}

TEST_CASE("Project package cache accepts local manifests with a UTF8 BOM") {
	const std::string source = "\xEF\xBB\xBF" "return { layers = { csharp = { sources = { 'Source/**.cs' } } } }";
	CHECK(Funke::PackageManifest::HasLocalBuildInputs(source));
}

TEST_CASE("Project package cache shares identical host engines across applications") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	const auto launcher = fixture.Root / "Launcher/Funke-Engine.dll";
	const auto editor = fixture.Root / "Editor/Funke-Engine.dll";
	fixture.Write(launcher, "engine-version-1");
	fixture.Write(editor, "engine-version-1");
	std::filesystem::last_write_time(editor, std::filesystem::last_write_time(launcher) + std::chrono::seconds(5));
	Inventory before, after;
	AddHostEngine(before, launcher);
	AddHostEngine(after, editor);
	REQUIRE(before.Valid);
	REQUIRE(after.Valid);
	CHECK(before.Digest() == after.Digest());
	SUBCASE("engine content changes with the same size and timestamp") {
		const auto stamp = std::filesystem::last_write_time(editor);
		fixture.Write(editor, "engine-version-2");
		std::filesystem::last_write_time(editor, stamp);
	}
	SUBCASE("engine missing") { std::filesystem::remove(editor); }
	Inventory changed;
	AddHostEngine(changed, editor);
	CHECK(before.Digest() != changed.Digest());
}

TEST_CASE("Project package reuse requires matching native inputs, binary and engine") {
	using namespace Funke;
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	const auto package = fixture.Root / "packages/Example";
	const auto library = fixture.Root / "Pkg.Example.Native.dll";
	const auto source = package / "src/Example.cpp";
	fixture.Write(package / "funke-package.lua", "manifest");
	fixture.Write(source, "source");
	fixture.Write(library, "binary");
	std::string engine(64, 'a');
	int bits = 20;
	const auto metadata = PackageHostDetail::GetNativePackageAbiMetadataPath(library);
	const auto digest = ReuseDigest(library, package, bits);
	REQUIRE_FALSE(digest.empty());
	fixture.Write(metadata, "schema=1\nboundary=engine_cpp\nengine_sha256=" + engine + "\nreuse_sha256=" + digest + "\n");
	fixture.Write(package / "tests/Test.cpp", "excluded from SDK");
	REQUIRE(MatchesEnginePackage(library, package, bits, engine));
	SUBCASE("changed source with preserved timestamp") {
		const auto stamp = std::filesystem::last_write_time(source);
		fixture.Write(source, "edited");
		std::filesystem::last_write_time(source, stamp);
	}
	SUBCASE("removed source") { std::filesystem::remove(source); }
	SUBCASE("new header") { fixture.Write(package / "include/Header.hpp", "new"); }
	SUBCASE("manifest changed") { fixture.Write(package / "funke-package.lua", "changed"); }
	SUBCASE("changed DLL") { fixture.Write(library, "edited"); }
	SUBCASE("missing metadata") { std::filesystem::remove(metadata); }
	SUBCASE("different engine") { engine.assign(64, 'b'); }
	SUBCASE("different entity layout") { bits = 24; }
	CHECK_FALSE(MatchesEnginePackage(library, package, bits, engine));
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Project package preparation reuses the native engine build and primes the next open"
	* doctest::skip(std::getenv("FUNKE_TEST_ENGINE_PACKAGES") == nullptr)) {
	using namespace Funke;
	PackageCacheFixture fixture;
	fixture.Write(fixture.Root / "project.json", R"({"name":"PackageReuse","packages":["Funke.UI.CSharp"]})");
	std::filesystem::create_directories(fixture.Root / "Assets");
	std::string error;
	REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(fixture.Root), fixture.Project, &error, false), error);
	const auto configuration = FunkeProject::GetActiveBuildConfiguration();
	std::vector<std::string> stages;
	const auto progress = [&](float, std::string_view stage) { stages.emplace_back(stage); };
	const auto built = ProjectTooling::PrepareProjectPackages(fixture.Project, configuration, "x64", progress);
	REQUIRE_MESSAGE(built.Succeeded, built.Output);
	CHECK(std::find(stages.begin(), stages.end(), "Building package workspace...") == stages.end());
	CHECK(std::find(stages.begin(), stages.end(), "Building managed package layers...") != stages.end());
	const auto library = Path::FromUtf8(FunkeProject::GetProjectNativePackageLibraryPath(fixture.Project.RootDirectory, "Funke.UI", configuration));
	std::string engine;
	PackageHostDetail::GetRunningEngineLibraryPath(&engine);
	REQUIRE(std::filesystem::is_regular_file(library));
	CHECK(PackageHostDetail::ValidateNativePackageCompatibility(library, engine, error));
	stages.clear();
	REQUIRE(ProjectTooling::PrepareProjectPackages(fixture.Project, configuration, "x64", progress).Succeeded);
	CHECK(stages.empty());
}
#endif

TEST_CASE("Project package automation primes the next open and clears failed builds"
	* doctest::skip(std::getenv("FUNKE_TEST_PACKAGE_BUILD") == nullptr)) {
	using namespace Funke;
	PackageCacheFixture fixture;
	fixture.Write(fixture.Root / "project.json", R"({"name":"PackageCacheTest","packages":["Bench.Managed"]})");
	std::filesystem::create_directories(fixture.Root / "Assets");
	fixture.Write(fixture.Root / "Packages/Bench.Managed/funke-package.lua",
		R"(return { name = "Bench.Managed", version = "0.1.0", layers = { csharp = { sources = { "Source/**.cs" } } } })");
	const auto source = fixture.Root / "Packages/Bench.Managed/Source/Example.cs";
	fixture.Write(source, "public class Example { public const int Value = 1; }");
	std::string loadError;
	const bool loaded = FunkeProject::TryLoad(Path::ToUtf8(fixture.Root), fixture.Project, &loadError, false);
	INFO(loadError);
	REQUIRE(loaded);
	const std::string configuration = FunkeProject::GetActiveBuildConfiguration();
	const auto built = ProjectTooling::AutomateForProject(fixture.Project.RootDirectory, configuration);
	INFO(built.Regenerate.Output);
	INFO(built.Build.Output);
	REQUIRE(built.Regenerate.Succeeded);
	REQUIRE(built.Build.Succeeded);
	const auto cache = PackageBuildCache::CachePath(fixture.Project, configuration, "x64");
	REQUIRE(std::filesystem::exists(cache));
	bool invokedBuild = false;
	const auto opened = ProjectTooling::PrepareProjectPackages(fixture.Project, configuration, "x64",
		[&](float, std::string_view) { invokedBuild = true; });
	CHECK(opened.Succeeded);
	CHECK_FALSE(invokedBuild);
	fixture.Write(source, "#error Expected package cache regression build failure");
	const auto failed = ProjectTooling::AutomateForProject(fixture.Project.RootDirectory, configuration);
	CHECK_FALSE(failed.Build.Succeeded);
	CHECK_FALSE(std::filesystem::exists(cache));
}

TEST_CASE("Project package cache tolerates leftover incomplete SDK directories") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	const auto complete = fixture.Root / "sdk/10.0.303/MSBuild.dll";
	const auto incomplete = fixture.Root / "sdk/10.0.104/MSBuild.dll";
	fixture.Write(complete, "complete-sdk");
	std::filesystem::create_directories(incomplete.parent_path());
	Inventory before;
	AddManagedSdks(before, fixture.Root);
	REQUIRE(before.Valid);
	REQUIRE_FALSE(before.Digest().empty());
	bool valid = true;
	SUBCASE("an incomplete SDK becomes complete") { fixture.Write(incomplete, "restored-sdk"); }
	SUBCASE("a complete SDK is updated") { fixture.Write(complete, "updated-complete-sdk"); }
	SUBCASE("no complete SDK remains") { std::filesystem::remove(complete); valid = false; }
	Inventory after;
	AddManagedSdks(after, fixture.Root);
	CHECK(after.Valid == valid);
	CHECK(after.Digest() != before.Digest());
}

TEST_CASE("Project package cache validates settings beside generated targets") {
	using namespace Funke::PackageBuildCache;
	PackageCacheFixture fixture;
	Snapshot snapshot;
	snapshot.ManagedTargets = { "Pkg.Example" };
	snapshot.NativeTargets = { "Pkg.Example.Native" };
	const auto generated = fixture.Root / "generated";
	Inventory before;
	AddGeneratedBuildSettings(before, generated, snapshot);
	REQUIRE(before.Valid);
	SUBCASE("managed target source injection") {
		fixture.Write(generated / "Pkg.Example/Directory.Build.props",
			R"(<Project><ItemGroup><Compile Include="../../../Shared.cs" /></ItemGroup></Project>)");
	}
	SUBCASE("native target task injection") {
		fixture.Write(generated / "Pkg.Example.Native/Directory.Build.targets",
			R"(<Project><UsingTask TaskName="Prepare" AssemblyFile="../../../Task.dll" /></Project>)");
	}
	SUBCASE("managed user settings") { fixture.Write(generated / "Pkg.Example/Pkg.Example.csproj.user", "<Project />"); }
	SUBCASE("native user settings") { fixture.Write(generated / "Pkg.Example.Native/Pkg.Example.Native.vcxproj.user", "<Project />"); }
	Inventory after;
	AddGeneratedBuildSettings(after, generated, snapshot);
	CHECK_FALSE(after.Valid);
	CHECK(after.Digest().empty());
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Project package cache reads native dependency logs from both compiler task names") {
	using namespace Funke;
	using namespace Funke::PackageBuildCache;
	for (const char* suffix : { "", "-vs18.0" })
	for (const char* compilerName : { "CL.read.1.tlog", "Microsoft.Build.CPPTasks.CL.read.1.tlog" }) {
		PackageCacheFixture fixture;
		Snapshot snapshot;
		snapshot.NativeTargets = { "Pkg.Example.Native" };
		const auto logs = fixture.Root / ".funke/build/packages/bin-int/Release-windows-x86_64"
			/ (std::string("Pkg.Example.Native") + suffix) / "Example.tlog";
		const auto header = fixture.Root / "include/Example.hpp";
		fixture.Write(header, "header-before");
		const auto writeLog = [&](const std::filesystem::path& path, const std::wstring& text) {
			std::filesystem::create_directories(path.parent_path());
			std::vector<uint8_t> bytes{ 0xff, 0xfe };
			for (wchar_t character : text) {
				bytes.push_back(static_cast<uint8_t>(character));
				bytes.push_back(static_cast<uint8_t>(character >> 8));
			}
			REQUIRE(File::WriteAllBytes(Path::ToUtf8(path), bytes));
		};
		const auto compiler = logs / compilerName;
		const auto linker = logs / "link.read.1.tlog";
		writeLog(compiler, L"^SOURCE\r\n" + header.wstring() + L"\r\n");
		writeLog(linker, L"^LINK\r\n" + header.wstring() + L"\r\n");
		std::vector<std::string> paths;
		REQUIRE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		CHECK(std::find(paths.begin(), paths.end(), Path::ToUtf8(header)) != paths.end());
		const auto before = Dependencies(paths);
		REQUIRE_FALSE(before.empty());
		SUBCASE("changed dependency invalidates") {
			fixture.Write(header, "header-after-with-new-input");
			CHECK(Dependencies(paths) != before);
		}
		SUBCASE("missing dependency invalidates") {
			std::filesystem::remove(header);
			CHECK(Dependencies(paths).empty());
		}
		SUBCASE("logs are required independently for every requested target") {
			snapshot.NativeTargets.push_back("Pkg.Other.Native");
			const auto other = logs.parent_path().parent_path() / "Pkg.Other.Native-vs17.9" / "Other.tlog";
			writeLog(other / compilerName, L"^SOURCE\r\n" + header.wstring() + L"\r\n");
			writeLog(logs.parent_path().parent_path() / "Pkg.Other.Native-vsUnknown/link.read.1.tlog", L"^LINK\r\n");
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
			writeLog(other / "link.read.1.tlog", L"^LINK\r\n" + header.wstring() + L"\r\n");
			REQUIRE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
			CHECK(paths.size() == 5);
			CHECK(std::is_sorted(paths.begin(), paths.end()));
			fixture.Write(other / compilerName, "invalid");
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		}
		SUBCASE("missing compiler log is rejected") {
			std::filesystem::remove(compiler);
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		}
		SUBCASE("unrelated compiler task is rejected") {
			std::filesystem::rename(compiler, logs / "Other.CL.read.1.tlog");
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		}
		SUBCASE("missing linker log is rejected") {
			std::filesystem::remove(linker);
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		}
		SUBCASE("malformed compiler log is rejected") {
			fixture.Write(compiler, "not UTF16");
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		}
		SUBCASE("relative dependency is rejected") {
			writeLog(compiler, L"relative.hpp\r\n");
			CHECK_FALSE(ReadNativeDependencies(fixture.Project, snapshot, "Release", paths));
		}
	}
}
#endif

TEST_CASE("Project script build stamp skips only an unchanged build") {
	namespace Stamp = Funke::ScriptBuildStamp;
	PackageCacheFixture fixture;
	fixture.Project.Name = "Game";
	fixture.Project.CsprojPath = Funke::Path::ToUtf8(fixture.Root / "Game.csproj");
	const auto projectFile = [](const std::string& extra) {
		return "<Project Sdk=\"Microsoft.NET.Sdk\"><ItemGroup><Compile Include=\"Assets/**/*.cs\" /></ItemGroup>" + extra + "</Project>";
	};
	const auto source = fixture.Root / "Assets/Game.cs";
	const auto output = Funke::Path::FromUtf8(fixture.Project.GetUserAssemblyOutputPath());
	fixture.Write(fixture.Root / "Game.csproj", projectFile(""));
	fixture.Write(source, "class Game {}");
	fixture.Write(output, "built");
	const std::string configuration = output.parent_path().filename().string();

	std::string defines = "-p:Defines=A";
	const std::string inputs = Stamp::Inputs(fixture.Project, configuration, defines);
	REQUIRE_FALSE(inputs.empty());
	CHECK_FALSE(Stamp::IsCurrent(fixture.Project, configuration, inputs));
	Stamp::Store(fixture.Project, configuration, defines, inputs);
	REQUIRE(Stamp::IsCurrent(fixture.Project, configuration, Stamp::Inputs(fixture.Project, configuration, defines)));

	SUBCASE("edited script") { fixture.Write(source, "class Game { int Value; }"); }
	SUBCASE("new script") { fixture.Write(fixture.Root / "Assets/Sub/New.cs", "class New {}"); }
	SUBCASE("removed script") { std::filesystem::remove(source); }
	SUBCASE("other defines") { defines = "-p:Defines=B"; }
	SUBCASE("changed package") { fixture.Write(fixture.Root / "Packages/Some/Some.targets", "<Project />"); }
	SUBCASE("output written by someone else") { fixture.Write(output, "built by the editor"); }
	SUBCASE("removed output") { std::filesystem::remove(output); }
	SUBCASE("custom target") { fixture.Write(fixture.Root / "Game.csproj", projectFile("<Target Name=\"Extra\" />")); }
	SUBCASE("script edited while the build ran") {
		fixture.Write(source, "class Game { int Late; }");
		Stamp::Store(fixture.Project, configuration, defines, inputs);
	}
	CHECK_FALSE(Stamp::IsCurrent(fixture.Project, configuration, Stamp::Inputs(fixture.Project, configuration, defines)));
}

#include <doctest/doctest.h>

#include "Build/GameBuilder.hpp"
#include "Assets/AssetBundle.hpp"
#include "Build/DotNetRuntimeBundle.hpp"
#include "Editor/PlatformBuilder.hpp"
#include "Editor/BuildProfileEdits.hpp"
#include "Project/BuildPlatformSupport.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/File.hpp"
#include "Serialization/StagedFile.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Utils/Hash.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace Funke;

TEST_CASE("Bundled .NET runtime selects the newest stable compatible patch") {
	const auto root = std::filesystem::temp_directory_path() / "Funke .NET Runtime";
	const std::string frameworkRoot = Path::ToUtf8(root / "shared" / "Microsoft.NETCore.App");
	const auto line = [&](const char* version) { return "Microsoft.NETCore.App " + std::string(version) + " [" + frameworkRoot + "]\r\n"; };
	DotNetRuntimeBundle::Runtime runtime;
	std::string error;
	REQUIRE(DotNetRuntimeBundle::SelectRuntime(line("10.0.9") + line("10.0.11")
		+ line("10.0.12-preview.1") + line("11.0.0") + line("10.1.0"), "10.0.0", runtime, error));
	CHECK(runtime.Version == "10.0.11");
	CHECK(runtime.Root == root);
	CHECK(runtime.FrameworkDirectory == root / "shared" / "Microsoft.NETCore.App" / "10.0.11");
	CHECK_FALSE(DotNetRuntimeBundle::SelectRuntime(line("10.0.9"), "10.0.10", runtime, error));
	CHECK_FALSE(error.empty());
	CHECK_FALSE(DotNetRuntimeBundle::SelectRuntime(line("10.0.11"), "10.0.0-preview", runtime, error));
	CHECK_FALSE(DotNetRuntimeBundle::SelectRuntime("Microsoft.NETCore.App 10.0.11 [../shared/Microsoft.NETCore.App]",
		"10.0.0", runtime, error));
}

namespace {
	struct TempProject {
		TempProject() {
			Root = std::filesystem::temp_directory_path()
				/ ("FunkeGameBuilderTest-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root / "BuildProfiles");
			Project.Name = "Test";
			Project.RootDirectory = Path::ToUtf8(Root);
		}
		~TempProject() {
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}

		void AddProfile(const std::string& name, BuildPlatform platform) {
			FunkeBuildProfile profile;
			profile.Name = name;
			profile.Platform = platform;
			REQUIRE(profile.Save(Path::ToUtf8(Root / "BuildProfiles" / (name + ".build"))));
		}

		std::filesystem::path Root;
		FunkeProject Project;
	};
}

TEST_CASE("Build profile rename preserves external changes and rolls back failed writes") {
	TempProject temp;
	temp.AddProfile("Original", BuildPlatform::Windows);
	auto& project = temp.Project;
	project.ProjectFilePath = Path::ToUtf8(temp.Root / "project.json");
	project.ActiveBuildProfileName = "Original";
	REQUIRE(project.Save());
	const auto folder = temp.Root / "BuildProfiles";
	const auto source = Path::ToUtf8(folder / "Original.build");
	const auto target = Path::ToUtf8(folder / "Renamed.build");
	KnownFileStamps::Record(source);
	const auto profile = FunkeBuildProfile::Load(source);
	std::string error;
	auto rename = [&] { return BuildProfileEdits::Rename(project, profile, "Renamed", true, error); };

	const auto original = File::ReadAllText(source);
	const auto originalProject = File::ReadAllText(project.ProjectFilePath);
	SUBCASE("external edit") {
		REQUIRE(File::WriteAllText(source, original + "\n"));
		CHECK_FALSE(rename());
		CHECK(error.find("changed on disk") != std::string::npos);
		CHECK(File::ReadAllText(source) == original + "\n");
	}
	SUBCASE("profile fails on close") {
		FileTesting::FailNextClose();
		CHECK_FALSE(rename());
		CHECK(File::ReadAllText(source) == original);
	}
	SUBCASE("project cannot be saved") {
#ifdef FNK_PLATFORM_WINDOWS
		std::ifstream lock(Path::FromUtf8(project.ProjectFilePath));
		REQUIRE(lock.is_open());
#else
		project.ProjectFormatVersion++;
#endif
		CHECK_FALSE(rename());
		CHECK(error.find("project.json") != std::string::npos);
		CHECK(File::ReadAllText(source) == original);
#ifndef FNK_PLATFORM_WINDOWS
		project.ProjectFormatVersion--;
#endif
	}
	SUBCASE("activation fails") {
		FileTesting::FailNextClose();
		CHECK_FALSE(BuildProfileEdits::Activate(project, "Other"));
	}
	SUBCASE("destination appeared after the scan") {
		REQUIRE(File::WriteAllText(target, "new file"));
		CHECK_FALSE(rename());
		CHECK(File::ReadAllText(target) == "new file");
		CHECK(File::ReadAllText(source) == original);
		std::filesystem::remove(Path::FromUtf8(target));
	}
	CHECK(project.ActiveBuildProfileName == "Original");
	CHECK(File::ReadAllText(project.ProjectFilePath) == originalProject);
	CHECK_FALSE(File::Exists(target));
	CHECK(std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator{}) == 1);

	KnownFileStamps::Record(source);
	REQUIRE_MESSAGE(rename(), error);
	CHECK_FALSE(File::Exists(source));
	CHECK(FunkeBuildProfile::Load(target).Name == "Renamed");
	CHECK(project.ActiveBuildProfileName == "Renamed");
	CHECK(File::ReadAllText(project.ProjectFilePath).find("Renamed") != std::string::npos);
	KnownFileStamps::Forget(target);
}

TEST_CASE("Bundled .NET runtime refuses incomplete or incompatible installations before copying") {
	TempProject temp;
	DotNetRuntimeBundle::Runtime runtime{ "10.0.11", temp.Root / "dotnet",
		temp.Root / "dotnet" / "shared" / "Microsoft.NETCore.App" / "10.0.11" };
	const auto destination = temp.Root / "output";
	std::string error;
	CHECK_FALSE(DotNetRuntimeBundle::Stage(runtime, destination, error));
	CHECK_FALSE(std::filesystem::exists(destination));
#if defined(FNK_PLATFORM_WINDOWS)
	const char* core = "coreclr.dll";
	const char* host = "hostfxr.dll"; const char* policy = "hostpolicy.dll";
#elif defined(FNK_PLATFORM_MACOS)
	const char* core = "libcoreclr.dylib";
	const char* host = "libhostfxr.dylib"; const char* policy = "libhostpolicy.dylib";
#else
	const char* core = "libcoreclr.so";
	const char* host = "libhostfxr.so"; const char* policy = "libhostpolicy.so";
#endif
	const auto hostDirectory = runtime.Root / "host" / "fxr" / "10.0.3";
	std::filesystem::create_directories(hostDirectory);
	std::filesystem::create_directories(runtime.FrameworkDirectory);
	for (const auto& file : { runtime.FrameworkDirectory / core, hostDirectory / host, runtime.FrameworkDirectory / policy, runtime.FrameworkDirectory / "Microsoft.NETCore.App.deps.json",
		runtime.FrameworkDirectory / "System.Private.CoreLib.dll", runtime.Root / "LICENSE.txt",
		runtime.Root / "ThirdPartyNotices.txt" }) {
		REQUIRE(File::WriteAllText(Path::ToUtf8(file), std::string(128, 'x')));
	}
	CHECK_FALSE(DotNetRuntimeBundle::Stage(runtime, destination, error));
	CHECK(error.find("architecture") != std::string::npos);
	CHECK_FALSE(std::filesystem::exists(destination));
}

namespace {
	EngineSdk::Installation MakeInstalledSdk(const std::filesystem::path& root) {
		EngineSdk::Installation installation;
		installation.Root = root;
		installation.ManifestPresent = true;
		installation.ManagedProjects = true;
		return installation;
	}

	void WriteInstalledRuntime(const std::filesystem::path& directory) {
		std::filesystem::create_directories(directory / "FunkeAssets");
		std::filesystem::create_directories(directory / "Licenses");
		std::vector<std::string> files{ "Funke-ScriptCore.dll", "Funke-ScriptCore.deps.json", "Funke-ScriptCore.runtimeconfig.json" };
#if defined(FNK_PLATFORM_WINDOWS)
		files.insert(files.end(), { "Funke-Runtime.exe", "Funke-Engine.dll", "SDL3.dll", "nethost.dll" });
#elif defined(FNK_PLATFORM_MACOS)
		files.insert(files.end(), { "Funke-Runtime", "libFunke-Engine.dylib", "libSDL3.0.dylib", "libwebgpu_dawn.dylib", "libnethost.dylib" });
#else
		files.insert(files.end(), { "Funke-Runtime", "libFunke-Engine.so", "libSDL3.so.0", "libwebgpu_dawn.so" });
#endif
		for (const auto& name : files) REQUIRE(File::WriteAllText(Path::ToUtf8(directory / name), "fixture"));
	}
}

TEST_CASE("Installed export selects the declared configuration and refuses configuration fallback") {
	TempProject temp;
	auto installation = MakeInstalledSdk(temp.Root);
	const auto development = temp.Root / "Runtime-Development";
	const auto release = temp.Root / "Runtime-Dist";
	WriteInstalledRuntime(development);
	WriteInstalledRuntime(release);
	installation.Runtimes = { { "Development", development }, { "Release", release } };
	CHECK(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Development).Directory == development);
	CHECK(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release).Directory == release);
	const auto debug = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Debug);
	CHECK_FALSE(debug.Succeeded());
	CHECK(debug.Error.find("Debug") != std::string::npos);
	installation.Runtimes.erase("Development");
	CHECK_FALSE(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Development).Succeeded());
}

TEST_CASE("Installed export uses an available module variant and rejects a damaged declared runtime") {
	TempProject temp;
	auto installation = MakeInstalledSdk(temp.Root);
	const auto full = temp.Root / "Runtime-Dist";
	const auto reduced = temp.Root / "Runtime-Dist-2d";
	WriteInstalledRuntime(full);
	WriteInstalledRuntime(reduced);
	installation.Runtimes = { { "Release", full } };
	installation.RuntimeVariants = { { "v2-2d", { { "Release", reduced } } } };
	const auto variant = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-2d");
	CHECK(variant.Directory == reduced);
	CHECK(variant.Variant == "v2-2d");
	const auto available = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-3d");
	CHECK(available.Directory == full);
	CHECK(available.Variant.empty());
	const auto exact = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-3d", true);
	CHECK_FALSE(exact.Succeeded());
	CHECK(exact.Error.find("Exact module export unavailable") != std::string::npos);
	installation.RuntimeVariants["2d"] = { { "Release", reduced } };
	CHECK_FALSE(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release,
		"v2-2d-physics2d", true).Succeeded());
	std::filesystem::remove(reduced / "Funke-ScriptCore.dll");
	const auto damaged = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-2d");
	CHECK_FALSE(damaged.Succeeded());
	CHECK(damaged.Error.find("Funke-ScriptCore.dll") != std::string::npos);
}

TEST_CASE("Installed export without a language-free runtime keeps the language, even for exact exports") {
	TempProject temp;
	auto installation = MakeInstalledSdk(temp.Root);
	const auto full = temp.Root / "Runtime-Dist";
	const auto reduced = temp.Root / "Runtime-Dist-2d";
	const auto noBolt = temp.Root / "Runtime-Dist-2d-nobolt";
	WriteInstalledRuntime(full);
	WriteInstalledRuntime(reduced);
	WriteInstalledRuntime(noBolt);
	installation.Runtimes = { { "Release", full } };
	installation.RuntimeVariants = { { "v2-2d", { { "Release", reduced } } } };
	const auto world = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-2d-nobolt", true);
	CHECK(world.Directory == reduced);
	CHECK(world.Variant == "v2-2d");
	const auto plain = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-2d-nobolt-notextshaping", true);
	CHECK(plain.Variant == "v2-2d");
	installation.RuntimeVariants["v2-2d-notextshaping"] = { { "Release", reduced } };
	const auto lean = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release,
		"v2-2d-nobolt-notextshaping", true);
	CHECK(lean.Variant == "v2-2d-notextshaping");
	CHECK(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release,
		"v2-2d-nobolt", true).Variant == "v2-2d");
	const auto all = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-all-nocsharp-nobolt", true);
	CHECK(all.Succeeded());
	CHECK(all.Directory == full);
	CHECK(all.Variant.empty());
	installation.RuntimeVariants["v2-2d-nobolt"] = { { "Release", noBolt } };
	const auto exact = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-2d-nobolt", true);
	CHECK(exact.Directory == noBolt);
	CHECK(exact.Variant == "v2-2d-nobolt");
	CHECK_FALSE(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-3d-nobolt", true).Succeeded());
}

TEST_CASE("Installed export checks managed files against the selected runtime including fallback") {
	TempProject temp;
	auto installation = MakeInstalledSdk(temp.Root);
	const auto reduced = temp.Root / "Runtime-Dist-2d-nocsharp";
	WriteInstalledRuntime(reduced);
	for (const char* name : { "Funke-ScriptCore.dll", "Funke-ScriptCore.runtimeconfig.json",
		"Funke-ScriptCore.deps.json", "nethost.dll" }) std::filesystem::remove(reduced / name);
	installation.RuntimeVariants["v2-2d-nocsharp"] = { { "Release", reduced } };
	const auto select = [&]() {
		return GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release, "v2-2d-nocsharp", true);
	};
	CHECK(select().Directory == reduced);
	installation.RuntimeVariants.clear();
	installation.RuntimeVariants["v2-2d"] = { { "Release", reduced } };
	CHECK_FALSE(select().Succeeded());
	CHECK(select().Error.find("Funke-ScriptCore.dll") != std::string::npos);
}

TEST_CASE("Installed export preserves manifest errors instead of resolving unrelated artifacts") {
	TempProject temp;
	auto installation = MakeInstalledSdk(temp.Root);
	WriteInstalledRuntime(temp.Root);
	installation.Runtimes = { { "Release", temp.Root } };
	installation.Error = "unsupported SDK schema";
	CHECK(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release).Error == installation.Error);
}

#if defined(FNK_PLATFORM_MACOS)
TEST_CASE("Installed macOS export requires the shared .NET host") {
	TempProject temp;
	auto installation = MakeInstalledSdk(temp.Root);
	WriteInstalledRuntime(temp.Root);
	installation.Runtimes = { { "Release", temp.Root } };
	REQUIRE(GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release).Succeeded());
	std::filesystem::remove(temp.Root / "libnethost.dylib");
	const auto damaged = GameBuilder::SelectInstalledRuntime(installation, FunkeProject::BuildProfile::Release);
	CHECK_FALSE(damaged.Succeeded());
	CHECK(damaged.Error.find("libnethost.dylib") != std::string::npos);
}
#endif

namespace {
	// A minimal PE32+ image: DOS header, PE signature, COFF header and an optional header whose CLI data directory
	// (index 14) is set for a .NET assembly and empty for a native DLL.
	void WriteFakePe(const std::filesystem::path& path, bool managed) {
		std::vector<uint8_t> bytes(0x80 + 24 + 240, 0);
		bytes[0] = 'M'; bytes[1] = 'Z';
		bytes[60] = 0x80;
		bytes[0x80] = 'P'; bytes[0x81] = 'E';
		const size_t optional = 0x80 + 24;
		bytes[optional] = 0x0b; bytes[optional + 1] = 0x02;
		if (managed) bytes[optional + 112 + 14 * 8 + 1] = 0x20;
		std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
	}
}

TEST_CASE("The .NET runtime trimmer tells assemblies from native DLLs and leaves the runtime alone when it cannot trim") {
	TempProject temp;
	WriteFakePe(temp.Root / "Game.dll", true);
	WriteFakePe(temp.Root / "native.dll", false);
	REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "notes.dll"), "not a PE file"));
	CHECK(DotNetRuntimeBundle::IsManagedAssembly(temp.Root / "Game.dll"));
	CHECK_FALSE(DotNetRuntimeBundle::IsManagedAssembly(temp.Root / "native.dll"));
	CHECK_FALSE(DotNetRuntimeBundle::IsManagedAssembly(temp.Root / "notes.dll"));
	CHECK_FALSE(DotNetRuntimeBundle::IsManagedAssembly(temp.Root / "missing.dll"));
	const std::string rid = DotNetRuntimeBundle::HostRuntimeIdentifier();
	CHECK((rid.ends_with("-x64") || rid.ends_with("-arm64")));

	DotNetRuntimeBundle::TrimResult result;
	std::string error;
	// No staged framework.
	CHECK_FALSE(DotNetRuntimeBundle::TrimFramework(temp.Root, temp.Root / "dotnet", temp.Root / "work", {}, result, error));
	CHECK_FALSE(error.empty());

	// A framework but no assemblies outside it: nothing to trim for, and the framework stays as it was.
	TempProject empty;
	const auto framework = empty.Root / "dotnet" / "shared" / "Microsoft.NETCore.App" / "10.0.1";
	std::filesystem::create_directories(framework);
	WriteFakePe(framework / "System.Runtime.dll", true);
	CHECK_FALSE(DotNetRuntimeBundle::TrimFramework(empty.Root, empty.Root / "dotnet", empty.Root / "work", {}, result, error));
	CHECK(error.find("no .NET assemblies") != std::string::npos);
	CHECK(std::filesystem::is_regular_file(framework / "System.Runtime.dll"));
}

TEST_CASE("Build profiles include .NET by default and preserve the explicit opt out") {
	TempProject temp;
	const auto file = Path::ToUtf8(temp.Root / "BuildProfiles" / "Runtime.build");
	REQUIRE(File::WriteAllText(file, R"({"name":"Runtime","platform":"Windows"})"));
	auto profile = FunkeBuildProfile::Load(file);
	CHECK(profile.BundleDotNetRuntime);
	CHECK(profile.TrimDotNetRuntime);
	CHECK_FALSE(profile.BundleAssets);
	CHECK_FALSE(profile.CompressAssetBundles);
	CHECK(profile.BundleCompression == AssetBundleCompression::LZ4);
	profile.BundleDotNetRuntime = false;
	profile.TrimDotNetRuntime = false;
	profile.BundleAssets = true;
	profile.CompressAssetBundles = true;
	REQUIRE(profile.Save(file));
	CHECK_FALSE(FunkeBuildProfile::Load(file).BundleDotNetRuntime);
	CHECK_FALSE(FunkeBuildProfile::Load(file).TrimDotNetRuntime);
	CHECK(FunkeBuildProfile::Load(file).BundleAssets);
	CHECK(FunkeBuildProfile::Load(file).CompressAssetBundles);
}

TEST_CASE("GameBuilder::Prepare folds the profile's configuration, defines and test switches into the snapshot only") {
	TempProject temp;
	std::filesystem::create_directories(temp.Root / "Assets" / "Scenes");
	REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets" / "Scenes" / "Main.scene"),
		R"({ "version": 1, "name": "Main", "entities": [] })"));
	temp.Project.AssetsDirectory = Path::ToUtf8(temp.Root / "Assets");
	temp.Project.BuildSceneList = { { "Main", true } };
	temp.Project.CustomDefines = { "STEAM" };

	FunkeBuildProfile qa;
	qa.Name = "QA";
	const auto host = BuildPlatformSupport::HostDesktopPlatform();
	REQUIRE(host.has_value());
	qa.Platform = *host;
	qa.RenderBackend = FunkeBuildProfile::AllowedBackends(*host).front();
	qa.Configuration = FunkeProject::BuildProfile::Debug;
	qa.Defines = { "FUNKE_TEST" };
	qa.DevConsole = false;
	qa.ShowRuntimeLogs = true;
	qa.IsolatedPrefs = true;
	qa.BundleDotNetRuntime = false;
	qa.BundleAssets = true;
	qa.CompressAssetBundles = true;
	qa.BundleCompression = AssetBundleCompression::Zstd;
	REQUIRE(qa.Save(Path::ToUtf8(temp.Root / "BuildProfiles" / "QA.build")));
	temp.Project.ActiveBuildProfileName = "QA";

	std::string error;
	GameBuilder::Request request;
	INFO(error);
	REQUIRE(GameBuilder::Prepare(temp.Project, request, error));
	CHECK(request.Project.ActiveBuildProfile == FunkeProject::BuildProfile::Debug);
	CHECK(request.Project.CustomDefines == std::vector<std::string>{ "STEAM", "FUNKE_TEST" });
	CHECK(request.Project.DevConsole == false);
	CHECK(request.Project.ShowRuntimeLogs == true);
	CHECK_FALSE(request.Project.ShowRuntimeStats.has_value());
	CHECK(request.Project.PrefsProfile == "QA");
	CHECK_FALSE(request.BundleDotNetRuntime);
	CHECK(request.BundleAssets);
	CHECK(request.CompressAssetBundles);
	CHECK(request.BundleCompression == AssetBundleCompression::Zstd);
	// The live project keeps its own values.
	CHECK(temp.Project.ActiveBuildProfile == FunkeProject::BuildProfile::Development);
	CHECK(temp.Project.CustomDefines == std::vector<std::string>{ "STEAM" });
	CHECK(temp.Project.PrefsProfile.empty());

	// --release/--development/--debug on the CLI beat the profile.
	GameBuilder::Request overridden;
	overridden.ConfigurationOverride = FunkeProject::BuildProfile::Release;
	REQUIRE(GameBuilder::Prepare(temp.Project, overridden, error));
	CHECK(overridden.Project.ActiveBuildProfile == FunkeProject::BuildProfile::Release);
	qa.BundleAssets = false;
	REQUIRE(qa.Save(Path::ToUtf8(temp.Root / "BuildProfiles/QA.build")));
	REQUIRE(GameBuilder::Prepare(temp.Project, overridden, error));
	CHECK_FALSE(overridden.BundleAssets);
	CHECK_FALSE(overridden.CompressAssetBundles);
	CHECK(overridden.BundleCompression == AssetBundleCompression::Zstd);
}

TEST_CASE("GameBuilder::Prepare keeps build rendering APIs separate from the live editor") {
	TempProject temp;
	temp.Project.AssetsDirectory = Path::ToUtf8(temp.Root / "Assets");
	std::filesystem::create_directories(temp.Root / "Assets/Scenes");
	REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets/Scenes/Main.scene"),
		R"({ "version": 1, "name": "Main", "entities": [] })"));

	const auto host = BuildPlatformSupport::HostDesktopPlatform();
	REQUIRE(host.has_value());
	const auto backends = FunkeBuildProfile::AllowedBackends(*host);
	REQUIRE_FALSE(backends.empty());
	FunkeBuildProfile profile;
	profile.Name = "Rendering";
	profile.Platform = *host;
	temp.Project.ActiveBuildProfileName = profile.Name;

	// Covers Auto, explicit APIs, equal APIs and switching repeatedly between profiles' APIs.
	for (const auto editorBackend : { FunkeProject::RenderBackend::Auto, backends.front() }) {
		for (const auto buildBackend : backends) {
			CAPTURE(FunkeProject::RenderBackendToString(editorBackend));
			CAPTURE(FunkeProject::RenderBackendToString(buildBackend));
			temp.Project.ActiveRenderBackend = editorBackend;
			profile.RenderBackend = buildBackend;
			REQUIRE(profile.Save(Path::ToUtf8(temp.Root / "BuildProfiles/Rendering.build")));

			std::string error;
			GameBuilder::Request request;
			temp.Project.BuildSceneList = { { "Main", true } };
			REQUIRE_MESSAGE(GameBuilder::Prepare(temp.Project, request, error), error);
			CHECK(request.Project.ActiveRenderBackend == buildBackend);
			CHECK(temp.Project.ActiveRenderBackend == editorBackend);

			// Failed build validation must not leave a pending renderer change either.
			temp.Project.BuildSceneList = { { "Missing", true } };
			CHECK_FALSE(GameBuilder::Prepare(temp.Project, request, error));
			CHECK(error.find("missing or unreadable") != std::string::npos);
			CHECK(temp.Project.ActiveRenderBackend == editorBackend);
		}
	}
}

TEST_CASE("GameBuilder asset bundling preserves StreamingAssets and reads staged content") {
	for (auto compression : { AssetBundleCompression::None, AssetBundleCompression::LZ4, AssetBundleCompression::Zstd }) {
		CAPTURE(AssetBundle::CompressionName(compression));
		TempProject temp;
		for (const char* folder : { "Assets/Scenes", "Assets/StreamingAssets", "FunkeAssets/Fonts" })
			std::filesystem::create_directories(temp.Root / folder);
		const std::string scene = std::string(4000, 'x');
		REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets/Scenes/Main.scene"), scene));
		REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets/Scenes/Main.scene.meta"), "metadata"));
		REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets/StreamingAssets/data.txt"), "raw"));
		REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets/StreamingAssets.meta"), "loose"));
		std::filesystem::create_directories(temp.Root / "Assets/Scenes/StreamingAssets");
		REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets/Scenes/StreamingAssets/nested.txt"), "nested"));
		REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "FunkeAssets/Fonts/font.ttf"), "font"));
		std::string error;
		REQUIRE_MESSAGE(GameBuilder::BundleStagedAssets(temp.Root, compression, error), error);
		CHECK_FALSE(std::filesystem::exists(temp.Root / "Assets/Scenes/Main.scene"));
		CHECK_FALSE(std::filesystem::exists(temp.Root / "Assets/Scenes/Main.scene.meta"));
		CHECK(File::ReadAllText(Path::ToUtf8(temp.Root / "Assets/StreamingAssets/data.txt")) == "raw");
		AssetBundle project, engine;
		REQUIRE(project.Open(temp.Root / "Assets.fbundle", error));
		REQUIRE(engine.Open(temp.Root / "FunkeAssets.fbundle", error));
		CHECK(project.Contains("Scenes/Main.scene.meta"));
		CHECK_FALSE(project.Contains("StreamingAssets/data.txt"));
		CHECK_FALSE(project.Contains("StreamingAssets.meta"));
		CHECK(File::ReadAllText(Path::ToUtf8(temp.Root / "Assets/StreamingAssets.meta")) == "loose");
		CHECK(project.Contains("Scenes/StreamingAssets/nested.txt"));
		CHECK(engine.Contains("Fonts/font.ttf"));
		std::vector<std::uint8_t> bytes;
		REQUIRE(project.Read("Scenes/Main.scene", bytes, error));
		CHECK(std::string(bytes.begin(), bytes.end()) == scene);
	}
}

TEST_CASE("Build profiles preserve bundle compression and default legacy or invalid values to LZ4") {
	TempProject temp;
	const auto file = Path::ToUtf8(temp.Root / "BuildProfiles/Compression.build");
	REQUIRE(File::WriteAllText(file, R"({"bundleAssets":true,"compressAssetBundles":true})"));
	auto profile = FunkeBuildProfile::Load(file);
	CHECK(profile.BundleCompression == AssetBundleCompression::LZ4);
	CHECK(profile.CompressAssetBundles);
	for (auto compression : { AssetBundleCompression::LZ4, AssetBundleCompression::Zstd }) {
		for (bool enabled : { true, false }) {
			profile.BundleCompression = compression;
			profile.CompressAssetBundles = enabled;
			REQUIRE(profile.Save(file));
			const auto loaded = FunkeBuildProfile::Load(file);
			CHECK(loaded.BundleCompression == compression);
			CHECK(loaded.CompressAssetBundles == enabled);
		}
	}
	for (const char* value : { "\"invalid\"", "42", "null", "\"None\"" }) {
		REQUIRE(File::WriteAllText(file, std::string("{\"assetBundleCompression\":") + value + "}"));
		CHECK(FunkeBuildProfile::Load(file).BundleCompression == AssetBundleCompression::LZ4);
	}
}

TEST_CASE("GameBuilder resolves the requested, active or first matching build profile") {
	TempProject temp;
	temp.AddProfile("Android", BuildPlatform::Android);
	temp.AddProfile("Desktop", BuildPlatform::Windows);
	temp.AddProfile("Web", BuildPlatform::Web);
	std::string error;

	CHECK(GameBuilder::ResolveProfileName(temp.Project, "Web", std::nullopt, error) == "Web");
	CHECK(GameBuilder::ResolveProfileName(temp.Project, "", BuildPlatform::Android, error) == "Android");

	temp.Project.ActiveBuildProfileName = "Web";
	CHECK(GameBuilder::ResolveProfileName(temp.Project, "", std::nullopt, error) == "Web");
	// The active profile only wins while it targets the requested platform.
	CHECK(GameBuilder::ResolveProfileName(temp.Project, "", BuildPlatform::Android, error) == "Android");

	CHECK(GameBuilder::ResolveProfileName(temp.Project, "Missing", std::nullopt, error).empty());
	CHECK(error.find("Missing") != std::string::npos);
	CHECK(GameBuilder::ResolveProfileName(temp.Project, "Web", BuildPlatform::Android, error).empty());
	CHECK(GameBuilder::ResolveProfileName(temp.Project, "", BuildPlatform::IOS, error).empty());
}

TEST_CASE("Build progress never falls and lists every step") {
	std::vector<std::pair<float, std::string>> reported;
	GameBuilder::ProgressTracker tracker([&](float progress, std::string_view stage) { reported.emplace_back(progress, stage); });
	tracker.Report(0.78f, "Optimizing");
	tracker.Report(0.75f, "Trimming");
	tracker.Report(0.80f, "Trimming");
	tracker.Report(2.0f, "Done");
	REQUIRE(reported.size() == 4);
	for (size_t i = 1; i < reported.size(); ++i) CHECK(reported[i].first >= reported[i - 1].first);
	CHECK(reported[1].first == 0.78f);
	CHECK(reported.back().first == 1.0f);

	const auto& steps = tracker.Finish();
	REQUIRE(steps.size() == 3);
	CHECK(steps[1].Stage == "Trimming");
	for (const auto& step : steps) CHECK(step.Seconds >= 0.0);
	CHECK(tracker.Finish().size() == 3);
}

TEST_CASE("GameBuilder refuses outdated platform builders instead of silently omitting native scripts") {
	TempProject temp;
	std::filesystem::create_directories(temp.Root / "Assets");
	temp.Project.AssetsDirectory = Path::ToUtf8(temp.Root / "Assets");
	temp.Project.NativeScriptsDir = Path::ToUtf8(temp.Root / "NativeScripts");
	temp.Project.NativeSourceDir = Path::ToUtf8(temp.Root / "NativeScripts" / "Source");
	REQUIRE(File::WriteAllText(Path::ToUtf8(temp.Root / "Assets" / "Player.cpp"), "REGISTER_SCRIPT(Player)\n"));
	GameBuilder::Request request;
	request.Project = temp.Project;
	request.Platform = BuildPlatform::Android;
	request.PlatformPackage.emplace();
	request.PlatformPackage->Name = "OldAndroidBuilder";
	request.OutputDirectory = Path::ToUtf8(temp.Root / "Builds" / "Android");
	const auto result = GameBuilder::Build(std::move(request), {});
	CHECK_FALSE(result.Succeeded);
	CHECK(result.Stage == "Platform builder lacks C++ script support");
	CHECK_FALSE(std::filesystem::exists(temp.Root / "Builds" / "Android"));
}

TEST_CASE("GameBuilder converts scenes, prefabs and data assets between JSON and binary") {
	TempProject temp;
	const std::filesystem::path assets = temp.Root / "Assets";
	std::filesystem::create_directories(assets / "Data");
	const std::string scene = Path::ToUtf8(assets / "Main.scene");
	const std::string data = Path::ToUtf8(assets / "Data" / "Stats.dataasset");
	const std::string script = Path::ToUtf8(assets / "Player.cs");
	REQUIRE(File::WriteAllText(scene, R"({"version":1,"name":"Main","entities":[]})"));
	REQUIRE(File::WriteAllText(data, R"({"type":"Stats","fields":{"Health":"10"}})"));
	REQUIRE(File::WriteAllText(script, "class Player {}"));

	std::string failure;
	CHECK(GameBuilder::ConvertSerializedAssets(assets, SceneSerializationFormat::Binary, {}, &failure) == 2);
	CHECK(failure.empty());
	CHECK(SceneSerializer::IsBinarySerializedFile(scene));
	CHECK(SceneSerializer::IsBinarySerializedFile(data));
	CHECK(File::ReadAllText(script) == "class Player {}");

	CHECK(GameBuilder::ConvertSerializedAssets(assets, SceneSerializationFormat::Json) == 2);
	CHECK_FALSE(SceneSerializer::IsBinarySerializedFile(data));
	CHECK(File::ReadAllText(data).find("\"Health\"") != std::string::npos);
}

TEST_CASE("Web preview serves the published entry and reuses its server after a rebuild") {
	TempProject temp;
	const std::filesystem::path site = temp.Root / Path::FromUtf8("Web preview Caf\xc3\xa9");
	std::filesystem::create_directories(site);
	const std::filesystem::path entry = site / "index.html";
	REQUIRE(File::WriteAllText(Path::ToUtf8(entry), "first build"));
	const std::filesystem::path helper = Path::FromUtf8(FunkeProject::GetEngineRootDir())
		/ "platforms/Funke.Platform.Web/Builder/preview.py";
	const PlatformBuilder::WebPreview preview = PlatformBuilder::StartWebPreview(helper, entry);
	INFO(preview.Error);
	REQUIRE(preview.Error.empty());
	REQUIRE_FALSE(preview.Url.empty());
	REQUIRE(Process::IsProcessRunning(preview.ProcessId));

	struct StopPreview {
		unsigned long Pid;
		~StopPreview() {
			std::vector<std::string> command = PlatformBuilder::FindPython();
			command.insert(command.end(), { "-c", "import os, signal, sys; os.kill(int(sys.argv[1]), signal.SIGTERM)",
				std::to_string(Pid) });
			Process::Run(command);
		}
	} stop{ preview.ProcessId };

	auto fetch = [&](const std::string& url) {
		std::vector<std::string> command = PlatformBuilder::FindPython();
		command.insert(command.end(), { "-c", "import sys, urllib.request; "
			"print(urllib.request.urlopen(sys.argv[1], timeout=5).read().decode(), end='')", url });
		return Process::Run(command, {}, std::chrono::seconds(10));
	};
	const Process::Result first = fetch(preview.Url);
	CHECK(first.Succeeded());
	CHECK(first.Output == "first build");

	REQUIRE(File::WriteAllText(Path::ToUtf8(entry), "rebuilt game"));
	const PlatformBuilder::WebPreview again = PlatformBuilder::StartWebPreview(helper, entry, preview);
	CHECK(again.Error.empty());
	CHECK(again.ProcessId == preview.ProcessId);
	CHECK(again.Url == preview.Url);
	const Process::Result rebuilt = fetch(again.Url);
	CHECK(rebuilt.Succeeded());
	CHECK(rebuilt.Output == "rebuilt game");
}

TEST_CASE("Web preview reports a missing entry or platform helper") {
	TempProject temp;
	const std::filesystem::path entry = temp.Root / "index.html";
	const std::filesystem::path helper = temp.Root / "missing-preview.py";
	CHECK_FALSE(PlatformBuilder::StartWebPreview(helper, entry).Error.empty());
	REQUIRE(File::WriteAllText(Path::ToUtf8(entry), "game"));
	CHECK_FALSE(PlatformBuilder::StartWebPreview(helper, entry).Error.empty());
}

namespace {
	std::string ReadFileText(const std::filesystem::path& path) {
		std::ifstream in(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}

	void WriteFileText(const std::filesystem::path& path, const std::string& text) {
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}
}

TEST_CASE("macOS bundle signing restamps package sidecars with the signed engine's hash") {
	TempProject temp;
	const std::filesystem::path bundle = temp.Root / "Demo.app";
	const std::filesystem::path engine = bundle / "Contents" / "MacOS" / "libFunke-Engine.dylib";
	const std::filesystem::path packages = bundle / "Contents" / "Resources" / "Packages";
	WriteFileText(engine, "unsigned engine");
	std::string unsignedSha, error;
	REQUIRE(Hash::Sha256OfFile(engine, unsignedSha, error));
	const std::string otherSha(64, 'b');
	const auto matching = packages / "Pkg.A.Native" / "libPkg.A.Native.dylib.funkeabi";
	const auto foreign = packages / "Pkg.B.Native" / "libPkg.B.Native.dylib.funkeabi";
	const auto standalone = packages / "Pkg.C.Native" / "libPkg.C.Native.dylib.funkeabi";
	WriteFileText(matching, "schema=1\r\nboundary=engine_cpp\r\nengine_sha256=" + unsignedSha + "\r\n");
	WriteFileText(foreign, "schema=1\nboundary=engine_cpp\nengine_sha256=" + otherSha + "\n");
	WriteFileText(standalone, "schema=1\nboundary=standalone_c\n");
	const std::string foreignBefore = ReadFileText(foreign);
	const std::string standaloneBefore = ReadFileText(standalone);

	// The fake codesign rewrites the engine on --deep, like the real one; the shallow re-seal must come after the
	// restamp and must not touch the engine again.
	std::vector<std::string> calls;
	std::string sidecarAtReseal;
	const GameBuilder::CodesignRunner codesign = [&](const std::vector<std::string>& arguments, std::string&) {
		const bool deep = std::find(arguments.begin(), arguments.end(), "--deep") != arguments.end();
		calls.push_back(deep ? "deep" : "shallow");
		if (deep) WriteFileText(engine, "signed engine");
		else sidecarAtReseal = ReadFileText(matching);
		return true;
	};
	const auto original = ReadFileText(matching);
	const auto originalEngine = ReadFileText(engine);
	FileTesting::FailNextClose();
	CHECK_FALSE(GameBuilder::SignMacBundleAndStampPackages(bundle, codesign, error));
	CHECK(ReadFileText(matching) == original);
	CHECK(calls == std::vector<std::string>{ "deep" });
	WriteFileText(engine, originalEngine);
	calls.clear();
	error.clear();
	REQUIRE(GameBuilder::SignMacBundleAndStampPackages(bundle, codesign, error));

	std::string signedSha;
	REQUIRE(Hash::Sha256OfFile(engine, signedSha, error));
	REQUIRE(signedSha != unsignedSha);
	CHECK(calls == std::vector<std::string>{ "deep", "shallow" });
	CHECK(ReadFileText(matching) == "schema=1\r\nboundary=engine_cpp\r\nengine_sha256=" + signedSha + "\r\n");
	CHECK(sidecarAtReseal == ReadFileText(matching));
	CHECK(ReadFileText(foreign) == foreignBefore);
	CHECK(ReadFileText(standalone) == standaloneBefore);
	CHECK_FALSE(std::filesystem::exists(matching.string() + ".tmp"));

	// Signing an already signed bundle leaves the engine and sidecars alone: no re-seal needed.
	calls.clear();
	const GameBuilder::CodesignRunner idempotent = [&](const std::vector<std::string>&, std::string&) {
		calls.push_back("sign");
		return true;
	};
	REQUIRE(GameBuilder::SignMacBundleAndStampPackages(bundle, idempotent, error));
	CHECK(calls.size() == 1);
	CHECK(ReadFileText(matching).find(signedSha) != std::string::npos);
}

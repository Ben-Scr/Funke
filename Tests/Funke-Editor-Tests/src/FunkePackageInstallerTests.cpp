#include <doctest/doctest.h>

#include "Editor/FunkePackageInstaller.hpp"
#include "Editor/PackageManifestIndex.hpp"
#include "../../../Funke-UIEditor/src/ProjectPackages.hpp"
#include "Core/EngineModules.hpp"
#include "Project/FunkeProject.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>

namespace {
	class ScopedPackageProject {
	public:
		ScopedPackageProject() {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = std::filesystem::temp_directory_path()
				/ ("funke-package-installer-tests-" + std::to_string(suffix));
			std::filesystem::create_directories(Root / "Packages");
		}

		~ScopedPackageProject() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}

		void Write(std::filesystem::path relativePath, std::string_view content) const {
			const std::filesystem::path path = Root / std::move(relativePath);
			std::filesystem::create_directories(path.parent_path());
			std::ofstream stream(path, std::ios::binary);
			stream << content;
		}

		std::string Read(std::filesystem::path relativePath) const {
			std::ifstream stream(Root / std::move(relativePath), std::ios::binary);
			std::ostringstream content;
			content << stream.rdbuf();
			return content.str();
		}

		std::filesystem::path Root;
	};

	size_t CountOccurrences(std::string_view text, std::string_view needle) {
		size_t count = 0;
		for (size_t offset = 0; (offset = text.find(needle, offset)) != std::string_view::npos;
			offset += needle.size()) {
			++count;
		}
		return count;
	}
}

TEST_CASE("UI package manager rolls back a copied package with unresolved dependencies") {
	using namespace Funke::UIEditor::ProjectPackages;
	ScopedPackageProject fixture;
	fixture.Write("Source/Game.Missing/funke-package.lua", R"(
return { name = "Game.Missing", version = "1.0.0", dependencies = { "Game.Absent" }, modules = { "Funke.2D" } }
)");
	fixture.Write("Packages/FunkePackages.props", "old references");
	fixture.Write("Demo.csproj", "<Project>\n</Project>\n");
	Funke::FunkeProject project;
	project.Name = "Demo";
	project.RootDirectory = fixture.Root.string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.PackagesDirectory = (fixture.Root / "Packages").string();
	project.CsprojPath = (fixture.Root / "Demo.csproj").string();
	project.Modules = { "Funke.3D" };
	REQUIRE(project.Save());
	const std::string before = fixture.Read("project.json");
	Change change(project, { Action::Local, (fixture.Root / "Source/Game.Missing").string() });
	std::string error;
	REQUIRE(change.Poll(project, error));
	CAPTURE(error);
	CHECK(error.find("Game.Absent") != std::string::npos);
	CHECK(project.Packages.empty());
	CHECK(project.Modules == std::vector<std::string>{ "Funke.3D" });
	CHECK(fixture.Read("project.json") == before);
	CHECK(fixture.Read("Demo.csproj") == "<Project>\n</Project>\n");
	CHECK(fixture.Read("Packages/FunkePackages.props") == "old references");
	CHECK_FALSE(std::filesystem::exists(fixture.Root / "Packages/Game.Missing"));
	CHECK_FALSE(std::filesystem::exists(fixture.Root / "packages-lock.json"));
}

TEST_CASE("UI package manager protects dependencies and keeps source files on removal") {
	using namespace Funke::UIEditor::ProjectPackages;
	ScopedPackageProject fixture;
	fixture.Write("Packages/Game.Base/funke-package.lua", R"(return { name = "Game.Base", version = "1.0.0" })");
	fixture.Write("Packages/Game.Client/funke-package.lua",
		R"(return { name = "Game.Client", version = "1.0.0", dependencies = { "Game.Base" } })");
	Funke::FunkeProject project;
	project.Name = "Demo";
	project.RootDirectory = fixture.Root.string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.PackagesDirectory = (fixture.Root / "Packages").string();
	project.Packages = { "Game.Base", "Game.Client" };
	REQUIRE(project.Save());
	REQUIRE(Installer::UpdateLock(project));
	const std::string before = fixture.Read("packages-lock.json");
	std::string error;
	Change refused(project, { Action::Remove, "Game.Base" });
	REQUIRE(refused.Poll(project, error));
	CHECK(error.find("Game.Client") != std::string::npos);
	CHECK(fixture.Read("packages-lock.json") == before);
	Change remove(project, { Action::Remove, "Game.Client" });
	REQUIRE(remove.Poll(project, error));
	CHECK(error.empty());
	CHECK(project.Packages == std::vector<std::string>{ "Game.Base" });
	CHECK(fixture.Read("packages-lock.json").find("Game.Client") == std::string::npos);
	CHECK(std::filesystem::exists(fixture.Root / "Packages/Game.Client/funke-package.lua"));
}

TEST_CASE("Package reference props prefer isolated workspace outputs") {
	ScopedPackageProject fixture;
	fixture.Write("Packages/Game.Managed/funke-package.lua", R"(
return {
    name = "Game.Managed",
    version = "1.0.0",
    layers = {
        csharp = { sources = { "Source/**.cs" } },
    },
}
)");
	fixture.Write("Packages/Game.NativeOnly/funke-package.lua", R"(
return {
    name = "Game.NativeOnly",
    version = "1.0.0",
    layers = {
        native = { sources = { "Source/**.cpp" } },
    },
}
)");
	fixture.Write("Demo.csproj", "<Project>\n</Project>\n");

	Funke::FunkeProject project;
	project.RootDirectory = fixture.Root.string();
	project.PackagesDirectory = (fixture.Root / "Packages").string();
	project.CsprojPath = (fixture.Root / "Demo.csproj").string();
	project.Packages = { "Game.Managed", "Game.NativeOnly" };

	Funke::FunkePackageInstaller::RegeneratePackageReferences(project);
	Funke::FunkePackageInstaller::RegeneratePackageReferences(project);

	const std::string props = fixture.Read("Packages/FunkePackages.props");
	const std::string workspaceAssembly =
		"$(MSBuildThisFileDirectory)../.funke/build/packages/bin/$(Configuration)-$(FunkePackageSystem)-$(FunkePackageArch)/Pkg.Game.Managed/Pkg.Game.Managed.dll";
	const std::string prebuiltAssembly =
		"$(MSBuildThisFileDirectory)Game.Managed/Bin/$(FunkePackagePlatform)-$(FunkePackageBinArch)/Pkg.Game.Managed.dll";
	const std::string portableAssembly =
		"$(MSBuildThisFileDirectory)Game.Managed/Bin/Windows-x64/Pkg.Game.Managed.dll";

	CHECK(props.find("<Reference Include=\"Pkg.Game.Managed\"") != std::string::npos);
	CHECK(props.find("$([MSBuild]::IsOSPlatform('OSX'))") != std::string::npos);
	CHECK(props.find(workspaceAssembly) != std::string::npos);
	CHECK(props.find(prebuiltAssembly) != std::string::npos);
	// Later HintPaths win: workspace build, then this host's prebuilt, then the CPU-neutral Windows one.
	CHECK(props.find("<HintPath>" + portableAssembly + "</HintPath>")
		< props.find(">" + prebuiltAssembly + "</HintPath>"));
	CHECK(props.find(">" + prebuiltAssembly + "</HintPath>")
		< props.find(">" + workspaceAssembly + "</HintPath>"));
	// IDEs evaluate Debug while the editor builds Release: another configuration's build still resolves,
	// and the active configuration's build wins when both exist.
	const std::string releaseAssembly =
		"$(MSBuildThisFileDirectory)../.funke/build/packages/bin/Release-$(FunkePackageSystem)-$(FunkePackageArch)/Pkg.Game.Managed/Pkg.Game.Managed.dll";
	CHECK(props.find("Or Exists('" + releaseAssembly + "')") != std::string::npos);
	CHECK(props.find(">" + prebuiltAssembly + "</HintPath>")
		< props.find(">" + releaseAssembly + "</HintPath>"));
	CHECK(props.find(">" + releaseAssembly + "</HintPath>")
		< props.find(">" + workspaceAssembly + "</HintPath>"));
	CHECK(props.find("Pkg.Game.NativeOnly") == std::string::npos);

	const std::string csproj = fixture.Read("Demo.csproj");
	CHECK(CountOccurrences(csproj, "Packages/FunkePackages.props") == 2);
}

TEST_CASE("Managed-only packages never roll back for missing PackageHost modules") {
	Funke::FunkePackageManifest managed;
	managed.HasCSharpLayer = true;
	CHECK_FALSE(Funke::FunkePackageInstaller::RequiresNativeRuntimeLoad(managed));
	CHECK_FALSE(Funke::FunkePackageInstaller::ShouldRollbackAfterLoad(managed, false));

	Funke::FunkePackageManifest native;
	native.HasNativeLayer = true;
	CHECK(Funke::FunkePackageInstaller::RequiresNativeRuntimeLoad(native));
	CHECK(Funke::FunkePackageInstaller::ShouldRollbackAfterLoad(native, false));
	CHECK_FALSE(Funke::FunkePackageInstaller::ShouldRollbackAfterLoad(native, true));

	Funke::FunkePackageManifest standalone;
	standalone.HasNativeStandaloneLayer = true;
	CHECK(Funke::FunkePackageInstaller::RequiresNativeRuntimeLoad(standalone));
	CHECK(Funke::FunkePackageInstaller::ShouldRollbackAfterLoad(standalone, false));
}

TEST_CASE("Rejected package registration preserves the saved project and references") {
	ScopedPackageProject fixture;
	fixture.Write("Demo.csproj", "<Project>\n</Project>\n");
	fixture.Write("Packages/FunkePackages.props", "preserve references");
	Funke::FunkeProject project;
	project.Name = "RejectedInstall";
	project.RootDirectory = fixture.Root.string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.CsprojPath = (fixture.Root / "Demo.csproj").string();
	project.Packages = { "Existing" };
	REQUIRE(project.Save());
	const std::string before = fixture.Read("project.json");
	const std::string csprojBefore = fixture.Read("Demo.csproj");
	for (const std::string name : { "Missing.Package", "../outside", "C:outside" }) {
		CHECK_FALSE(Funke::FunkePackageInstaller::InstallToProject(project, name).Success);
		CHECK(project.Packages == std::vector<std::string>{ "Existing" });
		CHECK(fixture.Read("project.json") == before);
		CHECK(fixture.Read("Packages/FunkePackages.props") == "preserve references");
		CHECK(fixture.Read("Demo.csproj") == csprojBefore);
	}
}

TEST_CASE("Installing a package enables the engine modules it needs, and they can't be removed under it") {
	ScopedPackageProject fixture;
	fixture.Write("Packages/Game.Tiles2D/funke-package.lua", R"(
return { name = "Game.Tiles2D", version = "1.0.0", modules = { "Funke.2D" } }
)");
	fixture.Write("Packages/Game.Levels/funke-package.lua", R"(
return { name = "Game.Levels", version = "1.0.0", dependencies = { "Game.Tiles2D" } }
)");
	fixture.Write("Demo.csproj", "<Project>\n</Project>\n");

	Funke::FunkeProject project;
	project.Name = "Demo";
	project.RootDirectory = fixture.Root.string();
	project.PackagesDirectory = (fixture.Root / "Packages").string();
	project.CsprojPath = (fixture.Root / "Demo.csproj").string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.Modules = { "Funke.3D" };
	project.Packages = { "Game.Tiles2D" };

	// Transitive: Game.Levels itself declares no module, its dependency does.
	const auto installed = Funke::FunkePackageInstaller::InstallToProject(project, "Game.Levels");
	REQUIRE_MESSAGE(installed.Success, installed.Message);
	CHECK(installed.EnabledModules == std::vector<std::string>{ "Funke.2D", "Funke.Physics2D" });
	CHECK(project.HasModule("Funke.2D"));
	CHECK(project.HasModule("Funke.Physics2D"));
	CHECK(fixture.Read("project.json").find("Funke.2D") != std::string::npos);

	const auto refused = Funke::FunkePackageInstaller::DisableModule(project, "Funke.2D");
	CHECK_FALSE(refused.Success);
	CHECK(refused.Message.find("Game.Levels") != std::string::npos);
	CHECK(project.HasModule("Funke.2D"));

	CHECK_FALSE(Funke::FunkePackageInstaller::EnableModule(project, "Funke.4D").Success);
	CHECK(Funke::FunkePackageInstaller::DisableModule(project, "Funke.3D").Success);
	CHECK_FALSE(project.HasModule("Funke.3D"));
	CHECK(Funke::FunkePackageInstaller::EnableModule(project, "Funke.3D").Success);
	CHECK(project.HasModule("Funke.3D"));
}

TEST_CASE("A package with a C# layer enables C# scripting and keeps it from being switched off") {
	ScopedPackageProject fixture;
	fixture.Write("Packages/Game.Managed/funke-package.lua", R"(
return { name = "Game.Managed", version = "1.0.0", layers = { csharp = { sources = { "src" } } } }
)");
	fixture.Write("Demo.csproj", "<Project>\n</Project>\n");

	Funke::FunkeProject project;
	project.Name = "Demo";
	project.RootDirectory = fixture.Root.string();
	project.PackagesDirectory = (fixture.Root / "Packages").string();
	project.CsprojPath = (fixture.Root / "Demo.csproj").string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.Modules = { "Funke.2D", "Funke.Scripting.Bolt" };

	REQUIRE(Funke::FunkePackageInstaller::DisableModule(project, "Funke.Scripting.Bolt").Success);
	CHECK_FALSE(project.HasModule("Funke.Scripting.Bolt"));

	const auto installed = Funke::FunkePackageInstaller::InstallToProject(project, "Game.Managed");
	REQUIRE_MESSAGE(installed.Success, installed.Message);
	CHECK(installed.EnabledModules == std::vector<std::string>{ "Funke.Scripting.CSharp" });
	CHECK(project.HasModule("Funke.Scripting.CSharp"));

	const auto refused = Funke::FunkePackageInstaller::DisableModule(project, "Funke.Scripting.CSharp");
	CHECK_FALSE(refused.Success);
	CHECK(refused.Message.find("Game.Managed") != std::string::npos);
	CHECK(project.HasModule("Funke.Scripting.CSharp"));
}

TEST_CASE("Module enablement rejects unknown or uncompiled IDs without changing the project") {
	ScopedPackageProject fixture;
	Funke::FunkeProject project;
	project.Name = "ModuleValidation";
	project.RootDirectory = fixture.Root.string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.Modules.clear();
	REQUIRE(project.Save());
	const std::string original = fixture.Read("project.json");
	for (const std::string& id : { "Funke.3d", "Funke.2D", "Funke.3D" }) {
		const auto status = Funke::EngineModules::GetStatus(id, project.Modules);
		if (status == Funke::EngineModules::Status::Disabled) continue;
		const auto result = Funke::FunkePackageInstaller::EnableModule(project, id);
		CHECK_FALSE(result.Success);
		CHECK(result.Message == Funke::EngineModules::GetStatusMessage(id, status));
		CHECK(result.EnabledModules.empty());
		CHECK(project.Modules.empty());
		CHECK(fixture.Read("project.json") == original);
	}
}

TEST_CASE("Physics module installation enables its dimension and prevents removing that dependency") {
	ScopedPackageProject fixture;
	Funke::FunkeProject project;
	project.Name = "PhysicsModules";
	project.RootDirectory = fixture.Root.string();
	project.ProjectFilePath = (fixture.Root / "project.json").string();
	project.Modules.clear();
	REQUIRE(project.Save());
	const auto installed = Funke::FunkePackageInstaller::EnableModule(project, "Funke.Physics3D");
	REQUIRE_MESSAGE(installed.Success, installed.Message);
	CHECK(project.Modules == std::vector<std::string>{ "Funke.3D", "Funke.Physics3D" });
	CHECK_FALSE(Funke::FunkePackageInstaller::DisableModule(project, "Funke.3D").Success);
	CHECK(Funke::FunkePackageInstaller::DisableModule(project, "Funke.Physics3D").Success);
	CHECK(project.Modules == std::vector<std::string>{ "Funke.3D" });
}

TEST_CASE("Packages of a project stay project packages when the tools run inside the project") {
	ScopedPackageProject fixture;
	fixture.Write("Packages/Game.Ads/funke-package.lua", R"(
return {
    name = "Game.Ads",
    version = "1.0.0",
    layers = { csharp = { sources = { "Source/**.cs" } } },
    android = {
        maven = { "com.example:lib:1.0.0" },
        placeholders = { appId = "test" },
    },
}
)");
	const std::filesystem::path previous = std::filesystem::current_path();
	std::filesystem::current_path(fixture.Root);
	const auto manifests = Funke::FunkePackageInstaller::EnumerateAll(fixture.Root.generic_string() + "/");
	std::filesystem::current_path(previous);

	const auto found = std::find_if(manifests.begin(), manifests.end(),
		[](const Funke::FunkePackageManifest& manifest) { return manifest.Name == "Game.Ads"; });
	REQUIRE(found != manifests.end());
	CHECK_FALSE(found->IsEngine);
	CHECK(found->HasCSharpLayer);
	CHECK(std::count_if(manifests.begin(), manifests.end(),
		[](const Funke::FunkePackageManifest& manifest) { return manifest.Name == "Game.Ads"; }) == 1);
}

TEST_CASE("Project package versions override bundled engine packages") {
	ScopedPackageProject engine;
	ScopedPackageProject project;
	engine.Write("packages/Game.Shared/funke-package.lua",
		R"(return { name = "Game.Shared", version = "1.0.0", layers = { csharp = { sources = { "Source/**.cs" } } } })");
	project.Write("Packages/Game.Shared/funke-package.lua",
		R"(return { name = "Game.Shared", version = "2.0.0", layers = { csharp = { sources = { "Source/**.cs" } } } })");
	const std::filesystem::path previous = std::filesystem::current_path();
	std::filesystem::current_path(engine.Root);
	const auto manifests = Funke::FunkePackageInstaller::EnumerateAll(project.Root.generic_string());
	std::filesystem::current_path(previous);
	const auto found = std::find_if(manifests.begin(), manifests.end(),
		[](const Funke::FunkePackageManifest& manifest) { return manifest.Name == "Game.Shared"; });
	REQUIRE(found != manifests.end());
	CHECK_FALSE(found->IsEngine);
	CHECK(found->Version == "2.0.0");
	CHECK(std::count_if(manifests.begin(), manifests.end(),
		[](const Funke::FunkePackageManifest& manifest) { return manifest.Name == "Game.Shared"; }) == 1);
}

TEST_CASE("Package resolver conversion preserves project overrides and duplicate diagnostics") {
	Funke::FunkePackageManifest engine;
	engine.Name = "Game.Shared";
	engine.Version = "1.0.0";
	engine.IsEngine = true;
	engine.PackageDir = "engine/packages/Game.Shared";
	Funke::FunkePackageManifest project = engine;
	project.Version = "2.0.0";
	project.IsEngine = false;
	project.PackageDir = "project/Packages/Game.Shared";
	const auto converted = Funke::FunkePackageInstaller::ToPackageManifests({ engine, project });
	REQUIRE(converted.size() == 1);
	CHECK(converted.front().VersionText == "2.0.0");
	CHECK(converted.front().PackageDir == project.PackageDir);

	Funke::FunkePackageManifest duplicate = project;
	duplicate.PackageDir = "project/Packages/Game.OtherFolder";
	const auto duplicates = Funke::FunkePackageInstaller::ToPackageManifests({ engine, project, duplicate });
	REQUIRE(duplicates.size() == 2);
	const auto resolution = Funke::ResolvePackages(duplicates, { "Game.Shared" }, Funke::GetEngineCompatibilityVersion());
	CHECK_FALSE(resolution.GetMessages("Game.Shared").empty());
}

TEST_CASE("Module labels follow project overrides, selection changes and manifest replacement") {
	using namespace Funke;
	FunkePackageManifest engine;
	engine.Name = "Game.Base";
	engine.IsEngine = true;
	engine.Modules = { "Funke.2D" };
	auto local = engine;
	local.IsEngine = false;
	local.Modules = { "Funke.3D" };
	FunkePackageManifest top;
	top.Name = "Game.Top";
	top.Dependencies.push_back({ "Game.Base" });

	PackageManifestIndex index;
	index.Reset({ engine, local, top });
	REQUIRE(index.Find("Game.Base"));
	CHECK(index.Find("Game.Base")->IsEngine);
	CHECK_FALSE(index.Find("Game.Absent"));
	index.UpdateInstalled({ "Game.Top", "Game.Base" });
	CHECK(index.DependentNames("Funke.2D").empty());
	CHECK(index.DependentNames("Funke.3D") == "Game.Top, Game.Base");
	index.UpdateInstalled({ "Game.Top" });
	CHECK(index.DependentNames("Funke.3D") == "Game.Top");
	index.Reset({ engine, top });
	index.UpdateInstalled({ "Game.Top" });
	CHECK(index.DependentNames("Funke.3D").empty());
	CHECK(index.DependentNames("Funke.2D") == "Game.Top");
	index.UpdateInstalled({});
	CHECK(index.DependentNames("Funke.2D").empty());
}

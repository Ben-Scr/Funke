#pragma once

#include "Project/FunkeProject.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	struct ProjectTemplate;

	// Project creation and package / solution builds. Editor, Launcher and CLI only: games never link Funke-Tooling.
	struct ProjectTooling {
		using CreateProgressCallback = FunkeProject::CreateProgressCallback;

		// Scene JSON written as the startup scene of a new project without a template: no entities or systems.
		static Json::Value BuildStarterScene(const std::string& sceneName);
		// Scene JSON for a scene the user creates: a camera to see through, plus a directional light in 3D.
		static Json::Value BuildDefaultScene(const std::string& sceneName, bool threeD);
		static FunkeProject Create(const std::string& name, const std::string& parentDir,
			const CreateProgressCallback& progressCallback = {});
		static FunkeProject Create(const std::string& name, const std::string& parentDir,
			const std::string& directoryName, const CreateProgressCallback& progressCallback = {});
		// Null template = the built-in 2D starter; otherwise the template's Assets/ and modules are used, plus its
		// project.json settings, BuildProfiles/, native sources and local packages when the template has them.
		static FunkeProject Create(const std::string& name, const std::string& parentDir,
			const std::string& directoryName, const ProjectTemplate* projectTemplate,
			const CreateProgressCallback& progressCallback = {});
		// Deep-copies an existing project to a new name/location. Inherits every
		// setting, rewrites the name-bound files (project.json, .csproj/.sln
		// rename + .sln/.vscode contents), and skips build artifacts
		// (bin/obj/.vs/Builds/NativeScripts/build, package intermediates, .NET trim cache,
		// *.user) and .git. Throws on failure.
		static FunkeProject Duplicate(const std::string& sourceRootDir, const std::string& newName,
			const std::string& parentDir, const std::string& directoryName,
			const CreateProgressCallback& progressCallback = {});

		// AGENTS.md for coding agents working in a project: how to look up the API and check their work.
		static std::string BuildAgentGuide(const std::string& projectName);
		// Writes <root>/AGENTS.md. An existing file is the user's and is left alone (returns true).
		static bool WriteAgentGuide(const FunkeProject& project);

		static std::string GetPremakePath();
		// make for the gmake workspaces on Linux / macOS: GNU make (gmake) when installed on macOS, else make.
		static std::string GetMakeProgram();

		struct RegenerateResult {
			bool   Succeeded = false;
			int    ExitCode = -1;
			std::string Output;
		};
		static RegenerateResult RegenerateSolutionForProject(const std::string& projectRootDir);

		// MSBuild 18+: the .NET 10 SDK rejects older MSBuild, so solution builds that include the C# projects need it.
		static std::string GetMSBuildPath();
		// For native-only .vcxproj builds (game runtimes): VS 2022, whose v143 headers the engine PCHs are built with.
		// FUNKE_MSBUILD overrides; falls back to GetMSBuildPath().
		static std::string GetNativeMSBuildPath();

		// IMPORTANT: builds the whole solution; locked DLLs (e.g. Funke-Engine.dll already loaded) cause LNK1104. Use BuildNativeProjects for single projects.
		struct BuildResult {
			bool   Succeeded = false;
			int    ExitCode = -1;
			std::string Output;
		};
		static BuildResult BuildSolution(const std::string& configuration = "Debug",
			const std::string& platform = "x64");

		// Builds .vcxproj files of the engine checkout in one MSBuild run, so what they share compiles once. All of them
		// must go through the same MSBuild: another one uses its own object folder and links a different engine DLL.
		static BuildResult BuildNativeProjects(const std::vector<std::filesystem::path>& projects,
			const std::string& configuration, const std::string& platform = "x64");
		static RegenerateResult RegeneratePackageWorkspaceForProject(const std::string& projectRootDir);
		// A stale inspection bypasses the open cache. Reuse must still match the target process's engine.
		static BuildResult PrepareProjectPackages(const FunkeProject& project,
			const std::string& configuration, const std::string& platform = "x64",
			const CreateProgressCallback& progressCallback = {}, std::string_view staleForEngine = {});
		// progressCallback gets 0..1 and the package layer being built. managedOnly builds just the C# layers: exports
		// to Web, Android and iOS build their native layers for the target and need no host binaries.
		static BuildResult BuildProjectPackages(const std::string& projectRootDir,
			const std::string& configuration = "Debug",
			const std::string& platform = "x64",
			const CreateProgressCallback& progressCallback = {}, bool managedOnly = false);

		static std::vector<std::string> EnumerateProjectLocalPackages(const std::string& projectRoot);

		struct AutomateResult {
			RegenerateResult Regenerate;
			BuildResult      Build;
			bool             RanBuild = false; // false if regen errored or no MSBuild
		};
		static AutomateResult AutomateForProject(const std::string& projectRootDir,
			const std::string& configuration = "Debug",
			const std::string& platform = "x64",
			const CreateProgressCallback& progressCallback = {});
	};
}

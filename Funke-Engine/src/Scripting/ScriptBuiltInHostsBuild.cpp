#include "pch.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Project/NativeScriptSources.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ManagedScriptCompiler.hpp"
#include "Core/EngineModules.hpp"
#include "Core/Log.hpp"
#include "Core/Application.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cctype>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include "Core/Platform.hpp"
#include "Utils/StringHelper.hpp"

#if defined(FNK_PLATFORM_WINDOWS)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Funke {
	using namespace ScriptSystemInternal;

	namespace ScriptSystemInternal {
		std::filesystem::path NormalizeNativePath(std::filesystem::path path)
		{
			std::error_code ec;
			if (std::filesystem::exists(path)) {
				const std::filesystem::path canonicalPath = std::filesystem::weakly_canonical(path, ec);
				if (!ec) {
					return canonicalPath;
				}
			}

			return path.lexically_normal();
		}

		bool IsTaskRunning(const std::shared_ptr<ScriptSystemProcessTaskState>& task)
		{
			return task && !task->Completed.load(std::memory_order_acquire);
		}
	}

	namespace {
		std::string GetActiveNativeBuildConfig()
		{
			return FunkeProject::GetActiveBuildConfiguration();
		}

		std::string TrimWhitespace(std::string value)
		{
			const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
				return std::isspace(ch) != 0;
			});
			const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
				return std::isspace(ch) != 0;
			}).base();

			if (first >= last) {
				return {};
			}

			return std::string(first, last);
		}

#if defined(FNK_PLATFORM_WINDOWS)
		std::optional<std::filesystem::path> NormalizeExecutablePath(std::filesystem::path candidate, const char* executableName)
		{
			if (candidate.empty()) {
				return std::nullopt;
			}

			std::error_code ec;
			if (std::filesystem::is_directory(candidate, ec) && !ec) {
				candidate /= executableName;
			}

			ec.clear();
			if (!std::filesystem::is_regular_file(candidate, ec) || ec) {
				return std::nullopt;
			}

			ec.clear();
			const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, ec);
			return ec ? candidate.lexically_normal() : canonical;
		}

		std::optional<std::filesystem::path> GetEnvironmentExecutablePath(const char* variableName, const char* executableName)
		{
			const char* value = std::getenv(variableName);
			if (value == nullptr || value[0] == '\0') {
				return std::nullopt;
			}

			return NormalizeExecutablePath(std::filesystem::path(value), executableName);
		}

		std::optional<std::filesystem::path> SearchExecutableOnPath(const char* executableName)
		{
			char stackBuffer[MAX_PATH]{};
			char* filePart = nullptr;
			DWORD length = SearchPathA(nullptr, executableName, nullptr, MAX_PATH, stackBuffer, &filePart);
			if (length > 0 && length < MAX_PATH) {
				return NormalizeExecutablePath(std::filesystem::path(stackBuffer), executableName);
			}

			if (length >= MAX_PATH) {
				std::string dynamicBuffer(static_cast<size_t>(length) + 1, '\0');
				length = SearchPathA(nullptr, executableName, nullptr,
					static_cast<DWORD>(dynamicBuffer.size()), dynamicBuffer.data(), &filePart);
				if (length > 0 && length < dynamicBuffer.size()) {
					dynamicBuffer.resize(length);
					return NormalizeExecutablePath(std::filesystem::path(dynamicBuffer), executableName);
				}
			}

			return std::nullopt;
		}

		void AppendCMakeCandidate(std::vector<std::filesystem::path>& candidates,
			const char* environmentVariable,
			const std::filesystem::path& relativePath)
		{
			const char* root = std::getenv(environmentVariable);
			if (root == nullptr || root[0] == '\0') {
				return;
			}

			candidates.emplace_back(std::filesystem::path(root) / relativePath);
		}

		std::optional<std::filesystem::path> ResolveVisualStudioCMakeWithVswhere()
		{
			const char* programFilesX86 = std::getenv("ProgramFiles(x86)");
			if (programFilesX86 == nullptr || programFilesX86[0] == '\0') {
				return std::nullopt;
			}

			const std::filesystem::path vswherePath =
				std::filesystem::path(programFilesX86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
			auto normalizedVswhere = NormalizeExecutablePath(vswherePath, "vswhere.exe");
			if (!normalizedVswhere) {
				return std::nullopt;
			}

			Process::Result result = Process::Run({
				normalizedVswhere->string(),
				"-latest",
				"-requires", "Microsoft.VisualStudio.Component.VC.CMake.Project",
				"-property", "installationPath"
			});

			if (!result.Succeeded()) {
				return std::nullopt;
			}

			const std::string installPath = TrimWhitespace(result.Output);
			if (installPath.empty()) {
				return std::nullopt;
			}

			return NormalizeExecutablePath(
				std::filesystem::path(installPath) / "Common7" / "IDE" / "CommonExtensions" /
					"Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe",
				"cmake.exe");
		}

		std::optional<std::string> ResolveCMakeExecutable()
		{
			static std::optional<std::string> cachedCMakeExecutable;
			if (cachedCMakeExecutable) {
				return cachedCMakeExecutable;
			}

			for (const char* variableName : { "FUNKE_CMAKE_PATH", "CMAKE_COMMAND", "CMAKE_EXE" }) {
				if (auto path = GetEnvironmentExecutablePath(variableName, "cmake.exe")) {
					cachedCMakeExecutable = Path::ToUtf8(*path);
					return cachedCMakeExecutable;
				}
			}

			if (auto path = SearchExecutableOnPath("cmake.exe")) {
				cachedCMakeExecutable = Path::ToUtf8(*path);
				return cachedCMakeExecutable;
			}

			if (auto path = ResolveVisualStudioCMakeWithVswhere()) {
				cachedCMakeExecutable = Path::ToUtf8(*path);
				return cachedCMakeExecutable;
			}

			std::vector<std::filesystem::path> candidates;
			AppendCMakeCandidate(candidates, "ProgramFiles", std::filesystem::path("CMake") / "bin" / "cmake.exe");
			AppendCMakeCandidate(candidates, "ProgramFiles(x86)", std::filesystem::path("CMake") / "bin" / "cmake.exe");

			for (const char* version : { "2022", "2019" }) {
				for (const char* edition : { "Enterprise", "Professional", "Community", "BuildTools" }) {
					AppendCMakeCandidate(candidates, "ProgramFiles",
						std::filesystem::path("Microsoft Visual Studio") / version / edition / "Common7" /
							"IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe");
					AppendCMakeCandidate(candidates, "ProgramFiles(x86)",
						std::filesystem::path("Microsoft Visual Studio") / version / edition / "Common7" /
							"IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe");
				}
			}

			for (const std::filesystem::path& candidate : candidates) {
				if (auto path = NormalizeExecutablePath(candidate, "cmake.exe")) {
					cachedCMakeExecutable = Path::ToUtf8(*path);
					return cachedCMakeExecutable;
				}
			}

			return std::nullopt;
		}
#else
		std::optional<std::string> ResolveCMakeExecutable()
		{
			return std::string("cmake");
		}
#endif

		using ScriptProcessTasks::LaunchTask;

		bool NativeBuildNeedsConfigure(const std::filesystem::path& nativeProjectDirectory, const std::filesystem::path& buildDirectory)
		{
			std::error_code ec;
			const std::filesystem::path cachePath = buildDirectory / "CMakeCache.txt";
			if (!std::filesystem::exists(cachePath, ec) || ec) {
				return true;
			}

			const auto cacheWriteTime = std::filesystem::last_write_time(cachePath, ec);
			if (ec) {
				return true;
			}

			for (const char* name : { "CMakeLists.txt", "FunkeNativeScripts.cmake" }) {
				ec.clear();
				const auto writeTime = std::filesystem::last_write_time(nativeProjectDirectory / name, ec);
				if (!ec && writeTime > cacheWriteTime) return true;
			}
			return false;
		}
	}

	void ScriptSystem::PollScriptDefines()
	{
		if (!Application::IsEditor() || m_SandboxProjectPath.empty() || m_RebuildTask) return;
		const auto now = std::chrono::steady_clock::now();
		if (now - m_LastDefinesPoll < std::chrono::seconds(1)) return;
		m_LastDefinesPoll = now;
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return;
		const std::string defines = FunkeProject::BuildManagedDefineConstants("FUNKE_EDITOR");
		if (defines == m_ScriptDefines) return;

		// IntelliSense follows too; a profile edited in the Build Profiles panel does not save project.json.
		(void)project->WriteManagedDefinesProps();
		const FunkeProject::EditorScriptTarget target = project->GetEditorScriptTarget();
		FNK_INFO_TAG("ScriptSystem", "C# defines changed: scripts now compile as {}{}.",
			FunkeBuildProfile::PlatformDisplayName(target.Platform),
			target.ProfileName.empty() ? std::string() : " (build profile '" + target.ProfileName + "')");
		RebuildAndReloadScripts();
	}

	void ScriptSystem::RebuildAndReloadScripts(const std::vector<std::string>* changedPaths)
	{
		// Drop rebuilds during shutdown — late watcher events would lock the .dll mid-teardown.
		if (Application::IsShuttingDown()) {
			m_RebuildQueued = false;
			return;
		}
		if (changedPaths) {
			m_ManagedChangedPaths.insert(m_ManagedChangedPaths.end(), changedPaths->begin(), changedPaths->end());
		}
		else {
			m_ManagedSourceRescanRequired = true;
		}
		if (m_RebuildTask) {
			m_RebuildQueued = true;
			return;
		}
		if (m_SandboxProjectPath.empty()) {
			m_RebuildQueued = false;
			if (ProjectManager::GetCurrentProject()) {
				m_ManagedRebuildError.clear();
				return;
			}
			m_ManagedRebuildError = "Cannot rebuild C# scripts: managed project path is not configured.";
			FNK_ERROR_TAG("ScriptSystem", "Cannot rebuild C# scripts: managed project path is not configured.");
			return;
		}

		FNK_INFO_TAG("ScriptSystem", "Rebuilding C# scripts...");
		m_ManagedRebuildError.clear();
		const std::string sandboxProjectPath = m_SandboxProjectPath;
		// Snapshot FunkeProject statics on the main thread so the worker
		// can't race with a project reload that mutates them mid-build (M9).
		const std::string buildConfig = FunkeProject::GetActiveBuildConfiguration();
		if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
			m_ManagedBuildOutputPath = project->GetUserAssemblyOutputPath(buildConfig);
		}
		else {
			m_ManagedBuildOutputPath = m_UserAssemblyPath;
		}
		const char* primarySymbol = Application::IsEditor() ? "FUNKE_EDITOR" : "FUNKE_BUILD";
		const std::string defineConstants = FunkeProject::BuildManagedDefineConstants(primarySymbol);
		m_ScriptDefines = defineConstants;
		m_BuildingScriptDefines = defineConstants;
		const std::string defineConstantsArg = "-p:DefineConstants=" + defineConstants;
		// Codegen stays disabled: the running native layout cannot change during managed hot reload.
		const char* codegenArg = "-p:FunkeCodegenEnabled=false";
		const bool inProcess = ManagedScriptCompiler::EnsureLoaded();
		ManagedScriptCompiler::Request compileRequest{
			sandboxProjectPath, buildConfig, { codegenArg, defineConstantsArg }, m_ManagedBuildOutputPath };
		compileRequest.ChangedPaths = std::move(m_ManagedChangedPaths);
		compileRequest.RescanSources = m_ManagedSourceRescanRequired;
		m_ManagedChangedPaths.clear();
		m_ManagedSourceRescanRequired = false;
		m_RebuildTask = LaunchTask([sandboxProjectPath, buildConfig, defineConstantsArg, codegenArg, inProcess, compileRequest]() {
			if (inProcess) {
				const ManagedScriptCompiler::Result compiled = ManagedScriptCompiler::Compile(compileRequest);
				if (compiled.Status == ManagedScriptCompiler::Status::Compiled) {
					FNK_INFO_TAG("ScriptSystem", "C# scripts compiled {} in {:.0f} ms{}", compiled.FullBuild ? "with MSBuild" : "in-process", compiled.ElapsedMs,
						compiled.Evaluated ? " (project re-evaluated)" : "");
					Process::Result result;
					result.ExitCode = 0;
					result.Output = compiled.Diagnostics;
					return result;
				}
				if (compiled.Status == ManagedScriptCompiler::Status::Failed) {
					Process::Result result;
					result.ExitCode = 1;
					result.Output = compiled.Diagnostics;
					return result;
				}
				FNK_INFO_TAG("ScriptSystem", "Running dotnet build: {}", compiled.Message);
			}
			return Process::Run({
				"dotnet",
				"build",
				sandboxProjectPath,
				"-c", buildConfig,
				"--nologo",
				"-v", "q",
				"-nodeReuse:false",
				"-p:UseSharedCompilation=false",
				codegenArg,
				defineConstantsArg
			}, {}, std::chrono::minutes(5));
		});
	}

	Process::Result ScriptSystem::BuildNativeScripts(const std::string& projectDirectory,
		const std::string& targetName, const std::string& configuration, const std::string& profile,
		const std::string& buildFolder, const std::vector<std::string>& configureOptions)
	{
		const std::filesystem::path buildDirectory = Path::FromUtf8(projectDirectory) / buildFolder;
		const auto cmake = ResolveCMakeExecutable();
		if (!cmake) {
			Process::Result result{};
			result.Output = "CMake was not found. Install the Visual Studio C++ CMake tools, add cmake to PATH, or set FUNKE_CMAKE_PATH.";
			return result;
		}
		Process::Result configureResult{};
		if (!configureOptions.empty() || NativeBuildNeedsConfigure(Path::FromUtf8(projectDirectory), buildDirectory)) {
			std::vector<std::string> command = {
				*cmake, "-B", Path::ToUtf8(buildDirectory), "-S", projectDirectory,
				"-DCMAKE_BUILD_TYPE=" + configuration, "-DFUNKE_BUILD_PROFILE=" + profile
			};
#ifdef FNK_PLATFORM_WINDOWS
			if (!std::filesystem::exists(buildDirectory / "CMakeCache.txt") && !std::getenv("CMAKE_GENERATOR")) {
				if (const char* programFiles = std::getenv("ProgramFiles(x86)")) {
					const auto vswhere = Path::FromUtf8(programFiles) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
					if (std::filesystem::exists(vswhere)) {
						const auto visualStudio = Process::Run({ Path::ToUtf8(vswhere), "-latest", "-products", "*",
							"-version", "[17.0,18.0)", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
							"-property", "installationPath" }, {}, std::chrono::seconds(15));
						if (visualStudio.Succeeded() && !TrimWhitespace(visualStudio.Output).empty()) {
							command.insert(command.end(), { "-G", "Visual Studio 17 2022", "-T", "v143", "-A",
#if defined(_M_ARM64)
								"ARM64"
#else
								"x64"
#endif
							});
						}
					}
				}
			}
#endif
			command.insert(command.end(), configureOptions.begin(), configureOptions.end());
			configureResult = Process::Run(command, projectDirectory, std::chrono::minutes(5));
			if (!configureResult.Succeeded()) return configureResult;
		}
		std::vector<std::string> command = { *cmake, "--build", Path::ToUtf8(buildDirectory), "--config", configuration,
			"--parallel", std::to_string(std::clamp(std::thread::hardware_concurrency(), 1u, 12u)) };
		if (!targetName.empty()) {
			command.push_back("--target");
			command.push_back(targetName);
		}
		Process::Result result = Process::Run(command, projectDirectory, std::chrono::minutes(5));
		result.Output = configureResult.Output + result.Output;
		return result;
	}

	void ScriptSystem::RebuildAndReloadNativeScripts()
	{
		// See RebuildAndReloadScripts — same shutdown-window race.
		if (Application::IsShuttingDown()) {
			m_NativeRebuildQueued = false;
			return;
		}
		if (m_NativeRebuildTask) {
			m_NativeRebuildQueued = true;
			return;
		}
		if (m_NativeProjectDirectory.empty()) {
			m_NativeRebuildQueued = false;
			return;
		}

		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool hasNativeScriptSources = project
			? project->HasNativeScriptSources()
			: NativeScriptSources::HasSourceFiles(Path::FromUtf8(m_NativeSourceDirectory));

		if (!hasNativeScriptSources) {
			m_NativeRebuildError.clear();
			if (m_NativeHost.IsLoaded()) {
				ForEachLoadedScene([this](Scene& loadedScene) { TeardownNativeScripts(loadedScene); });
				m_NativeHost.UnloadDLL();
				FNK_INFO_TAG("ScriptSystem", "Native script sources removed; unloaded native script DLL");
			}
			return;
		}

		if (project) {
			project->EnsureNativeScriptProjectFiles();
			m_NativeProjectDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeScriptsDir)));
			m_NativeSourceDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeSourceDir)));
			m_NativeTargetName = project->GetNativeScriptTargetName();
		}

		FNK_INFO_TAG("ScriptSystem", "Rebuilding native scripts...");
		m_NativeRebuildError.clear();
		const std::string nativeProjectDirectory = m_NativeProjectDirectory;
		const std::string buildConfig = GetActiveNativeBuildConfig();
		const std::string nativeTargetName = m_NativeTargetName;
		m_NativeRebuildTask = LaunchTask([nativeProjectDirectory, buildConfig, nativeTargetName]() {
			return BuildNativeScripts(nativeProjectDirectory, nativeTargetName, buildConfig);
		});
	}

	bool ScriptSystem::IsScriptRebuildRunning() const
	{
		return IsTaskRunning(m_RebuildTask);
	}

	bool ScriptSystem::IsNativeRebuildRunning() const
	{
		return IsTaskRunning(m_NativeRebuildTask);
	}
} // namespace Funke

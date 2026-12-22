#include "pch.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Project/NativeScriptSources.hpp"
#include "Scripting/ScriptContext.hpp"
#include "Scripting/ScriptSystemInternal.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ManagedScriptCompiler.hpp"
#include "Scripting/ScriptCoreArtifact.hpp"
#include "Core/EngineModules.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/NativeScript.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Components/Tags.hpp"
#include "Core/Log.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/Json.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/PackageAssemblyCopies.hpp"
#include "Project/ProjectManager.hpp"
#include "Core/Platform.hpp"
#include "Utils/StringHelper.hpp"
#include <sstream>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cctype>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>

namespace Funke {
	using namespace ScriptSystemInternal;

	namespace {
		using ProcessTaskState = ScriptSystemProcessTaskState;

		using ScriptProcessTasks::TryTakeTaskResult;

		std::string GetNativeLibraryFilename(const std::string& targetName)
		{
			return Platform::SharedLibraryFileName(targetName);
		}

		std::filesystem::path ResolveProjectNativeDLLPath(const FunkeProject& project)
		{
			return NormalizeNativePath(Path::FromUtf8(project.GetNativeDllPath()));
		}

		std::filesystem::path ResolveStandaloneNativeDLLPath(const std::filesystem::path& executableDirectory)
		{
			return NormalizeNativePath(
				executableDirectory / ".." / "Funke-NativeScripts" / GetNativeLibraryFilename("Funke-NativeScripts"));
		}

		std::vector<std::string> GetManagedWatchPatterns()
		{
			return {
				".cs",
				".csproj",
				".props",
				".targets",
				".sln",
				"global.json"
			};
		}

		std::vector<std::string> BuildManagedWatchTargets(
			const std::filesystem::path& scriptsDirectory,
			const std::filesystem::path& projectFile,
			const std::filesystem::path& solutionFile = {})
		{
			std::vector<std::string> targets;
			auto appendTarget = [&targets](const std::filesystem::path& path) {
				if (!path.empty()) {
					targets.push_back(Path::ToUtf8(path));
				}
			};

			appendTarget(scriptsDirectory);
			appendTarget(projectFile);
			appendTarget(solutionFile);

			const std::filesystem::path projectRoot = projectFile.parent_path();
			if (!projectRoot.empty()) {
				appendTarget(projectRoot / "Directory.Build.props");
				appendTarget(projectRoot / "Directory.Build.targets");
			}

			return targets;
		}

		std::vector<std::string> GetNativeWatchPatterns()
		{
			return {
				".c",
				".cc",
				".cpp",
				".cxx",
				".h",
				".hh",
				".hpp",
				".hxx",
				".inl",
				".ipp",
				".cmake",
				"CMakeLists.txt"
			};
		}

		std::vector<std::string> BuildNativeWatchTargets(
			const std::filesystem::path& projectDirectory,
			const std::filesystem::path& sourceDirectory = {},
			const std::filesystem::path& assetsDirectory = {})
		{
			std::vector<std::string> targets;
			auto appendTarget = [&targets](const std::filesystem::path& path) {
				if (!path.empty()) {
					targets.push_back(Path::ToUtf8(path));
				}
			};

			appendTarget(sourceDirectory);
			appendTarget(assetsDirectory);
			appendTarget(projectDirectory / "Include");
			appendTarget(projectDirectory / "CMakeLists.txt");
			appendTarget(projectDirectory / "FunkeNativeScripts.cmake");

			if (targets.empty()) {
				appendTarget(projectDirectory);
			}

			return targets;
		}

		bool ShouldIgnoreBuildInputDirectory(const std::filesystem::path& directoryPath)
		{
			const std::string name = StringHelper::ToLower(Path::ToUtf8(directoryPath.filename()));
			return name == ".git"
				|| name == ".vs"
				|| name == ".idea"
				|| name == "bin"
				|| name == "bin-int"
				|| name == "obj"
				|| name == "build"
				|| name == "out";
		}

		bool MatchesBuildInputPattern(const std::filesystem::path& filePath, const std::vector<std::string>& patterns)
		{
			if (patterns.empty()) {
				return true;
			}

			const std::string fileName = StringHelper::ToLower(Path::ToUtf8(filePath.filename()));
			const std::string extension = StringHelper::ToLower(Path::ToUtf8(filePath.extension()));

			for (const std::string& pattern : patterns) {
				const std::string normalized = StringHelper::ToLower(pattern);
				if (normalized.empty()) {
					continue;
				}

				if (normalized.front() == '.') {
					if (extension == normalized) {
						return true;
					}
				}
				else if (fileName == normalized) {
					return true;
				}
			}

			return false;
		}

		void UpdateLatestBuildInputTime(
			const std::filesystem::path& filePath,
			std::filesystem::file_time_type& latestWriteTime,
			bool& foundInput)
		{
			std::error_code ec;
			const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(filePath, ec);
			if (ec) {
				return;
			}

			if (!foundInput || writeTime > latestWriteTime) {
				latestWriteTime = writeTime;
				foundInput = true;
			}
		}

		bool TryGetLatestBuildInputTime(
			const std::vector<std::string>& targets,
			const std::vector<std::string>& patterns,
			std::filesystem::file_time_type& latestWriteTime)
		{
			bool foundInput = false;

			for (const std::string& targetString : targets) {
				if (targetString.empty()) {
					continue;
				}

				const std::filesystem::path target(targetString);
				std::error_code ec;
				if (std::filesystem::is_directory(target, ec) && !ec) {
					for (std::filesystem::recursive_directory_iterator it(target, std::filesystem::directory_options::skip_permission_denied, ec), end;
						 it != end;
						 it.increment(ec)) {
						if (ec) {
							ec.clear();
							continue;
						}

						if (it->is_directory(ec)) {
							if (!ec && ShouldIgnoreBuildInputDirectory(it->path())) {
								it.disable_recursion_pending();
							}
							ec.clear();
							continue;
						}

						if (!it->is_regular_file(ec) || ec || !MatchesBuildInputPattern(it->path(), patterns)) {
							ec.clear();
							continue;
						}

						UpdateLatestBuildInputTime(it->path(), latestWriteTime, foundInput);
					}

					continue;
				}

				ec.clear();
				if (!std::filesystem::is_regular_file(target, ec) || ec || !MatchesBuildInputPattern(target, patterns)) {
					continue;
				}

				UpdateLatestBuildInputTime(target, latestWriteTime, foundInput);
			}

			return foundInput;
		}

		bool BuildArtifactIsStale(
			const std::vector<std::string>& inputTargets,
			const std::vector<std::string>& inputPatterns,
			const std::filesystem::path& artifactPath)
		{
			std::filesystem::file_time_type latestInputWriteTime{};
			if (!TryGetLatestBuildInputTime(inputTargets, inputPatterns, latestInputWriteTime)) {
				return false;
			}

			std::error_code ec;
			if (artifactPath.empty() || !std::filesystem::exists(artifactPath, ec) || ec) {
				return true;
			}

			const std::filesystem::file_time_type artifactWriteTime = std::filesystem::last_write_time(artifactPath, ec);
			if (ec) {
				return true;
			}

			return latestInputWriteTime > artifactWriteTime;
		}

		// The Funke-ScriptCore copied next to the game assembly is older than the project's package copy: the engine
		// was rebuilt or updated since the game was last compiled. Loading that assembly is refused ("changed on
		// disk"), and the editor used to stay without scripts until the first script edit; it recompiles instead.
		bool ScriptCoreCopyIsStale(const std::filesystem::path& userAssembly)
		{
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project || project->PackagesDirectory.empty() || userAssembly.empty()) return false;
			const std::filesystem::path packaged = Path::FromUtf8(project->PackagesDirectory) / "Funke-ScriptCore" / ScriptCoreArtifact::DllFilename;
			const std::filesystem::path beside = userAssembly.parent_path() / ScriptCoreArtifact::DllFilename;
			std::error_code ec;
			if (!std::filesystem::exists(packaged, ec) || !std::filesystem::exists(beside, ec)) return false;
			const auto packagedTime = std::filesystem::last_write_time(packaged, ec);
			if (ec) return false;
			const auto besideTime = std::filesystem::last_write_time(beside, ec);
			return !ec && packagedTime > besideTime;
		}

		// A package rebuilt since the last compile left its old Pkg.*.dll beside the game assembly, which loads it from
		// there. The recompile deploys the new one (the compiler's copy-local step).
		bool PackageAssemblyCopiesAreStale(const std::filesystem::path& userAssembly)
		{
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project || userAssembly.empty()) return false;
			const auto stale = PackageAssemblyCopies::FindStale(project->RootDirectory, userAssembly.parent_path(),
				FunkeProject::GetActiveBuildConfiguration());
			if (stale.empty()) return false;
			// Startup asks twice (before loading the assembly, then to start the rebuild).
			static std::filesystem::file_time_type s_Reported{};
			std::error_code ec;
			const auto sourceTime = std::filesystem::last_write_time(stale.front().Source, ec);
			if (ec || sourceTime != s_Reported) {
				s_Reported = sourceTime;
				FNK_INFO_TAG("ScriptSystem", "{} differs from its package build; rebuilding the C# scripts",
					Path::ToUtf8(stale.front().Destination.filename()));
			}
			return true;
		}

		// "<assembly>.defines" holds the C# defines the editor built that assembly with.
		std::string ReadScriptDefinesStamp(const std::string& assemblyPath)
		{
			if (assemblyPath.empty()) return {};
			const std::string stampPath = assemblyPath + ".defines";
			return File::Exists(stampPath) ? File::ReadAllText(stampPath) : std::string();
		}

		void WriteScriptDefinesStamp(const std::string& assemblyPath, const std::string& defines)
		{
			if (assemblyPath.empty() || defines.empty()) return;
			if (!File::WriteAllText(assemblyPath + ".defines", defines)) {
				FNK_WARN_TAG("ScriptSystem", "Could not write the script defines stamp next to '{}'.", assemblyPath);
			}
		}


		std::vector<std::string> GetActiveGlobalSystemClassNames()
		{
			std::vector<std::string> classNames;
			FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project) {
				return classNames;
			}

			for (const auto& registration : project->GlobalSystems) {
				if (registration.Active && !registration.ClassName.empty()) {
					classNames.push_back(registration.ClassName);
				}
			}
			return classNames;
		}

		void InitializeRegisteredGlobalSystems()
		{
			ScriptEngine::InitializeGlobalSystems(GetActiveGlobalSystemClassNames());
		}

		void AbandonTask(std::shared_ptr<ProcessTaskState>& task, std::string_view description)
		{
			if (!task) {
				return;
			}

			const bool stillRunning = !task->Completed.load(std::memory_order_acquire);
			if (stillRunning) {
				task->Abandoned.store(true, std::memory_order_release);
				FNK_CORE_WARN_TAG("ScriptSystem", "{} is still running during teardown; detaching so shutdown stays non-blocking", description);
			}

			task.reset();
		}

		// The refusal ReloadManagedAssemblies reported last. A later successful reload clears only that one,
		// so a compiler error from the last build still blocks Play.
		std::string s_ManagedReloadError;

		// "Script system initialized" is logged once per process, after every host started.
		bool s_ManagedEngineFreshlyInitialized = false;
	}

	bool ScriptSystem::ReloadManagedAssemblies()
	{
		if (!ScriptEngine::IsInitialized()) {
			return false;
		}
		const auto refuse = [](std::string error) {
			s_ManagedReloadError = error;
			m_ManagedRebuildError = std::move(error);
			return false;
		};
		if (!ScriptEngine::PrepareUserAssembly()) {
			return refuse(ScriptEngine::GetLastAssemblyError());
		}

		if (!ScriptEngine::CaptureReloadState()) {
			ScriptEngine::DiscardPreparedAssembly();
			return refuse("Hot reload capture failed; active instances retained.");
		}

		if (!ScriptEngine::PrepareResourceRelease(false)) {
			ScriptEngine::DiscardPreparedAssembly();
			ScriptEngine::ClearReloadState();
			return refuse("Hot reload refused: script jobs are still running.");
		}

		struct ResumeScriptResources {
			~ResumeScriptResources() { ScriptEngine::ResumeResourceScope(false); }
		} resumeScriptResources;

		// Same order as the hot-reload path in OnPreRender: without the teardown,
		// every ScriptInstance keeps a stale non-zero GC handle after the unload, so
		// Update() never recreates it and all managed scripts silently stop running.
		ForEachLoadedScene([](Scene& loadedScene) { TeardownManagedScripts(loadedScene); });
		if (!ScriptEngine::ReloadAssemblies()) {
			ScriptEngine::ClearReloadState();
			const bool retained = ScriptEngine::HasUserAssembly();
			if (retained) InitializeRegisteredGlobalSystems();
			const char* error = retained
				? "User assembly could not be reloaded; scripts continue with the previous working assembly."
				: "User assembly could not be reloaded; managed scripts are unavailable until the next successful build.";
			FNK_ERROR_TAG("ScriptSystem", "{}", error);
			return refuse(error);
		}

		if (!s_ManagedReloadError.empty() && m_ManagedRebuildError == s_ManagedReloadError) m_ManagedRebuildError.clear();
		s_ManagedReloadError.clear();
		InitializeRegisteredGlobalSystems();
		PrefabTemplateCache::Get().InvalidateAll();
		FNK_INFO_TAG("ScriptSystem", "User assembly reloaded");
		return true;
	}

	void ScriptSystem::StartManagedRuntime()
	{
		auto exeDir = Path::FromUtf8(Path::ExecutableDir());
		FunkeProject* project = ProjectManager::GetCurrentProject();

		const bool engineWasFreshlyInitialized = !ScriptEngine::IsInitialized();
		if (engineWasFreshlyInitialized) {
			ScriptEngine::Init();
		}

		// A project without the C# module never starts the .NET runtime, compiles or watches C# sources.
		const bool managedScripting = EngineModules::IsActive(EngineModule::CSharp);
		if (!managedScripting) {
			FNK_INFO_TAG("ScriptSystem", "C# scripting is off for this project ({} is not enabled).", EngineModules::k_IdCSharp);
		}

		if (managedScripting && m_CoreAssemblyPath.empty())
		{
			const std::filesystem::path coreAssembly = ScriptCoreArtifact::FindFirstCompleteDll({
				exeDir,
				exeDir / ".." / "Funke-ScriptCore",
			});
			if (!coreAssembly.empty()) {
				m_CoreAssemblyPath = Path::ToUtf8(coreAssembly);
			}
		}

		if (managedScripting && !ScriptEngine::IsInitialized()) {
			if (!m_CoreAssemblyPath.empty() && std::filesystem::exists(Path::FromUtf8(m_CoreAssemblyPath))) {
				ScriptEngine::LoadCoreAssembly(m_CoreAssemblyPath);
			}
			else {
				// A damaged install used to start with every C# script silently missing.
				static bool s_ReportedMissingCore = false;
				if (!s_ReportedMissingCore) {
					s_ReportedMissingCore = true;
					FNK_ERROR_TAG("ScriptSystem", "C# scripts are disabled: Funke-ScriptCore is missing or incomplete ({}). "
						"It needs Funke-ScriptCore.dll, .runtimeconfig.json and .deps.json; reinstall or re-export the game.",
						m_CoreAssemblyPath.empty() ? Path::ToUtf8(exeDir) : m_CoreAssemblyPath);
				}
			}
		}

		if (managedScripting && m_UserAssemblyPath.empty())
		{
			if (project)
			{
				auto userDll = Path::FromUtf8(project->GetUserAssemblyOutputPath());
				m_UserAssemblyPath = Path::ToUtf8(userDll);
				if (std::filesystem::exists(userDll)) {
					m_UserAssemblyPath = Path::ToUtf8(std::filesystem::canonical(userDll));
				}
				else {
					// Scan bin/<config>/ subdirs: editor and runtime may be built with different configs, so the configured path may miss.
					std::filesystem::path binRoot = Path::FromUtf8(project->RootDirectory) / "bin";
					std::error_code binEc;
					if (std::filesystem::exists(binRoot, binEc) && !binEc) {
						const std::string targetFile = project->Name + ".dll";
						for (const auto& entry : std::filesystem::directory_iterator(binRoot, binEc)) {
							std::error_code itEc;
							if (binEc) { binEc.clear(); break; }
							if (!entry.is_directory(itEc) || itEc) continue;
							const std::filesystem::path candidate = entry.path() / targetFile;
							if (std::filesystem::exists(candidate, itEc) && !itEc) {
								m_UserAssemblyPath = Path::ToUtf8(std::filesystem::canonical(candidate));
								FNK_INFO_TAG("ScriptSystem",
									"User assembly resolved via bin/ scan: {} (configured path '{}' did not exist)",
									m_UserAssemblyPath, Path::ToUtf8(userDll));
								break;
							}
						}
					}
				}
			}
			else
			{
				auto sandboxPath = exeDir / ".." / "Funke-Sandbox" / "Funke-Sandbox.dll";
				m_UserAssemblyPath = Path::ToUtf8(sandboxPath);
				if (std::filesystem::exists(sandboxPath))
					m_UserAssemblyPath = Path::ToUtf8(std::filesystem::canonical(sandboxPath));
			}
		}

		if (managedScripting && !ScriptEngine::HasUserAssembly() && !m_UserAssemblyPath.empty()
			&& std::filesystem::exists(Path::FromUtf8(m_UserAssemblyPath))) {
			// The editor rebuilds an assembly built against an older core (StartManagedProject) instead of loading it.
			if (Application::IsEditor() && ScriptCoreCopyIsStale(Path::FromUtf8(m_UserAssemblyPath))) {
				FNK_INFO_TAG("ScriptSystem", "C# scripts were built against an older Funke-ScriptCore; rebuilding them");
			}
			else if (Application::IsEditor() && PackageAssemblyCopiesAreStale(Path::FromUtf8(m_UserAssemblyPath))) {
				// Loading now would run the old package code until the rebuild finished.
			}
			else {
				ScriptEngine::LoadUserAssembly(m_UserAssemblyPath);
			}
		}
		else if (managedScripting && project && !Application::IsEditor() && !ScriptEngine::HasUserAssembly()) {
			// Exports always ship the compiled game assembly; the editor compiles it after this point.
			static std::string s_ReportedMissingUserAssembly;
			if (s_ReportedMissingUserAssembly != m_UserAssemblyPath) {
				s_ReportedMissingUserAssembly = m_UserAssemblyPath;
				FNK_ERROR_TAG("ScriptSystem", "C# game scripts not found: {}. Scripts in the scenes will not run; "
					"compile the project's scripts or re-export the game.",
					m_UserAssemblyPath.empty() ? Path::ToUtf8(Path::FromUtf8(project->GetUserAssemblyOutputPath())) : m_UserAssemblyPath);
			}
		}
		InitializeRegisteredGlobalSystems();
		s_ManagedEngineFreshlyInitialized = engineWasFreshlyInitialized;
	}

	void ScriptSystem::StartManagedProject(ScriptSystem* system)
	{
		auto exeDir = Path::FromUtf8(Path::ExecutableDir());
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool managedScripting = EngineModules::IsActive(EngineModule::CSharp);
		// Host identity owns editor tooling because Dist also ships an Editor.

		if (project)
		{
			auto scriptsDir = Path::FromUtf8(project->AssetsDirectory);
			auto csproj = Path::FromUtf8(project->CsprojPath);
			if (managedScripting && Application::IsEditor() && std::filesystem::exists(csproj))
			{
				std::vector<std::string> managedWatchTargets =
					BuildManagedWatchTargets(scriptsDir, csproj, Path::FromUtf8(project->SlnPath));
				// Not canonical(): it turns a mapped drive into its UNC path, while the output path the compiler
				// must match keeps the drive letter, so every hot reload fell back to a full dotnet build.
				m_SandboxProjectPath = Path::ToUtf8(std::filesystem::absolute(csproj).lexically_normal());
				m_ScriptWatcher.Watch(
					BuildManagedWatchTargets(csproj.parent_path(), csproj, Path::FromUtf8(project->SlnPath)),
					GetManagedWatchPatterns(),
					[system](const std::vector<std::string>& paths) { system->RebuildAndReloadScripts(&paths); });

				// Without a stamp the assembly was built the old way, for the editor's own platform.
				m_ScriptDefines = ReadScriptDefinesStamp(m_UserAssemblyPath);
				if (m_ScriptDefines.empty()) m_ScriptDefines = FunkeProject::BuildManagedDefineConstants("FUNKE_EDITOR", false);
				if (BuildArtifactIsStale(managedWatchTargets, GetManagedWatchPatterns(), Path::FromUtf8(m_UserAssemblyPath))
					|| ScriptCoreCopyIsStale(Path::FromUtf8(m_UserAssemblyPath))
					|| PackageAssemblyCopiesAreStale(Path::FromUtf8(m_UserAssemblyPath))) {
					system->RebuildAndReloadScripts();
				}
				else {
					system->PollScriptDefines();
				}
			}
		}
		else
		{
			auto sandboxProjectDir = exeDir / ".." / ".." / ".." / "Funke-Sandbox";
			auto sandboxSourceDir = sandboxProjectDir / "Source";
			auto sandboxCsproj = sandboxProjectDir / "Funke-Sandbox.csproj";
			if (managedScripting && Application::IsEditor() && std::filesystem::exists(sandboxCsproj))
			{
				std::vector<std::string> managedWatchTargets =
					BuildManagedWatchTargets(sandboxSourceDir, sandboxCsproj);
				m_SandboxProjectPath = Path::ToUtf8(std::filesystem::canonical(sandboxCsproj));
				m_ScriptWatcher.Watch(
					BuildManagedWatchTargets(sandboxProjectDir, sandboxCsproj),
					GetManagedWatchPatterns(),
					[system](const std::vector<std::string>& paths) { system->RebuildAndReloadScripts(&paths); });

				if (BuildArtifactIsStale(managedWatchTargets, GetManagedWatchPatterns(), Path::FromUtf8(m_UserAssemblyPath))) {
					system->RebuildAndReloadScripts();
				}
			}
		}
	}

	void ScriptSystem::AwakeManagedScene(Scene& scene, bool firstScene)
	{
		if (firstScene && s_ManagedEngineFreshlyInitialized) {
			FNK_INFO_TAG("ScriptSystem", "Script system initialized");
		}
		// Every scene fires OnAwake here; the C# side guards against a double fire on reload.
		if (!ScriptEngine::IsInitialized()) {
			return;
		}
		const auto restoredCount = ScriptEngine::RestoreDynamicComponentsForScene(scene);
		if (restoredCount > 0) {
			FNK_INFO_TAG("ScriptSystem",
				"Restored {} dynamic component row(s) for scene '{}' before script Awake.",
				restoredCount, scene.GetName());
		}
		CreateAndAwakeManagedSceneScripts(scene);
	}

	void ScriptSystem::FinishManagedRebuild(ScriptSystem* system)
	{
		Process::Result result;
		if (TryTakeTaskResult(m_RebuildTask, result))
		{
			m_ManagedRebuildError.clear();
			m_ManagedRebuildWarnings.clear();
			result.Output = ManagedScriptCompiler::LimitOutput(result.Output);
			std::istringstream compilerOutput(result.Output);
			std::string diagnostic;
			while (std::getline(compilerOutput, diagnostic)) {
				if (diagnostic.empty()) continue;
				if (diagnostic.find("warning ") != std::string::npos) {
					FNK_WARN_TAG("ScriptCompiler", "{}", diagnostic);
					// MSBuild prints each warning twice (inline and in the summary).
					if (m_ManagedRebuildWarnings.find(diagnostic) == std::string::npos) m_ManagedRebuildWarnings += diagnostic + "\n";
				}
				else if (!result.Succeeded()) {
					FNK_ERROR_TAG("ScriptCompiler", "{}", diagnostic);
				}
				else {
					FNK_INFO_TAG("ScriptCompiler", "{}", diagnostic);
				}
			}
			if (result.Succeeded())
			{
				const std::filesystem::path outputPath = Path::FromUtf8(m_ManagedBuildOutputPath);
				std::error_code outputEc;
				if (m_ManagedBuildOutputPath.empty()
					|| !std::filesystem::is_regular_file(outputPath, outputEc)
					|| outputEc)
				{
					m_ManagedRebuildError = "C# build succeeded, but the assembly was not found: " + m_ManagedBuildOutputPath;
					FNK_ERROR_TAG("ScriptSystem", "C# build succeeded, but assembly was not found at '{}'.", m_ManagedBuildOutputPath);
				}
				else
				{
					const std::filesystem::path canonicalOutput = std::filesystem::canonical(outputPath, outputEc);
					m_UserAssemblyPath = Path::ToUtf8(outputEc ? outputPath : canonicalOutput);
					if (!ScriptEngine::PrepareUserAssembly(m_UserAssemblyPath)) {
						m_ManagedRebuildError = "C# build succeeded, but hot reload was refused: " + ScriptEngine::GetLastAssemblyError();
						FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
					}
					else if (!ScriptEngine::CaptureReloadState()) {
						ScriptEngine::DiscardPreparedAssembly();
						m_ManagedRebuildError = "Hot reload capture failed; active instances retained.";
						FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
					}
					else if (!ScriptEngine::PrepareResourceRelease(false)) {
						ScriptEngine::DiscardPreparedAssembly();
						ScriptEngine::ClearReloadState();
						m_ManagedRebuildError = "Hot reload refused: script jobs are still running.";
						FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
					}
					else {
						struct ResumeScriptResources {
							~ResumeScriptResources() { ScriptEngine::ResumeResourceScope(false); }
						} resumeScriptResources;
						ForEachLoadedScene([](Scene& loadedScene) { TeardownManagedScripts(loadedScene); });
						if (ScriptEngine::LoadUserAssembly(m_UserAssemblyPath)) {
							InitializeRegisteredGlobalSystems();
							// Managed reload can invalidate cached component layouts.
							PrefabTemplateCache::Get().InvalidateAll();
							if (Application::IsEditor()) WriteScriptDefinesStamp(m_UserAssemblyPath, m_BuildingScriptDefines);
							FNK_INFO_TAG("ScriptSystem", "C# scripts rebuilt and reloaded from '{}'", m_UserAssemblyPath);
						}
						else {
							ScriptEngine::ClearReloadState();
							m_ManagedRebuildError = "C# assembly exchange failed after teardown; running instances were restarted or are unavailable.";
							if (ScriptEngine::HasUserAssembly()) {
								InitializeRegisteredGlobalSystems();
								m_ManagedRebuildError += " Scripts continue with the previous working assembly.";
							}
							FNK_ERROR_TAG("ScriptSystem", "{}", m_ManagedRebuildError);
						}
					}
				}
			}
			else
			{
				m_ManagedRebuildError = result.Output.empty() ? "C# build failed; see the log" : result.Output;
				FNK_ERROR_TAG("ScriptSystem", "C# build failed (exit code {})", result.ExitCode);
			}
			++m_CompletedRebuildCount;

			if (m_RebuildQueued) {
				if (!m_TeardownInProgress.load(std::memory_order_acquire)) {
					m_RebuildQueued = false;
					const std::vector<std::string> noNewChanges;
					system->RebuildAndReloadScripts(&noNewChanges);
				}
			}
		}
	}

	void ScriptSystem::ShutdownManaged()
	{
		m_ScriptWatcher.Stop();
		AbandonTask(m_RebuildTask, "Managed script rebuild");
		m_ManagedChangedPaths.clear();
		m_ManagedSourceRescanRequired = false;
		m_RebuildQueued = false;

		if (Application::IsShuttingDown() && ScriptEngine::IsInitialized()) {
			ScriptEngine::Shutdown();
		}

		m_CoreAssemblyPath.clear();
		m_UserAssemblyPath.clear();
		m_SandboxProjectPath.clear();
		m_ManagedBuildOutputPath.clear();
		m_ManagedRebuildError.clear();
		ClearCreatedManagedInstances();
	}

	// ── Script system hooks of the native C++ host ──────────────────────

	void ScriptSystem::StartNativeProject(ScriptSystem* system)
	{
#ifdef FUNKE_LINKED_NATIVE_SCRIPTS
		extern void LinkNativeScriptObjects();
		LinkNativeScriptObjects();
		m_NativeHost.LoadLinkedScripts();
		InitializeRegisteredGlobalSystems();
		return;
#endif
		auto exeDir = Path::FromUtf8(Path::ExecutableDir());
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (project)
		{
			const bool hasNativeScriptSources = project->HasNativeScriptSources();
			if (Application::IsEditor() && hasNativeScriptSources) {
				project->EnsureNativeScriptProjectFiles();
			}

			m_NativeProjectDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeScriptsDir)));
			m_NativeSourceDirectory = Path::ToUtf8(NormalizeNativePath(Path::FromUtf8(project->NativeSourceDir)));
			const std::filesystem::path nativeDll = ResolveProjectNativeDLLPath(*project);
			m_NativeDLLPath = Path::ToUtf8(nativeDll);
			m_NativeTargetName = project->GetNativeScriptTargetName();
			if (std::filesystem::exists(nativeDll))
			{
				if (m_NativeHost.LoadDLL(m_NativeDLLPath)) InitializeRegisteredGlobalSystems();
			}
			if (Application::IsEditor() && !m_NativeProjectDirectory.empty())
			{
				std::vector<std::string> nativeWatchTargets =
					BuildNativeWatchTargets(Path::FromUtf8(m_NativeProjectDirectory), Path::FromUtf8(m_NativeSourceDirectory),
						Path::FromUtf8(project->AssetsDirectory));
				m_NativeWatcher.Watch(
					nativeWatchTargets,
					GetNativeWatchPatterns(),
					[system]() { system->RebuildAndReloadNativeScripts(); });

				if (hasNativeScriptSources && (!m_NativeHost.IsLoaded() || BuildArtifactIsStale(nativeWatchTargets, GetNativeWatchPatterns(), Path::FromUtf8(m_NativeDLLPath)))) {
					system->RebuildAndReloadNativeScripts();
				}
			}
		}
		else
		{
			auto nativeProjectDir = exeDir / ".." / ".." / ".." / "Funke-NativeScripts";
			auto nativeSourceDir = nativeProjectDir / "Source";
			const bool hasNativeScriptSources = NativeScriptSources::HasSourceFiles(nativeSourceDir);
			m_NativeProjectDirectory = Path::ToUtf8(NormalizeNativePath(nativeProjectDir));
			m_NativeSourceDirectory = Path::ToUtf8(NormalizeNativePath(nativeSourceDir));

			const std::filesystem::path nativeDll = ResolveStandaloneNativeDLLPath(exeDir);
			m_NativeDLLPath = Path::ToUtf8(nativeDll);
			m_NativeTargetName = "Funke-NativeScripts";
			if (std::filesystem::exists(nativeDll))
			{
				if (m_NativeHost.LoadDLL(m_NativeDLLPath)) InitializeRegisteredGlobalSystems();
			}
			if (Application::IsEditor() && !m_NativeProjectDirectory.empty())
			{
				std::vector<std::string> nativeWatchTargets =
					BuildNativeWatchTargets(Path::FromUtf8(m_NativeProjectDirectory), Path::FromUtf8(m_NativeSourceDirectory));
				m_NativeWatcher.Watch(
					nativeWatchTargets,
					GetNativeWatchPatterns(),
					[system]() { system->RebuildAndReloadNativeScripts(); });

				if (hasNativeScriptSources && (!m_NativeHost.IsLoaded() || BuildArtifactIsStale(nativeWatchTargets, GetNativeWatchPatterns(), Path::FromUtf8(m_NativeDLLPath)))) {
					system->RebuildAndReloadNativeScripts();
				}
			}
		}
	}

	bool ScriptSystem::SwapNativeScripts(const std::function<bool()>& load)
	{
		ForEachLoadedScene([](Scene& loadedScene) {
			for (auto [entity, component] : loadedScene.GetRegistry().view<ScriptComponent>().each()) {
				(void)entity;
				for (ScriptInstance& instance : component.Scripts) {
					if (!instance.HasNativeInstance()) continue;
					// Before Start there is nothing to carry over, and restoring would undo what Start sets up.
					if (instance.HasStarted())
						instance.SetReloadState(ScriptSystemInternal::CaptureNativeReloadState(*instance.GetNativePtr(), instance.GetClassName()));
					if (Application::GetIsPlaying()) continue;
					const std::string prefix = instance.GetClassName() + ".";
					for (const auto& [name, value] : m_NativeHost.GetFieldValues(instance.GetNativePtr())) {
						component.PendingFieldValues[prefix + name] = value;
					}
				}
			}
			TeardownNativeScripts(loadedScene);
		});
		return load();
	}

	void ScriptSystem::FinishNativeRebuild(ScriptSystem* system)
	{
		Process::Result result;
		if (TryTakeTaskResult(m_NativeRebuildTask, result))
		{
			m_NativeRebuildError.clear();
			if (result.Succeeded())
			{
				const std::filesystem::path exeDir = Path::FromUtf8(Path::ExecutableDir());
				if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
					m_NativeDLLPath = Path::ToUtf8(ResolveProjectNativeDLLPath(*project));
				}
				else {
					m_NativeDLLPath = Path::ToUtf8(ResolveStandaloneNativeDLLPath(exeDir));
				}

				if (!std::filesystem::exists(Path::FromUtf8(m_NativeDLLPath))) {
					FNK_ERROR_TAG("ScriptSystem", "Native scripts built, but DLL was not found at '{}'", m_NativeDLLPath);
					m_NativeRebuildError = "Native scripts built, but the library was not found at: " + m_NativeDLLPath;
				}
				else {
					// Swap only after the replacement DLL exists so failed rebuilds keep the previous host alive.
					if (!SwapNativeScripts([] { return m_NativeHost.LoadDLL(m_NativeDLLPath); })) {
						FNK_ERROR_TAG("ScriptSystem", "Native scripts built, but failed to load '{}'", m_NativeDLLPath);
						m_NativeRebuildError = "Native scripts built, but the library could not be loaded: " + m_NativeDLLPath;
						FNK_WARN_TAG("ScriptSystem", "Keeping the previous native script DLL loaded; instances will be recreated on the next update.");
					}
					else {
						PrefabTemplateCache::Get().InvalidateAll();
						FNK_INFO_TAG("ScriptSystem", "Native scripts rebuilt and reloaded");
					}
					InitializeRegisteredGlobalSystems();
				}
			}
			else
			{
				FNK_ERROR_TAG("ScriptSystem", "Native build failed (exit code {})", result.ExitCode);
				if (!result.Output.empty()) {
					FNK_ERROR_TAG("ScriptSystem", "{}", result.Output);
				}
				m_NativeRebuildError = result.Output.empty() ? "Native build failed; see the log" : result.Output;
			}
			++m_CompletedRebuildCount;

			if (m_NativeRebuildQueued) {
				// See managed branch above — same teardown race rationale.
				if (!m_TeardownInProgress.load(std::memory_order_acquire)) {
					m_NativeRebuildQueued = false;
					system->RebuildAndReloadNativeScripts();
				}
			}
		}
	}

	void ScriptSystem::ShutdownNative()
	{
		m_NativeWatcher.Stop();
		AbandonTask(m_NativeRebuildTask, "Native script rebuild");
		m_NativeRebuildQueued = false;
		m_NativeHost.UnloadDLL();
		m_NativeProjectDirectory.clear();
		m_NativeSourceDirectory.clear();
		m_NativeDLLPath.clear();
		m_NativeTargetName.clear();
		m_NativeRebuildError.clear();
	}
} // namespace Funke

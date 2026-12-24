#include "pch.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
#include "Project/FunkeProjectInternal.hpp"
#include "Project/EngineSdk.hpp"
#include "Project/PackageBuildCache.hpp"
#include "Project/PackageAssemblyCopies.hpp"
#include "Project/PackageAutoRebuild.hpp"
#include "Core/PackageHost.hpp"
#include "Core/Version.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/File.hpp"
#include "Serialization/SpecialFolder.hpp"
#include "Utils/Hash.hpp"
#include "Utils/Process.hpp"
#include "Utils/StringHelper.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <initializer_list>
#include <mutex>
#include <thread>

namespace Funke {
	using namespace ProjectInternal;

	namespace {
		// dotnet arguments for an engine-generated .csproj; those always carry the x64 platform label.
		std::vector<std::string> ManagedPlatformArguments(const std::string& platform) {
			std::vector<std::string> arguments{ "-p:Platform=" + platform };
#if defined(_M_ARM64) || defined(__aarch64__)
			// An arm64 CoreCLR refuses IL marked x64.
			arguments.push_back("-p:PlatformTarget=AnyCPU");
#endif
			return arguments;
		}
	}

#if !defined(_WIN32)
	namespace {
		std::filesystem::path FindExecutableOnPath(std::string_view name) {
			const char* searchPath = std::getenv("PATH");
			std::string_view remaining = searchPath ? searchPath : "";
			while (!remaining.empty()) {
				const size_t separator = remaining.find(':');
				const std::string_view directory = remaining.substr(0, separator);
				if (!directory.empty()) {
					const std::filesystem::path candidate = std::filesystem::path(std::string(directory)) / std::string(name);
					std::error_code ec;
					const auto permissions = std::filesystem::status(candidate, ec).permissions();
					if (!ec && std::filesystem::is_regular_file(candidate, ec)
						&& (permissions & std::filesystem::perms::owner_exec) != std::filesystem::perms::none) {
						return candidate;
					}
				}
				if (separator == std::string_view::npos) break;
				remaining.remove_prefix(separator + 1);
			}
			return {};
		}
	}
#endif

	std::string ProjectTooling::GetPremakePath() {
		const std::filesystem::path engineRoot = ResolveEngineRoot();
		if (engineRoot.empty()) {
			return {};
		}

#if defined(_WIN32)
		const char* const exeName = "premake5.exe";
#else
		const char* const exeName = "premake5";
#endif

		// Dev layout vendors premake under vendor/bin/. Packaged SDK ships it
		// flat at the SDK root because vendor/ is not redistributed.
		const std::vector<std::filesystem::path> candidates = {
			engineRoot / "vendor" / "bin" / exeName,
			engineRoot / exeName,
		};

		for (const auto& candidate : candidates) {
			std::error_code ec;
			if (std::filesystem::exists(candidate, ec) && !ec) {
				return Path::ToGenericUtf8(candidate);
			}
		}
#if !defined(_WIN32)
		// The repo only vendors premake5.exe; Linux and macOS clones may rely on Homebrew's or the distro's.
		if (const std::filesystem::path onPath = FindExecutableOnPath(exeName); !onPath.empty()) {
			return Path::ToGenericUtf8(onPath);
		}
#endif
		return {};
	}

	std::string ProjectTooling::GetMakeProgram() {
#if defined(__APPLE__)
		// Managed Macs can block the Command Line Tools' make ("Permission denied"); Homebrew's GNU make runs the same Makefiles.
		if (const std::filesystem::path gmake = FindExecutableOnPath("gmake"); !gmake.empty()) {
			return Path::ToUtf8(gmake);
		}
#endif
		return "make";
	}

	ProjectTooling::RegenerateResult ProjectTooling::RegenerateSolutionForProject(const std::string& projectRootDir) {
		return RegeneratePackageWorkspaceForProject(projectRootDir);
	}

#if defined(_WIN32)
	namespace {
		// The Visual Studio Installer rewrites an instance's state.json on every install, update and removal.
		std::string VisualStudioInstallState() {
			const char* programData = std::getenv("ProgramData");
			if (!programData) return {};
			std::string state;
			std::error_code error;
			for (std::filesystem::directory_iterator it(Path::FromUtf8(programData) / "Microsoft/VisualStudio/Packages/_Instances", error), end;
				!error && it != end; it.increment(error)) {
				const auto file = it->path() / "state.json";
				if (!std::filesystem::exists(file, error)) { if (error) return {}; continue; }
				const auto time = std::filesystem::last_write_time(file, error);
				if (error) return {};
				state += Path::ToUtf8(it->path().filename()) + ':' + std::to_string(static_cast<long long>(time.time_since_epoch().count())) + ' ';
			}
			return error ? std::string{} : state;
		}

		std::string QueryMSBuildWithVswhere(const char* versionRange, bool requireCppTools);

		// vswhere's file search takes ~0.3 s, on every project open and play. Its answer holds while the installer state does.
		std::string FindMSBuildWithVswhere(const char* versionRange, bool requireCppTools) {
			const std::string state = VisualStudioInstallState();
			const std::string base = Path::GetSpecialFolderPath(SpecialFolder::LocalAppData);
			if (state.empty() || base.empty()) return QueryMSBuildWithVswhere(versionRange, requireCppTools);
			const auto cache = Path::FromUtf8(base) / "Funke" / "Cache" / (requireCppTools ? "msbuild-native.txt" : "msbuild.txt");
			const std::string stamp = std::string(versionRange) + ' ' + state;
			std::error_code error;
			{
				std::ifstream in(cache);
				std::string cachedStamp, cachedPath;
				if (std::getline(in, cachedStamp) && std::getline(in, cachedPath) && cachedStamp == stamp
					&& std::filesystem::is_regular_file(Path::FromUtf8(cachedPath), error)) return cachedPath;
			}
			const std::string found = QueryMSBuildWithVswhere(versionRange, requireCppTools);
			if (!found.empty()) {
				std::filesystem::create_directories(cache.parent_path(), error);
				(void)File::WriteAllText(Path::ToUtf8(cache), stamp + "\n" + found + "\n");
			}
			return found;
		}

		std::string QueryMSBuildWithVswhere(const char* versionRange, bool requireCppTools) {
			const std::filesystem::path vswhere = "C:\\Program Files (x86)\\Microsoft Visual Studio\\Installer\\vswhere.exe";
			std::error_code vswhereEc;
			if (!std::filesystem::exists(vswhere, vswhereEc) || vswhereEc) return {};

			std::vector<std::string> command{
				Path::ToUtf8(vswhere),
				"-latest",
				"-products", "*",
				"-version", versionRange,
				"-requires", "Microsoft.Component.MSBuild"
			};
			if (requireCppTools) command.push_back("Microsoft.VisualStudio.Component.VC.Tools.x86.x64");
			command.insert(command.end(), { "-find", "MSBuild\\**\\Bin\\MSBuild.exe", "-nologo" });

			Process::Result vswhereResult = Process::Run(command, {}, std::chrono::seconds(30));
			if (!vswhereResult.Succeeded()) return {};

			const std::string& out = vswhereResult.Output;
			const auto newline = out.find_first_of("\r\n");
			std::string firstLine = (newline == std::string::npos) ? out : out.substr(0, newline);
			if (firstLine.size() >= 3 && static_cast<unsigned char>(firstLine[0]) == 0xEF
				&& static_cast<unsigned char>(firstLine[1]) == 0xBB
				&& static_cast<unsigned char>(firstLine[2]) == 0xBF)
				firstLine.erase(0, 3);
			while (!firstLine.empty() && (firstLine.front() == ' ' || firstLine.front() == '\t')) {
				firstLine.erase(firstLine.begin());
			}
			while (!firstLine.empty() && (firstLine.back() == ' ' || firstLine.back() == '\t')) {
				firstLine.pop_back();
			}
			std::error_code existEc;
			if (!firstLine.empty() && std::filesystem::exists(Path::FromUtf8(firstLine), existEc) && !existEc) {
				return firstLine;
			}
			return {};
		}

		std::string FindMSBuildUnder(std::initializer_list<const char*> visualStudioRoots) {
			for (const char* root : visualStudioRoots) {
				for (const char* edition : { "Community", "Professional", "Enterprise", "BuildTools" }) {
					const std::filesystem::path candidate = std::filesystem::path(root) / edition
						/ "MSBuild" / "Current" / "Bin" / "MSBuild.exe";
					std::error_code error;
					if (std::filesystem::is_regular_file(candidate, error) && !error)
						return Path::ToGenericUtf8(candidate);
				}
			}
			return {};
		}
	}
#endif

	std::string ProjectTooling::GetMSBuildPath() {
#if defined(_WIN32)
		if (std::string msbuild = FindMSBuildWithVswhere("[18.0,)", false); !msbuild.empty()) return msbuild;
		return FindMSBuildUnder({
			"C:\\Program Files\\Microsoft Visual Studio\\18",
			"C:\\Program Files\\Microsoft Visual Studio\\2026",
			"C:\\Program Files (x86)\\Microsoft Visual Studio\\18",
			"C:\\Program Files (x86)\\Microsoft Visual Studio\\2026"
		});
#else
		return {};
#endif
	}

	std::string ProjectTooling::GetNativeMSBuildPath() {
#if defined(_WIN32)
		if (const char* overridePath = std::getenv("FUNKE_MSBUILD"); overridePath && *overridePath) {
			std::error_code error;
			if (std::filesystem::is_regular_file(Path::FromUtf8(overridePath), error) && !error) return overridePath;
			FNK_WARN_TAG("FunkeProject", "FUNKE_MSBUILD '{}' does not exist; searching for MSBuild instead.", overridePath);
		}
		// vswhere costs ~0.3 s per call and every build/compile asked again; keep the answer while the file exists.
		static std::mutex s_CacheMutex;
		static std::string s_Cached;
		{
			std::lock_guard lock(s_CacheMutex);
			std::error_code error;
			if (!s_Cached.empty() && std::filesystem::is_regular_file(Path::FromUtf8(s_Cached), error)) return s_Cached;
		}
		// VS 18 keeps its own copy of the v143 headers; compiling against PCHs built from VS 2022's copy
		// includes each header twice (C2375 on intrinsics). Build.ps1 and the vs2022 workspaces use VS 2022.
		if (std::string msbuild = FindMSBuildWithVswhere("[17.0,18.0)", true); !msbuild.empty()) {
			std::lock_guard lock(s_CacheMutex);
			s_Cached = msbuild;
			return msbuild;
		}
		if (std::string msbuild = FindMSBuildUnder({
				"C:\\Program Files\\Microsoft Visual Studio\\2022",
				"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022"
			}); !msbuild.empty())
			return msbuild;
#endif
		return GetMSBuildPath();
	}

	ProjectTooling::BuildResult ProjectTooling::BuildSolution(const std::string& configuration,
		const std::string& platform) {
		BuildResult result;
		const auto installation = FunkeProject::GetEngineInstallation();
		if (!installation.IsValid() || !installation.SourceBuild) {
			result.Output = installation.IsValid() ? "This binary Funke installation cannot rebuild the engine. Use a source checkout." : installation.Error;
			return result;
		}

		const std::string engineRoot = FunkeProject::GetEngineRootDir();
		if (engineRoot.empty()) {
			result.Output = "Could not resolve engine root directory; skipping build.";
			FNK_WARN_TAG("FunkeProject", "{}", result.Output);
			return result;
		}

		const std::filesystem::path solutionPath = Path::FromUtf8(engineRoot) / "Funke.sln";
		std::error_code ec;
		if (!std::filesystem::exists(solutionPath, ec) || ec) {
			result.Output = "Funke.sln not found at " + Path::ToGenericUtf8(solutionPath);
			FNK_WARN_TAG("FunkeProject", "{}", result.Output);
			return result;
		}

		const std::string msbuild = GetMSBuildPath();
		if (msbuild.empty()) {
			result.Output = "Visual Studio 2026 MSBuild was not found.";
			return result;
		}

		FNK_INFO_TAG("FunkeProject", "Building Funke.sln (Configuration={}, Platform={}) via {}...",
			configuration, platform, msbuild);

		Process::Result processResult = Process::Run({
			msbuild,
			Path::ToGenericUtf8(solutionPath),
			"-p:Configuration=" + configuration,
			"-p:Platform=" + platform,
			"-m",
			"-verbosity:minimal",
			"-nologo"
		}, Path::FromUtf8(engineRoot), std::chrono::minutes(30));

		result.ExitCode = processResult.ExitCode;
		result.Succeeded = processResult.Succeeded();
		result.Output = std::move(processResult.Output);

		if (!result.Succeeded) {
			FNK_ERROR_TAG("FunkeProject", "MSBuild failed (exit code {}): {}", result.ExitCode, result.Output);
		}
		else {
			FNK_INFO_TAG("FunkeProject", "MSBuild succeeded.");
		}
		return result;
	}

	ProjectTooling::BuildResult ProjectTooling::BuildNativeProjects(const std::vector<std::filesystem::path>& projects,
		const std::string& configuration, const std::string& platform) {
		BuildResult result;
		if (projects.empty()) {
			result.Succeeded = true;
			result.ExitCode = 0;
			result.Output = "No projects to build.";
			return result;
		}
		const std::string engineRoot = FunkeProject::GetEngineRootDir();
		const std::string msbuild = GetNativeMSBuildPath();
		if (engineRoot.empty() || msbuild.empty()) {
			result.Output = engineRoot.empty() ? "Could not resolve the engine root directory." : "MSBuild was not found.";
			return result;
		}

		// One traversal build: projects both the runtime and the packages reference (the engine) compile once.
		std::string text = "<Project DefaultTargets=\"Build\"><ItemGroup>";
		std::string names;
		for (const auto& project : projects) {
			std::error_code ec;
			if (!std::filesystem::is_regular_file(project, ec) || ec) {
				result.Output = "Project file not found: " + Path::ToGenericUtf8(project);
				return result;
			}
			std::string include;
			for (const char character : Path::ToGenericUtf8(std::filesystem::absolute(project))) {
				if (character == '&') include += "&amp;";
				else if (character == '%') include += "%25";
				else if (character == ';') include += "%3B";
				else include += character;
			}
			text += "<NativeProject Include=\"" + include + "\" />";
			names += (names.empty() ? "" : ", ") + Path::ToUtf8(project.stem());
		}
		text += "</ItemGroup><Target Name=\"Build\"><MSBuild Projects=\"@(NativeProject)\" Targets=\"Build\" BuildInParallel=\"true\" /></Target></Project>";
		// Named after its content: exports running at the same time never rewrite each other's file.
		const std::filesystem::path traversal = Path::FromUtf8(engineRoot) / "bin-int" / "_export"
			/ ("Native-" + Hash::Sha256OfBytes(text.data(), text.size()).substr(0, 16) + ".proj");
		std::error_code ec;
		if (!std::filesystem::exists(traversal, ec)) {
			std::filesystem::create_directories(traversal.parent_path(), ec);
			if (!File::WriteAllText(Path::ToUtf8(traversal), text)) {
				result.Output = "Could not write " + Path::ToGenericUtf8(traversal);
				return result;
			}
		}

		FNK_INFO_TAG("FunkeProject", "Building {} ({}) via {}...", names, configuration, msbuild);
		// Directory.Build.props caps the compiler processes across all projects of the build.
		Process::Result processResult = Process::Run({
			msbuild, Path::ToUtf8(traversal),
			"-p:Configuration=" + configuration, "-p:Platform=" + platform,
			"-m", "-nr:false", "-verbosity:minimal", "-nologo",
			// Dist defaults to a build id over the whole repository, which relinks the engine after any edit.
			"-p:FunkeBuildMetadataScope=engine"
		}, Path::FromUtf8(engineRoot), std::chrono::minutes(60));
		result.ExitCode = processResult.ExitCode;
		result.Succeeded = processResult.Succeeded();
		result.Output = std::move(processResult.Output);
		if (!result.Succeeded) FNK_ERROR_TAG("FunkeProject", "MSBuild failed (exit code {}): {}", result.ExitCode, result.Output);
		return result;
	}

	ProjectTooling::RegenerateResult ProjectTooling::RegeneratePackageWorkspaceForProject(
		const std::string& projectRootDir) {
		RegenerateResult result;
		if (projectRootDir.empty()) {
			result.Output = "Project root is empty; package workspace cannot be generated.";
			return result;
		}

		const auto installation = FunkeProject::GetEngineInstallation();
		if (!installation.IsValid()) {
			result.Output = installation.Error;
			return result;
		}
		const std::string engineRoot = Path::ToGenericUtf8(installation.Root);

		const std::filesystem::path generator =
			Path::FromUtf8(engineRoot) / "premake" / "project-packages.lua";
		std::error_code ec;
		if (!std::filesystem::is_regular_file(generator, ec) || ec) {
			result.Output = "Project package generator not found at " + Path::ToGenericUtf8(generator);
			return result;
		}

		const std::string premakePath = GetPremakePath();
		if (premakePath.empty()) {
			result.Output = "premake5 is required to generate project-local package builds.";
			return result;
		}

		const std::filesystem::path projectFile =
			Path::FromUtf8(projectRootDir) / "project.json";
		if (!std::filesystem::is_regular_file(projectFile, ec) || ec) {
			result.Output = "Project package generation requires " + Path::ToGenericUtf8(projectFile);
			return result;
		}

		const std::string projectArgument =
			"--funke-project=" + Path::ToGenericUtf8(std::filesystem::absolute(Path::FromUtf8(projectRootDir)));
#if defined(_WIN32)
		const std::vector<std::vector<std::string>> actions = { { "vs2022" } };
#else
		// vs2022 still emits the .csproj files dotnet builds C# packages from; gmake builds the native layers.
	#if defined(__APPLE__)
		const std::string hostSystem = "--os=macosx";
	#else
		const std::string hostSystem = "--os=linux";
	#endif
		const std::vector<std::vector<std::string>> actions = { { hostSystem, "vs2022" }, { "gmake" } };
#endif
		for (const std::vector<std::string>& action : actions) {
			std::vector<std::string> command{ premakePath, "--file=" + Path::ToGenericUtf8(generator) };
			command.insert(command.end(), action.begin(), action.end());
			command.push_back(projectArgument);
			Process::Result processResult = Process::Run(command, Path::FromUtf8(engineRoot), std::chrono::minutes(2));

			result.ExitCode = processResult.ExitCode;
			result.Succeeded = processResult.Succeeded();
			if (!result.Output.empty()) result.Output += "\n";
			result.Output += processResult.Output;
			if (!result.Succeeded) {
				FNK_ERROR_TAG("FunkeProject", "Project package generation failed (exit code {}): {}",
					result.ExitCode, result.Output);
				return result;
			}
		}
		return result;
	}

	namespace {
		struct PackageReuse {
			const FunkeProject& Project;
			const PackageBuildCache::Snapshot& Snapshot;
			std::filesystem::path EngineRoot;
			std::vector<std::string> Dependencies;

			bool TryCopy(const std::filesystem::path& outputRoot) {
				// A local native project can link other targets' import libraries. Build that graph together.
				if (Snapshot.Inputs.empty() || Snapshot.NativeTargets.empty()
					|| Snapshot.EngineNativePackages.size() != Snapshot.NativeTargets.size()) return false;
				const auto bin = EngineRoot / "bin" / outputRoot.filename();
				std::vector<std::string> paths;
				for (const auto& [target, package] : Snapshot.EngineNativePackages) {
					const auto library = bin / target / (target + ".dll");
					if (!PackageBuildCache::MatchesEnginePackage(library, package,
						Project.EntityBits, Snapshot.HostEngineSha256)) return false;
					paths.push_back(Path::ToUtf8(library));
					paths.push_back(Path::ToUtf8(PackageHostDetail::GetNativePackageAbiMetadataPath(library)));
				}
				std::error_code error;
				for (const auto& target : Snapshot.NativeTargets) {
					const auto source = bin / target / (target + ".dll");
					const auto destination = outputRoot / target / source.filename();
					std::filesystem::create_directories(destination.parent_path(), error);
					if (error) return false;
					// Never let an old ABI stamp certify a partially copied DLL.
					const auto metadata = PackageHostDetail::GetNativePackageAbiMetadataPath(destination);
					std::filesystem::remove(metadata, error);
					if (error) return false;
					std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, error);
					if (error) return false;
					std::filesystem::copy_file(PackageHostDetail::GetNativePackageAbiMetadataPath(source), metadata, error);
					if (error) return false;
				}
				Dependencies = std::move(paths);
				return true;
			}
		};
	}

	static ProjectTooling::BuildResult BuildPackageWorkspace(const std::string& projectRootDir,
		const std::string& configuration, const std::string& platform, const ProjectTooling::CreateProgressCallback& progressCallback,
		bool managedOnly, PackageReuse* reuse);

	ProjectTooling::BuildResult ProjectTooling::PrepareProjectPackages(const FunkeProject& project,
		const std::string& configuration, const std::string& platform, const CreateProgressCallback& progressCallback,
		std::string_view staleForEngine) {
		if (!IsSafeBuildPathToken(configuration, false) || !IsSafeBuildPathToken(platform, false)) {
			return { false, -1, "Invalid package build configuration or platform." };
		}
		if (project.Packages.empty()) {
			FNK_INFO_TAG("ProjectPackages", "No project packages; skipping workspace preparation.");
			return { true, 0, {} };
		}
		const auto installation = FunkeProject::GetEngineInstallation();
		const auto cachePath = PackageBuildCache::CachePath(project, configuration, platform);
		PackageBuildCache::Snapshot before;
		const char* disabled = std::getenv("FUNKE_DISABLE_PACKAGE_CACHE");
		const bool useCache = !disabled || std::string_view(disabled) != "1";
		try {
			if (installation.IsValid()) before = PackageBuildCache::Capture(project, installation.Root, configuration, platform);
			if (useCache && staleForEngine.empty() && PackageBuildCache::Matches(cachePath, project, before, configuration)) {
				FNK_INFO_TAG("ProjectPackages", "Package inputs and outputs unchanged; skipping generation and build.");
				return { true, 0, {} };
			}
		}
		catch (const std::exception& error) {
			FNK_CORE_WARN_TAG("ProjectPackages", "Package cache unavailable: {}", error.what());
		}
		std::error_code cacheError;
		std::filesystem::remove(cachePath, cacheError);
		ReportCreateProgress(progressCallback, 0.1f, "Preparing package workspace...");
		const auto generated = RegeneratePackageWorkspaceForProject(project.RootDirectory);
		if (!generated.Succeeded && generated.ExitCode != -1) return { false, generated.ExitCode, generated.Output };
		PackageReuse reuse{ project, before, installation.Root, {} };
		const bool sameEngine = staleForEngine.empty() || staleForEngine == before.HostEngineSha256;
		const auto built = BuildPackageWorkspace(project.RootDirectory, configuration, platform, progressCallback, false,
			useCache && sameEngine && generated.Succeeded && platform == "x64" ? &reuse : nullptr);
		if (!built.Succeeded) return built;
		try {
			const auto after = PackageBuildCache::Capture(project, installation.Root, configuration, platform);
			// Inputs edited during a build cannot certify its output as current.
			if (generated.Succeeded && !before.Inputs.empty() && before.Inputs == after.Inputs)
				PackageBuildCache::Store(cachePath, project, after, configuration, std::move(reuse.Dependencies));
		}
		catch (const std::exception& error) {
			FNK_CORE_WARN_TAG("ProjectPackages", "Could not cache package build: {}", error.what());
		}
		return built;
	}

	ProjectTooling::BuildResult ProjectTooling::BuildProjectPackages(const std::string& projectRootDir,
		const std::string& configuration, const std::string& platform, const CreateProgressCallback& progressCallback, bool managedOnly) {
		return BuildPackageWorkspace(projectRootDir, configuration, platform, progressCallback, managedOnly, nullptr);
	}

	static ProjectTooling::BuildResult BuildPackageWorkspace(const std::string& projectRootDir,
		const std::string& configuration, const std::string& platform, const ProjectTooling::CreateProgressCallback& progressCallback,
		bool managedOnly, PackageReuse* reuse) {
		ProjectTooling::BuildResult result;
		if (!IsSafeBuildPathToken(configuration, false) || !IsSafeBuildPathToken(platform, false)) {
			result.Output = "Invalid package build configuration or platform.";
			return result;
		}

		const std::filesystem::path workspaceRoot =
			Path::FromUtf8(projectRootDir) / ".funke" / "build" / "packages";
		const std::filesystem::path generatedRoot = workspaceRoot / "generated";
		std::error_code ec;
		if (!std::filesystem::is_directory(generatedRoot, ec) || ec) {
			result.Output = "Generated project package directory not found at " + Path::ToGenericUtf8(generatedRoot);
			return result;
		}

		// Project files of removed or rolled back package layers stay on disk; only the solution lists the current ones.
		const std::filesystem::path solution = workspaceRoot / "FunkeProjectPackages.sln";
		const std::string solutionText = std::filesystem::exists(solution, ec) ? File::ReadAllText(Path::ToUtf8(solution)) : std::string{};
		ec.clear();

		std::vector<std::filesystem::path> nativeProjects;
		std::vector<std::filesystem::path> managedProjects;
		for (std::filesystem::recursive_directory_iterator it(
				generatedRoot, std::filesystem::directory_options::skip_permission_denied, ec), end;
			it != end; it.increment(ec)) {
			if (ec) {
				result.Output = "Could not enumerate generated package projects: " + ec.message();
				return result;
			}
			if (!it->is_regular_file(ec) || ec) {
				ec.clear();
				continue;
			}
			if (!solutionText.empty() && solutionText.find('"' + Path::ToUtf8(it->path().stem()) + '"') == std::string::npos) continue;
			if (it->path().extension() == ".vcxproj") {
				// Premake leaves its empty-workspace utility behind after the first package is added.
				if (it->path() != generatedRoot / "FunkeProjectPackages.Empty" / "FunkeProjectPackages.Empty.vcxproj")
					nativeProjects.push_back(it->path());
			}
			else if (it->path().extension() == ".csproj") managedProjects.push_back(it->path());
		}
		if (managedOnly) nativeProjects.clear();
		std::sort(nativeProjects.begin(), nativeProjects.end());
		std::sort(managedProjects.begin(), managedProjects.end());

		// Outputs a running editor, game or test holds would fail the link (LNK1104): rename them aside as Build.ps1 does.
		const std::filesystem::path outputRoot =
			Path::FromUtf8(FunkeProject::GetProjectPackageOutputDirectory(projectRootDir, "Pkg", configuration)).parent_path();
		if (!outputRoot.empty()) {
			PackageAutoRebuild::RemoveFreedLeftovers(outputRoot);
			PackageAutoRebuild::MoveLockedFilesAside(outputRoot);
			if (reuse && !nativeProjects.empty() && reuse->TryCopy(outputRoot)) {
				FNK_INFO_TAG("ProjectPackages", "Reused {} native engine package(s).", reuse->Snapshot.NativeTargets.size());
				nativeProjects.clear();
				// Old projects can remain on disk after a package is removed.
				managedProjects.clear();
				for (const auto& target : reuse->Snapshot.ManagedTargets)
					managedProjects.push_back(generatedRoot / target / (target + ".csproj"));
			}
		}

		const std::string compilerJobs = std::to_string(std::clamp(std::thread::hardware_concurrency(), 1u, 12u));
		const auto runBuild = [&](const std::vector<std::string>& command) {
			const Process::Result built = Process::Run(command, workspaceRoot, std::chrono::minutes(20));
			if (!result.Output.empty()) result.Output += "\n";
			result.Output += built.Output;
			result.ExitCode = built.ExitCode;
			return built.Succeeded();
		};
		if (!nativeProjects.empty()) {
			const auto installation = FunkeProject::GetEngineInstallation();
			if (!installation.IsValid() || !installation.NativeDevelopment) {
				result.Output = installation.IsValid()
					? "This Funke installation cannot compile native packages. Install the matching Native SDK component."
					: installation.Error;
				return result;
			}
#if defined(_WIN32)
			const std::string msbuild = ProjectTooling::GetMSBuildPath();
			if (msbuild.empty()) {
				result.Output = "MSBuild was not found.";
				return result;
			}
			ReportCreateProgress(progressCallback, 0.1f, "Building package workspace...");
			if (!runBuild({ msbuild, Path::ToUtf8(workspaceRoot / "FunkeProjectPackages.sln"), "-restore",
				"-p:Configuration=" + configuration, "-p:Platform=" + platform,
				"-p:PreferredToolArchitecture=x64", "-m:1", "-nr:false",
				"-p:CL_MPCount=" + compilerJobs, "-p:UseMultiToolTask=true",
				"-p:EnforceProcessCountAcrossBuilds=true", "-p:MultiProcMaxCount=" + compilerJobs,
				"-verbosity:minimal", "-nologo" })) return result;
			managedProjects.clear();
#else
			std::vector<std::string> command{ ProjectTooling::GetMakeProgram(), "-C", Path::ToUtf8(workspaceRoot),
				"config=" + StringHelper::ToLower(configuration), "-j" + compilerJobs };
			for (const auto& projectPath : nativeProjects) command.push_back(Path::ToUtf8(projectPath.stem()));
			ReportCreateProgress(progressCallback, 0.1f, "Building native package layers...");
			if (!runBuild(command)) return result;
#endif
		}

		if (!managedProjects.empty()) {
			// Build only managed projects: solution filters also include their native build dependencies.
			const auto escapeXml = [](std::string_view text) {
				std::string escaped;
				for (char character : text) {
					switch (character) {
						case '&': escaped += "&amp;"; break;
						case '<': escaped += "&lt;"; break;
						case '>': escaped += "&gt;"; break;
						case '"': escaped += "&quot;"; break;
						default: escaped += character; break;
					}
				}
				return escaped;
			};
			std::string buildText = "<Project DefaultTargets=\"Build\"><ItemGroup>";
			for (const auto& projectPath : managedProjects)
				buildText += "<PackageProject Include=\"" + escapeXml(Path::ToGenericUtf8(projectPath.lexically_relative(workspaceRoot))) + "\" />";
			buildText += "</ItemGroup><Target Name=\"Restore\"><MSBuild Projects=\"@(PackageProject)\" Targets=\"Restore\" /></Target>"
				"<Target Name=\"Build\"><MSBuild Projects=\"@(PackageProject)\" Targets=\"Build\" BuildInParallel=\"false\" /></Target></Project>";
			const std::filesystem::path buildPath = workspaceRoot / "FunkeManagedPackages.proj";
			if ((!std::filesystem::exists(buildPath) || File::ReadAllText(Path::ToUtf8(buildPath)) != buildText)
				&& !File::WriteAllText(Path::ToUtf8(buildPath), buildText)) {
				result.Output = "Could not write the managed package build workspace.";
				return result;
			}
			ReportCreateProgress(progressCallback, nativeProjects.empty() ? 0.1f : 0.6f, "Building managed package layers...");
			std::vector<std::string> command{ "dotnet", "build", Path::ToUtf8(buildPath), "-c", configuration };
			for (std::string& argument : ManagedPlatformArguments(platform)) command.push_back(std::move(argument));
			command.insert(command.end(), { "--nologo", "-v", "minimal", "-m:1", "-nodeReuse:false" });
			if (!runBuild(command)) return result;
		}

		// The game loads package assemblies from its own output folder; MSBuild refreshes those copies only when it
		// builds the game, and the editor skips that while the game's sources are unchanged.
		std::string copyError;
		if (!PackageAssemblyCopies::Refresh(projectRootDir, Path::FromUtf8(projectRootDir) / "bin" / configuration,
			configuration, &copyError).empty()) {
			FNK_CORE_WARN_TAG("ProjectPackages", "Could not refresh a package assembly beside the game scripts ({}); "
				"the next script compile deploys it.", copyError);
		}

		// MSBuild leaves outputs untouched when an edit changed nothing they depend on; the stamp keeps those sources
		// from counting as newer than the build on every open.
		if (!managedOnly) {
			const std::filesystem::path stamp = PackageHostDetail::GetProjectPackageBuildStampPath(projectRootDir, configuration);
			if (!File::WriteAllText(Path::ToUtf8(stamp), "Last successful package workspace build.\n")) {
				FNK_CORE_WARN_TAG("ProjectPackages", "Could not write {}", Path::ToUtf8(stamp));
			}
		}

		ReportCreateProgress(progressCallback, 1.0f, "Package build complete");
		result.ExitCode = 0;
		result.Succeeded = true;
		return result;
	}

	std::vector<std::string> ProjectTooling::EnumerateProjectLocalPackages(const std::string& projectRoot) {
		// Returns directory names under <projectRoot>/Packages containing an funke-package.lua.
		std::vector<std::string> names;
		if (projectRoot.empty()) return names;

		const std::filesystem::path packagesDir = Path::FromUtf8(projectRoot) / "Packages";
		std::error_code ec;
		if (!std::filesystem::exists(packagesDir, ec) || ec) return names;
		if (!std::filesystem::is_directory(packagesDir, ec) || ec) return names;

		for (const auto& entry : std::filesystem::directory_iterator(packagesDir, ec)) {
			if (ec) break;
			if (!entry.is_directory(ec) || ec) continue;
			const std::filesystem::path manifest = entry.path() / "funke-package.lua";
			if (std::filesystem::exists(manifest, ec) && !ec) {
				names.push_back(Path::ToUtf8(entry.path().filename()));
			}
		}

		return names;
	}

	ProjectTooling::AutomateResult ProjectTooling::AutomateForProject(const std::string& projectRootDir,
		const std::string& configuration, const std::string& platform, const CreateProgressCallback& progressCallback) {
		AutomateResult result;
		if (!IsSafeBuildPathToken(configuration, false) || !IsSafeBuildPathToken(platform, false)) {
			result.Regenerate.Output = "Invalid package build configuration or platform.";
			return result;
		}
		const auto installation = FunkeProject::GetEngineInstallation();
		PackageBuildCache::Snapshot before;
		std::filesystem::path cachePath;
		try {
			FunkeProject project;
			if (FunkeProject::TryLoad(projectRootDir, project, nullptr, false)) {
				cachePath = PackageBuildCache::CachePath(project, configuration, platform);
				std::error_code error;
				std::filesystem::remove(cachePath, error);
				if (installation.IsValid())
					before = PackageBuildCache::Capture(project, installation.Root, configuration, platform);
			}
		}
		catch (const std::exception& error) {
			FNK_CORE_WARN_TAG("ProjectPackages", "Package cache unavailable: {}", error.what());
		}
		ReportCreateProgress(progressCallback, 0.05f, "Generating package workspace...");
		result.Regenerate = RegeneratePackageWorkspaceForProject(projectRootDir);

		if (!result.Regenerate.Succeeded) return result;

		// Workspace generation ~15%, the package builds the rest.
		CreateProgressCallback buildProgress;
		if (progressCallback) {
			buildProgress = [&progressCallback](float progress, std::string_view stage) {
				progressCallback(0.15f + 0.85f * progress, stage);
			};
		}
		result.Build = BuildProjectPackages(projectRootDir, configuration, platform, buildProgress);
		result.RanBuild = true;
		try {
			FunkeProject project;
			if (result.Build.Succeeded && !before.Inputs.empty() && FunkeProject::TryLoad(projectRootDir, project, nullptr, false)) {
				const auto after = PackageBuildCache::Capture(project, installation.Root, configuration, platform);
				if (before.Inputs == after.Inputs)
					PackageBuildCache::Store(cachePath, project, after, configuration);
			}
		}
		catch (const std::exception& error) {
			FNK_CORE_WARN_TAG("ProjectPackages", "Could not cache package build: {}", error.what());
		}
		return result;
	}
}

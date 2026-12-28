#include "pch.hpp"
#include "Commands.hpp"
#include "Commands/CommandHelpers.hpp"
#include "Commands/PackageBuild.hpp"

#include "Core/EngineModules.hpp"
#include "Core/UUID.hpp"
#include "Core/PackageHost.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Editor/PackageUpdateTransaction.hpp"
#include "Packages/PackageRegistryIndex.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
#include "Project/PackageAutoRebuild.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"
#include "Utils/PackageToolPath.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <sstream>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace Funke::Cli {

	namespace {
		bool IsGitUrl(std::string_view value) {
			return value.rfind("https://", 0) == 0 || value.rfind("http://", 0) == 0 || value.rfind("git@", 0) == 0
				|| (value.size() > 4 && value.substr(value.size() - 4) == ".git");
		}

		int AddNuGet(const FunkeProject& project, std::string_view spec) {
			std::string id(spec);
			std::string version;
			if (const std::size_t at = id.find('@'); at != std::string::npos) {
				version = id.substr(at + 1);
				id.resize(at);
			}
			if (id.empty()) return Fail("usage: funke package add nuget:<Id>[@<version>]", k_ExitUsage);
			std::vector<std::string> command{ "dotnet", "add", project.CsprojPath, "package", id };
			if (!version.empty()) {
				command.push_back("--version");
				command.push_back(version);
			}
			const Process::Result result = Process::Run(command, Path::FromUtf8(project.RootDirectory), std::chrono::minutes(5));
			if (!result.Succeeded()) {
				Note(result.Output);
				return Fail("dotnet add package " + id + " failed");
			}
			Out("Added NuGet package " + id + (version.empty() ? "" : " " + version));
			return k_ExitOk;
		}
	}

	namespace {
		std::vector<std::string> PackageToolCommand(const std::filesystem::path& toolPath, std::string_view verb) {
			std::vector<std::string> command;
			if (toolPath.extension() == ".dll") command.push_back("dotnet");
			command.push_back(Path::ToUtf8(toolPath));
			command.emplace_back(verb);
			return command;
		}

		std::string ToolFailure(const Process::Result& result, std::string_view what) {
			if (result.TimedOut && result.Output.empty()) return std::string(what) + " timed out";
			if (result.Output.empty()) return std::string(what) + " failed (exit code " + std::to_string(result.ExitCode) + ")";
			std::string output = result.Output;
			while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
			return output;
		}

		// The Package Manager's registry install without its UI: plan with dependencies, download and verify each
		// release through Funke-PackageTool, then add the package, write the lock and the references. Any failure
		// restores the Packages folder and the project files. Building happens on the next editor open or build.
		int AddFromRegistry(FunkeProject& project, const std::string& name, const std::vector<FunkePackageManifest>& manifests) {
			const std::string notLocal = "'" + name + "' is not in <project>/Packages/ or <engine>/packages/";
			const std::filesystem::path toolPath = PackageTool::ResolveExecutable();
			if (toolPath.empty()) return Fail(notLocal + ", and Funke-PackageTool (which downloads registry packages) was not found next to funke");

			const std::string url = GetPackageRegistryUrl();
			const std::filesystem::path projectRoot = Path::FromUtf8(project.RootDirectory);
			// Reserve a private directory so simultaneous lookups cannot read or remove each other's index.
			const auto directory = projectRoot / ".funke" / ("cli-registry-" + std::to_string(uint64_t(UUID())));
			std::error_code fsError;
			std::filesystem::create_directories(directory.parent_path(), fsError);
			if (fsError || !std::filesystem::create_directory(directory, fsError))
				return Fail("Could not create a temporary registry directory in " + Path::ToUtf8(directory.parent_path()));
			const auto indexPath = directory / "index.json";
			struct IndexCleanup {
				const std::filesystem::path& Path;
				~IndexCleanup() {
					std::error_code ignored;
					std::filesystem::remove(Path, ignored);
					std::filesystem::remove(Path.parent_path(), ignored);
				}
			} cleanup{ indexPath };
			Note("Looking up " + name + " in the package registry...");
			std::vector<std::string> fetch = PackageToolCommand(toolPath, "registry-fetch");
			fetch.push_back(url);
			fetch.push_back(Path::ToUtf8(indexPath));
			const Process::Result fetched = Process::Run(fetch, {}, std::chrono::seconds(30));
			if (!fetched.Succeeded()) {
				return Fail(notLocal + ", and the package registry could not be reached (offline?): "
					+ ToolFailure(fetched, "the registry fetch") + "\n  registry: " + url);
			}

			std::vector<RegistryPackage> registry;
			std::string parseError;
			ParseRegistryIndex(File::ReadAllText(Path::ToUtf8(indexPath)), registry, parseError);
			if (!parseError.empty()) return Fail("the package registry index is invalid: " + parseError + "\n  registry: " + url);
			if (!FindRegistryPackage(registry, name)) {
				std::string message = notLocal + " and not in the package registry (" + std::to_string(registry.size()) + " package(s)).";
				std::string similar;
				const std::string wanted = ToLower(name);
				for (const RegistryPackage& package : registry) {
					const std::string candidate = ToLower(package.Name);
					if (candidate.find(wanted) != std::string::npos || wanted.find(candidate) != std::string::npos) similar += "\n  " + package.Name;
				}
				if (!similar.empty()) message += " Similar names:" + similar;
				return Fail(message + "\n`funke package list` shows local packages and modules.");
			}

			const PackageInstallPlan plan = PlanRegistryInstall(registry, FunkePackageInstaller::ToPackageManifests(manifests), name, "*",
				GetEngineCompatibilityVersion(), false);
			if (!plan.IsValid()) {
				std::string message = "cannot install " + name + ":";
				for (const std::string& line : plan.Errors) message += "\n  " + line;
				return Fail(message);
			}

			const std::filesystem::path packagesDir = Path::FromUtf8(project.PackagesDirectory);
			PackageUpdateTransaction transaction(packagesDir, projectRoot / ".funke" / "package-backup");
			if (!transaction.CaptureFile(Path::FromUtf8(PackageLock::GetPath(project.RootDirectory)))
				|| !transaction.CaptureFile(packagesDir / "FunkePackages.props")
				|| !transaction.CaptureFile(Path::FromUtf8(project.ProjectFilePath))
				|| !transaction.CaptureFile(Path::FromUtf8(project.CsprojPath)))
				return Fail("could not back up the project and package references");

			const std::string packagesDirUtf8 = Path::ToUtf8(packagesDir);
			const RegistryStepsResult steps = RunRegistryInstallSteps(plan.Steps, packagesDir, transaction,
				[&](const PackageInstallStep& step, std::string& outError) {
					std::vector<std::string> download = PackageToolCommand(toolPath, "registry-download");
					download.push_back(step.DownloadUrl);
					download.push_back(step.Sha256);
					download.push_back(packagesDirUtf8);
					const Process::Result result = Process::Run(download, {}, std::chrono::minutes(3));
					if (result.Succeeded()) return true;
					outError = ToolFailure(result, "the download");
					return false;
				},
				[&](size_t index, const PackageInstallStep& step) {
					Note(std::string(step.Kind == PackageInstallStep::Action::Update ? "Updating " : "Downloading ") + step.Name + " "
						+ step.Version + " (" + std::to_string(index + 1) + "/" + std::to_string(plan.Steps.size()) + ")...");
				});
			if (!steps.Success) return Fail("registry install of " + name + " failed: " + steps.Error + "\nNothing was changed.");

			const auto rollBack = [&](const std::string& reason) {
				std::string rollbackError;
				const bool restored = transaction.Rollback(rollbackError);
				return Fail(reason + (restored ? "\nThe project's packages and files were restored."
					: "\nThe previous state could not be fully restored: " + rollbackError));
			};
			const FunkePackageInstaller::InstallResult installed = FunkePackageInstaller::InstallToProject(project, name);
			if (!installed.Success) return rollBack("downloaded " + name + " but could not add it to the project: " + installed.Message);
			if (!FunkePackageInstaller::UpdateLock(project, steps.LockHints)) {
				return rollBack("could not write " + PackageLock::GetPath(project.RootDirectory));
			}
			if (!FunkePackageInstaller::RegeneratePackageReferences(project)) return rollBack("could not update package references");
			transaction.Commit();

			if (Options().Json) {
				Json::Value root = Json::Value::MakeObject();
				root.AddMember("added", name);
				root.AddMember("source", std::string("registry"));
				Json::Value& list = root.AddMember("installed", Json::Value::MakeArray());
				for (const PackageInstallStep& step : plan.Steps) {
					Json::Value& item = list.Append(Json::Value::MakeObject());
					item.AddMember("name", step.Name);
					item.AddMember("version", step.Version);
					item.AddMember("dependency", !step.Requested);
				}
				Out(Json::Stringify(root, true));
				return k_ExitOk;
			}
			std::string text = installed.Message;
			for (const PackageInstallStep& step : plan.Steps) {
				text += "\n  " + std::string(step.Kind == PackageInstallStep::Action::Update ? "updated " : "installed ") + step.Name + " "
					+ step.Version + (step.Requested ? "" : "  (dependency)");
			}
			Out(text + "\nThe package is built by `funke package build`, when the editor opens the project or by the next build.");
			return k_ExitOk;
		}
	}

	namespace {
		// Parallel runs on one project would build into the same package workspace; this serializes them across processes.
		class ProjectBuildLock {
		public:
			explicit ProjectBuildLock(const std::string& projectRoot) {
				std::uint64_t hash = 14695981039346656037ull;
				for (const char character : ToLower(Path::ToGenericUtf8(Path::FromUtf8(projectRoot).lexically_normal()))) {
					hash ^= static_cast<unsigned char>(character);
					hash *= 1099511628211ull;
				}
				const std::string name = "Funke-PackageBuild-" + std::to_string(hash);
#ifdef FNK_PLATFORM_WINDOWS
				m_Handle = ::CreateMutexA(nullptr, FALSE, ("Local\\" + name).c_str());
				if (!m_Handle) return;
				DWORD wait = ::WaitForSingleObject(m_Handle, 0);
				if (wait == WAIT_TIMEOUT) {
					Note("Waiting for another package build of this project...");
					wait = ::WaitForSingleObject(m_Handle, INFINITE);
				}
				m_Owned = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
#else
				std::error_code error;
				const std::filesystem::path path = std::filesystem::temp_directory_path(error) / (name + ".lock");
				m_File = error ? -1 : ::open(path.c_str(), O_CREAT | O_RDWR, 0666);
				if (m_File != -1 && ::flock(m_File, LOCK_EX | LOCK_NB) != 0) {
					Note("Waiting for another package build of this project...");
					::flock(m_File, LOCK_EX);
				}
#endif
			}

			~ProjectBuildLock() {
#ifdef FNK_PLATFORM_WINDOWS
				if (!m_Handle) return;
				if (m_Owned) ::ReleaseMutex(m_Handle);
				::CloseHandle(m_Handle);
#else
				if (m_File == -1) return;
				::flock(m_File, LOCK_UN);
				::close(m_File);
#endif
			}

			ProjectBuildLock(const ProjectBuildLock&) = delete;
			ProjectBuildLock& operator=(const ProjectBuildLock&) = delete;

		private:
#ifdef FNK_PLATFORM_WINDOWS
			HANDLE m_Handle = nullptr;
			bool m_Owned = false;
#else
			int m_File = -1;
#endif
		};

		std::string FormatSeconds(double seconds) {
			std::ostringstream text;
			text.setf(std::ios::fixed);
			text.precision(1);
			text << seconds << " s";
			return text.str();
		}

		bool AnyStale(const std::vector<PackageBuild::Entry>& entries) {
			return std::any_of(entries.begin(), entries.end(), [](const PackageBuild::Entry& entry) { return entry.Stale; });
		}

		// The editor's rebuild on project open (regenerate the package workspace, then build it), without the editor.
		int RunPackageBuild(Args& args) {
			std::string error;
			const bool force = args.Flag("force");
			const std::optional<std::string> configurationArg = args.Option("config");
			const std::optional<std::string> engineArg = args.Option("engine");
			FunkeProject* project = OpenProject(args, error);
			if (!args.Finish(error)) return Fail(error, k_ExitUsage);
			if (!project) return Fail(error);
			const std::string configuration = configurationArg.value_or(FunkeProject::GetActiveBuildConfiguration());
			if (configuration != "Debug" && configuration != "Release" && configuration != "Dist") {
				return Fail("--config must be Debug, Release or Dist", k_ExitUsage);
			}

			// Packages must load into this tool's own engine library, or into the one --engine names (a player snapshot).
			std::string engineSha256;
			std::filesystem::path enginePath;
			if (engineArg) {
				enginePath = std::filesystem::absolute(Path::FromUtf8(*engineArg));
				if (!Hash::Sha256OfFile(enginePath, engineSha256, error)) {
					return Fail("cannot fingerprint " + Path::ToUtf8(enginePath) + ": " + error);
				}
			}
			else {
				enginePath = PackageHostDetail::GetRunningEngineLibraryPath(&engineSha256, &error);
				if (engineSha256.empty()) return Fail("the running Funke-Engine library could not be fingerprinted: " + error);
			}

			const auto started = std::chrono::steady_clock::now();
			std::vector<PackageBuild::Entry> before = PackageBuild::Plan(*project, configuration, engineSha256);
			std::vector<PackageBuild::Entry> after = before;
			bool built = false;
			bool buildFailed = false;
			std::string buildOutput;
			double buildSeconds = 0.0;
			if (force ? !project->Packages.empty() : AnyStale(before)) {
				ProjectBuildLock lock(project->RootDirectory);
				// Another process may have built them while this one waited.
				before = PackageBuild::Plan(*project, configuration, engineSha256);
				if (force || AnyStale(before)) {
					std::string names;
					for (const PackageBuild::Entry& entry : before) {
						if (force || entry.Stale) names += (names.empty() ? "" : ", ") + entry.Name;
					}
					Note("Building project packages (" + configuration + ")" + (names.empty() ? std::string() : ": " + names) + "...");
					const auto buildStarted = std::chrono::steady_clock::now();
					const ProjectTooling::RegenerateResult regenerate =
						ProjectTooling::RegeneratePackageWorkspaceForProject(project->RootDirectory);
					// Exit code -1 means a missing tool (premake), not a failed run; an existing workspace still builds.
					if (!regenerate.Succeeded && regenerate.ExitCode != -1) {
						buildFailed = true;
						buildOutput = regenerate.Output;
					}
					else {
						const ProjectTooling::BuildResult result =
							ProjectTooling::BuildProjectPackages(project->RootDirectory, configuration, "x64");
						buildFailed = !result.Succeeded;
						buildOutput = result.Output;
					}
					built = true;
					buildSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - buildStarted).count();
					after = PackageBuild::Plan(*project, configuration, engineSha256);
					// The editor and Launcher skip an automatic rebuild that already failed for these inputs.
					PackageAutoRebuild::RecordAttempt(*project, configuration, engineSha256, !buildFailed, buildOutput);
				}
				else {
					after = before;
				}
			}

			struct Row {
				std::string Name;
				std::string Status;
				std::string Reason;
				std::vector<std::string> Errors;
			};
			std::vector<Row> rows;
			bool anyFailed = buildFailed;
			bool errorsShown = false;
			for (const PackageBuild::Entry& entry : after) {
				const auto previous = std::find_if(before.begin(), before.end(),
					[&](const PackageBuild::Entry& candidate) { return candidate.Name == entry.Name; });
				const bool targeted = built && (force || previous == before.end() || previous->Stale);
				Row row{ entry.Name };
				if (buildFailed && targeted) {
					row.Errors = PackageBuild::FirstErrorLines(buildOutput, entry.Name, 8);
					const bool ownErrors = !row.Errors.empty() && row.Errors.front().find("Pkg." + entry.Name + ".") != std::string::npos;
					if (ownErrors || entry.Stale) {
						row.Status = "failed";
						// A failed rebuild leaves the previous library in place, which may still load.
						row.Reason = entry.Stale ? entry.Reason : "build failed; the previous build still loads";
						if (row.Errors.empty() && !buildOutput.empty()) row.Errors.push_back(buildOutput.substr(0, 2000));
					}
					else {
						row.Status = "kept";
						row.Reason = "the build failed at another package; this one's current build loads";
						row.Errors.clear();
					}
					errorsShown = errorsShown || !row.Errors.empty();
				}
				else if (entry.Stale) {
					anyFailed = true;
					row.Status = "failed";
					row.Reason = entry.Reason;
					if (built) {
						// The build records the engine in its own bin/ output; a player or tool copy that differs never matches.
						row.Reason += "; the build succeeded, so " + Path::ToUtf8(enginePath)
							+ " differs from the engine build output the packages link against (deploy the engine first)";
					}
				}
				else {
					row.Status = targeted ? "rebuilt" : "up to date";
				}
				rows.push_back(std::move(row));
			}
			// A failed build with nothing to attribute it to (managed-only packages, workspace generation).
			std::vector<std::string> buildErrors;
			if (buildFailed && !errorsShown) {
				buildErrors = PackageBuild::FirstErrorLines(buildOutput, {}, 12);
				if (buildErrors.empty() && !buildOutput.empty()) buildErrors.push_back(buildOutput.substr(0, 2000));
			}
			const double totalSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

			if (Options().Json) {
				Json::Value root = Json::Value::MakeObject();
				root.AddMember("configuration", configuration);
				root.AddMember("engine", Path::ToUtf8(enginePath));
				root.AddMember("engineSha256", engineSha256);
				root.AddMember("built", built);
				root.AddMember("buildSeconds", buildSeconds);
				root.AddMember("seconds", totalSeconds);
				root.AddMember("succeeded", !anyFailed);
				Json::Value& list = root.AddMember("packages", Json::Value::MakeArray());
				for (const Row& row : rows) {
					Json::Value& item = list.Append(Json::Value::MakeObject());
					item.AddMember("name", row.Name);
					item.AddMember("status", row.Status);
					if (!row.Reason.empty()) item.AddMember("reason", row.Reason);
					Json::Value& errors = item.AddMember("errors", Json::Value::MakeArray());
					for (const std::string& line : row.Errors) errors.Append(Json::Value(line));
				}
				Json::Value& errors = root.AddMember("buildErrors", Json::Value::MakeArray());
				for (const std::string& line : buildErrors) errors.Append(Json::Value(line));
				Out(Json::Stringify(root, true));
				return anyFailed ? k_ExitFailure : k_ExitOk;
			}

			std::size_t width = 0;
			for (const Row& row : rows) width = std::max(width, row.Name.size());
			std::string text;
			for (const Row& row : rows) {
				text += row.Name + std::string(width - row.Name.size() + 2, ' ') + row.Status;
				if (row.Status == "rebuilt") text += " (" + FormatSeconds(buildSeconds) + ")";
				if (!row.Reason.empty()) text += ": " + row.Reason;
				text += "\n";
				for (const std::string& line : row.Errors) text += "    " + line + "\n";
			}
			if (rows.empty()) {
				text += built ? "Package workspace " + std::string(buildFailed ? "failed to build" : "rebuilt") + " (" + FormatSeconds(buildSeconds) + ")\n"
					: "No native project packages to build (engine packages build with the engine).\n";
			}
			for (const std::string& line : buildErrors) text += "    " + line + "\n";
			if (!text.empty() && text.back() == '\n') text.pop_back();
			Out(text);
			return anyFailed ? k_ExitFailure : k_ExitOk;
		}
	}

	int RunPackage(Args& args) {
		const std::optional<std::string> action = args.Positional();
		if (action && *action == "build") return RunPackageBuild(args);
		const std::optional<std::string> target = args.Positional();
		std::string error;
		FunkeProject* project = OpenProject(args, error);
		const bool deleteFiles = args.Flag("delete");
		if (!args.Finish(error)) return Fail(error, k_ExitUsage);
		if (!project) return Fail(error);
		if (!action) return Fail("missing action: list, add, remove, refresh or build", k_ExitUsage);

		if (*action == "list") {
			const std::vector<FunkePackageManifest> manifests = FunkePackageInstaller::EnumerateAll(project->RootDirectory);
			const auto enabled = [&](const std::string& name) {
				return std::find(project->Packages.begin(), project->Packages.end(), name) != project->Packages.end();
			};
			if (Options().Json) {
				Json::Value list = Json::Value::MakeArray();
				for (EngineModule module : k_AllEngineModules) {
					Json::Value value = Json::Value::MakeObject();
					value.AddMember("name", std::string(EngineModules::GetId(module)));
					value.AddMember("version", std::string{});
					value.AddMember("source", std::string("module"));
					value.AddMember("enabled", project->HasModule(EngineModules::GetId(module)));
					const auto status = EngineModules::GetStatus(EngineModules::GetId(module), project->Modules);
					value.AddMember("compiled", EngineModules::IsCompiled(module));
					value.AddMember("status", std::string(EngineModules::GetStatusName(status)));
					value.AddMember("message", EngineModules::GetStatusMessage(EngineModules::GetId(module), status));
					value.AddMember("description", std::string(EngineModules::GetDescription(module)));
					list.Append(std::move(value));
				}
				for (const FunkePackageManifest& manifest : manifests) {
					Json::Value value = Json::Value::MakeObject();
					value.AddMember("name", manifest.Name);
					value.AddMember("version", manifest.Version);
					value.AddMember("source", std::string(manifest.IsEngine ? "engine" : "project"));
					value.AddMember("enabled", enabled(manifest.Name));
					value.AddMember("description", manifest.Description);
					list.Append(std::move(value));
				}
				Out(Json::Stringify(list, true));
				return k_ExitOk;
			}
			std::string text;
			for (EngineModule module : k_AllEngineModules) {
				const std::string_view id = EngineModules::GetId(module);
				const auto status = EngineModules::GetStatus(id, project->Modules);
				text += std::string(project->HasModule(id) ? "* " : "  ") + std::string(id) + "  (engine module, "
					+ std::string(EngineModules::GetStatusName(status)) + ")  " + EngineModules::GetStatusMessage(id, status) + "\n";
			}
			for (const FunkePackageManifest& manifest : manifests) {
				text += std::string(enabled(manifest.Name) ? "* " : "  ") + manifest.Name + " " + manifest.Version
					+ (manifest.IsEngine ? "  (engine)" : "  (project)")
					+ (manifest.Description.empty() ? "" : "  " + manifest.Description) + "\n";
			}
			for (const std::string& name : project->Packages) {
				const bool found = std::any_of(manifests.begin(), manifests.end(),
					[&](const FunkePackageManifest& manifest) { return manifest.Name == name; });
				if (!found) text += "! " + name + "  (enabled in project.json, but no funke-package.lua found)\n";
			}
			Out(text.empty() ? std::string("No packages found.") : text + "(* = enabled in this project)");
			return k_ExitOk;
		}

		if (*action == "refresh") {
			if (!FunkePackageInstaller::RegeneratePackageReferences(*project)) return Fail("could not update FunkePackages.props or its project import");
			Out("Regenerated Packages/FunkePackages.props");
			return k_ExitOk;
		}

		if (!target) return Fail("missing package", k_ExitUsage);
		if (*action == "add") {
			if (target->rfind("nuget:", 0) == 0) return AddNuGet(*project, std::string_view(*target).substr(6));
			if (EngineModules::FromId(*target)) {
				const FunkePackageInstaller::InstallResult enabled = FunkePackageInstaller::EnableModule(*project, *target);
				if (!enabled.Success) return Fail(enabled.Message);
				Out(enabled.Message);
				return k_ExitOk;
			}

			std::string packageName = *target;
			std::error_code fsError;
			const std::filesystem::path localPath = Path::FromUtf8(*target);
			if (IsGitUrl(*target) || (localPath.has_parent_path() && std::filesystem::is_directory(localPath, fsError))) {
				const FunkePackageInstaller::InstallResult fetched = IsGitUrl(*target)
					? FunkePackageInstaller::InstallFromGitHub(*target, project->PackagesDirectory)
					: FunkePackageInstaller::InstallFromLocal(Path::ToUtf8(std::filesystem::absolute(localPath, fsError)), project->PackagesDirectory);
				if (!fetched.Success) return Fail(fetched.Message);
				packageName = fetched.PackageName;
			}
			else {
				// A bare name that is not on disk comes from the registry, like the Package Manager's Install button.
				const std::vector<FunkePackageManifest> manifests = FunkePackageInstaller::EnumerateAll(project->RootDirectory);
				const bool local = std::any_of(manifests.begin(), manifests.end(),
					[&](const FunkePackageManifest& manifest) { return manifest.Name == packageName; });
				if (!local) return AddFromRegistry(*project, packageName, manifests);
			}
			const FunkePackageInstaller::InstallResult installed = FunkePackageInstaller::InstallToProject(*project, packageName);
			if (!installed.Success) return Fail(installed.Message);
			Out(installed.Message);
			return k_ExitOk;
		}

		if (*action == "remove") {
			if (EngineModules::FromId(*target)) {
				const FunkePackageInstaller::InstallResult disabled = FunkePackageInstaller::DisableModule(*project, *target);
				if (!disabled.Success) return Fail(disabled.Message);
				Out(disabled.Message);
				return k_ExitOk;
			}
			const FunkePackageInstaller::InstallResult check = FunkePackageInstaller::CheckCanUninstall(*project, *target);
			if (!check.Success) return Fail(check.Message);
			const FunkePackageInstaller::InstallResult removed = FunkePackageInstaller::UninstallFromProject(*project, *target);
			if (!removed.Success) return Fail(removed.Message);
			if (deleteFiles) {
				const FunkePackageInstaller::InstallResult deleted = FunkePackageInstaller::Uninstall(project->PackagesDirectory, *target);
				if (!deleted.Success) return Fail(deleted.Message);
			}
			Out(removed.Message);
			return k_ExitOk;
		}
		return Fail("unknown action '" + *action + "' (list, add, remove, refresh, build)", k_ExitUsage);
	}

} // namespace Funke::Cli

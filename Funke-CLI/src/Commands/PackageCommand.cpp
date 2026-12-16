#include "pch.hpp"
#include "Commands.hpp"
#include "Commands/CommandHelpers.hpp"

#include "Core/EngineModules.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Editor/PackageUpdateTransaction.hpp"
#include "Packages/PackageRegistryIndex.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Utils/PackageToolPath.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>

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
			const std::filesystem::path indexPath = projectRoot / ".funke" / "cli-registry-index.json";
			std::error_code fsError;
			// Never plan from an index an earlier run left behind.
			std::filesystem::remove(indexPath, fsError);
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
			std::filesystem::remove(indexPath, fsError);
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
			transaction.CaptureFile(Path::FromUtf8(PackageLock::GetPath(project.RootDirectory)));
			transaction.CaptureFile(packagesDir / "FunkePackages.props");
			transaction.CaptureFile(Path::FromUtf8(project.ProjectFilePath));
			if (!project.CsprojPath.empty()) transaction.CaptureFile(Path::FromUtf8(project.CsprojPath));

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
			FunkePackageInstaller::RegeneratePackageReferences(project);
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
			Out(text + "\nThe package is built when the editor opens the project or by the next build.");
			return k_ExitOk;
		}
	}

	int RunPackage(Args& args) {
		const std::optional<std::string> action = args.Positional();
		const std::optional<std::string> target = args.Positional();
		std::string error;
		FunkeProject* project = OpenProject(args, error);
		const bool deleteFiles = args.Flag("delete");
		if (!args.Finish(error)) return Fail(error, k_ExitUsage);
		if (!project) return Fail(error);
		if (!action) return Fail("missing action: list, add, remove or refresh", k_ExitUsage);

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
			FunkePackageInstaller::RegeneratePackageReferences(*project);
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
		return Fail("unknown action '" + *action + "' (list, add, remove, refresh)", k_ExitUsage);
	}

} // namespace Funke::Cli

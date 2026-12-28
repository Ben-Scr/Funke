#pragma once

#include "Core/EngineModules.hpp"
#include "Core/PackageHost.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Editor/PackageUpdateTransaction.hpp"
#include "Packages/PackageLockRestore.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
#include "Serialization/File.hpp"
#include "Utils/PackageToolPath.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <chrono>
#include <future>
#include <mutex>

namespace Funke::UIEditor::ProjectPackages {
	using Installer = FunkePackageInstaller;
	namespace fs = std::filesystem;

	inline std::string RunTool(std::vector<std::string> args, std::chrono::seconds timeout) {
		const auto tool = PackageTool::ResolveExecutable();
		if (tool.empty()) return "Funke-PackageTool was not found. Build or install it alongside the editor.";
		args.insert(args.begin(), Path::ToUtf8(tool));
		if (tool.extension() == ".dll") args.insert(args.begin(), "dotnet");
		const auto result = Process::Run(args, {}, timeout);
		if (result.Succeeded()) return {};
		if (result.TimedOut) return "Funke-PackageTool timed out.";
		return result.Output.empty() ? "Funke-PackageTool failed to run." : result.Output;
	}

	struct Catalog {
		std::vector<RegistryPackage> Entries;
		std::string Error;
	};

	inline Catalog Fetch(const std::string& root) {
		Catalog catalog;
		const auto file = Path::FromUtf8(root) / ".funke" /
			("ui-registry-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
		const auto path = Path::ToUtf8(file);
		catalog.Error = RunTool({ "registry-fetch", GetPackageRegistryUrl(), path }, std::chrono::seconds(30));
		if (catalog.Error.empty() && !ParseRegistryIndex(File::ReadAllText(path), catalog.Entries, catalog.Error))
			catalog.Entries.clear();
		std::error_code ec;
		fs::remove(file, ec);
		return catalog;
	}

	enum class Action { Install, Update, Remove, Restore, Git, Local, Rebuild, Create };

	struct Request {
		Action Operation;
		std::string Name;
		PackageInstallPlan Plan;
		std::vector<PackageLockEntry> Sources;
		bool PromptReload = true;
		std::string Layers, Description;
		bool EnginePackage = false;
	};

	// Only the editor thread changes the live project and calls PackageHost. Keep the
	// same transaction through download, workspace generation, build and native load.
	class Change {
	public:
		Change(const FunkeProject& project, Request request)
			: m_Request(std::move(request)), m_Root(project.RootDirectory), m_Directory(Path::FromUtf8(project.PackagesDirectory)),
			  m_Transaction(m_Directory, Path::FromUtf8(m_Root) / ".funke" / "package-backup") {
			if (m_Request.Operation == Action::Create) m_Engine = Path::FromUtf8(FunkeProject::GetEngineRootDir());
			m_Work = std::async(std::launch::async, [this] { return Prepare(); });
		}

		std::string Stage() const {
			std::scoped_lock lock(m_Mutex);
			return m_Stage;
		}

		bool PromptReload() const { return m_Request.PromptReload; }
		bool Ready() const { return m_Work.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

		// Returns false while the build is still running.
		bool Poll(FunkeProject& project, std::string& error) {
			try {
				error = m_Work.get();
				if (error.empty() && !m_Applied) {
					error = Apply(project);
					if (error.empty() && m_Request.Operation != Action::Remove) {
						SetStage("Generating package workspace...");
						m_Work = std::async(std::launch::async, [this] {
							const auto build = ProjectTooling::AutomateForProject(m_Root, m_Config, "x64",
								[this](float, std::string_view stage) { SetStage(std::string(stage)); });
							if (!build.Regenerate.Succeeded) return "Package workspace generation failed.\n" + build.Regenerate.Output;
							if (!build.Build.Succeeded) return "Package build failed.\n" + build.Build.Output;
							return std::string{};
						});
						return false;
					}
				} else if (error.empty()) {
					error = Load(project);
				}
			} catch (const std::exception& e) { error = e.what(); }

			if (error.empty()) m_Transaction.Commit();
			else {
				std::string rollback;
				if (!m_Transaction.Rollback(rollback)) error += "\nRollback failed: " + rollback;
				if (m_Applied && (m_Packages != project.Packages || m_Modules != project.Modules)) {
					project.Packages = m_Packages;
					project.Modules = m_Modules;
					if (!project.Save()) error += "\nCould not restore project.json.";
				}
			}
			return true;
		}

		std::string Message;

	private:
		void SetStage(std::string stage) {
			std::scoped_lock lock(m_Mutex);
			m_Stage = std::move(stage);
		}

		// Source belongs to the author even when installation or compilation fails.
		// The generator never overwrites an existing package or changes the live project.
		std::string CreatePackage() {
			SetStage("Creating " + m_Request.Name + "...");
			const auto script = m_Engine / "scripts" / "packages" / "NewPackage.py";
			if (m_Engine.empty() || !fs::is_regular_file(script)) return "Cannot locate scripts/packages/NewPackage.py in the engine.";
			if (m_Request.EnginePackage && !fs::is_regular_file(m_Engine / "premake5.lua"))
				return "Engine packages require a Funke source checkout.";
			if (m_Request.Name.empty() || m_Request.Name.starts_with("-") || m_Request.Layers.empty())
				return "Enter a package name such as Studio.Inventory and choose the layers.";
#ifdef _WIN32
			const char* python = "python";
#else
			const char* python = "python3";
#endif
			std::vector<std::string> command{ python, Path::ToUtf8(script), m_Request.Name,
				"--layers", m_Request.Layers, "--no-premake", "--no-install" };
			if (!m_Request.EnginePackage) command.insert(command.end(), { "--project", m_Root });
			if (!m_Request.Description.empty()) command.push_back("--description=" + m_Request.Description);
			const auto result = Process::Run(command, m_Engine, std::chrono::minutes(3));
			if (result.Succeeded()) return {};
			if (result.TimedOut) return "Package creation timed out.";
			return result.Output.empty() ? "Could not run NewPackage.py. Check the Python installation." : result.Output;
		}

		std::string Prepare() {
			if (!m_Request.Plan.IsValid()) return m_Request.Plan.Errors.front();
			PackageLock lock;
			std::string lockError;
			if (!PackageLock::TryLoad(m_Root, lock, &lockError)) return "Cannot read packages-lock.json. " + lockError;
			const auto directory = Path::ToUtf8(m_Directory);
			const auto operation = m_Request.Operation;
			if (operation == Action::Create) return CreatePackage();
			if (operation == Action::Local || operation == Action::Git) {
				const bool git = operation == Action::Git;
				SetStage(git ? "Cloning repository..." : "Copying local package...");
				const auto before = PackageUpdateTransaction::ListFolders(m_Directory);
				const auto result = git ? Installer::InstallFromGitHub(m_Request.Name, directory)
					: Installer::InstallFromLocal(m_Request.Name, directory);
				m_Transaction.RecordCreatedFolders(before);
				if (!result.Success) return result.Message;
				const auto created = m_Transaction.GetCreatedFolderNames();
				if (created.size() != 1) return "Cannot identify the installed package folder.";
				const auto folder = m_Directory / Path::FromUtf8(created.front());
				const auto manifest = Installer::ReadManifest(Path::ToUtf8(folder));
				if (!manifest || manifest->Name != result.PackageName) return "Unexpected package manifest.";
				for (const auto& other : Installer::EnumeratePackages(directory, false)) {
					if (other.Name == manifest->Name && Path::FromUtf8(other.PackageDir).filename() != folder.filename())
						return manifest->Name + " already exists in another package folder.";
				}
				PackageLockEntry hint;
				std::string error;
				const bool pinned = git
					? PackageLockSources::MakeGitEntry(manifest->Name, manifest->Version, m_Request.Name, folder, hint, &error)
					: PackageLockSources::MakeLocalEntry(manifest->Name, manifest->Version, Path::FromUtf8(m_Request.Name),
						Path::FromUtf8(m_Root), hint, &error);
				if (!pinned) return "Could not pin package source. " + error;
				m_Hints.push_back(std::move(hint));
				m_Request.Name = result.PackageName;
			}
			if (!m_Request.Plan.Steps.empty()) {
				auto steps = RunRegistryInstallSteps(m_Request.Plan.Steps, m_Directory, m_Transaction,
					[&](const PackageInstallStep& step, std::string& error) {
						SetStage("Downloading and verifying " + step.Name + " " + step.Version + "...");
						error = RunTool({ "registry-download", step.DownloadUrl, step.Sha256, directory }, std::chrono::minutes(3));
						return error.empty();
					});
				if (!steps.Success) return steps.Error;
				m_Hints = std::move(steps.LockHints);
			}
			if (!m_Request.Sources.empty()) {
				SetStage("Restoring locked package sources...");
				const auto before = PackageUpdateTransaction::ListFolders(m_Directory);
				const auto restored = RestoreLockedSources(m_Request.Sources, Path::FromUtf8(m_Root), m_Directory);
				m_Transaction.RecordCreatedFolders(before);
				if (!restored.Success) return restored.Error;
				m_Hints.insert(m_Hints.end(), restored.LockHints.begin(), restored.LockHints.end());
			}
			for (const auto& hint : m_Hints) {
				for (const auto& target : { "Pkg." + hint.Name, "Pkg." + hint.Name + ".Native" }) {
					const auto path = FunkeProject::GetProjectPackageOutputDirectory(m_Root, target, m_Config);
					if (!path.empty() && !m_Transaction.CaptureBuildOutput(Path::FromUtf8(path), 512ull * 1024 * 1024))
						return "Cannot back up the build output of " + hint.Name + ".";
				}
			}
			return {};
		}

		std::string Apply(FunkeProject& project) {
			if (project.RootDirectory != m_Root) return "The active project changed during installation.";
			m_Packages = project.Packages;
			m_Modules = project.Modules;
			if (!m_Transaction.CaptureFile(Path::FromUtf8(PackageLock::GetPath(m_Root)))
				|| !m_Transaction.CaptureFile(m_Directory / "FunkePackages.props")
				|| !m_Transaction.CaptureFile(Path::FromUtf8(project.CsprojPath)))
				return "Could not back up the package references.";
			m_Applied = true;
			const auto& name = m_Request.Name;
			const auto operation = m_Request.Operation;
			if (operation == Action::Remove) {
				auto result = Installer::CheckCanUninstall(project, name);
				if (result.Success) result = Installer::UninstallFromProject(project, name);
				if (!result.Success) return result.Message;
				Message = "Removed " + name + " from this project. Its files are still available locally.";
			} else {
				if (operation == Action::Install || operation == Action::Create || operation == Action::Local || operation == Action::Git) {
					const auto result = Installer::InstallToProject(project, name);
					if (!result.Success) return result.Message;
					Message = (operation == Action::Create ? "Created and installed " : "Installed ") + name + ".";
				} else if (operation == Action::Restore) Message = "Restored locked packages.";
				else if (operation == Action::Update) Message = "Updated " + name + ".";
				else Message = "Rebuilt project packages.";
				const auto manifests = Installer::EnumerateAll(m_Root);
				const auto available = Installer::ToPackageManifests(manifests);
				for (const auto& hint : m_Hints) {
					for (const auto& module : CollectRequiredModules(available, hint.Name)) {
						if (project.HasModule(module)) continue;
						const auto enabled = Installer::EnableModule(project, module);
						if (!enabled.Success) return enabled.Message;
					}
				}
				const auto resolution = Installer::ResolveProject(project, manifests);
				for (const auto& issue : resolution.Issues)
					if (issue.Level == PackageIssue::Severity::Error) return issue.Package + " " + issue.Message;
			}
			if (!Installer::UpdateLock(project, m_Hints)) return "Could not update packages-lock.json.";
			// Adding and removing a direct reference already regenerated the imports.
			if (m_Packages == project.Packages && !Installer::RegeneratePackageReferences(project))
				return "Could not update FunkePackages.props or its project import.";
			return {};
		}

		std::string Load(const FunkeProject& project) {
			PackageHost::LoadInstalled();
			const auto manifests = Installer::EnumerateAll(project.RootDirectory);
			const auto available = Installer::ToPackageManifests(manifests);
			const auto resolution = Installer::ResolveProject(project, manifests);
			for (const auto& manifest : manifests) {
				const auto& name = manifest.Name;
				if (std::ranges::find(resolution.LoadOrder, name) == resolution.LoadOrder.end()) continue;
				if (m_Request.Operation != Action::Rebuild && name != m_Request.Name
					&& std::ranges::none_of(m_Hints, [&](const auto& hint) { return hint.Name == name; })) continue;
				if (!Installer::ShouldRollbackAfterLoad(manifest, PackageHost::IsPackageLoaded(name))) continue;
				const auto required = CollectRequiredModules(available, name);
				if (std::ranges::any_of(required, [](const auto& id) {
					const auto module = EngineModules::FromId(id);
					return module && !EngineModules::IsActive(*module);
				})) continue;
				const auto* failure = PackageHost::FindLoadFailure(name);
				const bool initFailed = failure && failure->Reason.starts_with("FunkePackage_OnLoad");
				return name + (initFailed ? " failed to initialize. " : " failed to load. ")
					+ (failure ? failure->Reason : "See the Log for details.");
			}
			return {};
		}

		Request m_Request;
		std::string m_Root, m_Config = FunkeProject::GetActiveBuildConfiguration();
		fs::path m_Directory, m_Engine;
		PackageUpdateTransaction m_Transaction;
		std::vector<PackageLockEntry> m_Hints;
		std::vector<std::string> m_Packages, m_Modules;
		bool m_Applied = false;
		mutable std::mutex m_Mutex;
		std::string m_Stage = "Preparing packages...";
		std::future<std::string> m_Work;
	};
}

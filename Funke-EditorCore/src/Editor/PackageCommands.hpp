#pragma once

#include "Core/Application.hpp"
#include "Core/PackageHost.hpp"
#include "DevTools/DevConsole.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/Json.hpp"

#include <algorithm>

namespace Funke::PackageCommands {
	// Both shells expose the same commands and JSON to CLI clients, including when the panel is closed.
	inline std::string Describe(Json::Value& state, const std::string& packageName) {
		if (!packageName.empty()) {
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			std::string installedVersion;
			for (const FunkePackageManifest& manifest : FunkePackageInstaller::EnumerateAll(project ? project->RootDirectory : std::string{})) {
				if (manifest.Name == packageName && !manifest.IsEngine) installedVersion = manifest.Version;
			}
			state.AddMember("package", packageName);
			state.AddMember("installedVersion", installedVersion);
			state.AddMember("inProject", project && std::find(project->Packages.begin(), project->Packages.end(), packageName) != project->Packages.end());
			std::string loadedVersion;
			for (const LoadedPackage& loaded : PackageHost::GetLoaded()) {
				if (loaded.Name == packageName) loadedVersion = loaded.Version.empty() ? std::string("loaded") : loaded.Version;
			}
			state.AddMember("loadedVersion", loadedVersion);
			const PackageLoadFailure* failure = PackageHost::FindLoadFailure(packageName);
			state.AddMember("loadFailure", failure ? Json::Value(failure->Reason) : Json::Value());
		}
		Json::Value loaded = Json::Value::MakeArray();
		for (const LoadedPackage& package : PackageHost::GetLoaded()) loaded.Append(package.Name);
		state.AddMember("loadedPackages", loaded);
		Json::Value failures = Json::Value::MakeArray();
		for (const PackageLoadFailure& failure : PackageHost::GetLoadFailures()) {
			Json::Value row = Json::Value::MakeObject();
			row.AddMember("name", failure.Name);
			row.AddMember("version", failure.Version);
			row.AddMember("reason", failure.Reason);
			failures.Append(std::move(row));
		}
		state.AddMember("loadFailures", failures);
		return Json::Stringify(state);
	}

	template<class GetManager>
	void Register(GetManager manager) {
		DevConsole::Register("package.status", "package.status [name]",
			"Package Manager state as JSON: busy, registry, last status and error, installed and loaded version of [name].",
			[manager](const std::vector<std::string>& args) -> DevCommandResult {
				return DevCommandResult::Ok(manager().DescribeStateJson(args.empty() ? std::string() : args[0]));
			});
		DevConsole::Register("package.registry", "package.registry",
			"Fetches the package registry again, like the Package Manager's refresh.",
			[manager](const std::vector<std::string>&) -> DevCommandResult {
				manager().RequestRegistryRefresh();
				return DevCommandResult::Ok("registry refresh requested; poll package.status");
			});
		DevConsole::Register("package.restore", "package.restore", "Restore available locked versions using the Package Manager.",
			[manager](const std::vector<std::string>& args) -> DevCommandResult {
				if (!args.empty()) return DevCommandResult::Error("package.restore takes no arguments");
				if (Application::GetIsPlaying()) return DevCommandResult::Error("stop Play mode first");
				std::string message;
				if (!manager().StartRestoreCommand(message)) return DevCommandResult::Error(message);
				return DevCommandResult::Ok(message);
			});
		auto install = [manager](bool update) {
			return [manager, update](const std::vector<std::string>& args) -> DevCommandResult {
				if (args.size() != 1) return DevCommandResult::Error(update ? "package.update needs a package name" : "package.install needs a package name");
				if (Application::GetIsPlaying()) return DevCommandResult::Error("stop Play mode first");
				std::string message;
				if (!manager().StartRegistryInstallCommand(args[0], update, message)) return DevCommandResult::Error(message);
				return DevCommandResult::Ok(message.empty() ? std::string("started; poll package.status") : message);
			};
		};
		DevConsole::Register("package.install", "package.install <name>",
			"Installs a registry package through the Package Manager's Install button handler.", install(false));
		DevConsole::Register("package.update", "package.update <name>",
			"Updates a project package through the Package Manager's Update button handler (rolls back on failure).", install(true));
	}

	inline void Unregister() {
		for (const char* name : { "package.status", "package.registry", "package.install", "package.update", "package.restore" }) {
			DevConsole::Unregister(name);
		}
	}
}

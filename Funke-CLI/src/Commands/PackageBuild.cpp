#include "pch.hpp"
#include "PackageBuild.hpp"

#include "Core/PackageHost.hpp"
#include "Packages/PackageManifest.hpp"
#include "Packages/PackageResolver.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/PackageAutoRebuild.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace Funke::Cli::PackageBuild {

	std::vector<Entry> Plan(const FunkeProject& project, std::string_view configuration, std::string_view engineSha256) {
		std::vector<Entry> entries;
		if (project.Packages.empty() || project.PackagesDirectory.empty()) return entries;

		const std::vector<PackageManifest> manifests = PackageHostDetail::DiscoverPackageManifests(project);
		const PackageResolution resolution = ResolvePackages(manifests, project.Packages, GetEngineCompatibilityVersion());
		const std::vector<std::string> stale =
			PackageHostDetail::FindStaleProjectNativePackages(project, configuration, engineSha256);
		const std::vector<std::string> staleManaged =
			PackageAutoRebuild::FindStaleManagedPackages(project, std::string(configuration));
		const auto contains = [](const std::vector<std::string>& names, const std::string& name) {
			return std::find(names.begin(), names.end(), name) != names.end();
		};
		for (const std::string& name : resolution.LoadOrder) {
			const auto manifest = std::find_if(manifests.begin(), manifests.end(),
				[&](const PackageManifest& candidate) { return candidate.Name == name; });
			if (manifest == manifests.end()) continue;
			const bool native = manifest->HasNativeLayer || manifest->HasNativeStandaloneLayer;
			// Listed: every native package the workspace builds, and C# packages whose assembly is out of date.
			if (!contains(stale, name) && !contains(staleManaged, name)) {
				if (!native) continue;
				std::ifstream manifestFile(Path::FromUtf8(manifest->PackageDir) / std::string(PackageManifest::k_FileName), std::ios::binary);
				const std::string text((std::istreambuf_iterator<char>(manifestFile)), std::istreambuf_iterator<char>());
				if (!PackageManifest::HasLocalBuildInputs(text)) continue;
			}

			Entry entry{ name };
			entry.Stale = contains(stale, name) || contains(staleManaged, name);
			if (contains(stale, name)) {
				std::vector<std::filesystem::path> candidates;
				PackageHostDetail::AppendProjectNativeCandidates(project, configuration, { name }, candidates);
				if (candidates.empty()) entry.Reason = "no native " + std::string(configuration) + " build";
				else if (PackageHostDetail::ValidateNativePackageCompatibility(candidates.front(), engineSha256, entry.Reason)) {
					entry.Reason = "sources changed since the last build";
				}
			}
			else if (entry.Stale) {
				entry.Reason = "C# assembly missing or older than its sources";
			}
			entries.push_back(std::move(entry));
		}
		return entries;
	}

	std::vector<std::string> FirstErrorLines(std::string_view output, std::string_view packageName, std::size_t maxLines) {
		return PackageAutoRebuild::FirstErrorLines(output, packageName, maxLines);
	}

} // namespace Funke::Cli::PackageBuild

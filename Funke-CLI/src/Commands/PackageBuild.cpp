#include "pch.hpp"
#include "PackageBuild.hpp"

#include "Core/PackageHost.hpp"
#include "Packages/PackageManifest.hpp"
#include "Packages/PackageResolver.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <filesystem>

namespace Funke::Cli::PackageBuild {

	std::vector<Entry> Plan(const FunkeProject& project, std::string_view configuration, std::string_view engineSha256) {
		std::vector<Entry> entries;
		if (project.Packages.empty() || project.PackagesDirectory.empty()) return entries;

		const std::vector<PackageManifest> manifests = PackageHostDetail::DiscoverPackageManifests(project);
		const PackageResolution resolution = ResolvePackages(manifests, project.Packages, GetEngineCompatibilityVersion());
		const std::filesystem::path projectPackages = Path::FromUtf8(project.PackagesDirectory);
		const std::vector<std::string> stale =
			PackageHostDetail::FindStaleProjectNativePackages(project, configuration, engineSha256);
		for (const std::string& name : resolution.LoadOrder) {
			const auto manifest = std::find_if(manifests.begin(), manifests.end(),
				[&](const PackageManifest& candidate) { return candidate.Name == name; });
			if (manifest == manifests.end() || !(manifest->HasNativeLayer || manifest->HasNativeStandaloneLayer)) continue;
			std::error_code error;
			if (!std::filesystem::equivalent(Path::FromUtf8(manifest->PackageDir).parent_path(), projectPackages, error) || error) continue;

			Entry entry{ name };
			entry.Stale = std::find(stale.begin(), stale.end(), name) != stale.end();
			if (entry.Stale) {
				std::vector<std::filesystem::path> candidates;
				PackageHostDetail::AppendProjectNativeCandidates(project, configuration, { name }, candidates);
				if (candidates.empty()) entry.Reason = "no native " + std::string(configuration) + " build";
				else PackageHostDetail::ValidateNativePackageCompatibility(candidates.front(), engineSha256, entry.Reason);
			}
			entries.push_back(std::move(entry));
		}
		return entries;
	}

	std::vector<std::string> FirstErrorLines(std::string_view output, std::string_view packageName, std::size_t maxLines) {
		const auto isError = [](std::string_view line) {
			// MSBuild's "0 Error(s)" summary is not an error.
			return line.find(": error ") != std::string_view::npos || line.find(": fatal error ") != std::string_view::npos
				|| line.find("error MSB") != std::string_view::npos || line.find("error CS") != std::string_view::npos
				|| line.find("error LNK") != std::string_view::npos || line.find("error: ") != std::string_view::npos
				|| line.rfind("make: ***", 0) == 0;
		};
		const std::string marker = "Pkg." + std::string(packageName) + ".";
		std::vector<std::string> own;
		std::vector<std::string> other;
		std::size_t start = 0;
		while (start < output.size()) {
			std::size_t end = output.find('\n', start);
			if (end == std::string_view::npos) end = output.size();
			std::string_view line = output.substr(start, end - start);
			start = end + 1;
			while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
			while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
			if (line.empty() || !isError(line)) continue;
			std::vector<std::string>& bucket = !packageName.empty() && line.find(marker) != std::string_view::npos ? own : other;
			if (std::find(bucket.begin(), bucket.end(), line) == bucket.end()) bucket.emplace_back(line);
		}
		own.insert(own.end(), other.begin(), other.end());
		if (own.size() > maxLines) own.resize(maxLines);
		return own;
	}

} // namespace Funke::Cli::PackageBuild

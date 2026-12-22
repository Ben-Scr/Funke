#include "pch.hpp"
#include "Project/PackageAutoRebuild.hpp"

#include "Core/Log.hpp"
#include "Core/PackageHost.hpp"
#include "Packages/PackageManifest.hpp"
#include "Packages/PackageResolver.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iterator>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Funke::PackageAutoRebuild {

	namespace {
		const PackageManifest* FindManifest(const std::vector<PackageManifest>& manifests, const std::string& name) {
			const auto found = std::find_if(manifests.begin(), manifests.end(),
				[&](const PackageManifest& manifest) { return manifest.Name == name; });
			return found == manifests.end() ? nullptr : &*found;
		}

		bool HasSources(const PackageManifest& manifest) {
			std::ifstream file(Path::FromUtf8(manifest.PackageDir) / std::string(PackageManifest::k_FileName), std::ios::binary);
			const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
			return PackageManifest::HasLocalBuildInputs(text);
		}

		// Changes whenever a stale package's sources do, so a failed attempt is retried after an edit.
		std::string InputsKey(const FunkeProject& project, const std::vector<std::string>& stale) {
			const std::vector<PackageManifest> manifests = PackageHostDetail::DiscoverPackageManifests(project);
			std::string key;
			for (const std::string& name : stale) {
				key += name + "@";
				if (const PackageManifest* manifest = FindManifest(manifests, name)) {
					const auto packageDir = Path::FromUtf8(manifest->PackageDir);
					const auto newest = std::max(PackageHostDetail::GetNewestPackageSourceTime(packageDir, false),
						PackageHostDetail::GetNewestPackageSourceTime(packageDir, true));
					key += std::to_string(static_cast<long long>(newest.time_since_epoch().count()));
				}
				key += ";";
			}
			return key;
		}

		std::vector<std::string> StaleSet(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256) {
			std::vector<std::string> stale = PackageHostDetail::FindStaleProjectNativePackages(project, configuration, engineSha256);
			for (std::string& name : FindStaleManagedPackages(project, configuration)) {
				if (std::find(stale.begin(), stale.end(), name) == stale.end()) stale.push_back(std::move(name));
			}
			return stale;
		}

		void WriteRecord(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256,
			const std::string& inputs, bool succeeded, const std::vector<std::string>& errors) {
			Json::Value record = Json::Value::MakeObject();
			record.AddMember("engineSha256", std::string(engineSha256));
			record.AddMember("inputs", inputs);
			record.AddMember("succeeded", succeeded);
			record.AddMember("log", Path::ToUtf8(GetLogPath(project.RootDirectory, configuration)));
			Json::Value& list = record.AddMember("errors", Json::Value::MakeArray());
			for (const std::string& line : errors) list.Append(Json::Value(line));
			const std::filesystem::path path = GetRecordPath(project.RootDirectory, configuration);
			std::error_code error;
			std::filesystem::create_directories(path.parent_path(), error);
			if (!File::WriteAllText(Path::ToUtf8(path), Json::Stringify(record, true))) {
				FNK_CORE_WARN_TAG("ProjectPackages", "Could not record the package rebuild in {}", Path::ToUtf8(path));
			}
		}

		std::string TimeSuffix() {
			const std::time_t now = std::time(nullptr);
			std::tm local{};
#ifdef FNK_PLATFORM_WINDOWS
			localtime_s(&local, &now);
#else
			localtime_r(&now, &local);
#endif
			char text[32]{};
			std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &local);
			return text;
		}

		bool IsLeftover(const std::filesystem::path& path) {
			return Path::ToUtf8(path.filename()).find(".locked-") != std::string::npos;
		}

		bool IsBinary(const std::filesystem::path& path) {
			std::string extension = Path::ToUtf8(path.extension());
			std::transform(extension.begin(), extension.end(), extension.begin(),
				[](unsigned char character) { return static_cast<char>(std::tolower(character)); });
			return extension == ".dll" || extension == ".pdb" || extension == ".exe" || extension == ".so" || extension == ".dylib";
		}

		bool IsHeld(const std::filesystem::path& path) {
#ifdef FNK_PLATFORM_WINDOWS
			// A loaded library is a mapped image: it opens for reading and renaming, never for writing.
			const HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_WRITE,
				FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (handle == INVALID_HANDLE_VALUE) {
				const DWORD error = ::GetLastError();
				return error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
			}
			::CloseHandle(handle);
			return false;
#else
			// POSIX linkers replace the file; a mapped copy stays valid.
			(void)path;
			return false;
#endif
		}
	}

	std::filesystem::path GetRecordPath(const std::string& projectRootDir, const std::string& configuration) {
		return Path::FromUtf8(projectRootDir) / ".funke" / "build" / "packages" / ("auto-rebuild-" + configuration + ".json");
	}

	std::filesystem::path GetLogPath(const std::string& projectRootDir, const std::string& configuration) {
		return Path::FromUtf8(projectRootDir) / ".funke" / "build" / "packages" / ("auto-rebuild-" + configuration + ".log");
	}

	std::vector<std::string> FindStaleManagedPackages(const FunkeProject& project, const std::string& configuration) {
		std::vector<std::string> stale;
		if (project.Packages.empty()) return stale;
		const std::vector<PackageManifest> manifests = PackageHostDetail::DiscoverPackageManifests(project);
		const PackageResolution resolution = ResolvePackages(manifests, project.Packages, GetEngineCompatibilityVersion());
		const std::filesystem::path stampPath = PackageHostDetail::GetProjectPackageBuildStampPath(project.RootDirectory, configuration);
		for (const std::string& name : resolution.LoadOrder) {
			const PackageManifest* manifest = FindManifest(manifests, name);
			if (!manifest || !manifest->HasCSharpLayer || !HasSources(*manifest)) continue;
			const std::string target = "Pkg." + name;
			const std::filesystem::path assembly = Path::FromUtf8(
				FunkeProject::GetProjectPackageOutputDirectory(project.RootDirectory, target, configuration)) / (target + ".dll");
			// A shipped prebuilt assembly (Bin/<Platform>-<arch>/) is used when the workspace never built one.
			std::error_code error;
			const std::filesystem::path prebuiltRoot = Path::FromUtf8(manifest->PackageDir) / "Bin";
			if (!std::filesystem::exists(assembly, error)) {
				if (!std::filesystem::exists(prebuiltRoot, error)) stale.push_back(name);
				continue;
			}
			std::filesystem::file_time_type built = std::filesystem::last_write_time(assembly, error);
			if (error) continue;
			const std::filesystem::file_time_type stamp = std::filesystem::last_write_time(stampPath, error);
			if (!error && stamp > built) built = stamp;
			if (PackageHostDetail::GetNewestPackageSourceTime(Path::FromUtf8(manifest->PackageDir), true) > built) stale.push_back(name);
		}
		return stale;
	}

	Inspection Inspect(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256) {
		Inspection inspection;
		inspection.Stale = StaleSet(project, configuration, engineSha256);
		if (inspection.Stale.empty()) return inspection;

		const std::filesystem::path recordPath = GetRecordPath(project.RootDirectory, configuration);
		std::error_code error;
		if (!std::filesystem::is_regular_file(recordPath, error)) return inspection;
		Json::Value record;
		if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(recordPath)), record) || !record.IsObject()) return inspection;
		const Json::Value* succeeded = record.FindMember("succeeded");
		const Json::Value* engine = record.FindMember("engineSha256");
		const Json::Value* inputs = record.FindMember("inputs");
		if (!succeeded || succeeded->AsBoolOr(true) || !engine || !inputs) return inspection;
		if (engine->AsStringOr() != engineSha256 || inputs->AsStringOr() != InputsKey(project, inspection.Stale)) return inspection;

		inspection.Blocked = true;
		if (const Json::Value* log = record.FindMember("log")) inspection.LogPath = log->AsStringOr();
		if (const Json::Value* errors = record.FindMember("errors"); errors && errors->IsArray()) {
			for (const Json::Value& line : errors->GetArray()) inspection.LastErrors.push_back(line.AsStringOr());
		}
		return inspection;
	}

	Result Rebuild(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256,
		const ProjectTooling::CreateProgressCallback& progress) {
		Result result;
		result.LogPath = Path::ToUtf8(GetLogPath(project.RootDirectory, configuration));
		const auto started = std::chrono::steady_clock::now();
		const std::vector<std::string> before = StaleSet(project, configuration, engineSha256);

		if (progress) progress(0.02f, "Preparing package workspace...");
		const auto build = ProjectTooling::PrepareProjectPackages(project, configuration, "x64",
			[&](float value, std::string_view stage) { if (progress) progress(0.05f + 0.9f * value, stage); }, engineSha256);
		const bool built = build.Succeeded;
		result.Output = build.Output;
		result.Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

		result.StillStale = StaleSet(project, configuration, engineSha256);
		for (const std::string& name : before) {
			if (std::find(result.StillStale.begin(), result.StillStale.end(), name) == result.StillStale.end()) result.Rebuilt.push_back(name);
		}
		if (!built) {
			result.Errors = FirstErrorLines(result.Output, before.empty() ? std::string_view() : std::string_view(before.front()), 12);
			if (result.Errors.empty() && !result.Output.empty()) result.Errors.push_back(result.Output.substr(0, 2000));
		}
		else if (!result.StillStale.empty()) {
			// The workspace links the engine build output; a process running another engine copy never matches it.
			std::string names;
			for (const std::string& name : result.StillStale) names += (names.empty() ? "" : ", ") + name;
			result.Errors.push_back("The build succeeded, but " + names + " still does not match the running Funke-Engine "
				"(it links the engine in the SDK's bin folder). Restart with the current engine build.");
		}
		result.Succeeded = built && result.StillStale.empty();

		std::error_code error;
		std::filesystem::create_directories(Path::FromUtf8(result.LogPath).parent_path(), error);
		std::string log = "Automatic package rebuild (" + configuration + ") for: ";
		for (const std::string& name : before) log += name + " ";
		log += "\nResult: " + std::string(result.Succeeded ? "succeeded" : "failed") + "\n\n" + result.Output + "\n";
		(void)File::WriteAllText(result.LogPath, log);
		// Keyed by what is still stale, so the next open does not retry packages that built here.
		WriteRecord(project, configuration, engineSha256, InputsKey(project, result.StillStale), result.Succeeded, result.Errors);
		return result;
	}

	void RecordAttempt(const FunkeProject& project, const std::string& configuration, std::string_view engineSha256,
		bool succeeded, const std::string& output) {
		const std::vector<std::string> stale = StaleSet(project, configuration, engineSha256);
		std::vector<std::string> errors;
		if (!succeeded) {
			errors = FirstErrorLines(output, {}, 12);
			if (errors.empty() && !output.empty()) errors.push_back(output.substr(0, 2000));
			std::error_code error;
			std::filesystem::create_directories(GetLogPath(project.RootDirectory, configuration).parent_path(), error);
			(void)File::WriteAllText(Path::ToUtf8(GetLogPath(project.RootDirectory, configuration)), output);
		}
		WriteRecord(project, configuration, engineSha256, InputsKey(project, stale), succeeded && stale.empty(), errors);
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

	std::vector<std::filesystem::path> MoveLockedFilesAside(const std::filesystem::path& directory) {
		std::vector<std::filesystem::path> moved;
		std::error_code error;
		if (!std::filesystem::is_directory(directory, error)) return moved;
		std::vector<std::filesystem::path> held;
		for (std::filesystem::recursive_directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, error), end;
			!error && it != end; it.increment(error)) {
			std::error_code entryError;
			if (!it->is_regular_file(entryError) || IsLeftover(it->path()) || !IsBinary(it->path())) continue;
			if (IsHeld(it->path())) held.push_back(it->path());
		}
		const std::string suffix = TimeSuffix();
		for (const std::filesystem::path& path : held) {
			std::filesystem::path target = path;
			target += ".locked-" + suffix;
			for (int attempt = 2; std::filesystem::exists(target, error); ++attempt) {
				target = path;
				target += ".locked-" + suffix + "-" + std::to_string(attempt);
			}
			std::filesystem::rename(path, target, error);
			if (error) {
				FNK_CORE_WARN_TAG("ProjectPackages", "{} is in use and could not be moved aside: {}", Path::ToUtf8(path), error.message());
				continue;
			}
			FNK_CORE_INFO_TAG("ProjectPackages", "{} is in use by another process; moved it aside to {}",
				Path::ToUtf8(path.filename()), Path::ToUtf8(target.filename()));
			moved.push_back(target);
		}
		return moved;
	}

	std::size_t RemoveFreedLeftovers(const std::filesystem::path& directory) {
		std::size_t removed = 0;
		std::error_code error;
		if (!std::filesystem::is_directory(directory, error)) return removed;
		std::vector<std::filesystem::path> leftovers;
		for (std::filesystem::recursive_directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, error), end;
			!error && it != end; it.increment(error)) {
			std::error_code entryError;
			if (it->is_regular_file(entryError) && IsLeftover(it->path())) leftovers.push_back(it->path());
		}
		for (const std::filesystem::path& path : leftovers) {
			std::error_code removeError;
			if (std::filesystem::remove(path, removeError)) ++removed; // still mapped by a process: kept for a later build
		}
		return removed;
	}

} // namespace Funke::PackageAutoRebuild

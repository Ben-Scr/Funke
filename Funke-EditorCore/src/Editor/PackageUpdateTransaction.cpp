#include "Editor/PackageUpdateTransaction.hpp"

#include "Core/Log.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Packages/SemanticVersion.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <chrono>
#include <unordered_set>

namespace Funke {

	namespace {
		std::filesystem::path FindPackageFolder(const std::filesystem::path& packagesDir, const std::string& name) {
			for (const FunkePackageManifest& manifest : FunkePackageInstaller::EnumeratePackages(Path::ToUtf8(packagesDir), false)) {
				if (manifest.Name == name) return Path::FromUtf8(manifest.PackageDir);
			}
			return {};
		}
	}

	PackageUpdateTransaction::PackageUpdateTransaction(std::filesystem::path packagesDir, std::filesystem::path backupRoot)
		: m_PackagesDir(std::move(packagesDir)) {
		// A folder per transaction: leftovers of an interrupted earlier update are never overwritten.
		const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
		m_BackupRoot = std::move(backupRoot) / ("update-" + std::to_string(stamp));
	}

	PackageUpdateTransaction::~PackageUpdateTransaction() {
		if (m_Finished) return;
		std::string error;
		if (!Rollback(error)) {
			FNK_ERROR_TAG("FunkePackages", "Unfinished package update could not be rolled back: {}", error);
		}
		else if (!m_Moved.empty() || !m_Created.empty()) {
			FNK_WARN_TAG("FunkePackages", "Unfinished package update was rolled back.");
		}
	}

	bool PackageUpdateTransaction::CaptureFile(const std::filesystem::path& path) {
		if (path.empty()) return true;
		if (std::any_of(m_Files.begin(), m_Files.end(),
			[&](const CapturedFile& file) { return file.Path == path; })) return true;
		CapturedFile file;
		file.Path = path;
		std::error_code ec;
		const auto status = std::filesystem::symlink_status(path, ec);
		if (status.type() != std::filesystem::file_type::not_found) {
			if (ec || !std::filesystem::is_regular_file(status)) return false;
			const auto size = std::filesystem::file_size(path, ec);
			if (ec) return false;
			file.Bytes = File::ReadAllBytes(Path::ToUtf8(path));
			if (file.Bytes->size() != size) return false;
		}
		m_Files.push_back(std::move(file));
		return true;
	}

	bool PackageUpdateTransaction::CaptureBuildOutput(const std::filesystem::path& output, std::uintmax_t maxBytesPerDirectory) {
		const auto config = output.parent_path();
		const auto bin = config.parent_path();
		if (bin.filename() != "bin" || config.filename().empty() || output.filename().empty()) return false;
		const auto intermediate = bin.parent_path() / "bin-int" / config.filename() / output.filename();
		return CaptureDirectory(output, maxBytesPerDirectory) && CaptureDirectory(intermediate, maxBytesPerDirectory);
	}

	bool PackageUpdateTransaction::CaptureDirectory(const std::filesystem::path& directory, std::uintmax_t maxBytes) {
		if (directory.empty()) return false;
		CapturedDirectory captured;
		captured.Path = directory;
		std::error_code ec;
		captured.Existed = std::filesystem::is_directory(directory, ec);
		if (captured.Existed) {
			std::uintmax_t total = 0;
			for (const auto& entry : std::filesystem::recursive_directory_iterator(directory, ec)) {
				std::error_code typeError;
				if (!entry.is_regular_file(typeError)) continue;
				total += entry.file_size(typeError);
				if (total > maxBytes) return false;
				captured.Files.push_back({ entry.path(), File::ReadAllBytes(Path::ToUtf8(entry.path())) });
			}
			if (ec) return false;
		}
		m_Directories.push_back(std::move(captured));
		return true;
	}

	void PackageUpdateTransaction::RestoreFile(const CapturedFile& file, std::vector<std::string>& problems) {
		std::error_code ec;
		if (file.Bytes) {
			const bool unchanged = std::filesystem::is_regular_file(file.Path, ec)
				&& File::ReadAllBytes(Path::ToUtf8(file.Path)) == *file.Bytes;
			if (unchanged) return;
			ec.clear();
			std::filesystem::create_directories(file.Path.parent_path(), ec);
			if (!File::WriteAllBytes(Path::ToUtf8(file.Path), *file.Bytes)) {
				problems.push_back("could not restore " + Path::ToUtf8(file.Path));
			}
			return;
		}
		if (std::filesystem::is_directory(file.Path, ec)) {
			problems.push_back("expected a file at " + Path::ToUtf8(file.Path));
			return;
		}
		std::filesystem::remove(file.Path, ec);
		if (ec) problems.push_back("could not remove " + Path::ToUtf8(file.Path) + ": " + ec.message());
	}

	void PackageUpdateTransaction::RestoreDirectory(const CapturedDirectory& directory, std::vector<std::string>& problems) {
		std::error_code ec;
		if (!directory.Existed) {
			std::filesystem::remove_all(directory.Path, ec);
			if (ec) problems.push_back("could not remove " + Path::ToUtf8(directory.Path) + ": " + ec.message());
			return;
		}
		std::unordered_set<std::filesystem::path> original;
		original.reserve(directory.Files.size());
		for (const auto& file : directory.Files) original.insert(file.Path);
		std::vector<std::filesystem::path> appeared;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(directory.Path, ec)) {
			std::error_code typeError;
			if (!entry.is_regular_file(typeError)) continue;
			if (!original.contains(entry.path())) appeared.push_back(entry.path());
		}
		for (const std::filesystem::path& path : appeared) RestoreFile({ path, std::nullopt }, problems);
		for (const CapturedFile& file : directory.Files) RestoreFile(file, problems);
	}

	bool PackageUpdateTransaction::MoveAside(const std::string& packageName, std::string& outError) {
		const std::filesystem::path folder = FindPackageFolder(m_PackagesDir, packageName);
		if (folder.empty()) {
			outError = packageName + " is not in this project's Packages folder (engine packages update with the engine).";
			return false;
		}
		std::error_code ec;
		std::filesystem::create_directories(m_BackupRoot, ec);
		const std::filesystem::path saved = m_BackupRoot / folder.filename();
		ec.clear();
		std::filesystem::rename(folder, saved, ec);
		if (ec) {
			outError = "Could not move " + packageName + " aside for the update: " + ec.message()
				+ ". Close programs using its files and retry.";
			return false;
		}
		m_Moved.push_back({ packageName, folder, saved });
		return true;
	}

	std::vector<std::filesystem::path> PackageUpdateTransaction::ListFolders(const std::filesystem::path& directory) {
		std::vector<std::filesystem::path> folders;
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
			std::error_code typeError;
			if (entry.is_directory(typeError)) folders.push_back(entry.path());
		}
		std::sort(folders.begin(), folders.end());
		return folders;
	}

	void PackageUpdateTransaction::RecordCreatedFolders(const std::vector<std::filesystem::path>& before) {
		for (const std::filesystem::path& folder : ListFolders(m_PackagesDir)) {
			if (std::binary_search(before.begin(), before.end(), folder)) continue;
			if (std::find(m_Created.begin(), m_Created.end(), folder) == m_Created.end()) m_Created.push_back(folder);
		}
	}

	bool PackageUpdateTransaction::Rollback(std::string& outError) {
		if (m_Finished) return true;
		std::vector<std::string> problems;
		std::error_code ec;

		// Created folders first: a new release may occupy the moved package's folder name.
		for (auto it = m_Created.rbegin(); it != m_Created.rend(); ++it) {
			ec.clear();
			std::filesystem::remove_all(*it, ec);
			if (ec) problems.push_back("could not remove " + Path::ToUtf8(*it) + ": " + ec.message());
		}
		bool keepBackups = false;
		for (auto it = m_Moved.rbegin(); it != m_Moved.rend(); ++it) {
			ec.clear();
			if (std::filesystem::exists(it->Original, ec)) std::filesystem::remove_all(it->Original, ec);
			ec.clear();
			std::filesystem::rename(it->Saved, it->Original, ec);
			if (ec) {
				keepBackups = true;
				problems.push_back("could not restore " + it->Name + " from " + Path::ToUtf8(it->Saved) + ": " + ec.message());
			}
		}
		for (const CapturedFile& file : m_Files) RestoreFile(file, problems);
		for (const CapturedDirectory& directory : m_Directories) RestoreDirectory(directory, problems);
		if (!keepBackups) {
			ec.clear();
			std::filesystem::remove(m_BackupRoot, ec);
		}

		m_Finished = true;
		if (problems.empty()) return true;
		outError.clear();
		for (const std::string& problem : problems) outError += (outError.empty() ? "" : "; ") + problem;
		return false;
	}

	void PackageUpdateTransaction::Commit() {
		if (m_Finished) return;
		std::error_code ec;
		std::filesystem::remove_all(m_BackupRoot, ec);
		if (ec) FNK_WARN_TAG("FunkePackages", "Could not delete package backup {}: {}", Path::ToUtf8(m_BackupRoot), ec.message());
		m_Finished = true;
	}

	std::vector<std::string> PackageUpdateTransaction::GetReplacedPackageNames() const {
		std::vector<std::string> names;
		for (const MovedPackage& moved : m_Moved) names.push_back(moved.Name);
		return names;
	}

	std::vector<std::string> PackageUpdateTransaction::GetCreatedFolderNames() const {
		std::vector<std::string> names;
		for (const std::filesystem::path& folder : m_Created) names.push_back(Path::ToUtf8(folder.filename()));
		return names;
	}

	RegistryStepsResult RunRegistryInstallSteps(const std::vector<PackageInstallStep>& steps,
		const std::filesystem::path& packagesDir, PackageUpdateTransaction& transaction,
		const RegistryStepDownloader& download, const RegistryStepProgress& progress) {
		RegistryStepsResult result;
		auto fail = [&](std::string error) {
			std::string rollbackError;
			if (!transaction.Rollback(rollbackError)) {
				error += "\n\nThe previous packages could not be fully restored: " + rollbackError;
			}
			result.Error = std::move(error);
			result.LockHints.clear();
			return result;
		};

		for (size_t i = 0; i < steps.size(); ++i) {
			const PackageInstallStep& step = steps[i];
			if (progress) progress(i, step);

			if (step.Kind == PackageInstallStep::Action::Update) {
				std::string error;
				if (!transaction.MoveAside(step.Name, error)) return fail(std::move(error));
			}

			const std::vector<std::filesystem::path> before = PackageUpdateTransaction::ListFolders(packagesDir);
			std::string downloadError;
			const bool downloaded = download(step, downloadError);
			// Recorded on failure too: whatever a failed extraction left behind is not part of the project.
			transaction.RecordCreatedFolders(before);
			if (!downloaded) {
				return fail(step.Name + " " + step.Version + ": "
					+ (downloadError.empty() ? std::string("download failed.") : downloadError));
			}

			const std::filesystem::path installed = FindPackageFolder(packagesDir, step.Name);
			const auto manifest = installed.empty() ? std::nullopt : FunkePackageInstaller::ReadManifest(Path::ToUtf8(installed));
			if (!manifest) {
				return fail("The archive for " + step.Name + " " + step.Version + " does not contain a valid " + step.Name + " package.");
			}
			const auto expected = SemanticVersion::Parse(step.Version);
			const auto actual = SemanticVersion::Parse(manifest->Version);
			if (manifest->Version != step.Version && !(expected && actual && *expected == *actual)) {
				return fail("The registry lists " + step.Name + " " + step.Version + ", but the archive contains " + manifest->Version + ".");
			}
			result.LockHints.push_back({ step.Name, manifest->Version, "registry", step.DownloadUrl, step.Sha256, {} });
		}

		result.Success = true;
		return result;
	}

}

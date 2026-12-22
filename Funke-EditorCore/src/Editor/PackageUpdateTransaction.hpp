#pragma once

#include "Packages/PackageLock.hpp"
#include "Packages/PackageRegistryIndex.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Funke {

	// Undo record for one registry install/update, kept until the package build and load succeed:
	// replaced package folders (moved aside), folders the downloads created and the project files
	// the follow-up steps rewrite (packages-lock.json, FunkePackages.props, the .csproj).
	class PackageUpdateTransaction {
	public:
		PackageUpdateTransaction(std::filesystem::path packagesDir, std::filesystem::path backupRoot);
		~PackageUpdateTransaction();

		PackageUpdateTransaction(const PackageUpdateTransaction&) = delete;
		PackageUpdateTransaction& operator=(const PackageUpdateTransaction&) = delete;

		// Records the bytes (or absence) of a file so Rollback can put it back exactly.
		void CaptureFile(const std::filesystem::path& path);
		// MSBuild may copy cached and reference assemblies back into bin after a rollback.
		bool CaptureBuildOutput(const std::filesystem::path& output, std::uintmax_t maxBytesPerDirectory);
		// Records every file under a build output folder; Rollback deletes files that appeared and restores changed ones.
		// False (nothing recorded) when the folder holds more than `maxBytes`.
		bool CaptureDirectory(const std::filesystem::path& directory, std::uintmax_t maxBytes);

		// Moves the installed folder of `packageName` aside; Rollback moves it back.
		bool MoveAside(const std::string& packageName, std::string& outError);

		// Folders that appeared directly under the Packages folder since `before` belong to this transaction.
		void RecordCreatedFolders(const std::vector<std::filesystem::path>& before);
		static std::vector<std::filesystem::path> ListFolders(const std::filesystem::path& directory);

		// Removes created folders, restores moved-aside packages and captured files. Idempotent.
		bool Rollback(std::string& outError);
		// Drops the backups; the new state stays.
		void Commit();

		bool IsOpen() const { return !m_Finished; }
		bool ReplacedPackages() const { return !m_Moved.empty(); }
		std::vector<std::string> GetReplacedPackageNames() const;
		std::vector<std::string> GetCreatedFolderNames() const;

	private:
		struct MovedPackage {
			std::string Name;
			std::filesystem::path Original;
			std::filesystem::path Saved;
		};
		struct CapturedFile {
			std::filesystem::path Path;
			std::optional<std::vector<std::uint8_t>> Bytes;
		};
		struct CapturedDirectory {
			std::filesystem::path Path;
			bool Existed = false;
			std::vector<CapturedFile> Files;
		};

		static void RestoreFile(const CapturedFile& file, std::vector<std::string>& problems);
		static void RestoreDirectory(const CapturedDirectory& directory, std::vector<std::string>& problems);

		std::filesystem::path m_PackagesDir;
		std::filesystem::path m_BackupRoot;
		std::vector<MovedPackage> m_Moved;
		std::vector<std::filesystem::path> m_Created;
		std::vector<CapturedFile> m_Files;
		std::vector<CapturedDirectory> m_Directories;
		bool m_Finished = false;
	};

	struct RegistryStepsResult {
		bool Success = false;
		std::string Error;
		// One entry per downloaded and verified release.
		std::vector<PackageLockEntry> LockHints;
	};

	// Downloads, verifies and extracts one release into the Packages folder; the editor runs Funke-PackageTool here.
	using RegistryStepDownloader = std::function<bool(const PackageInstallStep& step, std::string& outError)>;
	using RegistryStepProgress = std::function<void(size_t index, const PackageInstallStep& step)>;

	// The Package Manager's install/update steps. On failure `transaction` is already rolled back.
	RegistryStepsResult RunRegistryInstallSteps(const std::vector<PackageInstallStep>& steps,
		const std::filesystem::path& packagesDir, PackageUpdateTransaction& transaction,
		const RegistryStepDownloader& download, const RegistryStepProgress& progress = {});

}

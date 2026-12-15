#pragma once
#include "Packages/PackageLock.hpp"
#include "Packages/PackageManifest.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	// Lock contract for packages that do not come from the registry:
	//  git:   url (credentials stripped) + full commit id; restore fetches exactly that commit, never a branch head.
	//  local: path (project-relative when inside the project) + SHA-256 over the folder's contents; restore copies
	//         only when the source still hashes to the locked value and otherwise names the package as missing.
	namespace PackageLockSources {

		// https://user:token@host/... -> https://host/...; scp-style git@host:... keeps its ssh user.
		std::string StripCredentials(std::string_view url);
		// Full 40 (SHA-1) or 64 (SHA-256) hex digits.
		bool IsCommitId(std::string_view text);
		// Only remotes git cannot turn into a command: https, ssh, git@ and file://.
		bool IsAllowedGitUrl(std::string_view url);

		// HEAD commit and branch ("" when detached) of a git work tree.
		bool ReadGitCheckout(const std::filesystem::path& directory, std::string& outCommit, std::string& outRef,
			std::string* outError = nullptr);

		// Lowercase hex SHA-256 over every file's relative path and bytes; .git, .vs, obj and bin-int are skipped.
		bool ComputeContentSha256(const std::filesystem::path& directory, std::string& outHex, std::string* outError = nullptr);

		std::string MakeLocalPath(const std::filesystem::path& source, const std::filesystem::path& projectRoot);
		std::filesystem::path ResolveLocalPath(std::string_view recorded, const std::filesystem::path& projectRoot);

		// Lock entries for a freshly installed package; false with outError when the source cannot be pinned.
		bool MakeGitEntry(const std::string& name, const std::string& version, std::string_view url,
			const std::filesystem::path& checkout, PackageLockEntry& outEntry, std::string* outError = nullptr);
		bool MakeLocalEntry(const std::string& name, const std::string& version, const std::filesystem::path& source,
			const std::filesystem::path& projectRoot, PackageLockEntry& outEntry, std::string* outError = nullptr);

		// Git entries follow their checkout's HEAD so the lock always names what is installed.
		void RefreshFromDisk(PackageLock& lock, const std::vector<PackageManifest>& manifests);

		struct Availability {
			bool Restorable = false;
			// What restore will do, or the concrete step the user has to take.
			std::string Text;
		};
		// Cheap check for the UI (no network, no hashing). Registry entries are planned elsewhere.
		Availability Describe(const PackageLockEntry& entry, const std::filesystem::path& projectRoot);

	}

	struct LockedSourceRestoreOptions {
		std::chrono::milliseconds GitTimeout = std::chrono::minutes(5);
		std::function<void(size_t index, const PackageLockEntry& entry)> Progress;
	};

	struct LockedSourceRestoreResult {
		bool Success = false;
		std::string Error;
		// Folders created under the packages folder; empty unless Success.
		std::vector<std::filesystem::path> InstalledFolders;
		std::vector<PackageLockEntry> LockHints;
	};

	// Restores locked git/local packages all-or-nothing: every entry is fetched or copied into a staging folder and
	// verified (commit, content hash, manifest name and version) before any of them moves into `packagesDir`.
	// On failure the packages folder is unchanged.
	LockedSourceRestoreResult RestoreLockedSources(const std::vector<PackageLockEntry>& entries,
		const std::filesystem::path& projectRoot, const std::filesystem::path& packagesDir,
		const LockedSourceRestoreOptions& options = {});

}

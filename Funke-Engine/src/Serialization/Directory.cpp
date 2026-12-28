#include <pch.hpp>
#include "Core/UUID.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Directory.hpp"
#include "Path.hpp"
#include <filesystem>

namespace Funke {

	void Directory::Create(const std::string& dir, bool recursive) {
		if (recursive)
			std::filesystem::create_directories(Path::FromUtf8(dir));
		else
			std::filesystem::create_directory(Path::FromUtf8(dir));
	}

	bool Directory::Exists(const std::string& dir) {
		std::error_code ec;
		const std::filesystem::path nativeDir = Path::FromUtf8(dir);
		return std::filesystem::exists(nativeDir, ec) && std::filesystem::is_directory(nativeDir, ec);
	}

	bool Directory::Delete(const std::string& path) {
		std::error_code ec;
		const std::filesystem::path nativePath = Path::FromUtf8(path);
		if (!std::filesystem::exists(nativePath, ec) || ec)
			return false;

		if (std::filesystem::is_directory(nativePath, ec)) {
			const auto removed = std::filesystem::remove_all(nativePath, ec);
			// A partial removal also invalidates descendant paths.
			AssetRegistry::MarkDirty();
			return removed > 0 && !ec;
		}

		if (AssetRegistry::IsMetaFilePath(path)) return std::filesystem::remove(nativePath, ec);

		// Move the sidecar out of the way first. A locked sidecar must leave the asset intact.
		const auto absolute = std::filesystem::absolute(nativePath, ec);
		if (ec) return false;
		const auto asset = Path::ToUtf8(Path::CanonicalIdentity(absolute));
		const bool link = std::filesystem::is_symlink(absolute, ec);
		if (ec) return false;
		const auto meta = Path::FromUtf8(AssetRegistry::GetMetaPath(Path::ToUtf8(absolute)));
		std::filesystem::path staged;
		const auto status = std::filesystem::symlink_status(meta, ec);
		if (status.type() != std::filesystem::file_type::not_found) {
			if (ec || !std::filesystem::is_regular_file(status)) return false;
#ifdef FNK_PLATFORM_WINDOWS
			if ((status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none) return false;
#endif
			staged = meta.parent_path() / (".delete-" + std::to_string(static_cast<uint64_t>(UUID())) + ".meta");
			std::filesystem::rename(meta, staged, ec);
			if (ec) return false;
		}
		if (!std::filesystem::remove(absolute, ec)) {
			if (!staged.empty()) {
				std::filesystem::rename(staged, meta, ec);
				if (ec) AssetRegistry::MarkDirty();
			}
			return false;
		}
		if (link) AssetRegistry::MarkDirty();
		else AssetRegistry::ForgetAssetPathIncremental(asset);
		return staged.empty() || std::filesystem::remove(staged, ec);
	}

	namespace {
		bool AvailableTarget(const std::filesystem::path& source, const std::filesystem::path& target) {
			namespace fs = std::filesystem;
			std::error_code ec;
			const auto status = fs::symlink_status(target, ec);
			if (status.type() == fs::file_type::not_found) return true;
			// A case-only rename can refer to the same entry on a case-insensitive volume.
			if (ec || fs::is_symlink(status) || !fs::equivalent(source, target, ec) || ec) return false;
			return fs::is_directory(status) || fs::hard_link_count(target, ec) == 1;
		}

		bool RenameWithMetadata(const std::filesystem::path& source, const std::filesystem::path& target) {
			std::error_code ec;
			const bool file = std::filesystem::is_regular_file(source, ec);
			if (ec || !AvailableTarget(source, target)) return false;
			if (source == target) return true;
			const auto from = Path::ToUtf8(Path::CanonicalIdentity(source));
			const auto to = Path::ToUtf8(std::filesystem::absolute(target, ec));
			if (ec) return false;
			if (file && !AssetRegistry::IsMetaFilePath(from) &&
				!AvailableTarget(Path::FromUtf8(AssetRegistry::GetMetaPath(from)), Path::FromUtf8(AssetRegistry::GetMetaPath(to))))
				return false;
			std::filesystem::rename(source, target, ec);
			if (ec) return false;
			if (!file) {
				AssetRegistry::MarkDirty();
				return true;
			}
			if (AssetRegistry::MoveCompanionMetadata(from, to)) return true;

			std::filesystem::rename(target, source, ec);
			if (ec) AssetRegistry::MarkDirty();
			return false;
		}
	}

	bool Directory::Move(const std::string& from, const std::string& to) {
		std::error_code ec;
		const std::filesystem::path source = Path::FromUtf8(from);
		if (!std::filesystem::exists(source, ec) || ec)
			return false;

		std::filesystem::path dest = Path::FromUtf8(to);
		if (std::filesystem::is_directory(dest, ec)) {
			dest /= source.filename();
		}

		return RenameWithMetadata(source, dest);
	}

	bool Directory::Rename(const std::string& path, const std::string& newName) {
		std::error_code ec;
		const std::filesystem::path nativePath = Path::FromUtf8(path);
		if (!std::filesystem::exists(nativePath, ec) || ec)
			return false;

		std::filesystem::path target = nativePath.parent_path() / Path::FromUtf8(newName);
		return RenameWithMetadata(nativePath, target);
	}

	std::vector<std::string> Directory::GetAllFiles(const std::string& dir) {
		std::vector<std::string> files;
		std::error_code ec;

		const std::filesystem::path base = Path::FromUtf8(dir);
		if (!std::filesystem::exists(base, ec) || ec) return {};
		if (!std::filesystem::is_directory(base, ec) || ec) return {};

		for (std::filesystem::directory_iterator it(base, ec), end; it != end && !ec; it.increment(ec)) {
			const std::filesystem::directory_entry& entry = *it;
			std::error_code ec2;
			if (entry.is_regular_file(ec2) && !ec2) {
				const std::string entryPath = Path::ToUtf8(entry.path());
				if (AssetRegistry::IsMetaFilePath(entryPath)) {
					continue;
				}
				files.push_back(entryPath);
			}
		}

		std::sort(files.begin(), files.end());
		return files;
	}

	std::vector<DirectoryEntry> Directory::GetEntries(const std::string& dir) {
		std::vector<DirectoryEntry> entries;
		std::error_code ec;

		const std::filesystem::path base = Path::FromUtf8(dir);
		if (!std::filesystem::exists(base, ec) || ec) return {};
		if (!std::filesystem::is_directory(base, ec) || ec) return {};

		for (std::filesystem::directory_iterator it(base, ec), end; it != end && !ec; it.increment(ec)) {
			const std::filesystem::directory_entry& entry = *it;
			std::error_code ec2;

			DirectoryEntry e;
			e.Path = Path::ToUtf8(entry.path());
			e.Name = Path::ToUtf8(entry.path().filename());
			e.IsDirectory = entry.is_directory(ec2) && !ec2;
			if (!e.IsDirectory && AssetRegistry::IsMetaFilePath(e.Path)) {
				continue;
			}

			entries.push_back(std::move(e));
		}

		// Sort: directories first, then alphabetical within each group
		std::sort(entries.begin(), entries.end(), [](const DirectoryEntry& a, const DirectoryEntry& b) {
			if (a.IsDirectory != b.IsDirectory)
				return a.IsDirectory > b.IsDirectory;
			return a.Name < b.Name;
		});

		return entries;
	}
}

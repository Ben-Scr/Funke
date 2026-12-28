#pragma once

#include "Assets/AssetRegistry.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke::UIEditor {
	inline bool IsHiddenProjectName(std::string_view name) {
		return name.empty() || name.front() == '.' || name.ends_with(".corrupt") || AssetRegistry::IsMetaFilePath(name);
	}

	inline bool IsHidden(const std::filesystem::path& path) {
		return IsHiddenProjectName(Path::ToUtf8(path.filename()));
	}

	inline constexpr std::array<std::string_view, 5> k_PictureExtensions{ ".png", ".jpg", ".jpeg", ".tga", ".bmp" };

	inline bool IsPicture(std::string_view extension) {
		return std::find(k_PictureExtensions.begin(), k_PictureExtensions.end(), extension) != k_PictureExtensions.end();
	}

	inline bool ProjectFolderNeedsRefresh(const std::filesystem::path& shown,
		std::filesystem::file_time_type stamp, const std::unordered_set<std::filesystem::path>& parents) {
		namespace fs = std::filesystem;
		if (parents.contains(shown)) return true;
		std::error_code error;
		// Directory edits can accompany an unrelated file notification.
		if (fs::last_write_time(shown, error) != stamp || error) return true;
		for (const auto& dir : parents) {
			if (fs::equivalent(shown, dir, error) || error) return true;
		}
		return false;
	}

	struct ProjectAssetSearch {
		std::atomic<bool> Cancel = false, Done = false;
		std::string Query;
		std::vector<std::filesystem::directory_entry> Found;
		bool Truncated = false;

		void Run(const std::filesystem::path& root) {
			// Preserve the editor's byte-wise case folding, including non-ASCII names.
			for (size_t i = 0; i < m_Lower.size(); ++i)
				m_Lower[i] = static_cast<unsigned char>(std::tolower(static_cast<int>(i)));
			Walk(root, Found, JobSystem::IsParallel());
			// One extra hit distinguishes exactly 1,000 matches from a truncated search.
			Truncated = Found.size() > k_MaxFound;
			if (Truncated) Found.resize(k_MaxFound);
		}

	private:
		static constexpr size_t k_MaxFound = 1000;
		static constexpr size_t k_Batch = 32;
		std::array<unsigned char, 256> m_Lower{};
		using Hits = std::vector<std::filesystem::directory_entry>;
		struct Branch {
			std::filesystem::path Root;
			Hits Matches;
			std::exception_ptr Error;
		};

		void ScanBranches(std::vector<Branch>& branches, Hits& hits) const {
			ParallelFor(0, branches.size(), [&](size_t i) {
				auto& branch = branches[i];
				try { Walk(branch.Root, branch.Matches, false); }
				catch (...) { branch.Error = std::current_exception(); }
			}, 1);
			// Only the caller publishes matches, in the original iterator order.
			for (auto& branch : branches) {
				if (branch.Error) std::rethrow_exception(branch.Error);
				for (auto& hit : branch.Matches) {
					if (hits.size() > k_MaxFound) break;
					hits.push_back(std::move(hit));
				}
			}
			branches.clear();
		}

		void Walk(const std::filesystem::path& folder, Hits& hits, bool split) const {
			namespace fs = std::filesystem;
			const auto same = [&](unsigned char a, unsigned char b) { return m_Lower[a] == m_Lower[b]; };
			std::vector<Branch> branches;
			size_t visited = 0;
			std::error_code error;
			for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end;
				!error && it != end; it.increment(error)) {
				if (Cancel) return;
#ifdef FNK_PLATFORM_WINDOWS
				if (it->path().native().ends_with(L".meta")) {
					it.disable_recursion_pending();
					continue;
				}
#endif
				const auto name = Path::ToUtf8(it->path().filename());
				if (IsHiddenProjectName(name)) {
					it.disable_recursion_pending();
					continue;
				}
				if (std::search(name.begin(), name.end(), Query.begin(), Query.end(), same) != name.end()) {
					if (!branches.empty()) ScanBranches(branches, hits);
					if (hits.size() <= k_MaxFound) hits.push_back(*it);
					if (hits.size() > k_MaxFound) return;
				}

				// Broad queries can fill the grid in the first folder. Split only
				// sparse searches and leave symlink traversal to the iterator.
				if (!split || hits.size() >= k_Batch) continue;
				std::error_code statusError;
				if (it->symlink_status(statusError).type() != fs::file_type::directory || ++visited <= k_Batch) continue;
				branches.push_back({ it->path(), {}, {} });
				it.disable_recursion_pending();
				if (branches.size() == k_Batch) {
					ScanBranches(branches, hits);
					if (hits.size() > k_MaxFound) return;
				}
			}
			if (!branches.empty()) ScanBranches(branches, hits);
		}
	};

	// Only fresh directory entries can validate cached texture metadata.
	class ProjectFolderListing {
	public:
		struct Entry {
			std::filesystem::path Name;
			std::string Label;
			bool Folder;
			// Only searches span directories. Ordinary tiles need a full path
			// only when they have a preview to load.
			std::filesystem::path SearchPath;

			std::string DiskPath(const std::filesystem::path& directory) const {
				return SearchPath.empty() ? Path::ToUtf8(directory / Name) : Path::ToUtf8(SearchPath);
			}
		};
		std::vector<Entry> Entries;

		void Add(const std::filesystem::directory_entry& entry, bool search = false) {
#ifdef FNK_PLATFORM_WINDOWS
			if (entry.path().native().ends_with(L".meta")) {
				AddSidecar(entry);
				return;
			}
#endif
			auto filename = entry.path().filename();
			auto label = Path::ToUtf8(filename);
			if (IsHiddenProjectName(label)) return;
			std::error_code error;
			Entries.push_back({ std::move(filename), std::move(label), entry.is_directory(error), {} });
			if (search) Entries.back().SearchPath = entry.path();
		}

		void AddSearchResults(const std::vector<std::filesystem::directory_entry>& found) {
			namespace fs = std::filesystem;
			std::error_code error;
#ifdef FNK_PLATFORM_WINDOWS
			// A search can outlive its files. Recheck dense groups with a fresh listing,
			// limiting work even when only a few hits are in a very large directory.
			std::unordered_map<fs::path, size_t> counts;
			std::unordered_map<fs::path, fs::directory_entry> present;
			constexpr size_t batch = 32;
			if (found.size() >= batch) {
				for (const auto& entry : found) ++counts[entry.path().parent_path()];
				for (const auto& [folder, count] : counts) {
					if (count < batch) continue;
					size_t remaining = count * 4;
					for (fs::directory_iterator it(folder, error), end; !error && it != end && remaining; it.increment(error), --remaining) {
						if (it->path().native().ends_with(L".meta")) AddSidecar(*it);
						else if (!it->is_symlink(error) && !error) present.emplace(it->path(), *it);
					}
				}
			}
#endif
			for (const auto& entry : found) {
#ifdef FNK_PLATFORM_WINDOWS
				if (auto it = present.find(entry.path()); it != present.end()) {
					Add(it->second, true);
					continue;
				}
#endif
				const fs::directory_entry current(entry.path(), error);
				if (!error && current.exists(error)) Add(current, true);
			}
		}

		template<typename Tiles>
		bool MatchesTiles(const Tiles& tiles, std::string_view folder) const {
			if (tiles.size() != Entries.size()) return false;
			for (size_t i = 0; i < Entries.size(); ++i) {
				const auto& tile = tiles[i];
				const auto& entry = Entries[i];
				if (tile.Folder != entry.Folder || tile.Name != entry.Label) return false;
				const std::string_view path = tile.Path;
				if (path.size() != folder.size() + 1 + entry.Label.size() || !path.starts_with(folder)
					|| path[folder.size()] != '/' || !path.ends_with(entry.Label)) return false;
			}
			return true;
		}

		void Sort() {
			const auto before = [](const Entry& a, const Entry& b) {
				return a.Folder != b.Folder ? a.Folder : a.Name < b.Name;
			};
			// Some directories arrive in display order. Keep the existing sort
			// for ties, including equal filenames in different search folders.
			for (size_t i = 1; i < Entries.size(); ++i) {
				if (before(Entries[i - 1], Entries[i])) continue;
				std::sort(Entries.begin(), Entries.end(), before);
				break;
			}
		}

		TextureMeta ReadTexture(const std::string& path, const std::string& name) const {
			if (const auto it = m_Sidecars.find(name); it != m_Sidecars.end())
				return AssetRegistry::ReadListedTextureMeta(path, it->second);
			return AssetRegistry::ReadTextureMeta(path);
		}

	private:
		// ReadListedTextureMeta checks the full path if two folders share a filename.
		void AddSidecar(const std::filesystem::directory_entry& entry) {
			// Skip conversion and filename allocation for non-image .meta files.
			const auto& path = entry.path().native();
			const auto end = path.end() - 5;
			for (const auto ext : k_PictureExtensions) {
				if (path.size() < 5 + ext.size() || !std::equal(ext.begin(), ext.end(), end - ext.size())) continue;
				auto name = Path::ToUtf8(entry.path().filename());
				name.resize(name.size() - 5);
				m_Sidecars.emplace(std::move(name), entry);
				break;
			}
		}
		std::unordered_map<std::string, std::filesystem::directory_entry> m_Sidecars;
	};

	inline std::vector<std::filesystem::path> ListProjectFolders(const std::filesystem::path& assets) {
		namespace fs = std::filesystem;
		struct Folder {
			fs::path Path;
			bool Descend;
		};
		const auto children = [](const fs::path& parent, std::vector<Folder>& out) {
			std::error_code error;
			for (fs::directory_iterator it(parent, fs::directory_options::skip_permission_denied, error), end;
				!error && it != end; it.increment(error)) {
				if (!it->is_directory(error) || IsHidden(it->path())) continue;
				// Show directory links, but never walk through a symlink or junction.
				out.push_back({ it->path(), it->symlink_status(error).type() == fs::file_type::directory });
			}
		};

		// Wide folders of files can take longer to enumerate than entire branches.
		// Let each top-level branch advance without waiting for its siblings.
		std::vector<Folder> roots;
		children(assets, roots);
		std::vector<std::vector<fs::path>> branches(roots.size());
		ParallelFor(0, roots.size(), [&](size_t i) {
			auto& dirs = branches[i];
			dirs.push_back(std::move(roots[i].Path));
			if (!roots[i].Descend) return;
			std::vector<size_t> pending{ 0 };
			while (!pending.empty()) {
				std::vector<std::vector<Folder>> level(pending.size());
				ParallelFor(0, pending.size(), [&](size_t j) {
					children(dirs[pending[j]], level[j]);
				}, 2);
				pending.clear();
				for (auto& list : level) {
					for (auto& folder : list) {
						if (folder.Descend) pending.push_back(dirs.size());
						dirs.push_back(std::move(folder.Path));
					}
				}
			}
		}, 1);
		std::vector<fs::path> dirs;
		for (auto& branch : branches)
			for (auto& dir : branch) dirs.push_back(std::move(dir));
		return dirs;
	}
}

#include <pch.hpp>
#include "Undo/AssetFileHistory.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#if defined(FNK_PLATFORM_LINUX)
#include <sys/syscall.h>
#include <unistd.h>
#include <fcntl.h>
#elif defined(FNK_PLATFORM_MACOS)
#include <stdio.h>
#endif

namespace Funke {
	namespace {
		namespace fs = std::filesystem;
		// Recovery adds several UUID directories to the original project path.
		// Use extended Windows paths only at the I/O boundary; registry identities
		// and containment comparisons must keep their normal, unprefixed spelling.
		fs::path IoPath(const fs::path& path) {
#ifdef FNK_PLATFORM_WINDOWS
			if (path.empty()) return path;
			const auto native = fs::absolute(path).lexically_normal().make_preferred().native();
			if (native.starts_with(L"\\\\?\\")) return fs::path(native);
			if (native.starts_with(L"\\\\")) return fs::path(L"\\\\?\\UNC\\" + native.substr(2));
			return fs::path(L"\\\\?\\" + native);
#else
			return path;
#endif
		}
		bool Exists(const fs::path& path) {
			std::error_code error;
			const auto status = fs::symlink_status(IoPath(path), error);
			if (error && error != std::errc::no_such_file_or_directory) throw fs::filesystem_error("Inspect asset", path, error);
			return fs::exists(status);
		}
		// Inspect each component once, including ancestors of a missing leaf.
		bool ExistsWithoutLinks(const fs::path& path) {
			bool exists = false;
			for (auto part = path; !part.empty(); part = part.parent_path()) {
#ifdef FNK_PLATFORM_WINDOWS
				// GetFileAttributesW reports the reparse point itself for both symlinks and junctions.
				const auto attributes = GetFileAttributesW(IoPath(part).c_str());
				if (attributes == INVALID_FILE_ATTRIBUTES) {
					const DWORD error = GetLastError();
					if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
						throw fs::filesystem_error("Inspect asset", part, std::error_code(error, std::system_category()));
				}
				else {
					if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
						throw std::runtime_error("Asset undo does not follow links or junctions: " + Path::ToUtf8(part));
					if (part == path) exists = true;
				}
#else
				std::error_code error;
				const auto status = fs::symlink_status(IoPath(part), error);
				if (error && error != std::errc::no_such_file_or_directory) throw fs::filesystem_error("Inspect asset", part, error);
				if (part == path) exists = fs::exists(status);
				if (fs::is_symlink(status)) {
#ifdef FNK_PLATFORM_MACOS
					// macOS system aliases are outside the asset tree and have fixed destinations.
					if (part == "/var" || part == "/tmp" || part == "/etc") {
						std::error_code error;
						const auto target = fs::canonical(part, error);
						if (!error && target == fs::path("/private") / part.filename()) continue;
					}
#endif
					throw std::runtime_error("Asset undo does not follow links: " + Path::ToUtf8(part));
				}
#endif
				if (part == part.parent_path()) break;
			}
			return exists;
		}
		// Runs work(i) for every index on a few threads and rethrows the first failure.
		void ForEachFile(size_t count, const std::function<void(size_t)>& work) {
			const size_t threads = std::min<size_t>(count, std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u));
			if (threads <= 1) { for (size_t i = 0; i < count; ++i) work(i); return; }
			std::atomic<size_t> next{ 0 };
			std::atomic<bool> failed{ false };
			std::exception_ptr error;
			std::mutex mutex;
			const auto run = [&] {
				for (size_t i; !failed && (i = next++) < count;) {
					try { work(i); }
					catch (...) {
						const std::lock_guard lock(mutex);
						if (!failed.exchange(true)) error = std::current_exception();
					}
				}
			};
			{
				std::vector<std::jthread> pool;
				for (size_t i = 1; i < threads; ++i) pool.emplace_back(run);
				run();
			}
			if (error) std::rethrow_exception(error);
		}

		struct TreeNode {
			fs::path Path;
			std::vector<TreeNode> Children;
			std::string Signature;
			uint64_t Size = 0;
			bool Directory = false;
		};

		// The path itself is checked for links including its ancestors, everything below it entry by entry.
		TreeNode ReadTree(const fs::path& path) {
			const auto io = IoPath(path);
			TreeNode node{ path };
			if (fs::is_regular_file(io)) { node.Size = fs::file_size(io); return node; }
			if (!fs::is_directory(io)) throw std::runtime_error("Unsupported asset file: " + Path::ToUtf8(path));
			node.Directory = true;
			for (const auto& entry : fs::directory_iterator(io)) {
				const auto child = path / entry.path().filename();
#ifdef FNK_PLATFORM_WINDOWS
				const auto attributes = GetFileAttributesW(IoPath(child).c_str());
				const bool link = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
				const bool link = entry.is_symlink();
#endif
				if (link) throw std::runtime_error("Asset undo does not follow links or junctions: " + Path::ToUtf8(child));
				node.Children.push_back(ReadTree(child));
			}
			std::sort(node.Children.begin(), node.Children.end(), [](const TreeNode& a, const TreeNode& b) { return a.Path < b.Path; });
			return node;
		}

		void CollectNodes(TreeNode& node, std::vector<TreeNode*>& files) {
			if (!node.Directory) files.push_back(&node);
			for (auto& child : node.Children) CollectNodes(child, files);
		}

		uint64_t TreeSize(const TreeNode& node) {
			uint64_t size = node.Size;
			for (const auto& child : node.Children) size += TreeSize(child);
			return size;
		}

		void Sign(TreeNode& node) {
			if (!node.Directory) return;
			std::string contents;
			for (auto& child : node.Children) {
				Sign(child);
				const auto name = Path::ToUtf8(child.Path.filename());
				contents += std::to_string(name.size()) + ":" + name + child.Signature;
			}
			node.Signature = "D" + Hash::Sha256OfBytes(contents.data(), contents.size());
		}

		void CheckCanceled(const AssetFileHistory::Progress* progress) {
			if (progress && progress->Cancel) throw std::runtime_error("canceled");
		}

		void CopyFileTo(const fs::path& from, const fs::path& to, AssetFileHistory::Progress* progress) {
			CheckCanceled(progress);
#ifdef FNK_PLATFORM_WINDOWS
			struct State { AssetFileHistory::Progress* Progress; uint64_t Seen; } state{ progress, 0 };
			const auto report = [](LARGE_INTEGER, LARGE_INTEGER copied, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID data) -> DWORD {
				auto& current = *static_cast<State*>(data);
				if (!current.Progress) return PROGRESS_QUIET;
				current.Progress->Done += uint64_t(copied.QuadPart) - current.Seen;
				current.Seen = uint64_t(copied.QuadPart);
				return current.Progress->Cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
			};
			if (!CopyFileExW(IoPath(from).c_str(), IoPath(to).c_str(), report, &state, nullptr, COPY_FILE_FAIL_IF_EXISTS)) {
				const DWORD error = GetLastError();
				CheckCanceled(progress);
				throw fs::filesystem_error("Copy asset", from, to, std::error_code(error, std::system_category()));
			}
#else
			fs::copy_file(from, to);
			if (progress) progress->Done += fs::file_size(to);
#endif
		}

		void CopyTree(const TreeNode& node, const fs::path& to, AssetFileHistory::Progress* progress) {
			std::vector<std::pair<fs::path, fs::path>> files;
			const auto plan = [&](auto&& self, const TreeNode& from, const fs::path& target) -> void {
				if (!from.Directory) { files.emplace_back(from.Path, target); return; }
				fs::create_directory(IoPath(target));
				for (const auto& child : from.Children) self(self, child, target / child.Path.filename());
			};
			plan(plan, node, to);
			ForEachFile(files.size(), [&](size_t i) { CopyFileTo(files[i].first, files[i].second, progress); });
		}

		void Copy(const fs::path& from, const fs::path& to) {
			if (Exists(from)) CopyTree(ReadTree(from), to, nullptr);
		}

		std::string DescribeSize(uint64_t bytes) {
			char text[32];
			if (bytes >= (1ull << 30)) std::snprintf(text, sizeof text, "%.1f GB", double(bytes) / double(1ull << 30));
			else std::snprintf(text, sizeof text, "%.0f MB", std::ceil(double(bytes) / double(1ull << 20)));
			return text;
		}
		std::string Key(const fs::path& path) {
			auto key = Path::ToGenericUtf8(path);
#ifdef FNK_PLATFORM_WINDOWS
			std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
			return key;
		}
		bool Inside(const fs::path& path, const fs::path& parent) {
			const auto key = Key(path), prefix = Key(parent) + "/";
			return key.starts_with(prefix);
		}
		void CollectFiles(const fs::path& physical, const fs::path& logical, std::vector<std::string>& paths) {
			if (!Exists(physical)) return;
			if (fs::is_regular_file(IoPath(physical))) {
				if (!AssetRegistry::IsMetaFilePath(Path::ToUtf8(logical))) paths.push_back(Path::ToUtf8(logical));
				return;
			}
			const auto ioRoot = IoPath(physical);
			for (const auto& entry : fs::recursive_directory_iterator(ioRoot)) {
				if (entry.is_regular_file()) {
					const auto path = logical / entry.path().lexically_relative(ioRoot);
					if (!AssetRegistry::IsMetaFilePath(Path::ToUtf8(path))) paths.push_back(Path::ToUtf8(path));
				}
			}
		}
	}

	AssetFileHistory::Change::~Change() {
		if (!Storage.empty() && !KeepRecoveryFiles) {
			std::error_code error;
			std::filesystem::remove_all(IoPath(Storage), error);
		}
	}

	void AssetFileHistory::Initialize(const std::filesystem::path& assetsRoot) {
		Clear();
		m_Storage = std::filesystem::absolute(assetsRoot).lexically_normal().parent_path()
			/ ".funke" / "AssetUndo" / std::to_string(static_cast<uint64_t>(UUID()));
	}
	void AssetFileHistory::Clear() { m_Undo.clear(); m_Redo.clear(); }

	bool AssetFileHistory::DestinationAvailable(const std::filesystem::path& path) {
		auto metadata = path; metadata += ".meta";
		return !Exists(path) && !Exists(metadata);
	}

	void AssetFileHistory::RenameExclusive(const fs::path& from, const fs::path& to) {
		ExistsWithoutLinks(from);
		ExistsWithoutLinks(to.parent_path());
#ifdef FNK_PLATFORM_WINDOWS
		if (!MoveFileW(IoPath(from).c_str(), IoPath(to).c_str())) throw fs::filesystem_error("Move asset without replacing files", from, to, std::error_code(GetLastError(), std::system_category()));
#elif defined(FNK_PLATFORM_LINUX)
		if (syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), 1) != 0) throw fs::filesystem_error("Move asset without replacing files", from, to, std::error_code(errno, std::generic_category()));
#elif defined(FNK_PLATFORM_MACOS)
		if (renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) != 0) throw fs::filesystem_error("Move asset without replacing files", from, to, std::error_code(errno, std::generic_category()));
#else
		throw std::runtime_error("Exclusive asset moves are unavailable on this platform");
#endif
	}

	bool AssetFileHistory::MoveAsset(const std::filesystem::path& from, const std::filesystem::path& to) {
		try {
			if (!Exists(from) || !DestinationAvailable(to)) return false;
			auto fromMeta = from; fromMeta += ".meta";
			auto toMeta = to; toMeta += ".meta";
			const bool metadata = Exists(fromMeta);
			RenameExclusive(from, to);
			try { if (metadata) RenameExclusive(fromMeta, toMeta); }
			catch (...) { RenameExclusive(to, from); throw; }
			return true;
		}
		catch (const std::exception& error) {
			FNK_ERROR_TAG("AssetUndo", "Cannot move asset: {}", error.what());
			return false;
		}
	}

	std::vector<std::string> AssetFileHistory::Fingerprints(const std::vector<std::filesystem::path>& paths, Progress* progress) {
		std::vector<TreeNode> trees(paths.size());
		std::vector<TreeNode*> files;
		for (size_t i = 0; i < paths.size(); ++i) {
			if (!ExistsWithoutLinks(paths[i])) continue;
			trees[i] = ReadTree(paths[i]);
			CollectNodes(trees[i], files);
		}
		ForEachFile(files.size(), [&](size_t i) {
			CheckCanceled(progress);
			std::string digest, error;
			const auto chunk = [&](size_t bytes) { progress->Done += bytes; return !progress->Cancel; };
			if (!Hash::Sha256OfFile(IoPath(files[i]->Path), digest, error, progress ? std::function<bool(size_t)>(chunk) : nullptr))
				throw std::runtime_error(error == "canceled" ? error : error + ": " + Path::ToUtf8(files[i]->Path));
			files[i]->Signature = "F" + digest;
		});
		std::vector<std::string> signatures;
		for (auto& tree : trees) { Sign(tree); signatures.push_back(std::move(tree.Signature)); }
		return signatures;
	}

	void AssetFileHistory::Capture(Change& change, bool after, Progress* progress, uint64_t limit) {
		auto& signatures = after ? change.After : change.Before;
		const auto directory = change.Storage / (after ? "after" : "before");
		std::vector<TreeNode> sources(change.Paths.size());
		uint64_t size = 0;
		for (size_t i = 0; i < sources.size(); ++i) {
			if (!ExistsWithoutLinks(change.Paths[i])) continue;
			sources[i] = ReadTree(change.Paths[i]);
			size += TreeSize(sources[i]);
		}
		if (size > limit) throw std::runtime_error("The files need " + DescribeSize(size) + ", more than the " + DescribeSize(limit) + " kept for undo");
		std::filesystem::create_directories(IoPath(directory));
		std::error_code error;
		const auto space = std::filesystem::space(IoPath(directory), error);
		constexpr uint64_t k_Reserve = 256ull << 20;
		if (!error && size > 0 && (space.available < k_Reserve || space.available - k_Reserve < size))
			throw std::runtime_error("Not enough free disk space for the undo copy (" + DescribeSize(size) + ")");
		// One copy, one check of the copy, one check of the original.
		if (progress) progress->Total += size * 3;
		std::vector<std::filesystem::path> backups;
		for (size_t i = 0; i < sources.size(); ++i) {
			backups.push_back(directory / std::to_string(i));
			if (!sources[i].Path.empty()) CopyTree(sources[i], backups[i], progress);
		}
		// The copy is what undo restores, so its content defines the signature; the original must still match it.
		signatures = Fingerprints(backups, progress);
		if (Fingerprints(change.Paths, progress) != signatures) throw std::runtime_error("Asset changed while recording undo");
		change.Bytes += size;
	}

	std::shared_ptr<AssetFileHistory::Change> AssetFileHistory::Begin(const std::vector<std::string>& paths, std::string label, Progress* progress) {
		auto change = Start(paths, std::move(label));
		Capture(*change, false, progress);
		return change;
	}

	std::shared_ptr<AssetFileHistory::Change> AssetFileHistory::Start(const std::vector<std::string>& paths, std::string label) const {
		if (m_Storage.empty()) throw std::runtime_error("Asset history has no project");
		auto change = std::make_shared<Change>();
		change->Label = std::move(label);
		change->Storage = m_Storage / std::to_string(static_cast<uint64_t>(UUID()));
		ExistsWithoutLinks(change->Storage);
		std::map<std::string, fs::path, std::less<>> candidates;
		for (const auto& path : paths) {
			const auto absolute = fs::absolute(Path::FromUtf8(path)).lexically_normal();
			if (Inside(change->Storage, absolute) || Key(change->Storage) == Key(absolute)) throw std::runtime_error("Cannot snapshot the asset recovery directory");
			candidates.try_emplace(Key(absolute), absolute);
			auto metadata = absolute;
			metadata += ".meta";
			candidates.try_emplace(Key(metadata), metadata);
		}
		// Check only actual ancestor prefixes. A sibling such as "dir.meta" may sort
		// between "dir" and its children, so checking the preceding entry is insufficient.
		change->Paths.reserve(candidates.size());
		for (auto& [key, path] : candidates) {
			bool covered = false;
			for (size_t slash = key.find('/'); slash != std::string::npos; slash = key.find('/', slash + 1)) {
				if (candidates.contains(std::string_view(key).substr(0, slash))) {
					covered = true;
					break;
				}
			}
			if (!covered) change->Paths.push_back(std::move(path));
		}
		return change;
	}

	void AssetFileHistory::Commit(const std::shared_ptr<Change>& change) {
		if (!change) return;
		Capture(*change, true, nullptr);
		Publish(change);
	}

	uint64_t AssetFileHistory::GetUsedBytes() const {
		uint64_t bytes = 0;
		for (const auto* steps : { &m_Undo, &m_Redo }) for (const auto& step : *steps) bytes += step->Bytes;
		return bytes;
	}

	void AssetFileHistory::Publish(const std::shared_ptr<Change>& change) {
		// A copy that finished after the project was closed belongs to no history.
		if (!change || change->Before == change->After || change->Storage.parent_path() != m_Storage) return;
		m_Undo.push_back(change);
		m_Redo.clear();
		if (m_Undo.size() > 256) m_Undo.erase(m_Undo.begin());
		size_t dropped = 0;
		// The step just made stays, whatever its size.
		for (uint64_t used = GetUsedBytes(); used > m_Budget && dropped + 1 < m_Undo.size(); ++dropped) used -= m_Undo[dropped]->Bytes;
		if (dropped == 0) return;
		m_Undo.erase(m_Undo.begin(), m_Undo.begin() + ptrdiff_t(dropped));
		m_Notice = "Dropped the oldest " + (dropped == 1 ? std::string("asset undo step") : std::to_string(dropped) + " asset undo steps")
			+ " to stay within " + DescribeSize(m_Budget) + " of undo copies.";
		FNK_WARN_TAG("AssetUndo", "{}", m_Notice);
	}

	void AssetFileHistory::RecordCreated(const std::vector<std::string>& paths, std::string label) {
		Publish(PrepareCreated(paths, std::move(label)));
	}

	std::shared_ptr<AssetFileHistory::Change> AssetFileHistory::PrepareCreated(const std::vector<std::string>& paths, std::string label, Progress* progress) {
		auto change = Start(paths, std::move(label));
		Capture(*change, true, progress, m_Budget);
		change->Before.assign(change->Paths.size(), {});
		std::filesystem::create_directory(IoPath(change->Storage / "before"));
		return change;
	}

	void AssetFileHistory::Apply(Change& change, bool redo) {
		if (change.Validate) change.Validate(redo);
		const auto& expected = redo ? change.Before : change.After;
		const auto& desired = redo ? change.After : change.Before;
		const auto snapshot = change.Storage / (redo ? "after" : "before");
		std::vector<std::filesystem::path> backups;
		for (size_t i = 0; i < change.Paths.size(); ++i) backups.push_back(snapshot / std::to_string(i));
		const auto live = Fingerprints(change.Paths), stored = Fingerprints(backups);
		for (size_t i = 0; i < change.Paths.size(); ++i) {
			const auto& current = live[i];
			if (current != expected[i]) {
				const char* conflict = expected[i].empty() ? "A new file or directory now occupies the path"
					: current.empty() ? "The recorded file or directory is missing"
					: current.front() != expected[i].front() ? "The file type has changed"
					: "The contents changed outside this history (including metadata or directory children)";
				throw std::runtime_error(std::string(conflict) + ": " + Path::ToUtf8(change.Paths[i]));
			}
			if (stored[i] != desired[i]) throw std::runtime_error("Asset undo backup is missing or changed for "
				+ Path::ToUtf8(change.Paths[i]) + ". Backup: " + Path::ToUtf8(snapshot / std::to_string(i)));
		}
		const auto transaction = change.Storage / std::to_string(static_cast<uint64_t>(UUID()));
		struct TransactionDirectory {
			std::filesystem::path Path;
			bool Retain = false;
			~TransactionDirectory() {
				if (Retain) return;
				std::error_code error;
				std::filesystem::remove_all(Path, error);
			}
		};
		auto directory = IoPath(transaction);
		if (!std::filesystem::create_directory(directory))
			throw std::runtime_error("Asset history transaction directory already exists: " + Path::ToUtf8(transaction));
		TransactionDirectory cleanup{std::move(directory)};
		std::filesystem::create_directory(IoPath(transaction / "stage"));
		std::filesystem::create_directory(IoPath(transaction / "parked"));
		std::vector<std::string> registryPaths;
		for (size_t i = 0; i < change.Paths.size(); ++i) {
			CollectFiles(change.Paths[i], change.Paths[i], registryPaths);
			CollectFiles(snapshot / std::to_string(i), change.Paths[i], registryPaths);
			Copy(snapshot / std::to_string(i), transaction / "stage" / std::to_string(i));
		}
		std::vector<size_t> parked, published;
		parked.reserve(change.Paths.size());
		published.reserve(change.Paths.size());
		try {
			const auto unchanged = Fingerprints(change.Paths);
			for (size_t i = 0; i < change.Paths.size(); ++i) {
				if (unchanged[i] != expected[i]) throw std::runtime_error("Asset changed while applying history: " + Path::ToUtf8(change.Paths[i]));
				if (!expected[i].empty()) {
					RenameExclusive(change.Paths[i], transaction / "parked" / std::to_string(i));
					parked.push_back(i);
				}
			}
			for (size_t i = 0; i < change.Paths.size(); ++i) {
				if (!desired[i].empty()) {
					RenameExclusive(transaction / "stage" / std::to_string(i), change.Paths[i]);
					published.push_back(i);
				}
			}
			if (!AssetRegistry::RestorePathsIncremental(registryPaths)) {
				std::string message = "Asset registry identity conflict while restoring:";
				constexpr size_t k_Listed = 8;
				for (size_t i = 0; i < std::min(k_Listed, registryPaths.size()); ++i) message += "\n" + registryPaths[i];
				if (registryPaths.size() > k_Listed) message += "\nand " + std::to_string(registryPaths.size() - k_Listed) + " more";
				throw std::runtime_error(message);
			}
		}
		catch (...) {
			try {
				for (auto it = published.rbegin(); it != published.rend(); ++it) RenameExclusive(change.Paths[*it], transaction / "stage" / std::to_string(*it));
				for (auto it = parked.rbegin(); it != parked.rend(); ++it) RenameExclusive(transaction / "parked" / std::to_string(*it), change.Paths[*it]);
			}
			catch (...) {
				cleanup.Retain = true;
				change.KeepRecoveryFiles = true;
				FNK_ERROR_TAG("AssetUndo", "Recovery files retained at {}", Path::ToUtf8(transaction));
				throw std::runtime_error("Asset history rollback could not complete. Recovery files retained at "
					+ Path::ToUtf8(transaction) + ". Inspect and repair these files before retrying.");
			}
			throw;
		}
		if (change.Applied) {
			try { change.Applied(redo); }
			catch (const std::exception& callbackError) { FNK_ERROR_TAG("AssetUndo", "Files restored, editor refresh failed: {}", callbackError.what()); }
		}
	}
	std::string AssetFileHistory::Undo() {
		if (m_Undo.empty()) return {};
		m_Redo.reserve(m_Redo.size() + 1);
		Apply(*m_Undo.back(), false);
		auto label = m_Undo.back()->Label;
		m_Redo.push_back(std::move(m_Undo.back())); m_Undo.pop_back();
		return label;
	}
	std::string AssetFileHistory::Redo() {
		if (m_Redo.empty()) return {};
		m_Undo.reserve(m_Undo.size() + 1);
		Apply(*m_Redo.back(), true);
		auto label = m_Redo.back()->Label;
		m_Undo.push_back(std::move(m_Redo.back())); m_Redo.pop_back();
		return label;
	}
}

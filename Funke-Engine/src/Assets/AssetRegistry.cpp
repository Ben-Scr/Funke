#include "pch.hpp"
#include "Serialization/JsonId.hpp"
#include "Video/VideoFile.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Assets/AssetReadBatch.hpp"

#include "Assets/AssetBundle.hpp"
#include "Assets/AssetGuid.hpp"
#include "Core/UUID.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <exception>
#include <filesystem>
#include <magic_enum/magic_enum.hpp>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {

	namespace {

		using Record = AssetRegistry::Record;

		struct MetaIdCacheEntry {
			std::filesystem::file_time_type Mtime{};
			std::uintmax_t Size = 0;
			uint64_t AssetGuid = 0;
		};

		struct StateData {
			struct TextureMetaEntry { FileStamp Stamp; TextureMeta Meta; };
			std::mutex TextureMetaMutex;
			std::unordered_map<std::string, TextureMetaEntry> TextureMetaCache;
			uint64_t RebuildCount = 0;
			// A sync can invalidate a suspended recovery scan even without rebuilding.
			uint64_t RecoveryEpoch = 1;
			bool Dirty = true;
			// Set once by a standalone runtime (assets are read-only): trust the shipped manifest.
			// TrustedLoaded latches after the manifest is loaded (so a later miss forces one real walk
			// instead of re-loading the manifest); FullScanned latches after that authoritative walk, so
			// further per-miss recoveries short-circuit.
			bool AssetsImmutable = false;
			bool ImmutableTrustedLoaded = false;
			bool ImmutableFullScanned = false;
			bool MetaCacheWarmed = false;
			// Diagnostic: cold .meta reads (file open+parse) during the current Rebuild; reset at its start.
			uint64_t ColdMetaReads = 0;
			uint64_t ChangeVersion = 1;
			std::string TrackedRoot;
			std::string FrameRootAlias;
			bool MatchesRoot(const std::string& path) const {
				return path == TrackedRoot || (!FrameRootAlias.empty() && path == FrameRootAlias);
			}
			std::unordered_map<uint64_t, Record> IdToRecord;
			std::unordered_map<std::string, uint64_t> PathToId;
			std::unordered_map<std::string, MetaIdCacheEntry> MetaIdCache;
			// Cleared on MarkDirty()/Rebuild() so FileWatcher events let recovered assets re-resolve.
			std::unordered_set<uint64_t> KnownMissingIds;
			std::unordered_map<uint64_t, Record> BuiltInById;
			std::unordered_map<std::string, uint64_t> BuiltInPathToId;
			// Path as the caller spelled it → its asset; see FindRecentPath.
			struct RecentPath { uint64_t Id = 0; uint64_t Version = 0; int64_t TrustedUntilMs = 0; };
			std::unordered_map<std::string, RecentPath> RecentPaths;
		};

		// Set once the application runs frames. Loading an asset, one-shot sounds and reference checks resolve ids and
		// paths, scripts do that every frame, and each question to the disk costs 20 to 500 us. So a positive answer
		// then holds for a moment; without frames (tools, tests) the disk is asked every time.
		std::atomic<bool> s_FramesRunning{ false };
		constexpr int64_t k_TrustMs = 250;

		int64_t NowMs() {
			using namespace std::chrono;
			return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
		}

		StateData& State() {
			static StateData s_State;
			return s_State;
		}

		// ---- Persisted registry snapshot ------------------------------------------------
		// A flat <root-parent>/.funke/asset-registry.cache file lets a relaunch skip the cold
		// ~9k-.meta JSON-parse pass. Editors use it as a fingerprint cache (the walk still runs and
		// validates each .meta's mtime/size); immutable standalone runtimes trust it outright and
		// skip the walk. Paths are stored relative to the tracked root, so the same file is portable
		// from the project dir to a shipped build dir.
		struct SnapshotRecord {
			uint64_t Guid = 0;
			int Kind = 0;
			long long MetaMtime = 0;
			std::uintmax_t MetaSize = 0;
			std::string RelPath;
		};

		uint64_t CreateAssetId();
		std::string GetAssetsRoot(bool forceRefresh = false);
		bool EnsureUpToDate(bool forceRootRefresh = false);
		bool Rebuild();
		std::string GetSnapshotPath();
		uint64_t SnapshotU64(std::string_view s);
		long long SnapshotI64(std::string_view s);
		bool ReadSnapshot(std::vector<SnapshotRecord>& out);
		bool LoadSnapshotTrusted();
		void WarmMetaCacheFromSnapshot();
		void SaveSnapshot();
		struct MetaStamp {
			std::filesystem::file_time_type Mtime{};
			std::uintmax_t Size = 0;
			uint64_t PreparedGuid = 0;
			bool Prepared = false;
		};
		uint64_t ParseMetaId(const std::string& metaPath, const MetaStamp* stamp = nullptr);
		void IndexAsset(std::string assetPath, AssetKind kind, const MetaStamp* metaStamp = nullptr);
		void Register(std::string assetPath, uint64_t id, AssetKind kind);
		std::string NormalizeScannedPath(const std::filesystem::directory_entry& entry, std::string rawPath,
			std::unordered_map<std::filesystem::path, std::filesystem::path>& canonicalDirectories,
			std::filesystem::path::string_type& directParent);
		std::string NormalizePath(const std::string& path);
		bool IsTrackedPath(const std::string& assetPath);
		bool IsTrackedAsset(const std::string& assetPath);
		AssetKind Classify(const std::string& assetPath);
		AssetKind ClassifyExtension(const std::string& extension);
		// knownStamp: the .meta's write time and size as a directory walk just reported them.
		uint64_t ReadMetaId(const std::string& assetPath, const MetaStamp* knownStamp = nullptr);
		void SetOrAddMember(Json::Value& object, const std::string& key, Json::Value value);
		Json::Value LoadMetaJson(const std::string& metaPath, bool repair = true);
		bool WriteMeta(const std::string& assetPath, uint64_t id, AssetKind kind);
		SpriteBorder ReadSpriteBorder(const Json::Value& owner);
		Json::Value MakeSpriteBorderValue(const SpriteBorder& border);
		std::string AssetKindToString(AssetKind kind);

		uint64_t CreateAssetId() {
			return GenerateAssetGuid([] { return static_cast<uint64_t>(UUID()); }, [](uint64_t id) {
				return State().IdToRecord.contains(id) || State().BuiltInById.contains(id);
			});
		}

		std::string GetAssetsRoot(bool forceRefresh) {
			if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
				// Dirty notifications and explicit Sync recheck filesystem aliases; relative roots never match.
				if (!forceRefresh && !State().Dirty && State().MatchesRoot(project->AssetsDirectory)) {
					return State().TrackedRoot;
				}
				return NormalizePath(project->AssetsDirectory);
			}

			const std::string fallback = Path::Combine(Path::ExecutableDir(), "Assets");
			if (!std::filesystem::exists(Path::FromUtf8(fallback))) {
				return {};
			}

			return NormalizePath(fallback);
		}

		// 0 = unknown or no longer trusted. Canonicalizing a path walks every directory in it.
		uint64_t FindRecentPath(const std::string& path) {
			const auto& state = State();
			if (state.Dirty || !s_FramesRunning.load(std::memory_order_relaxed)) return 0;
			const auto* project = ProjectManager::GetCurrentProject();
			if (!project || project->AssetsDirectory != state.TrackedRoot) return 0;
			const auto it = state.RecentPaths.find(path);
			if (it == state.RecentPaths.end() || it->second.Version != state.ChangeVersion || NowMs() >= it->second.TrustedUntilMs) return 0;
			return it->second.Id;
		}

		uint64_t RememberPath(const std::string& path, uint64_t id) {
			if (id == 0 || !s_FramesRunning.load(std::memory_order_relaxed)) return id;
			auto& state = State();
			constexpr size_t k_MaxRecentPaths = 4096;
			if (state.RecentPaths.size() >= k_MaxRecentPaths) state.RecentPaths.clear();
			state.RecentPaths[path] = { id, state.ChangeVersion, NowMs() + k_TrustMs };
			return id;
		}

		// True only when this lookup just walked the project. A trusted manifest can still be stale.
		bool EnsureUpToDate(bool forceRootRefresh) {
			auto& state = State();
			if (!forceRootRefresh && !state.Dirty) {
				if (const auto* project = ProjectManager::GetCurrentProject();
					project && state.MatchesRoot(project->AssetsDirectory)) {
					return false;
				}
			}
			const std::string root = GetAssetsRoot(forceRootRefresh);
			// Different casing or a directory alias can resolve to the same project.
			// Recheck on the next frame, an explicit sync, or a watcher notification.
			state.FrameRootAlias.clear();
			if (s_FramesRunning.load(std::memory_order_relaxed)) {
				if (const auto* project = ProjectManager::GetCurrentProject();
					project && project->AssetsDirectory != root && Path::FromUtf8(project->AssetsDirectory).is_absolute())
					state.FrameRootAlias = project->AssetsDirectory;
			}
			if (root != state.TrackedRoot) {
				state.TrackedRoot = root;
				state.KnownMissingIds.clear();
				state.Dirty = true;
				state.ImmutableTrustedLoaded = false;
				state.ImmutableFullScanned = false;
				state.MetaCacheWarmed = false;
			}

			if (!state.Dirty) {
				return false;
			}

			// Immutable assets can't change on disk, so once a full authoritative walk has run a
			// per-miss recovery (ResolvePath/GetKind set State().Dirty) is pointless — short-circuit it.
			if (state.AssetsImmutable && state.ImmutableFullScanned) {
				state.Dirty = false;
				return false;
			}

			return Rebuild();
		}

		bool RecoverMissingAsset(uint64_t id, bool justScanned = false) {
			auto& state = State();
			if (state.KnownMissingIds.contains(id)) return false;
			auto& batch = g_AssetReadBatch;
			// Don't put skipped ids in KnownMissingIds. Outside this read batch they
			// must still trigger recovery, even before a file watcher event arrives.
			if (batch.Depth && batch.Scan.Version == state.ChangeVersion
				&& batch.Scan.Epoch == state.RecoveryEpoch) return false;
			if (!justScanned) {
				state.Dirty = true;
				EnsureUpToDate();
			}
			if (batch.Depth) {
				batch.Scan = { state.ChangeVersion, state.RecoveryEpoch };
			}
			return true;
		}

		struct ScannedAsset {
			std::string AssetPath;
			std::string RawMetaPath;
			MetaStamp Stamp;
			AssetKind Kind;
			bool Direct;
			bool HasStamp = false;
			bool MatchesIndex = false;
			uint64_t CachedGuid = 0;
		};

		struct AssetSubtree {
			std::filesystem::path Root;
			size_t Before;
			std::vector<ScannedAsset> Files;
			std::exception_ptr Error;
		};

		std::vector<ScannedAsset> ScanFiles(const std::filesystem::path& root, std::vector<AssetSubtree>* subtrees) {
			std::unordered_map<std::filesystem::path, std::filesystem::path> canonicalDirectories;
			if (subtrees) canonicalDirectories.emplace(root, root);
			std::filesystem::path::string_type directParent, previousMeta;
			std::error_code ec;
			// Capture sidecar stamps during enumeration to avoid a stat per asset.
			std::vector<ScannedAsset> scanned;
			std::unordered_map<std::string, MetaStamp> metaStamps;
			for (std::filesystem::recursive_directory_iterator it(
				 root,
				 std::filesystem::directory_options::skip_permission_denied,
				 ec), end;
				 it != end;
				 it.increment(ec)) {
				if (ec) {
					ec.clear();
					continue;
				}

				if (!it->is_regular_file(ec) || ec) {
					if (subtrees && !ec && it->symlink_status(ec).type() == std::filesystem::file_type::directory) {
						subtrees->push_back({ it->path(), scanned.size(), {}, {} });
						it.disable_recursion_pending();
					}
					ec.clear();
					continue;
				}

				// Skip .meta sidecars BEFORE NormalizePath's weakly_canonical — there are ~as
				// many .meta files as assets, and each would pay multi-syscall path resolution
				// only to be discarded here.
				const auto& native = it->path().native();
				const bool adjacent = native == previousMeta;
				std::string rawPath;
				if (!adjacent) rawPath = Path::ToUtf8(it->path());
				if (adjacent || AssetRegistry::IsMetaFilePath(rawPath)) {
					MetaStamp stamp;
					stamp.Mtime = it->last_write_time(ec);
					if (!ec) stamp.Size = it->file_size(ec);
					if (!ec) {
						// NTFS usually lists a sidecar just after its asset. Other orders use the map below.
						if (adjacent) {
							scanned.back().Stamp = stamp;
							scanned.back().HasStamp = true;
						}
						else metaStamps.emplace(std::move(rawPath), stamp);
					}
					ec.clear();
					continue;
				}

				std::string rawMetaPath = rawPath;
				rawMetaPath += AssetRegistry::MetaExtension;
				std::string assetPath = NormalizeScannedPath(*it, std::move(rawPath), canonicalDirectories, directParent);
				if (assetPath.empty()) {
					continue;
				}

				// For regular files the iterator already has the native path. Linked
				// files can resolve to a target with a different extension.
				const bool direct = rawMetaPath.size() == assetPath.size() + AssetRegistry::MetaExtension.size()
					&& rawMetaPath.starts_with(assetPath);
				const AssetKind kind = direct
					? ClassifyExtension(StringHelper::ToLower(Path::ToUtf8(it->path().extension())))
					: Classify(assetPath);
				previousMeta = native;
				previousMeta.append(AssetRegistry::MetaExtension.begin(), AssetRegistry::MetaExtension.end());
				scanned.push_back({ std::move(assetPath), std::move(rawMetaPath), {}, kind, direct });
			}
			if (!metaStamps.empty()) {
				for (auto& asset : scanned) {
					if (asset.HasStamp) continue;
					if (const auto stamp = metaStamps.find(asset.RawMetaPath); stamp != metaStamps.end()) {
						asset.Stamp = stamp->second;
						asset.HasStamp = true;
					}
				}
			}
			return scanned;
		}

		std::vector<ScannedAsset> ScanProjectFiles(const std::filesystem::path& root) {
			std::vector<AssetSubtree> subtrees;
			auto direct = ScanFiles(root, JobSystem::IsParallel() ? &subtrees : nullptr);
			if (subtrees.empty()) return direct;
			ParallelFor(0, subtrees.size(), [&](size_t i) {
				auto& tree = subtrees[i];
				try {
					tree.Files = ScanFiles(tree.Root, nullptr);
				}
				catch (...) {
					// The job system logs and swallows exceptions. Never publish a partial catalog.
					tree.Error = std::current_exception();
				}
			}, 1);

			// Merge at the original iterator positions. Encounter order decides
			// which file keeps its GUID when two sidecars claim the same one.
			size_t count = direct.size();
			for (const auto& tree : subtrees) {
				if (tree.Error) std::rethrow_exception(tree.Error);
				count += tree.Files.size();
			}
			if (direct.empty() && subtrees.size() == 1) return std::move(subtrees.front().Files);
			std::vector<ScannedAsset> files;
			files.reserve(count);
			size_t next = 0;
			for (auto& tree : subtrees) {
				while (next < tree.Before) files.push_back(std::move(direct[next++]));
				for (auto& file : tree.Files) files.push_back(std::move(file));
			}
			while (next < direct.size()) files.push_back(std::move(direct[next++]));
			return files;
		}

		bool Rebuild() {
			// Recovery for one missing GUID must not re-arm every other missing GUID.
			++State().RebuildCount;
			++State().RecoveryEpoch;
			State().ColdMetaReads = 0;
			const auto rebuildStart = std::chrono::steady_clock::now();

			if (State().TrackedRoot.empty() || !File::IsDirectory(Path::FromUtf8(State().TrackedRoot))) {
				State().IdToRecord.clear();
				State().PathToId.clear();
				State().Dirty = false;
				return false;
			}

			// Immutable assets (standalone runtime): trust the shipped manifest and skip the whole
			// directory walk + per-.meta JSON parse on the first build. ResolvePath still existence-
			// checks each hit; if a referenced GUID is missing from a stale manifest, that miss forces
			// one real walk below (which then rewrites an accurate manifest and self-heals).
			if (State().AssetsImmutable && !State().ImmutableTrustedLoaded && !State().ImmutableFullScanned
				&& LoadSnapshotTrusted()) {
				State().Dirty = false;
				State().ImmutableTrustedLoaded = true;
				const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rebuildStart).count();
				FNK_CORE_INFO_TAG("AssetRegistry", "Project registry: trusted manifest, {} assets, no walk, in {} ms",
					State().IdToRecord.size(), static_cast<long long>(ms));
				return false;
			}

			// Mutable/editor (or an immutable recovery walk): warm the .meta fingerprint cache from
			// the last snapshot so the walk skips File::ReadAllText + JSON parse for every .meta whose
			// (mtime,size) is unchanged.
			// A recovery scan of this root already has the in-memory fingerprints.
			// Reloading the snapshot would also revive explicitly evicted entries.
			if (!State().MetaCacheWarmed) {
				WarmMetaCacheFromSnapshot();
				State().MetaCacheWarmed = true;
			}

			const std::filesystem::path nativeRoot = Path::FromUtf8(State().TrackedRoot);
			auto scanned = ScanProjectFiles(nativeRoot);
			std::error_code ec;
			// Only read cold sidecars on workers. Keep GUID ownership, collision
			// repair, and all registry mutations in directory traversal order.
			const auto& byId = State().IdToRecord;
			const auto& byPath = State().PathToId;
			// A trusted manifest was inserted in snapshot order. Rebuild it in
			// traversal order to keep the serialized snapshot stable on recovery.
			const bool canReuse = !State().ImmutableTrustedLoaded
				&& scanned.size() == byId.size() && scanned.size() == byPath.size();
			if (scanned.size() >= 64 && JobSystem::IsParallel()) {
				const auto& cache = State().MetaIdCache;
				ParallelFor(0, scanned.size(), [&](size_t i) {
					auto& asset = scanned[i];
					if (!asset.HasStamp || !IsTrackedPath(asset.AssetPath)) return;
					// Aliases can resolve outside the directory that supplied the stamp.
					if (!asset.Direct) return;
					const auto cached = cache.find(asset.RawMetaPath);
					if (cached != cache.end() && cached->second.Mtime == asset.Stamp.Mtime
						&& cached->second.Size == asset.Stamp.Size) {
						asset.CachedGuid = cached->second.AssetGuid;
						if (canReuse && asset.CachedGuid) {
							const auto record = byId.find(asset.CachedGuid);
							const auto path = byPath.find(asset.AssetPath);
							asset.MatchesIndex = record != byId.end() && record->second.Path == asset.AssetPath
								&& record->second.Kind == asset.Kind && path != byPath.end() && path->second == asset.CachedGuid;
						}
						return;
					}
					asset.Stamp.PreparedGuid = ParseMetaId(asset.RawMetaPath, &asset.Stamp);
					asset.Stamp.Prepared = true;
				}, 16);
			}
			// A recovery scan often confirms every entry. Reuse both maps only
			// when all direct paths, GUIDs and kinds still match in both directions.
			if (canReuse && std::all_of(scanned.begin(), scanned.end(), [](const auto& asset) { return asset.MatchesIndex; })) {
				for (auto& [id, record] : State().IdToRecord) record.TrustedUntilMs = 0;
			}
			else {
				State().IdToRecord.clear();
				State().PathToId.clear();
				// Pre-size both indexes so the first scan does not rehash halfway through
				// and serialize the same snapshot in a different order on the next scan.
				State().IdToRecord.reserve(scanned.size());
				State().PathToId.reserve(scanned.size());
				// Direct entries each have their own cache key. After a linked path
				// we must recheck the cache in case collision repair rewrote a target.
				bool directOnly = true;
				for (auto& asset : scanned) {
					directOnly = directOnly && asset.Direct;
					if (directOnly && asset.CachedGuid && !State().IdToRecord.contains(asset.CachedGuid)) {
						Register(std::move(asset.AssetPath), asset.CachedGuid, asset.Kind);
						continue;
					}
					IndexAsset(std::move(asset.AssetPath), asset.Kind, asset.HasStamp ? &asset.Stamp : nullptr);
				}
			}

			const auto mounted = AssetBundle::ListMounted(nativeRoot, true);
			// ListMounted already joins validated relative names to the canonical mount root.
			const bool virtualOnly = !mounted.empty()
				&& std::filesystem::symlink_status(nativeRoot, ec).type() == std::filesystem::file_type::not_found;
			for (const auto& path : mounted) {
				const auto assetPath = virtualOnly ? Path::ToUtf8(std::filesystem::path(path).make_preferred())
					: NormalizePath(Path::ToUtf8(path));
				if (!AssetRegistry::IsMetaFilePath(assetPath) && !State().PathToId.contains(assetPath)) IndexAsset(assetPath, Classify(assetPath));
			}
			State().Dirty = false;
			if (State().AssetsImmutable) {
				State().ImmutableFullScanned = true;  // authoritative on-disk scan done; manifest now accurate
			}
			if (!AssetBundle::IsMountedDirectory(nativeRoot)) SaveSnapshot();
			const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rebuildStart).count();
			FNK_CORE_INFO_TAG("AssetRegistry",
				"Project registry: walked + indexed {} assets in {} ms ({} cold .meta reads, {} cache hits)",
				State().IdToRecord.size(), static_cast<long long>(ms), State().ColdMetaReads,
				State().IdToRecord.size() >= State().ColdMetaReads ? State().IdToRecord.size() - State().ColdMetaReads : 0);
			return true;
		}

		std::string GetSnapshotPath() {
			if (State().TrackedRoot.empty()) {
				return {};
			}
			std::filesystem::path dir = Path::FromUtf8(State().TrackedRoot).parent_path() / ".funke";
			return Path::ToUtf8((dir / "asset-registry.cache").make_preferred());
		}

		std::string ReconstructAbsolute(const std::string& relGeneric) {
			const auto& root = State().TrackedRoot;
			// Snapshot rows normally contain plain relative UTF-8 paths. Preserve
			// filesystem join semantics for rooted paths and drive prefixes.
			if (relGeneric.empty() || relGeneric.front() == '/' || relGeneric.front() == '\\'
				|| (relGeneric.size() > 1 && relGeneric[1] == ':') || root.empty()
				|| root.back() == '/' || root.back() == '\\') {
				return Path::ToUtf8((Path::FromUtf8(root) / Path::FromUtf8(relGeneric)).make_preferred());
			}
			std::string path;
			path.reserve(root.size() + 1 + relGeneric.size() + AssetRegistry::MetaExtension.size());
			path += root;
			path += static_cast<char>(std::filesystem::path::preferred_separator);
			path += relGeneric;
#ifdef _WIN32
			std::replace(path.begin() + root.size() + 1, path.end(), '/', '\\');
#endif
			return path;
		}

		uint64_t SnapshotU64(std::string_view s) {
			return Json::ParseDecimalId(s).value_or(0);
		}

		long long SnapshotI64(std::string_view s) {
			long long v = 0;
			std::from_chars(s.data(), s.data() + s.size(), v);
			return v;
		}

		bool ReadSnapshot(std::vector<SnapshotRecord>& out) {
			const std::string snapshotPath = GetSnapshotPath();
			if (snapshotPath.empty() || !File::Exists(snapshotPath)) {
				return false;
			}

			const std::string text = File::ReadAllText(snapshotPath);
			// Older editors cached numeric prefixes as IDs. Keep legacy player manifests readable.
			const bool legacy = text.starts_with("FNKAR1\n");
			if (!legacy && !text.starts_with("FNKAR2\n")) {
				return false;  // missing/old format header -> fall back to a cold scan
			}

			size_t pos = text.find('\n');
			if (pos == std::string::npos) {
				return false;
			}
			++pos;

			out.reserve(text.size() / 40 + 1);
			while (pos < text.size()) {
				size_t eol = text.find('\n', pos);
				if (eol == std::string::npos) {
					eol = text.size();
				}
				std::string_view line(text.data() + pos, eol - pos);
				pos = eol + 1;
				if (line.empty()) {
					continue;
				}

				// guid \t kind \t metaMtime \t metaSize \t relPath  (relPath last; may contain spaces, never tabs)
				size_t cursor = 0;
				std::string_view fields[4];
				bool ok = true;
				for (int i = 0; i < 4; ++i) {
					const size_t tab = line.find('\t', cursor);
					if (tab == std::string_view::npos) {
						ok = false;
						break;
					}
					fields[i] = line.substr(cursor, tab - cursor);
					cursor = tab + 1;
				}
				if (!ok) {
					continue;
				}

				SnapshotRecord rec;
				rec.Guid = SnapshotU64(fields[0]);
				rec.Kind = static_cast<int>(SnapshotI64(fields[1]));
				rec.MetaMtime = legacy ? 0 : SnapshotI64(fields[2]);
				rec.MetaSize = legacy ? 0 : static_cast<std::uintmax_t>(SnapshotU64(fields[3]));
				rec.RelPath = std::string(line.substr(cursor));
				if (rec.Guid == 0 || rec.RelPath.empty()) {
					continue;
				}
				out.push_back(std::move(rec));
			}

			return !out.empty();
		}

		bool LoadSnapshotTrusted() {
			State().IdToRecord.clear();
			State().PathToId.clear();
			std::vector<SnapshotRecord> records;
			if (!ReadSnapshot(records)) {
				return false;
			}
			State().IdToRecord.reserve(records.size());
			State().PathToId.reserve(records.size());
			for (const SnapshotRecord& rec : records) {
				std::string abs = ReconstructAbsolute(rec.RelPath);
				if (abs.empty()) {
					continue;
				}
				Register(std::move(abs), rec.Guid, static_cast<AssetKind>(rec.Kind));
			}
			return !State().IdToRecord.empty();
		}

		void WarmMetaCacheFromSnapshot() {
			std::vector<SnapshotRecord> records;
			if (!ReadSnapshot(records)) {
				return;
			}
			State().MetaIdCache.reserve(records.size());
			for (const SnapshotRecord& rec : records) {
				if (rec.MetaMtime == 0 && rec.MetaSize == 0) {
					continue;  // no recorded fingerprint -> let ReadMetaId cold-read this one
				}
				std::string abs = ReconstructAbsolute(rec.RelPath);
				if (abs.empty()) {
					continue;
				}
				MetaIdCacheEntry entry;
				entry.Mtime = std::filesystem::file_time_type(std::filesystem::file_time_type::duration(rec.MetaMtime));
				entry.Size = rec.MetaSize;
				entry.AssetGuid = rec.Guid;
				// An explicit metadata refresh is newer than the persisted snapshot, even at the same timestamp.
				abs += AssetRegistry::MetaExtension;
				State().MetaIdCache.try_emplace(std::move(abs), entry);
			}
		}

		void SaveSnapshot() {
			const std::string snapshotPath = GetSnapshotPath();
			if (snapshotPath.empty() || State().IdToRecord.empty()) {
				return;
			}

			std::string out;
			out.reserve(State().IdToRecord.size() * 64 + 8);
			out += "FNKAR2\n";
			auto appendField = [&out](auto value) {
				char buffer[32];
				const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
				out.append(buffer, end);
				out += '\t';
			};
			const size_t relativeStart = State().TrackedRoot.size() + 1;
			std::string metaPath;
			for (const auto& [id, rec] : State().IdToRecord) {
				if (rec.Path.size() <= relativeStart) continue;
				long long mtime = 0;
				std::uintmax_t size = 0;
				metaPath = rec.Path;
				metaPath += AssetRegistry::MetaExtension;
				if (const auto it = State().MetaIdCache.find(metaPath); it != State().MetaIdCache.end()) {
					mtime = static_cast<long long>(it->second.Mtime.time_since_epoch().count());
					size = it->second.Size;
				}
				appendField(id);
				appendField(static_cast<int>(rec.Kind));
				appendField(mtime);
				appendField(size);
				const size_t start = out.size();
				out.append(rec.Path, relativeStart);
				std::replace(out.begin() + start, out.end(), '\\', '/');
				out += '\n';
			}
			if (File::Exists(snapshotPath) && File::ReadAllText(snapshotPath) == out) {
				return;
			}
			std::error_code ec;
			std::filesystem::create_directories(Path::FromUtf8(snapshotPath).parent_path(), ec);
			(void)File::WriteAllText(snapshotPath, out);  // best-effort cache; the next walk rewrites it
		}

		// Rebuild's directory iterator already proved this is a regular file, so use the
		// path-only tracked check and skip a redundant exists()+is_regular_file() re-stat.
		void IndexAsset(std::string assetPath, AssetKind kind, const MetaStamp* metaStamp) {
			if (!IsTrackedPath(assetPath)) {
				return;
			}

			uint64_t id = ReadMetaId(assetPath, metaStamp);
			if (id == 0) {
				// Brand-new asset: mint an id and write its meta.
				id = CreateAssetId();
				if (!WriteMeta(assetPath, id, kind)) return;
			} else if (auto existing = State().IdToRecord.find(id); existing != State().IdToRecord.end()) {
				// Two assets claim the same GUID. Surface the collision so
				// the user knows references to one of them will silently
				// drift; the later-indexed asset gets a fresh GUID.
				FNK_CORE_WARN_TAG("AssetRegistry",
					"GUID collision while indexing '{}': id {} already owned by '{}' — regenerating new GUID for '{}'",
					assetPath, id, existing->second.Path, assetPath);
				id = CreateAssetId();
				if (!WriteMeta(assetPath, id, kind)) return;
			}
			Register(std::move(assetPath), id, kind);
		}

		void Register(std::string assetPath, uint64_t id, AssetKind kind) {
			State().PathToId[assetPath] = id;
			State().IdToRecord[id] = Record{ id, std::move(assetPath), kind };
		}

		std::string NormalizeScannedPath(const std::filesystem::directory_entry& entry, std::string rawPath,
			std::unordered_map<std::filesystem::path, std::filesystem::path>& canonicalDirectories,
			std::filesystem::path::string_type& directParent) {
			std::error_code ec;
			if (entry.is_symlink(ec) || ec) {
				return NormalizePath(rawPath);
			}

			// Siblings share the last canonical parent. Match the directory
			// boundary as well so a nested folder still gets its own check.
			const auto& native = entry.path().native();
			constexpr auto separator = std::filesystem::path::preferred_separator;
			if (!directParent.empty() && native.starts_with(directParent)
				&& native.find(separator, directParent.size()) == std::filesystem::path::string_type::npos) return rawPath;
			const auto parent = entry.path().parent_path();
			auto [cached, inserted] = canonicalDirectories.try_emplace(parent);
			if (inserted) {
				cached->second = Path::FromUtf8(NormalizePath(Path::ToUtf8(parent)));
			}
			if (cached->second.empty()) {
				return {};
			}
			if (cached->second.native() == parent.native()) {
				directParent = parent.native();
				if (!directParent.empty() && directParent.back() != separator) directParent += separator;
				return rawPath;
			}
			return Path::ToUtf8((cached->second / entry.path().filename()).make_preferred());
		}

		std::string NormalizePath(const std::string& path) {
			if (path.empty()) {
				return {};
			}

			std::filesystem::path fsPath = Path::FromUtf8(path);
			if (!fsPath.is_absolute()) {
				if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
					const std::filesystem::path candidate = Path::FromUtf8(project->AssetsDirectory) / fsPath;
					if (File::Exists(Path::ToUtf8(candidate))) {
						fsPath = candidate;
					}
					else {
						fsPath = std::filesystem::absolute(fsPath);
					}
				}
				else {
					const std::filesystem::path fallback = Path::FromUtf8(Path::ExecutableDir()) / "Assets" / fsPath;
					if (File::Exists(Path::ToUtf8(fallback))) {
						fsPath = fallback;
					}
					else {
						fsPath = std::filesystem::absolute(fsPath);
					}
				}
			}

			return Path::ToUtf8(Path::CanonicalIdentity(fsPath));
		}

		// After a case-only rename, canonicalizing the leaf returns its new spelling.
		std::string MovedSource(const std::string& path) {
			const auto file = Path::FromUtf8(path);
			if (!file.is_absolute()) return NormalizePath(path);
			return Path::ToUtf8(Path::CanonicalIdentity(file.parent_path()) / file.filename());
		}

		// Prefix/containment check only — no filesystem stat. Use when the caller already
		// confirmed the file exists (e.g. Rebuild's directory iterator).
		bool IsTrackedPath(const std::string& assetPath) {
			if (assetPath.empty() || State().TrackedRoot.empty()) {
				return false;
			}

			if (assetPath.size() < State().TrackedRoot.size() || assetPath.compare(0, State().TrackedRoot.size(), State().TrackedRoot) != 0) {
				return false;
			}

			if (assetPath.size() == State().TrackedRoot.size()) {
				return false;
			}

			const char separator = assetPath[State().TrackedRoot.size()];
			return separator == '\\' || separator == '/';
		}

		bool IsTrackedAsset(const std::string& assetPath) {
			if (!IsTrackedPath(assetPath)) {
				return false;
			}

			const std::filesystem::path nativePath = Path::FromUtf8(assetPath);
			return File::IsRegularFile(nativePath);
		}

		AssetKind Classify(const std::string& assetPath) {
			return ClassifyExtension(StringHelper::ToLower(Path::ToUtf8(Path::FromUtf8(assetPath).extension())));
		}

		AssetKind ClassifyExtension(const std::string& extension) {
			if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" || extension == ".tga"
				|| extension == ".hdr") {
				return AssetKind::Texture;
			}
			if (extension == ".wav" || extension == ".mp3" || extension == ".ogg" || extension == ".flac") {
				return AssetKind::Audio;
			}
			if (IsVideoFileExtension(extension)) return AssetKind::Video;
			if (extension == ".scene") {
				return AssetKind::Scene;
			}
			if (extension == ".prefab") {
				return AssetKind::Prefab;
			}
			if (extension == ".bolt" || extension == ".cs" || extension == ".cpp" || extension == ".cc" || extension == ".cxx" || extension == ".c"
				|| extension == ".h" || extension == ".hh" || extension == ".hpp" || extension == ".hxx"
				|| extension == ".inl" || extension == ".ipp") {
				return AssetKind::Script;
			}
			if (extension == ".ttf" || extension == ".otf") {
				return AssetKind::Font;
			}
			if (extension == ".wgsl") {
				return AssetKind::Shader;
			}
			if (extension == ".dataasset") {
				return AssetKind::DataAsset;
			}
			if (extension == ".anim") {
				return AssetKind::AnimationClip;
			}
			if (extension == ".animctrl") {
				return AssetKind::AnimatorController;
			}
			if (extension == ".material") {
				return AssetKind::Material;
			}
			if (extension == ".obj" || extension == ".fbx" || extension == ".gltf" || extension == ".glb") {
				return AssetKind::Mesh;
			}
			if (!extension.empty()) {
				return AssetKind::Other;
			}

			return AssetKind::Unknown;
		}

		uint64_t ReadMetaId(const std::string& assetPath, const MetaStamp* knownStamp) {
			const std::string metaPath = AssetRegistry::GetMetaPath(assetPath);

			// Skip the file read + JSON parse when (mtime, size) match a prior call — avoids ~1000 parses per dirty cycle on large projects.
			std::error_code ec;
			std::filesystem::file_time_type mtime{};
			std::uintmax_t size = 0;
			bool fingerprintOk = false;
			if (knownStamp) {
				mtime = knownStamp->Mtime;
				size = knownStamp->Size;
				fingerprintOk = true;
			}
			else {
				const std::filesystem::directory_entry metaFile(Path::FromUtf8(metaPath), ec);
				if (!ec) mtime = metaFile.last_write_time(ec);
				if (!ec) {
					size = metaFile.file_size(ec);
					fingerprintOk = !ec;
				}
			}
			if (fingerprintOk) {
				const auto cacheIt = State().MetaIdCache.find(metaPath);
				if (cacheIt != State().MetaIdCache.end()
					&& cacheIt->second.Mtime == mtime
					&& cacheIt->second.Size == size)
				{
					return cacheIt->second.AssetGuid;
				}
			}
			else if (!File::Exists(metaPath)) {
				State().MetaIdCache.erase(metaPath);
				return 0;
			}

			// A real file open+read+parse (Defender-scans the open) rather than a cache hit — counted
			// so Rebuild can report how many of these the cold path actually paid.
			++State().ColdMetaReads;
			const uint64_t parsed = knownStamp && knownStamp->Prepared ? knownStamp->PreparedGuid : ParseMetaId(metaPath, knownStamp);
			if (fingerprintOk && parsed != 0) {
				State().MetaIdCache[metaPath] = MetaIdCacheEntry{ mtime, size, parsed };
			}
			return parsed;
		}

		std::string ReadMetaText(const std::string& metaPath, const MetaStamp* stamp) {
#ifdef FNK_PLATFORM_WINDOWS
			// Most sidecars fit in one read. Ask for one extra byte so a file
			// that grew since enumeration falls back to the full reader.
			char buffer[4096];
			if (stamp && stamp->Size < sizeof(buffer)) {
				const auto path = Path::FromUtf8(metaPath);
				if (!AssetBundle::ContainsMounted(path)) {
					HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
						nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
					if (file != INVALID_HANDLE_VALUE) {
						DWORD count = 0;
						const bool ok = ReadFile(file, buffer, static_cast<DWORD>(stamp->Size + 1), &count, nullptr);
						CloseHandle(file);
						if (ok && count == stamp->Size) return std::string(buffer, count);
					}
				}
			}
#endif
			return File::ReadAllText(metaPath);
		}

		uint64_t ParseMetaId(const std::string& metaPath, const MetaStamp* stamp) {
			Json::Value meta;
			std::string parseError;
			if (!Json::TryParse(ReadMetaText(metaPath, stamp), meta, &parseError) || !meta.IsObject()) {
				return 0;
			}

			const auto* id = Json::AssetIdentity(meta);
			return id ? Json::ReadId(*id).value_or(0) : 0;
		}

		// Insert OR overwrite; AddMember alone is append-only and would silently produce duplicate keys.
		void SetOrAddMember(Json::Value& object, const std::string& key, Json::Value value) {
			if (Json::Value* existing = object.FindMember(key)) {
				*existing = std::move(value);
				return;
			}
			object.AddMember(key, std::move(value));
		}

		// Preserve malformed content before replacing its identity or rebuilding the JSON.
		Json::Value LoadMetaJson(const std::string& metaPath, bool repair) {
			if (!File::Exists(metaPath)) return Json::Value::MakeObject();
			const auto text = File::ReadAllText(metaPath);
			Json::Value parsed;
			const bool object = Json::TryParse(text, parsed) && parsed.IsObject();
			if (object) {
				const auto* id = Json::AssetIdentity(parsed);
				if (!id || Json::ReadId(*id).value_or(0)) return parsed;
			}
			// A rejected edit can have the same size and timestamp as the last valid ID.
			// Make the next scan read the sidecar again even when this caller cannot repair it.
			State().MetaIdCache.erase(metaPath);
			if (text.empty()) {
				std::error_code ec;
				if (std::filesystem::file_size(Path::FromUtf8(metaPath), ec) != 0 || ec) return {};
				return Json::Value::MakeObject();
			}
			// Only identity repair may replace invalid metadata and consume the backup slot.
			if (!repair) return {};
			const auto backup = metaPath + ".corrupt";
			if (File::Exists(backup) ? File::ReadAllText(backup) != text : !File::WriteAllText(backup, text)) {
				FNK_CORE_ERROR_TAG("AssetRegistry", "Cannot preserve invalid metadata '{}'", metaPath);
				return {};
			}
			FNK_CORE_WARN_TAG("AssetRegistry", "Saved invalid metadata to '{}'", backup);
			return object ? std::move(parsed) : Json::Value::MakeObject();
		}

		// Merge-write: load existing meta, overwrite identity fields only — leaves `import`, `sprites`, etc. intact.
		bool WriteMeta(const std::string& assetPath, uint64_t id, AssetKind kind) {
			const std::string metaPath = AssetRegistry::GetMetaPath(assetPath);
			Json::Value meta = LoadMetaJson(metaPath);
			if (!meta.IsObject()) return false;
			SetOrAddMember(meta, "AssetGUID", Json::Value(std::to_string(id)));
			SetOrAddMember(meta, "uuid",      Json::Value(std::to_string(id)));
			SetOrAddMember(meta, "kind",      Json::Value(AssetKindToString(kind)));
			const bool written = File::WriteAllText(metaPath, Json::Stringify(meta, true));
			// A read-only sidecar can already own this ID. Never confirm it from a stale fingerprint.
			State().MetaIdCache.erase(metaPath);
			return written || ReadMetaId(assetPath) == id;
		}

		// "border": [left, bottom, right, top]; absent or malformed = no border.
		SpriteBorder ReadSpriteBorder(const Json::Value& owner) {
			SpriteBorder border;
			const Json::Value* node = owner.FindMember("border");
			if (!node || !node->IsArray() || node->GetArray().size() < 4) return border;
			const auto& a = node->GetArray();
			border.Left = std::max(a[0].AsIntOr(0), 0);
			border.Bottom = std::max(a[1].AsIntOr(0), 0);
			border.Right = std::max(a[2].AsIntOr(0), 0);
			border.Top = std::max(a[3].AsIntOr(0), 0);
			return border;
		}

		Json::Value MakeSpriteBorderValue(const SpriteBorder& border) {
			Json::Value value = Json::Value::MakeArray();
			value.Append(Json::Value(border.Left));
			value.Append(Json::Value(border.Bottom));
			value.Append(Json::Value(border.Right));
			value.Append(Json::Value(border.Top));
			return value;
		}

		std::string AssetKindToString(AssetKind kind) {
			switch (kind) {
			case AssetKind::Texture: return "Texture";
			case AssetKind::Audio: return "Audio";
			case AssetKind::Video: return "Video";
			case AssetKind::Scene: return "Scene";
			case AssetKind::Prefab: return "Prefab";
			case AssetKind::Script: return "Script";
			case AssetKind::Font: return "Font";
			case AssetKind::Shader: return "Shader";
			case AssetKind::DataAsset: return "DataAsset";
			case AssetKind::Material: return "Material";
			case AssetKind::Mesh: return "Mesh";
			case AssetKind::AnimationClip: return "AnimationClip";
			case AssetKind::AnimatorController: return "AnimatorController";
			case AssetKind::Other: return "Other";
			case AssetKind::Unknown:
			default:
				return "Unknown";
			}
		}

	}

	bool AssetRegistry::IsMetaFilePath(std::string_view path) {
		// The .meta.corrupt backups LoadMetaJson leaves behind are not assets either.
		for (const std::string_view extension : { MetaExtension, CorruptMetaExtension }) {
			if (path.size() >= extension.size()
				&& std::equal(extension.rbegin(), extension.rend(), path.rbegin(),
					[](char expected, unsigned char c) { return expected == std::tolower(c); })) {
				return true;
			}
		}
		return false;
	}

	void AssetRegistry::MarkDirty() {
		State().FrameRootAlias.clear();
		State().Dirty = true;
		++State().ChangeVersion;
		{
			std::lock_guard lock(State().TextureMetaMutex);
			State().TextureMetaCache.clear();
		}
		// Clear the known-missing cache: a FileWatcher event (or any
		// other dirtying signal) means the on-disk layout might have
		// changed and previously-missing assets could now exist.
		State().KnownMissingIds.clear();
	}

	bool AssetRegistry::IsDirty() {
		return State().Dirty;
	}

	uint64_t AssetRegistry::GetChangeVersion() {
		return State().ChangeVersion;
	}

	void AssetRegistry::RegisterBuiltInAsset(const std::string& absolutePath, uint64_t guid, AssetKind kind) {
		if (absolutePath.empty() || guid == 0) {
			return;
		}
		const std::string normalizedPath = NormalizePath(absolutePath);
		Record record;
		record.Id = guid;
		record.Path = normalizedPath;
		record.Kind = kind;
		State().BuiltInById[guid] = record;
		State().BuiltInPathToId[normalizedPath] = guid;
	}

	uint64_t AssetRegistry::ComputeBuiltInPathGuid(std::string relativeGenericPath) {
		std::transform(relativeGenericPath.begin(), relativeGenericPath.end(), relativeGenericPath.begin(),
			[](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
		uint64_t hash = 0xcbf29ce484222325ULL;
		for (char ch : relativeGenericPath) {
			hash ^= static_cast<uint8_t>(ch);
			hash *= 0x100000001b3ULL;
		}
		return (hash & 0x00FFFFFFFFFFFFFFULL) | 0xAA00000000000000ULL;
	}

	void AssetRegistry::RegisterBuiltInDirectory(const std::string& absoluteRoot) {
		if (absoluteRoot.empty()) {
			return;
		}
		const std::filesystem::path nativeRoot = Path::FromUtf8(NormalizePath(absoluteRoot));
		if (!File::IsDirectory(nativeRoot)) {
			return;
		}

		std::error_code ec;
		for (const auto& path : File::ListFiles(nativeRoot, true, ec))
		{
			// Enumerated under the canonical root, so the lexical form already is canonical; NormalizePath
			// opened every file for its final path (~65 ms of each start for ~600 built-ins).
			const std::string absPath = Path::ToUtf8(path.lexically_normal().make_preferred());
			if (absPath.empty() || IsMetaFilePath(absPath)) {
				continue;
			}
			if (State().BuiltInPathToId.find(absPath) != State().BuiltInPathToId.end()) {
				continue;  // hand-picked or earlier scan already owns this path
			}

			const AssetKind kind = Classify(absPath);
			if (kind == AssetKind::Unknown) {
				continue;
			}

			const std::filesystem::path relPath = Path::FromUtf8(absPath).lexically_relative(nativeRoot);
			const uint64_t guid = ComputeBuiltInPathGuid(relPath.empty() ? absPath : Path::ToGenericUtf8(relPath));

			if (State().BuiltInById.find(guid) != State().BuiltInById.end()) {
				FNK_CORE_WARN_TAG("AssetRegistry",
					"Built-in path-hash collision: '{}' hashed to GUID {} which is already registered — skipping",
					absPath, guid);
				continue;
			}

			Record record;
			record.Id = guid;
			record.Path = absPath;
			record.Kind = kind;
			State().BuiltInById[guid] = record;
			State().BuiltInPathToId[absPath] = guid;
		}
	}

	void AssetRegistry::Sync() {
		++State().RecoveryEpoch;
		State().KnownMissingIds.clear();
		EnsureUpToDate(true);
	}

	uint64_t AssetRegistry::GetRebuildCount() {
		return State().RebuildCount;
	}

	bool AssetRegistry::RefreshAssetPathIncremental(const std::string& path, bool metadataChanged) {
		uint64_t ignored;
		return RefreshAssetPathIncremental(path, metadataChanged, ignored);
	}

	bool AssetRegistry::RefreshAssetPathIncremental(const std::string& path, bool metadataChanged, uint64_t& assetId) {
		assetId = 0;
		const std::string normalized = NormalizePath(path);
		if (normalized.empty() || !IsTrackedPath(normalized)) return false;
		const std::string metaPath = GetMetaPath(normalized);
		if (metadataChanged) {
			std::lock_guard lock(State().TextureMetaMutex);
			State().TextureMetaCache.erase(metaPath);
			State().MetaIdCache.erase(metaPath);
			++State().ChangeVersion;
		}
		const auto found = State().PathToId.find(normalized);
		const uint64_t previous = found == State().PathToId.end() ? 0 : found->second;
		if (!File::Exists(normalized)) {
			if (previous == 0) return false;
			ForgetAssetPathIncremental(normalized);
			State().KnownMissingIds.clear();
			return true;
		}
		assetId = previous;
		if (previous != 0 && !metadataChanged) return false;
		const uint64_t current = ReadMetaId(normalized);
		if (current == previous && current != 0) return false;
		if (current == 0 || (State().IdToRecord.contains(current)
			&& State().IdToRecord.at(current).Path != normalized)) {
			assetId = 0;
			MarkDirty();
			return true;
		}
		if (previous != 0) State().IdToRecord.erase(previous);
		assetId = current;
		Register(normalized, current, Classify(normalized));
		State().KnownMissingIds.clear();
		++State().ChangeVersion;
		return true;
	}

	void AssetRegistry::SetAssetsImmutable(bool immutable) {
		State().AssetsImmutable = immutable;
	}

	namespace {
		// An immediate import can precede the watcher notification for a folder move.
		bool HasOtherOwner(uint64_t id, const std::string& path) {
			auto& state = State();
			auto it = state.IdToRecord.find(id);
			if (it == state.IdToRecord.end() || it->second.Path == path) return false;
			const auto& previous = it->second.Path;
			std::error_code ec;
			const bool exists = std::filesystem::exists(Path::FromUtf8(previous), ec);
			if (ec || (exists && NormalizePath(previous) != path)) return true;
			state.PathToId.erase(previous);
			state.MetaIdCache.erase(AssetRegistry::GetMetaPath(previous));
			state.IdToRecord.erase(it);
			++state.ChangeVersion;
			return false;
		}
	}

	uint64_t AssetRegistry::GetOrCreateAssetUUID(const std::string& path) {
		if (const uint64_t recent = FindRecentPath(path); recent != 0) return recent;
		const std::string normalizedPath = NormalizePath(path);
		if (normalizedPath.empty() || IsMetaFilePath(normalizedPath)) {
			return 0;
		}

		// Built-in (engine-shipped) assets bypass the project-tracked
		// path check — they live under <exeDir>/FunkeAssets/ and have
		// pre-assigned stable GUIDs.
		if (auto it = State().BuiltInPathToId.find(normalizedPath); it != State().BuiltInPathToId.end()) {
			return RememberPath(path, it->second);
		}

		EnsureUpToDate();
		if (!IsTrackedAsset(normalizedPath)) {
			return 0;
		}

		if (const auto it = State().PathToId.find(normalizedPath); it != State().PathToId.end()) {
			return RememberPath(path, it->second);
		}

		uint64_t id = ReadMetaId(normalizedPath);
		if (id == 0) {
			id = CreateAssetId();
		} else if (HasOtherOwner(id, normalizedPath)) {
			const auto existing = State().IdToRecord.find(id);
			// GUID collision: a different asset already owns this GUID.
			// Regenerate so we don't break the existing reference, but
			// surface the collision — silent overwrite breaks references
			// in scene/prefab files that point at the original asset.
			FNK_CORE_WARN_TAG("AssetRegistry",
				"GUID collision while indexing '{}': id {} already owned by '{}' — regenerating new GUID for '{}'",
				normalizedPath, id, existing->second.Path, normalizedPath);
			id = CreateAssetId();
		}

		const AssetKind kind = Classify(normalizedPath);
		if (!WriteMeta(normalizedPath, id, kind)) return 0;
		Register(normalizedPath, id, kind);
		State().KnownMissingIds.erase(id);
		++State().ChangeVersion;
		return id;
	}

	uint64_t AssetRegistry::ImportAssetPathIncremental(const std::string& path) {
		const std::string normalizedPath = NormalizePath(path);
		if (normalizedPath.empty() || IsMetaFilePath(normalizedPath)) {
			return 0;
		}

		if (auto it = State().BuiltInPathToId.find(normalizedPath); it != State().BuiltInPathToId.end()) {
			return it->second;
		}

		const std::string root = GetAssetsRoot();
		if (root != State().TrackedRoot) {
			State().FrameRootAlias.clear();
			State().TrackedRoot = root;
			State().IdToRecord.clear();
			State().PathToId.clear();
			State().KnownMissingIds.clear();
			State().Dirty = false;
		}

		if (!IsTrackedAsset(normalizedPath)) {
			return 0;
		}

		// A reused path may already have a different sidecar or none at all.
		State().MetaIdCache.erase(GetMetaPath(normalizedPath));
		uint64_t id = ReadMetaId(normalizedPath);
		if (const auto it = State().PathToId.find(normalizedPath); it != State().PathToId.end()) {
			if (id && it->second == id) return id;
			ForgetAssetPathIncremental(normalizedPath);
		}
		if (id == 0) {
			id = CreateAssetId();
		}
		else if (HasOtherOwner(id, normalizedPath)) {
			const auto existing = State().IdToRecord.find(id);
			FNK_CORE_WARN_TAG("AssetRegistry",
				"GUID collision while indexing '{}': id {} already owned by '{}' - regenerating new GUID for '{}'",
				normalizedPath, id, existing->second.Path, normalizedPath);
			id = CreateAssetId();
		}

		const AssetKind kind = Classify(normalizedPath);
		if (!WriteMeta(normalizedPath, id, kind)) return 0;
		Register(normalizedPath, id, kind);
		State().KnownMissingIds.erase(id);
		++State().ChangeVersion;
		return id;
	}

	bool AssetRegistry::RestorePathsIncremental(const std::vector<std::string>& paths) {
		auto& state = State();
		auto byPath = state.PathToId;
		auto byId = state.IdToRecord;
		std::unordered_set<std::string> normalized;
		for (const auto& path : paths) {
			const auto key = NormalizePath(path);
			if (!key.empty() && !IsMetaFilePath(key) && IsTrackedPath(key)) normalized.insert(key);
		}
		for (const auto& path : normalized) {
			if (auto found = byPath.find(path); found != byPath.end()) {
				byId.erase(found->second);
				byPath.erase(found);
			}
		}
		for (const auto& path : normalized) {
			std::error_code error;
			const bool exists = std::filesystem::exists(Path::FromUtf8(path), error);
			if (error) return false;
			if (!exists) continue;
			state.MetaIdCache.erase(GetMetaPath(path));
			const uint64_t id = ReadMetaId(path);
			if (!id || byId.contains(id) || state.BuiltInById.contains(id)) return false;
			byPath.emplace(path, id);
			byId.emplace(id, Record{ id, path, Classify(path) });
		}
		state.PathToId.swap(byPath);
		state.IdToRecord.swap(byId);
		state.KnownMissingIds.clear();
		++state.ChangeVersion;
		return true;
	}

	void AssetRegistry::ForgetAssetPathIncremental(const std::string& path) {
		const std::string normalizedPath = NormalizePath(path);
		if (normalizedPath.empty() || IsMetaFilePath(normalizedPath)) {
			return;
		}

		auto pathIt = State().PathToId.find(normalizedPath);
		if (pathIt == State().PathToId.end()) {
			return;
		}

		const uint64_t id = pathIt->second;
		State().PathToId.erase(pathIt);
		if (auto recordIt = State().IdToRecord.find(id);
			recordIt != State().IdToRecord.end() && recordIt->second.Path == normalizedPath) {
			State().IdToRecord.erase(recordIt);
		}
		State().KnownMissingIds.erase(id);
		++State().ChangeVersion;
	}

	uint64_t AssetRegistry::MoveAssetPathIncremental(const std::string& from, const std::string& to) {
		const std::string normalizedFrom = MovedSource(from);
		const std::string normalizedTo = NormalizePath(to);
		if (normalizedFrom.empty() || normalizedTo.empty()
			|| IsMetaFilePath(normalizedFrom) || IsMetaFilePath(normalizedTo)) {
			return 0;
		}

		if (!IsTrackedPath(normalizedTo)) {
			if (File::Exists(normalizedTo) && !File::Exists(normalizedFrom))
				ForgetAssetPathIncremental(normalizedFrom);
			return 0;
		}
		if (!IsTrackedAsset(normalizedTo)) return 0;
		auto& state = State();
		auto pathIt = state.PathToId.find(normalizedFrom);
		// The watcher may still know the previous occupant of the source path.
		// Read the sidecar that actually moved before publishing either mapping.
		state.MetaIdCache.erase(GetMetaPath(normalizedFrom));
		state.MetaIdCache.erase(GetMetaPath(normalizedTo));
		const uint64_t id = ReadMetaId(normalizedTo);
		const bool sourceRemains = File::Exists(normalizedFrom) && NormalizePath(normalizedFrom) != normalizedTo;
		if (pathIt == state.PathToId.end() || sourceRemains || id != pathIt->second) {
			const auto imported = ImportAssetPathIncremental(normalizedTo);
			if (imported && !sourceRemains && normalizedFrom != normalizedTo)
				ForgetAssetPathIncremental(normalizedFrom);
			return imported;
		}
		const AssetKind kind = Classify(normalizedTo);
		if (!WriteMeta(normalizedTo, id, kind)) return 0;
		if (normalizedFrom != normalizedTo) ForgetAssetPathIncremental(normalizedTo);
		State().PathToId.erase(pathIt);
		Register(normalizedTo, id, kind);
		State().KnownMissingIds.erase(id);
		++State().ChangeVersion;
		return id;
	}

	uint64_t AssetRegistry::GetGUID(const std::string& path) {
		return GetOrCreateAssetUUID(path);
	}

	namespace {
		bool RecordFileExists(AssetRegistry::Record& record) {
			if (!s_FramesRunning.load(std::memory_order_relaxed)) return File::Exists(record.Path);
			const int64_t now = NowMs();
			if (now < record.TrustedUntilMs) return true;
			if (!File::Exists(record.Path)) return false;
			record.TrustedUntilMs = now + k_TrustMs;
			return true;
		}
	}

	void AssetRegistry::NotifyFrame() {
		State().FrameRootAlias.clear();
		s_FramesRunning.store(true, std::memory_order_relaxed);
	}
	void AssetRegistry::NotifyFramesStopped() {
		State().FrameRootAlias.clear();
		s_FramesRunning.store(false, std::memory_order_relaxed);
	}

	std::string AssetRegistry::ResolvePath(uint64_t assetId) {
		// Built-ins skip dirty/rebuild — their paths don't change at runtime.
		if (auto it = State().BuiltInById.find(assetId); it != State().BuiltInById.end()) {
			if (RecordFileExists(it->second)) {
				return it->second.Path;
			}
			return {};
		}

		const bool justScanned = EnsureUpToDate();
		auto it = State().IdToRecord.find(assetId);
		if (it == State().IdToRecord.end()) {
			// The asset and its .meta may have been written to disk (scripts, external
			// tools, a not-yet-delivered FileWatcher event) after the last sync. Force one
			// recovery scan before treating the GUID as missing.
			if (!RecoverMissingAsset(assetId, justScanned)) return {};
			it = State().IdToRecord.find(assetId);
			if (it == State().IdToRecord.end()) {
				State().KnownMissingIds.insert(assetId);
				return {};
			}
		}

		if (RecordFileExists(it->second)) {
			return it->second.Path;
		}

		// Cache miss so a permanently-moved asset doesn't trigger an O(N) rescan every frame; cleared by MarkDirty().
		if (!RecoverMissingAsset(assetId)) return {};
		it = State().IdToRecord.find(assetId);
		if (it == State().IdToRecord.end() || !RecordFileExists(it->second)) {
			State().KnownMissingIds.insert(assetId);
			return {};
		}

		return it->second.Path;
	}

	AssetKind AssetRegistry::GetKind(uint64_t assetId) {
		if (auto it = State().BuiltInById.find(assetId); it != State().BuiltInById.end()) {
			return it->second.Kind;
		}
		const bool justScanned = EnsureUpToDate();
		auto it = State().IdToRecord.find(assetId);
		if (it == State().IdToRecord.end() && RecoverMissingAsset(assetId, justScanned)) {
			it = State().IdToRecord.find(assetId);
			if (it == State().IdToRecord.end()) {
				State().KnownMissingIds.insert(assetId);
			}
		}
		return it != State().IdToRecord.end() ? it->second.Kind : AssetKind::Unknown;
	}

	AssetKind AssetRegistry::PeekKind(uint64_t assetId) {
		if (auto it = State().BuiltInById.find(assetId); it != State().BuiltInById.end()) {
			return it->second.Kind;
		}
		EnsureUpToDate();
		const auto it = State().IdToRecord.find(assetId);
		return it != State().IdToRecord.end() ? it->second.Kind : AssetKind::Unknown;
	}

	bool AssetRegistry::Exists(uint64_t assetId) {
		return !ResolvePath(assetId).empty();
	}

	bool AssetRegistry::IsBuiltIn(uint64_t assetId) {
		return State().BuiltInById.find(assetId) != State().BuiltInById.end();
	}

	size_t AssetRegistry::GetBuiltInCount() {
		return State().BuiltInById.size();
	}

	bool AssetRegistry::IsTexture(uint64_t assetId) {
		return GetKind(assetId) == AssetKind::Texture;
	}

	bool AssetRegistry::IsAudio(uint64_t assetId) {
		return GetKind(assetId) == AssetKind::Audio;
	}

	bool AssetRegistry::IsFont(uint64_t assetId) {
		return GetKind(assetId) == AssetKind::Font;
	}

	std::vector<Record> AssetRegistry::GetAssetsByKind(AssetKind kind) {
		EnsureUpToDate();

		std::vector<Record> records;
		records.reserve(State().IdToRecord.size() + State().BuiltInById.size());

		for (const auto& [id, record] : State().IdToRecord) {
			if (kind != AssetKind::Unknown && record.Kind != kind) {
				continue;
			}
			records.push_back(record);
		}
		// Built-ins surface alongside project assets so the picker
		// shows the engine's default font/etc. as selectable entries.
		for (const auto& [id, record] : State().BuiltInById) {
			if (kind != AssetKind::Unknown && record.Kind != kind) {
				continue;
			}
			records.push_back(record);
		}

		// Registry paths already use native separators. Compare UTF-8 bytes without
		// converting the same paths to filesystem objects on every comparison.
		const auto filename = [](std::string_view path) {
			return path.substr(path.rfind(static_cast<char>(std::filesystem::path::preferred_separator)) + 1);
		};
		std::sort(records.begin(), records.end(), [filename](const Record& a, const Record& b) {
			const auto aName = filename(a.Path);
			const auto bName = filename(b.Path);
			if (aName == bName) {
				return a.Path < b.Path;
			}

			return aName < bName;
		});

		return records;
	}

	std::vector<Record> AssetRegistry::FindAll(AssetKind kind, const std::string& pathPrefix) {
		EnsureUpToDate();

		std::string normalizedPrefix;
		if (!pathPrefix.empty()) {
			std::filesystem::path prefixPath = Path::FromUtf8(pathPrefix);
			if (!prefixPath.is_absolute()) {
				const std::string root = GetAssetsRoot();
				if (!root.empty()) {
					prefixPath = Path::FromUtf8(root) / prefixPath;
				}
			}
			normalizedPrefix = NormalizePath(Path::ToUtf8(prefixPath));
		}

		std::vector<Record> records;
		for (const auto& [id, record] : State().IdToRecord) {
			(void)id;
			if (kind != AssetKind::Unknown && record.Kind != kind) {
				continue;
			}
			if (!normalizedPrefix.empty()
				&& (record.Path.size() < normalizedPrefix.size()
					|| record.Path.compare(0, normalizedPrefix.size(), normalizedPrefix) != 0)) {
				continue;
			}
			records.push_back(record);
		}

		std::sort(records.begin(), records.end(), [](const Record& a, const Record& b) {
			return a.Path < b.Path;
		});
		return records;
	}

	std::vector<AssetRegistry::Record> AssetRegistry::FindAllForLoad(AssetKind kind, const std::string& pathPrefix) {
		auto records = FindAll(kind, pathPrefix);
		if (!s_FramesRunning.load(std::memory_order_relaxed)) return records;

		// Script FindAll loads every match. For dense runs in the sorted list,
		// one directory listing can confirm many paths inside the usual trust window.
		const auto parent = [](const Record& record) {
			const auto path = std::string_view(record.Path);
			return path.substr(0, path.rfind(static_cast<char>(std::filesystem::path::preferred_separator)) + 1);
		};
		const auto now = NowMs();
		for (auto first = records.begin(); first != records.end();) {
			const auto directory = parent(*first);
			auto last = first;
			size_t expired = 0;
			do {
				if (last->TrustedUntilMs <= now) ++expired;
			} while (++last != records.end() && parent(*last) == directory);
			if (expired >= 16 && !directory.empty()) {
				// Bound work in folders with many unrelated files. Missing entries,
				// links, virtual files and inaccessible paths keep normal resolution.
				std::error_code ec;
				size_t budget = expired * 8;
				for (std::filesystem::directory_iterator it(Path::FromUtf8(std::string(directory)), ec), end;
					!ec && it != end && budget; it.increment(ec), --budget) {
					if (it->symlink_status(ec).type() != std::filesystem::file_type::regular) continue;
					const auto path = Path::ToUtf8(it->path());
					const auto match = std::lower_bound(first, last, path,
						[](const Record& record, const std::string& name) { return record.Path < name; });
					if (match == last || match->Path != path || match->TrustedUntilMs > now) continue;
					State().IdToRecord.at(match->Id).TrustedUntilMs = now + k_TrustMs;
					if (--expired == 0) break;
				}
			}
			first = last;
		}
		return records;
	}

	std::string AssetRegistry::GetDisplayName(uint64_t assetId) {
		const std::string path = ResolvePath(assetId);
		if (path.empty()) {
			return {};
		}

		return Path::ToUtf8(Path::FromUtf8(path).filename());
	}

	std::string AssetRegistry::GetMetaPath(const std::string& assetPath) {
		if (assetPath.empty()) {
			return {};
		}

		return assetPath + std::string(MetaExtension);
	}

	void AssetRegistry::DeleteCompanionMetadata(const std::string& assetPath) {
		const std::string normalizedPath = NormalizePath(assetPath);
		if (normalizedPath.empty() || IsMetaFilePath(normalizedPath)) {
			return;
		}

		const std::string metaPath = GetMetaPath(normalizedPath);
		std::error_code ec;
		std::filesystem::remove(Path::FromUtf8(metaPath), ec);
		if (ec) {
			FNK_CORE_ERROR_TAG("AssetRegistry", "Could not remove '{}': {}", metaPath, ec.message());
			MarkDirty();
			return;
		}
		ForgetAssetPathIncremental(normalizedPath);
	}

	bool AssetRegistry::MoveCompanionMetadata(const std::string& from, const std::string& to) {
		const std::string normalizedFrom = MovedSource(from);
		const std::string normalizedTo = NormalizePath(to);
		if (normalizedFrom.empty() || normalizedTo.empty() || IsMetaFilePath(normalizedFrom) || IsMetaFilePath(normalizedTo)) {
			return true;
		}

		const std::string metaFrom = GetMetaPath(normalizedFrom);
		if (!File::Exists(metaFrom)) {
			if (!State().PathToId.contains(normalizedFrom) && !IsTrackedAsset(normalizedTo)) return true;
			return MoveAssetPathIncremental(normalizedFrom, normalizedTo) != 0 || !IsTrackedAsset(normalizedTo);
		}

		const std::string metaTo = GetMetaPath(normalizedTo);
		std::error_code ec;
		const std::filesystem::path source = Path::FromUtf8(metaFrom);
		const std::filesystem::path target = Path::FromUtf8(metaTo);
		if (target.has_parent_path()) {
			std::filesystem::create_directories(target.parent_path(), ec);
			ec.clear();
		}

		std::filesystem::rename(source, target, ec);
		if (ec) {
			ec.clear();
			std::filesystem::copy_file(source, target, std::filesystem::copy_options::none, ec);
			if (ec) return false;
			std::filesystem::remove(source, ec);
			if (ec) {
				std::filesystem::remove(target, ec);
				return false;
			}
		}

		if (MoveAssetPathIncremental(normalizedFrom, normalizedTo) != 0 || !IsTrackedAsset(normalizedTo)) return true;
		std::filesystem::rename(target, source, ec);
		return false;
	}

	TextureMeta AssetRegistry::ReadListedTextureMeta(const std::string& assetPath, const std::filesystem::directory_entry& sidecar) {
		const auto metaPath = GetMetaPath(assetPath);
		std::error_code error;
		FileStamp stamp;
		// A directory listing can validate an existing cache entry. On a miss, stamp
		// the file again at read time so the cache never stores an old listing's stamp.
		if (sidecar.path() == Path::FromUtf8(metaPath) && !sidecar.is_symlink(error) && !error
			&& !AssetBundle::GetMountedStamp(sidecar.path(), stamp.Size, stamp.WriteTime)) {
			stamp.WriteTime = sidecar.last_write_time(error);
			if (!error) stamp.Size = sidecar.file_size(error);
			if (!error) {
				stamp.Exists = true;
				std::lock_guard lock(State().TextureMetaMutex);
				const auto it = State().TextureMetaCache.find(metaPath);
				if (it != State().TextureMetaCache.end() && it->second.Stamp == stamp) return it->second.Meta;
			}
		}
		return ReadTextureMeta(assetPath);
	}

	TextureMeta AssetRegistry::ReadTextureMetaForLoad(uint64_t assetId, const std::string& path) {
		// A standalone project's assets are fixed for the session. Reuse the
		// prefetch result only for the exact record from the current registry.
		auto& state = State();
		if (state.AssetsImmutable && !state.Dirty) {
			const auto record = state.IdToRecord.find(assetId);
			if (record != state.IdToRecord.end() && record->second.Path == path) {
				const auto metaPath = GetMetaPath(path);
				std::lock_guard lock(state.TextureMetaMutex);
				if (const auto it = state.TextureMetaCache.find(metaPath); it != state.TextureMetaCache.end())
					return it->second.Meta;
			}
		}
		return ReadTextureMeta(path);
	}

	TextureMeta AssetRegistry::ReadTextureMeta(const std::string& assetPath) {
		TextureMeta meta;
		const std::string metaPath = GetMetaPath(assetPath);
		const FileStamp stamp = FileStamp::Read(metaPath);
		std::lock_guard lock(State().TextureMetaMutex);
		if (const auto it = State().TextureMetaCache.find(metaPath);
			it != State().TextureMetaCache.end() && it->second.Stamp == stamp) return it->second.Meta;
		if (!stamp.Exists) {
			State().TextureMetaCache.erase(metaPath);
			return meta;
		}
		Json::Value root;
		std::string parseError;
		if (!Json::TryParse(File::ReadAllText(metaPath), root, &parseError) || !root.IsObject()) {
			return meta;
		}

		if (const Json::Value* importNode = root.FindMember("import"); importNode && importNode->IsObject()) {
			meta.HasImportBlock = true;
			if (const Json::Value* filterNode = importNode->FindMember("filter")) {
				if (filterNode->IsString()) {
					if (auto parsed = magic_enum::enum_cast<Filter>(filterNode->AsStringOr()); parsed.has_value()) {
						meta.Import.FilterMode = parsed.value();
					}
				}
				else if (filterNode->IsNumber()) {
					meta.Import.FilterMode = static_cast<Filter>(filterNode->AsIntOr(static_cast<int>(meta.Import.FilterMode)));
				}
			}
			auto readWrap = [&](const char* key, Wrap& outWrap) {
				if (const Json::Value* node = importNode->FindMember(key)) {
					if (node->IsString()) {
						// Funke::TryParse, not magic_enum::enum_cast - see Graphics/Wrap.hpp.
						Funke::TryParse(node->AsStringOr(), outWrap);
					}
					else if (node->IsNumber()) {
						outWrap = static_cast<Wrap>(node->AsInt64Or(static_cast<int64_t>(outWrap)));
					}
				}
			};
			readWrap("wrapU", meta.Import.WrapU);
			readWrap("wrapV", meta.Import.WrapV);
		}

		if (const Json::Value* spritesNode = root.FindMember("sprites"); spritesNode && spritesNode->IsArray()) {
			for (const Json::Value& spriteValue : spritesNode->GetArray()) {
				if (!spriteValue.IsObject()) continue;
				SpriteSlice slice;
				if (const Json::Value* n = spriteValue.FindMember("name"); n && n->IsString()) {
					slice.Name = n->AsStringOr();
				}
				if (slice.Name.empty()) continue;
				if (const Json::Value* r = spriteValue.FindMember("rect"); r && r->IsArray() && r->GetArray().size() >= 4) {
					const auto& a = r->GetArray();
					slice.X = a[0].AsIntOr(0);
					slice.Y = a[1].AsIntOr(0);
					slice.W = a[2].AsIntOr(0);
					slice.H = a[3].AsIntOr(0);
				}
				if (slice.W <= 0 || slice.H <= 0) continue;
				if (const Json::Value* p = spriteValue.FindMember("pivot"); p && p->IsArray() && p->GetArray().size() >= 2) {
					const auto& a = p->GetArray();
					slice.PivotX = static_cast<float>(a[0].AsDoubleOr(0.5));
					slice.PivotY = static_cast<float>(a[1].AsDoubleOr(0.5));
				}
				slice.Border = ReadSpriteBorder(spriteValue);
				meta.Sprites.push_back(std::move(slice));
			}
		}
		meta.Border = ReadSpriteBorder(root);

		if (State().TextureMetaCache.size() >= 4096) State().TextureMetaCache.clear();
		State().TextureMetaCache[metaPath] = { stamp, meta };
		return meta;
	}

	bool AssetRegistry::WriteTextureMeta(const std::string& assetPath, const TextureMeta& meta) {
		const std::string metaPath = GetMetaPath(assetPath);
		Json::Value root = LoadMetaJson(metaPath, false);
		if (!root.IsObject()) return false;

		if (meta.HasImportBlock) {
			Json::Value importValue = Json::Value::MakeObject();
			importValue.AddMember("filter", Json::Value(std::string(magic_enum::enum_name(meta.Import.FilterMode))));
			importValue.AddMember("wrapU",  Json::Value(std::string(Funke::ToString(meta.Import.WrapU))));
			importValue.AddMember("wrapV",  Json::Value(std::string(Funke::ToString(meta.Import.WrapV))));
			SetOrAddMember(root, "import", std::move(importValue));
		}

		Json::Value spritesValue = Json::Value::MakeArray();
		for (const SpriteSlice& slice : meta.Sprites) {
			Json::Value spriteValue = Json::Value::MakeObject();
			spriteValue.AddMember("name", Json::Value(slice.Name));
			Json::Value rectValue = Json::Value::MakeArray();
			rectValue.Append(Json::Value(slice.X));
			rectValue.Append(Json::Value(slice.Y));
			rectValue.Append(Json::Value(slice.W));
			rectValue.Append(Json::Value(slice.H));
			spriteValue.AddMember("rect", std::move(rectValue));
			Json::Value pivotValue = Json::Value::MakeArray();
			pivotValue.Append(Json::Value(static_cast<double>(slice.PivotX)));
			pivotValue.Append(Json::Value(static_cast<double>(slice.PivotY)));
			spriteValue.AddMember("pivot", std::move(pivotValue));
			if (!slice.Border.IsZero()) {
				spriteValue.AddMember("border", MakeSpriteBorderValue(slice.Border));
			}
			spritesValue.Append(std::move(spriteValue));
		}
		SetOrAddMember(root, "sprites", std::move(spritesValue));
		if (!meta.Border.IsZero()) {
			SetOrAddMember(root, "border", MakeSpriteBorderValue(meta.Border));
		}
		else {
			std::erase_if(root.GetMembers(), [](const auto& member) { return member.first == "border"; });
		}

		const bool wrote = File::WriteAllText(metaPath, Json::Stringify(root, true));
		if (wrote) {
			State().MetaIdCache.erase(metaPath);
			std::lock_guard lock(State().TextureMetaMutex);
			State().TextureMetaCache.erase(metaPath);
		}
		return wrote;
	}

}

#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Serialization/PrefabTemplateCache.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	using namespace SceneSerializerShared;
	using namespace SceneSerializerInternal;

	namespace {
		struct CachedPrefabRoot {
			uint64_t PrefabGuid = 0;
			uint64_t BasePrefabGuid = 0;
			std::string Path;
			FileStamp Stamp;
			std::shared_ptr<const Value> Root;
			std::shared_ptr<const PrefabReadSnapshot> ReadSnapshot;
		};
		std::mutex g_PrefabRootCacheMutex;
		std::unordered_map<std::string, CachedPrefabRoot> g_PrefabRootCache;
		// Parses replaced because the file changed outside SaveEntityToFile (which drops its entry
		// instead); the editor drains these to refresh loaded instances against the old parse.
		struct SupersededPrefabRoot {
			SceneSerializer::ExternalPrefabChange Change;
			uint64_t PrefabGuid = 0;
			uint64_t BasePrefabGuid = 0;
		};
		std::unordered_map<std::string, SupersededPrefabRoot> g_SupersededPrefabRoots;
		struct PrefabCacheSceneOwner {
			Scene* Owner = nullptr;
		};
		std::vector<std::weak_ptr<PrefabCacheSceneOwner>> g_PrefabCacheScenes;
		std::chrono::steady_clock::time_point g_LastPrefabRootPurge;

		void TrackPrefabCacheSceneOwner(Scene& scene) {
			using OwnerToken = std::shared_ptr<PrefabCacheSceneOwner>;
			auto& context = scene.GetRegistry().ctx();
			if (context.find<OwnerToken>()) return;
			auto owner = std::make_shared<PrefabCacheSceneOwner>();
			owner->Owner = &scene;
			context.emplace<OwnerToken>(owner);
			std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
			g_PrefabCacheScenes.push_back(owner);
		}

		std::string PrefabRootCacheKey(const std::string& prefabPath) {
			std::string key = Path::ToGenericUtf8(Path::FromUtf8(prefabPath).lexically_normal());
#ifdef FNK_PLATFORM_WINDOWS
			std::transform(key.begin(), key.end(), key.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
			return key;
		}

		// Caller holds g_PrefabRootCacheMutex. Keeps the oldest parse when several edits land before a drain.
		void SupersedePrefabRootLocked(const std::string& key, const CachedPrefabRoot& entry) {
			if (entry.Root && !g_SupersededPrefabRoots.contains(key)) {
				g_SupersededPrefabRoots.emplace(key, SupersededPrefabRoot{
					{ entry.Path, entry.Root }, entry.PrefabGuid, entry.BasePrefabGuid });
			}
		}

		// Every prefab instance (and every runtime spawn of a non-bakeable prefab) used to re-read and
		// re-parse the file. Keyed on (mtime, size) so editor saves and external edits still land.
		bool ReadPrefabRootCached(uint64_t prefabGuid, const std::string& prefabPath, std::shared_ptr<const Value>& outRoot) {
			const FileStamp stamp = FileStamp::Read(prefabPath);
			if (!stamp.Exists) return false;

			const std::string key = PrefabRootCacheKey(prefabPath);
			{
				std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
				const auto it = g_PrefabRootCache.find(key);
				if (it != g_PrefabRootCache.end() && it->second.Stamp == stamp) {
					outRoot = it->second.Root;
					return true;
				}
			}

			auto root = std::make_shared<Value>();
			std::string readError;
			if (!SceneSerializerStorage::ReadRootFromFile(prefabPath, *root, &readError) || !root->IsObject()) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Failed to parse prefab {}: {}", prefabPath, readError);
				return false;
			}
			if (!ValidateFormatVersion(*root, prefabPath)) return false;

			std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
			auto& entry = g_PrefabRootCache[key];
			if (entry.Root && entry.Stamp != stamp) {
				SupersedePrefabRootLocked(key, entry);
			}
			entry.PrefabGuid = prefabGuid;
			entry.BasePrefabGuid = 0;
			entry.Path = prefabPath;
			entry.Stamp = stamp;
			entry.Root = std::move(root);
			entry.ReadSnapshot.reset();
			outRoot = entry.Root;
			return true;
		}

		bool LoadPrefabDefinitionRecursive(uint64_t prefabGuid, PrefabDefinition& outDefinition,
			std::unordered_set<uint64_t>& inProgress, uint64_t previousGuid = 0, const Value* previousSource = nullptr) {
			if (!inProgress.insert(prefabGuid).second) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Circular prefab reference detected at GUID {}", prefabGuid);
				return false;
			}
			constexpr std::size_t k_MaxPrefabChainDepth = 32;
			if (inProgress.size() > k_MaxPrefabChainDepth) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Prefab inheritance chain exceeds max depth {}", k_MaxPrefabChainDepth);
				inProgress.erase(prefabGuid);
				return false;
			}

			const std::string prefabPath = AssetRegistry::ResolvePath(prefabGuid);
			std::shared_ptr<const Value> cachedRoot;
			const bool usePrevious = previousSource && prefabGuid == previousGuid;
			if (!usePrevious && (prefabPath.empty() || !ReadPrefabRootCached(prefabGuid, prefabPath, cachedRoot))) {
				inProgress.erase(prefabGuid);
				return false;
			}
			const Value& root = usePrevious ? *previousSource : *cachedRoot;

			if (ReadPrefabDefinitionFromRoot(root, outDefinition)) {
				const bool valid = ValidateEntityTreeSourceIds(outDefinition.Entities, EntityOrigin::Prefab, true);
				inProgress.erase(prefabGuid);
				return valid;
			}

			if (const Value* prefabRefValue = root.FindMember("PrefabRef")) {
				uint64_t basePrefabGuid = 0;
				if (prefabRefValue->IsString()) {
					const std::string prefabRef = prefabRefValue->AsStringOr();
					try {
						basePrefabGuid = static_cast<uint64_t>(std::stoull(prefabRef));
					}
					catch (...) {
						basePrefabGuid = AssetRegistry::GetOrCreateAssetUUID(prefabRef);
					}
				}
				else {
					basePrefabGuid = prefabRefValue->AsUInt64Or(0);
				}

				if (!previousSource) {
					std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
					const auto it = g_PrefabRootCache.find(PrefabRootCacheKey(prefabPath));
					if (it != g_PrefabRootCache.end()) it->second.BasePrefabGuid = basePrefabGuid;
				}
				if (basePrefabGuid != 0 && LoadPrefabDefinitionRecursive(basePrefabGuid, outDefinition, inProgress, previousGuid, previousSource)) {
					if (!ApplyEntityOverrides(outDefinition, root)) {
						inProgress.erase(prefabGuid);
						return false;
					}
					inProgress.erase(prefabGuid);
					return true;
				}
			}

			inProgress.erase(prefabGuid);
			return false;
		}
	}

	namespace SceneSerializerInternal {
		bool LoadPrefabDefinition(Scene& scene, uint64_t prefabGuid, PrefabDefinition& outDefinition) {
			TrackPrefabCacheSceneOwner(scene);
			std::unordered_set<uint64_t> inProgress;
			return LoadPrefabDefinitionRecursive(prefabGuid, outDefinition, inProgress);
		}

		std::shared_ptr<const PrefabReadSnapshot> LoadPrefabReadSnapshot(Scene& scene, uint64_t prefabGuid) {
			TrackPrefabCacheSceneOwner(scene);
			const std::string path = AssetRegistry::ResolvePath(prefabGuid);
			std::shared_ptr<const Value> root;
			if (path.empty() || !ReadPrefabRootCached(prefabGuid, path, root)) return {};
			const std::string key = PrefabRootCacheKey(path);
			{
				std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
				const auto found = g_PrefabRootCache.find(key);
				if (found != g_PrefabRootCache.end() && found->second.Root == root && found->second.ReadSnapshot)
					return found->second.ReadSnapshot;
			}
			auto snapshot = std::make_shared<PrefabReadSnapshot>();
			const bool directSource = ReadPrefabDefinitionFromRoot(*root, snapshot->Definition);
			if (directSource) {
				if (!ValidateEntityTreeSourceIds(snapshot->Definition.Entities, EntityOrigin::Prefab, true)) return {};
			}
			else {
				// Inherited sources must still validate every dependency's file stamp.
				if (!LoadPrefabDefinition(scene, prefabGuid, snapshot->Definition)) return {};
			}
			snapshot->SourceById = BuildSourceEntityMap(snapshot->Definition);
			if (directSource) {
				std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
				const auto found = g_PrefabRootCache.find(key);
				if (found != g_PrefabRootCache.end() && found->second.Root == root)
					found->second.ReadSnapshot = snapshot;
			}
			return snapshot;
		}
	}

	bool SceneSerializer::PreparePrefab(uint64_t guid, const std::string& path, std::shared_ptr<const Value>& outRoot) {
		return ReadPrefabRootCached(guid, path, outRoot);
	}

	std::vector<SceneSerializer::ExternalPrefabChange> SceneSerializer::TakeExternallyChangedPrefabs() {
		std::vector<ExternalPrefabChange> changes;
		std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
		for (auto it = g_PrefabRootCache.begin(); it != g_PrefabRootCache.end();) {
			const FileStamp stamp = FileStamp::Read(it->second.Path);
			if (stamp == it->second.Stamp) {
				++it;
				continue;
			}
			// A deleted prefab leaves its instances as they are; there is nothing to refresh them from.
			if (stamp.Exists) {
				SupersedePrefabRootLocked(it->first, it->second);
			}
			it = g_PrefabRootCache.erase(it);
		}
		changes.reserve(g_SupersededPrefabRoots.size());
		for (auto& [key, change] : g_SupersededPrefabRoots) {
			changes.push_back(std::move(change.Change));
		}
		g_SupersededPrefabRoots.clear();
		return changes;
	}

	void SceneSerializer::ForgetCachedPrefabRoot(const std::string& path) {
		const std::string key = PrefabRootCacheKey(path);
		std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
		g_PrefabRootCache.erase(key);
		g_SupersededPrefabRoots.erase(key);
	}

	void SceneSerializer::TrackPrefabCacheScene(Scene& scene) {
		TrackPrefabCacheSceneOwner(scene);
	}

	std::size_t SceneSerializer::PurgeUnusedCachedPrefabRoots(bool force) {
		std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
		const auto now = std::chrono::steady_clock::now();
		if (!force && now - g_LastPrefabRootPurge < std::chrono::seconds(2)) return 0;
		g_LastPrefabRootPurge = now;

		std::unordered_set<uint64_t> livePrefabGuids;
		for (auto it = g_PrefabCacheScenes.begin(); it != g_PrefabCacheScenes.end();) {
			const auto owner = it->lock();
			if (!owner) {
				it = g_PrefabCacheScenes.erase(it);
				continue;
			}
			const auto& registry = owner->Owner->GetRegistry();
			for (const EntityHandle entity : registry.view<EntityMetaDataComponent>()) {
				const auto& metadata = registry.get<EntityMetaDataComponent>(entity).MetaData;
				if (metadata.Origin == EntityOrigin::Prefab) {
					livePrefabGuids.insert(static_cast<uint64_t>(metadata.PrefabGUID));
				}
			}
			++it;
		}

		std::unordered_map<uint64_t, std::vector<std::string>> keysByGuid;
		std::vector<std::string> pendingKeys;
		for (const auto& [key, entry] : g_PrefabRootCache) {
			keysByGuid[entry.PrefabGuid].push_back(key);
			if (livePrefabGuids.contains(entry.PrefabGuid)) pendingKeys.push_back(key);
		}
		for (const auto& [key, entry] : g_SupersededPrefabRoots) {
			keysByGuid[entry.PrefabGuid].push_back(key);
			if (livePrefabGuids.contains(entry.PrefabGuid)) pendingKeys.push_back(key);
		}
		std::unordered_set<std::string> retainedKeys;
		auto retainBase = [&](uint64_t baseGuid) {
			if (baseGuid == 0) return;
			if (const auto it = keysByGuid.find(baseGuid); it != keysByGuid.end()) {
				pendingKeys.insert(pendingKeys.end(), it->second.begin(), it->second.end());
			}
		};
		while (!pendingKeys.empty()) {
			std::string key = std::move(pendingKeys.back());
			pendingKeys.pop_back();
			if (!retainedKeys.insert(key).second) continue;
			if (const auto it = g_PrefabRootCache.find(key); it != g_PrefabRootCache.end()) {
				retainBase(it->second.BasePrefabGuid);
			}
			if (const auto it = g_SupersededPrefabRoots.find(key); it != g_SupersededPrefabRoots.end()) {
				retainBase(it->second.BasePrefabGuid);
			}
		}

		const auto removed = std::erase_if(g_PrefabRootCache, [&](const auto& entry) {
			if (retainedKeys.contains(entry.first)) return false;
			if (entry.second.Root.use_count() > 1) return false;
			// A later baked spawn must reload the source so external refresh has its baseline again.
			PrefabTemplateCache::Get().Invalidate(entry.second.PrefabGuid);
			return true;
		});
		std::erase_if(g_SupersededPrefabRoots,
			[&](const auto& entry) { return !retainedKeys.contains(entry.first); });
		return removed;
	}

	void SceneSerializer::ClearCachedPrefabRoots() {
		std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
		PrefabTemplateCache::Get().InvalidateAll();
		g_PrefabRootCache.clear();
		g_SupersededPrefabRoots.clear();
		g_LastPrefabRootPurge = {};
		std::erase_if(g_PrefabCacheScenes, [](const auto& owner) { return owner.expired(); });
	}

	void Detail::RestampCachedPrefabRoot(const std::string& path, const FileStamp& before) {
		const std::string key = PrefabRootCacheKey(path);
		std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
		const auto it = g_PrefabRootCache.find(key);
		if (it != g_PrefabRootCache.end() && it->second.Stamp == before) {
			it->second.Stamp = FileStamp::Read(path);
		}
	}

	bool SceneSerializer::GetPrefabDependencies(uint64_t prefabGuid, std::vector<uint64_t>& dependencies) {
		dependencies.clear();
		std::unordered_set<uint64_t> seen;
		for (size_t depth = 0; prefabGuid && depth <= 32; ++depth) {
			if (!seen.insert(prefabGuid).second) return false;
			std::shared_ptr<const Value> root;
			const auto path = AssetRegistry::ResolvePath(prefabGuid);
			if (path.empty() || !ReadPrefabRootCached(prefabGuid, path, root)) return false;
			if (!root->FindMember("PrefabRef")) return true;
			const auto* reference = root->FindMember("PrefabRef");
			prefabGuid = 0;
			if (reference->IsString()) {
				const auto text = reference->AsStringOr();
				try { size_t used = 0; prefabGuid = std::stoull(text, &used); if (used != text.size()) prefabGuid = 0; } catch (...) {}
				if (!prefabGuid) prefabGuid = AssetRegistry::GetOrCreateAssetUUID(text);
			}
			else prefabGuid = reference->AsUInt64Or(0);
			if (!prefabGuid) return false;
			dependencies.push_back(prefabGuid);
		}
		return false;
	}

	bool SceneSerializer::ResolvePrefabSource(uint64_t prefabGuid, Json::Value& source) {
		return ResolvePrefabSource(prefabGuid, source, 0, Json::Value());
	}
	bool SceneSerializer::ResolvePrefabSource(uint64_t prefabGuid, Json::Value& source,
		uint64_t previousGuid, const Json::Value& previousSource) {
		PrefabDefinition definition;
		std::unordered_set<uint64_t> inProgress;
		if (!LoadPrefabDefinitionRecursive(prefabGuid, definition, inProgress, previousGuid, previousGuid ? &previousSource : nullptr) || definition.Entities.empty()) return false;
		source = Value::MakeObject();
		source.AddMember("Entity", definition.Entities.front());
		Value entities = Value::MakeArray();
		for (auto& entity : definition.Entities) entities.Append(std::move(entity));
		source.AddMember("Entities", std::move(entities));
		return true;
	}
} // namespace Funke

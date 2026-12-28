#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Assets/AssetReadBatch.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/SceneFileReader.hpp"
#include "Serialization/Path.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/EntityReferenceSerialization.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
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
	using Detail::k_NestedPrefabGuidKey;
	using Detail::k_NestedSourceEntityIdKey;
	using Detail::k_NestedInstanceIdKey;

	namespace {
		uint64_t ResolveBasePrefab(const Json::Value& reference) {
			if (auto id = Json::ReadId(reference)) return *id;
			if (!reference.IsString()) return 0;
			const auto path = reference.AsStringOr();
			if (path.find_first_not_of("0123456789") == std::string::npos) return 0;
			return AssetRegistry::GetOrCreateAssetUUID(path);
		}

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
		// Bumped whenever a cached parse is dropped or restamped, so open read scopes start over.
		std::atomic<uint64_t> g_PrefabReadEpoch{ 0 };

		// A prefab with 100 nested walls asked the disk about wall.prefab 100 times and expanded it as often;
		// those file queries were 60% of loading a prefab-heavy project.
		struct PrefabReadMemo {
			struct Source {
				std::string Path;
				std::shared_ptr<const Value> Root;
			};
			struct Expanded {
				bool Requested = false;
				std::shared_ptr<const PrefabDefinition> Definition;
			};
			std::unordered_map<uint64_t, Source> Sources;
			std::unordered_map<uint64_t, Expanded> Definitions;
			std::unordered_map<uint64_t, std::shared_ptr<const PrefabReadSnapshot>> Snapshots;
			uint64_t Epoch = 0;
			uint64_t AssetVersion = 0;
			int Depth = 0;
			// Set on the thread that runs frames: BeginPrefabReadFrame drops the memo, not the end of a scope.
			bool KeepForFrame = false;
			// Expanding a source that is not on disk yet: its cycle check has to walk every nested prefab.
			bool SuspendDefinitions = false;

			void Clear() {
				Sources.clear();
				Definitions.clear();
				Snapshots.clear();
			}
		};
		thread_local PrefabReadMemo t_PrefabReads;

		// Null outside a read scope.
		PrefabReadMemo* ActivePrefabReads() {
			PrefabReadMemo& memo = t_PrefabReads;
			if (memo.Depth == 0) return nullptr;
			const uint64_t epoch = g_PrefabReadEpoch.load(std::memory_order_acquire);
			// Assets can be added, moved or re-imported between two spawns of one frame.
			const uint64_t assetVersion = AssetRegistry::GetChangeVersion();
			if (memo.Epoch != epoch || memo.AssetVersion != assetVersion) {
				memo.Clear();
				memo.Epoch = epoch;
				memo.AssetVersion = assetVersion;
			}
			return &memo;
		}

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

		std::shared_ptr<const Value> FindPrefabRoot(const std::string& key, const FileStamp& stamp) {
			std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
			const auto it = g_PrefabRootCache.find(key);
			if (it != g_PrefabRootCache.end() && it->second.Stamp == stamp) return it->second.Root;
			return {};
		}

		void StorePrefabRoot(uint64_t prefabGuid, const std::string& prefabPath, const std::string& key,
			const FileStamp& stamp, const std::shared_ptr<const Value>& root) {
			std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
			auto& entry = g_PrefabRootCache[key];
			if (entry.Root && entry.Stamp != stamp) {
				SupersedePrefabRootLocked(key, entry);
			}
			entry.PrefabGuid = prefabGuid;
			entry.BasePrefabGuid = 0;
			entry.Path = prefabPath;
			entry.Stamp = stamp;
			entry.Root = root;
			entry.ReadSnapshot.reset();
		}

		// Every prefab instance (and every runtime spawn of a non-bakeable prefab) used to re-read and
		// re-parse the file. Keyed on (mtime, size) so editor saves and external edits still land.
		bool ReadPrefabRootCached(uint64_t prefabGuid, const std::string& prefabPath, std::shared_ptr<const Value>& outRoot) {
			const FileStamp stamp = FileStamp::Read(prefabPath);
			if (!stamp.Exists) return false;

			const std::string key = PrefabRootCacheKey(prefabPath);
			outRoot = FindPrefabRoot(key, stamp);
			if (outRoot) return true;

			auto root = std::make_shared<Value>();
			std::string readError;
			if (!SceneSerializerStorage::ReadRootFromFile(prefabPath, *root, &readError) || !root->IsObject()) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Failed to parse prefab {}: {}", prefabPath, readError);
				return false;
			}
			if (!ValidateFormatVersion(*root, prefabPath)) return false;

			outRoot = std::move(root);
			StorePrefabRoot(prefabGuid, prefabPath, key, stamp, outRoot);
			return true;
		}

		bool ReadPrefabSource(uint64_t prefabGuid, std::string& outPath, std::shared_ptr<const Value>& outRoot) {
			if (const PrefabReadMemo* memo = ActivePrefabReads()) {
				if (const auto it = memo->Sources.find(prefabGuid); it != memo->Sources.end()) {
					outPath = it->second.Path;
					outRoot = it->second.Root;
					return true;
				}
			}
			outPath = AssetRegistry::ResolvePath(prefabGuid);
			if (outPath.empty() || !ReadPrefabRootCached(prefabGuid, outPath, outRoot)) return false;
			if (PrefabReadMemo* memo = ActivePrefabReads()) memo->Sources[prefabGuid] = { outPath, outRoot };
			return true;
		}

		// Null unless this scope already expanded the prefab twice; a single use never pays for the copy.
		std::shared_ptr<const PrefabDefinition> FindExpandedPrefab(uint64_t prefabGuid) {
			const PrefabReadMemo* memo = ActivePrefabReads();
			if (!memo || memo->SuspendDefinitions) return {};
			const auto it = memo->Definitions.find(prefabGuid);
			return it != memo->Definitions.end() ? it->second.Definition : nullptr;
		}

		void RememberExpandedPrefab(uint64_t prefabGuid, const PrefabDefinition& definition) {
			PrefabReadMemo* memo = ActivePrefabReads();
			if (!memo || memo->SuspendDefinitions) return;
			auto& entry = memo->Definitions[prefabGuid];
			if (entry.Requested && !entry.Definition) entry.Definition = std::make_shared<const PrefabDefinition>(definition);
			entry.Requested = true;
		}

		constexpr std::size_t k_MaxPrefabChainDepth = 32;

		bool LoadPrefabDefinitionRecursive(uint64_t prefabGuid, PrefabDefinition& outDefinition,
			std::unordered_set<uint64_t>& inProgress, uint64_t previousGuid = 0, const Value* previousSource = nullptr);

		std::string DescribePrefab(uint64_t prefabGuid) {
			const std::string path = AssetRegistry::ResolvePath(prefabGuid);
			return path.empty() ? std::to_string(prefabGuid) : path;
		}

		// Rewrites a string holding a nested-prefab entity id ("<id>" or "<id>:<Component>") to the owner's id.
		void RemapNestedEntityRefString(Value& value, const std::unordered_map<uint64_t, uint64_t>& ids) {
			const std::string text = value.AsStringOr();
			std::size_t digits = 0;
			while (digits < text.size() && std::isdigit(static_cast<unsigned char>(text[digits]))) ++digits;
			if (digits == 0 || (digits < text.size() && text[digits] != ':')) return;
			uint64_t id = 0;
			const auto parsed = std::from_chars(text.data(), text.data() + digits, id);
			if (parsed.ec != std::errc() || parsed.ptr != text.data() + digits) return;
			const auto mapped = ids.find(id);
			if (mapped == ids.end()) return;
			value = Value(std::to_string(mapped->second) + text.substr(digits));
		}

		// Entity refs are stored as id strings; identity keys are rewritten by the caller.
		void RemapNestedEntityRefs(Value& value, const std::unordered_map<uint64_t, uint64_t>& ids, int depth = 0) {
			if (depth > 64) return;
			if (value.IsString()) {
				RemapNestedEntityRefString(value, ids);
			}
			else if (value.IsArray()) {
				for (Value& item : value.GetArray()) RemapNestedEntityRefs(item, ids, depth + 1);
			}
			else if (value.IsObject()) {
				for (auto& [key, member] : value.GetObject()) {
					if (key == "uuid" || key == "parentUuid" || key == "name" || key == "text" || key == "ScriptFields"
						|| key == "UnresolvedPrefabInstanceJson" || key == k_NestedPrefabGuidKey
						|| key == k_NestedSourceEntityIdKey || key == k_NestedInstanceIdKey) continue;
					RemapNestedEntityRefs(member, ids, depth + 1);
				}
			}
		}

		void SetNestedLinkMembers(Value& entityValue, uint64_t prefabGuid, uint64_t sourceId, uint64_t instanceId) {
			Detail::RemoveObjectMember(entityValue, k_NestedPrefabGuidKey);
			Detail::RemoveObjectMember(entityValue, k_NestedSourceEntityIdKey);
			Detail::RemoveObjectMember(entityValue, k_NestedInstanceIdKey);
			entityValue.AddMember(std::string(k_NestedPrefabGuidKey), Value(std::to_string(prefabGuid)));
			entityValue.AddMember(std::string(k_NestedSourceEntityIdKey), Value(std::to_string(sourceId)));
			entityValue.AddMember(std::string(k_NestedInstanceIdKey), Value(std::to_string(instanceId)));
		}

		// Keeps the entry's data so saving the owner writes it back unchanged.
		Value MakeNestedPrefabPlaceholder(const Value& entry, uint64_t prefabGuid, uint64_t entryId, uint64_t parentId) {
			Value placeholder = Value::MakeObject();
			placeholder.AddMember("uuid", Value(std::to_string(entryId)));
			if (parentId != 0) placeholder.AddMember("parentUuid", Value(std::to_string(parentId)));
			const std::string name = GetStringMember(entry, "name");
			placeholder.AddMember("name", Value(name.empty() ? "Missing Prefab (" + std::to_string(prefabGuid) + ")" : name));
			placeholder.AddMember("UnresolvedPrefabInstanceJson", Value(Json::Stringify(entry, false)));
			SetNestedLinkMembers(placeholder, prefabGuid, 0, entryId);
			return placeholder;
		}

		bool ExpandNestedPrefabInstancesRecursive(PrefabDefinition& definition, uint64_t ownerGuid,
			std::unordered_set<uint64_t>& inProgress, uint64_t previousGuid, const Value* previousSource) {
			if (!HasNestedPrefabInstances(definition)) return true;

			std::vector<Value> expanded;
			expanded.reserve(definition.Entities.size());
			for (Value& entry : definition.Entities) {
				if (!IsNestedPrefabInstanceEntry(entry)) {
					expanded.push_back(std::move(entry));
					continue;
				}
				const uint64_t nestedGuid = ResolvePrefabGuid(entry);
				const uint64_t entryId = GetPrefabSourceId(entry);
				const uint64_t parentId = GetUInt64Member(entry, "parentUuid", 0);
				if (entryId == 0) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab {} contains an instance of {} without a uuid; give the entry a unique uuid",
						DescribePrefab(ownerGuid), DescribePrefab(nestedGuid));
					return false;
				}

				PrefabDefinition nested;
				bool loaded = false;
				if (nestedGuid == 0) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab {} contains a prefab instance (uuid {}) whose prefab cannot be resolved",
						DescribePrefab(ownerGuid), entryId);
				}
				else if (nestedGuid == ownerGuid || inProgress.contains(nestedGuid)) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab {} contains an instance of {} (uuid {}), which contains {} again; "
						"circular prefab nesting is not allowed, so that instance is left empty", DescribePrefab(ownerGuid),
						DescribePrefab(nestedGuid), entryId, DescribePrefab(nestedGuid));
				}
				else if (inProgress.size() >= k_MaxPrefabChainDepth) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab nesting in {} exceeds the maximum depth {}; the instance of {} is left empty",
						DescribePrefab(ownerGuid), k_MaxPrefabChainDepth, DescribePrefab(nestedGuid));
				}
				else if (LoadPrefabDefinitionRecursive(nestedGuid, nested, inProgress, previousGuid, previousSource)
					&& !nested.Entities.empty()) {
					// Name and sibling position come from the entry; Overrides still win.
					Value& nestedRoot = nested.Entities.front();
					Detail::RemoveObjectMember(nestedRoot, "childIndex");
					if (const Value* childIndex = entry.FindMember("childIndex")) nestedRoot.AddMember("childIndex", *childIndex);
					if (const Value* name = entry.FindMember("name"); name && name->IsString()) {
						Detail::RemoveObjectMember(nestedRoot, "name");
						nestedRoot.AddMember("name", *name);
					}
					loaded = ApplyEntityOverrides(nested, entry);
				}
				else {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab {} contains an instance of {} (uuid {}) that could not be loaded; it is left empty",
						DescribePrefab(ownerGuid), DescribePrefab(nestedGuid), entryId);
				}
				if (!loaded) {
					expanded.push_back(MakeNestedPrefabPlaceholder(entry, nestedGuid, entryId, parentId));
					continue;
				}

				std::unordered_map<uint64_t, uint64_t> ids;
				ids.reserve(nested.Entities.size());
				for (std::size_t i = 0; i < nested.Entities.size(); ++i) {
					const uint64_t sourceId = GetPrefabSourceId(nested.Entities[i]);
					if (sourceId != 0) ids.emplace(sourceId, i == 0 ? entryId : Detail::DerivePrefabChildPersistentId(entryId, sourceId));
				}
				const Detail::EntityReferenceWriteScope scriptReferenceScope(ids);
				for (std::size_t i = 0; i < nested.Entities.size(); ++i) {
					Value& value = nested.Entities[i];
					const uint64_t sourceId = GetPrefabSourceId(value);
					const uint64_t nestedParent = GetUInt64Member(value, "parentUuid", 0);
					const auto ownId = ids.find(sourceId);
					if (i != 0 && ownId == ids.end()) return false;
					RemapNestedEntityRefs(value, ids);
					if (Value* scriptFields = value.FindMember("ScriptFields"); scriptFields && scriptFields->IsObject()) {
						Detail::RemapWrittenScriptEntityReferences(*scriptFields);
					}
					for (std::string_view key : { "uuid", "parentUuid", "sourceUuid", "SourceEntityId" }) {
						Detail::RemoveObjectMember(value, key);
					}
					value.AddMember("uuid", Value(std::to_string(i == 0 ? entryId : ownId->second)));
					const uint64_t ownerParent = i == 0 ? parentId
						: (ids.contains(nestedParent) ? ids.at(nestedParent) : 0);
					if (ownerParent != 0) value.AddMember("parentUuid", Value(std::to_string(ownerParent)));
					SetNestedLinkMembers(value, nestedGuid, sourceId, entryId);
					expanded.push_back(std::move(value));
				}
			}
			definition.Entities = std::move(expanded);
			return true;
		}

		bool LoadPrefabDefinitionRecursive(uint64_t prefabGuid, PrefabDefinition& outDefinition,
			std::unordered_set<uint64_t>& inProgress, uint64_t previousGuid, const Value* previousSource) {
			if (!inProgress.insert(prefabGuid).second) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Circular prefab reference detected at {}", DescribePrefab(prefabGuid));
				return false;
			}
			if (inProgress.size() > k_MaxPrefabChainDepth) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Prefab inheritance chain exceeds max depth {}", k_MaxPrefabChainDepth);
				inProgress.erase(prefabGuid);
				return false;
			}

			if (!previousSource) {
				if (const auto expanded = FindExpandedPrefab(prefabGuid)) {
					outDefinition = *expanded;
					inProgress.erase(prefabGuid);
					return true;
				}
			}

			std::string prefabPath;
			std::shared_ptr<const Value> cachedRoot;
			const bool usePrevious = previousSource && prefabGuid == previousGuid;
			if (!usePrevious && !ReadPrefabSource(prefabGuid, prefabPath, cachedRoot)) {
				inProgress.erase(prefabGuid);
				return false;
			}
			const Value& root = usePrevious ? *previousSource : *cachedRoot;

			if (ReadPrefabDefinitionFromRoot(root, outDefinition)) {
				const bool valid = ExpandNestedPrefabInstancesRecursive(outDefinition, prefabGuid, inProgress, previousGuid, previousSource)
					&& ValidateEntityTreeSourceIds(outDefinition.Entities, EntityOrigin::Prefab, true);
				inProgress.erase(prefabGuid);
				if (valid && !previousSource) RememberExpandedPrefab(prefabGuid, outDefinition);
				return valid;
			}

			if (const Value* prefabRefValue = root.FindMember("PrefabRef")) {
				const uint64_t basePrefabGuid = ResolveBasePrefab(*prefabRefValue);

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
					if (!previousSource) RememberExpandedPrefab(prefabGuid, outDefinition);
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
			SceneSerializer::PrefabReadScope reads;
			std::unordered_set<uint64_t> inProgress;
			return LoadPrefabDefinitionRecursive(prefabGuid, outDefinition, inProgress);
		}

		bool HasNestedPrefabInstances(const PrefabDefinition& definition) {
			return std::any_of(definition.Entities.begin(), definition.Entities.end(),
				[](const Value& entity) { return IsNestedPrefabInstanceEntry(entity); });
		}

		bool ExpandNestedPrefabInstances(PrefabDefinition& definition, uint64_t ownerGuid) {
			SceneSerializer::PrefabReadScope reads;
			struct SuspendDefinitions {
				bool Previous = std::exchange(t_PrefabReads.SuspendDefinitions, true);
				~SuspendDefinitions() { t_PrefabReads.SuspendDefinitions = Previous; }
			} suspend;
			std::unordered_set<uint64_t> inProgress;
			if (ownerGuid != 0) inProgress.insert(ownerGuid);
			return ExpandNestedPrefabInstancesRecursive(definition, ownerGuid, inProgress, 0, nullptr);
		}

		std::shared_ptr<const PrefabReadSnapshot> LoadPrefabReadSnapshot(Scene& scene, uint64_t prefabGuid) {
			TrackPrefabCacheSceneOwner(scene);
			SceneSerializer::PrefabReadScope reads;
			if (const PrefabReadMemo* memo = ActivePrefabReads()) {
				if (const auto it = memo->Snapshots.find(prefabGuid); it != memo->Snapshots.end()) return it->second;
			}
			std::string path;
			std::shared_ptr<const Value> root;
			if (!ReadPrefabSource(prefabGuid, path, root)) return {};
			const std::string key = PrefabRootCacheKey(path);
			{
				std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
				const auto found = g_PrefabRootCache.find(key);
				if (found != g_PrefabRootCache.end() && found->second.Root == root && found->second.ReadSnapshot)
					return found->second.ReadSnapshot;
			}
			auto snapshot = std::make_shared<PrefabReadSnapshot>();
			bool directSource = ReadPrefabDefinitionFromRoot(*root, snapshot->Definition);
			// Nested instances depend on other files, so like inherited sources they are expanded fresh.
			if (directSource && HasNestedPrefabInstances(snapshot->Definition)) {
				directSource = false;
				snapshot->Definition.Entities.clear();
			}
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
			else if (PrefabReadMemo* memo = ActivePrefabReads()) {
				memo->Snapshots[prefabGuid] = snapshot;
			}
			return snapshot;
		}
	}

	SceneSerializer::PrefabReadScope::PrefabReadScope() {
		g_AssetReadBatch.Begin();
		++t_PrefabReads.Depth;
	}

	SceneSerializer::PrefabReadScope::~PrefabReadScope() {
		g_AssetReadBatch.End();
		if (--t_PrefabReads.Depth == 0 && !t_PrefabReads.KeepForFrame) t_PrefabReads.Clear();
	}

	void SceneSerializer::BeginPrefabReadFrame() {
		t_PrefabReads.KeepForFrame = true;
		if (t_PrefabReads.Depth == 0) t_PrefabReads.Clear();
	}

	void SceneSerializer::EndPrefabReadFrames() {
		t_PrefabReads.KeepForFrame = false;
		if (t_PrefabReads.Depth == 0) t_PrefabReads.Clear();
	}

	Json::IncrementalObjectReader::Result SceneFileReader::ReadPrefabBatch(uint64_t guid, const std::string& path,
		std::shared_ptr<const Value>& root, std::string& error) {
		using Result = Json::IncrementalObjectReader::Result;
		const bool resumed = Reader || Stream;
		std::string key;
		if (!resumed) {
			Stamp = FileStamp::Read(path);
			if (!Stamp.Exists) return Result::Failed;
			key = PrefabRootCacheKey(path);
			root = FindPrefabRoot(key, Stamp);
			if (root) return Result::Complete;
		}
		const auto result = ReadObjectBatch(path, error);
		if (result != Result::Complete) return result;
		// A save between updates must not publish the old parse over a newer cache entry.
		if (!ValidateFormatVersion(Reader->Root, path)) return Result::Failed;
		if (resumed) {
			if (FileStamp::Read(path) != Stamp) return Result::Failed;
			key = PrefabRootCacheKey(path);
		}
		root = std::make_shared<Value>(std::move(Reader->Root));
		StorePrefabRoot(guid, path, key, Stamp, root);
		return Result::Complete;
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
			++g_PrefabReadEpoch;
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
		++g_PrefabReadEpoch;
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
			// Nested prefabs stay cached as the refresh baseline of the instances they were expanded into.
			for (const EntityHandle entity : registry.view<NestedPrefabLinkComponent>()) {
				livePrefabGuids.insert(static_cast<uint64_t>(registry.get<NestedPrefabLinkComponent>(entity).PrefabGUID));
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
		++g_PrefabReadEpoch;
		std::erase_if(g_PrefabCacheScenes, [](const auto& owner) { return owner.expired(); });
	}

	void Detail::RestampCachedPrefabRoot(const std::string& path, const FileStamp& before) {
		const std::string key = PrefabRootCacheKey(path);
		std::lock_guard<std::mutex> lock(g_PrefabRootCacheMutex);
		const auto it = g_PrefabRootCache.find(key);
		if (it != g_PrefabRootCache.end() && it->second.Stamp == before) {
			it->second.Stamp = FileStamp::Read(path);
			++g_PrefabReadEpoch;
		}
	}

	namespace {
		// Variant bases and nested prefab instances, depth first; false on a missing file or a cycle.
		bool CollectPrefabDependencies(uint64_t prefabGuid, std::vector<uint64_t>& dependencies,
			std::unordered_set<uint64_t>& onPath) {
			if (onPath.size() > k_MaxPrefabChainDepth || !onPath.insert(prefabGuid).second) return false;
			std::shared_ptr<const Value> root;
			std::string path;
			if (!ReadPrefabSource(prefabGuid, path, root)) return false;

			std::vector<uint64_t> direct;
			if (const auto* reference = root->FindMember("PrefabRef")) {
				const uint64_t baseGuid = ResolveBasePrefab(*reference);
				if (!baseGuid) return false;
				direct.push_back(baseGuid);
			}
			else if (const Value* entities = GetArrayMember(*root, "Entities")) {
				for (const Value& entity : entities->GetArray()) {
					if (!IsNestedPrefabInstanceEntry(entity)) continue;
					const uint64_t nestedGuid = ResolvePrefabGuid(entity);
					if (!nestedGuid) return false;
					direct.push_back(nestedGuid);
				}
			}
			for (const uint64_t dependency : direct) {
				const bool known = std::find(dependencies.begin(), dependencies.end(), dependency) != dependencies.end();
				if (known) {
					// Already walked, unless it is an ancestor: then this is a cycle.
					if (onPath.contains(dependency)) return false;
					continue;
				}
				dependencies.push_back(dependency);
				if (!CollectPrefabDependencies(dependency, dependencies, onPath)) return false;
			}
			onPath.erase(prefabGuid);
			return true;
		}
	}

	bool SceneSerializer::GetPrefabDependencies(uint64_t prefabGuid, std::vector<uint64_t>& dependencies) {
		dependencies.clear();
		PrefabReadScope reads;
		std::unordered_set<uint64_t> onPath;
		return prefabGuid != 0 && CollectPrefabDependencies(prefabGuid, dependencies, onPath);
	}

	bool SceneSerializer::ResolvePrefabSource(uint64_t prefabGuid, Json::Value& source) {
		return ResolvePrefabSource(prefabGuid, source, 0, Json::Value());
	}
	bool SceneSerializer::ResolvePrefabSource(uint64_t prefabGuid, Json::Value& source,
		uint64_t previousGuid, const Json::Value& previousSource) {
		PrefabReadScope reads;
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

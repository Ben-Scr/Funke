#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Serialization/SceneAssetReferences.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/SceneFileReader.hpp"
#include "Assets/AssetBundle.hpp"
#include "Serialization/Path.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/NameComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#endif
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Profiling/Profiler.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/Entity.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/SceneTextureBatch.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	using namespace SceneSerializerShared;
	using namespace SceneSerializerInternal;
	using Detail::RemovePrefabRuntimeIdentityMembers;

	// Only used by an unpublished, lifecycle-suspended scene. Cancellation drops the entire scene.
	struct ScenePrefabLoadState {
		std::vector<Json::Value> Entities;
		std::unordered_map<uint64_t, EntityHandle> BySource;
		std::vector<std::pair<EntityHandle, uint64_t>> Parents;
		std::vector<std::pair<uint64_t, EntityHandle>> Remaps;
		uint64_t Guid = 0, InstanceId = 0;
		size_t Next = 0, NextParent = 0, FixupStart = 0;
		EntityHandle Root = entt::null;
	};

#if FUNKE_WITH_RENDER
	namespace SceneAssetReferences {
		void CollectAssetIdCandidates(const Json::Value& value, std::vector<uint64_t>& ids, bool assetField) {
			if (value.IsObject()) {
				for (const auto& [key, child] : value.GetObject()) {
					if (key == "uuid" || key == "parentUuid" || key == "sceneId" || key == "SceneGUID") continue;
					const bool reference = key.find("Asset") != std::string::npos || key.find("asset") != std::string::npos
						|| key.find("Guid") != std::string::npos || key.find("GUID") != std::string::npos
						|| key.find("exture") != std::string::npos || key.find("prite") != std::string::npos
						|| key.find("mage") != std::string::npos || key == "material";
					CollectAssetIdCandidates(child, ids, reference);
				}
			}
			else if (value.IsArray()) {
				for (const auto& child : value.GetArray()) CollectAssetIdCandidates(child, ids, assetField);
			}
			else if (assetField) {
				uint64_t id = 0;
				if (value.IsString()) {
					const std::string text = value.AsStringOr();
					const auto result = std::from_chars(text.data(), text.data() + text.size(), id);
					if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return;
				}
				else if (value.IsNumber() && value.GetNumberKind() != Json::Value::NumberKind::Double) id = value.AsUInt64Or(0);
				if (id != 0) ids.push_back(id);
			}
		}
	}
#endif

	namespace {
		thread_local Scene* s_NewSceneLoadTarget = nullptr;
		thread_local Scene* s_NewSceneRollbackFailure = nullptr;
	}

	SceneSerializer::NewSceneLoadScope::NewSceneLoadScope(Scene& scene)
		: m_Target(&scene), m_Previous(s_NewSceneLoadTarget), m_PreviousRollbackFailure(s_NewSceneRollbackFailure) {
		s_NewSceneLoadTarget = &scene;
		s_NewSceneRollbackFailure = nullptr;
	}

	SceneSerializer::NewSceneLoadScope::~NewSceneLoadScope() {
		s_NewSceneLoadTarget = m_Previous;
		s_NewSceneRollbackFailure = m_PreviousRollbackFailure;
	}

	bool SceneSerializer::NewSceneLoadScope::HasRollbackFailure() const {
		return s_NewSceneRollbackFailure == m_Target;
	}

	namespace {
		bool IsUnsignedIntegerValue(const Value& value) {
			return Json::ReadId(value).has_value();
		}

		bool ValidateSceneRoot(const Value& root, std::string_view source, bool requireEntities) {
			const std::string sourceLabel = source.empty() ? std::string("scene data") : std::string(source);
			if (!root.IsObject()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "{} root must be an object", sourceLabel);
				return false;
			}
			if (!ValidateFormatVersion(root, sourceLabel)) return false;
			if (const Value* name = root.FindMember("name"); name && !name->IsString()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "{} has a non-string name", sourceLabel);
				return false;
			}
			if (const Value* sceneId = root.FindMember("sceneId"); sceneId && !IsUnsignedIntegerValue(*sceneId)) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "{} has an invalid scene id", sourceLabel);
				return false;
			}
			if (const Value* systems = root.FindMember("systems")) {
				if (!systems->IsArray()) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "{} has a non-array systems member", sourceLabel);
					return false;
				}
				for (const Value& system : systems->GetArray()) {
					if (system.IsString()) {
						if (!system.AsStringOr().empty()) continue;
						FNK_CORE_ERROR_TAG("SceneSerializer", "{} has an empty system name", sourceLabel);
						return false;
					}
					if (!system.IsObject()) {
						FNK_CORE_ERROR_TAG("SceneSerializer", "{} has an invalid system entry", sourceLabel);
						return false;
					}
					const Value* className = system.FindMember("className");
					const Value* enabled = system.FindMember("enabled");
					const Value* fields = system.FindMember("fields");
					if (!className || !className->IsString() || className->AsStringOr().empty()
						|| (enabled && !enabled->IsBool()) || (fields && !fields->IsObject())) {
						FNK_CORE_ERROR_TAG("SceneSerializer", "{} has an invalid system object", sourceLabel);
						return false;
					}
					if (fields) {
						for (const auto& [fieldName, fieldValue] : fields->GetObject()) {
							(void)fieldName;
							if (!fieldValue.IsString()) {
								FNK_CORE_ERROR_TAG("SceneSerializer", "{} has a non-string system field value", sourceLabel);
								return false;
							}
						}
					}
				}
			}
			const Value* entities = root.FindMember("entities");
			if ((entities && !entities->IsArray()) || (requireEntities && !entities)) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "{} requires an entities array", sourceLabel);
				return false;
			}
			return true;
		}

		class SceneLoadStage {
		public:
			explicit SceneLoadStage(Scene& target)
				: m_Scene(Scene::CreateDetachedScene(target.GetName())) {
				m_Scene->SetSceneId(target.GetSceneId());
			}

			~SceneLoadStage() {
				for (EntityHandle entity : m_Scene->GetRegistry().view<UUIDComponent>()) {
					m_Scene->GetRegistry().get<UUIDComponent>(entity).Id = UUID(0);
				}
			}

			Scene& Get() { return *m_Scene; }

			SceneLoadStage(const SceneLoadStage&) = delete;
			SceneLoadStage& operator=(const SceneLoadStage&) = delete;

		private:
			std::unique_ptr<Scene> m_Scene;
		};

		bool ValidateStagedEntityIdentities(Scene& scene, std::string_view source) {
			struct IdentityOwner {
				EntityHandle Entity = entt::null;
				const char* Domain = nullptr;
			};
			std::unordered_map<uint64_t, IdentityOwner> owners;
			owners.reserve(scene.GetEntityCount() * 2);
			const std::string sourceLabel = source.empty() ? std::string("scene data") : std::string(source);
			const auto registerIdentity = [&](uint64_t id, EntityHandle entity, const char* domain) {
				if (id == 0) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "{} contains a zero {}", sourceLabel, domain);
					return false;
				}
				const auto [it, inserted] = owners.emplace(id, IdentityOwner{ entity, domain });
				if (inserted) return true;
				FNK_CORE_ERROR_TAG("SceneSerializer", "{} reuses entity identity {} across {} and {}",
					sourceLabel, id, it->second.Domain, domain);
				return false;
			};

			for (EntityHandle entity : scene.GetRegistry().view<EntityMetaDataComponent>()) {
				const EntityMetaData& metadata = scene.GetRegistry().get<EntityMetaDataComponent>(entity).MetaData;
				if (!registerIdentity(metadata.RuntimeID, entity, "RuntimeID")) return false;
				uint64_t persistentId = metadata.RuntimeID;
				if (metadata.Origin == EntityOrigin::Scene) {
					persistentId = static_cast<uint64_t>(metadata.SceneGUID);
					if (!registerIdentity(persistentId, entity, "SceneGUID")) return false;
				}
				if (!scene.HasComponent<UUIDComponent>(entity)
					|| static_cast<uint64_t>(scene.GetComponent<UUIDComponent>(entity).Id) != persistentId) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "{} contains inconsistent entity identity metadata", sourceLabel);
					return false;
				}
			}
			return true;
		}
	}

	Json::IncrementalObjectReader::Result SceneFileReader::ReadBatch(const std::string& path, std::string& error) {
		using Result = Json::IncrementalObjectReader::Result;
		if (!Reader && !Stream) {
			Stamp = FileStamp::Read(path);
			if (!Stamp.Exists) {
				error = "Scene file not found: " + path;
				return Result::Failed;
			}
			// Compare against the same snapshot that the watcher remembers.
			KnownFileStamps::RecordSnapshot(path, Stamp);
		}
		const auto result = ReadObjectBatch(path, error);
		if (result == Result::Complete && !ValidateSceneRoot(Reader->Root, path, true)) {
			error = "Invalid scene data: " + path;
			return Result::Failed;
		}
		return result;
	}

	Json::IncrementalObjectReader::Result SceneFileReader::ReadObjectBatch(const std::string& path, std::string& error) {
		using Result = Json::IncrementalObjectReader::Result;
		constexpr size_t chunk = 256 * 1024;
		if (!Reader && !Stream) {
			if (Stamp.Size > chunk && !AssetBundle::ContainsMounted(Path::FromUtf8(path))) {
				if (Stamp.Size > Bytes.max_size()) {
					error = "Scene file too large: " + path;
					return Result::Failed;
				}
				Stream = std::make_unique<std::ifstream>(Path::FromUtf8(path), std::ios::binary);
				Bytes.reserve(static_cast<size_t>(Stamp.Size));
			}
			else Bytes = File::ReadAllBytes(path);
		}
		if (Stream) {
			const size_t offset = Bytes.size();
			const size_t count = std::min(chunk, static_cast<size_t>(Stamp.Size) - offset);
			Bytes.resize(offset + count);
			if (!Stream->read(reinterpret_cast<char*>(Bytes.data() + offset), count)) {
				error = "Failed to read scene file: " + path;
				return Result::Failed;
			}
			if (Bytes.size() < Stamp.Size) return Result::Pending;
			Stream.reset();
			if (FileStamp::Read(path) != Stamp) {
				error = "Scene changed while reading: " + path;
				return Result::Failed;
			}
		}
		if (!Reader) {
			if (Bytes.empty()) {
				error = "File is empty";
				return Result::Failed;
			}
			Reader = SceneSerializerStorage::ReadObjectIncrementally(Bytes);
		}
		return Reader->ReadBatch(error);
	}

	bool SceneSerializer::PrepareFile(const std::string& path, Json::Value& outRoot, std::string* outError) {
		if (outError) outError->clear();
		try {
			if (!File::Exists(path)) {
				if (outError) *outError = "Scene file not found: " + path;
				return false;
			}

			// Capture before reading so an edit during preparation is still reported as external.
			KnownFileStamps::Record(path);
			Value root;
			if (!SceneSerializerStorage::ReadRootFromFile(path, root, outError)) return false;
			if (!ValidateSceneRoot(root, path, true)) {
				if (outError) *outError = "Invalid scene data: " + path;
				return false;
			}
			outRoot = std::move(root);
			return true;
		}
		catch (const std::exception& exception) {
			if (outError) *outError = exception.what();
			return false;
		}
		catch (...) {
			if (outError) *outError = "Scene preparation failed with an unknown exception";
			return false;
		}
	}

	bool SceneSerializer::LoadFromFile(Scene& scene, const std::string& path) {
		FUNKE_PROFILE_SCOPE("SceneSerializer::LoadFromFile");
		try {
			if (!File::Exists(path)) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Scene file not found: {}", path);
				return false;
			}

			// Before the read: an edit landing mid-read must still show up as a change afterwards.
			KnownFileStamps::Record(path);
			std::vector<std::uint8_t> bytes;
			{
				FUNKE_PROFILE_SCOPE("SceneSerializer::ReadFileBytes");
				bytes = File::ReadAllBytes(path);
			}
			if (bytes.empty()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Failed to read scene (empty file): {}", path);
				return false;
			}

			// Binary scenes stream entities one at a time (no whole-file DOM); JSON keeps the
			// plain parse-then-walk path.
			if (SceneSerializerStorage::IsBinaryData(bytes)) {
				return DeserializeSceneStreamingBinary(scene, bytes, path);
			}

			Value root;
			{
				FUNKE_PROFILE_SCOPE("SceneSerializer::ParseJson");
				std::string parseError;
				const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
				if (!Json::TryParse(text, root, &parseError) || !root.IsObject()) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Failed to parse scene {}: {}", path, parseError);
					return false;
				}
			}

#if FUNKE_WITH_RENDER
			// Decode the scene's textures on job workers while entities deserialize; serial .meta reads and PNG
			// decodes on this thread were most of a texture-heavy scene's load time.
			struct PrefetchScope {
				~PrefetchScope() { TextureManager::ClearPrefetched(); }
			} prefetchScope;
			{
				FUNKE_PROFILE_SCOPE("SceneSerializer::PrefetchTextures");
				std::vector<uint64_t> ids;
				SceneAssetReferences::CollectAssetIdCandidates(root, ids);
				TextureManager::PrefetchByUUID(ids);
			}
#endif
			return DeserializeScene(scene, root, path);
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Load failed: {}", exception.what());
			return false;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Load failed with an unknown exception");
			return false;
		}
	}

	bool SceneSerializer::ProcessSceneHeader(
		Scene& scene,
		const Json::Value& header,
		std::string_view source,
		bool& restartLifecycle) {
		const std::string sourcePath(source);
		const std::string serializedName = GetStringMember(header, "name");
		if (!scene.BeginContentReplacement(restartLifecycle)) {
			return false;
		}
		// Prefer the serialized name when present â€” file-stem fallback is only for
		// legacy scenes that never wrote a "name" field. Previously the file stem
		// always won, making the serialized "name" a write-only field.
		if (!serializedName.empty()) {
			scene.SetName(serializedName);
		}
		else if (!sourcePath.empty()) {
			scene.SetName(Path::ToUtf8(Path::FromUtf8(sourcePath).stem()));
		}

		const uint64_t sceneId = GetUInt64Member(header, "sceneId", 0);
		if (sceneId != 0) {
			scene.SetSceneId(UUID(sceneId));
		}

		if (const Value* systemsValue = GetArrayMember(header, "systems")) {
			for (const Value& systemValue : systemsValue->GetArray()) {
				// Two accepted shapes for forward / backward compatibility:
				//   1. "MySceneSystem"                                        (legacy / no overrides)
				//   2. {"className": "MySceneSystem", "enabled": false,
				//      "fields": { ... }}                                    (with authored state)
				std::string className;
				bool enabled = true;
				const Value* fieldsValue = nullptr;

				if (systemValue.IsString()) {
					className = systemValue.AsStringOr();
				}
				else if (systemValue.IsObject()) {
					if (const Value* nameNode = systemValue.FindMember("className")) {
						className = nameNode->AsStringOr();
					}
					if (const Value* enabledNode = systemValue.FindMember("enabled")) {
						enabled = enabledNode->AsBoolOr(true);
					}
					fieldsValue = systemValue.FindMember("fields");
				}

				if (className.empty()) continue;
				scene.AddSceneSystem(className);
				scene.SetSceneSystemEnabled(className, enabled);

				if (fieldsValue && fieldsValue->IsObject()) {
					for (const auto& [fieldName, fieldValueNode] : fieldsValue->GetObject()) {
						scene.SetSceneSystemFieldValue(className, fieldName, fieldValueNode.AsStringOr());
					}
				}
			}
		}

		return true;
	}

	bool SceneSerializer::ProcessLoadedEntity(Scene& scene, const Json::Value& entityValue, SceneLoadState& state) {
		if (!entityValue.IsObject()) {
			return false;
		}
		EntityHandle handle = DeserializeEntity(scene, entityValue);
		if (handle == entt::null) return false;

		// Accepts string or numeric ids like "uuid" does; malformed ids read as 0 and the entity becomes a root.
		const uint64_t parentUuid = GetUInt64Member(entityValue, "parentUuid", 0);
		if (parentUuid != 0) state.pendingParents.emplace_back(handle, parentUuid);

		const int childIdx = GetIntMember(entityValue, "childIndex", -1);
		if (childIdx >= 0) {
			state.childIndexByEntity[static_cast<uint32_t>(handle)] = childIdx;
		}
		return true;
	}

	bool SceneSerializer::ProcessLoadedEntityBatch(Scene& scene, const Value& value,
		SceneLoadState& state, bool& complete, double budgetMs) {
		complete = false;
		if (!state.prefab) {
			if (EntityOriginFromString(GetStringMember(value, "Origin", "Scene")) != EntityOrigin::Prefab) {
				LoadingScope timing("Scene.Entity", budgetMs);
				complete = true;
				return ProcessLoadedEntity(scene, value, state);
			}
			LoadingScope timing("Scene.PrefabPrepare", budgetMs);
			const uint64_t guid = ResolvePrefabGuid(value);
			if (!guid) return false;
			const uint64_t instance = GetUInt64Member(value, "uuid", 0);
			EntityHandle existing = entt::null;
			if (instance && scene.TryResolveEntityRef(instance, existing)) return false;
			PrefabDefinition definition;
			if (!LoadPrefabDefinition(scene, guid, definition)) {
				complete = true; // Existing missing-prefab placeholder preserves authored data.
				return ProcessLoadedEntity(scene, value, state);
			}
			if (!ApplyEntityOverrides(definition, value)
				|| !ValidateEntityTreeSourceIds(definition.Entities, EntityOrigin::Prefab, true)) return false;
			state.prefab = std::make_shared<ScenePrefabLoadState>();
			auto& load = *state.prefab;
			load.Entities = std::move(definition.Entities);
            state.additionalEntities += load.Entities.empty() ? 0 : load.Entities.size() - 1;
			load.Guid = guid;
			load.InstanceId = instance;
			load.FixupStart = scene.GetPendingEntityRefFixupCount();
			return !load.Entities.empty();
		}
		auto& load = *state.prefab;
		// A remap scope never survives a pump. The stored remaps are installed only for final fixups.
		Scene::EntityRefRemapScope remap(scene);
		if (load.Next < load.Entities.size()) {
			LoadingScope timing("Scene.PrefabEntity", budgetMs);
			const auto& source = load.Entities[load.Next++];
			Value entity = source;
			RemovePrefabRuntimeIdentityMembers(entity);
			const auto handle = DeserializeFullEntity(scene, entity, EntityOrigin::Prefab, load.Guid);
			if (handle == entt::null) return false;
			if (load.Root == entt::null) load.Root = handle;
			const uint64_t sourceId = GetPrefabSourceId(source);
			if (sourceId && !load.BySource.emplace(sourceId, handle).second) return false;
			uint64_t refId = GetUInt64Member(source, "sourceUuid", 0);
			if (!refId) refId = GetUInt64Member(source, "uuid", 0);
			if (refId) load.Remaps.emplace_back(refId, handle);
			const uint64_t parent = GetUInt64Member(source, "parentUuid", 0);
			if (parent) load.Parents.emplace_back(handle, parent);
			const auto authoredId = GetUInt64Member(source, "SourceEntityId", 0);
			if (authoredId && scene.HasComponent<PrefabInstanceComponent>(handle))
				scene.GetComponent<PrefabInstanceComponent>(handle).SourceEntityId = authoredId;
			ReadNestedPrefabLink(scene, handle, source);
			return true;
		}
		if (load.NextParent < load.Parents.size()) {
			LoadingScope timing("Scene.PrefabParent", budgetMs);
			const auto [child, parentId] = load.Parents[load.NextParent++];
			const auto parent = load.BySource.find(parentId);
			if (parent == load.BySource.end()) return false;
			scene.GetEntity(child).SetParent(scene.GetEntity(parent->second));
			return true;
		}
		LoadingScope timing("Scene.PrefabFixups", budgetMs, load.Entities.size());
		for (const auto& [sourceId, handle] : load.Remaps)
			scene.RegisterEntityRefRemap(sourceId, scene.GetEntityPersistentID(handle));
		if (load.InstanceId) {
			if (!scene.SetEntityPersistentID(load.Root, load.InstanceId)) return false;
			scene.RegisterEntityRefRemap(GetUInt64Member(load.Entities.front(), "uuid", 0), load.InstanceId);
		}
		PinPrefabInstanceChildIds(scene, load.Root);
		scene.RunPendingEntityRefFixupsFrom(load.FixupStart);
		const uint64_t parent = GetUInt64Member(value, "parentUuid", 0);
		if (parent) state.pendingParents.emplace_back(load.Root, parent);
		const int childIndex = GetIntMember(value, "childIndex", -1);
		if (childIndex >= 0) state.childIndexByEntity[static_cast<uint32_t>(load.Root)] = childIndex;
		state.prefab.reset();
		complete = true;
		return true;
	}

	void SceneSerializer::FinalizeSceneLoad(Scene& scene, const SceneLoadState& state, bool restartLifecycle) {
		// Pass 2 wires parentUuid links; pass 3 re-sorts children by authored childIndex.
		const auto& pendingParents = state.pendingParents;
		const auto& childIndexByEntity = state.childIndexByEntity;
		if (!pendingParents.empty()) {
			std::unordered_map<uint64_t, EntityHandle> byUuid;
			byUuid.reserve(pendingParents.size() * 2);
			for (auto e : scene.GetRegistry().view<UUIDComponent>()) {
				const uint64_t uuid = static_cast<uint64_t>(scene.GetRegistry().get<UUIDComponent>(e).Id);
				byUuid[uuid] = e;
			}
			std::unordered_set<uint32_t> parentsTouched;
			parentsTouched.reserve(pendingParents.size());
			for (const auto& [childHandle, parentUuid] : pendingParents) {
				auto it = byUuid.find(parentUuid);
				if (it == byUuid.end() || !scene.IsValid(it->second) || !scene.IsValid(childHandle)) continue;
				Entity child = scene.GetEntity(childHandle);
				Entity parent = scene.GetEntity(it->second);
				child.SetParent(parent);
				parentsTouched.insert(static_cast<uint32_t>(it->second));
			}

			auto& registry = scene.GetRegistry();
			for (uint32_t parentRaw : parentsTouched) {
				EntityHandle parentEntity = static_cast<EntityHandle>(parentRaw);
				if (!registry.valid(parentEntity)) continue;
				if (!registry.all_of<HierarchyComponent>(parentEntity)) continue;
				auto& hc = registry.get<HierarchyComponent>(parentEntity);
				if (hc.Children.size() < 2) continue;

				bool anyAuthored = false;
				for (EntityHandle child : hc.Children) {
					if (childIndexByEntity.find(static_cast<uint32_t>(child)) != childIndexByEntity.end()) {
						anyAuthored = true;
						break;
					}
				}
				if (!anyAuthored) continue;

				std::stable_sort(hc.Children.begin(), hc.Children.end(),
					[&](EntityHandle a, EntityHandle b) {
						auto ia = childIndexByEntity.find(static_cast<uint32_t>(a));
						auto ib = childIndexByEntity.find(static_cast<uint32_t>(b));
						const int va = (ia != childIndexByEntity.end()) ? ia->second : std::numeric_limits<int>::max();
						const int vb = (ib != childIndexByEntity.end()) ? ib->second : std::numeric_limits<int>::max();
						return va < vb;
					});
			}
		}

		scene.RunPendingEntityRefFixups();

		scene.ClearDirty();
		scene.EndContentReplacement(restartLifecycle);
	}

	bool SceneSerializer::CommitStagedScene(Scene& scene, Scene& stagedScene, std::string_view source) {
		if (scene.IsLoaded() && !scene.IsLifecycleSuspended()) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Loaded scene replacement requires an owner-level staged swap");
			return false;
		}
		Json::Value previousState;
		Json::Value canonicalPreviousState;
		Json::Value nextState;
		try {
			previousState = SerializeScene(scene);
			nextState = SerializeScene(stagedScene);
			SceneLoadStage previousStage(scene);
			if (!DeserializeSceneInPlace(previousStage.Get(), previousState, {}, false)
				|| !ValidateStagedEntityIdentities(previousStage.Get(), {})) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Current scene cannot be staged for a safe transaction");
				return false;
			}
			canonicalPreviousState = SerializeScene(previousStage.Get());
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Could not snapshot scene transaction: {}", exception.what());
			return false;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Could not snapshot scene transaction due to an unknown exception");
			return false;
		}

		const bool wasLoaded = scene.IsLoaded();
		const bool wasLifecycleSuspended = scene.IsLifecycleSuspended();
		const bool wasDirty = scene.IsDirty();
		const bool wasUiDirty = scene.IsUIDirty();
		const std::string previousName = scene.GetName();
		const UUID previousSceneId = scene.GetSceneId();
		auto restorePreviousState = [&]() {
			bool restored = false;
			try {
				restored = DeserializeSceneInPlace(scene, canonicalPreviousState, {}, false)
					&& ValidateStagedEntityIdentities(scene, {});
			}
			catch (const std::exception& exception) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Scene transaction rollback failed: {}", exception.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Scene transaction rollback failed with an unknown exception");
			}
			scene.m_IsLoaded = wasLoaded;
			scene.m_LifecycleSuspended = wasLifecycleSuspended;
			try {
				scene.SetName(previousName);
			}
			catch (...) {
				restored = false;
			}
			scene.SetSceneId(previousSceneId);
			scene.m_Dirty = wasDirty;
			scene.m_UIDirty = wasUiDirty;
			return restored;
		};

		try {
			if (DeserializeSceneInPlace(scene, nextState, source, true)
				&& ValidateStagedEntityIdentities(scene, source)) {
				return true;
			}
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Scene transaction commit failed: {}", exception.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Scene transaction commit failed with an unknown exception");
		}

		if (!restorePreviousState()) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Scene transaction could not restore its previous state");
		}
		return false;
	}

	template <typename Load>
	bool SceneSerializer::DeserializeNewScene(Scene& scene, Load&& load, std::string_view source) {
		const Json::Value previousState = SerializeScene(scene);
		const std::string previousName = scene.GetName();
		const UUID previousSceneId = scene.GetSceneId();
		const bool wasDirty = scene.m_Dirty;
		const bool wasUiDirty = scene.m_UIDirty;
		struct FlagRestoration {
			bool& Detached;
			bool& Suppressed;
			bool WasDetached;
			bool WasSuppressed;
			void Restore() { Detached = WasDetached; Suppressed = WasSuppressed; }
			~FlagRestoration() { Restore(); }
		} flags{ scene.m_IsDetached, scene.m_SuppressEntityDestructionCallbacks,
			scene.m_IsDetached, scene.m_SuppressEntityDestructionCallbacks };

		// Keep runtime hooks inert until the unpublished scene passes validation.
		s_NewSceneRollbackFailure = &scene;
		scene.m_IsDetached = true;
		scene.m_SuppressEntityDestructionCallbacks = true;
		try {
			if (load() && ValidateStagedEntityIdentities(scene, source)) {
				flags.Restore();
				if (!scene.IsLifecycleSuspended()) scene.InitializeRuntimeComponentState();
				if (ValidateStagedEntityIdentities(scene, source)) {
					scene.ClearDirty();
					FNK_CORE_INFO_TAG("SceneSerializer", "Loaded scene: {}", scene.GetName());
					s_NewSceneRollbackFailure = nullptr;
					return true;
				}
			}
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "New scene load failed: {}", exception.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "New scene load failed with an unknown exception");
		}

		// A load callback may recover from failure and continue with an empty scene.
		try {
			const bool restored = DeserializeSceneInPlace(scene, previousState, {}, false);
			if (!restored) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "New scene load could not restore its empty state");
			}
			scene.SetName(previousName);
			scene.SetSceneId(previousSceneId);
			scene.m_Dirty = wasDirty;
			scene.m_UIDirty = wasUiDirty;
			if (restored) s_NewSceneRollbackFailure = nullptr;
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "New scene load rollback failed: {}", exception.what());
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "New scene load rollback failed with an unknown exception");
		}
		return false;
	}

	bool SceneSerializer::DeserializeScene(Scene& scene, const Json::Value& root, std::string_view source) {
		if (scene.IsLoaded() && !scene.IsLifecycleSuspended()) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Loaded scene replacement requires an owner-level staged swap");
			return false;
		}
		if (!ValidateSceneRoot(root, source, true)) return false;
#if FUNKE_WITH_RENDER
		SceneTextureBatch textures;
#endif
		try {
			if (s_NewSceneLoadTarget == &scene && s_NewSceneRollbackFailure != &scene
				&& !scene.IsLoaded() && scene.GetEntityCount() == 0) {
				return DeserializeNewScene(scene, [&]() {
					return DeserializeSceneInPlace(scene, root, source, false);
				}, source);
			}
			SceneLoadStage stagedScene(scene);
			if (!DeserializeSceneInPlace(stagedScene.Get(), root, source, false)) return false;
			if (!ValidateStagedEntityIdentities(stagedScene.Get(), source)) return false;
			return CommitStagedScene(scene, stagedScene.Get(), source);
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Scene validation failed: {}", exception.what());
			return false;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Scene validation failed with an unknown exception");
			return false;
		}
	}

	bool SceneSerializer::DeserializeSceneBatch(Scene& scene, const Value& root, std::string_view source,
		SceneLoadState& state, double budgetMs, size_t maxEntities) {
		LoadingScope timing("Scene.Materialize", budgetMs);
		AssetRecoverySlice recovery(state.recoveryScan);
		PrefabReadScope prefabReads;
		if (scene.IsLoaded() || !scene.IsLifecycleSuspended()) return false;
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(budgetMs);
		if (!state.started) {
			LoadingScope header("Scene.Header", budgetMs);
			if (!ValidateSceneRoot(root, source, true)) return false;
			bool restartLifecycle = false;
			if (!ProcessSceneHeader(scene, root, source, restartLifecycle)) return false;
			state.started = true;
            if (std::chrono::steady_clock::now() >= deadline) return true;
		}
		const auto& entities = root.FindMember("entities")->GetArray();
		size_t processed = 0;
		while (state.nextEntity < entities.size()) {
			const auto beforeCount = scene.GetEntityCount();
            bool complete = false;
			if (!ProcessLoadedEntityBatch(scene, entities[state.nextEntity], state, complete, budgetMs)) return false;
			state.materializedEntities += scene.GetEntityCount() - beforeCount;
            if (complete) ++state.nextEntity;
			if (++processed >= maxEntities || std::chrono::steady_clock::now() >= deadline) return true;
		}
		LoadingScope finalize("Scene.Finalize", budgetMs);
		FinalizeSceneLoad(scene, state, false);
		state.complete = ValidateStagedEntityIdentities(scene, source);
		return state.complete;
	}

	bool SceneSerializer::DeserializeSceneInPlace(
		Scene& scene,
		const Json::Value& root,
		std::string_view source,
		bool logSuccess) {
		ScriptHosts::RegisterNativeStructs();
		FUNKE_PROFILE_SCOPE("SceneSerializer::DeserializeScene");
		PrefabReadScope prefabReads;
		if (!ValidateSceneRoot(root, source, true)) return false;

		bool restartLifecycle = false;
		if (!ProcessSceneHeader(scene, root, source, restartLifecycle)) return false;

		// Two-pass load: pass 1 creates all entities, passes 2-3 (in FinalizeSceneLoad) wire parents / child order.
		SceneLoadState state;
		bool entitiesComplete = true;
		if (const Value* entitiesValue = GetArrayMember(root, "entities")) {
			FUNKE_PROFILE_SCOPE("SceneSerializer::DeserializeEntities");
			// Pre-size storages and identity maps to the known entity count so the create loop
			// doesn't repeatedly rehash the GUID/runtime maps or grow the hot component pools.
			const std::size_t entityCount = entitiesValue->GetArray().size();
			scene.ReserveForLoad<
				EntityMetaDataComponent,
				UUIDComponent,
#if FUNKE_WITH_2D
				Transform2DComponent,
#endif
				NameComponent>(entityCount);
			state.pendingParents.reserve(entityCount);
			state.childIndexByEntity.reserve(entityCount);
			for (const Value& entityValue : entitiesValue->GetArray()) {
				entitiesComplete = ProcessLoadedEntity(scene, entityValue, state) && entitiesComplete;
			}
		}
		else {
			if (!source.empty()) {
				FNK_CORE_WARN_TAG("SceneSerializer", "No entities array in scene file: {}", std::string(source));
			}
			else {
				FNK_CORE_WARN_TAG("SceneSerializer", "No entities array in scene data");
			}
		}

		FinalizeSceneLoad(scene, state, restartLifecycle);
		if (entitiesComplete && logSuccess) {
			FNK_CORE_INFO_TAG("SceneSerializer", "Loaded scene: {}", scene.GetName());
		}
		return entitiesComplete;
	}

	bool SceneSerializer::DeserializeSceneStreamingBinary(
		Scene& scene,
		const std::vector<std::uint8_t>& bytes,
		std::string_view source) {
		if (scene.IsLoaded() && !scene.IsLifecycleSuspended()) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Loaded scene replacement requires an owner-level staged swap");
			return false;
		}
		try {
			if (s_NewSceneLoadTarget == &scene && s_NewSceneRollbackFailure != &scene
				&& !scene.IsLoaded() && scene.GetEntityCount() == 0) {
				return DeserializeNewScene(scene, [&]() {
					return DeserializeSceneStreamingBinaryInPlace(scene, bytes, source);
				}, source);
			}
			SceneLoadStage stagedScene(scene);
			if (!DeserializeSceneStreamingBinaryInPlace(stagedScene.Get(), bytes, source)) return false;
			if (!ValidateStagedEntityIdentities(stagedScene.Get(), source)) return false;
			return CommitStagedScene(scene, stagedScene.Get(), source);
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Binary scene validation failed: {}", exception.what());
			return false;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Binary scene validation failed with an unknown exception");
			return false;
		}
	}

	bool SceneSerializer::DeserializeSceneStreamingBinaryInPlace(
		Scene& scene,
		const std::vector<std::uint8_t>& bytes,
		std::string_view source) {
		ScriptHosts::RegisterNativeStructs();
		FUNKE_PROFILE_SCOPE("SceneSerializer::DeserializeSceneStreamingBinary");
		PrefabReadScope prefabReads;

		Value header;
		SceneSerializerStorage::BinarySceneEntityCursor cursor;
		std::string decodeError;
		{
			FUNKE_PROFILE_SCOPE("SceneSerializer::BeginBinaryScene");
			if (!SceneSerializerStorage::BeginBinaryScene(bytes, header, cursor, &decodeError) || !header.IsObject()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Failed to decode binary scene {}: {}",
					std::string(source), decodeError);
				return false;
			}
		}
		if (!ValidateSceneRoot(header, source, false)) return false;
		if (!cursor.bytes) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Binary scene {} is missing its entities array", std::string(source));
			return false;
		}

		bool restartLifecycle = false;
		if (!ProcessSceneHeader(scene, header, source, restartLifecycle)) return false;

		SceneLoadState state;
		bool streamComplete = true;
		if (cursor.remaining > 0) {
			FUNKE_PROFILE_SCOPE("SceneSerializer::DeserializeEntities");
			const std::size_t entityCount = cursor.remaining;
			scene.ReserveForLoad<
				EntityMetaDataComponent,
				UUIDComponent,
#if FUNKE_WITH_2D
				Transform2DComponent,
#endif
				NameComponent>(entityCount);
			state.pendingParents.reserve(entityCount);
			state.childIndexByEntity.reserve(entityCount);

			// Only one entity subtree is materialized at a time — that is the win over the
			// whole-file DOM: not 300k fat Json::Value subtrees alive (and cache-cold) at once.
			Value entityValue;
			std::string entityError;
			while (SceneSerializerStorage::ReadNextBinaryEntity(cursor, entityValue, &entityError)) {
				streamComplete = ProcessLoadedEntity(scene, entityValue, state) && streamComplete;
			}
			if (!entityError.empty()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Binary scene {} entity stream aborted: {}",
					std::string(source), entityError);
				streamComplete = false;
			}
		}
		else {
			FNK_CORE_WARN_TAG("SceneSerializer", "No entities in scene file: {}", std::string(source));
		}

		FinalizeSceneLoad(scene, state, restartLifecycle);
		return streamComplete;
	}
} // namespace Funke

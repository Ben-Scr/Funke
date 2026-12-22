#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Serialization/File.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Scene/Entity.hpp"
#include "Core/Application.hpp"
#include "Serialization/PrefabTemplateCache.hpp"
#include "Serialization/EntityReferenceSerialization.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <span>
#include <string_view>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	using namespace SceneSerializerShared;
	using namespace SceneSerializerInternal;
	using Detail::BuildOverridePatch;
	// Prefab-instance children aren't written to the scene file, so their ids must be reproducible from
	// (instance root id, source entity id); random ids broke parentUuid links and entity refs on reload.
	using Detail::DerivePrefabChildPersistentId;
	using Detail::RemoveEntityIdentityMembers;
	using Detail::RemoveObjectMember;
	using Detail::RemovePrefabRuntimeIdentityMembers;

	namespace {
		class PrefabRefreshRollbackGuard {
		public:
			PrefabRefreshRollbackGuard(Scene& scene, EntityHandle existing, EntityHandle replacement,
				uint64_t preservedId, std::size_t fixupStart, bool wasDirty, bool wasUiDirty)
				: m_Scene(&scene), m_Existing(existing), m_Replacement(replacement),
				m_PreservedId(preservedId), m_FixupStart(fixupStart),
				m_WasDirty(wasDirty), m_WasUiDirty(wasUiDirty) {}
			~PrefabRefreshRollbackGuard() noexcept {
				if (m_Committed || !m_Scene) return;
				try { m_Scene->DiscardPendingEntityRefFixupsFrom(m_FixupStart); }
				catch (...) {}
				if (m_Scene->IsValid(m_Replacement)) {
					try {
						if (m_IdentityTransferred && m_Scene->HasComponent<UUIDComponent>(m_Replacement)) {
							m_Scene->GetComponent<UUIDComponent>(m_Replacement).Id = UUID(0);
						}
						m_Scene->DestroyEntity(m_Replacement);
					}
					catch (...) {}
				}
				if (m_IdentityTransferred && m_PreservedId != 0 && m_Scene->IsValid(m_Existing)) {
					try { m_Scene->SetEntityPersistentID(m_Existing, m_PreservedId); }
					catch (...) {}
				}
				if (m_WasDirty) m_Scene->MarkDirty(); else m_Scene->ClearDirty();
				if (m_WasUiDirty) m_Scene->MarkUIDirty(); else m_Scene->ClearUIDirty();
			}
			PrefabRefreshRollbackGuard(const PrefabRefreshRollbackGuard&) = delete;
			PrefabRefreshRollbackGuard& operator=(const PrefabRefreshRollbackGuard&) = delete;
			void MarkIdentityTransferred() { m_IdentityTransferred = true; }
			void Commit() { m_Committed = true; }
		private:
			Scene* m_Scene = nullptr;
			EntityHandle m_Existing = entt::null;
			EntityHandle m_Replacement = entt::null;
			uint64_t m_PreservedId = 0;
			std::size_t m_FixupStart = 0;
			bool m_WasDirty = false;
			bool m_WasUiDirty = false;
			bool m_IdentityTransferred = false;
			bool m_Committed = false;
		};

		void RemoveEntityComparisonIdentityMembers(Value& value) {
			RemoveEntityIdentityMembers(value);
			RemoveObjectMember(value, "parentUuid");
		}

		uint64_t GetPrefabInstanceSourceId(Scene& scene, EntityHandle entity) {
			auto& registry = scene.GetRegistry();
			if (registry.all_of<PrefabInstanceComponent>(entity)) {
				const auto& instance = registry.get<PrefabInstanceComponent>(entity);
				if (instance.SourceEntityId != 0) {
					return instance.SourceEntityId;
				}
			}
			if (registry.all_of<UUIDComponent>(entity)) {
				return static_cast<uint64_t>(registry.get<UUIDComponent>(entity).Id);
			}
			return 0;
		}

		EntityHandle GetSamePrefabParent(Scene& scene, EntityHandle entity, uint64_t prefabGuid) {
			auto& registry = scene.GetRegistry();
			const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
			if (!hierarchy) return entt::null;
			const EntityHandle parent = hierarchy->Parent;
			if (parent == entt::null || !registry.valid(parent)) return entt::null;
			if (scene.GetEntityOrigin(parent) != EntityOrigin::Prefab
				|| static_cast<uint64_t>(scene.GetPrefabGUID(parent)) != prefabGuid) {
				return entt::null;
			}
			return parent;
		}

		uint64_t GetPrefabSourceIdOrZero(Scene& scene, EntityHandle entity) {
			const auto* instance = scene.GetRegistry().try_get<PrefabInstanceComponent>(entity);
			return instance ? instance->SourceEntityId : 0;
		}

		constexpr int k_MaxPrefabAncestors = 1024;

		EntityHandle TopPrefabAncestor(Scene& scene, EntityHandle entity, uint64_t prefabGuid, bool& atTop) {
			for (int i = 0; i < k_MaxPrefabAncestors; ++i) {
				const EntityHandle parent = GetSamePrefabParent(scene, entity, prefabGuid);
				if (parent == entt::null) {
					atTop = true;
					break;
				}
				entity = parent;
			}
			return entity;
		}

		std::vector<EntityHandle> CollectPrefabInstanceSubtree(Scene& scene, EntityHandle root, uint64_t prefabGuid) {
			std::vector<EntityHandle> entities;
			auto& registry = scene.GetRegistry();
			std::unordered_set<uint32_t> visited;

			std::function<void(EntityHandle)> visit = [&](EntityHandle entity) {
				if (entity == entt::null || !registry.valid(entity)) {
					return;
				}

				const uint32_t key = static_cast<uint32_t>(entity);
				if (!visited.insert(key).second) {
					return;
				}

				if (entity != root
					&& (scene.GetEntityOrigin(entity) != EntityOrigin::Prefab
						|| static_cast<uint64_t>(scene.GetPrefabGUID(entity)) != prefabGuid
						|| SceneSerializer::IsPrefabInstanceRoot(scene, entity))) {
					return;
				}

				entities.push_back(entity);
				if (!registry.all_of<HierarchyComponent>(entity)) {
					return;
				}

				const auto children = registry.get<HierarchyComponent>(entity).Children;
				for (EntityHandle child : children) {
					visit(child);
				}
			};

			visit(root);
			return entities;
		}

		Value SerializePrefabComparableEntity(
			Scene& scene,
			EntityHandle entity,
			const std::unordered_map<uint32_t, uint64_t>& sourceIds) {
			Value entityValue = Detail::SerializeEntity(scene, entity);
			RemovePrefabRuntimeIdentityMembers(entityValue);
			// SerializeEntity already stamped live uuid/parentUuid; drop them so the
			// source-id re-stamp below inserts cleanly instead of tripping AddMember's
			// duplicate-key overwrite trace (this runs every frame in the inspector diff).
			RemoveObjectMember(entityValue, "uuid");
			RemoveObjectMember(entityValue, "parentUuid");

			const auto sourceIt = sourceIds.find(static_cast<uint32_t>(entity));
			const uint64_t sourceId = sourceIt != sourceIds.end() ? sourceIt->second : 0;
			if (sourceId != 0) {
				entityValue.AddMember("uuid", Value(std::to_string(sourceId)));
			}

			auto& registry = scene.GetRegistry();
			EntityHandle parent = entt::null;
			if (registry.all_of<HierarchyComponent>(entity)) {
				parent = registry.get<HierarchyComponent>(entity).Parent;
			}

			const auto parentIt = sourceIds.find(static_cast<uint32_t>(parent));
			if (parentIt != sourceIds.end() && parentIt->second != 0) {
				entityValue.AddMember("parentUuid", Value(std::to_string(parentIt->second)));
			}
			else {
				RemoveObjectMember(entityValue, "parentUuid");
			}

			return entityValue;
		}

		// The root's placement in whatever it is instanced into; like its name it belongs to the instance.
		struct RootPlacementFields {
			std::string_view Component;
			std::span<const std::string_view> Keys;
		};
		constexpr std::string_view k_Transform2DPlacement[] = { "posX", "posY", "rotation" };
		constexpr std::string_view k_Transform3DPlacement[] = { "posX", "posY", "posZ", "rotX", "rotY", "rotZ" };
		constexpr std::string_view k_RectTransformPlacement[] = { "posX", "posY", "rotation",
			"anchorMinX", "anchorMinY", "anchorMaxX", "anchorMaxY", "fillParent", "fillWidth", "fillHeight" };
		constexpr RootPlacementFields k_RootPlacementFields[] = {
			{ "Transform2D", k_Transform2DPlacement },
			{ "Transform3D", k_Transform3DPlacement },
			{ "RectTransform2D", k_RectTransformPlacement },
		};
		constexpr std::string_view k_RootNameKey = "name";

		// Gives target's root name, and placement fields unless keepPlacement, the values (or absence) they have in source.
		void CopyRootPlacement(const Value& source, Value& target, bool keepPlacement) {
			if (!source.IsObject() || !target.IsObject()) return;
			if (const Value* name = source.FindMember(k_RootNameKey)) {
				if (Value* current = target.FindMember(k_RootNameKey)) *current = *name;
				else target.AddMember(std::string(k_RootNameKey), *name);
			}
			else RemoveObjectMember(target, k_RootNameKey);
			if (keepPlacement) return;
			for (const RootPlacementFields& fields : k_RootPlacementFields) {
				const Value* sourceComponent = source.FindMember(fields.Component);
				Value* targetComponent = target.FindMember(fields.Component);
				// A component only one side has is an added or removed component, not a placement change.
				if (!sourceComponent || !targetComponent || !sourceComponent->IsObject() || !targetComponent->IsObject()) continue;
				for (const std::string_view key : fields.Keys) {
					if (const Value* value = sourceComponent->FindMember(key)) {
						if (Value* current = targetComponent->FindMember(key)) *current = *value;
						else targetComponent->AddMember(std::string(key), *value);
					}
					else RemoveObjectMember(*targetComponent, key);
				}
			}
		}

		void RemoveRootPlacementOverrides(Value& rootOverrides) {
			if (!rootOverrides.IsObject()) return;
			auto& members = rootOverrides.GetObject();
			std::erase_if(members, [](const auto& member) { return SceneSerializer::IsPrefabRootPlacementOverride(member.first); });
		}

		void BuildPrefabInstanceOverrideSet(
			Scene& scene,
			EntityHandle root,
			const PrefabDefinition& sourceDefinition,
			Value& outRootOverrides,
			Value& outEntityOverrides,
			bool stopAfterFirst = false,
			const std::unordered_map<uint64_t, const Value*>* cachedSourceMap = nullptr,
			bool ignoreRootPlacement = false) {
			outRootOverrides = Value::MakeObject();
			outEntityOverrides = Value::MakeObject();
			if (sourceDefinition.Entities.empty()) {
				return;
			}

			const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(root));
			const std::vector<EntityHandle> instanceEntities = CollectPrefabInstanceSubtree(scene, root, prefabGuid);
			std::unordered_map<uint32_t, uint64_t> sourceIds;
			std::unordered_map<uint64_t, uint64_t> referenceIds;
			sourceIds.reserve(instanceEntities.size() + 1);
			referenceIds.reserve(instanceEntities.size() + 1);
			sourceIds[static_cast<uint32_t>(root)] = GetPrefabInstanceSourceId(scene, root);
			for (EntityHandle entity : instanceEntities) {
				const uint64_t sourceId = GetPrefabInstanceSourceId(scene, entity);
				sourceIds[static_cast<uint32_t>(entity)] = sourceId;
				referenceIds.emplace(scene.GetEntityPersistentID(entity), sourceId);
			}
			// Refs inside the instance are compared in source ids, as the prefab stores them.
			const Detail::EntityReferenceWriteScope referenceScope(referenceIds);

			Value currentRoot = SerializePrefabComparableEntity(scene, root, sourceIds);
			Value sourceRoot = sourceDefinition.Entities.front();
			RemoveEntityComparisonIdentityMembers(currentRoot);
			RemoveEntityComparisonIdentityMembers(sourceRoot);
			NormalizeLegacyColliderKeysForDiff(sourceRoot, currentRoot);
			BuildOverridePatch(sourceRoot, currentRoot, {}, outRootOverrides);
			if (ignoreRootPlacement) RemoveRootPlacementOverrides(outRootOverrides);
			if (stopAfterFirst && !outRootOverrides.GetObject().empty()) return;

			const auto localSourceMap = cachedSourceMap
				? std::unordered_map<uint64_t, const Value*>{} : BuildSourceEntityMap(sourceDefinition);
			const auto& sourceById = cachedSourceMap ? *cachedSourceMap : localSourceMap;
			for (EntityHandle entity : instanceEntities) {
				if (stopAfterFirst && entity == root) continue;
				const uint64_t sourceId = sourceIds[static_cast<uint32_t>(entity)];
				if (sourceId == 0) {
					continue;
				}

				const auto sourceIt = sourceById.find(sourceId);
				if (sourceIt == sourceById.end() || !sourceIt->second) {
					continue;
				}

				Value currentValue = SerializePrefabComparableEntity(scene, entity, sourceIds);
				Value sourceValue = *sourceIt->second;
				RemoveEntityComparisonIdentityMembers(currentValue);
				RemoveEntityComparisonIdentityMembers(sourceValue);

				Value entityOverrides = Value::MakeObject();
				NormalizeLegacyColliderKeysForDiff(sourceValue, currentValue);
				BuildOverridePatch(sourceValue, currentValue, {}, entityOverrides);
				if (!entityOverrides.GetObject().empty()) {
					outEntityOverrides.AddMember(std::to_string(sourceId), std::move(entityOverrides));
					if (stopAfterFirst) return;
				}
			}
		}

		bool LoadPrefabEntityValue(Scene& scene, uint64_t prefabGuid, Value& outEntityValue) {
			PrefabDefinition definition;
			if (!LoadPrefabDefinition(scene, prefabGuid, definition) || definition.Entities.empty()) {
				return false;
			}

			outEntityValue = definition.Entities.front();
			return true;
		}
	}

	namespace SceneSerializerInternal {
		void PinPrefabInstanceChildIds(Scene& scene, EntityHandle root) {
			if (root == entt::null || !scene.IsValid(root)) return;
			const uint64_t instanceId = scene.GetEntityPersistentID(root);
			const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(root));
			if (instanceId == 0 || prefabGuid == 0) return;

			const auto children = CollectPrefabInstanceSubtree(scene, root, prefabGuid);
			std::vector<std::pair<uint64_t, uint64_t>> changes;
			if (scene.IsEntityRefRemapActive()) changes.reserve(children.size());
			for (EntityHandle child : children) {
				if (child == root) continue;
				const uint64_t sourceId = GetPrefabSourceIdOrZero(scene, child);
				if (sourceId == 0) continue;
				const uint64_t previousId = scene.GetEntityPersistentID(child);
				const uint64_t derivedId = DerivePrefabChildPersistentId(instanceId, sourceId);
				if (previousId == derivedId) continue;
				if (scene.SetEntityPersistentID(child, derivedId) && scene.IsEntityRefRemapActive()) {
					changes.emplace_back(previousId, derivedId);
				}
			}
			scene.RetargetEntityRefRemaps(changes);
		}
	}

	EntityHandle SceneSerializer::DeserializePrefabInstance(Scene& scene, const Json::Value& entityValue) {
		const uint64_t prefabGuid = ResolvePrefabGuid(entityValue);
		if (prefabGuid == 0) {
			FNK_CORE_WARN_TAG("SceneSerializer", "Prefab instance missing PrefabGUID");
			return entt::null;
		}
		const uint64_t instanceUuid = GetUInt64Member(entityValue, "uuid", 0);
		if (instanceUuid != 0) {
			EntityHandle existingOwner = entt::null;
			if (scene.TryResolveEntityRef(instanceUuid, existingOwner)) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab instance identity {} is already in use", instanceUuid);
				return entt::null;
			}
		}

		PrefabDefinition definition;
		if (!LoadPrefabDefinition(scene, prefabGuid, definition)) {
			// Failing here would fail the whole scene load, leaving the user unable to open the scene to fix it.
			// Keep a placeholder that preserves the instance JSON (uuid, parent, overrides) for the next save.
			FNK_CORE_WARN_TAG("SceneSerializer",
				"Could not load prefab {}; keeping a placeholder so the scene still opens and the instance data is preserved",
				prefabGuid);
			Entity placeholder = scene.CreateEntity("Missing Prefab (" + std::to_string(prefabGuid) + ")");
			const EntityHandle handle = placeholder.GetHandle();
			scene.SetEntityMetaData(handle, EntityOrigin::Prefab, AssetGUID(prefabGuid), AssetGUID(0), instanceUuid);
			scene.GetRegistry().emplace_or_replace<UnresolvedPrefabInstanceComponent>(
				handle, UnresolvedPrefabInstanceComponent{ Json::Stringify(entityValue, false) });
			return handle;
		}

		if (!ApplyEntityOverrides(definition, entityValue)) return entt::null;

		// Retarget the template's internal entity refs (child-to-child, child-to-root) onto this instance's
		// own freshly-built entities. Drain ONLY the fixups this instance queued — scene load defers other
		// entities' refs to the same queue and resolves them in the final pass, so a full drain here would
		// resolve a sibling's forward ref before its target exists.
		const bool wasDirty = scene.IsDirty();
		const bool wasUiDirty = scene.IsUIDirty();
		const std::size_t fixupStart = scene.GetPendingEntityRefFixupCount();
		EntityHandle root = entt::null;
		{
			Scene::EntityRefRemapScope remapScope(scene);
			root = DeserializeEntityTree(scene, definition.Entities, EntityOrigin::Prefab, prefabGuid);
			if (root == entt::null) return entt::null;
			PrefabRefreshRollbackGuard rollback(scene, entt::null, root, 0,
				fixupStart, wasDirty, wasUiDirty);
			if (root != entt::null && instanceUuid != 0) {
				if (!scene.SetEntityPersistentID(root, instanceUuid)) {
					return entt::null;
				}
				const uint64_t templateRootId = GetUInt64Member(definition.Entities.front(), "uuid", 0);
				scene.RegisterEntityRefRemap(templateRootId, instanceUuid);
			}
			PinPrefabInstanceChildIds(scene, root);
			scene.RunPendingEntityRefFixupsFrom(fixupStart);
			rollback.Commit();
		}
		return root;
	}

	EntityHandle SceneSerializer::InstantiatePrefab(Scene& scene, uint64_t prefabGuid) {
		if (prefabGuid == 0 || AssetRegistry::GetKind(prefabGuid) != AssetKind::Prefab) {
			return entt::null;
		}

		PrefabReadScope prefabReads;
		PrefabTemplateCache& cache = PrefabTemplateCache::Get();
		if (const auto baked = cache.Find(prefabGuid); baked) {
			if (baked->bakeable) {
				EntityHandle root = cache.Hydrate(prefabGuid, scene);
				if (root != entt::null) {
					TrackPrefabCacheScene(scene);
					PinPrefabInstanceChildIds(scene, root);
					scene.RunPendingEntityRefFixups();
					return root;
				}
				}
		}

		PrefabDefinition definition;
		if (!LoadPrefabDefinition(scene, prefabGuid, definition)) {
			return entt::null;
		}

		const std::size_t fixupCountBefore = scene.GetPendingEntityRefFixupCount();
		std::size_t fixupCountAfter = fixupCountBefore;
		EntityHandle root = entt::null;
		{
			// Retarget the template's internal entity refs onto this instance's children. The scope must stay
			// active across the drain: ref resolution is deferred and translates through the remap at drain time.
			Scene::EntityRefRemapScope remapScope(scene);
			root = DeserializeEntityTree(scene, definition.Entities, EntityOrigin::Prefab, prefabGuid);
			fixupCountAfter = scene.GetPendingEntityRefFixupCount();
			PinPrefabInstanceChildIds(scene, root);
			scene.RunPendingEntityRefFixupsFrom(fixupCountBefore);
		}

		if (root != entt::null && cache.Find(prefabGuid) == nullptr) {
			const std::size_t fixupsAdded =
				(fixupCountAfter >= fixupCountBefore) ? (fixupCountAfter - fixupCountBefore) : 0u;
			cache.CaptureFromLive(prefabGuid, scene, root, fixupsAdded);
		}

		// Awaken the freshly spawned subtree the way scene-start does, so a prefab instantiated at
		// runtime auto-plays its PlayOnAwake particles/audio instead of waiting for a start pass that
		// already ran. Only the slow path needs this: PlayOnAwake-bearing components aren't trivially
		// copyable, so such a prefab is never bakeable and always lands here, not in cache.Hydrate().
		if (root != entt::null && Application::GetIsPlaying()) {
			scene.PlayOnAwakeSubtree(root);
		}

		return root;
	}

	bool SceneSerializer::ApplyPrefabInstanceOverrides(Scene& scene, EntityHandle entity) {
		if (entity == entt::null || !scene.IsValid(entity) || scene.GetEntityOrigin(entity) != EntityOrigin::Prefab) {
			return false;
		}

		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(entity));
		const std::string prefabPath = AssetRegistry::ResolvePath(prefabGuid);
		if (prefabGuid == 0 || prefabPath.empty()) {
			return false;
		}

		try {
			const EntityHandle root = GetPrefabInstanceRoot(scene, entity);
			if (root == entt::null) return false;
			// Staged so the root's name and scene placement stay with this instance instead of moving every other one.
			auto staged = Scene::CreateDetachedScene("##PrefabApply");
			const EntityHandle stagedRoot = DeserializeEntityFromValue(*staged, SerializePrefabSourceForApply(scene, root));
			if (stagedRoot == entt::null || !SaveEntityToFile(*staged, stagedRoot, prefabPath)) {
				return false;
			}
			// Invalidate inline to close the TOCTOU window before the FileWatcher fires.
			PrefabTemplateCache::Get().Invalidate(prefabGuid);
			AssetRegistry::MarkDirty();
			AssetRegistry::Sync();
			scene.MarkDirty();
			return true;
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "ApplyPrefabInstanceOverrides failed: {}", exception.what());
			return false;
		}
	}

	bool SceneSerializer::IsPrefabRootPlacementOverride(std::string_view overridePath) {
		if (overridePath == k_RootNameKey) return true;
		const std::size_t dot = overridePath.find('.');
		if (dot == std::string_view::npos) return false;
		const std::string_view component = overridePath.substr(0, dot);
		const std::string_view key = overridePath.substr(dot + 1);
		for (const RootPlacementFields& fields : k_RootPlacementFields) {
			if (fields.Component != component) continue;
			return std::find(fields.Keys.begin(), fields.Keys.end(), key) != fields.Keys.end();
		}
		return false;
	}

	Json::Value SceneSerializer::SerializePrefabSourceForApply(Scene& scene, EntityHandle instanceRoot, bool applyRootPlacement) {
		if (instanceRoot == entt::null || !scene.IsValid(instanceRoot)) return Value::MakeObject();
		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(instanceRoot));
		Value source = SerializePrefabSource(scene, instanceRoot, prefabGuid);
		Value previousRoot;
		if (prefabGuid == 0 || !LoadPrefabEntityValue(scene, prefabGuid, previousRoot)) return source;

		// The root is written three times: "Entity", the legacy "prefab" copy and the first "Entities" element.
		for (const char* key : { "Entity", "prefab" }) {
			if (Value* entity = source.FindMember(key)) CopyRootPlacement(previousRoot, *entity, applyRootPlacement);
		}
		if (Value* entities = source.FindMember("Entities"); entities && entities->IsArray() && !entities->GetArray().empty()) {
			CopyRootPlacement(previousRoot, entities->GetArray().front(), applyRootPlacement);
		}
		return source;
	}

	EntityHandle SceneSerializer::RevertPrefabInstanceOverride(
		Scene& scene,
		EntityHandle entity,
		const std::string& overridePath) {
		if (entity == entt::null || !scene.IsValid(entity) || scene.GetEntityOrigin(entity) != EntityOrigin::Prefab) {
			return entt::null;
		}

		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(entity));
		if (prefabGuid == 0) {
			return entt::null;
		}

		// Empty path rebuilds before destroying the live subtree so malformed sources cannot erase it.
		if (overridePath.empty()) {
			EntityHandle root = GetPrefabInstanceRoot(scene, entity);
			if (root == entt::null) {
				return entt::null;
			}

			PrefabDefinition definition;
			if (!LoadPrefabDefinition(scene, prefabGuid, definition) || definition.Entities.empty()) {
				return entt::null;
			}

			auto& registry = scene.GetRegistry();
			uint64_t preservedInstanceUuid = 0;
			if (registry.all_of<UUIDComponent>(root)) {
				preservedInstanceUuid = static_cast<uint64_t>(registry.get<UUIDComponent>(root).Id);
			}
			EntityHandle preservedParent = entt::null;
			if (registry.all_of<HierarchyComponent>(root)) {
				preservedParent = registry.get<HierarchyComponent>(root).Parent;
			}

			const bool wasDirty = scene.IsDirty();
			const bool wasUiDirty = scene.IsUIDirty();
			auto restoreDirtyState = [&]() {
				if (wasDirty) scene.MarkDirty(); else scene.ClearDirty();
				if (wasUiDirty) scene.MarkUIDirty(); else scene.ClearUIDirty();
			};
			const std::size_t fixupStart = scene.GetPendingEntityRefFixupCount();
			EntityHandle freshRoot = entt::null;
			try {
				// Rebuild resolves the template's internal refs against the fresh subtree; drain only this
				// rebuild's fixups so we don't disturb anything else still pending.
				Scene::EntityRefRemapScope remapScope(scene);
				freshRoot = DeserializeEntityTree(scene, definition.Entities, EntityOrigin::Prefab, prefabGuid);
				if (freshRoot == entt::null) {
					restoreDirtyState();
					return entt::null;
				}
				PrefabRefreshRollbackGuard rollback(scene, root, freshRoot, preservedInstanceUuid,
					fixupStart, wasDirty, wasUiDirty);
				if (preservedParent != entt::null && registry.valid(preservedParent)) {
					scene.GetEntity(freshRoot).SetParent(scene.GetEntity(preservedParent));
				}
				if (preservedInstanceUuid != 0) {
					if (!scene.SetEntityPersistentID(freshRoot, preservedInstanceUuid, root)) {
						return entt::null;
					}
					rollback.MarkIdentityTransferred();
					const uint64_t templateRootId = GetUInt64Member(definition.Entities.front(), "uuid", 0);
					scene.RegisterEntityRefRemap(templateRootId, preservedInstanceUuid);
				}
				scene.RunPendingEntityRefFixupsFrom(fixupStart);
				if (registry.all_of<UUIDComponent>(root)) {
					registry.get<UUIDComponent>(root).Id = UUID(0);
				}
				scene.DestroyEntity(root);
				rollback.Commit();
			}
			catch (const std::exception& exception) {
				restoreDirtyState();
				FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab revert build failed: {}", exception.what());
				return entt::null;
			}
			catch (...) {
				restoreDirtyState();
				FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab revert build failed with an unknown exception");
				return entt::null;
			}

			scene.MarkDirty();
			return freshRoot;
		}

		Value prefabEntityValue;
		if (!LoadPrefabEntityValue(scene, prefabGuid, prefabEntityValue)) {
			return entt::null;
		}

		Value replacementValue = SerializeEntityFull(scene, entity);
		RemoveEntityIdentityMembers(replacementValue);

		const Value* baseValue = GetOverrideValueAtPath(prefabEntityValue, overridePath);
		if (!baseValue || !ApplyOverridePath(replacementValue, overridePath, *baseValue)) {
			return entt::null;
		}

		RemoveEntityIdentityMembers(replacementValue);
		const bool wasDirty = scene.IsDirty();
		const bool wasUiDirty = scene.IsUIDirty();
		const uint64_t preservedId = scene.GetEntityPersistentID(entity);
		EntityHandle preservedParent = entt::null;
		if (scene.HasComponent<HierarchyComponent>(entity)) {
			preservedParent = scene.GetComponent<HierarchyComponent>(entity).Parent;
		}
		const std::size_t fixupStart = scene.GetPendingEntityRefFixupCount();
		EntityHandle replacement = entt::null;
		try {
			replacement = DeserializeFullEntity(scene, replacementValue, EntityOrigin::Prefab, prefabGuid);
			if (replacement == entt::null) return entt::null;
			PrefabRefreshRollbackGuard rollback(scene, entity, replacement, preservedId,
				fixupStart, wasDirty, wasUiDirty);
			if (preservedParent != entt::null && scene.IsValid(preservedParent)) {
				scene.GetEntity(replacement).SetParent(scene.GetEntity(preservedParent));
			}
			if (preservedId != 0) {
				if (!scene.SetEntityPersistentID(replacement, preservedId, entity)) return entt::null;
				rollback.MarkIdentityTransferred();
			}
			scene.RunPendingEntityRefFixupsFrom(fixupStart);
			if (scene.HasComponent<UUIDComponent>(entity)) {
				scene.GetComponent<UUIDComponent>(entity).Id = UUID(0);
			}
			scene.DestroyEntity(entity);
			rollback.Commit();
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab override revert failed: {}", exception.what());
			return entt::null;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab override revert failed with an unknown exception");
			return entt::null;
		}
		scene.MarkDirty();
		return replacement;
	}

	EntityHandle SceneSerializer::GetPrefabInstanceRoot(Scene& scene, EntityHandle entity) {
		if (entity == entt::null || !scene.IsValid(entity)) {
			return entt::null;
		}
		if (scene.GetEntityOrigin(entity) != EntityOrigin::Prefab) {
			return entt::null;
		}

		auto& registry = scene.GetRegistry();
		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(entity));
		if (prefabGuid == 0) {
			return entt::null;
		}

		if (!registry.all_of<PrefabInstanceComponent>(entity)) {
			return entt::null;
		}

		// Nested instances of the same prefab repeat the top root's source ID.
		// Find that ID once, then return its nearest occurrence on the path.
		bool atTop = false;
		EntityHandle top = TopPrefabAncestor(scene, entity, prefabGuid, atTop);
		uint64_t rootId = GetPrefabSourceIdOrZero(scene, top);
		for (int i = 0; i < k_MaxPrefabAncestors; ++i) {
			if ((atTop && entity == top) || (rootId && GetPrefabSourceIdOrZero(scene, entity) == rootId)) break;
			const EntityHandle parent = GetSamePrefabParent(scene, entity, prefabGuid);
			if (parent == entt::null) break;
			entity = parent;
			// For exceptionally deep trees, keep the same bounded lookahead as IsPrefabInstanceRoot.
			if (!atTop) {
				const auto next = GetSamePrefabParent(scene, top, prefabGuid);
				if (next == entt::null) atTop = true;
				else {
					top = next;
					rootId = GetPrefabSourceIdOrZero(scene, top);
				}
			}
		}
		return entity;
	}

	bool SceneSerializer::IsPrefabInstanceRoot(Scene& scene, EntityHandle entity) {
		if (entity == entt::null || !scene.IsValid(entity) || scene.GetEntityOrigin(entity) != EntityOrigin::Prefab) {
			return false;
		}
		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(entity));
		bool atTop = false;
		const EntityHandle top = TopPrefabAncestor(scene, entity, prefabGuid, atTop);
		if (atTop && top == entity) return true;
		const uint64_t sourceId = GetPrefabSourceIdOrZero(scene, entity);
		return sourceId != 0 && sourceId == GetPrefabSourceIdOrZero(scene, top);
	}

	bool SceneSerializer::HasPrefabInstanceOverrides(Scene& scene, EntityHandle entity, bool ignoreRootPlacement) {
		const EntityHandle root = GetPrefabInstanceRoot(scene, entity);
		if (root == entt::null) {
			return false;
		}

		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(root));
		const auto snapshot = LoadPrefabReadSnapshot(scene, prefabGuid);
		if (!snapshot || snapshot->Definition.Entities.empty()) {
			// Orphan / unresolvable source — no overrides we can act on.
			return false;
		}

		Value rootOverrides;
		Value entityOverrides;
		BuildPrefabInstanceOverrideSet(scene, root, snapshot->Definition, rootOverrides, entityOverrides,
			true, &snapshot->SourceById, ignoreRootPlacement);
		return !rootOverrides.GetObject().empty() || !entityOverrides.GetObject().empty();
	}

	EntityHandle SceneSerializer::RefreshPrefabInstance(Scene& scene, EntityHandle existing,
		const Json::Value& previousSourceEntityValue) {
		if (existing == entt::null || !scene.IsValid(existing)) return entt::null;
		if (scene.GetEntityOrigin(existing) != EntityOrigin::Prefab) return entt::null;

		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(existing));
		if (prefabGuid == 0) return entt::null;

		// Orphaned prefab: leave instance untouched rather than corrupting it.
		PrefabDefinition newSource;
		if (!LoadPrefabDefinition(scene, prefabGuid, newSource) || newSource.Entities.empty()) {
			return existing;
		}

		// Skip child entities (their SourceEntityId != prefab root's id); the root's refresh rebuilds them. Legacy instances (id==0) fall through.
		const uint64_t rootSourceId = GetPrefabSourceId(newSource.Entities.front());
		const uint64_t existingSourceId = GetPrefabInstanceSourceId(scene, existing);
		if (rootSourceId != 0 && existingSourceId != 0 && existingSourceId != rootSourceId) {
			return entt::null;
		}

		// Diff against OLD source to capture per-field overrides the user kept across the edit.
		PrefabDefinition oldSource;
		if (!ReadPrefabDefinitionFromRoot(previousSourceEntityValue, oldSource)) {
			oldSource.Entities.push_back(previousSourceEntityValue);
		}
		// A raw previous file still holds nested instance entries; the live instance has them expanded.
		if (!ExpandNestedPrefabInstances(oldSource, prefabGuid)) return existing;

		Value overrides;
		Value entityOverrides;
		BuildPrefabInstanceOverrideSet(scene, existing, oldSource, overrides, entityOverrides);

		// Wrapper shape matches ApplyOverrides â€” object with "Overrides" member keyed by dot-path.
		Value overridesWrapper = Value::MakeObject();
		overridesWrapper.AddMember("Overrides", std::move(overrides));
		if (!entityOverrides.GetObject().empty()) {
			overridesWrapper.AddMember("EntityOverrides", std::move(entityOverrides));
		}
		if (!ApplyEntityOverrides(newSource, overridesWrapper)) return existing;

		auto& registry = scene.GetRegistry();
		uint64_t preservedInstanceUuid = 0;
		if (registry.all_of<UUIDComponent>(existing)) {
			preservedInstanceUuid = static_cast<uint64_t>(registry.get<UUIDComponent>(existing).Id);
		}
		EntityHandle preservedParent = entt::null;
		if (registry.all_of<HierarchyComponent>(existing)) {
			preservedParent = registry.get<HierarchyComponent>(existing).Parent;
		}
		const bool wasDirty = scene.IsDirty();
		const bool wasUiDirty = scene.IsUIDirty();
		auto restoreDirtyState = [&]() {
			if (wasDirty) scene.MarkDirty(); else scene.ClearDirty();
			if (wasUiDirty) scene.MarkUIDirty(); else scene.ClearUIDirty();
		};

		// Build first so a malformed replacement never destroys the live instance.
		const std::size_t fixupStart = scene.GetPendingEntityRefFixupCount();
		EntityHandle freshRoot = entt::null;
		bool treeComplete = false;
		try {
			// Retarget the refreshed template's internal entity refs onto the rebuilt subtree; drain only
			// this rebuild's fixups while the remap is active.
			Scene::EntityRefRemapScope remapScope(scene);
			freshRoot = DeserializeEntityTree(scene, newSource.Entities, EntityOrigin::Prefab,
				prefabGuid, true, &treeComplete);
			if (freshRoot == entt::null || !treeComplete) {
				restoreDirtyState();
				return entt::null;
			}

			PrefabRefreshRollbackGuard rollback(scene, existing, freshRoot, preservedInstanceUuid,
				fixupStart, wasDirty, wasUiDirty);
			if (preservedParent != entt::null && registry.valid(preservedParent)) {
				scene.GetEntity(freshRoot).SetParent(scene.GetEntity(preservedParent));
			}
			if (preservedInstanceUuid != 0) {
				if (!scene.SetEntityPersistentID(freshRoot, preservedInstanceUuid, existing)) {
					return entt::null;
				}
				rollback.MarkIdentityTransferred();
				const uint64_t templateRootId = GetUInt64Member(newSource.Entities.front(), "uuid", 0);
				scene.RegisterEntityRefRemap(templateRootId, preservedInstanceUuid);
			}
			scene.RunPendingEntityRefFixupsFrom(fixupStart);
			if (registry.all_of<UUIDComponent>(existing)) {
				registry.get<UUIDComponent>(existing).Id = UUID(0);
			}
			scene.DestroyEntity(existing);
			rollback.Commit();
		}
		catch (const std::exception& exception) {
			restoreDirtyState();
			FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab refresh build failed: {}", exception.what());
			return entt::null;
		}
		catch (...) {
			restoreDirtyState();
			FNK_CORE_ERROR_TAG("SceneSerializer", "Prefab refresh build failed with an unknown exception");
			return entt::null;
		}

		// The destroy+create above swapped the instance onto a NEW entity handle. For a
		// root-level, childless instance, preservedParent is null (so SetParent never runs)
		// and the registry entity count is unchanged (one destroyed, one created) — so
		// NOTHING bumps the hierarchy version. The editor's hierarchy-order cache rebuilds
		// only on a version or entity-count change (the editor's hierarchy reconcile),
		// so it would keep the stale destroyed handle and never surface the rebuilt root
		// until the scene is reloaded — the instance appears to vanish from the panel.
		// Bump the structure version so the editor reconciles the swap this frame.
		// (No-op cost at runtime: m_HierarchyVersion is read only by the editor.)
		scene.MarkHierarchyStructureDirty();
		return freshRoot;
	}

	bool SceneSerializer::ComputeInstanceOverrides(Scene& scene, EntityHandle entity, Json::Value& outOverrides) {
		outOverrides = Json::Value::MakeObject();
		if (entity == entt::null || !scene.IsValid(entity)) return false;
		if (scene.GetEntityOrigin(entity) != EntityOrigin::Prefab) return false;

		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(entity));
		if (prefabGuid == 0) return false;

		const auto snapshot = LoadPrefabReadSnapshot(scene, prefabGuid);
		if (!snapshot || snapshot->Definition.Entities.empty()) return false;

		const uint64_t sourceId = GetPrefabInstanceSourceId(scene, entity);
		const Value* sourceValue = nullptr;
		if (sourceId != 0) {
			const auto sourceIt = snapshot->SourceById.find(sourceId);
			if (sourceIt != snapshot->SourceById.end()) {
				sourceValue = sourceIt->second;
			}
		}
		if (!sourceValue) {
			sourceValue = &snapshot->Definition.Entities.front();
		}

		std::unordered_map<uint32_t, uint64_t> sourceIds;
		sourceIds[static_cast<uint32_t>(entity)] = sourceId;
		std::unordered_map<uint64_t, uint64_t> referenceIds;
		if (const EntityHandle root = GetPrefabInstanceRoot(scene, entity); root != entt::null) {
			for (EntityHandle member : CollectPrefabInstanceSubtree(scene, root, prefabGuid)) {
				referenceIds.emplace(scene.GetEntityPersistentID(member), GetPrefabInstanceSourceId(scene, member));
			}
		}
		const Detail::EntityReferenceWriteScope referenceScope(referenceIds);
		Value currentInstance = SerializePrefabComparableEntity(scene, entity, sourceIds);
		Value sourceComparable = *sourceValue;
		RemoveEntityComparisonIdentityMembers(sourceComparable);
		RemoveEntityComparisonIdentityMembers(currentInstance);

		NormalizeLegacyColliderKeysForDiff(sourceComparable, currentInstance);
		BuildOverridePatch(sourceComparable, currentInstance, {}, outOverrides);
		return true;
	}

	EntityHandle SceneSerializer::LoadEntityFromFile(Scene& scene, const std::string& path) {
		try {
			if (!File::Exists(path)) {
				FNK_CORE_WARN_TAG("SceneSerializer", "Prefab file not found: {}", path);
				return entt::null;
			}

			const uint64_t prefabGuid = AssetRegistry::GetOrCreateAssetUUID(path);
			if (prefabGuid != 0 && AssetRegistry::GetKind(prefabGuid) == AssetKind::Prefab) {
				EntityHandle instance = InstantiatePrefab(scene, prefabGuid);
				if (instance != entt::null) {
					return instance;
				}
			}

			Value root;
			std::string readError;
			if (!SceneSerializerStorage::ReadRootFromFile(path, root, &readError) || !root.IsObject()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Failed to parse prefab {}: {}", path, readError);
				return entt::null;
			}

			PrefabDefinition definition;
			if (!ReadPrefabDefinitionFromRoot(root, definition)) {
				FNK_CORE_WARN_TAG("SceneSerializer", "No prefab block in file: {}", path);
				return entt::null;
			}
			if (!ExpandNestedPrefabInstances(definition, prefabGuid)) return entt::null;

			// Same self-ref retargeting as InstantiatePrefab, for the fallback path taken when the file
			// isn't a tracked Prefab asset (e.g. a loose .prefab outside the project / headless load).
			const std::size_t fixupStart = scene.GetPendingEntityRefFixupCount();
			EntityHandle root2 = entt::null;
			{
				Scene::EntityRefRemapScope remapScope(scene);
				root2 = DeserializeEntityTree(scene, definition.Entities, EntityOrigin::Prefab, prefabGuid);
				scene.RunPendingEntityRefFixupsFrom(fixupStart);
			}
			return root2;
		}
		catch (const std::exception& exception) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "LoadEntityFromFile failed: {}", exception.what());
			return entt::null;
		}
	}
} // namespace Funke

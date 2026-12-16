#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Scene/Entity.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	using namespace SceneSerializerShared;
	using namespace SceneSerializerInternal;
	using Detail::RemoveEntityIdentityMembers;
	using Detail::RemoveObjectMember;
	using Detail::RemovePrefabRuntimeIdentityMembers;
	using Detail::k_NestedPrefabGuidKey;
	using Detail::k_NestedSourceEntityIdKey;
	using Detail::k_NestedInstanceIdKey;

	namespace {
		class EntityTreeRollbackGuard {
		public:
			EntityTreeRollbackGuard(Scene& scene, bool enabled, std::size_t fixupStart)
				: m_Scene(&scene), m_FixupStart(fixupStart), m_Enabled(enabled),
				m_WasDirty(scene.IsDirty()), m_WasUiDirty(scene.IsUIDirty()) {}
			~EntityTreeRollbackGuard() noexcept {
				if (!m_Enabled || m_Committed || !m_Scene) return;
				try { m_Scene->DiscardPendingEntityRefFixupsFrom(m_FixupStart); }
				catch (...) {}
				for (auto it = m_Entities.rbegin(); it != m_Entities.rend(); ++it) {
					if (m_Scene->IsValid(*it)) {
						try { m_Scene->DestroyEntity(*it); }
						catch (...) {}
					}
				}
				if (m_WasDirty) m_Scene->MarkDirty(); else m_Scene->ClearDirty();
				if (m_WasUiDirty) m_Scene->MarkUIDirty(); else m_Scene->ClearUIDirty();
			}
			EntityTreeRollbackGuard(const EntityTreeRollbackGuard&) = delete;
			EntityTreeRollbackGuard& operator=(const EntityTreeRollbackGuard&) = delete;
			void Reserve(std::size_t count) { m_Entities.reserve(count); }
			void Track(EntityHandle entity) { m_Entities.push_back(entity); }
			void Commit() { m_Committed = true; }
		private:
			Scene* m_Scene = nullptr;
			std::vector<EntityHandle> m_Entities;
			std::size_t m_FixupStart = 0;
			bool m_Enabled = false;
			bool m_WasDirty = false;
			bool m_WasUiDirty = false;
			bool m_Committed = false;
		};
	}

	namespace SceneSerializerInternal {
		void ReadNestedPrefabLink(Scene& scene, EntityHandle entity, const Value& sourceEntityValue) {
			if (const auto* unresolved = sourceEntityValue.FindMember("UnresolvedPrefabInstanceJson"); unresolved && unresolved->IsString()) {
				scene.GetRegistry().emplace_or_replace<UnresolvedPrefabInstanceComponent>(entity,
					UnresolvedPrefabInstanceComponent{ unresolved->AsStringOr() });
			}
			const uint64_t prefabGuid = GetUInt64Member(sourceEntityValue, k_NestedPrefabGuidKey, 0);
			const uint64_t instanceId = GetUInt64Member(sourceEntityValue, k_NestedInstanceIdKey, 0);
			if (prefabGuid == 0 || instanceId == 0) return;
			scene.GetRegistry().emplace_or_replace<NestedPrefabLinkComponent>(entity, NestedPrefabLinkComponent{
				AssetGUID(prefabGuid), GetUInt64Member(sourceEntityValue, k_NestedSourceEntityIdKey, 0), instanceId });
		}
	}

	EntityHandle SceneSerializer::DeserializeEntityTree(
		Scene& scene,
		const std::vector<Json::Value>& entityValues,
		EntityOrigin origin,
		uint64_t prefabGuid,
		bool preserveSerializedIdentity,
		bool* outComplete,
		bool exactIdentity) {
		if (entityValues.empty()) {
			if (outComplete) *outComplete = false;
			return entt::null;
		}
		if (outComplete) *outComplete = false;
		if (!ValidateEntityTreeSourceIds(entityValues, origin, scene.IsEntityRefRemapActive())) {
			return entt::null;
		}
		EntityTreeRollbackGuard rollback(scene, true, scene.GetPendingEntityRefFixupCount());
		rollback.Reserve(entityValues.size());
		bool complete = true;

		std::vector<std::pair<EntityHandle, uint64_t>> pendingParents;
		std::vector<std::pair<uint64_t, uint64_t>> pendingRemaps;
		std::unordered_map<uint64_t, EntityHandle> entitiesBySourceId;
		std::unordered_set<uint64_t> remappedSourceIds;
		pendingParents.reserve(entityValues.size());
		pendingRemaps.reserve(entityValues.size());
		entitiesBySourceId.reserve(entityValues.size());
		remappedSourceIds.reserve(entityValues.size());

		EntityHandle root = entt::null;
		for (const Value& sourceEntityValue : entityValues) {
			if (!sourceEntityValue.IsObject()) {
				complete = false;
				continue;
			}

			const uint64_t sourceId = GetPrefabSourceId(sourceEntityValue);
			const uint64_t parentId = GetUInt64Member(sourceEntityValue, "parentUuid", 0);

			Value entityValue = sourceEntityValue;
			if (preserveSerializedIdentity) {
				RemovePrefabRuntimeIdentityMembers(entityValue);
			}
			else {
				RemoveEntityIdentityMembers(entityValue);
			}

			EntityOrigin entityOrigin = origin;
			uint64_t entityPrefabGuid = prefabGuid;
			if (exactIdentity) {
				entityOrigin = EntityOriginFromString(GetStringMember(sourceEntityValue, "Origin", "Scene"));
				entityPrefabGuid = GetUInt64Member(sourceEntityValue, "PrefabGUID", 0);
			}
			else if (origin == EntityOrigin::Scene && prefabGuid == 0) {
				const std::string originStr = GetStringMember(sourceEntityValue, "Origin", "");
				if (!originStr.empty() && EntityOriginFromString(originStr) == EntityOrigin::Prefab) {
					const uint64_t detectedPrefabGuid = GetUInt64Member(sourceEntityValue, "PrefabGUID", 0);
					if (detectedPrefabGuid != 0) {
						entityOrigin = EntityOrigin::Prefab;
						entityPrefabGuid = detectedPrefabGuid;
					}
				}
			}

			EntityHandle handle = DeserializeFullEntity(scene, entityValue, entityOrigin, entityPrefabGuid, exactIdentity);
			if (handle == entt::null) {
				complete = false;
				continue;
			}
			rollback.Track(handle);
			if (exactIdentity) {
				if (!scene.SetEntityPersistentID(handle, GetUInt64Member(sourceEntityValue, "uuid", 0))) return entt::null;
			}
			ReadNestedPrefabLink(scene, handle, sourceEntityValue);

			// Map a serialized source id to the freshly-built copy's persistent id so in-component refs into
			// the subtree retarget to THIS copy's children instead of the originals/template. Clone/paste
			// carries the original persistent id as "sourceUuid"; prefab instantiation instead keys on the
			// template entity's own "uuid" (its source id), preserved by RemovePrefabRuntimeIdentityMembers —
			// NOT GetPrefabSourceId/SourceEntityId, which can diverge from the id the template's refs stored.
			if (scene.IsEntityRefRemapActive()) {
				uint64_t sourceRefId = GetUInt64Member(sourceEntityValue, "sourceUuid", 0);
				if (sourceRefId == 0 && entityOrigin == EntityOrigin::Prefab) {
					sourceRefId = GetUInt64Member(sourceEntityValue, "uuid", 0);
				}
				if (sourceRefId != 0) {
					if (!remappedSourceIds.insert(sourceRefId).second) {
						complete = false;
					}
					else pendingRemaps.emplace_back(sourceRefId, scene.GetEntityPersistentID(handle));
				}
			}

			if (entityOrigin == EntityOrigin::Prefab
				&& scene.HasComponent<PrefabInstanceComponent>(handle)) {
				const uint64_t sourceEntityId = GetUInt64Member(sourceEntityValue, "SourceEntityId", 0);
				if (sourceEntityId != 0) {
					scene.GetComponent<PrefabInstanceComponent>(handle).SourceEntityId = sourceEntityId;
				}
			}

			if (root == entt::null) {
				root = handle;
			}

			if (sourceId != 0) {
				if (!entitiesBySourceId.emplace(sourceId, handle).second) {
					complete = false;
				}
			}

			if (parentId != 0) {
				pendingParents.emplace_back(handle, parentId);
			}
		}

		for (const auto& [childHandle, parentId] : pendingParents) {
			auto parentIt = entitiesBySourceId.find(parentId);
			if (parentIt == entitiesBySourceId.end()) {
				complete = false;
				continue;
			}
			if (!scene.IsValid(childHandle) || !scene.IsValid(parentIt->second)) {
				complete = false;
				continue;
			}

			scene.GetEntity(childHandle).SetParent(scene.GetEntity(parentIt->second));
		}

		// Fixup queue is NOT drained here — outermost callers drain after the full batch to avoid resolving refs too early.
		const bool treeComplete = complete && root != entt::null;
		if (outComplete) *outComplete = treeComplete;
		if (!treeComplete) return entt::null;
		for (const auto& [sourceId, persistentId] : pendingRemaps) {
			scene.RegisterEntityRefRemap(sourceId, persistentId);
		}
		rollback.Commit();
		return root;
	}

	EntityHandle SceneSerializer::RestoreEntityTree(Scene& scene, const std::vector<Json::Value>& entityValues, bool exactIdentity) {
		return DeserializeEntityTree(scene, entityValues, EntityOrigin::Scene, 0, /*preserveSerializedIdentity=*/true, nullptr, exactIdentity);
	}

	EntityHandle SceneSerializer::CloneRuntimeEntity(Scene& destination, Entity source) {
		if (!source.IsValid()) return entt::null;
		Scene& sourceScene = *source.GetScene();
		const auto sourceId = sourceScene.GetEntityPersistentID(source.GetHandle());
		if (!source.GetChildren().empty() || sourceId == 0) {
			return DeserializeEntityFromValue(destination,
				SerializeEntityForClipboard(sourceScene, source.GetHandle()), EntityOrigin::Runtime);
		}

		auto snapshot = SerializeEntityFull(sourceScene, source.GetHandle());
		RemoveEntityIdentityMembers(snapshot);
		RemoveObjectMember(snapshot, "parentUuid");
		Scene::EntityRefRemapScope remap(destination);
		EntityTreeRollbackGuard rollback(destination, true, destination.GetPendingEntityRefFixupCount());
		rollback.Reserve(1);
		const auto clone = DeserializeFullEntity(destination, snapshot, EntityOrigin::Runtime);
		if (clone == entt::null) return clone;
		rollback.Track(clone);
		destination.RegisterEntityRefRemap(sourceId, destination.GetEntityPersistentID(clone));
		rollback.Commit();
		destination.RunPendingEntityRefFixups();
		return clone;
	}

	EntityHandle SceneSerializer::DeserializeEntityFromValue(
		Scene& scene,
		const Json::Value& entityValue,
		EntityOrigin origin) {
		if (!entityValue.IsObject()) {
			return entt::null;
		}

		// Active across the whole rebuild + fixup drain: DeserializeEntityTree records original->clone id
		// pairs, and the deferred ref/event/script-field fixups translate through them before this returns.
		Scene::EntityRefRemapScope remapScope(scene);

		EntityHandle root = entt::null;
		PrefabDefinition definition;
		if (HasPrefabEntityPayload(entityValue) && ReadPrefabDefinitionFromRoot(entityValue, definition)) {
			const bool isClipboardEntity = GetBoolMember(entityValue, "ClipboardEntity", false)
				|| GetBoolMember(entityValue, "Clipboard", false);
			// A prefab source opened for editing shows its nested prefab instances expanded, linked for saving.
			if (!isClipboardEntity && !ExpandNestedPrefabInstances(definition, GetUInt64Member(entityValue, "AssetGUID", 0))) {
				return entt::null;
			}
			root = DeserializeEntityTree(scene, definition.Entities, origin, 0, !isClipboardEntity);
		}
		else {
			uint64_t sourceRefId = GetUInt64Member(entityValue, "sourceUuid", 0);
			if (sourceRefId == 0) sourceRefId = GetUInt64Member(entityValue, "uuid", 0);
			Value entityCopy = entityValue;
			RemoveEntityIdentityMembers(entityCopy);
			root = DeserializeFullEntity(scene, entityCopy, origin);
			if (root != entt::null && sourceRefId != 0) {
				scene.RegisterEntityRefRemap(sourceRefId, scene.GetEntityPersistentID(root));
			}
		}

		scene.RunPendingEntityRefFixups();
		return root;
	}

	bool SceneSerializer::HasPrefabEntityPayload(const Json::Value& root) {
		if (!root.IsObject()) return false;
		if (const Value* entities = GetArrayMember(root, "Entities")) {
			for (const Value& entityValue : entities->GetArray()) {
				if (entityValue.IsObject()) return true;
			}
		}
		return GetObjectMember(root, "Entity") || GetObjectMember(root, "prefab");
	}
} // namespace Funke

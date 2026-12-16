#include "pch.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Core/Application.hpp"

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace Funke {
	EntityID Scene::AllocateRuntimeEntityID() {
		EntityID runtimeId = 0;
		do {
			runtimeId = static_cast<uint64_t>(UUID());
		} while (runtimeId == 0
			|| m_RuntimeIdToEntity.contains(runtimeId)
			|| m_SceneGuidToEntity.contains(runtimeId));

		return runtimeId;
	}

	void Scene::RegisterEntityIdentity(EntityHandle entity) {
		if (!m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return;
		}

		const EntityMetaData& metaData = m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
		if (metaData.RuntimeID != 0) {
			m_RuntimeIdToEntity[metaData.RuntimeID] = entity;
		}
		if (metaData.Origin == EntityOrigin::Scene && static_cast<uint64_t>(metaData.SceneGUID) != 0) {
			m_SceneGuidToEntity[static_cast<uint64_t>(metaData.SceneGUID)] = entity;
		}
	}

	void Scene::UnregisterEntityIdentity(EntityHandle entity) {
		if (!m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return;
		}

		const EntityMetaData& metaData = m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
		if (metaData.RuntimeID != 0) {
			auto runtimeIt = m_RuntimeIdToEntity.find(metaData.RuntimeID);
			if (runtimeIt != m_RuntimeIdToEntity.end() && runtimeIt->second == entity) {
				m_RuntimeIdToEntity.erase(runtimeIt);
			}
		}
		if (static_cast<uint64_t>(metaData.SceneGUID) != 0) {
			auto sceneIt = m_SceneGuidToEntity.find(static_cast<uint64_t>(metaData.SceneGUID));
			if (sceneIt != m_SceneGuidToEntity.end() && sceneIt->second == entity) {
				m_SceneGuidToEntity.erase(sceneIt);
			}
		}
	}

	void Scene::SetEntityMetaData(
		EntityHandle entity,
		EntityOrigin origin,
		AssetGUID prefabGuid,
		AssetGUID sceneGuid,
		EntityID runtimeId) {
		if (entity == entt::null || !m_Registry.valid(entity)) {
			return;
		}

		EntityMetaData metaData;
		const auto* existing = m_Registry.try_get<EntityMetaDataComponent>(entity);
		if (existing != nullptr) {
			metaData = existing->MetaData;
			UnregisterEntityIdentity(entity);
		}

		metaData.RuntimeID = runtimeId != 0 ? runtimeId : (metaData.RuntimeID != 0 ? metaData.RuntimeID : AllocateRuntimeEntityID());
		metaData.Origin = origin;
		metaData.PrefabGUID = origin == EntityOrigin::Prefab ? prefabGuid : AssetGUID(0);
		metaData.SceneGUID = origin == EntityOrigin::Scene
			? (static_cast<uint64_t>(sceneGuid) != 0 ? sceneGuid : AssetGUID(UUID()))
			: AssetGUID(0);

		if (existing != nullptr) {
			m_Registry.replace<EntityMetaDataComponent>(entity, EntityMetaDataComponent{ metaData });
		}
		else {
			m_Registry.emplace<EntityMetaDataComponent>(entity, EntityMetaDataComponent{ metaData });
		}

		UUID legacyId = UUID(metaData.RuntimeID);
		if (metaData.Origin == EntityOrigin::Scene && static_cast<uint64_t>(metaData.SceneGUID) != 0) {
			legacyId = metaData.SceneGUID;
		}
		m_Registry.emplace_or_replace<UUIDComponent>(entity, legacyId);

		if (metaData.Origin == EntityOrigin::Prefab && static_cast<uint64_t>(metaData.PrefabGUID) != 0) {
			m_Registry.emplace_or_replace<PrefabInstanceComponent>(entity, PrefabInstanceComponent{ metaData.PrefabGUID });
		}
		else if (m_Registry.all_of<PrefabInstanceComponent>(entity)) {
			m_Registry.remove<PrefabInstanceComponent>(entity);
		}

		RegisterEntityIdentity(entity);
		if (origin != EntityOrigin::Runtime && (m_IsDetached || !Application::GetIsPlaying())) {
			m_Dirty = true;
			++m_Revision;
		}
	}

	EntityMetaData* Scene::GetEntityMetaData(EntityHandle entity) {
		if (entity == entt::null || !m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return nullptr;
		}

		return &m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
	}

	const EntityMetaData* Scene::GetEntityMetaData(EntityHandle entity) const {
		if (entity == entt::null || !m_Registry.valid(entity) || !m_Registry.all_of<EntityMetaDataComponent>(entity)) {
			return nullptr;
		}

		return &m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
	}

	EntityOrigin Scene::GetEntityOrigin(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->Origin : EntityOrigin::Runtime;
	}

	EntityID Scene::GetRuntimeID(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->RuntimeID : 0;
	}

	AssetGUID Scene::GetSceneEntityGUID(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->SceneGUID : AssetGUID(0);
	}

	AssetGUID Scene::GetPrefabGUID(EntityHandle entity) const {
		const EntityMetaData* metaData = GetEntityMetaData(entity);
		return metaData ? metaData->PrefabGUID : AssetGUID(0);
	}

	bool Scene::TryResolveRuntimeID(EntityID runtimeId, EntityHandle& outHandle) const {
		outHandle = entt::null;
		if (runtimeId == 0) {
			return false;
		}

		const auto it = m_RuntimeIdToEntity.find(runtimeId);
		if (it == m_RuntimeIdToEntity.end() || !IsValid(it->second)) {
			return false;
		}

		outHandle = it->second;
		return true;
	}

	uint64_t Scene::GetEntityPersistentID(EntityHandle entity) const {
		if (entity == entt::null || !m_Registry.valid(entity) || !m_Registry.all_of<UUIDComponent>(entity)) {
			return 0;
		}
		return static_cast<uint64_t>(m_Registry.get<UUIDComponent>(entity).Id);
	}

	bool Scene::SetEntityPersistentID(
		EntityHandle entity,
		uint64_t persistentId,
		EntityHandle expectedPreviousOwner) {
		if (entity == entt::null || persistentId == 0 || !m_Registry.valid(entity)
			|| !m_Registry.all_of<EntityMetaDataComponent, UUIDComponent>(entity)) {
			return false;
		}
		const auto conflicts = [entity, expectedPreviousOwner, persistentId](const auto& identities) {
			const auto it = identities.find(persistentId);
			return it != identities.end() && it->second != entity && it->second != expectedPreviousOwner;
		};
		if (conflicts(m_RuntimeIdToEntity) || conflicts(m_SceneGuidToEntity)) {
			return false;
		}

		EntityMetaData& metaData = m_Registry.get<EntityMetaDataComponent>(entity).MetaData;
		if (metaData.Origin == EntityOrigin::Scene && metaData.RuntimeID == persistentId) return false;
		auto& identities = metaData.Origin == EntityOrigin::Scene
			? m_SceneGuidToEntity
			: m_RuntimeIdToEntity;
		const uint64_t previousId = metaData.Origin == EntityOrigin::Scene
			? static_cast<uint64_t>(metaData.SceneGUID)
			: metaData.RuntimeID;
		if (previousId == persistentId) {
			identities[persistentId] = entity;
			m_Registry.get<UUIDComponent>(entity).Id = UUID(persistentId);
			return true;
		}

		auto target = identities.find(persistentId);
		if (target == identities.end()) {
			target = identities.emplace(persistentId, entity).first;
		}
		else {
			target->second = entity;
		}
		if (previousId != 0) {
			const auto previous = identities.find(previousId);
			if (previous != identities.end() && previous->second == entity) identities.erase(previous);
		}
		if (metaData.Origin == EntityOrigin::Scene) metaData.SceneGUID = AssetGUID(persistentId);
		else metaData.RuntimeID = persistentId;
		m_Registry.get<UUIDComponent>(entity).Id = UUID(persistentId);
		return true;
	}

	void Scene::PushEntityRefRemap() { ++m_EntityRefRemapDepth; }

	void Scene::PopEntityRefRemap() {
		if (m_EntityRefRemapDepth > 0 && --m_EntityRefRemapDepth == 0) {
			m_EntityRefRemap.clear();
		}
	}

	void Scene::RegisterEntityRefRemap(uint64_t oldId, uint64_t newId) {
		if (m_EntityRefRemapDepth == 0 || oldId == 0 || newId == 0 || oldId == newId) {
			return;
		}
		m_EntityRefRemap[oldId] = newId;
	}

	void Scene::RetargetEntityRefRemap(uint64_t fromId, uint64_t toId) {
		if (m_EntityRefRemapDepth == 0 || fromId == 0 || toId == 0) {
			return;
		}
		for (auto& [oldId, newId] : m_EntityRefRemap) {
			if (newId == fromId) newId = toId;
		}
	}

	void Scene::RetargetEntityRefRemaps(std::span<const std::pair<uint64_t, uint64_t>> changes) {
		if (!IsEntityRefRemapActive() || m_EntityRefRemap.empty() || changes.empty()) return;
		if (changes.size() == 1) {
			RetargetEntityRefRemap(changes.front().first, changes.front().second);
			return;
		}

		// Compose from the end so a target follows only later changes, just like sequential re-keys.
		std::unordered_map<uint64_t, uint64_t> destinations;
		destinations.reserve(changes.size());
		for (auto it = changes.rbegin(); it != changes.rend(); ++it) {
			const auto [from, to] = *it;
			if (!from || !to || from == to) continue;
			const auto later = destinations.find(to);
			const uint64_t finalId = later == destinations.end() ? to : later->second;
			destinations.insert_or_assign(from, finalId);
		}
		for (auto& [source, target] : m_EntityRefRemap) {
			const auto found = destinations.find(target);
			if (found != destinations.end()) target = found->second;
		}
	}

	uint64_t Scene::TranslateEntityRef(uint64_t id) const {
		if (m_EntityRefRemapDepth == 0 || id == 0) {
			return id;
		}
		const auto it = m_EntityRefRemap.find(id);
		return it != m_EntityRefRemap.end() ? it->second : id;
	}

	bool Scene::TryResolveEntityRef(uint64_t entityId, EntityHandle& outHandle) const {
		outHandle = entt::null;
		if (entityId == 0) {
			return false;
		}

		// During a clone/paste batch, retarget a ref that pointed into the duplicated subtree
		// to the corresponding clone; external ids are not in the map and pass through unchanged.
		entityId = TranslateEntityRef(entityId);

		if (TryResolveRuntimeID(entityId, outHandle)) {
			return true;
		}

		return TryResolveSceneGUID(AssetGUID(entityId), outHandle);
	}

	void Scene::DeferEntityRefFixup(std::function<void()> fixup) {
		if (fixup) {
			m_PendingEntityRefFixups.emplace_back(std::move(fixup));
		}
	}

	void Scene::RunPendingEntityRefFixups() {
		// Swap-and-drain in a loop: fixups can enqueue more fixups (forward refs resolved incrementally).
		while (!m_PendingEntityRefFixups.empty()) {
			std::vector<std::function<void()>> batch;
			batch.swap(m_PendingEntityRefFixups);
			for (auto& fn : batch) {
				if (fn) fn();
			}
		}
	}

	void Scene::RunPendingEntityRefFixupsFrom(std::size_t startIndex) {
		// Run only [startIndex, end). Fixups always append (DeferEntityRefFixup -> emplace_back), so any
		// new ones land past startIndex and get drained on a later loop pass; entries before startIndex are
		// left untouched for the outer drain.
		while (m_PendingEntityRefFixups.size() > startIndex) {
			std::vector<std::function<void()>> batch;
			batch.reserve(m_PendingEntityRefFixups.size() - startIndex);
			for (std::size_t i = startIndex; i < m_PendingEntityRefFixups.size(); ++i) {
				batch.push_back(std::move(m_PendingEntityRefFixups[i]));
			}
			m_PendingEntityRefFixups.erase(
				m_PendingEntityRefFixups.begin() + static_cast<std::ptrdiff_t>(startIndex),
				m_PendingEntityRefFixups.end());
			for (auto& fn : batch) {
				if (fn) fn();
			}
		}
	}

	void Scene::DiscardPendingEntityRefFixupsFrom(std::size_t startIndex) {
		if (startIndex < m_PendingEntityRefFixups.size()) {
			m_PendingEntityRefFixups.resize(startIndex);
		}
	}

	bool Scene::TryResolveSceneGUID(AssetGUID sceneGuid, EntityHandle& outHandle) const {
		outHandle = entt::null;
		const uint64_t guidValue = static_cast<uint64_t>(sceneGuid);
		if (guidValue == 0) {
			return false;
		}

		const auto it = m_SceneGuidToEntity.find(guidValue);
		if (it == m_SceneGuidToEntity.end() || !IsValid(it->second)) {
			return false;
		}

		outHandle = it->second;
		return true;
	}
} // namespace Funke

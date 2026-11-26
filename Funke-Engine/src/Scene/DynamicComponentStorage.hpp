#pragma once
#include "Scene/ComponentAccess.hpp"

#include "Scene/EntityHandle.hpp"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace Funke {

	// Type-erased paged-sparse-array storage for runtime-registered C# components.
	class DynamicComponentStorage {
		using traits_type = entt::entt_traits<EntityHandle>;
		static constexpr std::size_t kPageSize = traits_type::page_size;

		struct SceneStorage {
			std::vector<EntityHandle> Entities;
			std::vector<uint8_t> Data;
			std::vector<std::vector<EntityHandle>> Sparse;
		};

	public:
		class SceneView {
		public:
			SceneView() = default;

			bool Contains(EntityHandle entity) const noexcept {
				return m_Owner && m_Storage && m_Owner->Contains(*m_Storage, entity);
			}

			void* Get(EntityHandle entity) const noexcept {
				return m_Owner && m_Storage ? m_Owner->Get(*m_Storage, entity) : nullptr;
			}

			std::size_t Size() const noexcept {
				return m_Storage ? m_Storage->Entities.size() : 0;
			}

			const std::vector<EntityHandle>& Entities() const noexcept {
				return m_Storage ? m_Storage->Entities : s_EmptyEntities;
			}

		private:
			friend class DynamicComponentStorage;
			SceneView(DynamicComponentStorage* owner, std::shared_ptr<SceneStorage> storage)
				: m_Owner(owner), m_Storage(std::move(storage)) {}

			DynamicComponentStorage* m_Owner = nullptr;
			std::shared_ptr<SceneStorage> m_Storage;
		};

		explicit DynamicComponentStorage(uint32_t elementSize, uint32_t alignment)
			: m_ElementSize(elementSize), m_Alignment(alignment) {}

		SceneView GetSceneView(const entt::registry& registry) noexcept {
			auto it = m_SceneStorages.find(&registry);
			return SceneView(this, it != m_SceneStorages.end() ? it->second : nullptr);
		}

		bool Contains(const entt::registry& registry, EntityHandle entity) const noexcept {
			const SceneStorage* sceneStorage = FindSceneStorage(registry);
			return sceneStorage && Contains(*sceneStorage, entity);
		}

		void* Get(const entt::registry& registry, EntityHandle entity) noexcept {
			SceneStorage* sceneStorage = FindSceneStorage(registry);
			return sceneStorage ? Get(*sceneStorage, entity) : nullptr;
		}

		const void* Get(const entt::registry& registry, EntityHandle entity) const noexcept {
			const SceneStorage* sceneStorage = FindSceneStorage(registry);
			if (!sceneStorage) return nullptr;

			const EntityHandle* slot = SparsePtr(*sceneStorage, entity);
			constexpr auto cap = traits_type::entity_mask;
			constexpr auto mask = traits_type::to_integral(entt::null) & ~cap;
			if (!slot) return nullptr;
			const auto xored = (mask & traits_type::to_integral(entity)) ^ traits_type::to_integral(*slot);
			if (xored >= cap) return nullptr;
			const auto denseIndex = static_cast<std::size_t>(traits_type::to_entity(*slot));
			return &sceneStorage->Data[denseIndex * m_ElementSize];
		}

		void Add(entt::registry& registry, EntityHandle entity) {
			AddInternal(registry, entity, nullptr);
		}

		void AddWithBytes(entt::registry& registry, EntityHandle entity, const void* bytes) {
			AddInternal(registry, entity, bytes);
		}

		void EmplaceOrReplace(entt::registry& registry, EntityHandle entity, const void* bytes) {
			AddInternal(registry, entity, bytes, true);
		}

		// The caller owns distinct handles from a fresh registry.create range and validated ECB payloads.
		// Recycled slots still occupied by another generation use the regular replacement path.
		bool TryAppendCreated(entt::registry& registry, std::span<const EntityHandle> entities,
			const uint8_t* firstPayload, size_t stride) {
			if (entities.empty()) return true;
			auto* storage = FindSceneStorage(registry);
			if (storage) {
				for (const auto entity : entities) {
					const auto* slot = SparsePtr(*storage, entity);
					if (slot && *slot != entt::null) return false;
				}
			}
			ComponentAccess::BeforeMutation(registry);
			if (!storage) {
				auto sceneStorage = std::make_shared<SceneStorage>();
				storage = m_SceneStorages.emplace(&registry, std::move(sceneStorage)).first->second.get();
			}
			const size_t offset = storage->Entities.size();
			if (entities.size() > storage->Entities.max_size() - offset
				|| entities.size() > (storage->Data.max_size() - storage->Data.size()) / m_ElementSize)
				throw std::length_error("Dynamic component batch exceeds storage capacity");
			for (const auto entity : entities) AssureSlot(*storage, entity);
			const size_t total = offset + entities.size();
			if (total > storage->Entities.capacity()) {
				const auto growth = std::min(offset / 2, storage->Entities.max_size() - offset);
				storage->Entities.reserve(offset + std::max(growth, entities.size()));
			}
			storage->Data.resize(total * m_ElementSize);
			// All allocations finished before the first new row becomes visible.
			storage->Entities.insert(storage->Entities.end(), entities.begin(), entities.end());
			for (size_t index = 0; index < entities.size(); ++index) {
				const auto entity = entities[index];
				const size_t row = offset + index;
				std::memcpy(storage->Data.data() + row * m_ElementSize, firstPayload + index * stride, m_ElementSize);
				AssureSlot(*storage, entity) = traits_type::combine(
					static_cast<traits_type::entity_type>(row), traits_type::to_integral(entity));
			}
			return true;
		}

		void Remove(const entt::registry& registry, EntityHandle entity) {
			SceneStorage* sceneStorage = FindSceneStorage(registry);
			if (!sceneStorage || !Contains(*sceneStorage, entity)) return;
			ComponentAccess::BeforeMutation(registry);
			RemoveInternal(*sceneStorage, entity);
			if (sceneStorage->Entities.empty()) {
				m_SceneStorages.erase(&registry);
			}
		}

	private:
		friend class Scene;
		// The scene has guarded structural mutation and checked unique, live rows in this pool.
		void RemoveBatch(const entt::registry& registry, std::span<const EntityHandle> entities, bool packedTail) {
			auto it = m_SceneStorages.find(&registry);
			auto& storage = *it->second;
			const size_t first = storage.Entities.size() - entities.size();
			if (!first && it->second.use_count() == 1) {
				m_SceneStorages.erase(it);
				return;
			}
			if (packedTail) {
				for (size_t i = first; i < storage.Entities.size(); ++i) {
					const auto slot = traits_type::to_entity(storage.Entities[i]);
					storage.Sparse[slot / kPageSize][slot % kPageSize] = entt::null;
				}
				storage.Entities.resize(first);
				storage.Data.resize(first * m_ElementSize);
			}
			else for (auto entity : entities) RemoveInternal(storage, entity);
			if (!first) m_SceneStorages.erase(it);
		}

	public:
		void Clear(const entt::registry& registry) {
			ComponentAccess::BeforeMutation(registry);
			m_SceneStorages.erase(&registry);
		}

		void Clear() {
			ComponentAccess::RequireNoBorrows();
			for (const auto& [registry, storage] : m_SceneStorages) ComponentAccess::BeforeMutation(*registry);
			m_SceneStorages.clear();
		}

		std::size_t Size(const entt::registry& registry) const noexcept {
			const SceneStorage* sceneStorage = FindSceneStorage(registry);
			return sceneStorage ? sceneStorage->Entities.size() : 0;
		}

		uint32_t ElementSize() const noexcept { return m_ElementSize; }
		uint32_t Alignment() const noexcept { return m_Alignment; }

		const std::vector<EntityHandle>& Entities(const entt::registry& registry) const noexcept {
			const SceneStorage* sceneStorage = FindSceneStorage(registry);
			return sceneStorage ? sceneStorage->Entities : s_EmptyEntities;
		}

	private:
		bool Contains(const SceneStorage& sceneStorage, EntityHandle entity) const noexcept {
			const EntityHandle* slot = SparsePtr(sceneStorage, entity);
			constexpr auto cap = traits_type::entity_mask;
			constexpr auto mask = traits_type::to_integral(entt::null) & ~cap;
			return slot && (((mask & traits_type::to_integral(entity)) ^ traits_type::to_integral(*slot)) < cap);
		}

		void* Get(SceneStorage& sceneStorage, EntityHandle entity) noexcept {
			const EntityHandle* slot = SparsePtr(sceneStorage, entity);
			constexpr auto cap = traits_type::entity_mask;
			constexpr auto mask = traits_type::to_integral(entt::null) & ~cap;
			if (!slot) return nullptr;
			const auto xored = (mask & traits_type::to_integral(entity)) ^ traits_type::to_integral(*slot);
			if (xored >= cap) return nullptr;
			const auto denseIndex = static_cast<std::size_t>(traits_type::to_entity(*slot));
			return &sceneStorage.Data[denseIndex * m_ElementSize];
		}

		SceneStorage* FindSceneStorage(const entt::registry& registry) noexcept {
			auto it = m_SceneStorages.find(&registry);
			return it != m_SceneStorages.end() ? it->second.get() : nullptr;
		}

		const SceneStorage* FindSceneStorage(const entt::registry& registry) const noexcept {
			auto it = m_SceneStorages.find(&registry);
			return it != m_SceneStorages.end() ? it->second.get() : nullptr;
		}

		const EntityHandle* SparsePtr(const SceneStorage& sceneStorage, EntityHandle entity) const noexcept {
			const auto position = static_cast<std::size_t>(traits_type::to_entity(entity));
			const auto page = position / kPageSize;
			if (page >= sceneStorage.Sparse.size() || sceneStorage.Sparse[page].empty()) return nullptr;
			return &sceneStorage.Sparse[page][position % kPageSize];
		}

		EntityHandle& AssureSlot(SceneStorage& sceneStorage, EntityHandle entity) {
			const auto position = static_cast<std::size_t>(traits_type::to_entity(entity));
			const auto page = position / kPageSize;
			if (page >= sceneStorage.Sparse.size()) {
				sceneStorage.Sparse.resize(page + 1);
			}
			if (sceneStorage.Sparse[page].empty()) {
				sceneStorage.Sparse[page].assign(kPageSize, entt::null);
			}
			return sceneStorage.Sparse[page][position % kPageSize];
		}

		void AddInternal(entt::registry& registry, EntityHandle entity, const void* bytes, bool replace = false) {
			auto* storage = FindSceneStorage(registry);
			if (storage) {
				if (void* existing = Get(*storage, entity)) {
					if (replace && existing != bytes) std::memcpy(existing, bytes, m_ElementSize);
					return;
				}
			}
			ComponentAccess::BeforeMutation(registry);

			if (!storage) {
				auto sceneStorage = std::make_shared<SceneStorage>();
				storage = m_SceneStorages.emplace(&registry, std::move(sceneStorage)).first->second.get();
			}
			SceneStorage& sceneStorage = *storage;
			if (const EntityHandle* slot = SparsePtr(sceneStorage, entity);
				slot && *slot != entt::null)
			{
				const auto denseIndex = static_cast<std::size_t>(traits_type::to_entity(*slot));
				if (denseIndex < sceneStorage.Entities.size()) {
					RemoveInternal(sceneStorage, sceneStorage.Entities[denseIndex]);
				}
			}
			const uint32_t denseIndex = static_cast<uint32_t>(sceneStorage.Entities.size());
			auto& sparseSlot = AssureSlot(sceneStorage, entity);
			const size_t byteOffset = sceneStorage.Data.size();
			sceneStorage.Data.resize(byteOffset + m_ElementSize);
			try {
				sceneStorage.Entities.push_back(entity);
			}
			catch (...) {
				sceneStorage.Data.resize(byteOffset);
				throw;
			}
			if (bytes) std::memcpy(sceneStorage.Data.data() + byteOffset, bytes, m_ElementSize);
			sparseSlot = traits_type::combine(
				static_cast<traits_type::entity_type>(denseIndex),
				traits_type::to_integral(entity));
		}

		void RemoveInternal(SceneStorage& sceneStorage, EntityHandle entity) {
			EntityHandle& slot = AssureSlot(sceneStorage, entity);
			const auto denseIndex = static_cast<uint32_t>(traits_type::to_entity(slot));
			const auto lastIndex = static_cast<uint32_t>(sceneStorage.Entities.size() - 1);
			if (denseIndex != lastIndex) {
				const EntityHandle lastEntity = sceneStorage.Entities[lastIndex];
				std::memcpy(
					&sceneStorage.Data[static_cast<std::size_t>(denseIndex) * m_ElementSize],
					&sceneStorage.Data[static_cast<std::size_t>(lastIndex) * m_ElementSize],
					m_ElementSize);
				sceneStorage.Entities[denseIndex] = lastEntity;
				AssureSlot(sceneStorage, lastEntity) = traits_type::combine(
					static_cast<traits_type::entity_type>(denseIndex),
					traits_type::to_integral(lastEntity));
			}

			sceneStorage.Entities.pop_back();
			sceneStorage.Data.resize(sceneStorage.Data.size() - m_ElementSize);
			slot = entt::null;
		}

		uint32_t m_ElementSize;
		uint32_t m_Alignment;
		std::unordered_map<const entt::registry*, std::shared_ptr<SceneStorage>> m_SceneStorages;
		static inline const std::vector<EntityHandle> s_EmptyEntities;
	};

}

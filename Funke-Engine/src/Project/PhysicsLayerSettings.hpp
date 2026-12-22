#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

namespace Funke {
	// Stable indices: renaming a layer never changes scene/prefab masks.
	struct PhysicsLayerSettings {
		static constexpr uint32_t Count = 64;
		static constexpr std::array<std::string_view, 6> DefaultNames = {
			"Default", "UI", "Player", "Enemy", "World", "Pickup"
		};
		static constexpr uint32_t DefaultVisibleCount = static_cast<uint32_t>(DefaultNames.size());
		std::array<std::string, Count> Names{};
		std::array<uint64_t, Count> CollisionMasks{};
		uint32_t VisibleCount = DefaultVisibleCount;

		PhysicsLayerSettings() {
			for (uint32_t i = 0; i < Count; ++i) {
				Names[i] = i < DefaultNames.size() ? std::string(DefaultNames[i]) : "Layer " + std::to_string(i);
				CollisionMasks[i] = UINT64_MAX;
			}
		}

		int FindIndex(std::string_view name) const {
			for (uint32_t i = 0; i < Count; ++i)
				if (Names[i] == name) return static_cast<int>(i);
			return -1;
		}

		bool SetName(uint32_t index, std::string_view name) {
			if (index == 0 || index >= Count) return false;
			const auto first = name.find_first_not_of(" \t\r\n");
			if (first == std::string_view::npos) return false;
			name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
			if (name.size() > 63 || name.find_first_of("\r\n\t") != std::string_view::npos
				|| name.find('\0') != std::string_view::npos || name.find("##") != std::string_view::npos) return false;
			const int existing = FindIndex(name);
			if (existing >= 0 && existing != static_cast<int>(index)) return false;
			Names[index] = name;
			return true;
		}

		bool CanCollide(uint32_t a, uint32_t b) const {
			return a < Count && b < Count && (CollisionMasks[a] & (uint64_t{1} << b)) != 0;
		}

		void SetCollision(uint32_t a, uint32_t b, bool enabled) {
			if (a >= Count || b >= Count) return;
			const auto setBit = [enabled](uint64_t& mask, uint32_t bit) {
				if (enabled) mask |= uint64_t{1} << bit;
				else mask &= ~(uint64_t{1} << bit);
			};
			setBit(CollisionMasks[a], b);
			setBit(CollisionMasks[b], a);
		}

		// Old index -> new index after Move/Remove; k_Removed drops the bit.
		using IndexMap = std::array<uint8_t, Count>;
		static constexpr uint8_t k_Removed = 0xFF;

		static uint64_t RemapMask(uint64_t mask, const IndexMap& oldToNew) {
			uint64_t result = 0;
			while (mask) {
				const uint8_t target = oldToNew[std::countr_zero(mask)];
				if (target != k_Removed) result |= uint64_t{1} << target;
				mask &= mask - 1;
			}
			return result;
		}

		// Reorders a visible layer. Masks stored in scenes still use the old indices: remap them with outMap.
		bool Move(uint32_t from, uint32_t to, IndexMap& outMap) {
			if (from == 0 || to == 0 || from >= VisibleCount || to >= VisibleCount || from == to) return false;
			for (uint32_t i = 0; i < Count; ++i) outMap[i] = static_cast<uint8_t>(i);
			if (from < to) for (uint32_t i = from + 1; i <= to; ++i) outMap[i] = static_cast<uint8_t>(i - 1);
			else for (uint32_t i = to; i < from; ++i) outMap[i] = static_cast<uint8_t>(i + 1);
			outMap[from] = static_cast<uint8_t>(to);
			ApplyMap(outMap);
			return true;
		}

		// Deletes a visible layer and closes the gap; later layers move down by one.
		bool Remove(uint32_t index, IndexMap& outMap) {
			if (index == 0 || index >= VisibleCount) return false;
			for (uint32_t i = 0; i < Count; ++i)
				outMap[i] = i < index ? static_cast<uint8_t>(i) : i == index ? k_Removed : static_cast<uint8_t>(i - 1);
			ApplyMap(outMap);
			--VisibleCount;
			// Unused slots keep the generated name of their own index, so project.json doesn't store shifted ones.
			for (uint32_t i = VisibleCount; i < Count; ++i) {
				std::string name = "Layer " + std::to_string(i);
				if (Names[i].starts_with("Layer ") && FindIndex(name) < 0) Names[i] = std::move(name);
			}
			return true;
		}

		// Membership in multiple layers allows any enabled pair. Per-collider masks can restrict this further.
		uint64_t GetCollisionMask(uint64_t layers) const {
			uint64_t result = 0;
			while (layers) {
				result |= CollisionMasks[std::countr_zero(layers)];
				layers &= layers - 1;
			}
			return result;
		}

	private:
		void ApplyMap(const IndexMap& oldToNew) {
			std::array<std::string, Count> names{};
			std::array<uint64_t, Count> masks{};
			std::array<bool, Count> filled{};
			for (uint32_t i = 0; i < Count; ++i) {
				const uint8_t target = oldToNew[i];
				if (target == k_Removed) continue;
				names[target] = std::move(Names[i]);
				masks[target] = RemapMask(CollisionMasks[i], oldToNew);
				filled[target] = true;
			}
			Names = std::move(names);
			CollisionMasks = masks;
			// A removed layer frees the last slot: give it a fresh name that collides with everything.
			for (uint32_t i = 0; i < Count; ++i) {
				if (filled[i]) continue;
				std::string name = "Layer " + std::to_string(i);
				for (uint32_t suffix = 2; FindIndex(name) >= 0; ++suffix)
					name = "Layer " + std::to_string(i) + " (" + std::to_string(suffix) + ")";
				Names[i] = std::move(name);
				for (uint32_t other = 0; other < Count; ++other) SetCollision(i, other, true);
			}
		}
	};
}

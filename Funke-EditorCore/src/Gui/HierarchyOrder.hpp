#pragma once
#include "Scene/Scene.hpp"
#include <span>
#include <unordered_map>

namespace Funke {
	// The renderer and serializer read roots from EnTT in reverse storage order.
	inline void ApplyHierarchyOrder(Scene& scene, std::span<const EntityHandle> order) {
		std::unordered_map<entt::entity, std::size_t> indexOf;
		indexOf.reserve(order.size());
		for (std::size_t i = 0; i < order.size(); ++i) {
			indexOf[order[i]] = i;
		}
		const std::size_t fallbackBase = order.size();
		auto& storage = scene.GetRegistry().storage<entt::entity>();
		storage.sort([&](entt::entity a, entt::entity b) {
			auto ita = indexOf.find(a);
			auto itb = indexOf.find(b);
			const std::size_t ai = (ita != indexOf.end())
				? ita->second
				: fallbackBase + static_cast<std::size_t>(entt::to_integral(a));
			const std::size_t bi = (itb != indexOf.end())
				? itb->second
				: fallbackBase + static_cast<std::size_t>(entt::to_integral(b));
			return ai > bi;
		});
	}
}

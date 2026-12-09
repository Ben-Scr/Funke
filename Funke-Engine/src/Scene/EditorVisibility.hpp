#pragma once

#include "Core/Export.hpp"

#include <entt/entt.hpp>

#include <vector>

namespace Funke {
	// Editor-only marker set by the Hierarchy's eye toggle. Never serialized.
	struct EditorHiddenTag {};

	// Renderers skip tagged entities only while a view has the filter on, so the Game View and builds stay unaffected.
	class FUNKE_API EditorVisibility {
	public:
		static bool IsFilterActive();
		static void SetFilterActive(bool active);

		static bool IsHidden(const entt::registry& registry, entt::entity entity) {
			return IsFilterActive() && registry.all_of<EditorHiddenTag>(entity);
		}

		// Drops hidden entities from a pick result, whatever the filter state.
		static void EraseHidden(const entt::registry& registry, std::vector<entt::entity>& entities) {
			std::erase_if(entities, [&](entt::entity entity) { return registry.all_of<EditorHiddenTag>(entity); });
		}

		class FUNKE_API FilterScope {
		public:
			explicit FilterScope(bool active);
			~FilterScope();
			FilterScope(const FilterScope&) = delete;
			FilterScope& operator=(const FilterScope&) = delete;

		private:
			bool m_Previous;
		};
	};
}

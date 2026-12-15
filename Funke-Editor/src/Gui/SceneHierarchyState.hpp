#pragma once

#include "Gui/HierarchyGuides.hpp"
#include "Scene/Scene.hpp"

#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace Funke {

	struct SceneHierarchyState {
		static SceneHierarchyState& Get(Scene& scene) {
			auto& context = scene.GetRegistry().ctx();
			if (auto* state = context.find<SceneHierarchyState>()) return *state;
			return context.emplace<SceneHierarchyState>();
		}

		struct Fold {
			EntityHandle Parent;
			float Phase;
			int Row = 0;
			int End = 0;
		};

		bool Update(Scene& scene, std::string_view search, float deltaTime = 0.0f);
		void ToggleFold(EntityHandle entity);
		std::span<const Fold> ActiveFolds() const { return m_Folds; }
		void SetCollapsed(EntityHandle entity, bool collapsed);
		static int FindSelectionRow(Scene& scene, std::span<const EntityHandle> order,
			EntityHandle primary, std::span<const EntityHandle> selection);

		std::vector<EntityHandle> EntityOrder;
		std::vector<EntityHandle> VisibleEntityOrder;
		std::vector<int> VisibleEntityDepths;
		std::unordered_set<uint32_t> CollapsedEntities;
		HierarchyGuides Guides;
		bool Dirty = true;

	private:
		std::vector<int> m_EntityDepths;
		std::vector<Fold> m_Folds;
		bool m_VisibilityDirty = false;
		uint64_t m_LastHierarchyVersion = 0;
		std::string m_Search;
	};
}

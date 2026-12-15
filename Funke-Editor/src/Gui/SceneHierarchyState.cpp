#include "Gui/SceneHierarchyState.hpp"
#include "Gui/Foldout.hpp"

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Entity.hpp"
#include "Utils/CaseInsensitiveSearch.hpp"

#include <algorithm>

namespace Funke {

	int SceneHierarchyState::FindSelectionRow(Scene& scene, std::span<const EntityHandle> order,
		EntityHandle primary, std::span<const EntityHandle> selection) {
		const auto findRow = [&](EntityHandle entity) {
			const auto it = std::find(order.begin(), order.end(), entity);
			return it == order.end() ? -1 : static_cast<int>(it - order.begin());
		};
		if (order.empty()) return -1;
		if (const int row = findRow(primary); row >= 0) return row;

		// Collapsed or filtered selections can have thousands of invisible entries.
		// Try the first few without allocating, then index visible rows once.
		auto& registry = scene.GetRegistry();
		while (!selection.empty()) {
			const EntityHandle entity = selection.front();
			selection = selection.subspan(1);
			if (entity == primary || !registry.valid(entity)) continue;
			if (const int row = findRow(entity); row >= 0) return row;
			if (selection.size() > 8) break;
		}
		if (selection.empty()) return -1;
		const auto& storage = registry.storage<entt::entity>();
		std::vector<int> rows(registry.view<entt::entity>().size(), -1);
		for (size_t i = 0; i < order.size(); ++i) {
			if (registry.valid(order[i])) rows[storage.index(order[i])] = static_cast<int>(i);
		}
		for (EntityHandle entity : selection) {
			if (!registry.valid(entity)) continue;
			if (const int row = rows[storage.index(entity)]; row >= 0) return row;
		}
		return -1;
	}

	void SceneHierarchyState::SetCollapsed(EntityHandle entity, bool collapsed) {
		std::erase_if(m_Folds, [entity](const Fold& fold) { return fold.Parent == entity; });
		if (collapsed) CollapsedEntities.insert(static_cast<uint32_t>(entity));
		else CollapsedEntities.erase(static_cast<uint32_t>(entity));
		m_VisibilityDirty = true;
	}

	void SceneHierarchyState::ToggleFold(EntityHandle entity) {
		const auto id = static_cast<uint32_t>(entity);
		const bool opening = CollapsedEntities.erase(id) != 0;
		if (!opening) CollapsedEntities.insert(id);
		if (std::none_of(m_Folds.begin(), m_Folds.end(), [entity](const Fold& fold) { return fold.Parent == entity; }))
			m_Folds.push_back({entity, opening ? 0.0f : 1.0f});
		m_VisibilityDirty = true;
	}

	bool SceneHierarchyState::Update(Scene& scene, std::string_view search, float deltaTime) {
		auto& registry = scene.GetRegistry();
		auto view = registry.view<entt::entity>();
		const uint64_t version = scene.GetHierarchyVersion();
		const bool searchChanged = m_Search != search;
		const bool needsRebuild = Dirty || m_LastHierarchyVersion != version
			|| EntityOrder.size() != view.size();
		if (needsRebuild || searchChanged || !search.empty()) m_Folds.clear();
		for (auto& fold : m_Folds) {
			const bool opening = !CollapsedEntities.contains(static_cast<uint32_t>(fold.Parent));
			fold.Phase = EditorUI::FoldoutDetail::AdvancePhase(fold.Phase, opening, deltaTime);
			if (!opening && fold.Phase <= 0.0f) m_VisibilityDirty = true;
		}
		std::erase_if(m_Folds, [&](const Fold& fold) {
			return CollapsedEntities.contains(static_cast<uint32_t>(fold.Parent)) ? fold.Phase <= 0.0f : fold.Phase >= 1.0f;
		});
		const bool refreshRows = needsRebuild || m_VisibilityDirty || searchChanged;
		if (searchChanged) m_Search = search;
		if (needsRebuild) {
			FUNKE_PROFILE_SCOPE("Editor.HierarchyRebuild");
			// Live entities occupy the packed prefix. Validate generations before indexing it.
			const auto& storage = registry.storage<entt::entity>();
			const auto& hierarchies = registry.storage<HierarchyComponent>();
			auto hierarchyOf = [&](EntityHandle entity) {
				return hierarchies.contains(entity) ? &hierarchies.get(entity) : nullptr;
			};
			enum : uint8_t { Missing, Listed, Emitted };
			std::vector<uint8_t> marks(view.size(), Missing);
			std::erase_if(EntityOrder, [&](EntityHandle e) {
				if (!registry.valid(e)) return true;
				marks[storage.index(e)] = Listed;
				return false;
			});
			EntityOrder.reserve(view.size());
			for (auto it = view.rbegin(); it != view.rend(); ++it) {
				if (marks[storage.index(*it)] == Missing) EntityOrder.push_back(*it);
			}

			std::vector<EntityHandle> reordered;
			reordered.reserve(EntityOrder.size());
			m_EntityDepths.clear();
			m_EntityDepths.reserve(EntityOrder.size());
			auto emitSubtree = [&](auto& self, EntityHandle e, int depth) -> void {
				if (!registry.valid(e)) return;
				auto& mark = marks[storage.index(e)];
				if (mark == Emitted) return;
				mark = Emitted;
				reordered.push_back(e);
				m_EntityDepths.push_back(depth);
				if (const auto* hierarchy = hierarchyOf(e)) {
					for (EntityHandle child : hierarchy->Children)
						self(self, child, depth + 1);
				}
			};

			// Preserve manual root order and append disconnected subtrees after the roots.
			for (EntityHandle e : EntityOrder) {
				const auto* hierarchy = hierarchyOf(e);
				if (!hierarchy || hierarchy->Parent == entt::null)
					emitSubtree(emitSubtree, e, 0);
			}
			for (EntityHandle e : EntityOrder) {
				if (marks[storage.index(e)] != Emitted)
					emitSubtree(emitSubtree, e, 0);
			}
			EntityOrder.swap(reordered);
			m_LastHierarchyVersion = version;
			Dirty = false;
		}
		if (!search.empty()) {
			// Names are directly editable without a structural change. Match them in place each frame.
			const CaseInsensitiveSearch matches(search);
			const auto& names = registry.storage<NameComponent>();
			VisibleEntityOrder.clear();
			for (EntityHandle e : EntityOrder) {
				if (!registry.valid(e)) continue;
				if (names.contains(e) ? matches.Contains(names.get(e).Name) : matches.Contains(scene.GetEntity(e).GetName()))
					VisibleEntityOrder.push_back(e);
			}
			// Search rows are flat, so only a count change affects their guides.
			if (refreshRows || VisibleEntityDepths.size() != VisibleEntityOrder.size()) {
				VisibleEntityDepths.assign(VisibleEntityOrder.size(), 0);
				Guides.Rebuild(VisibleEntityDepths);
			}
		}
		else if (refreshRows) {
			// Depth-first order makes each subtree contiguous. Folding or clearing
			// search only changes visible rows, so no registry traversal is needed.
			if (CollapsedEntities.empty()) {
				VisibleEntityOrder = EntityOrder;
				VisibleEntityDepths = m_EntityDepths;
			} else {
				VisibleEntityOrder.clear();
				VisibleEntityDepths.clear();
				for (size_t i = 0; i < EntityOrder.size();) {
					const EntityHandle entity = EntityOrder[i];
					const int depth = m_EntityDepths[i++];
					VisibleEntityOrder.push_back(entity);
					VisibleEntityDepths.push_back(depth);
					// Keep closing subtrees in the row cache until their final frame.
					if (CollapsedEntities.contains(static_cast<uint32_t>(entity))
						&& std::none_of(m_Folds.begin(), m_Folds.end(), [entity](const Fold& fold) { return fold.Parent == entity; }))
						while (i < EntityOrder.size() && m_EntityDepths[i] > depth) ++i;
				}
			}
			// Resolve ranges only when the ordered rows change, never on every animation frame.
			for (auto& fold : m_Folds) {
				const auto it = std::find(VisibleEntityOrder.begin(), VisibleEntityOrder.end(), fold.Parent);
				fold.Row = static_cast<int>(it - VisibleEntityOrder.begin());
				fold.End = fold.Row + 1;
				while (fold.End < static_cast<int>(VisibleEntityDepths.size())
					&& VisibleEntityDepths[fold.End] > VisibleEntityDepths[fold.Row]) ++fold.End;
			}
			std::erase_if(m_Folds, [](const Fold& fold) { return fold.End == fold.Row + 1; });
			std::sort(m_Folds.begin(), m_Folds.end(), [](const Fold& a, const Fold& b) { return a.Row < b.Row; });
			Guides.Rebuild(VisibleEntityDepths);
		}
		m_VisibilityDirty = false;
		return refreshRows;
	}
}

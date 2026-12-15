#pragma once

#include "Gui/Foldout.hpp"
#include "Gui/SceneHierarchyState.hpp"

namespace Funke {

	// Each uninterrupted run still uses a fixed-height clipper, even inside a moving subtree.
	class HierarchyRows {
	public:
		explicit HierarchyRows(const SceneHierarchyState& state)
			: m_Folds(state.ActiveFolds()), m_Count(static_cast<int>(state.VisibleEntityOrder.size())),
			  m_Pitch(std::floor(ImGui::GetTextLineHeightWithSpacing())) {}

		float Fraction(int row, bool collapsed) const {
			for (const auto& fold : m_Folds)
				if (fold.Row == row) return EditorUI::FoldoutDetail::Ease(fold.Phase);
			return collapsed ? 0.0f : 1.0f;
		}

		float Height(int first, int end) const {
			float height = (end - first) * m_Pitch;
			for (const auto& fold : m_Folds) {
				if (fold.Row < first || fold.End > end) continue;
				const float body = Height(fold.Row + 1, fold.End);
				height += std::round(body * EditorUI::FoldoutDetail::Ease(fold.Phase)) - (fold.End - fold.Row - 1) * m_Pitch;
				first = fold.End;
			}
			return height;
		}

		template<typename DrawRow>
		void Draw(const DrawRow& drawRow) const {
			const auto drawRun = [&](int first, int end) {
				if (first >= end) return;
				ImGuiListClipper clipper;
				clipper.Begin(end - first, m_Pitch);
				while (clipper.Step())
					for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
						drawRow(first + i);
			};
			const auto drawRange = [&](auto& self, int first, int end) -> void {
				for (const auto& fold : m_Folds) {
					if (fold.Row < first || fold.End > end) continue;
					drawRun(first, fold.Row + 1);
					const EditorUI::FoldoutHeader body{true, false, EditorUI::FoldoutDetail::Ease(fold.Phase)};
					if (body.BeginBody(Height(fold.Row + 1, fold.End))) {
						self(self, fold.Row + 1, fold.End);
						EditorUI::EndFoldout();
					}
					first = fold.End;
				}
				drawRun(first, end);
			};
			drawRange(drawRange, 0, m_Count);
		}

	private:
		std::span<const SceneHierarchyState::Fold> m_Folds;
		int m_Count;
		float m_Pitch;
	};
}

#include "Gui/AssetBrowser.hpp"
#include "Gui/EditorShortcuts.hpp"
#include <imgui.h>
#include <algorithm>

namespace Funke {
	void AssetBrowser::ClearAssetSelection() {
		ResetBoxSelection();
		m_SelectedPath.clear();
		m_SelectedPaths.Set({});
		m_LastSelectionIndex = -1;
		m_PressedPath.clear();
#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS)
		ClearExternalFileDrag();
#endif
		m_SelectionActivated = false;
		CancelRename();
	}

	void AssetBrowser::ResetBoxSelection(bool restoreSelection) {
		if (m_BoxSelection.ActiveId == 0) return;
		if (restoreSelection) {
			m_SelectedPaths.Set(std::move(m_BoxSelection.InitialPaths));
			m_SelectedPath = std::move(m_BoxSelection.InitialPath);
			m_LastSelectionIndex = m_BoxSelection.InitialIndex;
			m_SelectionActivated = true;
		}
		if (ImGui::GetCurrentContext() && ImGui::GetActiveID() == m_BoxSelection.ActiveId) {
			ImGui::ClearActiveID();
		}
		m_BoxSelection = {};
	}

	bool AssetBrowser::IsPathSelected(const std::string& path) const {
		if (m_SelectedPaths.Empty()) {
			return m_SelectedPath == path;
		}
		return m_SelectedPaths.Contains(path);
	}

	bool AssetBrowser::IsPathInCutClipboard(const std::string& path) const {
		if (!m_AssetClipboardCut) return false;
		return m_AssetClipboardPaths.Contains(path);
	}

	std::vector<std::string> AssetBrowser::GetSelectedPaths() const {
		if (!m_SelectedPaths.Empty()) {
			return m_SelectedPaths.Values();
		}

		if (!m_SelectedPath.empty()) {
			return { m_SelectedPath };
		}

		return {};
	}

	void AssetBrowser::SetSingleSelection(const std::string& path, int index) {
		m_SelectedPath = path;
		m_SelectedPaths.Set({ path });
		m_LastSelectionIndex = index;
	}

	void AssetBrowser::ToggleSelection(const std::string& path, int index) {
		if (m_SelectedPaths.Remove(path)) {
			if (m_SelectedPath == path) {
				m_SelectedPath = m_SelectedPaths.Empty() ? std::string() : m_SelectedPaths.Values().back();
			}
		}
		else {
			m_SelectedPaths.Append(path);
			m_SelectedPath = path;
		}

		m_LastSelectionIndex = index;
	}

	void AssetBrowser::SelectRange(int index) {
		if (m_VisibleEntryPaths.empty()) {
			return;
		}

		if (m_LastSelectionIndex < 0 || m_LastSelectionIndex >= static_cast<int>(m_VisibleEntryPaths.size())) {
			SetSingleSelection(m_VisibleEntryPaths[static_cast<std::size_t>(index)], index);
			return;
		}

		const int first = std::min(m_LastSelectionIndex, index);
		const int last = std::max(m_LastSelectionIndex, index);
		m_SelectedPaths.Set({m_VisibleEntryPaths.begin() + first, m_VisibleEntryPaths.begin() + last + 1});
		m_SelectedPath = m_VisibleEntryPaths[static_cast<std::size_t>(index)];
	}

	void AssetBrowser::HandleAssetShortcuts() {
		if (m_IsRenaming || ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive()) {
			return;
		}

		const ImGuiIO& io = ImGui::GetIO();
		if (io.KeyShift && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper
			&& ImGui::IsKeyPressed(ImGuiKey_F, false)) {
			CreateFolder(m_CurrentDirectory);
			return;
		}
		if (EditorShortcuts::IsDeletePressed()) {
			RequestDeleteSelectedAssets();
			return;
		}

		if (ImGui::IsKeyChordPressed(EditorShortcuts::k_NavigateUp)) {
			NavigateUp();
			return;
		}

		if (EditorShortcuts::IsOpenAssetPressed()) {
			if (!m_SelectedPath.empty()) {
				OpenAssetPath(m_SelectedPath);
			}
			return;
		}

		// Arrow keys: Left = previous tile (one step lower in the row-major
		// visible list), Right = next tile. Matches the visual layout — the
		// arrow direction equals the direction the selection moves.
		if (!io.KeyCtrl && !io.KeyShift && !io.KeyAlt && !io.KeySuper
			&& !m_VisibleEntryPaths.empty()) {
			const int count = static_cast<int>(m_VisibleEntryPaths.size());
			const bool left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true);
			const bool right = ImGui::IsKeyPressed(ImGuiKey_RightArrow, true);
			if (!left && !right) return;
			const auto tile = m_GridPathToTile.find(m_SelectedPath);
			const int currentIndex = tile == m_GridPathToTile.end() ? -1
				: m_GridTiles[static_cast<std::size_t>(tile->second)].EntryIndex;

			auto select = [&](int index) {
				if (index < 0) index = 0;
				if (index >= count) index = count - 1;
				SetSingleSelection(m_VisibleEntryPaths[static_cast<std::size_t>(index)], index);
				m_SelectionActivated = true;
			};

			select(currentIndex < 0 ? 0 : currentIndex + (left ? -1 : 1));
			return;
		}

		if (!io.KeyCtrl) {
			return;
		}

		if (ImGui::IsKeyPressed(ImGuiKey_X)) {
			CopySelectedAssets(true);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_C)) {
			CopySelectedAssets(false);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_V)) {
			PasteAssets();
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_D)) {
			DuplicateSelectedAssets();
		}
	}
}

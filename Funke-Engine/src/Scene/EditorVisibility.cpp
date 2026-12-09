#include "pch.hpp"
#include "Scene/EditorVisibility.hpp"

namespace Funke {
	namespace {
		bool s_FilterActive = false;
	}

	bool EditorVisibility::IsFilterActive() { return s_FilterActive; }
	void EditorVisibility::SetFilterActive(bool active) { s_FilterActive = active; }

	EditorVisibility::FilterScope::FilterScope(bool active) : m_Previous(s_FilterActive) { s_FilterActive = active; }
	EditorVisibility::FilterScope::~FilterScope() { s_FilterActive = m_Previous; }
}

#pragma once
#include "WidgetTree.hpp"

namespace Funke::UI {
	enum class SceneAction : uint32_t { CanUndo, CanRedo, Undo, Redo, Save };
	enum class EditResult : int { Unavailable = -1, Invalid = -2, Stale = -3, Conflict = -4, Failed = -5, Unchanged = 0, Applied = 1 };

	struct EditorSelection {
		uint64_t Owner = 0, WidgetId = 0;
		uint32_t Dirty = 0;
	};
	struct CanvasSettings {
		uint64_t Owner = 0, Session = 0, Generation = 0, Revision = 0;
		float Width = 480, Height = 270;
		Theme Palette;
		Scaling Scale;
	};

	// Owner is a persistent entity ID. Revision zero means the entity has no canvas.
	FUNKE_UI_API bool GetEditorSelection(EditorSelection& selection);
	FUNKE_UI_API EditResult ReadCanvas(uint64_t owner, CanvasSettings& settings, WidgetTree& tree);
	FUNKE_UI_API EditResult CommitCanvas(CanvasSettings& settings, std::span<const Widget> widgets,
		std::string_view labels, const char* label, bool remove = false);
	FUNKE_UI_API bool RunSceneAction(SceneAction action);
}

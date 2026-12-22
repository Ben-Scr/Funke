#pragma once
#include "Undo/EditCommand.hpp"
#include "Scene/EditorTool.hpp"

#include <cstdint>
#include <string>

namespace Funke {

	// One brush stroke on a cell-based component (Scene/EditorTool.hpp). Holds only the changed cells with
	// their previous and new values; the component's own tool applier writes them back, so no second copy
	// of the component's data exists. Resolved by persistent id and serialized component name.
	class EditorToolEditCommand : public EditCommand {
	public:
		EditorToolEditCommand(uint64_t persistentId, std::string componentName, EditorCellChangeSet changes, std::string label)
			: m_PersistentId(persistentId), m_ComponentName(std::move(componentName)),
			  m_Changes(std::move(changes)), m_Label(std::move(label)) {}

		void Undo(Scene& scene) override { Apply(scene, false); }
		void Redo(Scene& scene) override { Apply(scene, true); }
		const char* Name() const override { return "Brush"; }
		std::string Label() const override { return m_Label; }

		const EditorCellChangeSet& GetChanges() const { return m_Changes; }

	private:
		void Apply(Scene& scene, bool after);

		uint64_t m_PersistentId = 0;
		std::string m_ComponentName;
		EditorCellChangeSet m_Changes;
		std::string m_Label;
	};

	// Ends the stroke (at `world`, or cancelled when null). When cells changed, marks the entity's scene dirty
	// (a prefab edit scene included), sets outScene and returns the single undo step for the whole stroke.
	std::unique_ptr<EditorToolEditCommand> CommitEditorToolStroke(EditorToolStroke& stroke, const Vec2* world,
		const std::string& componentDisplayName, Scene*& outScene);
}

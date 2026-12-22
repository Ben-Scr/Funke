#include <pch.hpp>
#include "Undo/EditorToolEditCommand.hpp"

#include "Scene/Scene.hpp"

#include <stdexcept>

namespace Funke {

	void EditorToolEditCommand::Apply(Scene& scene, bool after) {
		if (!EditorTools::ApplyChanges(scene, m_PersistentId, m_ComponentName, m_Changes, after)) {
			// Package unloaded or entity/component removed outside the history; leave the step in place.
			throw std::runtime_error("the entity or its '" + m_ComponentName + "' brush tool is no longer available");
		}
	}

	std::unique_ptr<EditorToolEditCommand> CommitEditorToolStroke(EditorToolStroke& stroke, const Vec2* world,
		const std::string& componentDisplayName, Scene*& outScene) {
		outScene = nullptr;
		if (!stroke.IsActive()) return nullptr;
		Entity entity = stroke.GetEntity();
		const std::string componentName = stroke.GetComponentName();
		const EditorBrushMode mode = stroke.GetBrush().Mode;
		EditorCellChangeSet changes = world ? stroke.End(*world) : stroke.Cancel();
		Scene* scene = entity.GetScene();
		if (!scene || !entity.IsValid() || changes.Empty()) return nullptr;
		scene->MarkDirty();
		const uint64_t id = scene->GetEntityPersistentID(entity.GetHandle());
		if (id == 0) return nullptr;
		outScene = scene;
		const std::size_t count = changes.Size();
		std::string label = std::string(EditorTools::GetModeLabel(mode)) + " " + componentDisplayName
			+ " (" + std::to_string(count) + (count == 1 ? " cell)" : " cells)");
		return std::make_unique<EditorToolEditCommand>(id, componentName, std::move(changes), std::move(label));
	}
}

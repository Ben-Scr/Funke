#include "pch.hpp"
#include "Scene/EditorTool.hpp"

#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"

#include <cstring>

namespace Funke {

	std::size_t EditorCellChangeSet::Touch(Vec2Int cell, bool occupied, const void* value) {
		const auto [it, inserted] = m_Index.try_emplace(Key(cell), static_cast<uint32_t>(m_Cells.size()));
		if (!inserted) return it->second;

		m_Cells.push_back(cell);
		m_BeforeOccupied.push_back(occupied ? 1 : 0);
		m_AfterOccupied.push_back(occupied ? 1 : 0);
		const std::size_t offset = m_BeforeValues.size();
		m_BeforeValues.resize(offset + m_ValueSize);
		m_AfterValues.resize(offset + m_ValueSize);
		if (value && m_ValueSize > 0) {
			std::memcpy(m_BeforeValues.data() + offset, value, m_ValueSize);
			std::memcpy(m_AfterValues.data() + offset, value, m_ValueSize);
		}
		return it->second;
	}

	void EditorCellChangeSet::SetAfter(std::size_t index, bool occupied, const void* value) {
		if (index >= m_Cells.size()) return;
		m_AfterOccupied[index] = occupied ? 1 : 0;
		if (value && m_ValueSize > 0) {
			std::memcpy(m_AfterValues.data() + index * m_ValueSize, value, m_ValueSize);
		}
	}

	bool EditorCellChangeSet::IsUnchanged(std::size_t index) const {
		const bool before = m_BeforeOccupied[index] != 0;
		if (before != (m_AfterOccupied[index] != 0)) return false;
		// Two empty cells are equal whatever stale value bytes their slots hold.
		if (!before) return true;
		return std::memcmp(GetValue(index, false), GetValue(index, true), m_ValueSize) == 0;
	}

	void EditorCellChangeSet::Compact() {
		std::size_t write = 0;
		for (std::size_t read = 0; read < m_Cells.size(); ++read) {
			if (IsUnchanged(read)) continue;
			if (write != read) {
				m_Cells[write] = m_Cells[read];
				m_BeforeOccupied[write] = m_BeforeOccupied[read];
				m_AfterOccupied[write] = m_AfterOccupied[read];
				if (m_ValueSize > 0) {
					std::memcpy(m_BeforeValues.data() + write * m_ValueSize, m_BeforeValues.data() + read * m_ValueSize, m_ValueSize);
					std::memcpy(m_AfterValues.data() + write * m_ValueSize, m_AfterValues.data() + read * m_ValueSize, m_ValueSize);
				}
			}
			++write;
		}
		m_Cells.resize(write);
		m_BeforeOccupied.resize(write);
		m_AfterOccupied.resize(write);
		m_BeforeValues.resize(write * m_ValueSize);
		m_AfterValues.resize(write * m_ValueSize);
		m_BeforeValues.shrink_to_fit();
		m_AfterValues.shrink_to_fit();
		m_Index.clear();
		for (std::size_t i = 0; i < m_Cells.size(); ++i) m_Index.emplace(Key(m_Cells[i]), static_cast<uint32_t>(i));
	}

	void EditorCellChangeSet::Clear() {
		m_Cells.clear();
		m_BeforeOccupied.clear();
		m_AfterOccupied.clear();
		m_BeforeValues.clear();
		m_AfterValues.clear();
		m_Index.clear();
	}

	bool EditorToolStroke::Begin(Entity entity, const ComponentInfo& info, const EditorBrush& brush, Vec2 world,
		bool shift, bool ctrl, bool alt) {
		if (m_Active) Cancel();
		if (!entity.IsValid() || !info.editorTool.IsValid()) return false;

		m_Active = true;
		m_Entity = entity;
		m_Hooks = info.editorTool;
		m_ComponentName = info.serializedName;
		m_Brush = brush;
		m_Changes = EditorCellChangeSet(m_Hooks.ValueSize);
		m_Input = {};
		m_Input.StrokeStart = world;
		m_Input.Previous = world;
		m_Input.Shift = shift;
		m_Input.Ctrl = ctrl;
		m_Input.Alt = alt;
		Send(EditorToolPhase::Press, world);
		return true;
	}

	void EditorToolStroke::Send(EditorToolPhase phase, Vec2 world) {
		if (!m_Entity.IsValid()) return;
		m_Input.Phase = phase;
		m_Input.World = world;
		m_Hooks.Stroke(m_Entity, m_Input, m_Brush, m_Changes);
		m_Input.Previous = world;
	}

	void EditorToolStroke::Move(Vec2 world) {
		if (!m_Active || world == m_Input.Previous) return;
		Send(EditorToolPhase::Drag, world);
	}

	EditorCellChangeSet EditorToolStroke::Finish(EditorToolPhase phase, Vec2 world) {
		if (!m_Active) return EditorCellChangeSet{};
		Send(phase, world);
		m_Active = false;
		m_Entity = Entity::Null;
		m_Changes.Compact();
		EditorCellChangeSet result = std::move(m_Changes);
		m_Changes = EditorCellChangeSet{};
		return result;
	}

	EditorCellChangeSet EditorToolStroke::End(Vec2 world) { return Finish(EditorToolPhase::Release, world); }
	EditorCellChangeSet EditorToolStroke::Cancel() { return Finish(EditorToolPhase::Cancel, m_Input.Previous); }

	namespace EditorTools {

		const ComponentInfo* FindToolComponent(Entity entity) {
			if (!entity.IsValid()) return nullptr;
			const ComponentInfo* found = nullptr;
			SceneManager::GetComponentRegistryOrBuiltIn().ForEachComponentInfoInRegistrationOrder(
				[&](const ComponentInfo& info) {
					if (!found && info.editorTool.IsValid() && info.has && info.has(entity)) found = &info;
				});
			return found;
		}

		bool ApplyChanges(Scene& scene, uint64_t persistentId, std::string_view componentName,
			const EditorCellChangeSet& changes, bool after) {
			const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName(componentName);
			if (!info || !info->editorTool.IsValid() || info->editorTool.ValueSize != changes.GetValueSize()) return false;
			EntityHandle handle = entt::null;
			if (!scene.TryResolveEntityRef(persistentId, handle) || !scene.IsValid(handle)) return false;
			Entity entity = scene.GetEntity(handle);
			if (!info->has || !info->has(entity)) return false;
			info->editorTool.Apply(entity, changes, after);
			scene.MarkDirty();
			return true;
		}

		const char* GetModeLabel(EditorBrushMode mode) {
			switch (mode) {
			case EditorBrushMode::Paint: return "Paint";
			case EditorBrushMode::Erase: return "Erase";
			case EditorBrushMode::Rectangle: return "Rectangle";
			}
			return "Paint";
		}
	}

} // namespace Funke

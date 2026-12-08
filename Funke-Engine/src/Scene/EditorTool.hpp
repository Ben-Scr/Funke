#pragma once

#include "Collections/Color.hpp"
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"
#include "Scene/Entity.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Editor brush tools for cell-based components (tilemaps). A package supplies the stroke logic and an
// applier; the editor routes Scene-view input and wraps each stroke's change set in one undo step.
namespace Funke {

	class Scene;
	struct ComponentInfo;

	enum class EditorBrushMode : uint8_t { Paint, Erase, Rectangle };
	enum class EditorToolPhase : uint8_t { Press, Drag, Release, Cancel };

	struct EditorBrush {
		EditorBrushMode Mode = EditorBrushMode::Paint;
		// Asset GUID; 0 lets the component use its own fallback.
		uint64_t Texture = 0;
		Color Tint = Color::White();
	};

	struct EditorToolInput {
		EditorToolPhase Phase = EditorToolPhase::Press;
		Vec2 World{ 0.0f, 0.0f };
		// Pointer position of the previous event, so fast drags can fill the cells in between.
		Vec2 Previous{ 0.0f, 0.0f };
		Vec2 StrokeStart{ 0.0f, 0.0f };
		bool Shift = false;
		bool Ctrl = false;
		bool Alt = false;
	};

	struct EditorToolPreview {
		Vec2 Hover{ 0.0f, 0.0f };
		bool Hovering = false;
		bool StrokeActive = false;
		Vec2 StrokeStart{ 0.0f, 0.0f };
	};

	// Changed cells of one stroke: the state before the first change and the latest state, as opaque
	// fixed-size values. Only cells whose final state differs from their original state survive Compact.
	class FUNKE_API EditorCellChangeSet {
	public:
		explicit EditorCellChangeSet(uint32_t valueSize = 0) : m_ValueSize(valueSize) {}

		uint32_t GetValueSize() const { return m_ValueSize; }
		std::size_t Size() const { return m_Cells.size(); }
		bool Empty() const { return m_Cells.empty(); }

		// Returns the cell's slot; the before-state is kept from the first call of the stroke.
		std::size_t Touch(Vec2Int cell, bool occupied, const void* value);
		void SetAfter(std::size_t index, bool occupied, const void* value);
		// Drops cells whose final state equals their original state (painted the same tile, erased empty).
		void Compact();
		void Clear();

		Vec2Int GetCell(std::size_t index) const { return m_Cells[index]; }
		bool IsOccupied(std::size_t index, bool after) const { return (after ? m_AfterOccupied : m_BeforeOccupied)[index] != 0; }
		const std::byte* GetValue(std::size_t index, bool after) const {
			return (after ? m_AfterValues : m_BeforeValues).data() + index * m_ValueSize;
		}
		bool Contains(Vec2Int cell) const { return m_Index.contains(Key(cell)); }

	private:
		static uint64_t Key(Vec2Int cell) {
			return (static_cast<uint64_t>(static_cast<uint32_t>(cell.x)) << 32) | static_cast<uint32_t>(cell.y);
		}
		bool IsUnchanged(std::size_t index) const;

		uint32_t m_ValueSize = 0;
		std::vector<Vec2Int> m_Cells;
		std::vector<uint8_t> m_BeforeOccupied;
		std::vector<uint8_t> m_AfterOccupied;
		std::vector<std::byte> m_BeforeValues;
		std::vector<std::byte> m_AfterValues;
		std::unordered_map<uint64_t, uint32_t> m_Index;
	};

	struct EditorToolHooks {
		// Applies one pointer event to the live component and records every changed cell in `changes`.
		void (*Stroke)(Entity, const EditorToolInput&, const EditorBrush&, EditorCellChangeSet&) = nullptr;
		// Writes the before (after = false) or after state of a recorded change set back (undo/redo).
		void (*Apply)(Entity, const EditorCellChangeSet&, bool after) = nullptr;
		// Optional hover/rectangle overlay, called inside the Editor View gizmo pass.
		void (*DrawPreview)(Entity, const EditorBrush&, const EditorToolPreview&) = nullptr;
		uint32_t ValueSize = 0;

		bool IsValid() const { return Stroke && Apply && ValueSize > 0; }
	};

	// One brush stroke from press to release. Shared by the editor viewport, the editor console command
	// and package tests so all of them produce the same change set.
	// Members are exported one by one: a class-wide export would emit the implicit constructor (and its
	// Entity::Null reference) in every engine TU, which breaks the core-only DLL that has no Scene sources.
	class EditorToolStroke {
	public:
		FUNKE_API bool Begin(Entity entity, const ComponentInfo& info, const EditorBrush& brush, Vec2 world,
			bool shift = false, bool ctrl = false, bool alt = false);
		FUNKE_API void Move(Vec2 world);
		// Finishes the stroke and returns its compacted change set (empty when nothing changed).
		FUNKE_API EditorCellChangeSet End(Vec2 world);
		// Ends a stroke without a final pointer position; changes already applied are still returned.
		FUNKE_API EditorCellChangeSet Cancel();

		bool IsActive() const { return m_Active; }
		const EditorBrush& GetBrush() const { return m_Brush; }
		Vec2 GetStart() const { return m_Input.StrokeStart; }
		Entity GetEntity() const { return m_Entity; }
		const std::string& GetComponentName() const { return m_ComponentName; }

	private:
		void Send(EditorToolPhase phase, Vec2 world);
		EditorCellChangeSet Finish(EditorToolPhase phase, Vec2 world);

		bool m_Active = false;
		Entity m_Entity = Entity::Null;
		EditorToolHooks m_Hooks;
		std::string m_ComponentName;
		EditorBrush m_Brush;
		EditorToolInput m_Input;
		EditorCellChangeSet m_Changes;
	};

	namespace EditorTools {
		// First component of the entity with a valid brush tool, or nullptr.
		FUNKE_API const ComponentInfo* FindToolComponent(Entity entity);
		// Applies a recorded change set by persistent entity id and serialized component name and marks the
		// scene dirty. False when the entity, the component or its tool is gone (e.g. package unloaded).
		FUNKE_API bool ApplyChanges(Scene& scene, uint64_t persistentId, std::string_view componentName,
			const EditorCellChangeSet& changes, bool after);
		FUNKE_API const char* GetModeLabel(EditorBrushMode mode);
	}

} // namespace Funke

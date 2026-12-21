#pragma once
#include "Undo/EditCommand.hpp"
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace Funke {
	class Scene;

	// Commands are recorded after their changes have been applied.
	class UndoStack {
	public:
		UndoStack() = default;
		UndoStack(UndoStack&&) noexcept = default;
		UndoStack& operator=(UndoStack&&) noexcept = default;
		UndoStack(const UndoStack&) = delete;
		UndoStack& operator=(const UndoStack&) = delete;
		void Push(std::unique_ptr<EditCommand> command);
		void PushLinked(UndoStack& other, std::unique_ptr<EditCommand> command);
		// Undo/Redo return the affected command's Label() (empty if nothing to do),
		// so the caller can surface it in the toast.
		std::string Undo(Scene& scene);
		std::string Redo(Scene& scene);
		void Clear();
		void RequireRecovery(std::shared_ptr<EditCommand> command, std::string reason);
		bool Recover(Scene& scene);
		bool NeedsRecovery() const { return m_State && !m_State->RecoveryReason.empty(); }
		const std::string& RecoveryReason() const { return m_State->RecoveryReason; }

		bool CanUndo(std::string* reason = nullptr) const;
		bool CanRedo(std::string* reason = nullptr) const;
		bool HasHistory() const { return m_State && (!m_State->Undo.empty() || !m_State->Redo.empty()); }
		// Label() of the step Undo or Redo would apply next; empty when there is none (menus show "Undo <label>").
		std::string PeekUndoLabel() const { return m_State && !m_State->Undo.empty() ? m_State->Undo.back().Command->Label() : std::string(); }
		std::string PeekRedoLabel() const { return m_State && !m_State->Redo.empty() ? m_State->Redo.back().Command->Label() : std::string(); }
		bool PeekUndoChangesScene() const { return !m_State || m_State->Undo.empty() || m_State->Undo.back().Command->ChangesScene(); }
		bool PeekRedoChangesScene() const { return !m_State || m_State->Redo.empty() || m_State->Redo.back().Command->ChangesScene(); }
		const std::string& GetLastError() const { return m_LastError; }
		// RestoreError::Code() of the last failed Undo/Redo; empty for other failures.
		const std::string& GetLastErrorCode() const { return m_LastErrorCode; }

	private:
		// Oldest entries drop past this depth; per-drag/per-edit churn would
		// otherwise make the history an unbounded memory sink.
		static constexpr std::size_t k_MaxDepth = 256;

		struct State;
		struct Entry {
			std::shared_ptr<EditCommand> Command;
			std::weak_ptr<State> Partner;
			bool Linked = false;
			std::string PartnerName;
		};
		struct State {
			std::weak_ptr<Scene> Owner;
			std::string OwnerName;
			std::shared_ptr<EditCommand> RecoveryCommand;
			std::string RecoveryReason;
			std::vector<Entry> Undo;
			std::vector<Entry> Redo;
		};
		friend class SceneUndoHistory;
		void BindScene(const std::shared_ptr<Scene>& scene);
		static bool CanApply(const std::shared_ptr<State>& state, bool redo, std::string* reason);
		std::string Apply(Scene& scene, bool redo);
		std::shared_ptr<State> m_State = std::make_shared<State>();
		std::string m_LastError;
		std::string m_LastErrorCode;
	};

	class SceneUndoHistory {
	public:
		UndoStack& ForScene(const std::shared_ptr<Scene>& scene);
		UndoStack Take(const std::shared_ptr<Scene>& scene);
		void Restore(const std::shared_ptr<Scene>& scene, UndoStack stack);
		std::vector<std::string> Retain(std::span<const std::weak_ptr<Scene>> scenes);
		bool HasHistory(const Scene* scene) const;
		void Forget(const Scene* scene);
		void Clear();

	private:
		// Ownership distinguishes replacement scenes even when names, IDs or addresses are reused.
		std::map<std::weak_ptr<Scene>, UndoStack, std::owner_less<std::weak_ptr<Scene>>> m_Stacks;
	};
}

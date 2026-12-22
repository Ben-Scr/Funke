#pragma once
#include <string>
#include <memory>
#include <stdexcept>

namespace Funke {
	class Scene;
	class EditCommand;

	// A command that refuses or fails to restore a state. Code is machine-readable (Editor Bridge):
	// package_unloaded, package_version_mismatch and restore_rejected leave the scene untouched;
	// restore_failed means the scene was rolled back to its state before the attempt; recovery_required
	// means that rollback failed too and Recovery brings the scene back once its cause is fixed.
	class RestoreError : public std::runtime_error {
	public:
		RestoreError(std::string code, const std::string& message, std::shared_ptr<EditCommand> recovery = nullptr)
			: std::runtime_error(message), m_Code(std::move(code)), m_Recovery(std::move(recovery)) {}
		const std::string& Code() const { return m_Code; }
		const std::shared_ptr<EditCommand>& Recovery() const { return m_Recovery; }

	private:
		std::string m_Code;
		std::shared_ptr<EditCommand> m_Recovery;
	};

	// One reversible editor action, pushed onto the UndoStack already applied
	// (direct manipulations record after the fact, so there is no Execute — Redo
	// re-applies the post-edit state). Commands store stable persistent ids, not
	// raw EntityHandles, so they survive handle recycling; the owning stack passes
	// the live context scene at apply time.
	class EditCommand {
	public:
		virtual ~EditCommand() = default;

		virtual bool IsAvailable() const { return true; }
		virtual std::string GetUnavailableReason() const { return "The command's scene is no longer available."; }
		virtual void RebindScene(const std::weak_ptr<Scene>&, const std::shared_ptr<Scene>&) {}
		virtual void Undo(Scene& scene) = 0;
		virtual void Redo(Scene& scene) = 0;

		// Fold a follow-on edit into this one when both are the same continuous
		// gesture (e.g. successive keystrokes on one inspector field) so the stack
		// keeps a single entry. Default keeps them separate.
		virtual bool TryMergeWith(const EditCommand& next) { (void)next; return false; }

		virtual const char* Name() const { return "Edit"; }
		// False for steps that change only asset files (an animation clip), so undoing them leaves the scene saved.
		virtual bool ChangesScene() const { return true; }
		// Human-readable action shown in the undo/redo toast (no "Undo:" prefix).
		virtual std::string Label() const { return Name(); }
	};
}

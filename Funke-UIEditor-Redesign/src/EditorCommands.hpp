#pragma once
// Undo steps of the shell on top of the editor's own commands (Funke-EditorCore/src/Undo): several commands as one step,
// and a command under the label the Edit menu shows ("Move Crate").
#include "Undo/EditCommand.hpp"

#include <memory>
#include <string>
#include <vector>

namespace Funke::UIEditor {
	class CompositeCommand final : public EditCommand {
	public:
		CompositeCommand(std::string label, std::vector<std::unique_ptr<EditCommand>> steps)
			: m_Label(std::move(label)), m_Steps(std::move(steps)) {}
		void Undo(Scene& scene) override { for (auto it = m_Steps.rbegin(); it != m_Steps.rend(); ++it) (*it)->Undo(scene); }
		void Redo(Scene& scene) override { for (auto& step : m_Steps) step->Redo(scene); }
		const char* Name() const override { return "Edit"; }
		std::string Label() const override { return m_Label; }
		bool Empty() const { return m_Steps.empty(); }

	private:
		std::string m_Label;
		std::vector<std::unique_ptr<EditCommand>> m_Steps;
	};

	inline std::unique_ptr<EditCommand> Labeled(std::string label, std::unique_ptr<EditCommand> command) {
		if (!command) return nullptr;
		std::vector<std::unique_ptr<EditCommand>> steps;
		steps.push_back(std::move(command));
		return std::make_unique<CompositeCommand>(std::move(label), std::move(steps));
	}
}

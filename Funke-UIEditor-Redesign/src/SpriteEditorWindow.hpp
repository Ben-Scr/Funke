#pragma once
#include <FunkeUIKit.hpp>

#include <functional>
#include <string>

namespace Funke::UIEditor { class EditorContext; }

namespace Funke::UIEditor::SpriteEditorWindow {
	bool Open(EditorContext& context, const std::string& path, const UI::Kit::Palette& palette, float scale);
	void Update(float dt, const UI::Kit::Palette& palette, float scale);
	bool HasUnsavedChanges();
	bool SaveChanges();
	bool ConfirmClose(std::function<void()> proceed);
	void Shutdown();
	bool RunCommand(std::string_view command);
}

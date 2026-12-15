#pragma once

#include "Scripting/NativeScript.hpp"
#include "Scripting/ScriptEditorGui.hpp"

namespace Funke {
	class NativeEditorWindow : public NativeScript {
	public:
		virtual void OnGUI(const EditorGuiBackend& gui) = 0;
	};
}

#define REGISTER_EDITOR_WINDOW(ClassName) FNK_REGISTER_SCRIPT_IMPL(ClassName, __COUNTER__, "cpp:window:")

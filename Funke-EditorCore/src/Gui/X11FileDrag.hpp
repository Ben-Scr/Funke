#pragma once

#include <string>

// X11 side of dragging Asset Browser files to other applications (XDND version 5, copy only).
// Runs on a connection and thread of its own, so the editor and SDL keep their event loop.
// Documentation: Github-Docs/Documentation/Editor/UI-Editor.md (Dragging files out).
namespace Funke::X11FileDrag {

	// True while the left button is held and the cursor is over no window of this process. Main thread only.
	bool IsHeldOverOtherWindow();

	// Offers a text/uri-list until the button is released, Escape is pressed or the receiver finishes.
	// False while an earlier drag still runs or without an X server. Main thread only.
	bool Begin(std::string uriList);

}

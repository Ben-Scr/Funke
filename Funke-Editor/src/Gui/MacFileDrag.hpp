#pragma once

#include <string>
#include <vector>

// AppKit side of dragging Asset Browser files to other applications (MacFileDrag.mm).
// Main thread only, like every AppKit call.
namespace Funke::MacFileDrag {

	bool IsLeftMouseButtonDown();

	// Cursor in screen points; only differences between two calls are meaningful.
	void GetCursorScreenPosition(int& x, int& y);

	// True while the topmost window under the cursor belongs to this process.
	bool IsCursorOverOwnWindow();

	// Starts a copy-only dragging session for the given absolute UTF-8 paths. The session runs
	// asynchronously inside the normal event loop and releases the left mouse button for SDL
	// when it ends. False when no window can host the session or no path converts to a file URL.
	bool Begin(const std::vector<std::string>& absolutePaths);

}

#pragma once
#include "Core/Export.hpp"
#include "Core/Platform.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The OS open, save and folder dialogs for games, as requests that the main loop polls, so the game keeps running while
// a dialog is open. Desktop uses SDL's dialogs (Windows IFileDialog, macOS NSOpenPanel, Linux portal or zenity); Web an
// <input type=file> whose files are copied into the virtual file system under /tmp/funke-picked; iOS and visionOS
// UIDocumentPickerViewController (platform package, Native/UIKitFiles.mm). Android's pickers go through the Java layer
// (C# FilePicker, FileDialog), so this native path reports them unsupported there.
//
// FUNKE_FILE_DIALOG_RESPONSE answers every dialog without showing it, for automated runs: "cancel", or paths
// separated by '|' (a save or folder dialog takes the first).
namespace Funke::FileDialog {

	enum class Kind : int { Open = 0, Save = 1, Folder = 2 };
	enum class Status : int { Pending = 0, Picked = 1, Canceled = 2, Failed = 3, Unknown = 4 };

	struct Request {
		Kind Type = Kind::Open;
		std::vector<Platform::FileFilter> Filters;
		// Open and folder: the folder to start in. Save: folder plus suggested file name, or just the name.
		std::string DefaultPath;
		std::string Title;
		bool Multiple = false;
	};

	// Whether this platform can show the kind of dialog at all.
	FUNKE_API bool IsSupported(Kind kind);
	// 0 when the dialog could not open. The answer arrives later through Poll.
	FUNKE_API uint64_t Show(const Request& request);
	// Main thread. Picked fills paths (UTF-8); every other status leaves them empty.
	FUNKE_API Status Poll(uint64_t id, std::vector<std::string>* paths = nullptr);
	// Forgets a finished request; a pending one keeps its slot until it finishes and is then dropped.
	FUNKE_API void Release(uint64_t id);

	// Platform glue: delivers the answer to a request Show started (any thread). Unknown or released ids are ignored.
	FUNKE_API void Complete(uint64_t id, Status status, std::vector<std::string> paths);

#if defined(FNK_PLATFORM_IOS)
	// Native/UIKitFiles.mm in the iOS platform package. Presents the picker for request id and answers through
	// Complete; false when nothing could be presented. Open copies the files into the app's tmp folder; save and
	// folder answers lie outside the sandbox and stay accessible for the session (security-scoped), and are
	// remembered as bookmarks that RestoreUIKitAccess reopens at the next launch.
	bool ShowUIKit(uint64_t id, const Request& request);
	void RestoreUIKitAccess();
#endif

	// Web: offers the bytes as a browser download named fileName. False elsewhere.
	FUNKE_API bool Download(const std::string& fileName, const uint8_t* data, size_t size, const std::string& mimeType);

	// "Images|png;jpg\nText|txt" (name|pattern per line, patterns as in Platform::FileFilter; dots and stars are
	// dropped, "*" alone means all files) to filters.
	FUNKE_API std::vector<Platform::FileFilter> ParseFilters(std::string_view text);
	// Parses a FUNKE_FILE_DIALOG_RESPONSE value: false for "cancel", else the '|'-separated paths.
	FUNKE_API bool ParseScriptedResponse(std::string_view text, std::vector<std::string>& paths);
}

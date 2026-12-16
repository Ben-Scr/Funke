#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Portable OS services. SDL3 covers most of them; the few Windows paths that
// stay native (shell "select in Explorer") live behind the same calls.
namespace Funke::Platform {

	// ── Paths ───────────────────────────────────────────────────────────

	// Directory of the running executable (the Resources folder inside a macOS bundle). Empty on failure.
	FUNKE_API std::filesystem::path GetExecutableDirectory();
	// Full path of the running executable; empty on Web or failure.
	FUNKE_API std::filesystem::path GetExecutablePath();

	// Writable per-user root for engine data: %LOCALAPPDATA% on Windows, ~/Library/Application Support on Apple,
	// $XDG_DATA_HOME (~/.local/share) on Linux, the app's private storage on Android / Web.
	FUNKE_API std::filesystem::path GetUserDataRoot();

	enum class UserFolder : uint8_t { Home, Desktop, Documents, Downloads, Music, Pictures, Videos };
	// Empty when the platform has no such folder (mobile, Web).
	FUNKE_API std::filesystem::path GetUserFolder(UserFolder folder);

	// ── Shell ───────────────────────────────────────────────────────────

	FUNKE_API bool OpenUrl(const std::string& url);
	// Opens a file with its default application, or a folder in the file manager.
	FUNKE_API bool OpenPath(const std::filesystem::path& path);
	// Folder-opening label: "Open in Explorer", "Open in Finder" or "Open in File Manager".
	FUNKE_API const char* OpenInFileManagerLabel();
	// Shows the file manager with the item selected where supported, else opens its parent folder.
	FUNKE_API bool RevealInFileManager(const std::filesystem::path& path);
	// Menu label for RevealInFileManager: "Show in Explorer", "Reveal in Finder" or "Show in File Manager".
	FUNKE_API const char* RevealInFileManagerLabel();

	// ── Dialogs ─────────────────────────────────────────────────────────

	enum class MessageBoxKind : uint8_t { Info, Warning, Error };
	// Blocking; works before any window exists.
	FUNKE_API void ShowMessageBox(MessageBoxKind kind, const std::string& title, const std::string& message);
	// Blocking yes/no prompt; returns true for yes.
	FUNKE_API bool ShowConfirmDialog(MessageBoxKind kind, const std::string& title, const std::string& message,
		const std::string& yesLabel = "Yes", const std::string& noLabel = "No");

	// Empty optional when the user cancelled. The callback may run on any thread; SDL needs the main
	// thread to keep pumping events while the dialog is open.
	using PathPickedFn = std::function<void(std::optional<std::filesystem::path>)>;
	FUNKE_API void PickFolderAsync(PathPickedFn onPicked, const std::filesystem::path& defaultLocation = {},
		const std::string& title = {});
	// Blocks the calling (main) thread until the dialog closes, pumping OS events meanwhile.
	FUNKE_API std::optional<std::filesystem::path> PickFolder(const std::filesystem::path& defaultLocation = {},
		const std::string& title = {});

	// Pattern lists extensions without dots, ';'-separated: "anim", "png;jpg".
	struct FileFilter {
		std::string Name;
		std::string Pattern;
	};
	// "Save as" dialog. defaultPath is folder + suggested file name. The OS does not append the filter's extension
	// everywhere, so callers enforce it.
	FUNKE_API void SaveFileAsync(PathPickedFn onPicked, const std::filesystem::path& defaultPath = {},
		const std::vector<FileFilter>& filters = {}, const std::string& title = {});

	// ── Environment ─────────────────────────────────────────────────────

	// BCP 47 tag of the user's first preferred locale ("de-DE", "en"); empty when unknown.
	FUNKE_API std::string GetPreferredLocale();
	// Empty optional when the OS exposes no theme preference.
	FUNKE_API std::optional<bool> IsSystemDarkTheme();
	FUNKE_API int GetLogicalCpuCount();
	FUNKE_API int GetSystemRamMiB();
	// Resident memory (working set) of this process in MiB; 0 when the platform does not report it.
	FUNKE_API float GetProcessMemoryMiB();

	// Whole-process memory; a 0 field means the platform does not report it.
	// Resident: physical pages in use now (Windows working set, Linux/Android VmRSS, Apple resident_size).
	// Private: memory only this process owns (Windows private commit, Linux/Android resident anonymous plus
	// swapped pages RssAnon + VmSwap, Apple phys_footprint). Web reports neither.
	struct ProcessMemory {
		uint64_t ResidentBytes = 0;
		uint64_t PrivateBytes = 0;
	};
	FUNKE_API ProcessMemory QueryProcessMemory();
	// Reads VmRSS, RssAnon and VmSwap ("kB" values) from Linux/Android /proc/self/status text.
	FUNKE_API ProcessMemory ParseProcStatusMemory(std::string_view status);

	// Finder, the Dock and desktop launchers start apps with a minimal PATH. Appends the usual install
	// locations of dotnet, cmake, git and code editors (Homebrew, /usr/local, ~/.dotnet, snap) so child
	// processes find them, and points DOTNET_ROOT at a per-user .NET install. No-op on Windows.
	FUNKE_API void ExtendToolSearchPath();

	// ── Permissions ─────────────────────────────────────────────────────

	enum class PermissionState : uint8_t { Unknown, Pending, Granted, Denied };
	// Asks for an Android runtime permission ("android.permission.READ_MEDIA_AUDIO"); the answer arrives
	// asynchronously, poll GetPermissionState. Every other platform grants immediately.
	// The permission must also be declared in the APK manifest (Android build profile option "permissions").
	FUNKE_API void RequestPermission(const std::string& permission);
	FUNKE_API PermissionState GetPermissionState(const std::string& permission);

	// Android: starts/stops the foreground media service that keeps a backgrounded app playing audio (and shows
	// its "now playing" notification). No-op elsewhere. Use AudioManager::SetPlayInBackground instead of calling this.
	FUNKE_API void SetBackgroundAudioService(bool enabled);
	// Android: frames are on screen, so the activity removes the cover in the launch colour that hides the
	// still-empty (black) game surface. No-op elsewhere; Window::SwapBuffers calls it.
	FUNKE_API void NotifyFramesPresented();

	// ── Media session (Android notification / lock screen / headset buttons) ─────

	enum class MediaCommand : int { None = 0, Play = 1, Pause = 2, Next = 3, Previous = 4, Seek = 5 };
	// What the "now playing" notification shows. rgba (row 0 at top) may be null; no-op off Android.
	FUNKE_API void SetMediaNowPlaying(const std::string& title, const std::string& artist, const std::string& album,
		float durationSeconds, const uint8_t* rgba, int width, int height);
	FUNKE_API void SetMediaPlaybackState(bool playing, float positionSeconds);
	// Buttons pressed in the notification, on the lock screen or on a headset, oldest first. Main thread.
	FUNKE_API MediaCommand PollMediaCommand(float& seekSeconds);
	// Called by the platform glue (any thread).
	FUNKE_API void PushMediaCommand(MediaCommand command, float seekSeconds);

#if defined(FNK_PLATFORM_ANDROID) || defined(FNK_PLATFORM_IOS)
	// Legacy entity fields consume the complete buffer and let SDL handle Return.
	inline constexpr int UntrackedMark = -2;
	struct KeyboardSelection {
		std::string Text;
		int Anchor = 0, Caret = 0; // UTF-8 byte offsets.
		int MarkStart = -1, MarkEnd = -1;
		bool Submit = false, Dismiss = false;
	};
	FUNKE_API void SyncKeyboardField(const void* owner, uint64_t entity, std::string_view text, int anchor, int caret,
		bool multiline = false, int markStart = UntrackedMark, int markEnd = -1);
	FUNKE_API std::optional<KeyboardSelection> PollKeyboardField(const void* owner, uint64_t entity,
		std::string_view text, int anchor, int caret, int markStart = UntrackedMark, int markEnd = -1);
	FUNKE_API void MoveKeyboardArea(int x, int y, int width, int height);
	FUNKE_API void EndKeyboardField(const void* owner);
	void PushKeyboardField(int64_t revision, KeyboardSelection edit);
#if defined(FNK_PLATFORM_IOS)
	void SetUIKitKeyboard(int64_t revision, const KeyboardSelection& field, bool multiline);
#endif
#endif

	enum class TextAction : int { None = 0, Cut = 1, Copy = 2, Paste = 3, SelectAll = 4 };
	enum TextActionFlags : int { TextActionCut = 1, TextActionCopy = 2, TextActionPaste = 4, TextActionSelectAll = 8 };
	// Shows the toolbar above a rect in window pixels. False where there is no system toolbar (desktop uses shortcuts).
	FUNKE_API bool ShowTextActions(int x, int y, int width, int height, int flags);
	FUNKE_API void HideTextActions();
	FUNKE_API TextAction PollTextAction();
	FUNKE_API void PushTextAction(TextAction action);

	// ── Java bridge (Android code that packages ship in the APK) ─────

	// Calls `public static String method(String)` on a Java class through dev.funke.player.FunkeBridge.
	// False when the class or method is missing, it threw, or off Android.
	FUNKE_API bool CallJava(const std::string& className, const std::string& method, const std::string& argument,
		std::string& result);
	// Messages Java posted with FunkeBridge.send(channel, message), oldest first. Main thread.
	FUNKE_API bool PollJavaMessage(std::string& channel, std::string& message);
	// Called by the platform glue (any thread).
	FUNKE_API void PushJavaMessage(std::string channel, std::string message);

	// ── Dynamic libraries ───────────────────────────────────────────────

	// "Pkg.Foo" -> "Pkg.Foo.dll" / "libPkg.Foo.so" / "libPkg.Foo.dylib".
	FUNKE_API std::string SharedLibraryFileName(std::string_view stem);
	FUNKE_API const char* SharedLibraryExtension();

	// Null on failure; *error receives the reason when provided. iOS / Web link packages statically and always fail here.
	FUNKE_API void* LoadSharedLibrary(const std::filesystem::path& path, std::string* error = nullptr);
	FUNKE_API void* GetSharedLibrarySymbol(void* library, const char* name);
	FUNKE_API void UnloadSharedLibrary(void* library);

	// ── Threads ─────────────────────────────────────────────────────────

	// Shows up in debuggers and profilers; no-op where unsupported.
	FUNKE_API void SetCurrentThreadName(const char* name);

}

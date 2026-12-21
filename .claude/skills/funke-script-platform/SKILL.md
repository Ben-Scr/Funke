---
name: funke-script-platform
description: "Application, window and device services in Funke C#, and what differs per platform: Application and Engine info, Window, Cursor, pause and quit, permissions, haptics, notifications, sharing, file picker, location and other phone services, build defines, and the limits of C# on Android, iOS and Web. Use when a script depends on the platform, the window, app lifecycle or a device feature, or when code works on desktop but fails on a phone or in the browser."
---

# Application, window and platform

## Application and engine

```csharp
using Funke;

public class Boot : EntityScript
{
    public override void OnStart()
    {
        Application.TargetFrameRate = 60;
        Print($"{Application.Name} {Application.Version} on {Engine.PlatformName}, {Engine.GraphicsApiName}");
        Print(Application.PersistentDataPath);          // writable save folder

        if (Application.Platform == Platform.Android) Print("phone layout");
        if (Application.IsEditor) Print("running in the editor");
    }

    public override void OnApplicationPaused() => PlayerPrefs.Save();   // app sent to the background
    public override void OnApplicationQuit() => PlayerPrefs.Save();
}
```

- `Application`: `Platform`, `IsEditor`, `IsAutomatedRun`, `ScreenWidth`, `ScreenHeight`, `AspectRatio`, `SafeArea`, `Fps`, `TargetFrameRate`, `VsyncEnabled`, `PersistentDataPath`, `TemporaryCachePath`, `DataPath`, `Name`, `Version`, `Company`, `ClipboardString`, `OpenUrl(url)`, `Quit()`, `Restart()`, `Reload()`. Events: `Started`, `Paused`, `Quitting`, `PlayModeExited`.
- `Engine`: `Version`, `Platform`, `BuildConfiguration` (`Editor`, `Development`, `Release`, `Debug`), `GraphicsApi`, GPU and CPU vendor.
- `Platform` values: `Windows`, `Linux`, `MacOS`, `Android`, `iOS`, `WebGL`, `VisionOS`.
- `Application.Quit()` does nothing useful on Web and should not be offered on phones.
- `ScreenWidth` and `ScreenHeight` are the game's surface (the Game View in the editor), the same space `Input.MousePosition` uses.

## Window and cursor (desktop)

`Window`: `Width`, `Height`, `Title`, `IsFullScreen`, `IsMaximized`, `Position`, `Minimize()`, `Maximize()`, `Restore()`, `Focus()`, events `Resized`, `FocusChanged`. `Cursor`: `Mode` (`Default`, `Locked`), `Visible`, `SetTexture(texture, hotspot)`. Lay out UI against the game surface and `SafeArea`, and react to `Window.Resized`.

## File dialogs and dropped files

`FileDialog` never blocks; callbacks run on the main thread later, and each method has a `Task` variant (`OpenAsync`, `SaveFileAsync`, ...).

```csharp
using Funke;

public class LevelFiles : EntityScript
{
    private static readonly FileFilter[] Levels = { new("Levels", "json") };

    public void Export(byte[] json) => FileDialog.SaveFile(json, "level.json", path => Print(path ?? "canceled"), Levels);
    public void Import() => FileDialog.Open(files => { if (files.Count > 0) Load(files[0].Path); }, Levels);
    private void Load(string path) => Print(System.IO.File.ReadAllText(path));

    public override void OnEnable() => FileDrop.Dropped += OnDropped;
    public override void OnDisable() => FileDrop.Dropped -= OnDropped;
    private void OnDropped(DroppedFiles drop) { if (!drop.TakenByUI) Print(string.Join(", ", drop.Paths)); }
}
```

- `Open`: desktop native dialog (original paths), iOS document picker (copies in tmp), Android document picker (copies in the cache), Web file chooser (copies under `/tmp/funke-picked`; call it from a click). `SaveFile(bytes, ...)`: desktop/iOS dialog then write, Android save screen, Web download. `Save` (a path you write) and `PickFolder` (a path) are desktop and iOS only. For a file or folder to write later on Android too, use `SaveDocument` (`SavedDocument`: `WriteAllText`, `ReadAllBytes`, `OpenWrite`) and `PickFolderAccess` (`PickedFolder`: `ListFiles`, `ReadAllText`, `WriteAllBytes`, `Delete`); store `.Id` and reopen with `SavedDocument.Restore` / `PickedFolder.Restore` (null when gone). Check `CanOpen`, `CanSaveFile`, `CanSavePath`, `CanSaveDocument`, `CanPickFolder`, `CanPickFolderAccess`. None of the document/folder APIs exist on the Web.
- Automated runs: `FUNKE_FILE_DIALOG_RESPONSE=cancel` or `path1|path2` answers every desktop/iOS/web dialog without showing it; on Android `adb push` the same text to `/sdcard/Android/data/<app id>/files/funke-file-dialog-response.txt`.
- `FileDrop.Dropped` (one frame after the drop, with `Paths`, `Position` in mouse space, `OnGameSurface`, `TakenByUI`), `FileDrop.IsHovering`, `HoverPosition`. Funke.UI widgets take drops with `Options.AcceptFiles` or the `FileDropZone` control. Input scripts simulate drops: `{ "at": "1s", "drop": [0.5, 0.5], "files": ["C:/a.png"] }`.

## Compile-time and runtime checks

```csharp
using Funke;

public static class Cheats
{
    public static bool Allowed
    {
        get
        {
#if FUNKE_BUILD_RELEASE
            return false;
#else
            return true;
#endif
        }
    }

    public static bool IsPhone => Application.Platform is Platform.Android or Platform.iOS;
}
```

Build defines: `FUNKE_BUILD_DEBUG`, `FUNKE_BUILD_DEVELOPMENT`, `FUNKE_BUILD_RELEASE`. Use a runtime check on `Application.Platform` for behaviour and `#if` only to strip code from a build. More on defines and platform simulation in the editor: `funke-build-and-ship`.

## Phone services

Every service has an `IsSupported` flag. At present they work on **Android** and report unsupported elsewhere, so always test the flag and provide a fallback.

| Class | Use |
|---|---|
| `Haptics` | `Play(HapticFeedback.Tap | Confirm | Reject | Tick | LongPress | ToggleOn | ToggleOff)`, `Enabled` |
| `Notifications` | `RequestPermission()`, `Schedule(id, title, body, at, repeat)`, `Cancel`, `TryTakeOpened(out id)` |
| `Share` | `Text(text)`, `File(path)` |
| `FilePicker`, `DeviceCamera` | `Pick(onDone, mimeTypes, multiple)`, `PickImages`, `TakePhoto(onDone)` |
| `GeoLocation` | `RequestPermission(onDone)`, `GetCurrent(onDone)`, `Distance(...)` |
| `Biometrics` | `Status`, `Authenticate(title, onDone)` |
| `TextToSpeech` | `Speak(text, language, rate, pitch)`, `Stop()` |
| `WebView` | `Open(url, title, onClosed)` |
| `DeepLinks` | `TryTakeOpened(out url)`, `TryParse` |
| `MediaSession` | lock-screen media controls for a music player |
| `AndroidBridge` | `Call(javaClass, method, argument)` into a package's Java code |

```csharp
using Funke;

public class Feedback : EntityScript
{
    public void OnPickup()
    {
        if (Haptics.IsSupported) Haptics.Play(HapticFeedback.Confirm);
    }

    public void AskForNotifications()
    {
        if (!Notifications.IsSupported) return;
        if (Notifications.PermissionState != PermissionState.Granted) Notifications.RequestPermission();
    }
}
```

Permissions: `Application.RequestPermission("android.permission.…")`, then poll `Application.GetPermissionState(...)` (`Unknown`, `Pending`, `Granted`, `Denied`). The permission must also be declared in the Android build profile. Callbacks from these services arrive on the main thread.

## C# on each platform

| | Desktop | Android | iOS | Web |
|---|---|---|---|---|
| Runtime | .NET 10 with JIT | Mono | Mono interpreter | Mono interpreter |
| Speed of C# | baseline | slower | several times slower | several times slower |
| Culture data | yes | invariant | invariant | invariant |
| Job workers | yes | yes | yes | jobs run sequentially |
| Native C++ scripts | yes | compiled into the player | compiled into the player | compiled into the player |

Consequences:

- Put heavy per-frame work in native C++ (`funke-native-performance`). It is the same speed class on every platform; interpreted C# is not.
- Do not use `new CultureInfo("xx-XX")`, culture-specific `ToString` formats or culture-sensitive string comparison on mobile and web. Parsing `"1,5"` gives 15 there. Use invariant formatting or `Localization.Format`.
- Avoid APIs that need runtime code generation on iOS and Web: `System.Reflection.Emit`, compiled expression trees, dynamic assembly loading. Plain reflection on your own types works but is slow.
- File system: only `Application.PersistentDataPath` and `TemporaryCachePath` are writable everywhere. On Web they are browser storage.
- Sockets and threads are restricted in browsers.
- NuGet packages are added with `funke package add nuget:<Id>@<version>`; a package that is desktop-only stays desktop-only.

Test on the real target early. The editor can simulate a platform's flags (`Application.IsSimulatingPlatform`) but not its performance.

Reference: `Github-Docs/Documentation/Known-Limitations.md`, `Editor/Platform-Packages.md`, `Editor/Testing.md` (Configurations, Platform-specific code in the editor).

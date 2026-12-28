# Funke.Application
> Controls the running game: frame rate, quitting, pausing, data folders, permissions and lifetime events.

`Application` holds settings and facts that belong to the whole program rather than to a scene. In the editor, [[Application.Quit]], [[Application.Reload]] and [[Application.Restart]] only stop Play mode.

Static events stay subscribed until you remove them, so unsubscribe in `OnDisable`.

```csharp Cap the frame rate and save before the app pauses
using Funke;

public class AppSettings : EntityScript
{
    private int _openedCount;

    public override void OnEnable()
    {
        Application.Paused += SaveProgress;
        Application.Quitting += SaveProgress;
    }

    public override void OnDisable()
    {
        Application.Paused -= SaveProgress;
        Application.Quitting -= SaveProgress;
    }

    public override void OnStart()
    {
        Application.TargetFrameRate = 60f;
        _openedCount = PlayerPrefs.GetInt("app.opened") + 1;
        PlayerPrefs.SetInt("app.opened", _openedCount);
    }

    private void SaveProgress() => PlayerPrefs.Save();
}
```

## Members
- `TargetFrameRate`: Frame rate cap in frames per second. 0 removes the cap. With VSync on, the display paces frames instead.
- `VsyncEnabled`: Whether presenting a frame waits for the display refresh.
- `AspectRatio`: Screen width divided by screen height, or 1 when the height is zero.
- `RunningInBackground`: Whether a built game keeps updating while its window has no focus. Setting it does nothing in the editor.
- `GetPermissionState`: Returns whether an Android permission is pending, granted or denied. Other platforms grant every request at once.
- `Reload`: Restarts the game inside the same window. In the editor it stops Play mode.
- `Restart`: Restarts the game and recreates the window. In the editor it stops Play mode.
- `Started`: Raised when the application starts.
- `Quitting`: Raised when the application is about to quit.
- `OnPaused`: Obsolete name of `Paused`.
- `OnStart`: Obsolete name of `Started`.
- `OnQuit`: Obsolete name of `Quitting`.
- `OnPlayModeExited`: Obsolete name of `PlayModeExited`.

# Funke.Engine
>+ Read-only facts about the engine version, the platform and the graphics device.

Read-only facts about the engine build, the platform and the graphics device. Use them for diagnostics screens, bug reports and platform-specific choices.

```csharp Write the system information to the log
using Funke;

public class SystemReport : EntityScript
{
    public override void OnStart()
    {
        Log.Info($"Funke {Engine.ConfigurationName} build on {Engine.PlatformName}");
        Log.Info($"Graphics API: {Engine.GraphicsApiName}");
        if (Engine.Platform == Platform.Android)
        {
            Application.TargetFrameRate = 60f;
        }
    }
}
```

## Members
- `ConfigurationName`: Name of the build configuration as text.
- `PlatformName`: Name of the current platform as text.
- `GraphicsApiName`: Label of the active graphics backend as reported by the renderer.

# Funke.Platform
> Operating system or runtime the game runs on.

# Funke.GraphicsApi
> Graphics API the renderer uses.

# Funke.GpuVendor
> Manufacturer of the graphics processor.

# Funke.CpuVendor
> Manufacturer of the processor.

# Funke.Window
> Reads and changes the game window: size, position, title and full screen state.

`Window` is meant for desktop games. Changing the window from the editor is ignored (a message is logged once), and takes effect in the built game.

```csharp Toggle full screen with F11
using Funke;

public class FullScreenToggle : EntityScript
{
    public override void OnStart()
    {
        Window.Title = "Lantern Keep";
    }

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.F11))
        {
            Window.IsFullScreen = !Window.IsFullScreen;
            Log.Info($"Window is {Window.Width} x {Window.Height}");
        }
    }
}
```

## Members
- `Width`: Window width in pixels.
- `Height`: Window height in pixels.
- `Size`: Width and height in pixels, updated before the resize notification.
- `Title`: Text in the title bar.
- `IsMaximized`: Whether the window is maximized.
- `IsFullScreen`: Whether the window covers the whole screen.
- `Position`: Position of the window on the desktop.
- `WindowCenter`: Middle of the window relative to its own top-left corner.
- `Minimize`: Minimizes the window.
- `Maximize`: Maximizes the window.
- `Restore`: Returns a minimized or maximized window to its normal size.
- `Focus`: Gives the window keyboard focus.
- `FocusChanged`: Raised with true when the window gains focus and false when it loses it.
- `Maximized`: Raised when the window is maximized.
- `Minimized`: Raised when the window is minimized.
- `Restored`: Raised when the window returns to its normal size.

# Funke.Cursor
> Controls the mouse cursor: visibility, locking and its image.

Lock the cursor for mouse look, and release it when a menu opens. In the editor, Escape or switching to another app gives the mouse back to you; clicking the Game View applies the game's setting again.

```csharp Lock the mouse for looking around
using Funke;

public class MouseLookLock : EntityScript
{
    private bool _locked;

    public override void OnStart() => SetLocked(true);

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Escape)) SetLocked(!_locked);
    }

    private void SetLocked(bool locked)
    {
        _locked = locked;
        Cursor.Mode = locked ? CursorMode.Locked : CursorMode.Default;
    }
}
```

# Funke.CursorMode
> Whether the mouse cursor moves freely or is locked to the game view.

# Funke.Time
> Frame time, fixed step time and time scale.

Multiply speeds by [[Time.DeltaTime]] in `OnUpdate` so that movement does not depend on the frame rate. Setting [[Time.TimeScale]] to 0 pauses scaled time; use the unscaled values for pause menus. `TimeScale` is limited to the range 0 to 100.

```csharp Keep a pause menu animating while the game is frozen
using Funke;

public class PauseControl : EntityScript
{
    private float _pausedFor;

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.P))
        {
            Time.TimeScale = Time.TimeScale > 0f ? 0f : 1f;
            _pausedFor = 0f;
        }

        if (Time.TimeScale == 0f)
        {
            _pausedFor += Time.UnscaledDeltaTime;
        }
    }

    public override void OnDisable() => Time.TimeScale = 1f;
}
```

## Members
- `DeltaTime`: Seconds since the previous frame, multiplied by `TimeScale`.
- `UnscaledDeltaTime`: Seconds since the previous frame, ignoring `TimeScale`.
- `FixedUnscaledDeltaTime`: Length of one fixed step in seconds, ignoring `TimeScale`.
- `ElapsedTime`: Seconds since the application started, not affected by `TimeScale`.

# Funke.Input
>+ Polls the keyboard, mouse, touchscreen, gamepads and motion sensors.

`GetKey` reports a held key, `GetKeyDown` only the frame it went down and `GetKeyUp` the frame it was released.

The events are static. Subscribe in `OnEnable` and unsubscribe in `OnDisable`. While the developer console is open, typing and clicks do not raise the press events.

```csharp Move with WASD or a gamepad stick
using Funke;

public class PlayerMove : EntityScript
{
    public float Speed = 5f;

    public override void OnUpdate()
    {
        Vector2 move = new Vector2(0f, 0f);
        if (Input.GetKey(KeyCode.A)) move.X -= 1f;
        if (Input.GetKey(KeyCode.D)) move.X += 1f;
        if (Input.GetKey(KeyCode.W)) move.Y += 1f;
        if (Input.GetKey(KeyCode.S)) move.Y -= 1f;

        if (Input.IsGamepadConnected() && Input.GetGamepadButton(GamepadButton.A))
        {
            move.Y += 1f;
        }

        Transform2D!.Position += move * Speed * Time.DeltaTime;
    }
}
```

```csharp Collect typed text with input events
using Funke;

public class NameEntry : EntityScript
{
    private string _name = "";

    public override void OnEnable()
    {
        Input.CharEntered += OnChar;
        Input.KeyDown += OnKey;
    }

    public override void OnDisable()
    {
        Input.CharEntered -= OnChar;
        Input.KeyDown -= OnKey;
    }

    private void OnChar(char c)
    {
        if (!char.IsControl(c) && _name.Length < 16) _name += c;
    }

    private void OnKey(KeyCode key)
    {
        if (key == KeyCode.Backspace && _name.Length > 0) _name = _name[..^1];
        if (key == KeyCode.Enter) Log.Info($"Hello {_name}");
    }
}
```

## Members
- `KeyCount`: Size of the key code range, 349.
- `MouseCount`: Number of mouse buttons tracked, 8.
- `IsAccelerometerAvailable`: Whether the device has an accelerometer.
- `IsGyroscopeAvailable`: Whether the device has a gyroscope.
- `IsGamepadConnected`: Returns whether a controller occupies the slot. The first slot is 0.
- `GetAnyKey`: Returns whether any keyboard key or mouse button is currently held.
- `KeyDown`: Raised when a key is pressed.
- `KeyUp`: Raised when a key is released.
- `CharEntered`: Raised for each typed character.
- `MouseDown`: Raised when a mouse button is pressed.
- `MouseUp`: Raised when a mouse button is released.
- `MouseScroll`: Raised with the vertical wheel amount when the wheel turns.
- `MouseMove`: Raised with the mouse position when the mouse moves.

# Funke.MouseButton
> Mouse button, numbered from the left button.

# Funke.GamepadAxis
> Analog stick or trigger of a controller.

# Funke.GamepadDevice
>+ A snapshot of which controller sits in a slot.

`InstanceId` is new after a replug, so use `Guid` or `Serial` to recognize a controller model or a specific device again.

```csharp Log controllers as they connect
using Funke;

public class ControllerWatcher : EntityScript
{
    public override void OnEnable()
    {
        Input.GamepadConnected += OnConnected;
        if (Input.GetGamepadDevice(0) is { } device) OnConnected(device);
    }

    public override void OnDisable() => Input.GamepadConnected -= OnConnected;

    private void OnConnected(GamepadDevice device)
    {
        Log.Info($"Slot {device.Slot}: {device.Name}");
    }
}
```

# Funke.Touch
>+ One finger on the screen.

One finger on the screen, read once per frame. Keep the `Id` to follow the same finger until it is lifted.

```csharp Swipe left or right
using Funke;

public class SwipeDetector : EntityScript
{
    public float MinDistance = 80f;

    public override void OnUpdate()
    {
        for (int i = 0; i < Input.TouchCount; i++)
        {
            Touch touch = Input.GetTouch(i);
            if (touch.Phase != TouchPhase.Ended) continue;

            float dx = touch.Position.X - touch.StartPosition.X;
            if (dx > MinDistance) Log.Info($"Finger {touch.Id} swiped right");
            else if (dx < -MinDistance) Log.Info($"Finger {touch.Id} swiped left");
        }
    }
}
```

## Members
- `Id`: Identifier that stays the same while the finger remains on the screen.
- `Position`: Current position in viewport pixels, measured like `Input.MousePosition`.
- `Phase`: Whether the finger just landed, moved, rested or lifted this frame.

# Funke.TouchPhase
> Stage of a finger contact in the current frame.

# Funke.AssetManager
> Loads assets from the project by path or GUID while the game runs.

Paths are relative to the `Assets` folder. A failed load returns null. Supported types include [[Texture]], [[Audio]], prefabs ([[Entity]]), [[Font]], [[Material]], [[Mesh]], [[AnimationClip]], [[AnimatorController]] and your [[DataAsset]] subclasses. Prefer fields set in the Inspector where you can: assets reached only through paths built at runtime may be left out of a build. `LoadAsync` covers textures, audio, fonts and meshes without blocking.

```csharp Load a texture and a prefab by path
using Funke;

public class LevelLoader : EntityScript
{
    public override void OnStart()
    {
        Texture? icon = AssetManager.Load<Texture>("Sprites/player.png");
        Entity? prefab = AssetManager.Load<Entity>("Prefabs/Enemy.prefab");
        if (icon == null || prefab == null)
        {
            Log.Warn("Level assets are missing");
            return;
        }

        Instantiate(prefab);
    }
}
```

## Members
- `Load`: Returns the asset at the path, or null when the path is blank, the type is unsupported or loading fails.
- `LoadByGUID`: Returns the asset with the GUID, given as a number or as decimal or hexadecimal text.
- `FindAll`: Returns the loaded assets of the type whose path starts with the prefix.
- `GetGUID`: Returns the GUID of the asset at the path, creating one if it has none.

# Funke.PlayerPrefs
>+ Saves single values such as settings or a best score.

Small key and value storage for settings and simple progress. Values are written to disk on quit and when Play mode stops; call `Save` to write at once. A getter returns the default when the key is missing or holds another kind of value.

```csharp Remember the volume and best score
using Funke;

public class Settings : EntityScript
{
    public override void OnStart()
    {
        float volume = PlayerPrefs.GetFloat("volume", 0.8f);
        bool muted = PlayerPrefs.GetBool("muted");
        Log.Info($"Volume {(muted ? 0f : volume)}");
    }

    public void ReportScore(int score)
    {
        if (score > PlayerPrefs.GetInt("best"))
        {
            PlayerPrefs.SetInt("best", score);
            PlayerPrefs.Save();
        }
    }
}
```

## Members
- `SetFloat`: Stores a floating-point number under the key.
- `SetString`: Stores text under the key. Null is not allowed.
- `SetBool`: Stores a boolean as 1 or 0.
- `GetLong`: Returns the stored integer, or the default.
- `GetFloat`: Returns the stored number as a float, or the default.
- `GetDouble`: Returns the stored number, or the default.
- `GetString`: Returns the stored text, or the default.
- `GetBool`: Returns the stored boolean, or the default.
- `HasKey`: Returns whether a value is stored under the key.
- `DeleteKey`: Removes one value.
- `DeleteAll`: Removes every stored value.

# Funke.SaveData
>+ Stores whole objects as JSON files, one per slot.

Public fields and properties are saved, and a crash during a save keeps the previous file. A slot name must be usable as a file name.

```csharp Save and load a game
using Funke;
using System.Collections.Generic;

public class SaveGame
{
    public int Level = 1;
    public List<string> Items = new();
}

public class SaveController : EntityScript
{
    private SaveGame _game = new();

    public override void OnStart()
    {
        if (SaveData.Exists("slot1"))
        {
            _game = SaveData.Load("slot1", new SaveGame());
            Log.Info($"Loaded level {_game.Level}");
        }
    }

    public void CompleteLevel()
    {
        _game.Level++;
        SaveData.Save("slot1", _game);
    }

    public void StartOver() => SaveData.Delete("slot1");
}
```

## Members
- `Exists`: Returns whether the slot has a save file.
- `Delete`: Removes the slot's save file if there is one.

# Funke.Log
>+ Writes messages to the editor's Log panel and to the log file.

Use the level that fits: trace for detail, info for normal events, warn for problems the game survives and error for failures. Interpolated strings are formatted with the invariant culture, so numbers look the same on every machine.

```csharp Report levels and mirror messages
using Funke;

public class LogDemo : EntityScript
{
    private int _count;

    public override void OnEnable() => Log.LogMessage += CountMessage;
    public override void OnDisable() => Log.LogMessage -= CountMessage;

    public override void OnStart()
    {
        float loadSeconds = 0.25f;
        Log.Trace("Starting");
        Log.Info($"Loaded in {loadSeconds} s");
        Log.Warn("No save file, using defaults");
        Log.Error("Level data is broken");
    }

    private void CountMessage(string message) => _count++;
}
```

## Members
- `Trace`: Logs a detail message.
- `Info`: Logs an ordinary message.
- `Warn`: Logs a warning.
- `Error`: Logs an error.
- `LogMessage`: Raised with the message text of every message written through `Log`.

# Funke.LogInterpolatedStringHandler
>+ Used by the compiler for `Log.Info($"...")`, so that a message that is not printed costs nothing. You never use it directly.

The compiler uses this type when you pass an interpolated string to [[Log]] or `Print`. You do not create it yourself.

## Members
- `AppendLiteral`: Appends a fixed part of the string.
- `AppendFormatted`: Appends one formatted value.
- `ToStringAndClear`: Returns the finished text and resets the handler.

# Funke.SafeAreaInsets
>+ How far the usable screen area is from each edge, for notches, rounded corners and home indicators.

Read it from `Application.SafeArea` when you lay out screens in code. All values are zero on desktop and Web.

```csharp Keep a HUD clear of the notch
using Funke;

public class SafeHud : EntityScript
{
    public override void OnStart()
    {
        SafeAreaInsets insets = Application.SafeArea;
        if (!insets.IsZero)
        {
            Log.Info($"Keep {insets.Top} px free at the top");
        }
    }
}
```

## Members
- `Left`: Covered pixels at the left edge.
- `Top`: Covered pixels at the top edge.
- `Right`: Covered pixels at the right edge.
- `Bottom`: Covered pixels at the bottom edge.

# Funke.DebugStats
>+ Gives performance and memory numbers to your own overlay or test.

It works in the editor and in Development builds; other builds report nothing. Call it on the main thread.

```csharp Show frame rate and triangles once a second
using Funke;

public class FrameReport : EntityScript
{
    private float _timer;

    public override void OnUpdate()
    {
        _timer += Time.UnscaledDeltaTime;
        if (_timer < 1f || !DebugStats.IsAvailable) return;
        _timer = 0f;

        if (DebugStats.TryGetSnapshot(out DebugSnapshot stats) && stats.Has(DebugMetric.CompletedFrame))
        {
            Log.Info($"{stats.Fps:F0} FPS, {stats.Triangles} triangles, {stats.EntityCount} entities");
        }
    }
}
```

## Members
- `IsAvailable`: Whether this build can produce statistics.

# Funke.DebugSnapshot
>+ The values of one [[DebugStats]] query.

Optional measurements are zero when unavailable, so check them with `Has` first.

## Members
- `AvailableMetrics`: Flags for the optional measurements this snapshot contains.
- `Triangles`: Triangles submitted for scene rendering in the last frame.
- `Vertices`: Vertices submitted for scene rendering in the last frame.
- `ShadowTriangles`: Triangles submitted for shadow rendering in the last frame.
- `TrackedAllocatedBytes`: Total bytes the native allocation tracker has seen allocated.
- `TrackedFreedBytes`: Total bytes the native allocation tracker has seen freed.
- `AudioPlaying`: Audio voices playing now.
- `LoadedScenes`: Number of loaded scenes.
- `LoadedAudioClips`: Number of loaded audio clips.
- `LoadedMeshes`: Number of loaded meshes.
- `LoadedMaterials`: Number of loaded materials.
- `LoadedAnimationClips`: Number of loaded animation clips.
- `LoadedAnimatorControllers`: Number of loaded animator controllers.
- `Fps`: Frames per second from the last frame time, or 0 without a completed frame.
- `ActiveParticleSystems`: Active 2D and 3D particle systems together.
- `Has`: Returns whether the given measurement is available.

# Funke.DevConsole
>+ The developer console of Debug and Development builds, opened with the backquote key or a three-finger tap.

Add your own commands with `Register` and remove them when the script goes away. A handler may return text to print.

```csharp Add a console command that gives coins
using Funke;

public class CheatCommands : EntityScript
{
    private int _coins;

    public override void OnEnable()
    {
        DevConsole.Register("coins", args =>
        {
            if (args.Length > 0 && int.TryParse(args[0], out int amount)) _coins += amount;
            return $"Coins: {_coins}";
        }, "coins <amount>: add coins");
    }

    public override void OnDisable() => DevConsole.Unregister("coins");
}
```

# Funke.Localization
>+ Loads translated texts and switches the language of the game.

Translations live in one JSON file per language under `Assets/Localization`. A missing key falls back to the fallback language and then to the key itself. The game starts in the language the player chose, otherwise in the system language when the game has it.

```csharp Fill a label and switch language
using Funke;

public class LanguageSwitcher : EntityScript
{
    public override void OnEnable() => Localization.LanguageChanged += Refresh;
    public override void OnDisable() => Localization.LanguageChanged -= Refresh;

    public override void OnStart() => Refresh();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.F2))
        {
            Localization.SetLanguage(Localization.CurrentLanguage == "de" ? "en" : "de");
        }
    }

    private void Refresh() => Log.Info(Localization.Format("hud.coins", 12));
}
```

# Funke.LanguageInfo
>+ A language the game is translated into.

One entry of `Localization.AvailableLanguages`, for filling a language menu.

```csharp List the game's languages
using Funke;

public class LanguageList : EntityScript
{
    public override void OnStart()
    {
        foreach (LanguageInfo language in Localization.AvailableLanguages)
        {
            Log.Info($"{language.Code}: {language.DisplayName}");
        }
    }
}
```

## Members
- `Code`: Language code, the name of the translation file.
- `DisplayName`: Name of the language to show the player.

# Funke.AndroidBridge
>+ Calls Java code that packages add to Android builds, and receives messages from it.

Off Android calls fail; `Simulate` delivers a message anywhere for tests.

```csharp Call into Java and listen for replies
using Funke;

public class PluginLink : EntityScript
{
    public override void OnEnable() => AndroidBridge.Subscribe("game.events", OnMessage);
    public override void OnDisable() => AndroidBridge.Unsubscribe("game.events", OnMessage);

    public override void OnStart()
    {
        if (!AndroidBridge.IsAvailable)
        {
            AndroidBridge.Simulate("game.events", "editor stand-in");
            return;
        }

        if (AndroidBridge.TryCall("com.example.Plugin", "start", "", out string reply))
        {
            Log.Info(reply);
        }
    }

    private void OnMessage(string message) => Log.Info($"From Java: {message}");
}
```

# Funke.Biometrics
>+ Shows the Android fingerprint or face prompt.

It needs Android 9 or later and the build option `biometrics`. On other platforms it is unsupported and `Authenticate` returns false.

```csharp Lock a screen behind the fingerprint prompt
using Funke;

public class JournalLock : EntityScript
{
    public override void OnStart()
    {
        if (Biometrics.Status != BiometricStatus.Available)
        {
            Log.Info("Biometrics are not available");
            return;
        }

        Biometrics.Authenticate("Open your journal", result =>
        {
            if (result == BiometricResult.Succeeded) Log.Info("Unlocked");
        });
    }
}
```

## Members
- `Status`: Current state of biometric authentication on this device.

# Funke.DeviceCamera
>+ Takes a photo with the Android camera app.

On other platforms `IsSupported` is false and the call returns false.

```csharp Take a profile picture
using Funke;

public class ProfilePhoto : EntityScript
{
    public override void OnStart()
    {
        if (!DeviceCamera.IsSupported) return;

        DeviceCamera.TakePhoto(photo =>
        {
            if (photo != null) Log.Info($"{photo.Path}: {photo.Width} x {photo.Height}");
        }, maxSize: 1024);
    }
}
```

# Funke.CapturedPhoto
>+ The result of [[DeviceCamera.TakePhoto]]: an upright JPEG file in the app's cache.


## Members
- `Width`: Width of the photo in pixels.
- `Height`: Height of the photo in pixels.

# Funke.FilePicker
>+ The Android system file and photo picker.

Picked files are copied into the app's cache and deleted after a day, so move what you want to keep. On other platforms use [[FileDialog]].

```csharp Pick several images
using Funke;

public class PhotoImport : EntityScript
{
    public override void OnStart()
    {
        if (!FilePicker.IsSupported) return;

        FilePicker.PickImages(files =>
        {
            foreach (PickedFile file in files)
            {
                Log.Info($"{file.Name}, {file.Size} bytes, {file.MimeType}");
            }
        }, multiple: true);
    }
}
```

# Funke.PickedFile
>+ A file the user chose in a picker or dialog.

One file the user chose in a picker or dialog. Read it through `Path`.

# Funke.FileDialog
>+ The system's open, save and folder dialogs on desktop, iOS, Android and the Web.

They do not block: the callback runs on the main thread later. Each method also has a `Task` version. Check the `Can...` properties first, because some dialogs do not exist on every platform.

```csharp Export text through the save dialog
using Funke;
using System.Text;

public class Exporter : EntityScript
{
    public override void OnStart()
    {
        if (!FileDialog.CanSaveFile) return;

        byte[] data = Encoding.UTF8.GetBytes("score,1200");
        FileDialog.SaveFile(data, "scores.csv", path =>
        {
            Log.Info(path == null ? "Canceled" : "Saved");
        }, new[] { new FileFilter("CSV", "csv") });
    }
}
```

```csharp Open a text file
using Funke;
using System.IO;

public class Importer : EntityScript
{
    public override void OnStart()
    {
        FileDialog.Open(files =>
        {
            if (files.Count > 0) Log.Info(File.ReadAllText(files[0].Path));
        }, new[] { new FileFilter("Text", "txt", "md"), FileFilter.All });
    }
}
```

# Funke.FileFilter
>+ A named group of file extensions shown in a dialog.


## Members
- `Name`: Label shown in the dialog.
- `Extensions`: Extensions that the filter lets through.

# Funke.SavedDocument
>+ A file the user chose with [[FileDialog.SaveDocument]].

You can write to it again later, for example on each autosave. Store its `Id` and call `Restore` in a later session.

```csharp Keep autosaving into the chosen file
using Funke;

public class Autosave : EntityScript
{
    private SavedDocument? _document;

    public override void OnStart()
    {
        _document = SavedDocument.Restore(PlayerPrefs.GetString("doc"));
        if (_document != null) return;

        if (FileDialog.CanSaveDocument)
        {
            FileDialog.SaveDocument("notes.txt", document =>
            {
                _document = document;
                if (document != null) PlayerPrefs.SetString("doc", document.Id);
            });
        }
    }

    public void Store(string text) => _document?.WriteAllText(text);
}
```

# Funke.PickedFolder
>+ A folder the user granted with [[FileDialog.PickFolderAccess]].

You can list, read, write and delete the files directly inside it. Store `Id` and call `Restore` to use it in a later session.

```csharp List the files of a chosen folder
using Funke;

public class FolderBrowser : EntityScript
{
    public override void OnStart()
    {
        if (!FileDialog.CanPickFolderAccess) return;

        FileDialog.PickFolderAccess(folder =>
        {
            if (folder == null) return;
            foreach (string name in folder.ListFiles()) Log.Info(name);
        });
    }
}
```

# Funke.FileDrop
>+ Receives files dragged from the operating system onto the game window, on desktop and Web.

UI widgets with the accept-files option get their own drop events.

```csharp Print the files dropped on the window
using Funke;

public class DropTarget : EntityScript
{
    public override void OnEnable() => FileDrop.Dropped += OnDropped;
    public override void OnDisable() => FileDrop.Dropped -= OnDropped;

    private void OnDropped(DroppedFiles drop)
    {
        foreach (string path in drop.Paths) Log.Info(path);
    }
}
```

# Funke.DroppedFiles
>+ The files of one drop onto the game window, and where they landed.

One drop of files: their paths, where they landed and whether UI took them.

# Funke.DeepLinks
>+ Links such as `kompass://checkin` that open the app at a certain place.

The Android build lists the schemes the app claims. Ask for a link once at start and then regularly, because one can arrive while the app runs.

```csharp Open the right screen from a link
using Funke;

public class LinkRouter : EntityScript
{
    public override void OnUpdate()
    {
        if (DeepLinks.TryTakeOpened(out string url) && DeepLinks.TryParse(url, out DeepLink link))
        {
            Log.Info($"Open {link.Host}{link.Path}, day {link.GetQuery("day", "1")}");
        }
    }
}
```

# Funke.DeepLink
>+ A link split into scheme, host, path, query and fragment.

Parts are percent-decoded.

# Funke.Notifications
>+ Reminders that appear at a set time, even while the app is closed.

Android only: it needs the build option `notifications`, and Android 13 or later also asks the user for consent. Times can be off by a few minutes. Elsewhere every call returns false.

```csharp Schedule a daily reminder
using Funke;
using System;

public class DailyReminder : EntityScript
{
    public override void OnStart()
    {
        if (!Notifications.IsSupported) return;

        Notifications.RequestPermission();
        Notifications.Schedule(1, "Daily puzzle", "A new puzzle is waiting",
            DateTime.Today.AddDays(1).AddHours(9), NotificationRepeat.Daily);
    }
}
```

# Funke.Haptics
>+ Short vibrations from the phone's own effects, on Android only.

It follows the system touch feedback setting and does nothing elsewhere, so you can call it on every tap.

```csharp Buzz when a button is tapped
using Funke;

public class TapFeedback : EntityScript
{
    public override void OnUpdate()
    {
        if (Input.GetMouseButtonDown(MouseButton.Left))
        {
            Haptics.Play(HapticFeedback.Tap);
        }
    }
}
```

## Members
- `Play`: Plays the effect, or does nothing when haptics are disabled or unsupported.

# Funke.GeoLocation
>+ Reads the phone's position, one fix at a time.

Android only: it needs the build option `location` and the user's consent. Elsewhere requests return false.

```csharp Show the distance to a landmark
using Funke;

public class Compass : EntityScript
{
    public override void OnStart()
    {
        if (!GeoLocation.IsSupported) return;

        GeoLocation.RequestPermission(access =>
        {
            if (access == LocationAccess.None) return;
            GeoLocation.GetCurrent(result =>
            {
                if (!result.Succeeded)
                {
                    Log.Warn($"No position: {result.Failure}");
                    return;
                }

                var target = new GeoPosition(52.52, 13.405);
                Log.Info($"{result.Position.DistanceTo(target) / 1000.0:F1} km away");
            });
        });
    }
}
```

# Funke.LocationResult
>+ What a position request returned.


## Members
- `Succeeded`: Whether a position was found.
- `Failure`: Why no position was found.

# Funke.GeoPosition
>+ A point on Earth with its accuracy and measurement time.


# Funke.Share
>+ Opens the Android share sheet for text or a file.

Elsewhere every call returns false; desktop games can copy to `Application.ClipboardString` instead.

```csharp Share a score
using Funke;

public class ShareScore : EntityScript
{
    public void Share(int score)
    {
        string text = $"I scored {score} points";
        if (!Funke.Share.Text(text)) Application.ClipboardString = text;
    }
}
```

# Funke.TextToSpeech
>+ Reads text aloud with the Android speech engine.

Elsewhere `Speak` returns false.

```csharp Read a hint aloud
using Funke;

public class HintReader : EntityScript
{
    public override void OnStart()
    {
        TextToSpeech.Speak("Press the green button", "en-US", rate: 0.9f,
            onDone: result => Log.Info($"Speech ended: {result}"));
    }

    public override void OnDisable() => TextToSpeech.Stop();
}
```

# Funke.WebView
>+ Shows a web page inside the app on Android, which needs the `INTERNET` permission.

On other platforms the page opens in the browser.

```csharp Show the privacy policy
using Funke;

public class PrivacyButton : EntityScript
{
    public void Show()
    {
        WebView.Open("https://example.com/privacy", "Privacy", () => Log.Info("Closed"));
    }
}
```

# Funke.Network
>+ Platform switches that socket code needs, such as allowing multicast reception on phones.


```csharp Allow multicast while looking for games
using Funke;

public class LanSearch : EntityScript
{
    public override void OnEnable() => Network.SetMulticastReception(true);
    public override void OnDisable() => Network.SetMulticastReception(false);
}
```

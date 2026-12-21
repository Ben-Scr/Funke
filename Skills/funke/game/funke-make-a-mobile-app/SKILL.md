---
name: funke-make-a-mobile-app
description: "Build a non-game phone app with Funke. Covers screens, navigation, virtual lists, safe areas, platform services and on-device testing."
---

# Making a Mobile App with Funke

Generate the UI as an editable JSON scene, implement behavior in C# and test navigation and layout at phone dimensions.

## Workflow

1. **Create the project**: `bin\Release-windows-x86_64\Funke-CLI\funke.exe create <Name> --path <dir>`. By default, create user projects at `~/Funke/Projects/<Name>` (`%USERPROFILE%\Funke\Projects\<Name>` on Windows). Respect an explicitly requested location. Agent test projects go under `bin-int\_agent\` with `--no-register`. Delete the starter `SampleScene.scene` and `GameScript.cs`.
2. **Copy the kit** from this skill's `templates/`:
   - `ui_gen.py` → `<project>/Tools/` (scene kit), `gen_example.py` as the starting point for `Tools/gen_scene.py`.
   - `Scripts/UI/*.cs` → `<project>/Assets/Scripts/UI/` (Ui, Label, IBackHandler, FitHeight, Router, VirtualList, ActionSheet, InputDialog, Toast).
   - `Scripts/Example/Notes.cs` only as reference; it is the example app's logic.
3. **Fonts**: put OFL fonts in `Assets/Fonts/` and set `ui.FONT_REGULAR` / `ui.FONT_BOLD = ui.meta("Fonts/…")` in the generator. Choose available font files or obtain them from their official distribution; verify the licence and ship it with the font. Do not depend on a font path from an unrelated local checkout. Bold weights matter for modern app looks.
4. **Write the generator** (`Tools/gen_scene.py`): theme colours → `ui.camera` → `ui.root_canvas` (Router + app scripts) → one `ui.page` per tab/page → `ui.tab_bar` → overlays (`action_sheet`, `input_dialog`, `toast`) → `s.save()` → `ui.mobile_project_settings(scene, android_options)`. Run it after every layout change; GUIDs and entity uuids are stable.
5. Implement page and overlay behavior with the Router and services described below.
6. **Compile**: `dotnet build <Name>.csproj -c Release`. The project compiles against `<project>/Packages/Funke-ScriptCore/`, which the editor, the runtime and every `funke` command refresh (dll + pdb) from the engine build when they load the project. After changing engine C# APIs, rebuild ScriptCore and load the project once (e.g. `funke info`) before a plain `dotnet build`.
7. **Desktop check.** Run `scripts\dev\Run.ps1 -App Runtime -Project <dir> -Seconds 4 -Shots 1`, or use `funke editor play --size 1080x2400` in an open editor. Drive navigation with fixture inputs, `[DevCommand]` hooks or the Editor Bridge's `tap`, `drag` and `key Esc`. Inspect a screenshot of the target screen. [Runtime verification](../funke-build-engine/references/runtime-verification.md).
8. **APK**: `funke.exe build --platform Android --release` from the project folder (needs the `Funke.Platform.Android` package and an SDK/NDK; output `Builds/Android/<Name>.apk`). On failure rerun with `--verbose`; the real compiler error is in the `Build log:` file it names.
9. For authorized phone testing, follow the device commands below.

## Project settings (done by `mobile_project_settings`)

- `mobileOrientation: Portrait`, `gameViewAspect: 9:16`, desktop window 540×1000.
- **`uiScaleMode: MatchWidthOrHeight`, `uiScaleMatch: 0`** (width-driven). The canvas is always 1080 units wide, edge to edge; height varies per phone. `Fit` shrinks the whole UI on phones whose safe area is shorter than the reference height — the UI then floats with side margins.
- `showRuntimeStats/showRuntimeLogs: false` — those overlays are debug layers, and they are what F6/F7 toggle.
- Android profile `platformOptions` (the generator preserves the existing profile and merges supplied options): `permissions` ("READ_MEDIA_AUDIO, READ_EXTERNAL_STORAGE:32" — bare names get `android.permission.`, `:N` = maxSdkVersion) and `backgroundAudio: "true"` (declares the foreground media service). Without a keystore the APK is debug-signed (fine for sideloading).
- The project has its own copy of `FunkeAssets/` (splash icon, fonts, localization) made at `funke create`. After engine branding changes, diff it against `Funke-Runtime/FunkeAssets` and copy the newer files, or the APK keeps the old splash logo.

## Layout rules

- **Sizes come only from `SizeDelta`** — anchors position, they never stretch. `fillWidth` / `fillHeight` / `fillParent` span the parent; use them for pages, bars and full-width rows.
- The root canvas (`fillParent`) is the **safe area**. Backgrounds and gradients that should reach under the status/navigation bar set `ignoreSafeArea` (and are oversized, e.g. 6000×6000).
- `top(x, y, w, h)` hangs a rect from the parent's top edge (y ≤ 0 goes down); `bottom(...)` stands it on the bottom edge (tab bar, mini player, toasts).
- **Vertical stretch**: a list from y=Top down to the tab bar gets `FitHeight(Top, Bottom)`, which sets its height from the canvas each frame. Anything else that depends on the screen height must be computed the same way (`Ui.CanvasHeight`).
- Reserve bottom space for the tab bar (~156) and anything docked above it (mini player ~136); hide/show docked bars and grow lists accordingly.
- Sorting-order bands keep layering sane: background 0, pages 1–99, docked bars 110–130, full-screen overlays 200+, sheets 300+, dialogs 340+, toasts 400.

## Architecture that works

- **One scene.** `Canvas` holds `Router` (+ an app `Theme` script for swap-in textures). Tabs are `Canvas/Pages/<Tab>`; pushed pages (detail, settings) are siblings there; overlays (`NowPlaying`, `ActionSheet`, `InputDialog`) sit directly under `Canvas` above the pages.
- **Router**: `SelectTab(i)` (tab buttons bind it with an int arg), `Push(page)` / `Pop()` — the covered page is disabled so it cannot catch taps — and `Back()` on Escape (= Android back): overlays first (`IBackHandler`), then the page stack, then the first tab.
- **Everything starts enabled in the scene**; the Router/overlay scripts hide themselves in `OnStart`. A page that starts disabled may not have run `OnAwake`/`OnStart` when you first call into it. Set `Instance` in `OnAwake`, and let a page rebuild once more at the end of its own `OnStart` in case it was told to open earlier.
- **Enable order doesn't matter.** A child set to `IsEnabled = true` while its parent is off remembers it and turns on with the parent (like Unity's `activeSelf`), so rows can be filled before or after showing the sheet.
- **Find parts by path** (`Ui.Child(Entity, "Header/Title")`) instead of wiring dozens of entity fields; wire only textures as script fields (`"texture"` type with the asset GUID).
- **`Label`** caches text and colour; setting `TextRenderer.Text` every frame re-lays out text and crosses the interop boundary for nothing.
- **Only the components an entity needs.** Non-visual holders (an `AudioManager`, a background service, a data/state holder) get no `RectTransform`/`Transform2D`, and no `NameComponent` unless something finds them by name: omit `"name"` and the transform in the scene JSON. Keep names on UI parts you look up by path (`Ui.Child`).
- **Own components for shared data.** Per-row or per-item data that several scripts read (`TrackRow { int Index; }`, `Favourite`) fits a custom C# component: a class deriving `Component` (Inspector-editable, strings/references allowed, no lifecycle) or a blittable `IComponent` struct for many entities. Both are addable in the editor and via `AddComponent<T>`/`GetComponent<T>` (class) or `AddNativeComponent<T>`/`GetNativeComponent<T>` (struct); file name = type name. Details and limits: `funke-make-a-game` → `references/architecture.md` (*Custom C# components*).
- Data lives in static stores/services (`Library`, `Playlists`, `NoteStore`) with a `Changed` event; pages subscribe in `OnStart`, unsubscribe in `OnDestroy`, and rebuild lazily (`m_Dirty`).
- Work off the main thread with `Task.Run` (file scans, tag parsing, image decoding) and hand results back through a `ConcurrentQueue` drained in `OnUpdate`. Never call engine APIs from a worker — `Texture.DecodeImage` is the documented exception.

## Lists

- **`VirtualList<T>`**: author a pool of ~20 rows (`Content/Row0..`) per list; the script recycles them for the visible range and sizes `Content` (`HeaderHeight + count × RowHeight`). Thousands of items cost one screen of entities. A header (big cover, title, buttons) placed in `Content` above the rows scrolls away with the list.
- Rows are Buttons calling `OnRowClicked(slot)`; secondary row buttons ("…") pass their slot too and use `TryGetSlot`.
- The template's ScrollRect is its own viewport (Mask on it, `Content` a direct child). `content`/`viewport` may also stay unset: the engine finds `Content` (or `Viewport/Content`) by itself and never resolves content to the viewport (since 2026-12-16).
- Buttons inside a ScrollRect still scroll by touch: a press becomes a drag after ~14 units and the button click is cancelled (engine behaviour). Sliders, input fields and nested scroll rects keep their own press.
- Horizontal carousels: same pieces with `horizontal=True`, content anchored left, width = `left padding + count × stride`.
- Text has no auto-ellipsis: `Ui.Ellipsize(text, maxChars)` per label.

## Visual polish

- **Rounded rectangles**: one small rounded sprite as a 9-sliced Image (`"imageType": 1` = Sliced, `"border": [l, b, r, t]` in texture pixels, `"borderScale"`) covers every size; corners keep their radius while the middle stretches. `ui.rr(w, h, r)` still makes an exact-size texture (cached by size) when you want one per size. Pills: `r = h/2`. UI art in general: `funke-game-art`.
- **Icons**: white 128² PNGs drawn at 4× and downsampled (`ui.icon(name, draw)`), tinted by `Image` colour. Draw filled icons as **one closed shape** and cut holes with transparent fills — overlapping strokes leave visible seams.
- **Dark theme tokens** (Spotify-like): background `#121212`, surface `#282828`, tile `#2A2A2A`, text white, secondary `#B3B3B3`, accent `#1ED760`; pressed rows `white @ 8%`.
- **Gradients**: a 4×256 alpha ramp (`fade_tex`) tinted per page (cover colour for detail pages, black behind the tab bar).
- **Images from files/bytes**: `Texture.DecodeImage(bytes, maxSize, out w, out h)` (worker-safe) + `Texture.Create(w, h, pixels)` on the main thread. Keep an LRU of textures and `Dispose()` evicted ones (GPU memory isn't GC'd). The average colour of the decoded pixels makes a good tint.
- Placeholders: grey square + icon until art arrives, so rows never jump.

## Platform features

| Need | API |
|---|---|
| Read shared files (music, downloads) | Manifest via `permissions` option; `Application.RequestPermission("android.permission.READ_MEDIA_AUDIO")`, poll `GetPermissionState`. **If already granted, the state is `Granted` right after the request call** — check it immediately, or the UI waits forever. Fall back to `READ_EXTERNAL_STORAGE` when the first one is `Denied` (Android ≤ 12). Use `#if FUNKE_ANDROID`. |
| Play files outside the project | `AudioStream.Open(path)` (MP3/WAV/FLAC, streamed): `Play/Pause/Stop`, `Time` (seek), `Length`, `IsAtEnd`, `Volume`, `Loop`; `Dispose()`. |
| Play video files | `VideoPlayer.Open(path)` (MP4 H.264/AAC; Windows, Android and Web): `image.Texture = player.Texture` once, size the image from `Width/Height`; `Play/Pause/Stop`, `Time` (seek), `Length`, `HasFrame`, `IsAtEnd`, `Loop`, `Volume`; `Dispose()`. An app may read files it saved to shared storage by path. Landscape fullscreen: `activity.setRequestedOrientation` from a package's Java (see Tubeloader). |
| Keep playing in the background | `Audio.PlayInBackground = true` while playing, false when paused; profile option `backgroundAudio`; request `android.permission.POST_NOTIFICATIONS` (Android 13+) on first play so the notification is visible. Scripts keep ticking at ~10 Hz in the background (auto-advance works). |
| Notification / lock-screen / headset controls (music apps) | `MediaSession.SetNowPlaying(title, artist, album, length, coverRgba, w, h)` on track change, `SetPlaybackState(playing, position)` on play/pause/seek, drain `MediaSession.TryGetCommand` every frame. Keep `Audio.PlayInBackground` on while a track is loaded (also paused), or the notification's play button can't reach a backgrounded app. Decode the cover on a worker (`TagReader`-style bytes → `Texture.DecodeImage(…, 512, …)`). |
| Persist settings / data | `PlayerPrefs` (small values), `SaveData.Save/TryLoad(slot, obj)` (JSON, atomic). Caches you rebuild yourself (e.g. a scanned library) as files in `Application.PersistentDataPath`. |
| Touch feedback (vibration) | `Haptics.Play(HapticFeedback.ToggleOn)` on checks, `Confirm` on success, `Reject` on refused input, `Tick` on tab/picker steps. No permission or build option; no-op off Android. |
| Animations | Registry package `Funke.Tween` (`funke package add <path to Funke-PackageRegistry/packages/Funke.Tween>`; its C# layer compiles on the next `funke build`): `rect.MoveTo/ScaleTo/PunchScale`, `image.FadeTo`, sequences. Kit buttons' colour tint owns `Image.Color`, so move/scale buttons and fade only plain images. Slide pages sideways only at a fixed width (`fillWidth` ignores the x offset); give pushed pages an opaque backdrop and a higher sort order so the page below doesn't show through mid-slide. |
| Reminders / local notifications | Profile option `notifications: "true"`; `Notifications.Schedule(id, title, body, DateTime, NotificationRepeat.Daily/Weekly)`, `Cancel(id)`; ask once with `Notifications.RequestPermission()` (Android 13+). They survive restarts and reboots; scheduling an id again replaces it, so re-apply the settings at every start. A tap opens the app: poll `Notifications.TryTakeOpened(out id)` in `OnUpdate` (not `OnStart`, the Router isn't ready) and push that page. No-op off Android. |
| Links into the app (deep links) | Profile option `deepLinks: "<scheme>"` (or `<scheme>://<host>`, or `https://site/path` with the site's assetlinks.json). Poll `DeepLinks.TryTakeOpened(out url)` in `OnUpdate` next to the notification poll, route with `DeepLinks.TryParse(url, out link)` (`link.Host`, `link.Segments`, `link.GetQuery`), and validate values: links are user input. Test with a `[DevCommand]` calling `DeepLinks.Simulate(url)`; on the phone `adb shell am start -a android.intent.action.VIEW -d "<scheme>://..."`. |
| Share text or a file | `Share.Text(text, subject)` / `Share.File(path, mime)`; on desktop fall back to `Application.ClipboardString`. |
| Import a file or photo, take a photo | `FilePicker.Pick(cb, mimeTypes)`, `FilePicker.PickImages(cb)`, `DeviceCamera.TakePhoto(cb, maxSize)`; results are cache copies (deleted after a day), so copy them into `Application.PersistentDataPath`. No permissions. |
| Position, distance | Profile option `location: "precise"` (or `approximate`); `GeoLocation.RequestPermission(cb)`, then `GeoLocation.GetCurrent(cb)`; `GeoPosition.DistanceTo` in metres. |
| App lock (fingerprint / face / PIN) | Profile option `biometrics: "true"`; `Biometrics.Status`, `Biometrics.Authenticate(title, cb)`. Cover the UI with a full-screen overlay until it succeeds; only turn the lock on after one successful check. |
| Read text aloud, in-app web page | `TextToSpeech.Speak(text, "de-DE", onDone: cb)`; `WebView.Open(url, title)` (needs `permissions: "INTERNET"`; browser elsewhere). |
| Open a web page, mail or phone number | `Application.OpenUrl("https://…" / "mailto:…" / "tel:…")`; returns false and only logs in automated runs. |
| Text input | `InputField`; focusing it opens the soft keyboard, tapping anywhere else closes it; `SubmittedThisFrame` for Enter. Long-press selects a word and shows Android's Cut/Copy/Paste/Select-all toolbar (engine-side, nothing to wire). |
| Back button | Route `KeyCode.Escape` through the page Router. |

## Device testing (`scripts/device.py`)

```
python device.py devices | install <apk> | launch <pkg> [--fresh] | shot out.png | tap X Y | key back
python device.py mem <pkg> [--seconds 30]      # Native Heap / Graphics / PSS over time
python device.py log <pkg> [--grep scan]       # app logcat (Funke logs carry tag "Funke")
python device.py crash                         # crash buffer: OOM aborts, native crashes
python device.py heap <pkg> <unstripped libmain.so>   # heapprofd: live native allocations by call stack
```

- **Respect existing device authorization.** An explicit request to install/test on the phone already authorizes those steps; ask only if that scope is missing or unclear. Check the visible device state before an audible test.
- `tap` presses for 120 ms; `adb shell input tap` presses and releases within one engine frame and Funke never sees the click.
- Coordinates are device pixels; read them off a screenshot (Read the PNG, scale by its original size).
- Wireless debugging drops when the screen locks or the network changes; if `devices` is empty, ask the user to re-enable it or plug in USB.
- **Always watch memory for ~30 s** after launching a new build (`mem`). Native Heap growing steadily means a leak that will kill the app within a minute. The desktop rarely reproduces device-only leaks.
- `heap` needs a debuggable APK: temporarily add `android:debuggable="true"` to `platforms/Funke.Platform.Android/Template/AndroidManifest.xml`, rebuild, profile, then remove it again. The unstripped `libmain.so` is in `%LOCALAPPDATA%\Funke\PlatformCache\Android\arm64-v8a\player-<key>-Release-<modules>\` (e.g. `player-0c334137a2-Release-2d-3d`).
- Git Bash rewrites `/data/...` arguments into Windows paths; device.py avoids that (or prefix commands with `MSYS_NO_PATHCONV=1`).

## Pitfalls seen in practice

- If the UI is too narrow after width matching, inspect safe-area insets. Android reports bars and cutouts as insets and excludes gesture zones.
- **App killed after ~20 s on Mali GPUs** → driver leak under Vulkan dynamic rendering; the engine disables it on Android. If a similar climb shows up, profile with `heap` before guessing.
- **Desktop screenshots show someone else's app** → other sessions share `bin-int\_agent\run\`; check the window title in the PNG.
- **Manual platform-define checks need isolated intermediates.** `-o` changes only the output directory; it still shares `obj/`. Prefer the active build profile, or use a temporary project with its own `obj/` and `bin/` when checking Android-only code.
- **New `.cs` file in `Funke-ScriptCore` silently missing from the DLL** → the csproj lists sources explicitly (`<Compile Include=…>`); add the file there.
- An interop mismatch means the engine and ScriptCore use different binding layouts. Rebuild both before refreshing the project's assembly.
- Test device text with the actual shipped fonts, including representative titles from user files. See [font coverage](../../../Github-Docs/Documentation/Assets/Assets.md#font-coverage).

## Related skills

`funke-game-ui` (widget members, events), `funke-scripting-guide` (C# API), `funke-build-and-ship` (profiles, signing, store builds), `funke-make-a-game` (generator house rules), `funke-game-art` (icons, UI art, 9-slice frames, fonts, palettes), `funke-debug` (logs, crash dumps), `funke-engine-scripting` (adding a C# binding when an app needs a new engine API).

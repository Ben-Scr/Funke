# Funke.UI.CSharp

Enable `Funke.UI.CSharp` for a C# game. The package depends on the native `Funke.UI` runtime. Use the `Funke.UI.Widgets` namespace. The [settings example](examples/Settings.cs) shows a reactive menu. The [authored menu scene](examples/AuthoredMenu.scene) includes a screen form and a world toggle. Copy it and [AuthoredMenu.cs](examples/AuthoredMenu.cs) into your project's Assets tree. The script opens the existing screen document, animates the panel and handles multiline text submission. Enter adds a line. Ctrl+Enter or Cmd+Enter submits. Enable **Edit UI** in Game View while stopped to drag, resize or relabel widgets. Scripts can use `HitTest`, `GetGeometry` and `SetGeometry` on the live canvas. See the [engine guide](../../Github-Docs/Documentation/Packages/Funke-UI.md) for sizing, events and lifecycle.

The [Widget tools example](examples/WidgetTools.cs) shows how to persist edits from a C# editor window. With Play stopped, use `WidgetScene.OpenSelected()`, edit the draft and call `Commit()` to record one undo step. Call `WidgetScene.Save()` to write the scene. Undo, redo and save apply to the entire scene.

Version 0.8 requires matching native and managed packages. See [grids, dropdowns and drag-and-drop](../../Github-Docs/Documentation/Packages/Funke-UI.md#grids-dropdowns-and-drag-and-drop) for a working tree. `SemanticTree` exposes accessibility information and actions. `ScreenReaderAdapter` reports the attached [native adapter](../../Github-Docs/Documentation/Packages/Funke-UI.md#native-screen-readers). Use `TryGetScreenReaderBounds` and `ScreenReaderHitTest` for projected [world-space controls](../../Github-Docs/Documentation/Packages/Funke-UI.md#world-space-controls). Mobile keyboards follow field focus automatically. Custom input hosts can use `TryGetKeyboardState` and `ApplyKeyboardEdit`. Use `canvas.Edit(EditAction.Undo)` for typing and `WidgetScene.Undo()` for a committed editor change.

## Bridge tests

After generating the engine workspace and building the matching Windows x64 Release runtime and native package, run the following from the repository root in PowerShell.

```powershell
$bin = (Resolve-Path bin/Release-windows-x86_64).Path
$env:PATH = "$bin/Pkg.Funke.UI.Native;$bin/Funke-Runtime;$env:PATH"
dotnet run --project packages/Funke.UI.CSharp/tests/BridgeTests.csproj -c Release -p:Platform=x64
```

This loads the real native DLL in a console process. It covers detached layout, UTF-8 transfer, input, event polling, state changes, list virtualization, validation, disposal, multiline editing, picking, geometry changes, simultaneous contacts, animation, safe areas and draw snapshots. To exercise the renderer, attach `Settings` to a scene entity in a game with the package enabled. Tab twice and press Enter to mute, then click Reset to restore the initial state.

## Editor integration test

Use a disposable project with the package enabled. **The first run saves changes to the scene.** Copy a fresh `AuthoredMenu.scene`, `AuthoredMenu.cs` and [SceneProbe.cs](tests/Editor/SceneProbe.cs) into Assets. Set `$env:FUNKE_WIDGET_REPORT` to an absolute path for a temporary report and leave `FUNKE_WIDGET_VERIFY` unset. Start the editor, open the sample scene, select **Screen** and open **Scene authoring checks** from Tools. Check that the report ends with `save passed`.

Close the editor, set `$env:FUNKE_WIDGET_VERIFY = "1"`, restart and repeat the selection and window steps on the saved scene. The report should end with `reload passed`. Clear both environment variables after the test.

## World-space accessibility test

In a disposable copy of the authored menu, attach [WorldReaderProbe.cs](tests/Editor/WorldReaderProbe.cs) to the **World** entity and set `FUNKE_WORLD_READER_REPORT` to a writable report filename. Run the player for at least 16 updates. The probe rotates the panel, moves it offscreen, brings it back, and toggles publication while checking the HUD remains accessible. The report should contain `world reader passed`. Clear the environment variable after the test.

## Player input test

Use the saved test scene as the startup scene with a 960 × 540 game surface. Configure a [fallback font](../../Github-Docs/Documentation/Assets/Font-Fallbacks.md) with Japanese glyphs. From the repository root, set `$project` to the disposable project directory and run the following command.

```powershell
./scripts/dev/Run.ps1 -App Runtime -Project $project -InputScript packages/Funke.UI.CSharp/tests/Editor/PlayerInput.json -ScreenshotAt 46f,55f,62f,76f,100f,115f -FixedStep 60 -QuitAt 125f
```

Check for underlined `nihon` and then `日本`, committed text without an underline, and the original text after undo. The dropdown should open above the field and change from Medium to High. The last two images show the drag preview over a matching target and the completed release.

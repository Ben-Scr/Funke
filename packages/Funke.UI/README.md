# Funke.UI

Optional native game UI package. Enable `Funke.UI` in the project package list. The [engine guide](../../Github-Docs/Documentation/Packages/Funke-UI.md) describes the layout rules, lifecycle and C# integration.

- [FunkeUI.hpp](include/FunkeUI.hpp) exposes the retained document, event and draw API.
- [WidgetTree.hpp](include/WidgetTree.hpp) adds reusable builder storage and fixed-height list virtualization.
- [WidgetAuthoring.hpp](include/WidgetAuthoring.hpp) exposes scene selection, versioned canvas reads and commits, undo, redo and saving in the editor.
- [Canvas.cpp](src/Canvas.cpp) registers the Widget Canvas component for scene authoring. Use `Authored` to access its document, `Mount` to create a screen canvas or `MountWorld` to attach a world panel.
- [Document.cpp](src/Document.cpp) builds without the engine. [PackageEntry.cpp](src/PackageEntry.cpp) adapts the document to Funke input, fonts, textures and rendering.

When linking the Windows package DLL, define `FNK_IMPORT_DLL` and link `Pkg.Funke.UI.Native.lib`. Use the same architecture and runtime as the engine. Regenerate and rebuild the engine, editor, player and both packages together for 0.8.

The player publishes HUD and projected world-space controls through Windows MSAA, Android virtual views and iOS VoiceOver. See [native screen readers](../../Github-Docs/Documentation/Packages/Funke-UI.md#native-screen-readers) for adapter scope and [mobile keyboards](../../Github-Docs/Documentation/Packages/Funke-UI.md#mobile-keyboards) for surrounding text and marked ranges. [WindowsAccessibilityTests.cpp](tests/WindowsAccessibilityTests.cpp) exercises the installed provider through an SDL window. Link it with the engine, SDL3, Oleacc, Ole32, OleAut32 and Uuid.

[ScreenProjectionTests.cpp](tests/ScreenProjectionTests.cpp) checks rotated, clipped and perspective panels. Compile it as a standalone C++20 executable with the package and engine include directories, GLM and EnTT. On Windows, run [WindowsPlayerAccessibilityTests.cpp](tests/WindowsPlayerAccessibilityTests.cpp) as a separate executable with the AuthoredMenu player PID as its only argument. Link User32, Oleacc, Ole32, OleAut32 and Uuid. Keep assertions enabled. It focuses the HUD field and activates the world toggle using the OS interface.

Use `Kind::Grid` for equal-width cells and `Kind::Dropdown`, `Kind::Segmented` or `Kind::Tabs` for newline-separated choices. `Checkbox`, `Radio` (grouped by parent) and `Spinner` are ready-made controls; `Modal`, `Popover`, `Document::OpenMenu` and the `ContextMenu` event cover dialogs and menus, `Animation::Channels` and `Pose::Rotation` run several tracks and turn widgets, and `RightToLeft` mirrors a subtree. Set `Draggable` and `DropTarget` on widgets with matching `DragGroup` values. `WidgetTree::Add` takes an optional accessible name after the label. Query `Document::Semantics()` and invoke supported actions with `Perform`. `SetComposition`, `CommitComposition` and `CancelComposition` support input methods in custom hosts.

Use `Kind::Wrap` for responsive rows and `Horizontal` on a `Kind::Scroll` for strips. After layout, `SetFocus` reveals controls in nested viewports. `GetScroll` reports the offset, limit, viewport extent and axis. `GetSelection` and `SetSelection` use UTF-8 byte offsets. `EditAction::Undo` and `EditAction::Redo` act on the focused field's local history.

Screen canvases lay out in canvas units. `SetScaling(document, { ScaleMode::Project, 1 })` follows the project's UI reference resolution, `ScaleMode::Display` the monitor's content scale and `ScaleMode::Fixed` the factor alone. `GetScale` reports window pixels per unit. See [screen scaling](../../Github-Docs/Documentation/Packages/Funke-UI.md#screen-scaling).

`Widget::Radius`, `BorderWidth` and `BorderColor` round corners and draw borders; `Theme::Radius`, `BorderWidth` and `Border` are the defaults for controls. Zero inherits the theme on controls and negative forces none. `Draw::Radius` and `Draw::Ring` tell a host how to shape each quad. See [corners and borders](../../Github-Docs/Documentation/Packages/Funke-UI.md#corners-and-borders).

Use `Multiline` on a `Kind::TextField` to enable wrapping and line navigation. `HitTest`, `GetGeometry` and `SetGeometry` support interactive tools. Use **Edit UI** in Game View to move, resize and relabel authored widgets.

## C++ widget previews

On Windows x64, run [Preview-UI.ps1](../../scripts/dev/Preview-UI.ps1) from the repository root with the usual VS2022 workspace generated. The first run builds the Release native package if needed and compiles a small capture app. Subsequent runs reuse the executable and load the package directly. The app renders a real screen document in the background without opening a project.

```powershell
.\scripts\dev\Preview-UI.ps1 -List
.\scripts\dev\Preview-UI.ps1 ColorPicker
.\scripts\dev\Preview-UI.ps1 Dropdown,DropdownOpen,KitDropdown -Theme Light -Scale 1
.\scripts\dev\Preview-UI.ps1 PropertyGrid -Theme Liquid -OutputDirectory .\bin-int\review
```

The script prints the absolute PNG paths. Captures default to `bin-int/UI-Preview/captures/<sample>-<theme>-<scale>x.png`. Themes are `Dark` (default), `Light`, `EditorDark`, `EditorLight` and `Liquid`. Scale is 1, 2 (default) or 3. Samples use representative content. `Dropdown` is the core widget, `KitDropdown` is the kit control and `ColorPicker` opens a property grid's tint swatch.

To preview a custom control, add a named entry to [Samples.hpp](../../scripts/dev/ui-preview/Samples.hpp) with its width and height in canvas units. Call `c.Show(control)` for a kit control or add widgets to `c.Tree` under `k_Content`. The next invocation recompiles the preview. Use `-Rebuild` to force a preview recompile. Build logs and per-sample run logs are in `bin-int/UI-Preview/`.

## Native tests

From the repository root in a VS2022 x64 developer PowerShell, run the following. Keep assertions enabled.

```powershell
New-Item -ItemType Directory -Force bin-int/FunkeUITest | Out-Null
cl.exe /nologo /std:c++20 /EHsc /O2 /W4 /Ipackages/Funke.UI/include packages/Funke.UI/tests/DocumentTests.cpp packages/Funke.UI/src/Document.cpp /Fobin-int/FunkeUITest/ /Febin-int/FunkeUITest/Test.exe
./bin-int/FunkeUITest/Test.exe
```

The benchmark warms a document containing 1,000 progress bars. Each loop runs layout, input and paint retrieval, with zero or one value update. It checks cached layout and paint counts, draw geometry and ordinary C++ allocations. It excludes engine conversion, graphics submission, managed code and the GPU.

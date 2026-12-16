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

Use `Kind::Grid` for equal-width cells and `Kind::Dropdown` for newline-separated choices. Set `Draggable` and `DropTarget` on widgets with matching `DragGroup` values. `WidgetTree::Add` takes an optional accessible name after the label. Query `Document::Semantics()` and invoke supported actions with `Perform`. `SetComposition`, `CommitComposition` and `CancelComposition` support input methods in custom hosts.

Use `Kind::Wrap` for responsive rows and `Horizontal` on a `Kind::Scroll` for strips. After layout, `SetFocus` reveals controls in nested viewports. `GetScroll` reports the offset, limit, viewport extent and axis. `GetSelection` and `SetSelection` use UTF-8 byte offsets. `EditAction::Undo` and `EditAction::Redo` act on the focused field's local history.

Use `Multiline` on a `Kind::TextField` to enable wrapping and line navigation. `HitTest`, `GetGeometry` and `SetGeometry` support interactive tools. Use **Edit UI** in Game View to move, resize and relabel authored widgets.

## Native tests

From the repository root in a VS2022 x64 developer PowerShell, run the following. Keep assertions enabled.

```powershell
New-Item -ItemType Directory -Force bin-int/FunkeUITest | Out-Null
cl.exe /nologo /std:c++20 /EHsc /O2 /W4 /Ipackages/Funke.UI/include packages/Funke.UI/tests/DocumentTests.cpp packages/Funke.UI/src/Document.cpp /Fobin-int/FunkeUITest/ /Febin-int/FunkeUITest/Test.exe
./bin-int/FunkeUITest/Test.exe
```

The benchmark warms a document containing 1,000 progress bars. Each loop runs layout, input and paint retrieval, with zero or one value update. It checks cached layout and paint counts, draw geometry and ordinary C++ allocations. It excludes engine conversion, graphics submission, managed code and the GPU.

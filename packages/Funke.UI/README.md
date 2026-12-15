# Funke.UI

Optional native game UI package. Enable `Funke.UI` in the project package list. The [engine guide](../../Github-Docs/Documentation/Packages/Funke-UI.md) describes the layout rules, lifecycle and C# integration.

- [FunkeUI.hpp](include/FunkeUI.hpp) exposes the retained document, event and draw API.
- [WidgetTree.hpp](include/WidgetTree.hpp) adds reusable builder storage and fixed-height list virtualization.
- [WidgetAuthoring.hpp](include/WidgetAuthoring.hpp) exposes scene selection, versioned canvas reads and commits, undo, redo and saving in the editor.
- [Canvas.cpp](src/Canvas.cpp) registers the Widget Canvas component for scene authoring. Use `Authored` to access its document, `Mount` to create a screen canvas or `MountWorld` to attach a world panel.
- [Document.cpp](src/Document.cpp) builds without the engine. [PackageEntry.cpp](src/PackageEntry.cpp) adapts the document to Funke input, fonts, textures and rendering.

When linking the Windows package DLL, define `FNK_IMPORT_DLL` and link `Pkg.Funke.UI.Native.lib`. Use the same architecture and runtime as the engine. Regenerate and rebuild the engine, editor, player and both packages together for 0.4 to pick up the scene editing service and matching bridge.

Use `Multiline` on a `Kind::TextField` to enable wrapping and line navigation. `HitTest`, `GetGeometry` and `SetGeometry` support interactive tools. Use **Edit UI** in Game View to move, resize and relabel authored widgets.

## Native tests

From the repository root in a VS2022 x64 developer PowerShell, run the following. Keep assertions enabled.

```powershell
New-Item -ItemType Directory -Force bin-int/FunkeUITest | Out-Null
cl.exe /nologo /std:c++20 /EHsc /O2 /W4 /Ipackages/Funke.UI/include packages/Funke.UI/tests/DocumentTests.cpp packages/Funke.UI/src/Document.cpp /Fobin-int/FunkeUITest/ /Febin-int/FunkeUITest/Test.exe
./bin-int/FunkeUITest/Test.exe
```

The benchmark warms a document containing 1,000 progress bars. Each loop runs layout, input and paint retrieval, with zero or one value update. It checks cached layout and paint counts, draw geometry and ordinary C++ allocations. It excludes engine conversion, graphics submission, managed code and the GPU.

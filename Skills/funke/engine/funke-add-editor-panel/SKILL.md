---
name: funke-add-editor-panel
description: "Add or change a Funke Editor panel or tool window in C++ on the Funke.UI kit, including its lifecycle, menus, command palette entries and background work."
---

# Add an Editor Panel

The editor is `Funke-UIEditor`: native C++ on the Funke.UI control kit (`packages/Funke.UI/include/FunkeUIKit.hpp`), no ImGui. A dockable panel is a class derived from `UIEditor::Panel` (`Funke-UIEditor/src/Panels.hpp`), created by a `Create...Panel(ShellHost&)` function and owned by the shell (`Shell.cpp`). Code without UI that the CLI or tests also need belongs in `Funke-EditorCore/src`.

| Reference | Shape worth copying |
|---|---|
| `ProfilerPanel.cpp` | Smallest complete panel: engine state read in `Update`, settings toggles, a scrolling list |
| `StringTablesPanel.cpp` | A document with its own dirty state, save and undo |
| `LogPanel.cpp` | A long virtualized list with filters and a context menu |
| `AnimatorPanel.cpp` | Node graph, property grid and splitters |
| `BuildWindow.cpp`, `SettingsWindow.cpp` | Tools in OS windows of their own (`UI::OpenWindow`) with a worker thread and dialogs |

## How a panel draws

The kit is retained. `Build` describes the widget tree under the panel's dock content; it does not run every frame.

- `Build(tree, content)` adds widgets. Call `m_Host.Invalidate()` when the structure changes (rows added, a section folds) and the shell rebuilds after this frame's events.
- `Update(document, dt)` runs every frame before input. Pull engine changes in here and write changed values to the existing widgets; never scan the disk here.
- `HandleEvent` and `HandleKeys` receive input. Return `true` from `HandleEvent` once an event is yours.
- `FinishEdits` commits a live gesture before undo, save or Play. `OnSceneLoaded` drops every entity handle of the old scene.
- `AfterRebuild` is for work that needs the new widgets, such as focusing a rename field.

Every widget has a `Key`. Each panel owns a key range: add `k_MyPanelFirst` in `Panels.hpp` and keep all keys inside a range that overlaps no other.

```cpp
#include "ToolWidgets.hpp"
#include "Panels.hpp"

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;
		enum : Key { Root = k_MyPanelFirst, Refresh, FirstRow = k_MyPanelFirst + 100 };

		class MyPanel final : public Panel {
		public:
			using Panel::Panel;
			void Build(WidgetTree& tree, Key content) override;
			bool HandleEvent(Document& document, const Event& e) override;
			void Update(Document& document, float deltaSeconds) override;
			bool RunCommand(std::string_view command) override;
		};
	}
	std::unique_ptr<Panel> CreateMyPanel(ShellHost& host) { return std::make_unique<MyPanel>(host); }
}
```

Colors come from `m_Host.Palette()`, icons from `EditorIcons::Get`. Never hardcode either: the Dark, Light and Liquid themes replace the palette while the editor runs.

## Integration sites in the shell

1. `Panels.hpp`: the key range and the `Create...Panel` declaration.
2. `Shell.cpp`, `k_Panels`: key, title, icon, fallback icon and whether the tab can be closed.
3. `Shell.cpp`, `m_Panels["MyPanel"] = CreateMyPanel(*this);` beside the others. `k_Panels` and `m_Panels` must hold the same keys.
4. `Shell.cpp`: a **Tools** menu row, a command palette entry (`add("Toggle My Panel", "window.mypanel")`) and the `window.mypanel` command itself; follow `window.profiler`.
5. `ListParts`: name the parts tests should click (`row:Crate`).

A closed panel gets no `HandleKeys` or `HandleEvent`, but still gets `Update`. Leave early when `m_Host.IsPanelShown(key)` is false and the work only serves the view.

## Edits and undo

Record scene edits through `EditorContext` (`m_Host.Context()`): `Record(command)` for a finished `EditCommand`, `RecordStructure(label, roots, edit)` for creating, deleting or reparenting. One gesture is one step: capture the value at press, record at release. Commands live in `Funke-EditorCore/src/Undo`.

## Background work

- File work that ends in a change of the project: `m_Host.StartFileWork(title, work, index)`. The worker returns a completion that runs on the editor thread.
- Own threads: copy inputs by value, publish results under a mutex, apply them in `Update`. Never touch the scene, the document or the GPU from a worker. Join in the destructor; destroying a joinable `std::thread` ends the process.
- `Reload App` destroys and recreates every panel in the same process, so static state must survive or be reset on purpose.

## Check it

`scripts\dev\Build.ps1 UIEditor`, then `scripts\dev\Run.ps1 -KeepOpen` and `funke editor exec "uied ..."` for the [test hooks](../../../../Github-Docs/Documentation/Editor/UI-Editor.md#test-hooks). Look at the panel in Dark, Light and Liquid (`uied theme`), narrow, and at 150 % (`uied scale`). Logic without widgets gets a case in `Tests/Funke-Editor-Tests/src/UIEditorTests.cpp`. Document the panel in `Github-Docs/Documentation/Editor/UI-Editor.md`.

## Related skills
`funke-add-profiler` (instrumentation), `funke-inspector-ruleset` (Inspector fields, not panels), `funke-build-and-ship` (what Build and Build Profiles mean), `funke-code-style`, `funke-comment-style`, `funke-build-engine`.

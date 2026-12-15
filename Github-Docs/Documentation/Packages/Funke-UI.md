# Funke.UI

Funke.UI 0.4 provides retained widget trees for screen HUDs, menus and world-space panels. The native package owns layout, interaction, event buffering, animation and draw commands. The optional managed package supplies the C# builder and reactive view. Existing [entity UI](../Engine-Core/UI-Focus-Order.md) and [world-space canvases](../Engine-Core/World-Space-UI.md) remain available.

## Enable the package

In a checkout containing these packages, add `Funke.UI.CSharp` to the project's `packages` list and enable the C# scripting module. Its dependency brings in `Funke.UI`. For C++ alone, list just `Funke.UI`. Regenerate and build the [package workspace](Writing-Packages.md) against the same engine as the player. Rebuild the editor, runtime and both packages together for version 0.4. The engine provides a scene editing service and the managed bridge has new entry points. The native DLL needs a matching engine ABI sidecar on Windows.

Use the main thread. Each scene supports one screen canvas and one world canvas per world UI root. An authored canvas occupies the same slot as a script-created one. A second mount in that slot fails. Compose multiple HUDs under a shared screen root. Widgets paint over the existing entity UI for their canvas. A screen canvas works even without UI entities.

## Author a canvas in the editor

1. Enable the package, build it and open the project. Select an entity and add **UI → Widget Canvas**. Use an ordinary entity for the screen HUD. For a world panel, set up a [world UI root](../Engine-Core/World-Space-UI.md) first and add Widget Canvas to that root. Match the canvas width and height to the root's design size.
2. In the Inspector, use **Add root** to create a Column or Stack. Select it, use **Add child** to insert controls, then edit their properties while watching Game View. Each row has a stable numeric key. A parent must precede its children. Removing a parent removes its subtree. Save the scene to persist the tree.
3. In a script on the owner, use `WidgetCanvas.Authored(Entity)`. The component owns the document. Disposing this handle releases access and leaves the component mounted. Script changes affect the live document. Reapplying the component or reloading the scene restores the authored descriptors.

For script-owned canvases, use `WidgetCanvas.Mount()` or `WidgetCanvas.MountWorld(root, width, height)`. Dispose handles when the script stops. Unmounting and scene teardown invalidate outstanding handles. The [example scene](../../../packages/Funke.UI.CSharp/examples/AuthoredMenu.scene) and [script](../../../packages/Funke.UI.CSharp/examples/AuthoredMenu.cs) show a screen form alongside a world toggle. Copy both into the project's Assets tree and open the scene. Select the bio, press Enter to insert a line, then Ctrl+Enter or Cmd+Enter to submit and see the character count.

### Edit directly in Game View

With Play stopped and a camera active, enable **Edit UI** in the Game View toolbar or **Edit in Game View** in the Widget Canvas Inspector. The tool works on authored screen and world widgets. The Inspector follows the picked widget.

- Drag a widget to change its local X and Y offsets. The outline shows the proposed position. Release to apply or press Escape to cancel.
- Drag the lower-right corner to size the selected widget. Each changed dimension becomes a fixed pixel size. Untouched dimensions keep their fill or fit rule. Parent layout still controls flow and clipping.
- Double-click a widget to edit its label. Choose **Apply** to commit. A completed drag, resize or label change is one undo step. Save the scene to keep it.

Game scripts can use the same local canvas coordinates. `HitTest(x, y)` returns the frontmost visible key, including labels and disabled widgets, or zero. `GetGeometry(id)` reads offsets and size rules. `SetGeometry(id, geometry)` updates the live document. Use `TryGetBounds` for the resulting rectangle. Later submissions replace the geometry. The editor owns the undo stack and scene file.

```csharp
ulong id = canvas.HitTest(x, y);
if (id != 0)
{
    var geometry = canvas.GetGeometry(id);
    geometry.X += 12;
    geometry.Width = 240;
    canvas.SetGeometry(id, geometry);
}
```

For scene teardown, `WidgetScene.UnmountAll()` removes the current scene's live screen and world mounts and invalidates their handles. Detached previews and serialized components survive. `WidgetScene.RestoreAuthored()` mounts missing components and leaves existing live documents alone. It returns false if any slot is occupied by a different canvas. Reacquire authored handles and recreate any script-owned mounts you need. Neither operation creates an undo entry.

### Save scene edits from C#

Use an `EditorWindow` on the main thread with Play stopped and a regular scene open. The [Widget tools example](../../../packages/Funke.UI.CSharp/examples/WidgetTools.cs) adds a window under **Tools → UI → Widget tools**. `WidgetScene.TryGetSelection(out var selection)` returns the selected owner ID, widget key and scene dirty flag. A zero owner or key means nothing is selected at that level.

```csharp
if (EditorGUI.Button("Update profile"))
{
    var draft = WidgetScene.OpenSelected();
    draft[1].Spec.X += 12;
    draft[3].Text = "Player one\nReady";
    draft.Theme.Accent = 0xee945aff;
    draft.Commit("Update profile");
}
if (WidgetScene.CanUndo && EditorGUI.Button("Undo")) WidgetScene.Undo();
if (WidgetScene.CanRedo && EditorGUI.Button("Redo")) WidgetScene.Redo();
if (EditorGUI.Button("Save scene") && !WidgetScene.Save())
    EditorGUI.HintLabel("Check the scene path and external changes.");
```

- `WidgetScene.Open(entity)` or `Open(ownerId)` reads the serialized canvas in the current editor scene. A missing component yields an empty draft with `Exists == false`. Add entries to `Items` and commit to create it. Each `WidgetItem` has a mutable `Spec` and `Text`. Reorder or remove entries in the list, retaining parent-before-child order and removing or reparenting all descendants of deleted parents. `Width` and `Height` set the world canvas design size.
- `Commit(label)` validates the whole tree and records one scene undo step. `Remove(label)` removes the entire component. Both return false for no change. Invalid trees raise `ArgumentException`. A stale draft or occupied root raises `InvalidOperationException`. Reopen the draft after scene replacement, undo, redo or another edit to the component. Reacquire borrowed live handles after structural undo or redo.
- `Undo()` and `Redo()` operate on the **scene's shared history** and can affect non-UI edits. `Save()` writes the current scene, including its other pending changes. These commands return false when unavailable or blocked. History lasts for the editor session. Saved component data survives reopening.
- To persist a live document, open the target draft, call `draft.Capture(canvas)`, then `draft.Commit()`. Capture copies widget descriptors, text, target values and theme. It leaves design dimensions on the target draft. Focus, caret, scroll positions, events and active animation tracks are transient. For virtual lists, capture includes only the submitted row window.
- `canvas.Snapshot()` returns an untargeted copy. Use `draft.Build()` to create a tree or `draft.Preview(previewCanvas)` to submit the tree and theme. The preview does not change the scene. The native equivalents are in [WidgetAuthoring.hpp](../../../packages/Funke.UI/include/WidgetAuthoring.hpp).

## C# game script

```csharp
using Funke;
using Funke.UI.Widgets;

public sealed class EnergyHud : EntityScript
{
    private WidgetCanvas? canvas;

    public override void OnStart()
    {
        canvas = WidgetCanvas.Mount();
        canvas.Submit(new WidgetTree()
            .Add(new(1, Kind.Stack) { Options = Options.SafeArea })
            .Add(new(2, Kind.Progress, 1) {
                Width = 220, Height = 14, X = 24, Y = 24,
                Value = 1, Duration = .15f, Accent = 0x45c8aeff
            }));
    }

    public void OnEnergyChanged(float fraction) => canvas?.SetValue(2, fraction);
    public override void OnDestroy() => canvas?.Dispose();
}
```

For a reactive screen, derive from `WidgetView`, create state with `CreateState(initial)` and call `Update()` once on start and once per script update. Override `OnEvent` to change state. Changes coalesce into one call to `Build` per update. A view owns its canvas. Dispose the view on destruction. The [settings example](../../../packages/Funke.UI.CSharp/examples/Settings.cs) demonstrates this pattern with a simulated volume setting.

## Native C++

Link the native package, include its `include/` directory, and use `WidgetTree.hpp`. The engine-independent `Document` can also run in a test without a scene.

```cpp
using namespace Funke::UI;
if (Document* hud = Mount(scene)) {
    WidgetTree tree;
    tree.Add({ .Id = 1, .Type = Kind::Stack, .Options = SafeArea })
        .Add({ .Id = 2, .Parent = 1, .Type = Kind::Progress,
            .Width = 220, .Height = 14, .X = 24, .Y = 24, .Value = 1 });
    tree.Submit(*hud);
    hud->SetValue(2, .75f);
}
```

Retain the returned document only while mounted. Use `MountWorld(scene, entityId, width, height)` for an existing world UI root and `Authored(scene, entityId)` for a component. Supply the engine's script entity reference. `Unmount(*hud)` releases an individual script-owned mount. `Unmount(scene)` is for whole-scene teardown. For standalone tests use `Layout`, `Update`, `Paint` and `Poll` in that order. Draw spans and text views are borrowed until the next mutation or document destruction. C# exposes equivalent headless input and layout through `CreatePreview()` and `Preview(...)`. For a detached C# preview, use `Layout`, `Update` and `Paint` separately or call `Preview` for all three. `SetMeasure(measure, revision, step)` supplies an optional width callback and optional caret boundary callback. The first takes UTF-8 bytes, font size and a rich-text flag. The second takes UTF-8 bytes, a byte offset and a direction and returns the next byte boundary in that direction. Increase the revision when metrics change. Callbacks run synchronously. Do not retain spans or call back into the canvas while measuring. Mounted canvases use engine font metrics.

## Layout and controls

- Each widget has a unique nonzero 64-bit key. Declare parents before children. Parent zero denotes a root. Later siblings paint in front. Submissions with invalid geometry, duplicate keys, invalid text ranges or depth over 128 are rejected. An empty tree clears the canvas.
- Coordinates are surface pixels from the top left. Positive sizes are fixed, zero fills, and -1 measures content. In a row or column, zero-sized children share the remaining main-axis space by positive weight. A scroll container uses natural heights for zero-height children. Stack children can use alignment from 0 to 1 and pixel offsets. Parents clip descendants. Use padding on containers and gap between flow children.
- `Stack`, `Row`, `Column`, `Scroll`, `Box` and `Spacer` compose layouts. `Text` uses the default engine font. `Image` takes a texture asset UUID. Pack colors as 0xRRGGBBAA. Zero means inherit or use the control default. Foreground, accent and font size flow down the tree. `SetTheme` changes the canvas defaults.
- Configure [fallback fonts](../Assets/Font-Fallbacks.md) for characters missing from the default font. A change to the fallback list invalidates cached text measurements.
- `Button` emits Click. `Toggle` and `Slider` emit Change. `Progress` displays a value. Values are clamped to 0–1. Duration in seconds animates the fill and thumb. `BlockPointer` intercepts the primary pointer inside a panel. `Hidden` removes a subtree from layout. `Disabled` dims it and disables interaction.
- Poll for Click, Change, Scroll, Focus, Blur and Cancel. Polling consumes events. The 512-entry buffer coalesces consecutive changes for the same key and drops the oldest entry on overflow. Check `DroppedEvents`. Programmatic setters do not emit user changes. Keep application state in sync with events because a subsequent submission supplies the authoritative values.
- Use `SetValue` and `SetText` for direct changes. `Change(ReadOnlySpan<ValueChange>)` applies a batch in order and stops at the first invalid change. Earlier changes remain applied. A full submission checks every descriptor. A structural edit rebuilds native node storage, retaining focus, press, animation and scroll state for compatible keys. Cached paint commands are still submitted through the engine every frame.

## Large scrolling lists

`VirtualList` builds a fixed-height scroll viewport, a full-height content box and only the requested range of rows. The callback adds its supplied row and any children. Reserve unique keys for the viewport, content and the entire row range. Keep the viewport unpadded and the total content height at most ten million pixels.

```csharp
widgets.VirtualList(new(10, Kind.Scroll) { Height = 320 }, 11, 100,
    100_000, 32, offset.Value, static (ui, index, row) =>
    {
        row.Type = Kind.Button;
        ui.Add(row, $"Item {index + 1}");
    });
```

In `OnEvent`, assign `offset.Value = input.Value` for Scroll events from key 10. The next build moves the row window while the native viewport retains its offset. For programmatic scrolling, update the window and call `SetScroll` after layout. The default overscan is two rows on each side.

## Text and input

- `RichText` uses the engine's rich-text renderer and measurement. For example, `<b>Player</b> <color=#66DDAB>profile</color>` draws a bold name and a tinted suffix. Use plain Text for untrusted labels.
- `TextField` supports pointer selection, Shift selection, Home, End, Backspace, Delete and clipboard shortcuts. `ReadOnly` allows selection and copying. Handle `Edited` by reading `GetText(id)` and updating the state used for the next rebuild. Single-line fields submit on Enter.
- Enable **Multiline** in the Inspector, set the C++ `Multiline` flag or use `Options.Multiline` in C#. Text wraps to the field width. Enter inserts a line break and Ctrl+Enter or Cmd+Enter emits `Submitted`. Up and Down preserve the preferred horizontal position. Home and End move within a visual line. Ctrl or Cmd with Home or End goes to the first or last character. Use the wheel to scroll a long field. Pasting converts CRLF and CR to LF.
- `FocusedField` gives the active field key and `IsMultiline` reports its mode. Read selected text through `Selection`. The `Edit` actions include `NewLine`, `Up`, `Down`, `DocumentStart`, `DocumentEnd` and `Submit`. Pass `extend: true` to select during movement. Engine-hosted fields use grapheme boundaries. A standalone document falls back to UTF-8 code points.
- Navigation follows visible control order. Sliders use left and right for adjustment. The engine routes mouse, wheel and keyboard input and projects world hits through the scene camera. The primary finger follows the pointer path. Additional contacts can operate buttons, sliders and scrolling independently. Use `Touch(finger, phase, x, y)` with local pixel coordinates for synthetic contacts. End each with End or Cancel.

For a multiline field with a fixed viewport, add a TextField to the tree before submission.

```csharp
widgets.Add(new(3, Kind.TextField, 1) {
    Options = Options.Multiline, Height = 116
}, "Player one\nAdd a short bio.");
```

## Motion and rendering

```csharp
canvas.Animate(1, new() {
    To = new() { X = 24, Opacity = .8f },
    Duration = .35f, Delay = .1f, Easing = Curve.EaseOut,
    Cycles = 2, Alternate = true
});
```

A track starts at the current pose. X and Y offset the layout position. Scale resizes the layout box around its center and opacity multiplies through the subtree. Pose changes update layout and hit testing. Use `new()` to get unit scale and opacity. Available curves are Linear, Smooth, EaseIn, EaseOut and BackOut. Zero cycles repeats indefinitely. Completion emits `AnimationEnd`. Read the current pose with `GetPose`. `StopAnimation(id)` holds the pose and `StopAnimation(id, true)` snaps to the target.

Set `Widget.Material` to a UI material asset UUID to customize the widget's quads. Text continues through the text renderer. For tests or tools, pass `safe: new(left, top, right, bottom)` to `Preview`. Call `canvas.Paint(buffer)` with a reusable `WidgetPaint` to inspect bounds, clips, colors, material and texture IDs and text. `buffer.TextUtf8(index)` returns a span into that snapshot. Consume spans before filling the buffer again. The engine renders mounted documents directly without this managed copy.

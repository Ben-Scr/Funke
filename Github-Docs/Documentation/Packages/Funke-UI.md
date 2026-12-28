# Funke.UI

Funke.UI 0.8 provides retained widget trees for screen HUDs, menus and world-space panels. The native package owns layout, interaction, event buffering, animation and draw commands. The optional managed package supplies the C# builder and reactive view. Existing [entity UI](../Engine-Core/UI-Focus-Order.md) and [world-space canvases](../Engine-Core/World-Space-UI.md) remain available.

## Enable the package

Both packages ship with the engine, in the source checkout and in the Launcher's `EngineSDK/packages`. Add `Funke.UI.CSharp` to the project's `packages` list and enable the C# scripting module. Its dependency brings in `Funke.UI`. For C++ alone, list just `Funke.UI`. Regenerate and build the [package workspace](Writing-Packages.md) against the same engine as the player. Rebuild the engine, editor, runtime, mobile platform glue and both packages together for version 0.8. The native DLL needs a matching engine ABI sidecar on Windows.

Use the main thread. A scene can hold any number of screen canvases, stacked as [layers](#screen-layers), and one world canvas per world UI root. An authored world canvas occupies the same slot as a script-created one, and a second mount on that root fails with an exception that names the rule. Widgets paint over the existing entity UI for their canvas. A screen canvas works even without UI entities.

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

### Values that change every frame

A `State<T>` rebuilds the tree on every change. For a charge bar, a timer or a counter, keep a plain field instead: `Build` reads it, and `Canvas.SetValue` or `Canvas.SetText` patches the mounted widget without a rebuild. A later rebuild for another reason then still shows the current value.

```csharp
private float charge;

public void SetCharge(float value)
{
    charge = value;
    Canvas.SetValue(ChargeBar, charge);           // no Build
    Canvas.SetText(ChargeText, $"{charge * 100:0} %");
}

protected override void Build(WidgetTree widgets) => widgets
    .Add(new(ChargeBar, Kind.Progress) { Height = 12, Value = charge })
    .Add(new(ChargeText, Kind.Text) { Y = 16, Height = Size.Fit }, $"{charge * 100:0} %");
```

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

## OS windows

On desktop, native C++ can show a document in an OS window of its own, beside the game or app window, as editors do for settings, preferences or tool windows:

```cpp
#include "FunkeUI.hpp"
#include "Gui/UIWindow.hpp"
using namespace Funke::UI;

WindowOptions options;
options.Title = "Project Settings";
options.Width = 940;               // layout units; the window takes the display's scale
options.Height = 660;
options.CustomTitleBar = true;      // no OS frame: the document draws its title bar
options.TitleBarHeight = 34;
if (Document* settings = OpenWindow(options)) {
    tree.Submit(*settings);         // widgets, theme, events: as any document
}
// Every frame:
if (Funke::UIWindow* window = GetWindow(*settings); window && window->TakeCloseRequest()) CloseWindow(*settings);
```

| Call | Does |
|---|---|
| `OpenWindow(options)` | Opens the window and returns an empty screen document in it, scaled to its display (`ScaleMode::Display`; `SetScaling` changes the factor). `WindowOptions`: `Title`, `Width`, `Height`, `MinWidth`, `MinHeight` (layout units), `Resizable`, `CustomTitleBar`, `TitleBarHeight`, `Background` (`0xRRGGBBAA` behind the document), `Owned` (kept above the main window). Null on Android, iOS and the Web, which have one window, and when the window or its GPU surface could not be made |
| `CloseWindow(document)` | Closes the window; the document and anything else mounted on the window's scene go with it |
| `GetWindow(document)` | The engine's `Funke::UIWindow` of the document (null after it closed): `TakeCloseRequest()` (the close button, Alt+F4), `Focus`, `SetTitle`, `GetSize`/`SetSize`, `GetPosition`/`SetPosition`, `Minimize`, `ToggleMaximize`, `GetDisplayScale`, `RequestCapture(path)` (a PNG of its next frame) |

The engine draws the window every frame through the same path as screen layers, glass included, on its own surface of the engine's GPU device, and feeds it that window's mouse, wheel, keyboard, typed text and IME composition only. The main window's documents do not see them, and the window's documents do not see the main window's. The window shows the pointer shape its document asks for (`Document::GetCursor`, such as resize arrows over a split divider or a text beam over a field). Read its keyboard for the kit's controls with `Kit::ReadEngineKeys(keys, document)`.

With `CustomTitleBar` the window has no OS frame: within the top `TitleBarHeight` units, a point over plain widgets (boxes, rows, columns, stacks, spacers, text, images and paths) drags the window, while buttons, fields and anything with `PointerEvents` take the click. The edges resize the window when it is `Resizable`. On Windows the borderless window asks the system for rounded corners and a shadow (Windows 11), and a framed window gets a dark title bar when `Background` is dark.

The window opens centered on the main window, on the monitor the main window is on, sized with that monitor's scale and kept inside its work area. Dragged to a monitor with another scale, the document follows the new scale. Opening it does not take the focus while the app is in the background or runs as an automated `--background` run.

Lower level, the engine's `Funke::UIWindow::Open(UIWindowSpec)` (`Gui/UIWindow.hpp`) opens such a window with a detached scene of its own (`GetScene()`): any screen overlay attached to that scene is drawn in the window and fed its input, so `Mount(window->GetScene())` adds more documents (layers) to it. `UIWindow::IsSupported()` tells whether the platform has secondary windows. There is no C# API for OS windows.

## Screen layers

Each `WidgetCanvas.Mount()` adds a screen layer with its own widget tree, so a HUD, a pause menu, dialogs and a debug overlay can each come from their own script. Authored screen canvases are layers too.

| Property | Default | Effect |
|---|---|---|
| `SortOrder` | 0 | Higher layers paint above lower ones and see input first. Equal orders stack in mount order, newest on top. |
| `Visible` | true | A hidden layer does not paint or take input, and it gives up its keyboard focus. |
| `Interactable` | true | False keeps the layer painted but lets all input through, for overlays that only show information. |
| `Modal` | false | While visible and interactable, the layer takes all pointer, touch and keyboard input, even where it has no widget. |

- **Pointer and touch** go to the topmost layer with a widget under them: a control, a field, a scroll view or a container with `Options.BlockPointer`. Transparent areas let the press through to the layers below, and then to the entity UI. A drag or a `ClaimPointer` stays with the layer that started it.
- **Keyboard focus** belongs to one layer at a time. Tab and the arrow keys move within the focused layer and wrap there. When no layer has focus, Tab enters the topmost layer that has a focusable widget. A press taken by another layer, a screen reader focus, or `SetFocus` on another canvas moves the focus there. Typing, the IME and the phone keyboard follow the focused field.
- **Modal layers** block every layer below and the entity UI. The layers below keep their focus and get input back when the modal layer is hidden, made non-modal or disposed. Screen readers skip the layers below a modal layer.
- **Screen readers** list the controls of all layers in paint order, bottom layer first, as one flat list.
- **Glass** (`BackdropBlur`, `Refraction`) on an upper layer blurs the layers painted below it.

```csharp
public sealed class PauseMenu : EntityScript
{
    private WidgetCanvas? menu;

    public override void OnStart()
    {
        menu = WidgetCanvas.Mount();
        menu.SortOrder = 10;   // above the HUD at 0
        menu.Modal = true;     // the HUD below gets no input while the menu shows
        menu.Visible = false;
        menu.Submit(new WidgetTree()
            .Add(new(1, Kind.Stack) { Background = 0x00000080 })
            .Add(new(2, Kind.Button, 1) { Width = 240, Height = 56, AlignX = .5f, AlignY = .5f }, "Resume"));
    }

    public void Show(bool show) { if (menu != null) menu.Visible = show; }
    public override void OnDestroy() => menu?.Dispose();
}
```

The layer properties throw `InvalidOperationException` on previews. World canvases use `Visible`, `Interactable` and `Modal` as well; `SortOrder` only orders screen layers, which always sit in front of world canvases. In C++, use `SetLayer(document, { .Order = 10, .Modal = 1 })` and `GetLayer`.

## Screen scaling

Screen canvases lay out in canvas units and draw them at a scale factor, so one design fits every window and phone. Choose the mode under **Screen scaling** in the Widget Canvas Inspector:

| Mode | Scale factor |
|---|---|
| **Project** (default) | The project's UI **Reference Width**, **Reference Height**, **Scale Mode** and **Match Width / Height** from Project Settings, measured over the safe area. This is the rule entity UI uses, so both layers stay aligned. |
| **Display** | The monitor's content scale, such as 1.5 at 144 DPI on Windows or 2 on Retina. |
| **Fixed** | The factor alone. Factor 1 lays out in window pixels. |

**Factor** multiplies the result in every mode, from 0.05 to 100. With the default 1920×1080 reference and match 0.5, a canvas is drawn at 1× in a 1920×1080 window, at 0.5× at 960×540 and at about 1.12× on a 1080×2400 phone. Input, safe-area insets, the on-screen keyboard rectangle and screen reader bounds are converted automatically. Layout values, `TryGetBounds`, `HitTest`, `GetGeometry` and `SetGeometry` all use canvas units. **Edit UI** in Game View works in the same units. World canvases ignore scaling and keep their design size.

Scenes saved before scaling existed load as **Fixed** with factor 1 and look unchanged. New components and canvases from `WidgetCanvas.Mount()` use **Project**. A script can change the mode of a mounted screen canvas:

```csharp
canvas.Scaling = new CanvasScaling(ScaleMode.Display, 1.25f);
float pixelsPerUnit = canvas.ScaleFactor; // updated by the next layout
```

On an authored canvas, the override lasts until the component changes or the scene reloads. Previews and world canvases throw `InvalidOperationException`, and `ScaleFactor` reports 1 for them. In C++, use `SetScaling(document, { ScaleMode::Project, 1 })`, `GetScaling` and `GetScale`. In an editor draft, set `CanvasDraft.Scaling` before `Commit`. The scene key is `"scaling": { "mode": "Project", "factor": 1 }`.

## Layout and controls

- Each widget has a unique nonzero 64-bit key. Declare parents before children. Parent zero denotes a root. Later siblings paint in front. Submissions with invalid geometry, invalid text ranges or depth over 128 are rejected. An empty tree clears the canvas. A [duplicate key](#duplicate-keys) does not reject the tree: the later widget is left out and the log warns once per key.
- Coordinates are canvas units from the top left. On screen canvases they are window pixels divided by the [scale factor](#screen-scaling). Positive sizes are fixed, `Size.Fill` (0, the default) fills, and `Size.Fit` (-1) measures the content; in C++ they are `Size::Fill` and `Size::Fit`. In a row or column, zero-sized children share the remaining main-axis space by positive weight. A scroll container uses natural heights for zero-height children. Stack children can use alignment from 0 to 1 and pixel offsets. Parents clip descendants. Use padding on containers and gap between flow children.
- `Stack`, `Row`, `Column`, `Scroll`, `Box` and `Spacer` compose layouts. `Text` uses the default engine font. `Image` takes a texture asset UUID. Pack colors as 0xRRGGBBAA. Zero means inherit or use the control default. Foreground, accent and font size flow down the tree. `SetTheme` changes the canvas defaults.
- `Wrap` places children from left to right and starts a new line when the next child would overflow. Children with zero or -1 dimensions use their natural size. Set the container's height to `Size.Fit` to grow with its rows. `Gap` separates both rows and children. In the Inspector, choose **Add child → Wrap**. Use **Canvas theme** to set default colors and font size.
- Set **Horizontal** on a Scroll widget to lay out its children along X. Zero-width children use their natural widths. Wheel input passes to an enclosing scroll container when the inner viewport reaches its limit. `TryGetScroll(id, out var metrics)` returns `Offset`, `Limit`, `Viewport` and `Horizontal`. The viewport excludes padding. Call `ScrollIntoView(id)` after layout to reveal an item without focusing it.
- **Scrollbars.** A Scroll widget whose content is longer than its viewport reserves a strip for the thumb and its full hover target (the theme width plus five units). The strip sits at the right edge, at the left edge right to left, and along the bottom for Horizontal views. Its length is the viewport's share of the content and its position the scroll offset, so virtual lists show the bar for the full list. With a mouse the bar widens by 3 units and brightens under the pointer. Dragging the thumb scrolls the view, also while the pointer leaves the bar, and a press on the track pages one viewport toward it. The wheel works as before. On Android and iOS, and after touch input on other platforms, the bar is a thinner indicator that shows while the view moves and fades out about a second later; it takes no input. Views that fit show no bar and cost nothing. The theme sets the look: `Scrollbar` and `ScrollbarHover` are the thumb colors (zero uses the foreground color, faint), `ScrollbarWidth` the thickness (6 by default). `UiPalette.ToTheme` and the C++ kit's `Palette::ToTheme` set colors from the palette's muted text and text. `Options.NoScrollbar` leaves the full width or height available to content and hides the built-in bar.
- `ReadOnly` allows a toggle or slider to receive focus while blocking user value changes. Scripts can still call `SetValue`. Use `tree.TextUtf8(index)` to read a builder label by node index before the next tree mutation.
- Configure [fallback fonts](../Assets/Font-Fallbacks.md) for characters missing from the default font. A change to the fallback list invalidates cached text measurements.
- A `Toggle` draws as a switch: its label is left-aligned and a pill switch sits at the right edge (inset by `Padding`), with the accent fading in and the knob sliding across. The switch animates for 0.18 seconds when `Duration` is 0; set `Duration` for another length. Hover and press tint only the switch. The row has no background unless you set one, and then it is tinted too. The whole row is clickable.
- A `Slider` draws a slim pill track with a round knob as tall as the widget. Its height is the touch area. The knob's center follows the pointer, so both ends are reachable with the knob fully inside the track.
- Text fields and dropdowns inset their text by `Padding` when set. Otherwise the inset is 60% of the corner radius, between 12 and 24 units, so text clears rounded corners. The dropdown arrow uses the same inset from the right edge. The open list is a padded panel with the dropdown's corner radius and border (a hairline when it has none), a rounded highlight and an accent marker on the selected option.
- The focus ring follows CSS `:focus-visible`. Tab, arrow keys, gamepad navigation, Activate and screen-reader actions show it. A mouse press or touch hides it until the next keyboard or gamepad input. A focused text field keeps its ring after a tap. Standalone fields with negative `BorderWidth` show it only for keyboard focus. For a composite field, set `FieldFrame` on the immediate parent of the text input. The focus outline follows the entire container and its corner radii, including leading icons and trailing controls. Use `CustomFocus` on the input if the control supplies its own focus indicator.
- `Button` emits Click. `Toggle` and `Slider` emit Change. `Progress` displays a value. Values are clamped to 0–1. Duration in seconds animates the fill and thumb. `BlockPointer` intercepts the primary pointer inside a panel. `Hidden` removes a subtree from layout. `Disabled` dims it and disables interaction.
- Poll for Click, Change, Scroll, Focus, Blur and Cancel. Polling consumes events. The 512-entry buffer coalesces consecutive changes for the same key and drops the oldest entry on overflow. Check `DroppedEvents`. Programmatic setters do not emit user changes. Keep application state in sync with events because a subsequent submission supplies the authoritative values.
- Use `SetValue` and `SetText` for direct changes. `Change(ReadOnlySpan<ValueChange>)` applies a batch in order and stops at the first invalid change. Earlier changes remain applied. A full submission checks every descriptor. A structural edit rebuilds native node storage, retaining focus, press, animation and scroll state for compatible keys. A canvas that looks the same as in the last frame keeps its GPU data: the engine replays its recorded draws without painting, encoding or uploading anything. That holds for each canvas until something on it changes, so put parts that change every frame on a layer of their own when the rest of a large screen stands still. Canvases with a custom UI material, or that share the screen with entity widgets, are drawn anew each frame.

## Corners and borders

Every widget has `Radius`, `BorderWidth` and `BorderColor`. The canvas theme has `Radius`, `BorderWidth` and `Border` as defaults for controls: buttons, toggles, sliders, progress bars, text fields and dropdowns. All values are in canvas units, so they scale with the canvas.

| Widget value | Effect |
|---|---|
| Positive | Uses this radius or border width. Works on any widget with a background, including Box, Column and Scroll panels. |
| 0 | Controls take the theme value. Other widgets stay square and without a border. |
| Negative (-1) | Forces square corners or no border, even when the theme sets one. |

Controls without their own `Background` use the theme's Hover and Pressed colors. A control with its own `Background` is tinted instead: 16% toward white on hover and 30% toward black while pressed, alpha included, so outline buttons also show feedback. `BorderColor` 0 takes the theme's `Border` color. The border is drawn inside the widget's bounds, over its background, like CSS `border` with `box-sizing: border-box`. A widget with a border and a nearly transparent background (alpha 1, because 0 means the theme surface) is an outline button. A radius of half the short side gives a pill or circle. Slider and progress fills and the toggle knob use the widget's radius, and the focus ring follows it.

```csharp
canvas.SetTheme(new Theme { Radius = 12, BorderWidth = 1.5f, Border = 0x5a6b88ff });
widgets
    .Add(new(4, Kind.Button, 1) { Height = 60, Radius = 30, Background = 0x2f7d6dff, BorderWidth = -1 }, "Play")
    .Add(new(5, Kind.Button, 1) { Height = 60, Background = 0x00000001, BorderWidth = 2, BorderColor = 0xffce65ff }, "Settings")
    .Add(new(6, Kind.Box, 1) { Width = 160, Height = 160, Background = 0x45b2dcff, Radius = 80 });
```

In the Inspector, set **Corner radius**, **Border width** and **borderColor** on the selected widget, and the defaults under **Canvas theme**. The scene keys are `Radius`, `BorderWidth` and `borderColor` on a widget and `radius`, `borderWidth` and `border` in `theme`. Corners are anti-aliased at the output resolution. Textured `Image` widgets are rounded too, so a radius of half the size gives a round avatar. Children are clipped to their parent's rectangle; set `Options.ClipChildren` on the parent to clip them to its rounded outline instead. Paint snapshots report `Radius`, and `Ring` for outline draws.

## Gradients, shadows and images

- **Gradient:** set `BackgroundEnd` to a nonzero color and the background fades from `Background` to it. `GradientAngle` is in degrees: 0 runs left to right, 90 top to bottom. Gradients follow the widget's corners and border. `Shape = ShapeStyle.RadialGradient` makes it radial instead: from `Background` in the middle to `BackgroundEnd` at the edge.
- **Gradient stops:** more colors between `Background` (at 0) and `BackgroundEnd` (at 1) come from the widget's hint, as "position color" pairs: `tree.Add(box, "", "", Gradient.Stops((.35f, 0x45c8aeffu), (.7f, 0xf2c14effu)))`. They work with linear, radial and conic gradients, on boxes and paths.
- **Shadow:** `ShadowColor` with `ShadowBlur`, `ShadowX` and `ShadowY` draws a soft shadow behind the widget in its rounded shape. `Shape = ShapeStyle.InnerShadow` casts it inside the shape instead, as if the widget were pressed in: a well, an inset field, a pressed button. It follows rounded corners and paths.
- **Blend modes:** `ShapeStyle.BlendAdd`, `BlendMultiply`, `BlendScreen`, `BlendDarken` and `BlendLighten` mix the widget's own fill, image, shape or text with what is behind it: add and screen brighten (light, glows), multiply darkens (tinting, shading), darken and lighten keep the darker or lighter color. Children blend normally.
- **Corners of their own:** `RadiusTopLeft`, `RadiusTopRight`, `RadiusBottomRight` and `RadiusBottomLeft` override `Radius` per corner (zero takes `Radius`, negative keeps a corner square): speech bubbles, tabs rounded only on top, sheets rounded at one end. Backgrounds, borders, shadows, glass, images and `ClipChildren` follow them.
- **Gradient borders and text:** `BorderColorEnd` makes the border run from `BorderColor` to it, and `ForegroundEnd` does the same for text from `Foreground`, along `GradientAngle` (or radially or conically with those shape bits). Path outlines take `BorderColorEnd` too.
- **Text outline:** `TextOutline` (canvas units) and `TextOutlineColor` draw an outline around text, equally wide on every side with round corners. It lies outside the letters, takes no layout room and fades with the text as one picture. Glass text has none.
- **Dashed borders:** `BorderDash` dashes a box's border with dashes and gaps of that length.
- **Border sweep (work in progress):** `BorderSweep` sends a light around the border, that many turns per second (negative runs the other way): a bright head in `BorderColorEnd` (the accent when zero) with a fading tail and a soft glow, over the rest of the border in `BorderColor`. It keeps an even speed along long and short sides, follows the corners, and is drawn on the GPU every frame, so it costs no CPU work beyond the widget's repaint. Turn it on while a task, upload or backlog item is in progress: `BorderSweep = working ? .45f : 0`.
- **Clip to any shape:** `Options.ClipChildren` on a `Path` clips its children to the path's shape; on an `Image`, to the image's alpha; on a box with corners of its own, to those corners.
- **Filters:** `FilterBlur`, `Grayscale`, `Sepia`, `Invert`, `Brightness`, `Contrast`, `Saturation` and `HueRotate` change how the widget and its children look, like CSS filters: gray out a locked item, desaturate a background, blur content behind a sheet. They apply within the widget's rounded box to everything drawn there, so give a filtered widget a background of its own. A blur of 0 gives a hard shadow; a colored shadow with no offset gives a glow. Shadows may spread past the widget's row, column or stack; only a scroll view or a `ClipChildren` panel cuts them off.
- **9-slice:** `Slice` on an Image keeps that many texture pixels at each edge unscaled, so a frame or panel texture stretches without distorting its corners.
- **Fit:** `Fit` on an Image chooses `Stretch` (fill the box, the default), `Contain` (whole image, letterboxed) or `Cover` (fill the box and crop the overflow).

```csharp
widgets
    .Add(new(4, Kind.Button, 1) {
        Height = 92, Radius = 22, Background = 0x5fe0c4ff, BackgroundEnd = 0x2f8f7dff, GradientAngle = 90,
        ShadowColor = 0x2f8f7d88, ShadowBlur = 18, ShadowY = 8 }, "Play")
    .Add(new(5, Kind.Image, 1) { Width = 140, Height = 140, Radius = 70, Texture = avatar, Fit = ImageFit.Cover })
    .Add(new(6, Kind.Image, 1) { Width = 400, Height = 240, Texture = panelFrame, Slice = 24 });
```

## Vector shapes

A `Path` widget draws any shape from SVG path data in its text: `M` `L` `H` `V` (lines), `C` `S` (cubic curves), `Q` `T` (quadratic curves), `A` (arcs) and `Z` (close), absolute or lowercase relative, as in SVG. Shapes are anti-aliased at the screen's resolution, so they stay sharp at any scale.

- Coordinates are canvas units from the widget's top left. With `Fit = Contain` or `Cover`, the shape's bounds are scaled into the widget instead. Moves count toward the bounds, so an icon drawn on a 24-unit grid starts with `M0 0M24 24` to keep its margins, like an SVG `viewBox`.
- `Background` fills the shape. `BackgroundEnd` with `GradientAngle`, or `ShapeStyle.RadialGradient`, makes the fill a gradient across the shape.
- `BorderWidth` strokes the outline in `BorderColor` (zero takes the text color) with round joins and ends. The stroke width stays in canvas units when the shape is scaled. `Gap` dashes the stroke, and `Value` (0 to 1) shifts the dashes by one period, so animating it makes the dashes march.
- Holes: an inner contour wound the other way is a hole. `ShapeStyle.EvenOdd` makes every inner contour a hole.
- `ShapeStyle.ConicGradient` turns the fill around the center of the shape's bounds: from `Background` at `GradientAngle` clockwise to `BackgroundEnd` over `Slice` degrees (zero is a full turn), holding the end colors outside that span. Leading moves such as `M0 0M200 200` set the bounds, and so the center.
- A width or height of `-1` takes the shape's size. A shadow (`ShadowColor`, `ShadowBlur`) follows the shape. Shapes may reach past their box, unless `Fit` is `Cover`.

`PathData` builds the text: `MoveTo`, `LineTo`, `QuadTo`, `CubicTo`, `ArcTo`, `Close`, plus ready shapes: `Rectangle(x, y, w, h, radius)`, `Circle`, `Ellipse`, `Arc(cx, cy, r, startDegrees, sweepDegrees)` for gauges, `Ring(cx, cy, outer, inner, start, sweep)` for donut and pie slices, `Polyline(points)`, and `Smooth(points)` for a curve through points that does not swing past them. A path that is only one circular arc or a whole circle, stroked without dashes or a fill (`Arc`, `Circle`), is drawn directly by the GPU: gauges and progress rings can change every frame at no extra cost. Other shapes become a texture each time they change.

```csharp
ui.Add(new(10, Kind.Path, row) { Width = 44, Height = 44, Fit = ImageFit.Contain, Background = 0xff5fa2ff },
    "M0 0M24 24M12 20.5L4.6 13.4A4.6 4.6 0 0 1 12 7.2A4.6 4.6 0 0 1 19.4 13.4Z");   // a heart icon
ui.Add(new(11, Kind.Path, card) { Width = 200, Height = 200, BorderWidth = 12, BorderColor = 0xffb347ff },
    new PathData().Arc(100, 100, 88, -90, 250).ToString());                         // a progress ring
```

Each shape is rasterized once on the CPU and kept as a texture while it does not change; large shapes rasterize in bands on several threads. A large shape that changes from frame to frame (a morphing path, a live chart) is rasterized on a worker thread while its previous look stays on screen, so the frame never waits for it; it catches up a frame later. Moving, fading, turning or scrolling it reuses that texture. New path data or a new size draws it again: a 48 px icon takes about 0.01 ms, a 1000 × 500 chart line of 200 points about 2 ms. Shapes larger than 4096 px keep only their visible part.

## Glass

`BackdropBlur` turns a widget's rounded box into glass. What is drawn behind it shows through, blurred by that many canvas units. `Refraction` bends it near the edges like a lens, by up to that many units, with a slight color fringe and a light rim. `Background` tints the glass, and its alpha is how strong the tint is. Glass widgets that touch or overlap melt into one shape, so glass drops pulled toward each other flow together.

```csharp
ui.Add(new(20, Kind.Column, root) { Width = 460, Height = Size.Fit, Padding = 28, Radius = 32,
    BackdropBlur = 18, Refraction = 18, Background = 0xffffff1f });
```

The GPU redraws the glass every frame from what is under it, so moving content behind it, animated or scrolled, is always current. Glass only sees what is drawn before it on the same canvas and the scene under the canvas. On multisampled render targets, glass shows only its tint and rim.

**Liquid text.** A `Text` widget with `BackdropBlur` or `Refraction` and no `Background` turns its letters into glass: the scene behind shows through each letter, bent at its edges, tinted by the text color (its alpha is how strong). Wrapped text is glass line by line, bold and italic styles apply, and characters the font lacks come from the fallback fonts as in normal text.

**Glass shapes.** A `Path` with `BackdropBlur` or `Refraction` is glass in its own shape: a star, an icon, a blob. Its edges bend what is behind like the glass boxes do. A `Text` widget with a `Background` keeps its letters and gets a glass box behind them instead, like a snackbar.

**Glass lists.** A glass dropdown opens a glass option list, frosted more strongly than the field so the options stay readable, with a small glass lens on the highlighted option.

**Liquid controls.** A control with `BackdropBlur` or `Refraction` is made of glass all through: a slider's track, fill and knob, a toggle's track, fill and knob, a button's, text field's or dropdown's body, a checkbox's box, a progress bar and a segmented control's track and pill. Each part is tinted by its usual color and shows the scene through it. The parts of one control stack on each other instead of melting together. A held knob eases into a clear lens that magnifies the track under it, and the pill stretches as it slides between segments. `Toaster` takes `BackdropBlur` and `Refraction` for glass snackbars. Text, outlines and thin marks such as check strokes and carets stay solid.

Cost: each glass part is one GPU pass. Glass parts that cannot see each other and blur alike share one copy and one blur of what is behind them, so a list of glass rows costs two passes plus one per row. On multisampled render targets the glass resolves the target to read it. The showcase screen draws 39 of them; together they take about 0.6 ms of GPU time per frame at 2560 × 1440. Glass and shapes are redrawn without new textures, so moving or animating them adds no uploads.

The SKYFORGE showcase's **Liquid glass** screen shows all of it over a moving scene. Drag the two droplets together to see them melt, and use the sliders to change blur, refraction and tint live.

## Transitions

Set `Options.Animated` on a widget and it and its whole subtree animate without any script code:

- **Enter:** a widget added to the tree fades in and rises 16 units.
- **Exit:** a removed widget fades out where it was, then disappears. It no longer takes input while it fades.
- **Move:** a widget whose layout position changes, for example because a sibling above it appeared, slides to its new place.

The duration is the theme's `Transition` (0.22 s by default; 0 turns transitions off for the canvas). Hover and press colors always fade: hover in about 0.12 s, press shows at once and fades out over 0.15 s. A toggle's switch slides over 0.18 s. Explicit `Animate` tracks are unaffected.

**Folding.** `Options.Fold` animates content that opens and closes, such as a section's body under its header. A Fold widget added under a parent that was already shown grows from zero height to its content's height. Setting `Hidden` on it shrinks it to zero first, then hides it. Its children keep their full layout and are cut off at its edge, and the widgets after it move with it. A fold reversed midway turns back from its current height. The fold takes the theme's `Transition`, at most 0.2 s, with ease-out; with `Transition` 0 it snaps. Give the widget a content height (`Height = Size.Fit`). When several nested folds are added together, they grow as one. A height that changes for another reason, such as different rows, does not animate.

```csharp
// Open: add the body with Fold. Close: send it once more with Hidden added, then leave it out.
widgets.Add(new(20, Kind.Column, 10) { Height = Size.Fit, Options = Options.Fold | (open ? 0 : Options.Hidden) });
```

```csharp
widgets.Add(new(1, Kind.Column) { Options = Options.SafeArea | Options.Animated, Padding = 24, Gap = 12 });
```

## Toggles and sliders

A toggle flips on a tap, and its knob can also be dragged: it follows the finger or mouse sideways, and on release the toggle settles on the side the knob is nearer, reporting one `Change`. A drag that ends on the side it started from springs back without an event.

**`CircularSlider`** is a round slider: a dial, knob or gauge. The arc starts at `StartAngle` (degrees, 0 points right, 90 down) and runs clockwise by `Sweep` (360 is a full ring); the default is a gauge open at the bottom. Drag the knob or anywhere on the ring around it; a tap on the ring jumps there, a tap in the middle does nothing, and on a full ring a drag does not jump across the start. `Min`, `Max` and `Step` set the range; `Ticks` marks the steps around the ring. The middle shows the value (written by `Format`) and a `Caption`. `FillEndColor` makes the fill a gradient along the arc, and `BackdropBlur`/`Refraction` make the knob glass. Arrow keys and screen readers change it like a slider, named by `Name`. The arc is drawn by the GPU, so a dial of any size follows a drag in the same frame. Events: `ValueChanged` while it moves, `ValueCommitted` when a drag ends and after each key step; rebuild on `Changed`. It uses the keys from `firstId` to `firstId + 999`.

```csharp
private readonly CircularSlider heat = new(9_600_000_000, min: 10, max: 30, value: 21.5)
    { Step = .5, Caption = "Heating", Name = "Temperature", FillColor = 0xffd34fff, FillEndColor = 0xff4f6aff, Format = v => $"{v:0.0}°" };
// Build: heat.Build(tree, parent);  OnEvent: heat.HandleEvent(Canvas, e);  setup: heat.Changed += Invalidate;
```

Custom controls like it keep keyboard and screen reader support through `Options.Headless`: a native control with this option draws only its focus ring and ignores the pointer, but focus, arrow keys and screen readers still drive its value. Put one under your own drawing and handle the pointer yourself.

A slider's track runs between the centers of the knob at its two ends, so the fill ends exactly under the knob's center: it is empty at the minimum and reaches the end of the track at the maximum, which also shows correctly through a glass knob.

## Size limits, percent sizes and order

| Field | Effect |
|---|---|
| `MinWidth`, `MaxWidth`, `MinHeight`, `MaxHeight` | Clamp the measured or stretched size. 0 means no limit. Children that fill (zero size) keep these limits when they share a row or column; what a capped child cannot take goes to the other fills, so a carousel capped at 330 lets the card below it grow, and a card with a minimum makes its fill siblings shrink instead of being cut off. |
| `WidthPercent`, `HeightPercent` | Size as a percentage of the parent's content box. Overrides `Width` or `Height`. |
| `Aspect` | Width divided by height. With only one side fixed, the other follows. |
| `ZIndex` | Draw and hit-test order among siblings. Higher is in front; equal values keep tree order. |

## Ready-made controls

| Kind | Value | Behaviour |
|---|---|---|
| `Checkbox` | 0 or 1 | A box with a tick and the label after it. Click or Activate flips it and emits `Change`. |
| `Radio` | 0 or 1 | A round mark with the label after it. Radios under the same parent form one group: choosing one sets it to 1 and the others to 0, each with a `Change`. |
| `Segmented` | Selected index | Newline-separated choices in equal segments on a pill track; the accent pill slides to the chosen one. |
| `Tabs` | Selected index | The same choices as a tab row with an underline that slides under the chosen tab. |
| `Spinner` | Not used | Eight dots stepping around a circle in the accent color, for loading states. |

A `Change` event carries the chosen index in `e.Index` (C++ `e.Index()`), also for dropdowns. A radio reports through its own key: the one whose `Change` has `Value` 1 is chosen. A click picks the segment under the pointer; Left and Right step through segments when the control has focus, and Activate moves to the next one. Hover and press light only the segment under the pointer, and the pill darkens only while the chosen segment itself is pressed. Toggle and slider knobs grow by a tenth on hover and another tenth while pressed, and the keyboard focus ring goes around the switch, knob or check mark rather than the whole widget. `GetDropdown(id)` reports the count and selection of Segmented and Tabs too. Set `Options.Selected` on a list item, a card or a button to highlight it as the chosen one (its background mixes 35% toward the accent); screen readers report it as selected.

```csharp
widgets
    .Add(new(10, Kind.Checkbox, 1) { Height = 48, Value = 1 }, "Subtitles")
    .Add(new(11, Kind.Row, 1) { Height = 48, Gap = 12 })
    .Add(new(12, Kind.Radio, 11) { Value = 1 }, "Easy")
    .Add(new(13, Kind.Radio, 11), "Hard")
    .Add(new(14, Kind.Segmented, 1) { Height = 56, Value = 2 }, "Low\nMedium\nHigh\nUltra")
    .Add(new(15, Kind.Tabs, 1) { Height = 60 }, "All\nWeapons\nArmor")
    .Add(new(16, Kind.Spinner, 1) { Width = 64, Height = 64 });
```

### Disabled and read-only

`Options.Disabled` works on every widget: it dims the widget and everything inside it, and none of them takes input. `Options.ReadOnly` keeps a control readable but refuses changes from the user (code can still set values): text fields can be selected and copied but not edited; toggles, checkboxes, radios, sliders, segmented controls, tabs and dropdowns show their value but ignore input; draggables stop dragging; a `Split` keeps its dividers still. Screen readers announce both.

Every ready-made control has the same two switches, `Enabled` and `ReadOnly`. `Enabled = false` dims the whole control and it takes no input. `ReadOnly = true` keeps what makes sense for looking:

| Control | Read-only keeps | Read-only stops |
|---|---|---|
| `RangeSlider`, `CircularSlider`, `NumberField`, `ColorPicker`, `TimePicker` | the value on show | every change |
| `DatePicker` | browsing months | choosing a day |
| `Autocomplete`, `RichTextEditor` | text, styles, selection, copying | typing; the editor's toolbar is hidden |
| `Accordion` | the sections as they are | opening and closing |
| `MenuBar` | opening menus | running commands, flipping check items |
| `DataTable` | selecting rows | sorting, column resizing, reordering |
| `TreeView` | opening and selecting entries | dragging |
| `NodeGraph` | selecting, panning, zooming | moving, wiring, deleting |
| `DockSpace` | choosing tabs | dragging, resizing and closing (like `Locked` plus `LockSizes`) |
| `Carousel` | automatic turns | turning pages by hand |
| `Chart` | the chart | picking and hovering points |
| `VideoView` | play, pause, mute, fullscreen | seeking |
| `SwipeRows`, `PullToRefresh`, `BottomSheet` | the content | swiping, pulling, dragging and dismissing |
| `Rating` | the stars and value | choosing, the hover preview |
| `TagInput` | the chips | typing, adding and removing (the field and the × buttons are hidden) |
| `Pagination` | the current page | going to other pages, the page size |
| `Breadcrumbs` | the trail and the "…" menu | navigating |
| `Wizard` | Back, Next and the indicator for looking through | step checks, marking steps done, Finish |
| `CodeEditor` | text, selection, copying, the caret line | typing, Tab and auto-indent |
| `CurveEditor`, `GradientEditor` | choosing keys or stops, panning, zooming | moving, adding, removing, presets, colors |
| `Timeline` | scrubbing, playing, choosing clips, scrolling, zooming | moving, trimming and deleting clips |

## Links

`Kind.Link` is text drawn in the theme's `Link` color (`0x6cb4ffff` by default; `Foreground` overrides it) with an underline as wide as the text. It brightens on hover and darkens while pressed, takes Tab focus, and emits `Click` on a click, a tap or Enter, like a button without a background. Open the page in the handler:

```csharp
widgets.Add(new(Privacy, Kind.Link, footer) { Width = Size.Fit, Height = Size.Fit }, "Privacy policy");

protected override void OnEvent(WidgetEvent e)
{
    if (e.Type == EventType.Click && e.Id == Privacy) Application.OpenUrl("https://example.com/privacy");
}
```

Give a link `Width = Size.Fit` and `Height = Size.Fit` to size it to its text inside rows of other text; with 0 it fills its slot and centers the text. Screen readers announce it as a button. Links are whole widgets: a link inside a wrapped paragraph needs the paragraph split into a `Wrap` of Text and Link widgets.

## Tooltips

Use the fourth argument of `WidgetTree.Add` for a tooltip. Text fields reserve that argument for their placeholder and gradients can use it for intermediate color stops. It shows after the mouse rests on the widget for 0.6 s, or while a press is held for 0.45 s (the first finger on a phone). A press that showed the tooltip does not count as a click. The tooltip sits above the widget, or below when there is no room, and disappears on the next press. Long hints wrap within the canvas. Explicit line breaks are preserved.

A button's icon and caption share the button's tooltip. Disabled controls can explain why an action is unavailable. An empty `Headless` layer lets hover reach the controls underneath. A visible popup on that layer takes precedence. For kit controls, set `ToolItem::Tooltip`, `MenuItem::Tooltip` or `Property::Tooltip`. A property's secondary action can have its own `ActionTooltip`.

```csharp
widgets.Add(new(20, Kind.Button, 1) { Width = 200 }, "Reset", "", "Restores every setting on this screen");
```

## Dialogs, popovers and menus

- **Modal:** `Options.Modal` dims everything painted before the widget with the theme's `Scrim` color (`0x0000008c` by default) and keeps pointer input, Tab focus and screen readers inside it. A press outside it or Escape emits `Cancel` on the modal; close it by removing it from the tree. Combine it with `Options.Animated` so it fades in and out.
- **Popover:** `Options.Popover` behaves like Modal without the dimming. Use it for panels anchored to a button; position it from `TryGetBounds` of the anchor.
- **Dialog helper:** `WidgetTree.Dialog(panel, title, message, (id, label)...)` adds a centered modal panel with a title, a wrapped message and a row of buttons. The title, message and row take the keys `panel.Id + 1` to `+ 3`.
- **Context menus:** a right-click emits `ContextMenu` on the frontmost widget under the pointer, with `X` and `Y` in canvas units. `canvas.OpenMenu(owner, x, y, items, selected)` shows a popup menu there. The owner receives `Select` with the chosen index and then `Closed`; a press outside closes the menu with `Closed` and value -1. The menu stays open when the tree is rebuilt while its owner remains. On touch screens, open it from a `LongPress` of a `PointerEvents` widget.

```csharp
protected override void OnEvent(WidgetEvent e)
{
    if (e.Type is EventType.ContextMenu or EventType.LongPress && e.Id == Card)
        Canvas.OpenMenu(Card, e.X, e.Y, ["Buy", "Show details", "Add to wishlist"]);
    else if (e.Type == EventType.Select && e.Id == Card) Choose((int)e.Value);
    else if (e.Type == EventType.Cancel && e.Id == Confirm) confirming.Value = false;
}

protected override void Build(WidgetTree ui)
{
    if (confirming.Value)
        ui.Dialog(new(Confirm, Kind.Column) { Options = Options.Animated }, "Quit?", "Your progress is saved.",
            (Stay, "Stay"), (QuitNow, "Quit"));
}
```

## Right to left

`Options.RightToLeft` lays out a widget and everything inside it right to left, like `dir="rtl"` in HTML. Set it on the root for a whole interface:

- Rows, wraps, grids and horizontal scroll views start at the right edge; `AlignX` 0 and positive `X` offsets point from the right.
- Toggles, checkboxes and radios put their mark on the right of the label; sliders and progress bars fill from the right; Segmented and Tabs start with the first choice on the right; dropdown arrows move to the left.
- Text fields, placeholders and the labels of toggles, checkboxes, radios and dropdowns align right; centered labels stay centered. Text is shaped with a right-to-left base direction, so Arabic and Hebrew read correctly and mixed text orders like in a browser. `RichText` labels and rich fields order each line as a whole, so mixed sizes, styles and images read correctly too. `Align` Left and Right stay physical; `Auto` starts wrapped `RichText` lines at the right.
- Left and Right arrow keys act on what they point at: Left increases a slider and moves the caret forward in right-to-left text.

Arabic or Hebrew letters the widget's font lacks come from the [font fallbacks](../Assets/Font-Fallbacks.md): the fonts under **Project Settings → Graphics → Font Fallbacks**, then the platform's own fonts (Segoe UI on Windows, Noto on Android). Ship a font of your own there for the same look on every device and on the Web, and keep the `Funke.TextShaping` module on for joined Arabic letter forms.

## Split views and docking

A **Split** widget shares its space among its children by `Weight`, side by side with `Options.Horizontal` and stacked otherwise, with a draggable divider between each pair. Dragging works with the mouse and on touch screens. It emits `Change` on the Split, with the index of the divider in `Value`. `canvas.GetSplitShares(id)` returns the visible children's shares, which sum to one. Children keep their `MinWidth` or `MinHeight` (24 units by default) while the divider moves. `Gap` sets the divider thickness (6 by default). Dragged sizes survive rebuilds while the children and their weights stay the same; submit new weights to reset them. `Options.ReadOnly` freezes the dividers.

```csharp
ui.Add(new(Panes, Kind.Split) { Options = Options.Horizontal })
  .Add(new(Sidebar, Kind.Column, Panes) { Weight = 1, MinWidth = 200 })
  .Add(new(Editor, Kind.Column, Panes) { Weight = 3 });
```

A widget in front of a split that takes the pointer, such as a floating window, hides the dividers beneath it.

`DockSpace` builds IDE-style docking on top of Split. Panels sit as tabs in groups:

- **Dragging a tab** tears the panel off at once: it leaves its group, which closes up, and follows the pointer as a real window with the size it had. Escape, or letting go outside the dock, puts it back where it was. Dragging the only tab of a floating window drags the window. Panels that cannot float keep a label next to the pointer instead.
- **While dragging**, the group under the pointer shows a cross of drop targets above everything, the dragged window included. The middle joins that group, and the arms split the panel off to that side. Four more targets at the dock's edges give the panel a whole side (`OuterShare`, 28% by default). While the pointer is on a target, a highlighted preview shows the space the panel will take.
- **Dropping on a tab** inserts the panel before or after it, depending on which half of the tab you drop on; this also reorders tabs within a group. Dropping on the free part of a tab bar adds the panel at the end.
- **Letting go anywhere else** leaves the window there, slid fully into the dock if it stuck out. Move a window by its title bar, resize it at any edge or corner, and drag its tab onto a group to dock it again. Pressing a window brings it to the front.
- **Tabs** show an optional icon (an emoji or symbol, `Icon`, with an optional `IconColor`) left of the title, a tooltip, and a close button on closable panels. Floating windows with closable panels get a close button in their title bar. When the bar is too narrow, the other tabs first lose their close buttons and shorten their titles, then show only their icons, with the title as the tooltip unless the panel has its own. Tabs that still do not fit are hidden behind a **+N** button that lists every tab of the group. The chosen tab always stays visible. Give panels an `Icon` so more of them stay reachable. Style the button with the classes `dockSpace.more`, `dockSpace.moreCount` and `dockSpace.moreGlyph`.
- **Closed panels** reopen where they were with `Open(key)`: in their old group, next to their old neighbor, or as a window at the old position.
- **Layouts** save as a short string with `SaveLayout()`: split sizes, tab order, the chosen tabs and floating windows from back to front. `LoadLayout(text)` restores it, drops panels that no longer exist, and returns false for malformed text.

```csharp
private readonly DockSpace dock = new(firstId: 100_000);   // uses keys 100000..165535

public Workbench(WidgetCanvas canvas) : base(canvas)
{
    dock.Changed += Invalidate;
    var map = dock.AddPanel("map", "Map", (ui, content) => ui.Add(new(MapView, Kind.Box, content)));
    map.Icon = "\U0001F5FA\uFE0F";
    dock.AddPanel("log", "Log", BuildLog, closable: true).Icon = "\U0001F4DD";
    string saved = PlayerPrefs.GetString("layout", "");
    if (saved.Length == 0 || !dock.LoadLayout(saved)) { dock.Dock("map"); dock.Dock("log", "map", DockSide.Bottom); }
}

public void Frame()
{
    Update();               // events and rebuilds of the WidgetView
    dock.Update(Canvas);    // moves a dragged window, fits the tabs
}

protected override void Build(WidgetTree ui)
{
    ui.Add(new(Root, Kind.Stack));
    dock.Build(ui, Root);
}

protected override void OnEvent(WidgetEvent e)
{
    if (dock.HandleEvent(Canvas, e)) return;
    // ... the panels' own events
}
```

Call `dock.Update(Canvas)` once a frame after the view's `Update`: it moves a dragged window with the pointer, finds the group under it, fits the tabs to their bars, and keeps windows inside the dock when it shrinks.

| What | API |
|---|---|
| Change the layout from code | `Dock(key, target, side)`, `Float(key, x, y, width, height)`, `Open(key)`, `Activate(key)`, `Close(key)` |
| Ask about it | `IsOpen`, `IsFloating`, `ActivePanel` (the chosen tab of the group last used), `DraggedPanel`, `Panels`, `GetPanel(key)` |
| Events | `Changed` (rebuild), `PanelClosed`, `ActivePanelChanged` |
| Per panel (`DockPanel`) | `Title`, `Icon`, `IconColor`, `Tooltip`, `Closable`, `Floatable`, `Movable` (false pins the tab) |
| What users may do | `AllowFloating`, `AllowSplitting` (false only lets tabs join groups), `ResizableWindows`, `Locked` (the arrangement is fixed: no tab can be dragged and floating windows stay where they are), `LockSizes` (dividers and window edges take no drags); both together freeze the layout, while panels can still be chosen and closed |
| Look | `TabHeight`, `FontSize`, `TabRadius`, `GroupRadius`, `WindowRadius`, `ZoneSize`, `MaxTitleWidth`, `MinWindowWidth`, `MinWindowHeight`, and the colors `PanelColor`, `TabBarColor`, `ActiveTabColor`, `TabColor`, `TextColor`, `MutedTextColor`, `AccentColor`, `GroupBorder`, `WindowBorder`, `WindowShadow`, `DropZoneColor`, `PreviewColor` |

Give the panels' own drag-and-drop a different `DragGroup` than the dock's (`DragGroup`, `0xD0C0` by default). In the Inspector, choose **Split** from **Add child** and check **Horizontal** for side-by-side panes.

## Color pickers, trees and tables

Three composed controls cover editor-style screens. Like `DockSpace`, each one is a C# class that adds its widgets in your view's `Build` and takes a range of widget keys from the `firstId` you give it. Pass every event to its `HandleEvent`, rebuild when its `Changed` event fires, and call its `Update(Canvas)` once a frame where it has one.

```csharp
private readonly ColorPicker tint = new(200_000, 0x45c8aeff);          // keys 200000..200255
private readonly TreeView world = new(1_000_000);                       // keys up to 1000000 + 2^32
private readonly DataTable<Item> items = new(5_000_000_000);            // keys up to 5000000000 + 2^32

public Tools() : base(WidgetCanvas.Mount())
{
    tint.Changed += Invalidate;
    tint.ColorCommitted += color => Save(color);
    world.Changed += Invalidate;
    world.Add("forge", "The Forge", icon: "🔥").Expanded = true;
    world.Add("smith", "Smith Hadrin", "forge");
    world.NodeActivated += key => Open(key);
    items.Changed += Invalidate;
    items.AddColumn("name", "Item", item => item.Name);
    items.AddColumn("price", "Price", item => item.Price.ToString(), 100).Align = TextAlign.Right;
    items.Items = LoadItems();
}

protected override void Build(WidgetTree ui)
{
    ui.Add(new(1, Kind.Row) { Padding = 20, Gap = 20 });
    tint.Build(ui, 1);
    ui.Add(new(2, Kind.Stack, 1));
    world.Build(ui, 2);
    ui.Add(new(3, Kind.Stack, 1));
    items.Build(ui, 3);
}

protected override void OnEvent(WidgetEvent e)
{
    if (tint.HandleEvent(Canvas, e) || world.HandleEvent(Canvas, e) || items.HandleEvent(Canvas, e)) return;
}

public void Frame()
{
    Update();
    world.Update(Canvas);
    items.Update(Canvas);
}
```

**`ColorPicker`** has a saturation and brightness field, a hue bar, an opacity bar over a checkerboard, a hex field and a row of swatches. Dragging the field or a bar keeps the pointer past their edges. `ColorChanged` fires on every change, `ColorCommitted` when a knob is released, a swatch is chosen or a typed hex code is confirmed. Hex input accepts `#RGB`, `#RRGGBB` and `#RRGGBBAA`; anything else restores the current color's text. Grays and black keep their hue, so moving the brightness back up does not jump to red. For a compact form, `BuildButton(ui, parent)` adds a button with the color and its hex code, and `BuildPopup(ui, overlay)` adds the picker as a popover under it while it is open; `overlay` is a Stack that covers the screen. A tap outside or Escape closes it.

| What | API |
|---|---|
| The color | `Color` (0xRRGGBBAA), `Hue` (degrees), `Saturation`, `Brightness` |
| Parts | `ShowAlpha`, `ShowHex`, `ShowSwatches`, `Swatches` (at most 100) |
| Popover | `BuildButton`, `BuildPopup`, `Open()`, `Close()`, `IsOpen` |
| Helpers | `ColorPicker.FromHsv`, `ToHsv`, `HexText`, `TryParseHex` |
| Look | `Width`, `FieldHeight`, `BarHeight`, `Padding`, `Gap`, `Radius`, `FontSize`, `SwatchSize`, `Background`, `FieldColor`, `TextColor`, `BorderColor`, `ShadowColor` |

**`TreeView`** shows `TreeNode`s as expandable rows with an arrow, an icon, the label and a muted detail on the right, such as a count. Only the visible rows are built, so trees with thousands of nodes scroll smoothly. A click chooses a row, and with `MultiSelect` it adds or removes it. A double click raises `NodeActivated` and opens or closes a parent. A right click raises `NodeContextMenu` with the position for `OpenMenu`. `Filter` shows only the nodes whose label contains the text, with their ancestors expanded. With `AllowDragging`, rows can be dragged: the dragged row follows the pointer, the upper and lower quarter of a row show a line where the node lands before or after it, and the middle highlights the row to drop the node inside it. A node never moves into its own subtree. `TreeNode.AcceptsChildren` and `Movable`, or a `CanMove` callback, refuse other moves. `NodeMoved` reports a move once it is done.

| What | API |
|---|---|
| Nodes | `Add(key, label, parent, icon)`, `Remove`, `Clear`, `Move(key, parent, index)`, `Find`, `this[key]`, `Roots`, `Nodes`, `Count` |
| Per node (`TreeNode`) | `Label`, `Icon`, `IconColor`, `Detail`, `Expanded`, `Movable`, `AcceptsChildren`, `Tag`, `Parent`, `Children`, `Depth`; call `Refresh()` after changing them |
| Expanding | `Expand`, `Collapse`, `Toggle`, `ExpandAll`, `CollapseAll`, `Reveal(key)` (expands the ancestors and scrolls the row into view) |
| Choosing | `Select(key, add)`, `Selected`, `SelectedKeys`, `IsSelected`, `MultiSelect`, `Filter`, `VisibleCount` |
| Events | `Changed`, `SelectionChanged`, `NodeActivated`, `NodeToggled`, `NodeMoved`, `NodeContextMenu` |
| Look | `RowHeight`, `Indent`, `FontSize`, `RowRadius`, `ShowGuides`, `EmptyText`, `Background`, `TextColor`, `MutedTextColor`, `AccentColor`, `GuideColor`, `DragGroup` |

**`DataTable<T>`** shows a list of your own objects with a header row. Each column takes its cell text from a function. A column with a positive `Width` keeps it; columns without one share the rest of the table's width. Dragging the right edge of a header fixes that column's width, and a table wider than its panel scrolls sideways with its header. A click on a header sorts ascending, a second click descending, a third restores the items' own order. Sorting is stable. Without a `Compare` function, cells that are numbers sort by value and other text alphabetically. Rows are chosen and opened like tree rows (`SelectionChanged`, `RowActivated`, `RowContextMenu`). Only the visible rows are built, so 100,000 rows scroll smoothly. `Cell` replaces a column's text with your own widgets; it gets the cell's key and the first of 15 keys reserved for that cell. With `Reorderable`, rows drag to a new place while no column sorts them: the row lifts and follows the pointer, the rows in between slide aside as it passes, and the drop moves the item in `Items` (when that is a writable list such as `List<T>`) and raises `RowMoved(item, from, to)`.

| What | API |
|---|---|
| Data | `Items` (the table sorts its own copy), `Rows` (the order shown), `Refresh()` after the items changed |
| Columns | `AddColumn(key, title, text, width)`, `GetColumn(key)`, `Columns`; per column `Title`, `Width`, `MinWidth`, `ShownWidth`, `Align`, `Sortable`, `Resizable`, `Hidden`, `Compare`, `Color`, `Cell` |
| Sorting | `Sort(key, descending)`, `Sort(null)`, `SortColumn`, `SortDescending` |
| Choosing | `Select(row, add)`, `Selected`, `SelectedRows`, `IsSelected`, `MultiSelect` |
| Events | `Changed`, `SelectionChanged`, `RowActivated`, `RowContextMenu`, `SortChanged`, `ColumnResized` |
| Look | `RowHeight`, `HeaderHeight`, `FontSize`, `CellPadding`, `Striped`, `EmptyText`, `Background`, `HeaderColor`, `StripeColor`, `LineColor`, `TextColor`, `MutedTextColor`, `AccentColor` |

The SKYFORGE showcase's **Workbench** screen uses all three as dock panels: a **World** tree whose entries can be dragged into each other, the **Inventory** as a sortable table, and a **Colors** panel whose picker tints the map.

## Phone app controls

These controls are the building blocks of a phone app. They work like the docking and table controls: each is a C# class that adds its widgets in your view's `Build` and uses a range of widget keys starting at the `firstId` you give it. Pass every event to its `HandleEvent`, rebuild when its `Changed` event fires, and call its `Update(Canvas)` once a frame. Controls that animate also accept the frame time, as in `Update(Canvas, dt)`. Without it they measure the time themselves. Sheets, toasts and popovers are added to an *overlay*: a Stack that covers the screen. Build them last so they sit in front.

```csharp
private readonly Navigator nav = new(6_000_000_000);       // keys up to firstId + 1023
private readonly BottomSheet sheet = new(6_000_002_000);   // + 63
private readonly Toaster toasts = new(6_000_003_000);      // + 2047
private readonly PullToRefresh refresh = new(6_000_006_000); // + 15
private readonly SwipeRows rows = new(7_000_000_000);      // + 2^28

public Inbox() : base(WidgetCanvas.Mount())
{
    nav.Changed += Invalidate;
    nav.Push("inbox", "Inbox", BuildInbox);
    sheet.Changed += Invalidate;
    sheet.Content = (ui, body) => ui.Add(new(20, Kind.Button, body) { Height = 50 }, "Copy link");
    toasts.Changed += Invalidate;
    refresh.Changed += Invalidate;
    refresh.Refresh += () => LoadMail(then: refresh.EndRefresh);
    rows.Changed += Invalidate;
    rows.ActionInvoked += (mail, action) => toasts.Show("Deleted", ToastKind.Info, "Undo", () => Restore(mail));
}

protected override void Build(WidgetTree ui)
{
    ui.Add(new(1, Kind.Stack));
    nav.Build(ui, 1);
    sheet.Build(ui, 1);
    toasts.Build(ui, 1);
}

private void BuildInbox(WidgetTree ui, ulong page) => refresh.Build(ui, page, 30, (u, holder) =>
{
    u.Add(new(30, Kind.Scroll, holder));
    u.Add(new(31, Kind.Column, 30) { Height = Size.Fit });
    foreach (var mail in mails)
        rows.BuildRow(u, 31, mail.Key, new Widget(0, Kind.Box) { Height = 90 },
            (v, face) => v.Add(new(mail.ButtonKey, Kind.Button, face), mail.Subject),
            trailing: [new SwipeAction("delete", "Delete", 0xd9484aff) { FullSwipe = true }]);
});

protected override void OnEvent(WidgetEvent e)
{
    if (sheet.HandleEvent(Canvas, e) || toasts.HandleEvent(Canvas, e) || rows.HandleEvent(Canvas, e) ||
        refresh.HandleEvent(Canvas, e) || nav.HandleEvent(Canvas, e)) return;
    // ... the app's own buttons
}
```

**`Navigator`** keeps a stack of pages with an app bar. `Push(key, title, build, actions)` slides a new page in from the right over the current one, which moves a little to the left underneath. The back button, `Pop()` and `Back()` return. A drag from the left edge pulls the page away, follows the finger and goes back once it passes 40% of the width or is flicked. Released earlier, it springs back. Route the Android back key or Escape to `Back()`: it returns false when there is no page to go back to, so the app can close a dialog or itself instead. `actions` adds widgets at the right end of the app bar.

| What | API |
|---|---|
| Pages | `Push`, `Pop`, `PopTo(key)`, `PopToRoot`, `Replace`, `Back`, `SetTitle`, `Current`, `Depth`, `CanGoBack`, `Keys`, `Busy` |
| Events | `Changed`, `PageChanged` |
| Settings | `Transition` (`Slide`, `Fade`, `None`), `Duration`, `AllowSwipeBack`, `EdgeWidth`, `ShowAppBar`, `AppBarHeight`, `TitleAlign`, `FontSize`, `PageColor`, `AppBarColor`, `TextColor`, `AccentColor`, `LineColor` |

**`BottomSheet`** slides up from the bottom over a dimmed screen and rests at one of its `Detents`, which are shares of the overlay's height (`[.5, .92]` by default). Dragging its handle moves it between detents. A fast flick counts toward the direction it was thrown. A drag well below the lowest detent, a tap on the dimmed part or Escape closes it, unless `Dismissible` is off. `Content` builds its body, and `Title` adds a bold heading under the handle. Wider screens center it at `MaxWidth`. If you clear `Detents`, the next open, detent selection, rebuild of an open sheet or drag release restores a single half-height stop. You can also supply new stops before that operation.

| What | API |
|---|---|
| Control | `Open(detent)`, `Close()`, `SetDetent(index)`, `IsOpen`, `Detent` |
| Events | `Changed`, `Opened`, `Closed` (after the slide out), `DetentChanged` |
| Settings | `Content`, `Title`, `Detents`, `Dismissible`, `MaxWidth`, `Radius`, `Padding`, `FontSize`, `Duration`, `Background`, `HandleColor`, `TextColor` |

**`Toaster`** shows short messages at the bottom or top. Each toast has an icon for its kind (`Info`, `Success`, `Warning`, `Error`), wraps long text, and can carry one action button such as "Undo". A toast goes away after `Seconds`. The timer waits while a finger rests on it, and a sideways swipe or its × dismisses it early. When more than `MaxVisible` toasts are shown, the oldest make room. Pass `seconds: 0` to keep a toast until it is dismissed, for example "You are offline".

| What | API |
|---|---|
| Messages | `Show(text, kind, action, onAction, seconds)` (returns an id), `Dismiss(id)`, `DismissAll()`, `Count`, `Messages` |
| Events | `Changed`, `Dismissed(id, acted)` |
| Settings | `Position`, `Margin`, `MaxWidth`, `MaxVisible`, `Seconds`, `ShowClose`, `FontSize` and the colors `Background`, `TextColor`, `BorderColor`, `ActionColor`, `SuccessColor`, `WarningColor`, `ErrorColor`, `InfoColor` |

**`SwipeRows`** turns list rows into rows that slide sideways. Swiping left reveals the trailing `SwipeAction`s, such as Flag and Delete, and swiping right reveals the leading ones, such as Archive. A row let go past half its actions opens and stays open until it is tapped, swiped back or another row opens. An action marked `FullSwipe` at the edge of its side runs as soon as the row is swiped past 60% of its width, like deleting a mail. Inside a scroll view a sideways swipe holds the list still and a vertical drag scrolls it. Neither a swipe nor the tap that closes an open row reaches the row's own buttons: `HandleEvent` returns true for that click. Call `Forget(key)` when a row leaves the list.

**`PullToRefresh`** goes around a scroll view. A drag down while the list is at its top pulls the content down with growing resistance, showing an arrow and "Pull to refresh", which changes to "Release to refresh" past `Threshold`. Released there, it fires `Refresh` and keeps a spinner open until `EndRefresh()`. `BeginRefresh()` shows the spinner from code. The texts can be replaced for other languages.

When you change `Min` or `Max` on `RangeSlider`, `CircularSlider`, `NumberField` or `DatePicker`, the control immediately clamps the current selection and raises `Changed` so the view can rebuild. Changing `RangeSlider.MinGap` also adjusts the knobs, up to the full available range. These programmatic adjustments do not emit user input events such as `DateChanged` or `RangeCommitted`.

**`DatePicker`** is a month calendar. Its arrows step through the months, and a tap on the title switches to a grid of months, with the arrows then stepping through years. Today's date has a ring, days outside `Min` and `Max` are disabled, and `FirstDayOfWeek` is Monday by default. Month and day names are plain English and can be replaced with `MonthNames` and `DayNames`, because phones may lack culture data. Use it inline with `Build`, with `Width = 0` to fill its parent, or as a date button with `BuildButton` plus `BuildPopup`. Events: `Changed`, `DateChanged`. Also: `Date`, `Today`, `Format`, `ShowMonth`, `ShowTodayButton`, `TodayText`, `Text(date)`.

**`TimePicker`** shows hours and minutes with arrows that step on a tap and keep stepping, faster and faster, while held. Minutes land on multiples of `MinuteStep`. With `Use24Hour = false` it shows 12-hour time with an AM / PM switch. It works inline or as a button with a popover, like the date picker. Events: `Changed`, `TimeChanged`. Also: `Time`, `Text`, `AmText`, `PmText`.

**`NumberField`** puts − and + buttons around a text field. The buttons step by `Step` and repeat while held, and they disable themselves at `Min` and `Max`. Typed numbers may use a decimal comma or point, thousands separators and scientific notation such as `2.5e-2`. On confirmation, an invalid or overflowing number such as `1e999` leaves the previous value in place, even when the text includes a unit. `Decimals`, `Prefix` and `Suffix` shape the text, or `Format` writes it in your own words, such as "1 day" and "3 days". Events: `Changed`, `ValueChanged`.

The SKYFORGE showcase's **Phone app** screen is a small mail app built from all seven controls: an inbox that pulls to refresh, rows that swipe to archive, flag or delete with an undo toast, mails that open with a slide and close with an edge swipe, and a reminder sheet with a calendar, a time and a repeat count.

## Charts, sliders, pages and more

These controls work like the others: each one is a C# class with a key range starting at its `firstId`. Pass every event to its `HandleEvent` and rebuild when `Changed` fires. Controls that have an `Update` need it called once a frame.

**`Chart`** draws line, bar and donut charts (`Type`: `ChartKind.Line`, `Bar`, `Donut`) from widgets. Add `ChartSeries(name, values, color)` to `Series` and the point names to `Labels`. The value axis rounds to tidy numbers (steps of 1, 2, 2.5 or 5 times a power of ten) unless `Min` and `Max` are set, and bar charts always include zero. Bottom labels thin out when they would overlap. A tap, or moving a held finger, picks the nearest point or bar group and shows its values in a bubble. On a donut, a tap picks a slice: it stands out, the others fade, and the middle shows its value and share. A second tap clears it. Read the pick with `SelectedIndex` or the `Selected` event, or set it with `Select(index)`. Donut slices use `ChartSeries.SliceColors` or the chart's `Palette`. Also: `GridLines`, `ShowLegend`, `ShowDots`, `Format`, `TotalText`, `LineWidth`, `RingShare`, `FontSize`, `AxisWidth`, and the colors `TextColor`, `MutedTextColor`, `GridColor`, `TooltipColor`, `Background`. Call `Update(Canvas)` every frame: it follows the plot's size. One chart takes up to 16 series of 900 points.

```csharp
var loot = new Chart(8_000_000_000) { Format = v => $"{v:0}" };
loot.Series.Add(new ChartSeries("Gold", [120, 340, 260, 410], 0xf2c14eff));
loot.Labels.AddRange(["Mon", "Tue", "Wed", "Thu"]);
loot.Changed += Invalidate;
```

Line charts draw each series as one `Path`; `Smooth` curves it through the points, and `ShowArea` fills the area under it with a fading gradient. Donut slices are `Path` rings too. A `Line` widget is a straight stroke along its box's diagonal: from the top left to the bottom right, or with `Value = 1` from the bottom left to the top right. `BorderWidth` is its thickness (2 by default) and `Background` its color. The ends are round, or square with a negative `Radius`. Sizes may be fractions of a pixel, so a width or height of `0.01` draws a straight line. A zero size would fill the parent, as it does for every widget. For curves, outlines and diagrams use a `Path`.

**`RangeSlider`** has two knobs that choose a range between `Min` and `Max` in steps of `Step`. A press on the track moves the nearer knob there, and the knob then follows the finger. The knobs keep `MinGap` apart. Each knob is focusable and steps forward when activated by keyboard or screen reader, wrapping back at the end. `ShowLabel` shows "low – high" above the track, written by `Format`. Events: `RangeChanged` while dragging, `RangeCommitted` on release.

**`Carousel`** shows pages side by side for a sideways swipe to flip through. A swipe past 30% of the width, or a fast flick, turns the page, and a shorter one springs back. In a vertical list, the swipe holds the list still. Dots show the position, and `ShowArrows` adds ‹ › buttons for the mouse. With `Loop`, `Index` and `IndexChanged` give the same zero-based page number even while the animation wraps from one end to the other. `AutoPlay` turns pages every few seconds; meanwhile story-style bars along the top (`ShowProgress`) fill up toward the next turn, and the turns wait while the pointer rests on the carousel or a finger holds it (`IsPaused`). Tapping a dot shows its page; under the pointer a dot brightens. `Build(tree, parent, count, (tree, page, index) => ...)` builds only the shown page and its neighbours. Use keys that differ per page, because three pages exist at once. Also: `Go(index)`, `Next()`, `Previous()`, `Index`, `IndexChanged`.

**`Autocomplete`** is a text field with suggestions. While typing, entries from `Suggestions`, or from your `Provider(text)`, that contain the text appear in a list under the field. Entries that start with the text come first, and the typed part is bold in the accent color. A tap fills the field and raises `Chosen`, and so does Enter. Build the list with `BuildPopup(tree, overlay)` on a Stack covering the screen. While the list is open, it takes the screen's taps like any popover, and a tap outside closes it. Also: `MaxShown`, `MinLength`, `Placeholder`, `EmptyText`, `TextChanged`.

**Badges and loading placeholders.** `tree.Badge(id, parent, text)` puts a small pill with a count or a word at the top-right corner of a widget. Counts over 99 show as "99+", and empty text draws a plain dot. Leave a little room in the parent, because a parent clips its children. A `Skeletons` instance draws gray placeholder shapes with a light sweeping across them while content loads. Call `Begin()` in your `Build`, then `Add(tree, parent, shape)` for each shape or `AddLines(tree, parent, count)` for text lines, and `Update(Canvas)` every frame.

**Light and dark.** `UiPalette.Dark` and `UiPalette.Light` hold the colors for screens, panels, fields, text, accent and lines. `UiPalette.System` picks one by the device's setting, which `SystemTheme.PrefersDark` reads (null when the device does not say). Every ready-made control has `Apply(palette)`, and `palette.ToTheme(theme)` gives the canvas theme for the native controls, keeping the font size and shapes of the theme you pass: `Canvas.SetTheme(UiPalette.System.ToTheme(myTheme))`.

**Text field alignment.** Single-line text fields follow `Align`: `Center` or `Right` places the text, its placeholder, the caret and taps there while the text fits. Longer text scrolls from the start edge as before.

The SKYFORGE showcase's **Charts & more** screen has all of them: a chart that switches between line, bars and donut, a price range, an item search, a carousel, icons with badges, a party list that shows placeholders while it reloads, and a System / Light / Dark switch.

## Menu bars, accordions and rich text

**`MenuBar`** is the menu bar of desktop apps and editors: titles in a row, each opening a menu of `MenuItem`s. An item is a command (`Invoked`, an optional `Shortcut` shown at the right), a check item (`Checkable`, `Checked`), a separator (`MenuItem.Separator()`) or a submenu (its own `Items`), up to four levels deep. While a menu is open, moving the pointer over another title switches to it and over a submenu item opens the submenu beside it; on touch screens a tap does both. A tap beside the menus or Escape closes them. Build the bar with `Build`, the open menus with `BuildPopup(tree, overlay)` on a Stack covering the screen, pass events to `HandleEvent`, and call `Update(canvas)` every frame so the menus follow the pointer. `Chosen` reports each chosen item. The menu only shows shortcuts; handle the keys yourself.

```csharp
var file = new MenuItem("File");
file.Items.Add(new MenuItem("Save", Save, "Ctrl+S"));
var recent = new MenuItem("Open recent");
recent.Items.Add(new MenuItem("level1.json", () => Open("level1.json")));
file.Items.Add(recent);
file.Items.Add(MenuItem.Separator());
file.Items.Add(new MenuItem("Word wrap") { Checkable = true });
menu.Menus.Add(file);
```

`canvas.Hovered` returns the control under the pointer, for controls of your own that follow it.

**`Accordion`** shows collapsible sections, as in settings pages and FAQs. Each `AccordionSection` has a `Title`, an optional `Subtitle` and a `Content` builder; tapping its header opens or closes it, the arrow turns and the sections below slide. `SingleOpen` keeps one section open at a time, `Gap` above zero separates the sections into cards, and `Toggled` reports each change. Build a section's content with the keys from `Section(i) + 16` to `Section(i) + 55`; its controls' events stay yours (HandleEvent only claims the headers). Call `Update(canvas)` after building so the arrows match.

**Rich text editing.** `Options.RichEditing` on a multiline text field gives each character its own style: bold, italic, underline, strikethrough, a color and a highlight. Its text is markup, which `Submit`, `SetText` and `GetText` use: `<b>`, `<i>`, `<u>`, `<s>`, `<color=#rrggbb>` and `<mark=#rrggbb>` (eight digits add alpha), with `&lt;`, `&gt;` and `&amp;` for the literal characters. Selections count bytes of the plain text. `canvas.Format(field, action, value)` formats the selection: `Bold`, `Italic`, `Underline` and `Strike` toggle, `Color` and `Highlight` set a color (zero removes it), `Bullets` toggles "• " in front of the selected paragraphs and `Clear` removes the styles. With no selection the style applies to what is typed next. A field that lost focus to a toolbar button keeps its selection for `Format`, which focuses the field again. `canvas.TryGetFormat(field, out format)` tells what the selection shares, for lighting up toolbar buttons. Ctrl+B, I and U, undo and redo work as in word processors; Enter in a bullet list starts the next bullet, and Enter on an empty bullet ends the list.

Rich text also has headings, sizes, links, numbered lists and inline images:

| Markup | What it is | Format and API |
|---|---|---|
| `<h1>`…`</h1>`, `<h2>`, `<h3>` | A heading paragraph: bold, 1.8, 1.45 or 1.2 times the field's size. Enter at its end continues with body text. | `Format(field, FormatAction.Heading, 1..3)`, 0 makes body text |
| `<size=28>`…`</size>` | Text in its own size, in canvas units. | `Format(field, FormatAction.Size, 28)`, 0 removes it |
| `<link=https://…>`…`</link>` | A link in the theme's link color, underlined. `>`, `<` and `"` in the target are written `%3E`, `%3C`, `%22`. | `FormatLink(field, url)`; `""` removes it |
| `<li>` at a paragraph's start | A numbered paragraph. The numbers ("1. ", "2. ") are counted again after every change, and a paragraph that is not numbered starts the count anew. | `Format(field, FormatAction.Numbers)` |
| `<img=7340012345678905555 w=24 h=24 alt="Map">` | An image (a texture asset UUID, its size in canvas units) standing on the baseline. It is one character (U+FFFC in the plain text): the caret steps over it and Backspace removes it. `alt` is what screen readers say for it; write `&quot;`, `&lt;`, `&gt;` and `&amp;` inside the quotes. An image without `alt` is skipped when read aloud. | `InsertImage(field, texture, width, height, alt)` |

Lines take the height of their largest text or image, so the caret, selection, clicks and scrolling follow lines of different heights. Enter in a numbered list starts the next item, Enter on an empty item ends the list, and Backspace right after a number removes it. `Numbers` and `Bullets` swap one kind of list for the other. Undo and redo cover every format, renumbering included. `TryGetFormat` also reports `Numbers`, `Heading` (the level all selected paragraphs share), `Size` and `Link`, a 1-based index: `canvas.TryGetLink(field, (int)format.Link - 1, out var url)` reads its target. Screen readers get the plain text, with each image's alt text in its place.

A click on a link raises `EventType.Link` with the link's index as `Value`; read the target with `TryGetLink(id, (int)e.Value, out var url)`. A read-only field opens links on a click (or a tap), a field being edited on Ctrl+click (Cmd+click on Apple). Preview input passes the key as `PreviewInput.Command`.

**Links and the keyboard.** Tab reaches every link of a rich text before it moves on, and Shift+Tab goes back through them. A `RichText` label with links takes focus at its first link (its last when coming back with Shift+Tab); a rich field takes focus as itself first, then Tab steps to each of its links. The focused link gets the focus ring around its words, one ring per line when it wraps. Enter or Space on it raises `EventType.Link`, the same as a click; typing or moving the caret returns to the text. `SetFocus` on a label focuses its first link. For screen readers each link is a child node of its label or field with `Role.Link`, its text as the name (an image inside it reads its alt text; with neither, the target) and the `Focus` and `Activate` actions; `Perform(linkNode, SemanticAction.Activate)` raises the same `Link` event.

**Right-to-left rich text.** In a `RightToLeft` rich field or label, and in left-to-right ones with Arabic or Hebrew in them, each line is laid out as a whole in visual order: runs of one direction, size and style are ordered by the Unicode bidi rules, so a bold Latin word, a larger word or an image inside Arabic or Hebrew text sits where it reads. The caret, selection, highlights, underlines, link clicks and Up/Down follow that order. The ordering is a minimal Unicode Bidirectional Algorithm (strong letters, European and Arabic numbers with their separators, neutrals between them, trailing spaces); explicit embedding marks, isolates and mirrored bracket pairs are not resolved. Arabic letters stay joined across a change of size, face or color: a style change inside a word stays in one draw, and where a size change cuts a word into pieces, each cut edge between two connecting letters gets an invisible ZWJ (U+200D), so the letters keep their initial, medial and final forms (Arabic, Syriac and N'Ko joining rules).

**`RichTextEditor`** puts a toolbar over such a field: a paragraph style (body, heading 1 to 3), a text size (`Sizes`), bold, italic, underline, strikethrough, text colors (`Colors`), a highlight (`HighlightColor`), bullet and numbered lists, a link, an image and clearing the formatting, with the buttons lit for the selection. The toolbar wraps onto more rows when the editor is narrow. The link button opens a row with the address (`LinkPlaceholder`), Apply, Remove on a link and Cancel; Enter applies, Escape cancels. The image button shows when `ImageRequested` has a handler: pick a texture there, now or later, and pass it to `editor.InsertImage(canvas, texture, width, height)`. `LinkClicked` reports the target of a clicked link. Read and set the markup with `Text`; `TextChanged` reports edits. Set `Height` to zero to fill the parent.

```csharp
var notes = new RichTextEditor(NotesKeys) { Text = "<h1>Notes</h1>\n<li>Read the <link=https://funke.dev>guide</link>" };
notes.Changed += Invalidate;
notes.ImageRequested += () => notes.InsertImage(Canvas, iconTexture, 24, 24);
notes.LinkClicked += url => Application.OpenUrl(url);
// Build: notes.Build(ui, parent);   Events: notes.HandleEvent(Canvas, e);   Each frame: notes.Update(Canvas);
```

**`RichTextEditor`** also takes `Radius` and `BorderWidth`; set both to zero when it fills a panel that has its own frame.

**`VideoView`** plays a video with player controls: a round play button over the picture while paused (a replay button at the end), a spinner until the first frame, and a bar with play and pause, the time, a seek bar and mute that hides after `HideAfter` seconds of playing. Tapping the picture shows the bar, or plays and pauses while it shows. `Open(path, play, loop)` opens a file through the engine's `VideoPlayer` (MP4 with H.264/AAC; Windows and Android decode video, other platforms show "This video can't play here"); `Attach(source)` plays any `IVideoSource` of your own. Bundle a video in `Assets` and open it from `Path.Combine(Application.DataPath, ...)`. With `Height = Size.Fit` the view takes the video's shape; zero sizes fill the parent. `Ended` reports the end, `Muted`, `Play`, `Pause` and `TogglePlay` drive it from code. Call `Update(canvas)` every frame and `Dispose` it when done. Moving the pointer over the seek bar (or dragging it) shows the frame and time there above the bar, decoded by a second, silent player (`ShowPreview`; `Attach(source, scrub: second)` for your own sources). Set `FullscreenParent` to a Stack covering the screen to get a fullscreen button: the video then covers the screen until the button or Escape brings it back (`Fullscreen`, `FullscreenChanged`).

```csharp
var trailer = new VideoView(TrailerKeys) { Width = 640 };
trailer.Changed += Invalidate;
trailer.Open(Path.Combine(Application.DataPath, "Video", "Trailer.mp4"), loop: true);
// Build: trailer.Build(ui, parent);   Events: trailer.HandleEvent(Canvas, e);   Each frame: trailer.Update(Canvas);
```

The SKYFORGE showcase's **Workbench** has all of them: a menu bar over the docked panels, an Options panel with collapsible sections, Field notes in a rich text editor and a Trailer panel with a video.

## Shortcuts, context menus, styles and binding

**Keyboard shortcuts.** `Shortcuts` runs actions on key chords: `keys.Add("Ctrl+S", Save)`. Chords read "Ctrl+Shift+Z", "Alt+F4", "F5", "Delete" or "Ctrl+="; Ctrl also matches Cmd on macOS. While a text field is being edited, the keys it needs itself (typing, Ctrl+A/C/V/X/Z/Y/B/I/U, arrows, Delete) stay with the field, and other chords such as Ctrl+S still run. Call `keys.Update(Canvas)` every frame; `Enabled = false` pauses them (for a modal dialog), and `Handle(chord)` runs one from your own input code. `menuBar.BindShortcuts(keys)` makes every menu item with a `Shortcut` run on its keys, checking and flipping like a click.

**Context menus.** `ContextMenu` opens the same `MenuItem`s as the menu bar, separators, check items and submenus included, at a point: `context.Open(items, e.X, e.Y)` on a `ContextMenu` or `LongPress` event. Submenus open beside their item on hover or tap (to the left when there is no room), and a tap outside or Escape closes the menu. Build it with `BuildPopup(tree, overlay)` on a Stack covering the screen, and pass events and `Update` like the menu bar. `menuBar.OpenAt(items, x, y)` does the same with a bar's popup.

**Virtual grids and wrapping lists.** `tree.VirtualGrid(scroll, content, firstItem, count, itemWidth, itemHeight, offset, build)` lays out as many columns as fit (cells stretch to fill the row) and builds only the rows in view, for galleries and inventories with thousands of items. `VirtualLayouts.LayoutWrap(width, count, itemWidth, lineHeight)` breaks items of different widths into lines once, and `tree.VirtualWrap(...)` builds only the lines in view, for tag clouds. Like `VirtualList`, the viewport is a Scroll with its size set (measure it with `TryGetBounds`), and the offset is the Scroll event's Value.

**Styles.** A `StyleSheet` holds named `Style`s, like CSS classes, plus defaults per kind: `tree.Add(sheet, new(id, Kind.Button, parent), "primary large", "Save")`. A style fills only what the widget leaves unset, so values written on the widget win, then earlier classes, then the kind's defaults. `BasedOn` builds one style on another, and `Options` in a style add up. `StyleSheet.Default(palette)` has card, panel, title, subtitle, muted, primary, secondary, danger, ghost, pill, chip, field and glass in the palette's colours; build it again after switching palettes. Unknown class names throw, so typos show at once.

**Binding.** `Bindings` links native controls to `State<T>` values both ways: `bind.Toggle(tree, widget, sound)`, `bind.Slider(tree, widget, volume, 0, 100)`, `bind.Choice(tree, widget, mode, "Easy\nHard")`, `bind.Text(tree, widget, name)` and `bind.Button(tree, widget, Save, "Save")`. The control shows the state, and the user's change writes it back, which rebuilds the view. Call `bind.Clear()` at the start of Build and pass events to `bind.Handle`. Values that change every frame skip rebuilds with `bind.Live(id, () => charge)` and `bind.LiveText(id, () => time)`, pushed by `bind.Update(Canvas)`.

**Ready-made controls.** Sheets restyle the ready-made controls too; see [Text and styles of the ready-made controls](#text-and-styles-of-the-ready-made-controls).

**Named keys.** `Ids` gives widget keys from names, so separately built parts cannot collide: `Ids.Of("hud/crosshair")` is the same in every run, and `new Ids("hud")["crosshair"]` keeps a part's names apart from another's. Keys have the top bit set, clear of small hand-written numbers, and their low 16 bits free for a control's key range.

### Duplicate keys

Two widgets with the same key in one submission keep the screen running: the first widget stays, the later one is left out, and widgets that name the key as their parent join the first one. The engine log gets one warning per key and canvas, naming both widgets' kinds, labels, positions in the tree and parents:

```text
[Funke.UI] Widget key 8 is used twice in one tree: a Text "+" (widget #4, parent 3) and a Text "Audio" (widget #12, parent 10). The Text was left out and widgets under key 8 joined the Text. Added by PauseMenu.Build (PauseMenu.cs:42). Give separately built parts their own keys, for example new Ids("hud")["crosshair"].
```

"Added by" appears when the package is compiled for Debug: `WidgetTree.Add` then notes where a key was added twice, as the ready-made control that built it and the game code that ran it (`Timeline.Build via Editor.Build (Editor.cs:80)`). `canvas.DuplicateKeys` lists every reported key (`DuplicateKey` with `Id`, `First`/`Second` kinds, their parents and tree indexes), and the `DuplicateKeyFound` event passes each new one with the warning text. A tree with a duplicate is rebuilt in full on every submission, so fix it rather than live with it. Canvases saved from the editor or `CanvasDraft.Commit` still reject duplicates. Give parts built separately their own [named keys](#shortcuts-context-menus-styles-and-binding) so they cannot collide.

## UI inspector

`UiInspector` shows what a screen canvas holds while the game runs. Open it with **Ctrl+Shift+I** (in the editor and in builds with the [developer console](../Editor/Testing.md#developer-console)), the console command `ui.inspect`, or from code:

```csharp
var inspector = UiInspector.Attach(canvas);   // inspector.Dispose() closes it
```

It draws a panel on its own [screen layer](#screen-layers) above the game's. **Pick** highlights the widget under the pointer; a click or tap selects it without reaching the game. The panel shows the selection's kind and key, its parent chain, laid-out rectangle, size rules, background, text color, padding, gap, font size and style, corner radius, border, options, whether it is enabled and read-only, its value, text, accessible name and screen-reader role, plus the latest events the canvas delivered for it through `Poll`. **Up** selects the parent, rows of the hierarchy select their widget, and with several screen canvases **Canvas** switches between them. The outline is four thin edges, so taps inside the outline still reach the game.

| Console command | Does |
|---|---|
| `ui.inspect` / `on` / `off` | Toggles, opens (next frame, on the newest screen canvas) or closes it |
| `ui.inspect pick <x> <y>` | Selects the frontmost widget at canvas units x, y and prints its description |
| `ui.inspect select <key>` | Selects by key (decimal or `0x` hex) |
| `ui.inspect info` | Prints the selection's description |
| `ui.inspect canvas <n>` | Inspects the n-th screen canvas |

With the editor bridge: `funke editor exec "ui.inspect"`, then `funke editor exec "ui.inspect pick 400 450"` and `funke editor screenshot`. `UiInspector.Shortcut` changes the chord and `UiInspector.ShortcutEnabled` forces it on or off. From code, `Select`, `PickAt`, `WidgetAt`, `Describe(key)`, `Events` and `EventsOf(key)` give the same information, for tests too: pass a preview canvas as the second argument of `Attach` and call `Update()` after `Preview`.

The queries behind it are public on `WidgetCanvas`: `TryGetWidget(key, out WidgetInfo info)` returns the submitted spec (with the current value), label and accessible name; `GetChildren(key)` lists children in tree order (zero lists the roots); `HitTestAll(x, y, keys)` returns every widget under a point, front to back. In C++ these are `Document::GetWidget`, `GetChildren`, `HitTestAll` and `Duplicates`.

## Text and styles of the ready-made controls

### Languages

Every text a ready-made control shows or reads out ("Delete clip", "Next", "Page 2 of 5", month names, validation messages) comes from `UiStrings`, keyed by stable ids such as `timeline.deleteClip`, `common.next` or `wizard.finish`. English and German ship built in; `UiStrings.BuiltIn("en")` lists every key. A lookup takes, in order:

1. an override for the current language, then one for every language (`UiStrings.Override(key, text, language)`, null text removes it);
2. the game's own translation of `funke.ui.<id>` in `Assets/Localization/<code>.json`, when the game has that key (see [Localization](../Engine-Core/Localization.md));
3. the built-in set for the language (a regional code such as `de-AT` uses `de`), then English, then the id itself.

`UiStrings.Language` follows the engine's `Localization.CurrentLanguage` unless you set it (`UiStrings.Language = "de"`, empty to follow again). Switching languages, at runtime too, raises `UiStrings.Changed`, and every control raises its own `Changed`, so views rebuild in the new language. Texts with values use `{0}` placeholders (`"common.pageOf": "Seite {0} von {1}"`). Text properties you set yourself, such as `wizard.NextText` or `tags.Placeholder`, win over every language; set them back to null to follow `UiStrings` again.

```csharp
UiStrings.Language = "de";                              // built-in German
UiStrings.Override("wizard.finish", "Los geht's", "de"); // reword one text
UiStrings.Override("common.back", "Retour", "fr");      // start a language of your own
```

### Styles

A `StyleSheet` also restyles the parts of the ready-made controls. Give one to a control (`timeline.Styles = sheet`), or to every control in a view (`view.Styles = sheet`, the same as `tree.Styles`); a control's own sheet comes first. Each part carries style classes, and every class the sheet defines writes its values over the part (unlike `Apply`, which only fills unset values), generic classes first and specific ones last. Classes the sheet does not define are skipped, and without a sheet the controls look as before; `Apply(UiPalette)` still sets their base colors. Colors, radius, borders, shadows and font size are safe to change; sizes and padding can clash with a control's own layout. The sheet is read at build time, so rebuild after changing a sheet in place.

```csharp
var warm = 0xf2a03dffu;
view.Styles = new StyleSheet()
    .Define("button.primary", new Style { Background = warm, Radius = 4 })   // Wizard Next, Apply buttons, ...
    .Define("button.icon", new Style { Radius = 20 })                         // every icon tool button
    .Define("timeline.clip", new Style { Radius = 2, BorderColor = 0xffffffff })
    .Define("wizard.step.current", new Style { BorderColor = warm, Foreground = warm });
```

`tree.Part("classes")` tags the widget added last, for controls of your own; `tree.PartOf(index)` reads the classes back. Classes ending in a state (`.chosen`, `.selected`, `.current`, `.on`, `.hover`, ...) are added next to the plain class while the part is in that state.

| Classes | Parts |
|---|---|
| `button.primary`, `button.secondary`, `button.ghost` | Main, secondary and borderless text buttons in every control |
| `button.icon`, `button.icon.on`, `button.icon.glyph` | Icon tool buttons, lit ones, and the icon path inside |
| `accordion` (`.joined`), `.section` (`.joined`), `.header` (`.expanded`), `.title`, `.subtitle`, `.arrow` (`.expanded`), `.content`, `.line` | Accordion |
| `autocomplete.field`, `.list`, `.row`, `.rowText`, `.empty` | Autocomplete |
| `badge` (`.dot`), `skeleton` | Badges, skeleton shapes |
| `bottomSheet`, `.handle`, `.title`, `.body` | Bottom sheet |
| `breadcrumbs`, `.crumb`, `.crumbText`, `.home`, `.separator`, `.more`, `.current`, `.currentText` | Breadcrumbs |
| `cameraView`, `.message` | Camera view |
| `carousel`, `.arrow`, `.dots`, `.dot` (`.active`), `.progress`, `.progressFill` | Carousel |
| `chart`, `.plot`, `.gridLine`, `.axisLabel`, `.label`, `.bar` (`.selected`), `.line`, `.area`, `.dot` (`.selected`), `.slice` (`.selected`), `.legend`, `.legendSwatch`, `.legendText`, `.cursor`, `.tooltip`, `.tooltipLabel`, `.tooltipValue`, `.centerValue`, `.centerLabel` | Charts |
| `circularSlider`, `.track`, `.fill` (`.gradient`), `.ticks`, `.knob`, `.value`, `.caption` | Circular slider |
| `codeEditor`, `.gutter`, `.lineNumber` (`.current`), `.currentLine`, `.field`, `.scrollBar`, `.scrollThumb`, `.status` | Code editor |
| `colorPicker` (`.popup`), `.field`, `.track`, `.knob`, `.preview`, `.hex`, `.swatch` (`.chosen`), `.button`, `.buttonSwatch`, `.buttonText` | Color picker |
| `curveEditor`, `.toolbar`, `.preset`, `.tool`, `.readout`, `.plot`, `.grid`, `.axis`, `.gridLabel`, `.curve`, `.hold`, `.key` (`.chosen`), `.handle`, `.handleLine` | Curve editor |
| `dataTable`, `.header`, `.headerCell` (`.sorted`), `.headerText` (`.sorted`), `.grip`, `.line`, `.row` (`.selected`, `.striped`), `.cell`, `.empty` | Data table |
| `datePicker`, `.arrow`, `.title`, `.weekday`, `.day` (`.selected`, `.today`, `.outside`), `.month` (`.selected`), `.today`, `.button`, `.buttonIcon`, `.buttonText` | Date picker |
| `dockSpace`, `.group`, `.tabBar`, `.tab` (`.active`), `.tabIcon` (`.active`), `.tabTitle` (`.active`), `.tabClose`, `.tabCloseGlyph`, `.tabAccent`, `.more`, `.window`, `.windowClose`, `.dropPreview`, `.dropZone` (`.hover`) | Dock space |
| `fileDropZone` (`.hover`), `.icon`, `.title`, `.hint`, `.browse` | File drop zone |
| `gradientEditor`, `.bar`, `.barFrame`, `.pointer` (`.chosen`), `.marker` (`.chosen`), `.info`, `.readout`, `.remove` | Gradient editor (its color picker uses the `colorPicker` classes) |
| `menuBar`, `.title` (`.open`), `.menu`, `.item` (`.open`), `.itemText` (`.disabled`), `.shortcut`, `.check`, `.arrow`, `.separator` | Menu bar and context menu |
| `navigator`, `.appBar`, `.back`, `.title`, `.line`, `.page` | Navigator |
| `nodeGraph`, `.background`, `.gridLine`, `.wire`, `.node` (`.chosen`), `.outline` (`.chosen`), `.header`, `.icon`, `.title`, `.port` (`.target`), `.portLabel`, `.zoomBar`, `.zoomButton`, `.zoomLevel` | Node graph |
| `numberField`, `.button`, `.field` | Number field |
| `pagination`, `.summary`, `.arrow`, `.page` (`.current`), `.ellipsis`, `.pageSize` | Pagination |
| `pullToRefresh`, `.indicator`, `.spinner`, `.arrow` (`.armed`), `.text` | Pull to refresh |
| `rangeSlider`, `.label`, `.track`, `.fill`, `.knob` (`.dragging`) | Range slider |
| `rating`, `.star` (`.filled`, `.hover`), `.value` | Rating |
| `richText`, `.toolbar`, `.dropdown`, `.tool` (`.on`), `.swatch` (`.current`), `.divider`, `.field`, `.linkRow`, `.linkField`, `.linkButton` | Rich text editor |
| `swipeRows.row`, `.face`, `.action` | Swipe rows |
| `tagInput`, `.box`, `.tag`, `.tagText`, `.remove`, `.removeGlyph`, `.field`, `.notice`, `.popup`, `.suggestion`, `.suggestionText` | Tag input |
| `timePicker`, `.column`, `.arrow`, `.value`, `.separator`, `.amPm`, `.button`, `.buttonIcon`, `.buttonText` | Time picker |
| `timeline`, `.toolbar`, `.tool` (`.on`), `.time`, `.body`, `.header`, `.trackName`, `.lane` (`.alternate`), `.ruler`, `.rulerLabel`, `.clip` (`.chosen`), `.clipLabel`, `.playhead` | Timeline |
| `toaster`, `.toast` (`.info`, `.success`, `.warning`, `.error`), `.icon`, `.text`, `.action`, `.close` | Toasts |
| `treeView`, `.row` (`.selected`), `.arrow`, `.icon`, `.label` (`.selected`), `.detail`, `.guide`, `.dropMark`, `.ghost`, `.empty` | Tree view |
| `videoView`, `.message`, `.bigPlay`, `.bigPlayGlyph`, `.controls`, `.button`, `.time`, `.seek`, `.previewTime` | Video view |
| `wizard`, `.indicator`, `.step` (`.current`, `.done`), `.check`, `.line` (`.done`), `.stepTitle` (`.current`), `.stepSubtitle`, `.page`, `.error`, `.buttons`, `.back`, `.next`, `.cancel` | Wizard |

## Node graphs

**`NodeGraph`** is a node editor, like the ones used for shaders, dialogue or quests: boxes with inputs on the left and outputs on the right, joined by curved wires.

```csharp
private readonly NodeGraph recipe = new(12_000_000_000);   // keys up to firstId + 2^32

recipe.Changed += Invalidate;
recipe.AddNode("ore", "Iron ore", 0, 0).Output("metal", "Metal", "metal", 0x9aa7b8ff);
recipe.AddNode("furnace", "Furnace", 270, 40).Input("metal", "Metal", "metal").Output("bar", "Iron bar", "item");
recipe.Connect("ore", "metal", "furnace", "metal");
recipe.WireDropped += (node, port, isOutput, x, y) => OfferNodesAt(x, y);
// Build: recipe.Build(ui, parent); OnEvent: recipe.HandleEvent(Canvas, e); every frame: recipe.Update(Canvas)
```

- **Nodes** have a title bar (`Title`, `Icon`, `Color`), a `Width`, a place in graph units (`X`, `Y`) and up to eight inputs and eight outputs. `Content` with `ContentHeight` adds your own widgets under the ports, such as a progress bar or a preview. The builder gets the body's key and the current zoom. Drag a node by its title bar. It lands on multiples of `Snap`, and a tap selects it (`MultiSelect` adds to the selection, and dragging a chosen node then moves all chosen ones). A double tap raises `NodeActivated`.
- **Wires** are drawn from an output to an input by dragging between their dots. The nearest fitting port within reach lights up. Ports with the same `Type` join, and an empty type joins any. An input takes one wire unless it is `Multiple`, so a new wire replaces the old one. Loops are refused unless `AllowLoops` is set, and `CanConnect` can refuse more. Dragging a wire off an input moves it to another input or removes it. A wire dropped on empty space raises `WireDropped` with the place in graph units, for example to offer new nodes there. `Connect`, `Disconnect` and `Check(link)` (the reason a wire cannot be made) do the same from code. Events: `LinkAdded`, `LinkRemoved`.
- **View.** Drag the background to pan, and tap it to clear the selection. Pinch, or use the − / % / + / Fit buttons (`ShowZoomButtons`), to zoom. `PanX`, `PanY`, `Zoom` with `MinZoom` and `MaxZoom`, `ZoomAt(factor, x, y)` and `Fit()` do the same from code. A grid of `GridSize` moves with the view.
- Also: `RemoveNode` (takes its wires along), `Clear`, `Find`, `Nodes`, `Links`, `SelectedNodes`, `Select`, `NodeHeight`, `PortPosition`, `ContextMenu` (a right click on a node or the background), `Apply(palette)`, and the colors `Background`, `GridColor`, `NodeColor`, `HeaderColor`, `TextColor`, `MutedTextColor`, `AccentColor`, `WireColor`, `BorderColor`.

Every control claims a range of widget keys starting at its `firstId`; the tree, table, swipe rows and graph take 2^28 to 2^32 keys. Keep the ranges apart: a control's `HandleEvent` returns true for any key in its range, so an overlapping range swallows the other control's events. The showcase's **Workbench** has a **Recipe graph** panel where ore and coal feed a furnace, an anvil and an enchantment. A wire dropped on empty space there adds a note node at that spot.

## Tags, ratings, pages and wizards

These work like the other ready-made controls: a C# class with a key range from its `firstId`, `Build(tree, parent)`, `HandleEvent(canvas, e)`, a `Changed` event to rebuild on, `Enabled`, `ReadOnly` and `Apply(palette)`. Interactive parts are focusable and named for screen readers, and the icons are vector paths.

**`TagInput`** (keys `firstId` to `+1023`) collects tags as chips, such as skills, labels or recipients. Enter, a comma or a semicolon (`Separators`) turns the typed text into a tag. A chip's × removes it, and so does Backspace in the empty field (the last chip). `MaxCount` limits the number (the field goes away when it is full), `AllowDuplicates` (off: "Fire" and "fire" are the same), `OnlySuggestions`, `Normalize` and `Validate` decide what is taken; a refused tag shows why under the field and raises `TagRejected`. `Suggestions` or `Provider` fill a list under the field that matches like `Autocomplete` and leaves out tags already chosen. Build it with `BuildPopup(tree, overlay)` on a Stack covering the screen. Call `Update(canvas)` every frame (it reads Backspace). Also: `Tags`, `Add`, `Remove`, `RemoveAt`, `RemoveLast`, `Clear`, `TagAdded`, `TagRemoved`, `Field`.

**`Rating`** (keys to `+63`) shows stars, `Stars` of them (5). A tap or a drag across them picks a value, in half stars with `AllowHalf`. With the mouse, the stars under the pointer light up before the click (`HoverColor`; call `Update(canvas)` every frame). A tap on the chosen value clears it (`AllowClear`). Arrow keys and screen readers step it through a headless slider. `ShowValue` writes the number after the stars, and `ReadOnly` turns it into a display for review scores. Events: `ValueChanged`, `ValueCommitted`.

**`Pagination`** (keys to `+63`) shows previous and next arrows around page numbers, with "…" for the pages left out (`Siblings` beside the current one, `Boundary` at each end; `Pagination.Items` gives the list). Pages count from zero in code. Set `TotalItems` and `PageSize`, or `PageCount` alone. With `TotalItems` set, `ShowSummary` writes "21–40 of 245" (`SummaryFormat`). `PageSizes` adds a dropdown of page sizes. Choosing another size keeps the first item on screen. Events: `PageChanged`, `PageSizeChanged`. Use `Go(page)` to navigate. `Range` gives the zero-based start and exclusive end of the page. With `TotalItems` set, the end never exceeds the total, even at `int.MaxValue`. An empty list has one page with range `(0, 0)`. With only `PageCount` set, range endpoints are capped at `int.MaxValue`.

**`Breadcrumbs`** (keys to `+127`) shows a path such as "World › Frost Coast › Harbor": every segment but the last is a link back. More than `MaxVisible` segments, or a trail wider than its space (`AutoCollapse`, measured in `Update(canvas)`), fold the middle ones into a "…" button that opens a menu of them. `ShowHomeIcon` puts a house before the first segment, `TrimOnNavigate` drops the segments after the chosen one. `SetPath`, `Push`, `Navigate(index)`, and the `Navigated` event.

A wizard supports 16 steps. `Add` rejects a seventeenth step. If you edit `Steps` directly, rendering and navigation use the first 16 entries. After a removal, navigation clamps the current index before validation. An empty wizard cannot advance.

**`Wizard`** (keys to `+255`) leads through steps, such as creating a character or checking out. A step indicator shows done steps with a tick, the current one ringed in the accent color and later ones gray, joined by lines that fill as the user goes on. Under it are the current step's page and Back and Next buttons; on the last step Next becomes Finish. `Add(title, content, validate)` adds a step. The content builder adds the page under `ContentId`, with keys of your own. `Validate` returns null to go on, or a message that stays on the step and shows under the page. Done steps (and visited ones, `AllowJumpToVisited`) are buttons back to them. Set `ShowContent` and `ShowButtons` to false for the indicator alone. Events: `StepChanged`, `Finished`, `Cancelled` (with `ShowCancel`). `TryNext()`, `Go(step)` and `Reset()` drive it from code.

```csharp
var skills = new TagInput(30_000_000_000) { MaxCount = 8, Placeholder = "Add a skill" };
skills.Suggestions.AddRange(["Archery", "Alchemy", "Healing", "Stealth"]);
var stars = new Rating(30_000_010_000, 3.5) { AllowHalf = true, ShowValue = true };
var pages = new Pagination(30_000_020_000) { TotalItems = 245, PageSize = 20 };
pages.PageSizes.AddRange([10, 20, 50]);
var path = new Breadcrumbs(30_000_030_000);
path.SetPath("World", "Frost Coast", "Harbor", "Ice caves");
var wizard = new Wizard(30_000_040_000);
wizard.Add("Hero", (t, page) => t.Add(new(NameField, Kind.TextField, page) { Height = 52 }, name, "Hero name"),
    () => Canvas.GetText(NameField).Trim().Length == 0 ? "Give your hero a name first." : null);
wizard.Add("Class", BuildClassPage).Subtitle = "Ranger, warrior or mage";
wizard.Finished += StartGame;
// Changed += Invalidate on each; Build: skills.Build(ui, card); skills.BuildPopup(ui, screen); ...
// OnEvent: skills.HandleEvent(Canvas, e) || stars.HandleEvent(Canvas, e) || ...;  every frame: skills.Update(Canvas); stars.Update(Canvas); path.Update(Canvas)
```

## Code, curve, gradient and timeline editors

**`CodeEditor`** (keys to `+2^24`) edits code with line numbers, syntax colors for C# and JSON (`Language`: `CSharp`, `Json`, `Plain`), the current line lit and a status line with the caret's line and column. Tab and Shift+Tab indent and outdent the caret's line or every selected line (`IndentSize` spaces). Enter keeps the indentation, one step more after `{`, `[` or `(`, and Enter between brackets puts the closing one on its own line. A `}` typed on a blank line steps back out. Each of these edits undoes in one step: Ctrl+Z after indenting a block brings back all its lines and the selection, and after Enter it takes back the line break together with the indentation and the bracket line it brought. Typing, selection, copy, paste, undo and redo are the canvas's own multiline field. The colors are drawn under it, line by line, with the same font, so they line up with the caret and the selection. `Theme` (a `CodeTheme`) gives each kind of token (`CodeToken`: `Plain`, `Keyword`, `Control`, `Type`, `Method`, `String`, `Number`, `Comment`, `Property`, `Preprocessor`; JSON uses `Property` for keys and `Keyword` for `true`, `false` and `null`) a `CodeStyle` with a color, bold and italic. `CodeTheme.Dark()` and `CodeTheme.Light()` make keywords and control words bold and comments and preprocessor lines italic; `theme[CodeToken.Comment] = new(0x6a9955ff, Italic: true)` changes one. Bold letters keep their plain width: a second copy of each bold token is drawn a stroke to the right, so the caret and the selection still sit on the letters after them. Only the lines in view are built, and a keystroke patches just the changed lines: a 3,000-line file loads in about 30 ms, a keystroke costs about 1.6 to 1.8 ms and indenting all 3,000 lines about 90 ms in the test preview. Long lines scroll sideways with the bar under the code. Set `Font` to a monospaced font asset for aligned columns (then `CharWidth = 0.62`). Also: `Text`, `TextChanged`, `CaretMoved`, `GoToLine(canvas, line)`, `Indent(canvas, outdent)`, `Height` (zero fills the parent) and the color properties (`KeywordColor`, `StringColor`, `CommentColor`, ...), shorthands for the theme's colors. `Apply(palette)` picks the dark or the light theme. Other editors built on a text field can group their own edits into one undo step with `canvas.BeginEditGroup(field)` and `EndEditGroup(field)`; `joinLast: true` adds them to the field's latest step. Call `Update(canvas)` every frame.

**`CurveEditor`** (keys to `+4095`) edits a `Graph`, the engine's animation curve that scripts expose as a field (`Graph.Evaluate(t)`). The keys are joined by cubic curves, and each key has an in and an out handle. Tap a key to choose it and drag it (it stays between its neighbours). Drag the chosen key's handles to shape the curve: the other handle turns with it unless `BrokenTangents` is set. Double-tap empty space to add a key (on the curve when near it), and remove the chosen key with the bin button or Delete. Drag the background to pan, and pinch or use the toolbar to zoom. Fit shows the whole curve. The toolbar's shapes (`CurvePreset`: linear, ease in, ease out, ease in and out, constant, overshoot, bell) replace the curve. Keys are focusable, and the chosen key's time and value move with the arrow keys. `SnapX` and `SnapY` round dragged keys. Events: `CurveChanged`, `CurveCommitted`, `SelectionChanged`. Also `AddKey`, `RemoveKey`, `MoveKey`, `SetHandle`, `ZoomAt`, `Fit` and `View`. Call `Update(canvas)` every frame.

Each key needs a unique time so the curve can be saved as a script field. Insertion and dragging apply `SnapX` and `SnapY` before accepting the edit. `AddKey` returns `-1` for an occupied time and leaves the selection and curve unchanged. Moving a key onto its neighbour's time also leaves the curve unchanged.

**`GradientEditor`** (keys to `+1023`) edits color stops on a bar, over a checkerboard so transparency shows. A tap on the bar or the marker row adds a stop with the color found there. Drag a marker to move its stop, and drag it far off the bar, or press Remove stop, to remove it (two always stay). The chosen stop's color, opacity included, comes from the `ColorPicker` under the bar (`Picker`, `ShowPicker`). Markers are focusable and move with the arrow keys. `Stops` lists them by position, `Evaluate(t)` samples the gradient, and `ToText()` and `TryParse` use the gradient stops format ("0 #1d2b64ff, 0.45 #e2735cff, 1 #fff3d6ff"). `TryParse` accepts finite positions as fractions or percentages such as `50%`. It rejects NaN, infinity and overflowing exponents. `ApplyTo(ref widget)` sets a box's or path's `Background` and `BackgroundEnd` and returns the stops hint for `WidgetTree.Add`. Events: `GradientChanged`, `GradientCommitted`.

When a clip exactly fits a gap, rounding in the gap's endpoints can make the computed space slightly shorter than the clip. The timeline allows that difference and places the clip at the gap's start. If the clip is too long, it keeps its original track and position.

**`Timeline`** (keys to `+2^23`) shows tracks (`AddTrack`) with clips (`AddClip(track, start, length, label)`) on a time ruler with a playhead, like an animation or cutscene editor. Drag the ruler to scrub. Drag a clip to move it in time or to another track, and drag its ends to trim it. Clips snap to the ruler's steps (`SnapStep`), to other clips' ends and to the playhead while `Snapping` is on (the magnet button). Clips on one track don't overlap: moving and trimming stop at the neighbouring clips, and a clip dragged to another track goes there only where it fits (`AllowOverlap = true` lifts this). With `Ripple` (the ripple button in the toolbar), trimming a clip moves the later clips on its track by as much, and deleting one pulls them left to close the gap (`RemoveClip(clip, ripple: true)` from code). Drag empty space to scroll, and pinch or use the toolbar to zoom; Fit shows the whole `Duration`. The play button runs the playhead (`Playing`, `Speed`, `Loop`, `FollowPlayhead`), which `Update(canvas, seconds)` moves every frame without a rebuild. Locked clips and tracks stay put. With overlaps disabled, a ripple edit stops at the first locked clip. Extending an earlier clip uses only the gap available before that lock. Deleting or shortening it leaves clips beyond the lock in place. Clips are focusable buttons; the playhead and the chosen clip move with the arrow keys, and Delete clip removes the chosen one. Events: `PlayheadChanged`, `ClipChanged`, `ClipCommitted`, `SelectionChanged`, `PlayingChanged`.

```csharp
var code = new CodeEditor(30_100_000_000, File.ReadAllText(path)) { Height = 0 };
var falloff = new CurveEditor(30_200_000_000, damageFalloff);   // a Graph field
falloff.CurveCommitted += _ => Save();
var sky = new GradientEditor(30_300_000_000);
sky.SetStops([new(0, 0x1d2b64ff), new(.45f, 0xe2735cff), new(1, 0xfff3d6ff)]);
var cutscene = new Timeline(30_400_000_000) { Duration = 12 };
var camera = cutscene.AddTrack("Camera", 0x5cb6e2ff);
cutscene.AddClip(camera, 0, 3.5, "Wide shot");
// Build: code.Build(ui, card); ...  Preview: var box = new Widget(Swatch, Kind.Box, card); ui.Add(box, "", "", sky.ApplyTo(ref box));
// Every frame: code.Update(Canvas); falloff.Update(Canvas); cutscene.Update(Canvas, dt);
```

## Camera views

**`CameraView`** shows a live camera picture inside the UI. Use it for a scene preview, a minimap, a mirror, a character preview or the viewport of an editor-like tool. `Attach(camera)` makes a `Camera2D` or `Camera3D` render into a texture instead of the screen. That camera is never the main camera again. The view keeps the texture at its own size times the canvas scale, so the picture stays sharp.

```csharp
private readonly CameraView viewport = new(30_000) { Radius = 14 };   // keys firstId .. firstId + 15

viewport.Attach(Entity.FindByName("Preview Camera")!.GetComponent<Camera3D>()!);
viewport.Changed += Invalidate;
viewport.PointerMove += p => { if (p.Fingers > 0) yaw -= p.Delta.X * 220; };  // drag to orbit
viewport.Wheel += p => distance *= MathF.Pow(.88f, p.Value);                  // wheel to zoom
viewport.PointerUp += p => { if (viewport.Source!.TryViewportPointToRay(p.Position, out var ray)) Pick(ray); };
// Build: viewport.Build(ui, parent); OnEvent: viewport.HandleEvent(Canvas, e); every frame: viewport.Update(Canvas)
```

- **Size.** `Width`, `Height` (zero fills the parent) and `Aspect` set the view's size. `ResolutionScale` below one renders fewer pixels, and `MaxPixels` (default 2048) caps the longer side. While the view changes size, the texture follows at most every `ResizeDelay` seconds (0.15 by default) and `Resized` reports the new size. The texture id stays the same, so the image needs no rebuild. `DesiredPixels` and `PixelsFor(width, height, scale)` return the size the view asks for.
- **Input.** With `Interactive` (on by default) a touch surface covers the picture. `PointerDown`, `PointerMove`, `PointerUp`, `Wheel` and `Pinch` report a `CameraPointer`:
  - `Position`: the point on the picture, from (0, 0) top-left to (1, 1) bottom-right.
  - `Delta`: the move since the finger's previous event.
  - `Pixels`: the position in texture pixels.
  - `Value`: the wheel steps, or the pinch ratio.
  - `Finger` and `Fingers`: which finger, and how many are down. A mouse move without a press has `Fingers` 0.

  `Update` reads the mouse wheel by itself while the pointer is over the view. Pass `wheel` to supply it yourself, or turn off `ReadMouseWheel`.
- **Into the scene.** For a 2D camera, `TryGetWorldPoint(canvas, x, y, out world)` maps a canvas point to a world point. For a 3D camera, `TryGetRay(canvas, x, y, out ray)` gives the ray through that point; pick with `Physics3D.Raycast`. To start from a picture point instead, use the source's `TryViewportToWorld` or `TryViewportPointToRay`.
- **The camera texture itself.** `camera.RenderToTexture(width, height, update)` on a `Camera2D` or `Camera3D` returns a `CameraTexture` without a view. Use it in any UI image or sprite through `TextureId`. `Resize`, `Update` (`EveryFrame`, or `OnDemand` with `Render()` for one frame), `RenderCount`, `TryViewportToWorld` and `TryViewportPointToRay` are also available. `Dispose()` makes the camera draw the screen again. `camera.TargetTexture` finds the texture again later. A camera whose **Render Target** is set to **Texture** in the Inspector also gets a texture, sized to its output rectangle's share of the screen. Scripts read it with `TargetTexture`.
- **Screen UI in the picture.** `IncludeScreenUI = true` on a `CameraTexture` (or on the `CameraView`, which passes it on) draws the screen UI over the camera's picture: entity UI and Funke.UI screen canvases of the loaded scenes. The texture then shows what the game screen shows, for thumbnails, picture-in-picture, previews and recordings. The UI keeps the layout it has on the game window and is scaled to the texture, so give the texture the window's shape (`Aspect = (float)Window.Width / Window.Height`) to avoid stretching. Glass and blur effects read the camera's picture, not the screen. A view of the same texture inside that UI shows the previous frame, so the picture repeats itself like a mirror instead of recursing. It is off by default.
- `Attach(ICameraSource)` takes a texture source of your own, for example a test double or a texture you render yourself. `Close`/`Dispose` let go of the source and return a camera that the view attached to the screen. `Enabled = false` dims the view and stops its events. `ReadOnly` keeps the picture but raises no input events. `Apply(palette)` takes the background and text colors. Without a source, the view shows "No camera".
- **Cost and limits.** Each camera texture renders its camera's full scene pass every frame (`OnDemand` renders only when asked), plus one GPU copy into the texture. Up to 4096 pixels per side. Screen UI is drawn into camera textures only with `IncludeScreenUI`, which adds a UI pass per texture. World-space UI and runtime gizmos are always drawn. Texture cameras don't count toward animation culling.

## Grids, dropdowns and drag-and-drop

```csharp
var widgets = new WidgetTree()
    .Add(new(1, Kind.Grid) { Columns = 2, RowHeight = 48, Gap = 8, Height = Size.Fit })
    .Add(new(2, Kind.Dropdown, 1) { Value = 1 }, "Low\nMedium\nHigh", "Quality")
    .Add(new(3, Kind.TextField, 1), "", "Player name")
    .Add(new(4, Kind.Button, 1) { Options = Options.Draggable, DragGroup = 7 }, "Card")
    .Add(new(5, Kind.Box, 1) { Options = Options.DropTarget, DragGroup = 7 }, "Drop here");
canvas.Submit(widgets);
```

- A Grid fills equal-width cells in sibling order. Hidden children consume no cells. Set `Columns` from 1 to 1024. A zero `RowHeight` sizes each row to its tallest child. Positive heights fix the cell height. Use `Height = Size.Fit` to fit the rows.
- Dropdown text holds one choice per line. Its value is a zero-based index. Read the selected and highlighted indices with `TryGetDropdown`. The open menu accepts arrows, wheel scrolling, Enter, Escape and pointer selection. `SetDropdownOpen` opens or closes it programmatically. Listen for `Opened`, `Change` and `Closed`. For a live update use `SetText` to replace the choices and `SetValue` to select an index.
- Drag a source more than five surface pixels to start a transfer. Source and target must share the same `DragGroup`, including group zero. On the keyboard, focus a source, activate it, navigate to the target and activate again. Escape cancels. `canvas.Drag` reports the source, target and pointer coordinates. `CancelDrag()` cancels a transfer.
- The source receives `DragStart`, then `DragEnd` or `DragCancel`. The target receives `DragEnter`, `DragLeave` and `Drop` as applicable. A drop carries the target in `Id`, the source in `Related` and the pointer position in `X` and `Y`. The tree can be rebuilt during a drag, for example to show drop targets once it starts or a preview while one is hovered: the drag continues while its source remains, and the hovered target stays while it is still a drop target. Apply the move in your game model and rebuild the affected widgets. Dragging alone leaves the scene hierarchy unchanged.
- The hovered target is tinted with its accent color. Set `Accent` to a fully transparent color, such as `0xffffff00`, on a target that draws its own feedback; the tint is drawn over the target's whole bounds, and an accent is inherited, so set it on a target without children. A dragged widget without a label shows its accessible name next to the pointer, and a source with a fully transparent `Accent` shows nothing there, for widgets that move themselves with the pointer.
- In the Inspector, choose **Grid** or **Dropdown** from **Add child**. Edit the options on separate lines, set **Selected index**, or check **Draggable** and **Drop target** and enter a matching group. The layout rules, choices, drag flags and accessible names persist in the scene. The open menu, drag and text composition are temporary.

## Files: drop zones and dialogs

Files dragged from Explorer, Finder or the browser page onto the game land on the widget under them that has the `AcceptFiles` option. `FileDropZone` is a ready panel for it: a dashed border that lights up while files hover, a title, the accepted extensions and a **Browse…** button that opens the system's file dialog (`FileDialog.Open`), so phones, where nothing can be dropped, pick files the same way.

```csharp
public sealed class ImportView : WidgetView
{
    private readonly FileDropZone zone = new(500) { Title = "Drop images here", Filters = new[] { new FileFilter("Images", "png", "jpg") } };

    public ImportView() : base(WidgetCanvas.Mount())
    {
        zone.Changed += Invalidate;
        zone.FilesReceived += paths => { foreach (string path in paths) Import(path); };
        zone.Rejected += paths => Log.Warn($"Not an image: {string.Join(", ", paths)}");
    }

    protected override void Build(WidgetTree widgets)
    {
        widgets.Add(new(1, Kind.Column) { Padding = 24 });
        zone.Build(widgets, 1);
    }

    protected override void OnEvent(WidgetEvent e) => zone.HandleEvent(Canvas, e);
}
```

- Keys `firstId` to `firstId + 7`. `Enabled = false` dims the zone; `ReadOnly` shows it but takes no files. `Apply(UiPalette)` takes a palette's colors, `Update(canvas)` re-syncs the hover look after a rebuild mid-drag. `Multiple` decides whether the dialog picks several files; a drop delivers every file that passes `Filters` to `FilesReceived` and the rest to `Rejected`.
- Without the control: give any widget `Options.AcceptFiles`. While files hover over it, it gets `FileDragEnter` and `FileDragLeave`; when they land, `FilesDropped` with `Value` the number of files and `X`, `Y` the point in canvas units. `canvas.DroppedFiles` reads their paths, `canvas.FileDragTarget` names the widget they hover over.
- The innermost `AcceptFiles` widget around the frontmost widget under the point takes the files, so labels and icons inside a zone count as the zone. Disabled and read-only zones refuse them, a widget in front without an accepting ancestor turns them away, and an open `Modal` or `Popover` keeps them inside it. With several canvases, the front one with a zone under the point shows the hover and takes the drop.
- `canvas.DragFiles(Contact, x, y, paths)` feeds files by hand, for previews and tests. Input scripts simulate real OS drops with a `drop` step, which runs through the same SDL events as a real drag ([Testing](../Editor/Testing.md#input-scripts)).
- Paths are full paths to the originals on desktop. On Web the browser's files are copied into the virtual file system (`/tmp/filedrop/...`) first. Windows reports hovering only where SDL set up its OLE drop target; otherwise the drop arrives without hover feedback. `FileDrop.Dropped` in the scripting API sees every drop, also those no widget took ([Scripting](../Scripting/Scripting.md)).
- **Browse…** works wherever `FileDialog.CanOpen` is true: desktop, iOS, Android and Web; on phones the picked files arrive as copies in the app's cache. To export into a file or folder the user chooses (also on Android, where documents have no path), use `FileDialog.SaveDocument` and `FileDialog.PickFolderAccess` ([Scripting](../Scripting/Scripting.md)).

## Accessibility semantics

Pass an accessible name as the third argument to `Add`, use the Inspector's **Accessible name**, or set `WidgetItem.AccessibleName` in a scene draft. Supply plain names for rich text, images and fields. `ExcludeSemantics` removes a decorative subtree from the semantic tree. Hidden subtrees are omitted. Disabled controls retain their state with no available actions.

Reuse a `SemanticTree` and call `canvas.Semantics(tree)` to read `tree.Nodes` in hierarchy order. Each node includes the key, parent, role, clipped bounds, state flags, actions and numeric value. `NameUtf8(index)` and `TextUtf8(index)` return spans into the snapshot. Consume them before refreshing it. A dropdown exposes its highlighted choice while open. A field exposes its committed text. Call `canvas.Perform(id, SemanticAction.Activate)` or another single advertised action. The native equivalents are `Document::Semantics` and `Perform`.

### Native screen readers

The player publishes HUD and world-space controls together. Each visible copy gets its own OS identity, so two canvases can reuse a widget key. The adapters expose a flat list in paint order, omitting unnamed decorative groups. Keep keys stable and give controls plain, localized accessible names. Use `ExcludeSemantics` on any subtree whose text should stay out of accessibility snapshots. The editor and standalone previews retain their local semantic trees without publishing to the OS.

| Player | Native interface | Interaction |
| --- | --- | --- |
| Windows | MSAA `IAccessible` on the SDL client window | Query children, hit test, focus and invoke the default action |
| Android | `AccessibilityNodeProvider` on the SDL surface | Explore by touch, focus, activate, adjust and reveal |
| iOS | UIKit accessibility elements for VoiceOver | Activate, adjust, reveal on focus and escape |

OS requests enter a bounded queue. The player validates the action against the current document on its next input update. Unmounting discards outstanding requests. Activating a text field focuses it for editing. A slider or progress indicator exposes its percentage as its value. Links inside rich text are their own items: a link (`ROLE_SYSTEM_LINK`) on Windows, a node with the role description "Link" on Android and an element with the link trait on iOS; activating one raises the label's `Link` event.

`canvas.ScreenReaderAdapter` reports the adapter attached at the end of the last player frame. It returns `None` on unsupported platforms or when a panel has no published controls. It does not detect whether anyone is using a screen reader. Set `canvas.ScreenReaderEnabled = false` to stop publishing that document on the next frame. Other canvases remain available. The C++ equivalents are `GetScreenReaderAdapter(document)`, `document.ScreenReaderEnabled()` and `document.SetScreenReaderEnabled(false)`.

#### World-space controls

The renderer supplies the camera matrix and destination viewport for each pass. The player clips controls against the panel and camera frustum, then maps the surviving polygon into window pixels. Hit testing respects rotation and perspective. A focused world text field uses its projected rectangle for the keyboard. Fully offscreen world controls and cameras rendering only to a texture are omitted. The projection does not sample the scene depth buffer, so geometry in front of a panel can hide pixels that remain accessible.

Use `TryGetBounds` for layout in canvas pixels. `MeasureText(text, fontSize)` returns the width of one line of plain text before it is laid out. Use `TryGetScreenReaderBounds` for the rectangle published to the OS, with the origin at the top left of the window's client area. The optional zero-based `view` argument selects a visible copy in draw order. A missing copy returns false. `ScreenReaderHitTest` searches the given canvas from front to back and returns zero on a miss.

```csharp
if (canvas.TryGetScreenReaderBounds(3, out var box))
{
    ulong key = canvas.ScreenReaderHitTest(box.X + box.Width / 2, box.Y + box.Height / 2);
    if (key == 3) canvas.Perform(key, SemanticAction.Focus);
}
```

In C++ call `GetScreenReaderBounds(document, key, box, view)` and `ScreenReaderHitTest(document, x, y)`. Both queries use the latest presentation. The local semantic tree remains available when the OS adapter is disabled.

## Large scrolling lists

`VirtualList` builds a scroll viewport, a full-length content box and only the requested range of items. The callback adds its supplied item and any children. Reserve unique keys for the viewport, content and the entire item range. Keep the viewport unpadded and the total content extent at most ten million pixels. For a horizontal list, set `Options.Horizontal` and give the viewport a fixed width. The `height` argument then specifies each item's width, and `ContentHeight` reports the total width.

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

- `RichText` reads the same markup as rich text fields (see [Menu bars, accordions and rich text](#menu-bars-accordions-and-rich-text)) and draws it the same way: `<b>`, `<i>`, `<u>`, `<s>`, `<color=#rrggbb>`, `<mark=#rrggbb>`, `<size=N>`, `<h1>` to `<h3>`, `<link=url>`, `<li>` and `<img=uuid w=N h=N>`. For example, `<b>Player</b> <color=#66DDAB>profile</color>` draws a bold name and a tinted suffix. A label with links takes clicks on them (`EventType.Link`, `TryGetLink`), and Tab, Enter and screen readers reach each link (see [links and the keyboard](#menu-bars-accordions-and-rich-text)). Line breaks start new lines; `Overflow = TextOverflow.Wrap` wraps them to the width. Without Wrap the lines are centered in the label's box and `Align` places them (Auto centers). Screen readers get the plain text. Use plain Text for untrusted labels.
- `TextField` supports pointer selection, Shift selection, Home, End, Backspace, Delete and clipboard shortcuts. `ReadOnly` allows selection and copying. Handle `Edited` by reading `GetText(id)` and updating the state used for the next rebuild. Single-line fields submit on Enter.
- Enable **Multiline** in the Inspector, set the C++ `Multiline` flag or use `Options.Multiline` in C#. Text wraps to the field width. Enter inserts a line break and Ctrl+Enter or Cmd+Enter emits `Submitted`. Up and Down preserve the preferred horizontal position. Home and End move within a visual line. Ctrl or Cmd with Home or End goes to the first or last character. Use the wheel to scroll a long field. Pasting converts CRLF and CR to LF.
- `FocusedField` gives the active field key and `IsMultiline` reports its mode. Read selected text through `Selection`. The `Edit` actions include `NewLine`, `Up`, `Down`, `DocumentStart`, `DocumentEnd` and `Submit`. Pass `extend: true` to select during movement. Engine-hosted fields use grapheme boundaries. A standalone document falls back to UTF-8 code points.
- Tab and Shift+Tab traverse enabled controls in tree order and scroll nested viewports as needed. `Focused` returns the current control key or zero. After layout, call `SetFocus(id)` to reveal and focus a control or `SetFocus(0)` to clear focus. A virtualized item must be in the submitted window first. Sliders use left and right for adjustment.
- `TryGetSelection(out var selection)` reports the focused text field's anchor, caret and undo availability. `SetSelection(anchor, caret)` accepts UTF-8 byte offsets, including reversed ranges. Invalid boundaries return false. Ctrl or Cmd with Left, Right, Backspace or Delete moves or deletes by word. The corresponding actions are `WordLeft`, `WordRight`, `DeleteWordLeft` and `DeleteWordRight`. Non-ASCII characters are grouped as word characters.
- Ctrl or Cmd+Z undoes a field edit. Add Shift or use Ctrl or Cmd+Y to redo it. Scripts use `Edit(EditAction.Undo)` and `Edit(EditAction.Redo)`. Both emit `Edited` on success. Each field retains up to 128 edits and 1 MiB of changed text. Replacing the text externally, removing the field or changing its multiline mode clears its history. Field history is transient and independent of the scene's undo stack.
- The engine routes mouse, wheel and keyboard input and projects world hits through the scene camera. The primary finger follows the pointer path. Additional contacts can operate buttons, sliders and scrolling independently. Use `Touch(finger, phase, x, y)` with local pixel coordinates for synthetic contacts. End each with End or Cancel.

### Text options

| Field | Effect |
|---|---|
| `Font` | A font asset UUID for this widget. 0 uses the default font. |
| `Style` | `FontStyle.Bold`, `FontStyle.Italic` or both. |
| `Align` | `Left`, `Center` or `Right`. `Auto` keeps the widget's usual alignment: labels centered, text fields left. |
| `Overflow` | `Clip` (default), `Ellipsis` (cut with …) or `Wrap` (break into lines; the widget grows to fit when its height is -1). |
| `MaxLength` | Text fields refuse input beyond this many characters. 0 means no limit. |
| `Input` | The mobile keyboard to show: `Text`, `Number`, `Decimal`, `Email`, `Url` or `Phone`. |
| `CaretColor` | Text fields: the caret's color. 0 uses the text color. |
| `CaretBlink` | Text fields: seconds per blink cycle (on for half, off for half). 0 is one second; a negative value keeps the caret on. |

The fourth argument of `WidgetTree.Add` is the placeholder, shown in a muted color while the field is empty. `Options.Password` shows bullets instead of the text and blocks copying and screen-reader readout; scripts still read the real text with `GetText`.

```csharp
widgets.Add(new(7, Kind.TextField, 1) { Height = 56, Input = InputType.Email, MaxLength = 64 }, "", "Email", "you@example.com");
widgets.Add(new(8, Kind.TextField, 1) { Options = Options.Password, Height = 56 }, "", "Password", "Password");
```

Holding Backspace, Delete or an arrow key repeats it after 0.45 s, starting at 12 per second and speeding up to 30.

### Gestures and pointer events

Set `Options.PointerEvents` on any widget (a Box, an Image, a panel) to make it touchable. It then reports:

| Event | When | Values |
|---|---|---|
| `PointerDown`, `PointerMove`, `PointerUp` | A finger or the mouse presses, moves and releases on the widget. The widget keeps the pointer until it is released. | `X`, `Y` in canvas units, `Related` the finger (0 for the mouse) |
| `LongPress` | Held 0.5 s without moving more than 10 units. | Position, finger |
| `Swipe` | Released while moving faster than 800 units per second after at least 40 units. | `Value` speed, `X`, `Y` velocity |
| `Pinch` | A second finger is on the widget and one of them moves. | `Value` distance ratio since the second finger landed, `X`, `Y` midpoint |

A virtual joystick, for example, is a round Box with `PointerEvents` that moves its knob on `PointerDown` and `PointerMove` and recenters it on `PointerUp`.

Nested `PointerEvents` widgets all follow the same finger, innermost first. A swipe row inside a pull-to-refresh list, for example, sees every gesture that the list sees. Once a widget recognizes a gesture as its own, such as a sideways swipe, it calls `canvas.ClaimPointer(id)`. Enclosing scroll views then stop following that finger, no press under it becomes a click, and the other widgets following it get a `PointerUp` and let go. The C++ equivalent is `Document::ClaimPointer`. Scroll views keep their momentum after a fast drag and slow down by friction.

Mounted text fields receive SDL composition updates on desktop. Underlined preedit text temporarily replaces the selection on screen. Committing inserts the result as one undoable edit. Cancelling leaves the original selection intact. `GetText`, snapshots and scene saves use committed content. Custom hosts can call `SetComposition(text, start, length)`, `TryGetComposition`, `CommitComposition()` or `CancelComposition()`. Start and length use UTF-8 bytes within the preedit. A start of -1 places the caret at the end. Pass the converted text to `CommitComposition(text)` if it differs from the preedit. Automated player tests can send `{"frame":41,"preedit":"nihon"}`, then `{"frame":60,"text":"日本"}`. An empty preedit cancels.

### Mobile keyboards

Focus a writable text field with a tap, a reader action or `canvas.SetFocus(id)`. Android uses an input connection with the field's surrounding text. iOS uses a UIKit text view as the first responder. Both convert UTF-16 positions into UTF-8 bytes. The single-line Done action submits and dismisses. Multiline fields accept newlines. Use `canvas.SetFocus(0)` to end editing.

For a custom keyboard, read `TryGetKeyboardState(out var field)` and pass the entire displayed buffer to `ApplyKeyboardEdit`. In C++, use `Document::GetKeyboardState` and `Document::ApplyKeyboardEdit`. Copy the borrowed C++ text before retaining it across changes. Anchor and caret may be reversed. The marked range is half open and uses absolute byte offsets. Both endpoints default to -1 for committed text.

```csharp
// The focused field starts empty. Each Japanese character below occupies three UTF-8 bytes.
canvas.ApplyKeyboardEdit(new KeyboardState("東京", 6, 6, 0, 6));
canvas.ApplyKeyboardEdit(new KeyboardState("東京", 6, 6));
canvas.Edit(EditAction.Undo);
```

Edits fail for a missing or read-only field, invalid byte offsets, a newline inside a mark or a newline in a single-line field. Selection changes alone add no undo history. Android and iOS forward native updates automatically, so a game using the system keyboard can consume the usual `Edited` and `Submitted` events.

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

A track starts at the current pose. X and Y offset the layout position. Scale resizes the layout box around its center and opacity multiplies through the subtree. `Rotation` turns the widget and its children clockwise around its center, in degrees; it does not change layout, and hit testing follows the turned shape. Pose changes update layout and hit testing.

Set `Channels` to animate only some values: a widget can then run several tracks at once, for example a hop on `Y` and a flip on `Rotation`. A new track replaces earlier ones only on the channels they share; zero means all channels, as before. `StopAnimation(id)` stops every track of the widget.

```csharp
canvas.Animate(7, new() { To = new() { Y = -140 }, Duration = .22f, Cycles = 2, Alternate = true, Channels = AnimationChannels.Y });
canvas.Animate(7, new() { To = new() { Rotation = 360 }, Duration = .44f, Channels = AnimationChannels.Rotation });
```
 Use `new()` to get unit scale and opacity. Available curves are Linear, Smooth, EaseIn, EaseOut and BackOut. Zero cycles repeats indefinitely. Completion emits `AnimationEnd`. Read the current pose with `GetPose`. `StopAnimation(id)` holds the pose and `StopAnimation(id, true)` snaps to the target.

Set `Widget.Material` to a UI material asset UUID to customize the widget's quads. Text continues through the text renderer. For tests or tools, pass `safe: new(left, top, right, bottom)` to `Preview`. Call `canvas.Paint(buffer)` with a reusable `WidgetPaint` to inspect bounds, clips, colors, material and texture IDs and text. `buffer.TextUtf8(index)` returns a span into that snapshot. Consume spans before filling the buffer again. The engine renders mounted documents directly without this managed copy.

## C++ control kit

Native C++ code (a native game script, or a C++ app such as `Funke-Editor`) gets ready-made controls from `#include "FunkeUIKit.hpp"`, namespace `Funke::UI::Kit`. They draw with ordinary widgets into a `Document`, need no C#, and look like the C# ready-made controls: the same dark and light palette, radii, paddings and text sizes.

Every control works the same way:

| Step | Call |
|---|---|
| Create it with the first key of its range | `Kit::TreeView tree(1'000'000);` |
| Add its widgets, and its popups on a Stack that covers the screen | `tree.Build(widgets, parent);` `menu.BuildPopup(widgets, overlay);` |
| Pass the keyboard, then every polled event | `tree.HandleKeys(doc, keys);` `if (tree.HandleEvent(doc, e)) continue;` |
| Call it every frame | `tree.Update(doc, dt);` |
| Rebuild and submit when it changed | `tree.Changed = [&] { dirty = true; };` |

All controls derive from `Kit::Control`: `Changed`, `SetEnabled` (false dims the control and it ignores input), `SetReadOnly` (users can see and choose values but not change them), `Owns(key)` and `Apply(palette)`. `Kit::Palette::Dark()` and `Light()` hold the same colors as the C# `UiPalette.Dark` and `UiPalette.Light`, plus the tones the controls derive from them (hover rows, popups, status and axis colors); `palette.ToTheme()` is the matching document theme, as `UiPalette.ToTheme`. `Kit::Palette::FunkeEditorDark()` and `FunkeEditorLight()` are the Funke editor's colors (grey chrome and panels, blue accent, its log and axis tones) for editor-like apps such as `Funke-Editor`; their `Hover`, `Pressed`, `Link` and `Focus` fields carry the editor's hover, press, link and focus-ring colors into `ToTheme` (zero keeps the theme's defaults). They also set `Field`, the fill of recessed fields (`FieldFill()` falls back to `Surface`), and `Seam`, the line between docked panels (zero uses `Border`). `Document::SetFlatControls(true)` gives a document's dropdowns a thin chevron and its slider knobs the accent color, as in the editor; it is off by default, so games keep their look. Every control's color and size fields can also be set one by one.

**Liquid glass.** `Kit::Palette::FunkeEditorLiquid()` is the Funke editor's Liquid Glass theme in the framework's own [glass](#glass) style (the showcase's Liquid glass screen), and any palette turns the controls into glass with a few fields. A nonzero `Glass` makes the outer surfaces glass that blurs what is behind them by that many units: dock groups, docking targets, floating windows, snackbars, menus, context menus and the property grid's color picker. Their palette colors (with alpha) tint the glass. When `Kit::Liquefy` styles a `Modal` panel with the palette’s `Popup` background, it uses a lighter tint and shadow, less blur and stronger edge refraction. The dimmed scene stays visible through the dialog. `GlassRefraction` bends the edges like a lens, with the renderer's light rim; a nonzero `GlassEdge` adds a drawn rim, brightest at the top left (the editor's Liquid leaves it at zero). On glass the menu bar and status bar are clear (`PanelFill()`), toolbars with a `Background` stay a plain tint of their color, and tab bars turn clear so their tabs sit on the group's glass. Content inside a glass panel drops its own fill: `palette.PanelFill()` is `Panel`, or clear on glass, and the log, asset grid and property grid use it. `Kit::Liquefy(tree, palette)`, called on a built tree before `Submit`, makes everything else liquid: buttons, text fields, dropdowns, toggles, sliders, segmented controls, checkbox and radio marks and progress bars, and boxes and rows filled with the palette's `Surface`, `Highlight`, `Hover` or `Pressed` tone (selection, tab and menu pills) become clear glass with a light rim and no border, whose knobs and pills turn to lenses while held. Liquid checkboxes use a single lens that lifts on hover and compresses on press. The tick draws in two strokes and retracts when unchecked. A field inside such a pill becomes part of it instead of a second lens, boxes and rows in the `Popup` tint (toolbars floating over a view) are frosted like panels, and nearly clear buttons (icon buttons, menu rows) stay clear. On a palette without `Glass` it does nothing. `Roundness` scales the corner radii (and `ToTheme`'s control radius); from 1.5 on, dock tabs, menu titles, toolbar buttons, tree rows and fields become pills. Glass needs something behind it: `Kit::AddBackdrop(widgets, key, parent, palette)` paints the palette's `Backdrop` colors as soft light over its `Background`, or over a radial gradient from `Background` to `BackdropEnd` when that is set, as blurred shadows that cost no blur pass. Each run of glass is a GPU pass, and the controls skip the blur because the panel under them is already frosted: in `Funke-Editor` (five panel groups and a floating window, 1600 × 900) Liquid took about 2.35 ms a frame against 1.7 ms for the flat dark palette. Dark and light palettes leave `Glass` at zero: no glass and no backdrop.

The keyboard comes in as `Kit::Keys` (keys held and keys pressed this frame, with the engine's key codes). With the engine, fill it with `Kit::ReadEngineKeys(keys)` each frame. For a document in an [OS window](#os-windows), `Kit::ReadEngineKeys(keys, document)` reads that window's keyboard. Call `HandleKeys` before dispatching the frame's events, so Ctrl and Shift clicks are seen.

Built-in strings ("Close", "Search...", screen reader names) go through `Kit::SetTranslator(fn)`, which gets a key such as `"dock.close"` and the English text.

Icons are line glyphs in the style of the C# controls' icons: `Kit::Icons::Play`, `Pause`, `Stop`, `Step`, `External`, `Search`, `Plus`, `Minus`, `Close`, `Check`, `Folder`, `FolderOpen`, `File`, `Scene`, `Camera`, `Light`, `Cube`, `Info`, `Warning`, `Error`, `Trash`, `ChevronRight/Down/Left/Up`, `Eye`, `EyeClosed`, `Lock`, `Unlock`, `Gear`, `Filter`, `More`, `Move`, `Rotate`, `Scale`, `Rect`, `Grid`, `List`, `Refresh`, `Undo`, `Redo`, `Save`, `Copy`, `Pen`, `Link`, `Target`, `Script`, `Image`, `Audio`, `Prefab`, `Layout`. `Kit::AddIcon(widgets, key, parent, icon, size, color)` adds one as a Path widget; `Kit::Icon{ "M0 0M24 24...", filled }` makes your own.

An icon can also be an image: `Kit::Icon::Image(texture)` takes a texture ID as `Widget::Texture` does (an asset GUID, or an ID from `TextureManager::CreateRuntimeTexture`). It is drawn Fit Contain in the icon's box, so every control that takes a glyph shows it: menu items, tool items, tabs, dock panels, tree nodes, property sections, status items and asset tiles. By default the image is a mask: it is tinted with the icon color, as a line glyph is, so white icons follow the theme. `Kit::Icon::Image(texture, true)` keeps the image's own colors, and only the alpha of the icon color applies, so disabled or hidden states still fade. Controls that draw built-in icons take others: `LogList::LevelIcons` (Info, Warning, Error) and `PropertyGrid::AssetIcon`, `EntityIcon` and `PickIcon`. The vector icons stay the default, so the kit needs no image files. For crisp icons, make the texture as many pixels as it covers on screen (layout size × `UI::GetScale`); a smaller image is stretched.

### Controls and key ranges

| Class | Keys from `first` | What it does |
|---|---|---|
| `MenuBar` | 8192 | `Menus` of `MenuItem`s (`Text`, `Shortcut`, `Invoked`, `Checkable`/`Checked`, `Enabled`, `MenuItem::Sep()`, `Glyph`, nested `Items`). `Logo` (an `Icon`, `LogoSize` units) shows an app mark before the titles. The pointer over another title switches menus, over a submenu item opens it; arrows, Enter and Escape work while one is open. `Chosen(item)`, `Open(i)`, `OpenAt(&items, x, y)`, `Close()`, `BindShortcuts(shortcuts)`. |
| `ContextMenu` | 8192 | `Items`, `Open(x, y)` (such as a `ContextMenu` event's X and Y), `Chosen`. Built only with `BuildPopup`. |
| `Shortcuts`, `KeyChord` | none | `KeyChord::TryParse("Ctrl+Shift+S")`, `Add("Ctrl+S", fn, name)`, `Update(doc, keys)`, `Handle(chord, editing)`. While a text field is edited, its own keys (typing, Ctrl+C/V/X/Z/A, arrows) stay with it. |
| `Toolbar` | 4096, 250 items | `Items` of `ToolItem`: `Button`, `Toggle`, `Separator`, `Dropdown` (`Choices`, `Selected`, such as "16:9"), `Switch` (labelled, such as VSync), `Label`, `Spacer`. Neighbours with the same nonzero `Group` join into one outlined pill (`GroupColor`, and `GroupActiveColor` for a switched-on key). `Gap` is the space between buttons and between groups. `ShowGrip` adds a drag grip at the start of a `Floating` bar. `Clicked(i)`, `Toggled(i, on)`, `Chosen(i, choice)`. The bar's box: `Width` (0 fills the parent, -1 fits the items), `X`, `Y`, `AlignX` and `Radius` place it in a Stack; `Floating` makes it a shadowed pill (glass on glass palettes) over content, such as tool pills over a viewport. |
| `TabBar` | 4096, 200 tabs | `Tabs` (`Title`, `Glyph`, `Closable`, `Dirty`), `Active`, `ActiveChanged`, `CloseRequested`; tabs shorten, then show only their icons, and those that still do not fit move into a "+N" menu. |
| `DockSpace` | 65536 | The C# `DockSpace` in C++: `AddPanel(key, title, builder, closable)`, `Dock(key, target, side)`, `Float`, `Open`, `Close`, `Activate`, `ActivePanel()`. Tabs drag onto a group's cross of targets with a preview, onto the outer edge targets, between tabs, or elsewhere to float; floating windows move and resize. `Locked`, `LockSizes`, `AllowFloating`, `AllowSplitting`. Set `DockOnIconsOnly` to require an icon for docking. `PreviewLayout(text)` returns normalized bounds and the active tab of each docked group. `SaveLayout()`/`LoadLayout(text)` use the C# format: `H(0.6:[Scene|0],0.4:[Inspector,Log|1]);F(10,20,300,200)[Project|0]`. |
| `TreeView` | 2^25, 2^20 visible rows | `Add(key, label, parent, icon)`, `Remove`, `Move`, `Expand`, `Reveal`, `Select(key, add)`, `SetFilter` (matches are marked), `BeginRename`. Virtual rows, Ctrl and Shift selection, optional `ClearOnEmptyClick` to deselect all rows when the user clicks the background, F2 or double click renames (`RenameOnDoubleClick`), drag before, after or into rows (`CanMove` can refuse), arrows, Home/End, Enter (`NodeActivated`), Delete (`DeleteRequested`), Ctrl+A. `SelectionChanged`, `NodeToggled`, `NodeMoved`, `NodeRenamed`, `NodeContextMenu`. A node's `Action` icon (with `ActionColor`, `ActionTip`) adds a small button at the row's end, such as a visibility eye; a click raises `NodeAction(key)` instead of choosing the row. |
| `PropertyGrid` | 2^20, 250 sections of 120 rows | `Sections` of `PropertySection` (`Title`, `Glyph`, `Expanded`, `Toggle`/`Enabled`, `Menu`) with `Rows` of `Property`: `Float`, `Int`, `Bool`, `String`, `Vector2/3/4`, `Color`, `Enum` (`Choices`; with `ChoiceIcons`, one icon a choice, the field shows the chosen entry's icon and text with a chevron and opens the kit's own list of every entry's icon and text with a check at the chosen one, entries at `ChoiceKey(i)`), `Asset`, `Entity`, `Slider` (`Min`, `Max`), `Label`. Editable numeric labels and colored vector axes show a horizontal double arrow on hover and throughout a drag. Drag sideways to scrub by `Step` per unit, click the field to type; `Mixed` bits show "—". Colors open a picker (saturation and value square, hue and opacity bars, hex field). `EditBegan`, `ValueChanged` and `EditEnded` bracket each drag or typed value, for undo. `SectionToggled`, `SectionExpanded`, `SectionMenu(section, x, y)` (the **...** button or a right click on the header), `PickRequested`. A `Movable` section shows a grip (`GripKey`). Dragging the grip lifts the whole section (`SectionKey`: line, header and rows), which follows the pointer in front with a shadow. The other movable sections slide aside as the pointer passes their middles, leaving a gap where it would land (`DropSection()`); pinned sections keep their place. Releasing it on the grid reports `SectionMoved(section, target)` once with its new index (the grid does not reorder `Sections` itself). Escape, or a release outside the grid, slides everything back. Opening and closing a section folds its rows open and shut while the chevron turns. `Footer(tree, parent)` adds widgets after the last section inside the scrolled column, such as an Add Component button; `BoldHeaders = false` draws regular titles. Right-clicking the field, its icon or its reveal button on an editable reference raises `ReferenceMenu(section, row, x, y)`, right-clicking a color swatch raises `ColorMenu(section, row, x, y)`, and `SetColor(section, row, rgba)` applies a color as one edit. `Evaluate(text, current, value)` reads typed text that is not a plain number, for calculations such as `/2`. A section with a `DragGroup` can be dragged by its header onto drop targets of that group. `NameWidth` gives a row a name column of its own. `Asset` and `Entity` rows are drop targets of `AssetDragGroup`: a dropped `AssetGrid` tile raises `AssetDropped(section, row, sourceKey)` (`AssetGrid::ItemOfKey` names the item); read-only rows refuse it. |
| `LogList` | 2^24 | `Add(level, message, source, time)`, `Clear`. Virtual two-line rows with a level icon, source and time; a toolbar with Clear, Collapse (identical messages once, with a count), a filter and level toggles with counts; follows new messages while scrolled to the bottom (`AutoScroll`). `MaxEntries` (default 20000) drops the oldest. `EntrySelected`, `EntryActivated`, `EntryContextMenu(entry, x, y)` on a right click. `EditorLayout` arranges it as the Funke editor's log: a filter field with a magnifier (`FilterWidth`, `SearchIcon`), flat level counts, Collapse and Auto-scroll text toggles (`AutoScrollKey`), a trash button (`ClearIcon`) and a "..." button (`MoreKey`, `MoreRequested(x, y)`), rows with a large level icon and the source and time at the right, and an "N messages" footer. |
| `AssetGrid` | 2^26 | `Folders()` (a `TreeView` keyed by path), `SetPath("Assets/Textures")`, `SetSearch(text)`, `Items` (`Name`, `Path`, `Folder`, `Glyph`, `Texture` thumbnail). Breadcrumbs, search, a zoom slider (`MinTile` to `MaxTile`), virtual rows of tiles, Ctrl and Shift selection; double click or Enter opens (`ItemActivated`; folders open unless `OpenFolders` is false). `PathChanged` tells the host to fill `Items`. With `AllowDragging` (on) tiles can be dragged onto drop targets of `DragGroup`: `DragStarted(item)`, `DragEnded(item, dropped)`, `DraggedItem()`, `ItemOfKey(key)`. Call `BuildPopup(tree, overlay)` to display a drag preview with the thumbnail or icon, filename and multi-selection count across panels. Dragging in empty space draws a selection box (`BoxKey`) and selects every tile it touches; Ctrl or Shift adds to the selection, a click on empty space clears it (`BoxSelect`, on by default). A right click on empty space raises `EmptyContextMenu(x, y)`. `EditorLayout` places search and refresh (`RefreshKey`, `RefreshRequested`) above the grid, and a back button (`BackKey`), breadcrumbs and the size slider in a footer below the scrolling tiles. A chevron (`CrumbArrowKey(segment)`) opens a scrollable menu of the preceding folder's children from `Folders()`. The selected branch is highlighted. The slider's tip names the tile size. Tile names use one line. `ArtShare` is the share of a tile its icon takes. |
| `NavigationList` | 2048, 250 rows | The category list of a settings window: `Items` of `NavigationItem` (`Title`, `Tooltip`, `Glyph`, `IconColor`), `Selected`, `Chosen(i)` on a click or Up/Down/Home/End while a row has focus; `Select(i)` chooses without reporting. |
| `SearchField` | 8 | `Text`, `Placeholder`, `TextChanged`, `Submitted`, a clear button. |
| `Dropdown` | 4 | `Choices`, `Selected`, `SelectionChanged`. |
| `Snackbar` | 3 | Use `Show(message, glyph)` for a temporary message and `Dismiss()` to hide it early. Call `Update(document, dt)` each frame after submission. A new message restarts the timer. Liquid adds a refractive pill with a spring entrance and a rising fade. |
| `StatusBar` | 1024, 120 items a side | `Left`, `Right` of `StatusItem` (`Glyph`, `Text`, `Clickable`), `Clicked(i)` (right items as `-1 - i`). |
| `Splitter` | 64, 60 panes | `Splitter(first, horizontal, panes)`; put content under `Pane(i)`; dragged sizes stay in `Weights`; `Resized`. |
| `Dopesheet` | 2^20 | A keyframe dopesheet as in animation editors: a time ruler with a playhead, a label column and lanes of keys. `Rows` of `DopesheetRow` (`Label`, `Detail` such as the value at the playhead, `Tooltip`, `Group` headers whose keys summarise the rows below, `Discrete` square keys, `Warning`, `Color` dot, `Keys` as times). `Time`, `Length` (past it the lanes dim), `SampleRate` (times snap to its frames unless Shift is held or `Snap` is off), `ViewStart`, `PixelsPerSecond`. Drag the ruler to scrub (`TimeChanged`); click a key to choose it (Ctrl adds, `Selection()` of `KeyRef { Row, Key }`, `SelectionChanged`); drag chosen keys (`MoveBegan`, `KeysMoved(delta)`, `MoveEnded(delta)`, the row times change in place); drag over empty lanes to box-select, click them to move the playhead, double-click a lane for `KeyRequested(row, time)`. Labels choose rows (`SelectedRows()`, `RowSelectionChanged`). `KeyContextMenu(row, key, x, y)` and `RowContextMenu(row, x, y)` on right clicks. `Header(tree, parent)` adds widgets left of the ruler (an Add Property button); `Lanes(tree, parent)` replaces the key lanes with your content, such as a `CurveEditor` on the same time axis. Zoom and pan are the host's: `ZoomAt(factor, canvasX)`, `Pan(dx)`, `FrameAll(end)`, `OverTimeline(doc, x, y)`. `KeyPosition(doc, row, key, x, y)` tells where a key is drawn. |
| `CurveEditor` | 4096, 500 curves | Animation curves on a time axis: `Curves` of `CurveTrack` (`Label`, `Color`, `Keys` of `CurveKey { Time, Value, InTangent, OutTangent, Interpolation }`, tangents as slopes in value per second, `Linear`, `Step` or `Bezier` for the segment after the key). A value grid with labels, the curves, their keys as dots and the tangent handles of a single chosen Bezier key. Click a key to choose it (Ctrl adds) and drag chosen keys in time (snapped to `SnapStep`) and value; drag a handle to shape the curve (both sides stay aligned unless Ctrl is held); click empty space to move the playhead (`TimeChanged`). Edits change `Curves` in place and report `EditBegan`, `Edited` (live) and `EditEnded`; moved keys are sorted again when let go. `Sampler(curve, time)` draws other values than `Kit::EvaluateCurve` (the engine's cubic Hermite, linear and stepped evaluation, clamped outside the keys), such as rotation modes. `FrameAll(values)`, `ZoomAt(factor, x, y, values)`, `Pan(dx, dy)`, `KeyPosition`, `HandlePosition(doc, side, x, y)`, `KeyContextMenu`. |
| `NodeGraph` | 2^20, 60000 nodes, 15000 edges | A node graph on a gridded canvas, as a state machine editor: `Nodes` of `GraphNode` (`Title`, `Subtitle`, center `X`/`Y` in graph units, `Width`/`Height` or the graph's `NodeWidth`/`NodeHeight`, `Color`, `TextColor`, `BorderColor`, a left `Stripe`, `Glyph`, `Highlighted`, a bottom `Progress` bar, `Movable`, `CanConnectFrom`, `CanConnectTo`) joined border to border by `Edges` of `GraphEdge` (`From`, `To`, `Color`, `Dashed`, `Selectable`): curved arrows with a head at the target; edges both ways between two nodes bend apart, repeats bend further. Click a node to choose it (Ctrl adds or removes, `MultiSelect`), drag chosen nodes (`MoveBegan`, `NodesMoved` live, `MoveEnded`; `Nodes` change in place, `Snap` rounds them), drag empty space to box-select, click an edge to choose it (`SelectedNodes()`, `SelectedEdge()`, `SelectionChanged`, `SetSelection(nodes, edge)` without reporting). The hovered or chosen node shows a handle on its right edge: drag it onto another node, or call `BeginConnect(node)` and click the target, for `ConnectRequested(from, to)` (Escape or a click elsewhere cancels; the graph never adds edges itself). `NodeActivated(node)` on a double click, `ContextMenu(node, edge, x, y, graphX, graphY)` on a right click (what is under the pointer is chosen first), `Dropped(graphX, graphY, source)` for drags of `DropGroup` (such as `AssetGrid` tiles). Zoom buttons (−, the zoom in percent for 100 %, +, Fit) sit at the bottom right (`ShowZoomButtons`); the wheel and middle-button panning are the host's: `ZoomAt(factor, canvasX, canvasY)`, `Pan(dx, dy)`, `FrameAll(margin)`, `PanX`, `PanY`, `Zoom` (`MinZoom` to `MaxZoom`; text shrinks no further than 80 %). `NodeAt`, `EdgeAt`, `Contains`, `NodePosition`, `EdgePosition`, `HandlePosition` for hosts and tests. Unlike the C# `NodeGraph` it has no ports: edges join nodes. |

Key ranges must not overlap. Tooltips are hints: `Kit::AddTip(widgets, widget, text, tooltip)`.

**Folding.** Everything that opens and closes in the kit animates for the theme's `Transition`, at most 0.2 s, with ease-out:

- `TreeView` nodes, which includes the `AssetGrid` folder tree. The node's rows slide open or shut under a clip, the rows below follow, and the chevron turns between right and down. Only the visible rows are built while this happens.
- `PropertyGrid` sections, through [`Options.Fold`](#transitions).
- Menus and submenus fade and rise in, fade out, and slide when another title opens.

With `Transition` 0 everything snaps. Your own collapsible content uses `Kit::FoldTracker`:

1. Call `Toggle(content, chevron, open)` when the user opens or closes it.
2. Build the content with `ContentOptions(content)`, and keep building it while `Closing(content)` is true.
3. Draw the chevron with `Kit::ChevronPath(tracker.Angle(content, open), buffer)`.
4. Call `Update(document, dt)` every frame and rebuild when it returns true.

Content that was never toggled gets no `Fold` option, so a rebuild with other data, such as another selection, does not animate.

```cpp
#include "FunkeUIKit.hpp"
using namespace Funke::UI;

Kit::MenuBar menu(1000);
Kit::MenuItem& file = menu.Menus.emplace_back("File");
file.Add({ "Save Scene", [] { SaveScene(); }, "Ctrl+S" });
Kit::Shortcuts shortcuts;
menu.BindShortcuts(shortcuts);

Kit::DockSpace dock(100'000);
dock.AddPanel("Scene", "Scene", [](WidgetTree& w, Key content) { /* the panel's widgets under content */ });
dock.AddPanel("Inspector", "Inspector", [&](WidgetTree& w, Key content) { inspector.Build(w, content); });
dock.Dock("Scene");
dock.Dock("Inspector", "Scene", Kit::DockSide::Right);
```

Limits: the C++ controls do not read the C# `StyleSheet`; restyle them through their color and size fields. Menus and the color picker need the screen-covering overlay Stack. Set `grid.CaptureColors = Kit::PropertyGrid::CaptureWindowColors` on a screen document to enable **Pick**. The picker reads one frame of its window into memory and samples RGB from that frame, preserving alpha. A `PropertyGrid` slider drag ends its edit when the slider loses focus.

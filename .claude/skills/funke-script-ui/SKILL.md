---
name: funke-script-ui
description: "Wire Funke UI from C#: Button, Slider, Toggle, Dropdown, InputField and ScrollRect events, updating labels and images, RectTransform positioning, building lists from prefabs, and placing UI over world objects. Use when a script reacts to UI input or updates a HUD or menu, or when a button does not respond."
---

# UI from scripts

UI components are in the `Funke.UI` namespace. A UI entity has a `RectTransform` instead of a `Transform2D`. Text on UI is a `TextRenderer`; pictures are `Image`.

```csharp
using Funke;
using Funke.UI;

public class SettingsMenu : EntityScript
{
    public Button? CloseButton;
    public Slider? VolumeSlider;
    public Toggle? FullscreenToggle;
    public Dropdown? QualityDropdown;
    public TextRenderer? VolumeLabel;

    public override void OnEnable()
    {
        if (CloseButton != null) CloseButton.Clicked += OnClose;
        if (VolumeSlider != null) VolumeSlider.ValueChanged += OnVolume;
        if (FullscreenToggle != null) FullscreenToggle.ValueChanged += OnFullscreen;
        if (QualityDropdown != null)
        {
            QualityDropdown.SetOptions("Low", "Medium", "High");
            QualityDropdown.SelectedIndexChange += OnQuality;
        }
        VolumeSlider?.SetValue(Audio.MasterVolume, notifyEvent: false);   // set without firing the handler
    }

    public override void OnDisable()
    {
        if (CloseButton != null) CloseButton.Clicked -= OnClose;
        if (VolumeSlider != null) VolumeSlider.ValueChanged -= OnVolume;
        if (FullscreenToggle != null) FullscreenToggle.ValueChanged -= OnFullscreen;
        if (QualityDropdown != null) QualityDropdown.SelectedIndexChange -= OnQuality;
    }

    private void OnClose(Button button) => Entity.IsEnabled = false;

    private void OnVolume(float value)
    {
        Audio.MasterVolume = value;
        if (VolumeLabel != null) VolumeLabel.Text = $"{value * 100f:0}%";
    }

    private void OnFullscreen(bool on) => Print(on);
    private void OnQuality(int index) => Print(index);
}
```

## Widgets and events

| Widget | Events | Useful members |
|---|---|---|
| `Button` | `Clicked`, `ClickDown`, `ClickUp`, `Pressed` (every frame while held) | `WasClicked`, state colours and sprites |
| `Slider` | `ValueChanged(float)` | `Value`, `MinValue`, `MaxValue`, `WholeNumbers`, `NormalizedValue`, `SetValue(v, notify)` |
| `Toggle` | `ValueChanged(bool)` | `IsOn`, `SetValue` |
| `Dropdown` | `SelectedIndexChange(int)` | `SelectedIndex`, `SelectedOption`, `SetOptions`, `AddOption`, `ClearOptions` |
| `InputField` | `ValueChanged(string)`, `Select`, `Deselect` | `Text`, `PlaceholderText`, `SubmittedThisFrame`, `CharacterLimit`, `IsFocused` |
| `Scrollbar`, `ScrollRect` | `ValueChanged` | `Value`, `NormalizedPosition`, `Content` |
| `CircularSlider` | `ValueChanged(float)` | `Value`, angles, ring settings |
| `Interactable` | `Clicked`, `Hovered`, `MouseDown`, `MouseUp`, `FocusEnter`, `FocusExit` | `IsInteractable`, `IsHovered`, `Focusable` |

- Subscribe in `OnEnable` and unsubscribe in `OnDisable`. A handler left subscribed on a destroyed script throws on the next click.
- A simple click can also be bound without code in the scene data (`onClick` on the `Button`, calling a public method of a script). That is described in `funke-game-ui`.
- `Interactable` makes any UI entity clickable and focusable; buttons and the other widgets already include that behaviour.
- Disable a control with `Interactable.IsInteractable = false` on its entity, or hide it with `Entity.IsEnabled = false`.
- Keyboard and gamepad navigation is built in for focusable widgets. Enter, Space and gamepad A activate the focused one, **also when a script reads the same press**. Mark the press as used so that only the script reacts:

```csharp
using Funke;

public class CarSelect : EntityScript
{
    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.Enter) && !Input.GetGamepadButtonDown(GamepadButton.A)) return;
        Input.ConsumeKey(KeyCode.Enter);                    // the focused button ignores this press
        Input.ConsumeGamepadButton(GamepadButton.A);
        Print("start race");
    }
}
```

- `Interactable.Focusable = false` keeps a control out of keyboard navigation altogether.
- With the `Funke.UI.CSharp` package (`WidgetView`, `WidgetCanvas`): sizes are `Size.Fit` (content) and `Size.Fill`; a Segmented, Tabs or Dropdown `Change` has the chosen index in `e.Index`. For values that change every frame (bars, timers) keep a plain field that `Build` reads and patch it with `Canvas.SetValue` / `Canvas.SetText`; a `State<T>` would rebuild the tree each time.

## Images and layout

- `Image`: `Texture`, `SpriteName`, `Color`, `Type` (`ImageType.Simple`, `Sliced`, `Tiled`), `Border`, `Material`, sorting.
- `RectTransform`: `AnchorMin`, `AnchorMax`, `Pivot`, `AnchoredPosition`, `SizeDelta`, `Size`, `Rotation`, `Scale`.
- A progress or health bar is an `Image` whose width you set through `SizeDelta`, or a read-only `Slider` (`IsReadOnly = true`) whose `Value` you set.
- Layout components (`HorizontalLayoutGroup`, `VerticalLayoutGroup`, `GridLayoutGroup`, `ContentSizeFitter`) position children for you. Do not also set the children's positions from a script.
- `Mask` clips children to its image.

## A list built from a prefab

```csharp
using System.Collections.Generic;
using Funke;
using Funke.UI;

public class Scoreboard : EntityScript
{
    public Entity? RowPrefab;        // a UI prefab with a ScoreRow script
    public Entity? Content;          // entity with a VerticalLayoutGroup

    public void Show(IReadOnlyList<(string Name, int Score)> entries)
    {
        if (RowPrefab == null || Content == null) return;
        foreach (Entity old in Content.GetChildren()) old.Destroy();
        foreach (var (name, score) in entries)
        {
            Entity row = Instantiate(RowPrefab, Content);
            row.GetComponent<ScoreRow>()?.Set(name, score);
        }
    }
}

public class ScoreRow : EntityScript
{
    public TextRenderer? NameLabel;
    public TextRenderer? ScoreLabel;

    public void Set(string name, int score)
    {
        if (NameLabel != null) NameLabel.Text = name;
        if (ScoreLabel != null) ScoreLabel.Text = score.ToString();
    }
}
```

For hundreds of rows, reuse a fixed set of row entities and change their content while scrolling instead of instantiating one per item.

## UI and the world

- Is the pointer over UI? `UIPointer.HoveredEntity` is non-null. Skip world clicks then.
- Place a UI element over a world object: `RectTransformUtility.TryWorldToAnchoredPosition(camera, worldPoint, rect, out anchored, out status)` and assign `rect.AnchoredPosition`. `status` tells whether the point is on screen or behind the camera.
- Pointer inside a rectangle: `RectTransformUtility.TryScreenPointToLocalPointInRectangle`.
- Notches and rounded corners: `Application.SafeArea` gives the insets in pixels.

## Limits

- No immediate-mode UI at runtime and no rich layout engine beyond the groups above.
- `InputField` shows literal text; rich text tags are not rendered inside it.
- Text measurement is not exposed; size labels with layout components or fixed boxes with `WrapMode`.
- Motion (pop-ins, fades) is the `Funke.Tween` package or an `Animator` clip.

Full widget and layout reference with pitfalls: `funke-game-ui`. What to show at all: `game-authentic-ui`.

---
title: User interface
group: Building a game
order: 26
summary: Connect buttons, sliders and lists to your game, and place labels over things in the world.
---
Create widgets from the **+** menu in the Entities panel, under **UI**. A UI entity has a `RectTransform` in place of a normal transform. Its anchors decide which edge or corner of the screen it follows.

The widget classes are in the namespace `Funke.UI`.

## Reacting to widgets

```csharp SettingsMenu.cs
using Funke;
using Funke.UI;

public class SettingsMenu : EntityScript
{
    public Button? CloseButton;
    public Slider? VolumeSlider;
    public TextRenderer? VolumeLabel;

    public override void OnEnable()
    {
        if (CloseButton != null) CloseButton.Clicked += Close;
        if (VolumeSlider != null)
        {
            VolumeSlider.SetValue(Audio.MasterVolume, notifyEvent: false);
            VolumeSlider.ValueChanged += ChangeVolume;
        }
    }

    public override void OnDisable()
    {
        if (CloseButton != null) CloseButton.Clicked -= Close;
        if (VolumeSlider != null) VolumeSlider.ValueChanged -= ChangeVolume;
    }

    private void Close(Button button) => Entity.IsEnabled = false;

    private void ChangeVolume(float value)
    {
        Audio.MasterVolume = value;
        if (VolumeLabel != null) VolumeLabel.Text = $"{value * 100f:0} %";
    }
}
```

Subscribe in `OnEnable` and unsubscribe in `OnDisable`. A handler left on a destroyed script fails on the next click.

| Widget | Event | Value |
|---|---|---|
| `Button` | `Clicked` | |
| `Slider`, `CircularSlider` | `ValueChanged` | `Value` |
| `Toggle` | `ValueChanged` | `IsOn` |
| `Dropdown` | `SelectedIndexChange` | `SelectedIndex` |
| `InputField` | `ValueChanged` | `Text` |
| `ScrollRect`, `Scrollbar` | `ValueChanged` | `NormalizedPosition`, `Value` |
| `Interactable` | `Clicked`, `Hovered`, … | makes any UI entity clickable |

A simple click can also call a public method without code. Set it up under **On Click** on the button.

Keyboards and gamepads can move between widgets without extra work.

## Lists

Give the parent a `VerticalLayoutGroup` and spawn a prefab for each row. The group arranges them.

```csharp Scoreboard.cs
using System.Collections.Generic;
using Funke;

public class Scoreboard : EntityScript
{
    public Entity? RowPrefab;
    public Entity? Content;

    public void Show(IReadOnlyList<(string Name, int Score)> entries)
    {
        if (RowPrefab == null || Content == null) return;

        foreach (Entity old in Content.GetChildren()) old.Destroy();
        foreach (var (name, score) in entries)
            Instantiate(RowPrefab, Content).GetComponent<ScoreRow>()?.Set(name, score);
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

`GridLayoutGroup` and `HorizontalLayoutGroup` work the same way. Do not also move the rows from a script.

## A label over an enemy

```csharp NameTag.cs
using Funke;
using Funke.UI;

public class NameTag : EntityScript
{
    public Entity? Target;
    public Vector3 Offset = new(0f, 2f, 0f);

    private RectTransform? rect;

    public override void OnStart() => rect = GetComponent<RectTransform>();

    public override void OnUpdate()
    {
        if (rect == null || Target?.Transform3D == null || Camera3D.Main is not { } camera) return;

        Vector3 point = Target.Transform3D.WorldPosition + Offset;
        if (RectTransformUtility.TryWorldToAnchoredPosition(camera, point, rect, out var place, out _))
            rect.AnchoredPosition = place;
    }
}
```

UI can also stand in the world itself, like a screen on a wall. See [world-space UI](../../../Github-Docs/Documentation/Engine-Core/World-Space-UI.md).

## Phones

`Application.SafeArea` tells you how much the notch and rounded corners take away. Test menus in the Game View at a phone's size before you build.

## The other UI

For larger interfaces, such as an app or an editor-like tool, there is the [Funke.UI package](../../../Github-Docs/Documentation/Packages/Funke-UI.md). You describe the interface in code and it updates when your state changes. Funke's own editor is built with it.

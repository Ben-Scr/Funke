# Funke.UI.RectTransform
> Places a UI entity: anchors, pivot, position, size, rotation and scale.

A UI entity has a `RectTransform` instead of a `Transform2D`. The anchors only choose a reference point inside the parent. They never stretch the rect, so the size is always [[RectTransform.SizeDelta]] times the scale. Spanning the parent is a scene setting (fill width or fill height), not an anchor trick.

Positions are in UI units with y pointing up. UI units are defined by the project's reference resolution and scale mode. Rotations are in degrees. A layout group such as [[VerticalLayoutGroup]] overwrites the anchors, pivot and position of its children every frame.

```csharp Slide a panel down from the top of the screen
using Funke;
using Funke.UI;

public class SlidingPanel : EntityScript
{
    public float Speed = 8f;
    public float ShownY = -40f;
    public float HiddenY = 300f;
    private bool m_Shown;
    private RectTransform? m_Rect;

    public override void OnStart() => m_Rect = GetComponent<RectTransform>();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Tab)) m_Shown = !m_Shown;

        var rect = m_Rect;
        if (rect == null) return;

        // Anchored and pivoted at the top edge in the scene.
        Vector2 position = rect.AnchoredPosition;
        float target = m_Shown ? ShownY : HiddenY;
        position.Y += (target - position.Y) * Mathf.Min(1f, Speed * Time.DeltaTime);
        rect.AnchoredPosition = position;
    }
}
```

## Members
- `AnchorMin`: Lower-left corner of the anchor box inside the parent, 0 to 1. Default 0.5.
- `AnchorMax`: Upper-right corner of the anchor box, 0 to 1. Different from `AnchorMin`, it moves the reference point, not the size.
- `Pivot`: Point of this rect placed on the reference point; 0,0 is bottom left, 1,1 top right.
- `AnchoredPosition`: Offset from the anchor reference point in UI units, y up.
- `Position`: Centre of the rect in screen pixels, the same space as `Input.MousePosition`. Setting it moves the rect there.
- `SizeDelta`: Width and height in UI units before scale. Default 100 by 100.
- `Rotation`: Resolved rotation including parents, in degrees. Setting it writes the local rotation.
- `Scale`: Resolved scale including parents. Setting it writes the local scale.
- `LocalRotation`: Rotation relative to the parent, in degrees.
- `LocalScale`: Scale relative to the parent; children inherit it. Default 1.
- `Size`: Resolved width and height after layout, read only.
- `Entity`: The entity this rect belongs to.

# Funke.UI.Image
> Draws a picture or a solid colour in a UI rect.

The image fills the entity's [[RectTransform]]. Without a [[Image.Texture]] it is a solid rectangle in [[Image.Color]], which is how panels and health bars are usually built. [[ImageType]] selects stretching, 9-slicing or tiling. When the same entity has a [[Button]] or another widget in colour swap mode, that widget overwrites `Color` every frame.

```csharp Shrink and recolour a health bar
using Funke;
using Funke.UI;

public class HealthBar : EntityScript
{
    public Image? Bar;
    public float FullWidth = 400f;
    private float m_Health = 1f;
    private RectTransform? m_BarRect;

    public override void OnStart() => m_BarRect = Bar?.Entity.GetComponent<RectTransform>();

    public override void OnUpdate()
    {
        if (Bar == null) return;
        if (Input.GetKeyDown(KeyCode.Space)) m_Health = Mathf.Max(0f, m_Health - 0.1f);

        var rect = m_BarRect;
        if (rect != null) rect.SizeDelta = new Vector2(FullWidth * m_Health, rect.SizeDelta.Y);

        Bar.Color = m_Health > 0.3f ? new Color(0.3f, 0.8f, 0.3f, 1f) : new Color(0.9f, 0.2f, 0.2f, 1f);
    }
}
```

## Members
- `Color`: Tint multiplied with the texture, RGBA 0 to 1; the fill colour when there is no texture.
- `Texture`: Picture to draw; null draws a plain coloured rectangle.
- `SortingOrder`: Draw order inside a sorting layer; higher is drawn on top. 16-bit signed.
- `SortingLayer`: Sorting layer from 0 to 255; higher layers are drawn above lower ones.

# Funke.UI.ImageType
> How an [[Image]] maps its texture onto the rect.

## Members
- `Simple`: Stretches the whole texture over the rect.
- `Sliced`: 9-slice: corners keep their size, edges and middle stretch.
- `Tiled`: 9-slice where the edges and middle repeat instead of stretching.

# Funke.UI.Interactable
> Makes a UI entity react to the pointer, touch, keyboard and gamepad.

Every widget needs an `Interactable` on its entity, and any other UI element can use one to become clickable. The state properties are true only for the frame or the time they describe. The events report the same things, so you do not have to poll.

Keyboard and gamepad navigation only visits entities whose [[Interactable.Focusable]] is true, which is off by default. Tab walks them in hierarchy order. A non-interactable element still blocks the pointer from reaching what is behind it.

```csharp Show a hint while the pointer is over an icon
using Funke;
using Funke.UI;

public class Tooltip : EntityScript
{
    public Entity? Hint;
    private Interactable? m_Interactable;

    public override void OnStart() => m_Interactable = GetComponent<Interactable>();

    public override void OnUpdate()
    {
        var interactable = m_Interactable;
        if (Hint == null || interactable == null) return;

        Hint.IsEnabled = interactable.IsHovered || interactable.IsFocused;
        if (interactable.IsClicked) Print("Icon clicked");
    }
}
```

## Members
- `IsInteractable`: Whether the element accepts input; false shows the widget's disabled state.
- `Focusable`: Whether keyboard and gamepad navigation can select it. Default false.
- `IsHovered`: Whether the pointer is over it and nothing is in front.
- `IsClicked`: Whether it was clicked this frame: pressed and released on it, or activated with Enter, Space or gamepad A.
- `IsPressed`: Whether it is being held down.
- `IsMouseDown`: Whether the press started this frame.
- `IsMouseUp`: Whether a press that started here was released this frame, even outside the rect.
- `IsFocused`: Whether it has keyboard or gamepad focus. Set true to give it focus.
- `Hovered`: Raised once when the pointer moves onto the element.
- `Clicked`: Raised when the element is clicked or activated by key or gamepad.
- `Pressed`: Raised every frame while the element is held.
- `MouseDown`: Raised once when a press starts on it.
- `MouseUp`: Raised when a press that started on it ends, even if the pointer has left.
- `FocusEnter`: Raised when the element gains keyboard or gamepad focus.
- `FocusExit`: Raised when the element loses focus.

# Funke.UI.UITransitionMode
> How a widget shows its normal, hovered, pressed, disabled and focused states.

## Members
- `ColorSwap`: Writes the state colour into the target image, replacing its colour. Default for every widget.
- `SpriteSwap`: Writes the state sprite into the target image. Missing states fall back to the normal sprite.
- `None`: Changes nothing; your code draws the states.

# Funke.UI.Button
> A clickable control with visual states.

Put it on an entity with an [[Interactable]] and usually an [[Image]]; a label is a child entity with a `TextRenderer`. Subscribe to [[Button.Clicked]] in `OnEnable` and unsubscribe in `OnDisable`. You can also bind a click to a public method in the Inspector without any subscription code.

The state colours replace the image colour in [[UITransitionMode]] `ColorSwap`, so set the resting colour in [[Button.NormalColor]] and not on the image.

```csharp Start the game when the button is clicked
using Funke;
using Funke.UI;

public class PlayMenu : EntityScript
{
    public Button? PlayButton;
    public Entity? Menu;

    public override void OnEnable()
    {
        if (PlayButton != null) PlayButton.Clicked += OnPlay;
    }

    public override void OnDisable()
    {
        if (PlayButton != null) PlayButton.Clicked -= OnPlay;
    }

    private void OnPlay(Button button)
    {
        button.NormalColor = new Color(0.4f, 0.4f, 0.45f, 1f);
        if (Menu != null) Menu.IsEnabled = false;
        Print("Game started");
    }
}
```

## Members
- `TargetGraphic`: Entity whose image or text is tinted; null tints the button's own image.
- `NormalColor`: Colour at rest, RGBA 0 to 1. Default white.
- `HoveredColor`: Colour under the pointer.
- `PressedColor`: Colour while held.
- `DisabledColor`: Colour when the interactable is off.
- `FocusedColor`: Colour with keyboard or gamepad focus; alpha 0 uses `HoveredColor`.
- `TransitionMode`: Whether states change colour, sprite or nothing.
- `NormalSprite`: Sprite at rest in sprite swap mode.
- `HoveredSprite`: Sprite under the pointer; null uses the normal sprite.
- `PressedSprite`: Sprite while held; null uses the normal sprite.
- `DisabledSprite`: Sprite when disabled; null uses the normal sprite.
- `FocusedSprite`: Sprite with focus; null uses the hovered, then the normal sprite.
- `WasClicked`: Whether the entity's own [[Interactable]] was clicked this frame.
- `ClickDown`: Raised when a press starts on the button.
- `Clicked`: Raised when the button is clicked or activated by key or gamepad.
- `ClickUp`: Raised when a press that started on the button ends.
- `Pressed`: Raised every frame while the button is held.

# Funke.UI.Slider
> A draggable handle that picks a number in a range.

The slider's rect is the track. Child entities named `Background`, `Fill` and `Handle` are found automatically; the engine sizes `Fill` and moves `Handle` every frame, so do not position them yourself. Drag the handle, click the track, or use the arrow keys when it has focus.

[[Slider.ValueChanged]] fires for every change, including changes made from code. Use [[Slider.SetValue]] with `notifyEvent: false` to initialise the slider without calling your handler. A read-only slider makes a simple progress bar.

```csharp Drive the master volume
using Funke;
using Funke.UI;

public class VolumeSlider : EntityScript
{
    public Slider? Volume;
    public TextRenderer? Label;

    public override void OnEnable()
    {
        if (Volume == null) return;
        Volume.ValueChanged += OnChanged;
        Volume.MinValue = 0f;
        Volume.MaxValue = 1f;
        Volume.SetValue(Audio.MasterVolume, notifyEvent: false);
    }

    public override void OnDisable()
    {
        if (Volume != null) Volume.ValueChanged -= OnChanged;
    }

    private void OnChanged(float value)
    {
        Audio.MasterVolume = value;
        if (Label != null) Label.Text = $"{value * 100f:0}%";
    }
}
```

## Members
- `Value`: Current value, clamped to the range. Writing it raises `ValueChanged` on the next UI update.
- `MinValue`: Value at the start of the track. Default 0.
- `MaxValue`: Value at the end of the track. Default 1.
- `WholeNumbers`: Whether dragging and keys snap to integers. Values set from code are not rounded.
- `IsReadOnly`: Whether the user cannot change the value; code still can.
- `BackgroundEntity`: Track background; empty uses the child named `Background`.
- `FillEntity`: Rect the engine stretches up to the value. It owns its anchors, position and size.
- `HandleEntity`: Thumb the engine moves along the track; its size stays yours.
- `NormalizedValue`: Value mapped to 0 to 1 between the minimum and maximum.
- `NormalColor`: Handle colour at rest, or the slider's own image without a handle.
- `HoveredColor`: Colour under the pointer.
- `PressedColor`: Colour while held.
- `DisabledColor`: Colour when not interactable.
- `FocusedColor`: Colour with focus; alpha 0 uses the hovered colour.
- `TransitionMode`: Whether states change colour, sprite or nothing.
- `NormalSprite`: Sprite at rest in sprite swap mode.
- `HoveredSprite`: Sprite under the pointer.
- `PressedSprite`: Sprite while held.
- `DisabledSprite`: Sprite when not interactable.
- `FocusedSprite`: Sprite with focus.
- `SetValue`: Sets the value. With `notifyEvent: true` raises `ValueChanged` at once if it changed.
- `ValueChanged`: Raised with the new value after a drag, key press or code change.
- `OnValueChanged`: Obsolete alias of `ValueChanged`.

# Funke.UI.CircularSlider
> A ring-shaped slider for dials, radial timers and cooldowns.

The ring is drawn inside the rect from [[CircularSlider.BackgroundColor]] and [[CircularSlider.FillColor]]; no images are needed. A child named `Handle` is moved along the ring. Only the ring itself can be pressed, not the hole in the middle. Angles are in degrees, with 0 pointing right and 90 pointing up.

```csharp Show a cooldown as a draining ring
using Funke;
using Funke.UI;

public class CooldownRing : EntityScript
{
    public float Seconds = 3f;
    private float m_Left;
    private CircularSlider? m_Ring;

    public override void OnStart()
    {
        m_Ring = GetComponent<CircularSlider>();
        var ring = m_Ring;
        if (ring == null) return;
        ring.MinValue = 0f;
        ring.MaxValue = 1f;
        ring.IsReadOnly = true;
        ring.StartAngleDegrees = 90f;
        ring.Clockwise = true;
        ring.RingThickness = 16f;
        ring.SetValue(0f, notifyEvent: false);
    }

    public override void OnUpdate()
    {
        if (m_Left <= 0f && Input.GetKeyDown(KeyCode.Space)) m_Left = Seconds;
        m_Left = Mathf.Max(0f, m_Left - Time.DeltaTime);
        m_Ring?.SetValue(m_Left / Seconds, notifyEvent: false);
    }
}
```

## Members
- `Value`: Current value, clamped to the range. Writing it raises `ValueChanged` on the next UI update.
- `MinValue`: Value at the start of the arc. Default 0.
- `MaxValue`: Value at the end of the arc. Default 1.
- `WholeNumbers`: Whether dragging and keys snap to integers. Values set from code are not rounded.
- `IsReadOnly`: Whether dragging cannot change the value.
- `StartAngleDegrees`: Angle of the minimum, counter-clockwise from the right. Default 90, the top.
- `SweepDegrees`: Length of the arc from 0 to 360. Default 360, a full ring.
- `Clockwise`: Whether the value increases clockwise. Default true.
- `RingThickness`: Width of the ring in UI units. Default 20.
- `RingSegments`: Stored from 8 to 256, default 64. The ring is drawn as a smooth arc whatever the value.
- `BackgroundColor`: Colour of the empty part of the arc.
- `FillColor`: Colour of the arc up to the value.
- `HandleEntity`: Entity placed on the ring at the value; empty uses the child named `Handle`.
- `ValueChangedThisFrame`: Whether the value changed in the last UI update.
- `NormalizedValue`: Value mapped to 0 to 1 between the minimum and maximum.
- `NormalColor`: Handle image colour at rest.
- `HoveredColor`: Handle colour under the pointer.
- `PressedColor`: Handle colour while held.
- `DisabledColor`: Handle colour when not interactable.
- `FocusedColor`: Handle colour with focus; alpha 0 uses the hovered colour.
- `TransitionMode`: Whether handle states change colour, sprite or nothing.
- `NormalSprite`: Handle sprite at rest in sprite swap mode.
- `HoveredSprite`: Handle sprite under the pointer.
- `PressedSprite`: Handle sprite while held.
- `DisabledSprite`: Handle sprite when not interactable.
- `FocusedSprite`: Handle sprite with focus.
- `SetValue`: Sets the value. With `notifyEvent: true` raises `ValueChanged` at once if it changed.
- `ValueChanged`: Raised with the new value after a drag, key press or code change.

# Funke.UI.Toggle
> An on/off switch or checkbox.

Clicking or activating it flips [[Toggle.IsOn]]. The child named `Checkmark`, or the entity in [[Toggle.CheckmarkEntity]], is enabled while the toggle is on and disabled while it is off. The state colours tint the toggle's own [[Image]].

```csharp Remember a fullscreen setting
using Funke;
using Funke.UI;

public class FullscreenToggle : EntityScript
{
    private const string k_Key = "settings.fullscreen";

    public override void OnEnable()
    {
        var toggle = GetComponent<Toggle>();
        if (toggle == null) return;
        toggle.SetValue(PlayerPrefs.GetInt(k_Key, 0) != 0, notifyEvent: false);
        toggle.ValueChanged += OnChanged;
    }

    public override void OnDisable()
    {
        var toggle = GetComponent<Toggle>();
        if (toggle != null) toggle.ValueChanged -= OnChanged;
    }

    private void OnChanged(bool on)
    {
        PlayerPrefs.SetInt(k_Key, on ? 1 : 0);
        PlayerPrefs.Save();
        Print(on ? "Fullscreen on" : "Fullscreen off");
    }
}
```

## Members
- `IsOn`: Current state. Writing it raises `ValueChanged` on the next UI update.
- `IsReadOnly`: Whether clicks cannot flip it; code still can.
- `CheckmarkEntity`: Entity enabled while on; empty uses the child named `Checkmark`.
- `ValueChangedThisFrame`: Whether the state changed in the last UI update.
- `NormalColor`: Image colour at rest.
- `HoveredColor`: Image colour under the pointer.
- `PressedColor`: Image colour while held.
- `DisabledColor`: Image colour when not interactable.
- `FocusedColor`: Image colour with focus; alpha 0 uses the hovered colour.
- `TransitionMode`: Whether states change colour, sprite or nothing.
- `NormalSprite`: Sprite at rest in sprite swap mode.
- `HoveredSprite`: Sprite under the pointer.
- `PressedSprite`: Sprite while held.
- `DisabledSprite`: Sprite when not interactable.
- `FocusedSprite`: Sprite with focus.
- `SetValue`: Sets the state. With `notifyEvent: true` raises `ValueChanged` at once if it changed.
- `ValueChanged`: Raised with the new state after a click or a code change.
- `OnValueChanged`: Obsolete alias of `ValueChanged`.

# Funke.UI.InputField
> A box the player types text into.

The text is shown by a `TextRenderer` on a child named `Text`. A single-line field raises its submit on Enter; poll [[InputField.SubmittedThisFrame]] or bind the submit event in the Inspector. A click outside removes the focus. Rich text tags are shown literally.

```csharp Send a chat line when Enter is pressed
using Funke;
using Funke.UI;

public class ChatBox : EntityScript
{
    public InputField? Field;
    public TextRenderer? History;

    public override void OnStart()
    {
        if (Field == null) return;
        Field.PlaceholderText = "Say something...";
        Field.CharacterLimit = 80;
    }

    public override void OnUpdate()
    {
        if (Field == null || !Field.SubmittedThisFrame || Field.Text.Length == 0) return;
        if (History != null) History.Text += "\n" + Field.Text;
        Field.SetValue("", notifyEvent: false);
        Field.IsFocused = true;
    }
}
```

## Members
- `Text`: Current content. Writing it also raises `ValueChanged` on the next UI update; use `SetValue` to stay silent.
- `PlaceholderText`: Hint shown while the field is empty.
- `IsFocused`: Whether the field receives typing. Set true to focus it.
- `TextEntity`: Entity whose `TextRenderer` shows the text; empty uses the child named `Text`.
- `SubmittedThisFrame`: Whether Enter was pressed to submit in the last UI update.
- `CharacterLimit`: Maximum number of characters the player can enter; 0 means no limit.
- `Multiline`: Whether Enter inserts a new line. Keep the text child's wrap mode off.
- `VerticalScrollbar`: Scrollbar that scrolls a multiline field; null for none.
- `NormalColor`: Background image colour at rest.
- `HoveredColor`: Background colour under the pointer.
- `PressedColor`: Background colour while held.
- `DisabledColor`: Background colour when not interactable.
- `FocusedColor`: Background colour with focus; alpha 0 uses the hovered colour.
- `TransitionMode`: Whether states change colour, sprite or nothing.
- `NormalSprite`: Background sprite at rest in sprite swap mode.
- `HoveredSprite`: Sprite under the pointer.
- `PressedSprite`: Sprite while held.
- `DisabledSprite`: Sprite when not interactable.
- `FocusedSprite`: Sprite with focus.
- `SetValue`: Sets the text. Raises `ValueChanged` at once if it changed and `notifyEvent` is true.
- `ValueChanged`: Raised with the whole text after it changes.
- `Select`: Raised when the field gains focus.
- `Deselect`: Raised when the field loses focus.

# Funke.UI.Dropdown
> A button that opens a list to pick one option.

The selected option is written to the `TextRenderer` of the child named `Label`. The popup list is drawn by the engine, so it needs no child entities; its colours come from the option properties. An option colour with alpha 0 means no override.

[[Dropdown.SelectedIndex]] is not clamped and does not move when options are added or removed, so set it after rebuilding the list.

```csharp Choose a difficulty
using Funke;
using Funke.UI;

public class DifficultyPicker : EntityScript
{
    private enum Level { Easy, Normal, Hard }

    public Dropdown? Difficulty;

    public override void OnEnable()
    {
        if (Difficulty == null) return;
        Difficulty.SetOptions<Level>();
        Difficulty.SelectedIndex = PlayerPrefs.GetInt("difficulty", 1);
        Difficulty.SelectedIndexChange += OnPicked;
    }

    public override void OnDisable()
    {
        if (Difficulty != null) Difficulty.SelectedIndexChange -= OnPicked;
    }

    private void OnPicked(int index)
    {
        PlayerPrefs.SetInt("difficulty", index);
        Print($"Difficulty: {Difficulty!.GetOption(index)}");
    }
}
```

## Members
- `SelectedIndex`: Index of the chosen option, starting at 0. Changing it raises `SelectedIndexChange`.
- `IsOpen`: Whether the list is shown; set it to open or close the list.
- `IsReadOnly`: Whether the user cannot open or change it; code still can.
- `LabelEntity`: Entity whose text shows the selection; empty uses the child named `Label`.
- `OptionNormalColor`: Row background at rest; alpha 0 shows the popup background.
- `OptionHoverColor`: Row background under the pointer or keyboard preview.
- `OptionPressedColor`: Row background while pressed; alpha 0 for none.
- `OptionSelectedColor`: Background of the current choice; alpha 0 for none.
- `PopupBackgroundColor`: Background of the opened list.
- `OptionTextColor`: Text colour of the rows.
- `SelectionChangedThisFrame`: Whether the selection changed in the last UI update.
- `OptionCount`: Number of options.
- `SelectedOption`: Text of the selection, clamped to the list; empty string without options.
- `NormalColor`: Colour of the closed control's image at rest.
- `HoveredColor`: Image colour under the pointer.
- `PressedColor`: Image colour while held.
- `DisabledColor`: Image colour when not interactable.
- `FocusedColor`: Image colour with focus; alpha 0 uses the hovered colour.
- `TransitionMode`: Whether states change colour, sprite or nothing.
- `NormalSprite`: Sprite at rest in sprite swap mode.
- `HoveredSprite`: Sprite under the pointer.
- `PressedSprite`: Sprite while held.
- `DisabledSprite`: Sprite when not interactable.
- `FocusedSprite`: Sprite with focus.
- `GetOption`: Returns the option text at the index, or an empty string if out of range.
- `SetOption`: Replaces one option's text; out of range does nothing. With `ignoreEvent: false`, `SelectedIndexChange` is raised if the selected option's text changed.
- `AddOption`: Appends an option at the end.
- `RemoveOption`: Removes the option at the index; out of range does nothing.
- `ClearOptions`: Removes all options.
- `SetOptions`: Replaces the list with the given strings, or with the value names of an enum. The enum version takes `ignoreEvent`, which works as in `SetOption`.
- `SelectedIndexChange`: Raised with the new index after a pick or a code change.

# Funke.UI.ScrollbarDirection
> Which end of a [[Scrollbar]] stands for value 0.

## Members
- `LeftToRight`: 0 at the left, 1 at the right.
- `RightToLeft`: 0 at the right, 1 at the left.
- `BottomToTop`: 0 at the bottom, 1 at the top.
- `TopToBottom`: 0 at the top, 1 at the bottom; the usual choice for lists.

# Funke.UI.Scrollbar
> A draggable thumb on a track that shows and sets a position.

It is usually linked to a [[ScrollRect]], which then keeps value and thumb size in step with the list. On its own it works as a value from 0 to 1. The thumb is the child named `Handle`; it needs its own [[Interactable]] to be dragged.

```csharp Pick a brush size with a scrollbar
using Funke;
using Funke.UI;

public class BrushSizeBar : EntityScript
{
    public TextRenderer? Label;

    public override void OnEnable()
    {
        var bar = GetComponent<Scrollbar>();
        if (bar == null) return;
        bar.NumberOfSteps = 5;
        bar.Size = 0.2f;
        bar.ValueChanged += OnChanged;
    }

    public override void OnDisable()
    {
        var bar = GetComponent<Scrollbar>();
        if (bar != null) bar.ValueChanged -= OnChanged;
    }

    private void OnChanged(float value)
    {
        int size = 1 + (int)Mathf.Round(value * 4f);
        if (Label != null) Label.Text = $"Brush {size}";
    }
}
```

## Members
- `Value`: Position from 0 to 1. Writing it raises `ValueChanged` on the next UI update.
- `Size`: Thumb length as a fraction of the track, 0 to 1. A linked scroll rect overwrites it.
- `NumberOfSteps`: 0 for smooth motion, otherwise number of snap positions. Clamped to 0 to 11.
- `Direction`: Which way the value increases.
- `IsReadOnly`: Whether input cannot change the value; code still can.
- `HandleEntity`: The thumb entity; empty uses the child named `Handle`.
- `ValueChangedThisFrame`: Whether the value changed in the last UI update.
- `NormalColor`: Thumb colour at rest, or the track when the thumb has no interactable.
- `HoveredColor`: Colour under the pointer.
- `PressedColor`: Colour while held.
- `DisabledColor`: Colour when not interactable.
- `FocusedColor`: Colour with focus; alpha 0 uses the hovered colour.
- `TransitionMode`: Whether states change colour, sprite or nothing.
- `NormalSprite`: Sprite at rest in sprite swap mode.
- `HoveredSprite`: Sprite under the pointer.
- `PressedSprite`: Sprite while held.
- `DisabledSprite`: Sprite when not interactable.
- `FocusedSprite`: Sprite with focus.
- `SetValue`: Sets the position. With `notifyEvent: true` raises `ValueChanged` at once if it changed.
- `ValueChanged`: Raised with the new position after a drag or a code change.

# Funke.UI.ScrollRectMovementType
> What happens when scrolling reaches the end of the content.

## Members
- `Unrestricted`: No limit; the content can be dragged anywhere.
- `Elastic`: Can be pulled past the end and springs back.
- `Clamped`: Stops exactly at the end.

# Funke.UI.ScrollbarVisibility
> When a [[ScrollRect]] shows its scrollbar.

## Members
- `Permanent`: Always shown.
- `AutoHide`: Hidden while the content fits the viewport.
- `AutoHideAndExpandViewport`: Hidden while the content fits. Currently behaves like `AutoHide`.

# Funke.UI.ScrollRect
> A scrollable area that moves its content inside a viewport.

Build it as a viewport entity with a [[Mask]], a content child anchored at the top, and optionally scrollbars. A [[VerticalLayoutGroup]] plus [[ContentSizeFitter]] on the content keeps the scroll range correct as rows are added. Mouse drag, touch drag and the wheel all scroll. A drag that starts on a row button cancels that button's click.

When [[ScrollRect.Content]] and [[ScrollRect.Viewport]] are unset, the engine finds them from the child names `Viewport` and `Content`.

```csharp Fill a list and jump to the newest entry
using Funke;
using Funke.UI;

public class MessageLog : EntityScript
{
    public Entity? RowPrefab;
    private bool m_ScrollToEnd;
    private ScrollRect? m_Scroll;

    public override void OnStart() => m_Scroll = GetComponent<ScrollRect>();

    public override void OnUpdate()
    {
        var scroll = m_Scroll;
        if (scroll == null) return;

        if (m_ScrollToEnd)
        {
            // One frame later, so the layout has grown the content.
            scroll.SetNormalizedPosition(new Vector2(0f, 0f), notifyEvent: false);
            m_ScrollToEnd = false;
        }

        Entity? content = scroll.Content;
        if (Input.GetKeyDown(KeyCode.Space) && RowPrefab != null && content != null)
        {
            Instantiate(RowPrefab, content);
            m_ScrollToEnd = true;
        }
    }
}
```

## Members
- `Content`: Rect that moves. Resolved automatically when unset.
- `Viewport`: Visible window; the scroll rect itself when no viewport exists.
- `Horizontal`: Whether it scrolls sideways. Default true.
- `Vertical`: Whether it scrolls up and down. Default true.
- `MovementType`: Behaviour at the ends. Default elastic.
- `Elasticity`: For elastic: share of the overshoot left after one second, 0 to 1. Smaller snaps back faster. Default 0.1.
- `Inertia`: Whether the content keeps gliding after a drag. Default true.
- `DecelerationRate`: Share of the glide speed left after one second, 0 to 1. Default 0.135.
- `ScrollSensitivity`: Mouse wheel speed. Default 5.
- `HorizontalScrollbar`: Linked horizontal scrollbar; unset uses the child named `Scrollbar Horizontal`.
- `VerticalScrollbar`: Linked vertical scrollbar; unset uses the child named `Scrollbar Vertical`.
- `HorizontalScrollbarVisibility`: When the horizontal scrollbar is shown.
- `VerticalScrollbarVisibility`: When the vertical scrollbar is shown.
- `HorizontalScrollbarSpacing`: Saved with the scene, default -3; currently does not change the layout.
- `VerticalScrollbarSpacing`: Saved with the scene, default -3; currently does not change the layout.
- `NormalizedPosition`: x 0 is the left edge, y 1 the top, y 0 the bottom. Setting it moves the content at the next UI update.
- `ValueChangedThisFrame`: Whether the position changed in the last UI update.
- `SetNormalizedPosition`: Sets the position, values clamped to 0 to 1.
- `ValueChanged`: Raised with the new normalized position.

# Funke.UI.Mask
> Clips all children to this entity's rect.

With an [[Image]] on the same entity, the transparent parts of the picture also clip, so a rounded panel clips with round corners. Use it on a [[ScrollRect]] viewport or for circular portraits.

```csharp Toggle whether the portrait frame is drawn
using Funke;
using Funke.UI;

public class Portrait : EntityScript
{
    private Mask? m_Mask;

    public override void OnStart() => m_Mask = GetComponent<Mask>();

    public override void OnUpdate()
    {
        var mask = m_Mask;
        if (mask != null && Input.GetKeyDown(KeyCode.F)) mask.ShowMaskGraphic = !mask.ShowMaskGraphic;
    }
}
```

## Members
- `ShowMaskGraphic`: Whether the mask's own image is drawn; false leaves only the clipping. Default true.

# Funke.UI.UIAlignment
> Where a layout group places its block of children inside the rect.

## Members
- `UpperLeft`: Top left corner.
- `UpperCenter`: Top edge, centred.
- `UpperRight`: Top right corner.
- `MiddleLeft`: Left edge, vertically centred.
- `MiddleCenter`: Centre of the rect.
- `MiddleRight`: Right edge, vertically centred.
- `LowerLeft`: Bottom left corner.
- `LowerCenter`: Bottom edge, centred.
- `LowerRight`: Bottom right corner.

# Funke.UI.HorizontalLayoutGroup
> Arranges child rects in a row.

The group rewrites the anchors, pivot and position of its direct, enabled children every frame, so do not position them yourself. To give all children equal widths that fill the row, turn on both [[HorizontalLayoutGroup.ControlChildWidth]] and [[HorizontalLayoutGroup.ChildForceExpandWidth]].

```csharp Tighten a toolbar on narrow screens
using Funke;
using Funke.UI;

public class Toolbar : EntityScript
{
    private HorizontalLayoutGroup? m_Row;
    private RectTransform? m_Rect;

    public override void OnStart()
    {
        m_Row = GetComponent<HorizontalLayoutGroup>();
        m_Rect = GetComponent<RectTransform>();
    }

    public override void OnUpdate()
    {
        var row = m_Row;
        var rect = m_Rect;
        if (row == null || rect == null) return;

        bool narrow = rect.Size.X < 900f;
        row.Spacing = narrow ? 8f : 30f;
        row.PaddingLeft = row.PaddingRight = narrow ? 12f : 40f;
        row.ControlChildWidth = true;
        row.ChildForceExpandWidth = true;
    }
}
```

## Members
- `PaddingLeft`: Inset from the left edge in UI units. Default 0.
- `PaddingRight`: Inset from the right edge.
- `PaddingTop`: Inset from the top edge.
- `PaddingBottom`: Inset from the bottom edge.
- `Spacing`: Gap between children in UI units.
- `ChildAlignment`: Where the whole row sits. Default middle left.
- `ReverseArrangement`: Whether the last child comes first.
- `ControlChildWidth`: Whether the group may write child widths; fills the row only together with force expand. Default false.
- `ControlChildHeight`: Whether children get the full inner height. Default false.
- `UseChildScaleWidth`: Whether a child's scale counts towards the space it takes horizontally.
- `UseChildScaleHeight`: Whether a child's scale counts towards its height.
- `ChildForceExpandWidth`: Whether children share the row equally; only acts with width control. Default true.
- `ChildForceExpandHeight`: Whether children expand vertically when height is controlled. Default true.

# Funke.UI.VerticalLayoutGroup
> Arranges child rects in a column, top to bottom.

The group rewrites the anchors, pivot and position of its direct, enabled children every frame. For a list of fixed-size rows leave the control flags off. Add a [[ContentSizeFitter]] to let the parent grow with the rows.

```csharp Add rows to a menu column
using Funke;
using Funke.UI;

public class SaveSlotList : EntityScript
{
    public Entity? SlotPrefab;
    public int SlotCount = 3;

    public override void OnStart()
    {
        var column = GetComponent<VerticalLayoutGroup>();
        if (column == null || SlotPrefab == null) return;

        column.Spacing = 16f;
        column.ChildAlignment = UIAlignment.UpperCenter;

        for (int i = 0; i < SlotCount; i++) Instantiate(SlotPrefab, Entity);
    }
}
```

## Members
- `PaddingLeft`: Inset from the left edge in UI units. Default 0.
- `PaddingRight`: Inset from the right edge.
- `PaddingTop`: Inset from the top edge.
- `PaddingBottom`: Inset from the bottom edge.
- `Spacing`: Gap between children in UI units.
- `ChildAlignment`: Where the whole column sits. Default upper left.
- `ReverseArrangement`: Whether the last child comes first.
- `ControlChildWidth`: Whether children get the full inner width. Default false.
- `ControlChildHeight`: Whether the group may write child heights; fills the column only together with force expand. Default false.
- `UseChildScaleWidth`: Whether a child's scale counts towards its width.
- `UseChildScaleHeight`: Whether a child's scale counts towards the space it takes vertically.
- `ChildForceExpandWidth`: Whether children expand horizontally when width is controlled. Default true.
- `ChildForceExpandHeight`: Whether children share the column equally; only acts with height control. Default true.

# Funke.UI.GridLayoutStartCorner
> Corner of the grid where the first child goes.

## Members
- `UpperLeft`: Fill rightwards and downwards.
- `UpperRight`: Fill leftwards and downwards.
- `LowerLeft`: Fill rightwards and upwards.
- `LowerRight`: Fill leftwards and upwards.

# Funke.UI.GridLayoutStartAxis
> Direction the grid fills before it wraps.

## Members
- `Horizontal`: Fill a row, then start the next row.
- `Vertical`: Fill a column, then start the next column.

# Funke.UI.GridLayoutConstraint
> How the number of columns and rows is decided.

## Members
- `Flexible`: As many cells as fit the rect.
- `FixedColumnCount`: Exactly the constraint count of columns.
- `FixedRowCount`: Exactly the constraint count of rows.

# Funke.UI.GridLayoutGroup
> Arranges child rects in a grid of equal cells.

Every child is resized to [[GridLayoutGroup.CellSize]] and placed in order. The alignment positions the block of occupied cells, so a single item in a two-column grid is centred when the alignment is centred.

```csharp Lay out an inventory with a column count that fits the screen
using Funke;
using Funke.UI;

public class InventoryGrid : EntityScript
{
    public Entity? SlotPrefab;

    public override void OnStart()
    {
        var grid = GetComponent<GridLayoutGroup>();
        var rect = GetComponent<RectTransform>();
        if (grid == null || rect == null || SlotPrefab == null) return;

        grid.CellSize = new Vector2(120f, 120f);
        grid.Spacing = new Vector2(12f, 12f);
        grid.Constraint = GridLayoutConstraint.FixedColumnCount;
        grid.ConstraintCount = rect.SizeDelta.X >= 800f ? 6 : 4;

        for (int i = 0; i < 24; i++) Instantiate(SlotPrefab, Entity);
    }
}
```

## Members
- `PaddingLeft`: Inset from the left edge in UI units.
- `PaddingRight`: Inset from the right edge.
- `PaddingTop`: Inset from the top edge.
- `PaddingBottom`: Inset from the bottom edge.
- `CellSize`: Width and height of every cell in UI units. Default 100 by 100.
- `Spacing`: Horizontal and vertical gap between cells.
- `StartCorner`: Corner that holds the first child.
- `StartAxis`: Whether rows or columns are filled first.
- `ChildAlignment`: Where the occupied block sits. Default upper left.
- `Constraint`: How columns and rows are counted.
- `ConstraintCount`: Number of columns or rows for the fixed modes; at least 1 is used.
- `Reverse`: Whether children are placed in reverse order.

# Funke.UI.ContentSizeFitter
> Sizes a rect to fit its children.

It sets the width, the height or both from the bounds of the enabled children plus padding. Nested fitters are resolved from the inside out. Typical uses are scroll content and chips that wrap their label. Without enabled children the size is left as it is.

```csharp Give a chip extra room around its label
using Funke;
using Funke.UI;

public class PriceChip : EntityScript
{
    public TextRenderer? Label;

    public override void OnStart()
    {
        var fitter = GetComponent<ContentSizeFitter>();
        if (fitter == null) return;

        fitter.HorizontalFit = true;
        fitter.PaddingLeft = fitter.PaddingRight = 24f;

        // The label child has auto size on, so it follows the text.
        if (Label != null) Label.Text = "1 250 coins";
    }
}
```

## Members
- `HorizontalFit`: Whether the width is set from the children.
- `VerticalFit`: Whether the height is set from the children.
- `PaddingLeft`: Extra width added on the left, UI units.
- `PaddingRight`: Extra width added on the right.
- `PaddingTop`: Extra height added at the top.
- `PaddingBottom`: Extra height added at the bottom.

# Funke.UI.WidthConstraint
> Limits the width of a rect to a range.

The limits apply to the rect's `sizeX` after any [[ContentSizeFitter]] ran. A typical use is a wrapped paragraph that should not grow wider than a comfortable line.

```csharp Cap a tooltip so long text wraps
using Funke;
using Funke.UI;

public class TooltipWidth : EntityScript
{
    public override void OnStart()
    {
        var limit = GetComponent<WidthConstraint>();
        if (limit == null) return;
        limit.MinWidth = 200f;
        limit.MaxWidth = 600f;
    }
}
```

## Members
- `MinWidth`: Smallest width in UI units; negative turns the limit off. Default -1.
- `MaxWidth`: Largest width in UI units; negative turns the limit off. Default -1.

# Funke.UI.LocalizedText
>+ Keeps a text in the language the player chose.

Put it next to a `TextRenderer` for any text that must follow the selected language; scripts then do not need to re-read strings when the player switches. See [[Localization]].

```csharp Point a status label at another translation
using Funke;
using Funke.UI;

public class StatusLabel : EntityScript
{
    public LocalizedText? Status;

    public override void OnUpdate()
    {
        if (Status == null) return;
        if (Input.GetKeyDown(KeyCode.Space)) Status.Key = "status.paused";
        if (Input.GetKeyUp(KeyCode.Space)) Status.Key = "status.running";
    }
}
```

# Funke.UI.UIPointer
>+ Tells you which UI element the pointer is over.

Use it to skip world input while the pointer is over the UI. Only entities with an enabled [[Interactable]] count, so plain images and text are not reported.

```csharp Do not shoot when the player clicks the HUD
using Funke;
using Funke.UI;

public class Shooter : EntityScript
{
    public Entity? BulletPrefab;

    public override void OnUpdate()
    {
        if (!Input.GetMouseButtonDown(MouseButton.Left)) return;
        if (UIPointer.HoveredEntity != null) return;
        if (BulletPrefab != null) Instantiate(BulletPrefab);
    }
}
```

# Funke.Editor.EditorGUI
>+ Buttons, fields, sliders and other controls for editor windows written in C#.

Call these only inside [[EditorWindow.OnGUI]]. The pattern is immediate mode: pass the current value in and store the value that comes back. A changed value arrives on a following redraw.

```csharp A tuning window with a slider and toggles
using Funke;
using Funke.Editor;

[EditorWindow("Wave Tuning", Menu = "Game/Wave Tuning")]
public class WaveTuningWindow : EditorWindow
{
    private float m_SpawnRate = 2f;
    private bool m_Boss;
    private int m_Wave;

    public override void OnGUI()
    {
        EditorGUI.Heading("Spawning");
        m_SpawnRate = EditorGUI.Slider("Enemies per second", m_SpawnRate, 0.5f, 10f);
        m_Boss = EditorGUI.Toggle("Spawn boss", m_Boss);
        m_Wave = EditorGUI.Popup("Wave", m_Wave, new[] { "First", "Second", "Final" });

        EditorGUI.Separator();
        EditorGUI.BeginDisabled(!EditorGUI.IsPlaying);
        if (EditorGUI.Button("Start wave")) Log.Info($"Wave {m_Wave + 1} at {m_SpawnRate}/s, boss {m_Boss}");
        EditorGUI.EndDisabled();
    }
}
```

## Members
- `Label`: Shows one line of text.
- `Button`: Returns true when clicked. The current editor sizes buttons itself and ignores `width` and `height`.
- `Toggle`: Shows a checkbox with the value and returns the new state.
- `Selectable`: A list row, highlighted when `selected`; returns true when clicked.
- `EndDisabled`: Ends the block opened by `BeginDisabled`.
- `Slider`: Shows a slider and returns the new value. The current editor ignores `format`.
- `VerticalSlider`: Returns the new value. The current editor draws it as a horizontal slider.
- `Separator`: Draws a horizontal line.
- `BeginGroup`: Marks the start of a group. It currently has no visible effect.
- `EndGroup`: Ends the group opened by `BeginGroup`.
- `Unindent`: Removes one level of indentation.
- `PopID`: Removes the last ID scope added with `PushID`.

# Funke.Editor.EditorWindow
>+ Base class for your own editor windows and tools.

A window keeps its fields while it is open, so store tool state in them. Static fields of your game can be read and written directly, which makes windows handy for debugging while the game plays. Scripts are rebuilt after code changes and `OnOpen` runs again.

```csharp A window that shows and resets a counter
using Funke;
using Funke.Editor;

public static class Stats
{
    public static int Deaths;
}

[EditorWindow("Run Stats", Width = 320, Height = 160)]
public class RunStatsWindow : EditorWindow
{
    private int m_Opened;

    public override void OnOpen() => m_Opened++;

    public override void OnGUI()
    {
        EditorGUI.Label($"Deaths: {Stats.Deaths}");
        EditorGUI.HintLabel($"Window opened {m_Opened} times");
        if (EditorGUI.Button("Reset")) Stats.Deaths = 0;
    }

    public override void OnClose() => Log.Info("Stats window closed");
}
```

# Funke.Editor.EditorWindowAttribute
>+ Gives an [[EditorWindow]] its title and its place in the editor's Tools menu.

## Members
- `Title`: Window title and default menu entry, given to the constructor.
- `Height`: Height in pixels on first open; 0 uses the editor's default.

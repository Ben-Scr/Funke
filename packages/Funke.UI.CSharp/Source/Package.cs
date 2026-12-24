using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace Funke.UI.Widgets;

/// <summary>Segmented and Tabs take newline-separated choices like Dropdown; their value is the selected index.</summary>
public enum Kind : uint
{
    Stack, Row, Column, Scroll, Box, Text, Image, Button, Toggle, Slider, Progress, Spacer, RichText, TextField, Wrap, Grid, Dropdown,
    Checkbox, Radio, Segmented, Tabs, Spinner,
    /// <summary>Underlined text in the theme's Link color that emits Click; open the page with Application.OpenUrl.</summary>
    Link,
    /// <summary>Children share the space by Weight with draggable dividers; side by side with Options.Horizontal,
    /// otherwise stacked. Dragging emits Change (Value is the divider index); read the sizes with GetSplitShares.</summary>
    Split,
    /// <summary>A stroke along the widget's diagonal: top left to bottom right, or with Value 1 bottom left to top right;
    /// sizes may be fractions of a pixel, so 0.01 draws it straight (zero would fill). BorderWidth is its thickness (2) and Background its color; the ends are
    /// round, or square with a negative Radius.</summary>
    Line,
    /// <summary>A vector shape from SVG path data in the widget's text (M L H V C S Q T A Z). Coordinates are canvas units
    /// from the widget's top left; Fit Contain or Cover scales the shape's bounds into the widget (moves count, so
    /// "M0 0M24 24" frames a 24-unit icon). Background fills it (BackgroundEnd and GradientAngle make a gradient),
    /// BorderWidth strokes it in BorderColor (zero takes the text color); Gap dashes the stroke, shifted by Value
    /// (0 to 1 is one dash period). A size of -1 takes the shape's extent; shadows follow the shape. See PathData.</summary>
    Path
}
/// <summary>Style bits of boxes and paths (text widgets read FontStyle): a radial instead of a linear gradient, and the
/// even-odd fill rule for paths (holes from inner contours wound either way).</summary>
[Flags]
public enum ShapeStyle : uint { None = 0, RadialGradient = 4, EvenOdd = 8,
    /// <summary>Paths: the fill turns around the center of the shape's bounds, from Background at GradientAngle clockwise to
    /// BackgroundEnd over Slice degrees (zero is a full turn). Moves count toward the bounds, so they can set the center.</summary>
    ConicGradient = 16,
    /// <summary>The shadow (ShadowColor, ShadowBlur, ShadowX/Y) falls inside the shape, as if it were pressed in.</summary>
    InnerShadow = 32,
    /// <summary>Blend modes for the widget's own fill, image, shape or text with what is behind it: add and screen
    /// brighten, multiply darkens, darken and lighten keep the darker or lighter color.</summary>
    BlendAdd = 64, BlendMultiply = 128, BlendScreen = 192, BlendDarken = 256, BlendLighten = 320 }
[Flags]
public enum Options : uint
{
    None = 0, Disabled = 1, SafeArea = 2, BlockPointer = 4, Hidden = 8, ReadOnly = 16, Multiline = 32, Horizontal = 64,
    Draggable = 128, DropTarget = 256, ExcludeSemantics = 512,
    /// <summary>This widget and its descendants fade in when added, fade out when removed and slide when a submission moves them.</summary>
    Animated = 1024,
    /// <summary>A text field shows bullets and refuses to copy its text.</summary>
    Password = 2048,
    /// <summary>Any widget becomes touchable and reports pointer, long-press, swipe and pinch events.</summary>
    PointerEvents = 4096,
    /// <summary>Children are clipped to this widget's rounded corners.</summary>
    ClipChildren = 8192,
    /// <summary>Highlighted as the chosen item of a list; screen readers report it as selected.</summary>
    Selected = 16384,
    /// <summary>Dims everything behind it and takes all input; a tap outside or Escape emits Cancel on it.</summary>
    Modal = 32768,
    /// <summary>Like Modal without dimming: a tap outside emits Cancel on it.</summary>
    Popover = 65536,
    /// <summary>This widget and its descendants lay out right to left.</summary>
    RightToLeft = 131072,
    /// <summary>A control that draws only its focus ring and takes no pointer input; focus, arrow keys and screen readers
    /// still drive its value. Custom controls put one under their own drawing and handle the pointer themselves.</summary>
    Headless = 262144,
    /// <summary>A multiline text field whose characters carry their own style (bold, italic, underline, strikethrough,
    /// color, highlight), set with <see cref="WidgetCanvas.Format"/> and Ctrl+B, I and U. Its text is markup: &lt;b&gt;,
    /// &lt;i&gt;, &lt;u&gt;, &lt;s&gt;, &lt;color=#rrggbb&gt;, &lt;mark=#rrggbb&gt;, &lt;size=N&gt;, &lt;h1&gt; to &lt;h3&gt;,
    /// &lt;link=url&gt;, &lt;img=uuid w=N h=N&gt; and &lt;li&gt; (a numbered paragraph), with &amp;lt; &amp;gt; &amp;amp;
    /// for the literal characters. Kind.RichText labels read the same markup. Needs Multiline. RichTextEditor adds a
    /// toolbar.</summary>
    RichEditing = 524288,
    /// <summary>Takes files dragged from the OS: FileDragEnter and FileDragLeave while they hover, FilesDropped when they
    /// land. The innermost such widget under the point wins; Disabled and ReadOnly refuse files. FileDropZone wraps it.</summary>
    AcceptFiles = 1048576,
    /// <summary>Folds open and closed: added under a parent that was already shown, the widget grows from zero height to
    /// its content's; given Hidden, it shrinks to zero and then hides. Its children keep their full layout and are cut at
    /// its edge, and the widgets after it move with it. Takes min(Transition, 0.2 s) with ease-out; Transition 0 snaps.
    /// Give it a content height (-1).</summary>
    Fold = 2097152,
    /// <summary>A Scroll widget without its scrollbar, for views that draw their own.</summary>
    NoScrollbar = 4194304
}
/// <summary>Formatting of a RichEditing field: Bold to Strike toggle, Color and Highlight set a color (zero removes
/// it), Bullets toggles "• " and Numbers a counted "1. " in front of the selected paragraphs, Clear removes the
/// character styles. Heading makes the selected paragraphs a heading of level 1 to 3 (0 is body text); Size sets the
/// text size in canvas units (0 is the field's).</summary>
public enum FormatAction : uint { Bold, Italic, Underline, Strike, Color, Highlight, Bullets, Clear, Numbers, Heading, Size }
[Flags]
public enum TextStyles : uint { None = 0, Bold = 1, Italic = 2, Underline = 4, Strike = 8 }
/// <summary>What the selection of a RichEditing field shares: styles every character has, a color, highlight, size
/// and link when all have the same (else zero), whether every selected paragraph is a bullet or numbered, and the
/// heading level they all have (else zero). Link is 1-based: read its target with
/// <see cref="WidgetCanvas.TryGetLink"/>(field, Link - 1).</summary>
[StructLayout(LayoutKind.Sequential)]
public struct TextFormat
{
    public TextStyles Styles;
    public uint Color, Highlight;
    private uint bullets, numbers;
    public uint Heading, Link;
    public float Size;
    public readonly bool Bullets => bullets != 0;
    public readonly bool Numbers => numbers != 0;
}
public enum EventType : uint
{
    Click, Change, Scroll, Focus, Blur, Cancel, Edited, Submitted, AnimationEnd,
    Opened, Closed, DragStart, DragEnter, DragLeave, Drop, DragEnd, DragCancel,
    /// <summary>Pointer events of PointerEvents widgets: X and Y in canvas units, Related the finger (0 for the mouse).</summary>
    PointerDown, PointerMove, PointerUp,
    /// <summary>Held 0.5 seconds without moving.</summary>
    LongPress,
    /// <summary>Released while moving fast: Value is the speed, X and Y the velocity in canvas units per second.</summary>
    Swipe,
    /// <summary>Two fingers on the widget: Value is the distance ratio since the second finger landed, X and Y the midpoint.</summary>
    Pinch,
    /// <summary>Right-click on any widget: X and Y are the pointer in canvas units.</summary>
    ContextMenu,
    /// <summary>A choice of a menu opened with OpenMenu: Value is its index. The owner gets Closed afterwards.</summary>
    Select,
    /// <summary>Files from the OS on an AcceptFiles widget: dragged over it, dragged away (or the drag ended elsewhere),
    /// and dropped on it with Value the number of files (<see cref="WidgetCanvas.DroppedFiles"/> has the paths).
    /// X and Y are canvas units.</summary>
    FileDragEnter, FileDragLeave, FilesDropped,
    /// <summary>A link of a rich text was clicked (Ctrl+click while editing): Value is its index for
    /// <see cref="WidgetCanvas.TryGetLink"/>.</summary>
    Link
}
public enum TextAlign : uint { Auto, Left, Center, Right }
/// <summary>Clip cuts text at the edge, Ellipsis ends it with "…", Wrap breaks it into lines.</summary>
public enum TextOverflow : uint { Clip, Ellipsis, Wrap }
[Flags]
public enum FontStyle : uint { None = 0, Bold = 1, Italic = 2 }
/// <summary>Contain fits the whole image inside, Cover fills the widget and crops.</summary>
public enum ImageFit : uint { Stretch, Contain, Cover }
/// <summary>The on-screen keyboard a text field asks for; desktops ignore it.</summary>
public enum InputType : uint { Text, Number, Decimal, Email, Url, Phone }
/// <summary>What a screen-reader node is. Link is a link inside a rich text, a child node of its RichText or rich field.</summary>
public enum Role : uint { Group, Label, Image, Button, Toggle, Slider, Progress, TextField, Scroll, Grid, Dropdown, Link }
[Flags]
public enum SemanticState : uint
{
    None = 0, Disabled = 1, Focused = 2, ReadOnly = 4, Checked = 8, Expanded = 16, Multiline = 32,
    Draggable = 64, DropTarget = 128, Offscreen = 256, Selected = 512
}
[Flags]
public enum SemanticAction : uint
{
    None = 0, Focus = 1, Activate = 2, Increment = 4, Decrement = 8, Reveal = 16, PickUp = 32, Drop = 64, Cancel = 128
}
public enum EditAction : uint
{
    Insert, Backspace, Delete, Left, Right, Home, End, SelectAll, Submit, NewLine, Up, Down, DocumentStart, DocumentEnd,
    WordLeft, WordRight, DeleteWordLeft, DeleteWordRight, Undo, Redo
}
public enum Contact : uint { Begin, Move, End, Cancel }
public enum Curve : uint { Linear, Smooth, EaseIn, EaseOut, BackOut }

/// <summary>Rotation is in degrees, clockwise around the widget's center; it does not change layout.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct WidgetPose()
{
    public float X, Y, Scale = 1, Opacity = 1, Rotation;
}

/// <summary>The pose values an animation track drives. None means all of them.</summary>
[Flags]
public enum AnimationChannels : uint { None = 0, X = 1, Y = 2, Scale = 4, Opacity = 8, Rotation = 16, All = 31 }

[StructLayout(LayoutKind.Sequential)]
public struct WidgetAnimation()
{
    public WidgetPose To = new();
    public float Duration = .25f, Delay;
    public Curve Easing = Curve.Smooth;
    public uint Cycles = 1;
    private uint alternate;
    public bool Alternate { readonly get => alternate != 0; set => alternate = value ? 1u : 0u; }
    /// <summary>Channels this track animates; a new track replaces earlier ones only on shared channels.</summary>
    public AnimationChannels Channels;
}
[Flags]
public enum PreviewInput : uint
{
    None = 0, Down = 1, Held = 2, Up = 4, Next = 8, Previous = 16, Left = 32, Right = 64,
    Activate = 128, Cancel = 256, Disabled = 512, Extend = 1024, Secondary = 2048, Command = 4096
}

/// <summary>Names for the special values of <see cref="Widget.Width"/> and <see cref="Widget.Height"/>; positive
/// values are canvas units.</summary>
public static class Size
{
    /// <summary>Fills the parent, or shares a row's or column's free space by Weight. The default.</summary>
    public const float Fill = 0;
    /// <summary>As large as the content.</summary>
    public const float Fit = -1;
}

[StructLayout(LayoutKind.Sequential)]
public struct Widget(ulong id, Kind type, ulong parent = 0)
{
    public ulong Id = id, Parent = parent, Texture;
    public Kind Type = type;
    public Options Options;
    public float Width, Height, X, Y, AlignX, AlignY, Padding, Gap, Weight = 1;
    public float Value, FontSize, Duration;
    public uint Background, Foreground, Accent;
    internal uint TextOffset, TextLength;
    public ulong Material;
    public uint Columns = 2;
    public float RowHeight;
    public uint DragGroup;
    internal uint NameOffset, NameLength;
    /// <summary>Corner radius and border width. Positive sets the value, zero takes the theme's on controls
    /// (buttons, toggles, sliders, progress bars, text fields, dropdowns) and none elsewhere, negative forces none.</summary>
    public float Radius, BorderWidth;
    /// <summary>Zero takes the theme's border color.</summary>
    public uint BorderColor;
    /// <summary>Nonzero makes the background a gradient from Background to BackgroundEnd; degrees, 0 left to right, 90 top to bottom.</summary>
    public uint BackgroundEnd;
    public float GradientAngle;
    /// <summary>A soft shadow behind the widget's shape; zero color draws none.</summary>
    public uint ShadowColor;
    public float ShadowBlur, ShadowX, ShadowY;
    /// <summary>Images: texture pixels kept unstretched at each edge (9-slice). Fit applies without Slice.</summary>
    public float Slice;
    public ImageFit Fit;
    /// <summary>Font asset UUID; zero is the engine default.</summary>
    public ulong Font;
    public TextAlign Align;
    public TextOverflow Overflow;
    public FontStyle Style;
    /// <summary>Text fields: keyboard type and a limit in characters (zero is none). The placeholder is WidgetTree.Add's hint.</summary>
    public InputType Input;
    public uint MaxLength;
    internal uint HintOffset, HintLength;
    /// <summary>Size limits and aspect ratio (width / height); zero is none. Percent sizes are of the parent's inner size.</summary>
    public float MinWidth, MaxWidth, MinHeight, MaxHeight, Aspect, WidthPercent, HeightPercent;
    /// <summary>Siblings with a higher ZIndex paint and take input in front.</summary>
    public int ZIndex;
    /// <summary>Text fields: caret color (0 is the text color) and seconds per blink cycle (0 is one second,
    /// negative keeps the caret steady).</summary>
    public uint CaretColor;
    public float CaretBlink;
    /// <summary>Glass: what is drawn behind the widget's rounded box shows through blurred by BackdropBlur canvas
    /// units, and Refraction bends it near the edges like a lens, by up to that many units. Background tints the glass;
    /// glass siblings that touch melt into one shape. Hosts that cannot read the frame draw only the tint. Controls are glass
    /// all through (tracks, fills, knobs, boxes), their parts stacked; a held knob or sliding pill stretches into a lens.</summary>
    public float BackdropBlur, Refraction;
    /// <summary>Corners of their own, clockwise from the top left: zero takes Radius, positive sets it, negative keeps it
    /// square. Backgrounds, borders, shadows, glass, images and ClipChildren follow them.</summary>
    public float RadiusTopLeft, RadiusTopRight, RadiusBottomRight, RadiusBottomLeft;
    /// <summary>Gradient outlines and text: BorderColor runs to BorderColorEnd and Foreground to ForegroundEnd, along
    /// GradientAngle (or radially or conically by the shape bits). Zero is one color.</summary>
    public uint BorderColorEnd, ForegroundEnd;
    /// <summary>Dashes of this length (and gaps as long) in the border; zero is solid.</summary>
    public float BorderDash;
    /// <summary>Filters on the widget and its children as drawn: blur in canvas units; Grayscale, Sepia and Invert from
    /// 0 to 1; Brightness, Contrast and Saturation add to a factor of 1 (-1 removes, 1 doubles); HueRotate in degrees.
    /// They apply within the widget's rounded box to everything drawn there.</summary>
    public float FilterBlur, Grayscale, Sepia, Invert, Brightness, Contrast, Saturation, HueRotate;
    /// <summary>A light running around the border, for work in progress: turns per second (negative runs the other
    /// way). Its head is BorderColorEnd (the accent when zero) with a fading tail and a soft glow; BorderWidth is its
    /// thickness (2 when zero). It follows the corners at an even speed.</summary>
    public float BorderSweep;
    /// <summary>An outline around the letters, this many canvas units wide on every side (at most 256), drawn behind the
    /// text and past the widget's box where needed. It takes no room in the layout.</summary>
    public float TextOutline;
    public uint TextOutlineColor;
    /// <summary>Style as shape bits (radial gradient, even-odd fill) for boxes and paths.</summary>
    public ShapeStyle Shape { readonly get => (ShapeStyle)Style; set => Style = (FontStyle)value; }
}

[StructLayout(LayoutKind.Sequential)]
public struct Theme()
{
    public uint Surface = 0x263244ff, Foreground = 0xf3f6faff, Accent = 0x45c8aeff;
    public uint Hover = 0x405370ff, Pressed = 0x18202dff, Focus = 0xffce65ff;
    public float FontSize = 18;
    /// <summary>Corner radius and border width for controls whose own values are zero.</summary>
    public float Radius = 0, BorderWidth = 0;
    public uint Border = 0x5a6b88ff;
    /// <summary>Seconds for enter, exit and move transitions of Animated widgets; 0 turns them and hover fades off.</summary>
    public float Transition = .22f;
    /// <summary>The dimming behind Modal widgets.</summary>
    public uint Scrim = 0x0000008c;
    /// <summary>Text of Link widgets without a Foreground of their own.</summary>
    public uint Link = 0x6cb4ffff;
    /// <summary>The scrollbar thumb of Scroll widgets, and while the mouse is over it or drags it; zero takes the
    /// Foreground color, faint.</summary>
    public uint Scrollbar = 0, ScrollbarHover = 0;
    /// <summary>Scrollbar thickness in canvas units (zero is 6); hovered it grows by 3.</summary>
    public float ScrollbarWidth = 6;
}

/// <summary>Project follows the project's UI reference resolution, Display the monitor's content scale.
/// Factor multiplies the result. Fixed with factor 1 lays out in window pixels.</summary>
public enum ScaleMode : uint { Project, Display, Fixed }

[StructLayout(LayoutKind.Sequential)]
public struct CanvasScaling()
{
    public ScaleMode Mode = ScaleMode.Project;
    public float Factor = 1;

    public CanvasScaling(ScaleMode mode, float factor = 1) : this()
    {
        Mode = mode;
        Factor = factor;
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct WidgetEvent
{
    public ulong Id;
    public EventType Type;
    public float Value;
    /// <summary><see cref="Value"/> as the chosen index of a Segmented, Tabs or Dropdown Change.</summary>
    public readonly int Index => (int)MathF.Round(Value);
    public ulong Related;
    /// <summary>Pointer position, or Swipe velocity, in canvas units.</summary>
    public float X, Y;
}

[StructLayout(LayoutKind.Sequential)]
public struct DragState
{
    public ulong Source, Target;
    public float X, Y;
    public readonly bool Active => Source != 0;
}

[StructLayout(LayoutKind.Sequential)]
public struct DropdownState
{
    public int Count, Selected, Highlighted;
    public readonly bool Open => Highlighted >= 0;
}

public readonly record struct Composition(string Text, int Start, int Length);
public enum ScreenReaderAdapter : uint { None, WindowsMSAA, Android, VoiceOver }
/// <summary>Surrounding text including preedit. Selection and marked ranges use UTF-8 byte offsets.</summary>
public readonly record struct KeyboardState(string Text, int Anchor, int Caret, int MarkStart = -1, int MarkEnd = -1);

[StructLayout(LayoutKind.Sequential)]
public struct SemanticNode
{
    public ulong Id, Parent;
    public WidgetRect Bounds;
    public Role Type;
    public SemanticState State;
    public SemanticAction Actions;
    public float Value;
    internal int Offset, NameLength, TextLength;
}

public sealed class SemanticTree
{
    internal SemanticNode[] Records = [];
    internal byte[] Labels = [];
    public int Count { get; internal set; }
    public ReadOnlySpan<SemanticNode> Nodes => Records.AsSpan(0, Count);

    public ReadOnlySpan<byte> NameUtf8(int index)
    {
        ref readonly var node = ref Nodes[index];
        return Labels.AsSpan(node.Offset, node.NameLength);
    }

    public ReadOnlySpan<byte> TextUtf8(int index)
    {
        ref readonly var node = ref Nodes[index];
        return Labels.AsSpan(node.Offset + node.NameLength, node.TextLength);
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct WidgetRect
{
    public float X, Y, Width, Height;
    public readonly bool Contains(float x, float y) => x >= X && y >= Y && x < X + Width && y < Y + Height;
}

// Offsets use UTF-8 bytes, matching TextMeasure and CaretStep.
[StructLayout(LayoutKind.Sequential)]
public struct TextSelection
{
    public int Anchor, Caret;
    private uint canUndo, canRedo;
    public readonly bool CanUndo => canUndo != 0;
    public readonly bool CanRedo => canRedo != 0;
}

[StructLayout(LayoutKind.Sequential)]
public struct ScrollMetrics
{
    public float Offset, Limit, Viewport;
    private uint horizontal;
    public readonly bool Horizontal => horizontal != 0;
}

[StructLayout(LayoutKind.Sequential)]
public struct UiStats { public ulong Layouts, Paints, Patches, DroppedEvents; }

[StructLayout(LayoutKind.Sequential)]
public readonly struct ValueChange(ulong id, float value, bool scroll = false)
{
    public readonly ulong Id = id;
    public readonly float Value = value;
    internal readonly uint Scroll = scroll ? 1u : 0u;
}

[StructLayout(LayoutKind.Sequential)]
public struct ListRange { public uint First, End; public float ContentHeight; }

public sealed class WidgetTree
{
    private Widget[] widgets = new Widget[32];
    private byte[] labels = new byte[256];
    private int bytes;
    public int Count { get; private set; }
    public ReadOnlySpan<Widget> Nodes => widgets.AsSpan(0, Count);
    public ReadOnlySpan<byte> Labels => labels.AsSpan(0, bytes);

    public ReadOnlySpan<byte> TextUtf8(int index)
    {
        ref readonly var widget = ref Nodes[index];
        return Labels.Slice((int)widget.TextOffset, (int)widget.TextLength);
    }

    public void Clear()
    {
        Count = bytes = 0;
#if DEBUG || FNK_DEBUG
        keys?.Clear();
#endif
    }

#if DEBUG || FNK_DEBUG
    // Debug builds note where a key was added twice, so the canvas's duplicate warning can name the code.
    private HashSet<ulong>? keys;
    private Dictionary<ulong, string>? sites;
    private void NoteKey(ulong id)
    {
        keys ??= [];
        if (keys.Add(id) || (sites?.ContainsKey(id) ?? false)) return;
        (sites ??= [])[id] = WidgetCanvas.CallSite(new System.Diagnostics.StackTrace(1, true)) ?? "";
    }
    internal string? DuplicateSite(ulong id) => sites != null && sites.TryGetValue(id, out var site) && site.Length > 0 ? site : null;
#else
    internal string? DuplicateSite(ulong id) => null;
#endif

    // A control's state over the widgets it added from `start`: disabled dims its first (root) widget, which the
    // canvas passes on to everything inside; read-only marks its native value controls so they refuse user changes.
    internal void ApplyState(int start, bool enabled, bool readOnly)
    {
        if (enabled && !readOnly) return;
        for (int i = start; i < Count; ++i)
        {
            ref var w = ref widgets[i];
            if (!enabled && i == start) w.Options |= Options.Disabled;
            if (readOnly && w.Type is Kind.TextField or Kind.Slider or Kind.Toggle or Kind.Checkbox or Kind.Radio or Kind.Segmented
                or Kind.Tabs or Kind.Dropdown) w.Options |= Options.ReadOnly;
        }
    }

    // Style classes of ready-made controls' parts, parallel to widgets; null for widgets nobody tagged.
    private string?[] parts = new string?[32];
    // Parts a control restyled with its own sheet: the controls around it leave them alone.
    private bool[] styled = new bool[32];

    /// <summary>The sheet ready-made controls restyle their parts with when they have no <c>Styles</c> of their own.
    /// It stays across <see cref="Clear"/>.</summary>
    public StyleSheet? Styles { get; set; }

    /// <summary>Tags the widget added last with space-separated style classes (such as "button.icon timeline.tool"),
    /// which a control's sheet writes over it, first to last. Pass constant strings: they are kept, not copied.</summary>
    public WidgetTree Part(string classes)
    {
        if (Count > 0) parts[Count - 1] = classes;
        return this;
    }

    /// <summary>The style classes <see cref="Part"/> gave widget <paramref name="index"/>, or null.</summary>
    public string? PartOf(int index) => (uint)index < (uint)Count ? parts[index] : null;

    // Restyles the tagged parts a control added from `start` with its sheet, or the tree's.
    internal void ApplyStyles(int start, StyleSheet? sheet)
    {
        bool own = sheet is not null;
        sheet ??= Styles;
        if (sheet is null) return;
        for (int i = start; i < Count; ++i)
        {
            if (parts[i] is not { } classes || styled[i]) continue;
            sheet.OverrideParts(ref widgets[i], classes);
            styled[i] = own;
        }
    }

    public ReadOnlySpan<byte> AccessibleNameUtf8(int index)
    {
        ref readonly var widget = ref Nodes[index];
        return Labels.Slice((int)widget.NameOffset, (int)widget.NameLength);
    }

    public static ListRange GetListRange(float viewportHeight, float offset, uint count, float height, uint overscan = 2)
    {
        if (Native.ListRange(viewportHeight, offset, count, height, overscan, out var range) == 0)
            throw new ArgumentException("Invalid virtual list geometry.");
        return range;
    }

    public WidgetTree VirtualList(Widget viewport, ulong content, ulong firstRow, uint count,
        float height, float offset, Action<WidgetTree, uint, Widget> build, uint overscan = 2)
    {
        bool horizontal = (viewport.Options & Options.Horizontal) != 0;
        if (viewport.Type != Kind.Scroll || viewport.Padding != 0 || firstRow == 0 || count > ulong.MaxValue - firstRow ||
            Native.ListRange(horizontal ? viewport.Width : viewport.Height, offset, count, height, overscan, out var range) == 0)
            throw new ArgumentException("Invalid virtual list geometry or keys.");
        Add(viewport);
        if (count == 0) return this;
        var stack = new Widget(content, Kind.Stack, viewport.Id);
        if (horizontal) stack.Width = range.ContentHeight;
        else stack.Height = range.ContentHeight;
        Add(stack);
        for (uint i = range.First; i < range.End; ++i)
        {
            var row = new Widget(firstRow + i, Kind.Box, content);
            if (horizontal) { row.Width = height; row.X = i * height; }
            else { row.Height = height; row.Y = i * height; }
            build(this, i, row);
        }
        return this;
    }

    /// <summary>Adds a modal dialog centered on the canvas: <paramref name="panel"/> with a title, a wrapped message and a
    /// row of buttons. The title, message and button row take the ids panel.Id + 1, + 2 and + 3. Handle Cancel on
    /// panel.Id (a tap outside or Escape) and Click on the buttons.</summary>
    public WidgetTree Dialog(Widget panel, string title, string message, params (ulong Id, string Label)[] buttons)
    {
        ArgumentNullException.ThrowIfNull(buttons);
        if (panel.Type != Kind.Column) panel.Type = Kind.Column;
        panel.Options |= Options.Modal;
        if (panel.Width == 0) panel.Width = 520;
        if (panel.Height == 0) panel.Height = -1;
        if (panel.AlignX == 0 && panel.X == 0) panel.AlignX = .5f;
        if (panel.AlignY == 0 && panel.Y == 0) panel.AlignY = .5f;
        if (panel.Padding == 0) panel.Padding = 28;
        if (panel.Gap == 0) panel.Gap = 18;
        if (panel.Background == 0) panel.Background = 0x1e2633ff;
        if (panel.Radius == 0) panel.Radius = 20;
        Add(panel);
        Add(new(panel.Id + 1, Kind.Text, panel.Id) { Height = -1, FontSize = 26, Overflow = TextOverflow.Wrap, Style = FontStyle.Bold }, title);
        Add(new(panel.Id + 2, Kind.Text, panel.Id) { Height = -1, Overflow = TextOverflow.Wrap }, message);
        Add(new(panel.Id + 3, Kind.Row, panel.Id) { Height = 52, Gap = 12 });
        foreach (var (id, label) in buttons) Add(new(id, Kind.Button, panel.Id + 3), label);
        return this;
    }

    /// <param name="hint">A text field's placeholder, shown while it is empty.</param>
    public WidgetTree Add(Widget widget, ReadOnlySpan<char> label = default, ReadOnlySpan<char> accessibleName = default,
        ReadOnlySpan<char> hint = default)
    {
        if (Count == widgets.Length) Array.Resize(ref widgets, checked(Count * 2));
        if (Count >= parts.Length)
        {
            Array.Resize(ref parts, widgets.Length);
            Array.Resize(ref styled, widgets.Length);
        }
        parts[Count] = null;
        styled[Count] = false;
#if DEBUG || FNK_DEBUG
        NoteKey(widget.Id);
#endif
        int length = Encoding.UTF8.GetByteCount(label), nameLength = Encoding.UTF8.GetByteCount(accessibleName);
        int end = checked(bytes + length + nameLength + Encoding.UTF8.GetByteCount(hint));
        if (end > labels.Length) Array.Resize(ref labels, Math.Max(end, checked(labels.Length * 2)));
        widget.TextOffset = (uint)bytes;
        widget.TextLength = (uint)Encoding.UTF8.GetBytes(label, labels.AsSpan(bytes));
        widget.NameOffset = (uint)(bytes + length);
        widget.NameLength = (uint)Encoding.UTF8.GetBytes(accessibleName, labels.AsSpan(bytes + length));
        widget.HintOffset = (uint)(bytes + length + nameLength);
        widget.HintLength = (uint)Encoding.UTF8.GetBytes(hint, labels.AsSpan(bytes + length + nameLength));
        widgets[Count++] = widget;
        bytes = end;
        return this;
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct WidgetInsets(float left, float top, float right, float bottom)
{
    public float Left = left, Top = top, Right = right, Bottom = bottom;
}

[StructLayout(LayoutKind.Sequential)]
public struct WidgetDraw
{
    public WidgetRect Bounds, Clip;
    public ulong Texture, Material;
    public uint Color;
    public float FontSize;
    internal int TextOffset, TextLength;
    internal uint Flags;
    /// <summary>Corner radius; Ring is the stroke width when the draw is an outline. Canvas units.</summary>
    public float Radius, Ring;
    /// <summary>Gradient end color and angle; a nonzero Blur marks a soft shadow.</summary>
    public uint ColorEnd;
    public float Angle, Blur, Slice;
    public ImageFit Fit;
    public ulong Font;
    public FontStyle Style;
    internal uint Right;
    /// <summary>Rounded clip of a ClipChildren ancestor; zero radius is none.</summary>
    public WidgetRect Mask;
    public float MaskRadius;
    /// <summary>Degrees clockwise around the bounds' center.</summary>
    public float Rotation;
    internal uint Rtl;
    /// <summary>Paths: the rectangle in path units that maps onto Bounds; Stroke and StrokeWidth outline the shape,
    /// dashed by Dash from DashOffset; on text they outline the letters. Glass: Backdrop blur and lens Refraction in canvas units, faded by Opacity.</summary>
    public WidgetRect View;
    public uint Stroke;
    public float StrokeWidth, Dash, DashOffset, Backdrop, Refraction, Opacity;
    /// <summary>0 normal, 1 add, 2 multiply, 3 screen.</summary>
    public uint Blend;
    /// <summary>An inner shadow's offset; see Inset.</summary>
    public float InsetX, InsetY;
    internal int StopsOffset, StopsLength;
    /// <summary>Corners of their own (top left, top right, bottom right, bottom left) when Cornered.</summary>
    public float CornerTopLeft, CornerTopRight, CornerBottomRight, CornerBottomLeft;
    /// <summary>A gradient outline's end color.</summary>
    public uint StrokeEnd;
    /// <summary>A filter draw's blur; its color matrix follows (4x5, RGBA rows with an offset column).</summary>
    public float FilterBlur;
    public ColorMatrix20 ColorMatrix;
    /// <summary>The widget that drew it.</summary>
    public ulong Owner;
    public readonly bool Inset => (Flags & 128) != 0;
    public readonly bool Cornered => (Flags & 256) != 0;
    public readonly bool Filter => (Flags & 512) != 0;
    /// <summary>Clipped by a path, image or custom-cornered ancestor.</summary>
    public readonly bool ShapeMasked => (Flags & 1024) != 0;
    public readonly bool Path => (Flags & 4) != 0;
    public readonly bool Radial => (Flags & 8) != 0;
    public readonly bool EvenOdd => (Flags & 16) != 0;
    /// <summary>Glass that melts into touching glass; parts of one glass control stack instead.</summary>
    public readonly bool Merge => (Flags & 32) != 0;
    /// <summary>A conic path fill: around the shape's center from Angle, over Slice degrees (zero is a full turn).</summary>
    public readonly bool Conic => (Flags & 64) != 0;
    public readonly bool RightToLeft => Rtl != 0;
    public readonly bool AlignRight => Right != 0;
    public readonly bool Rich => (Flags & 1) != 0;
    public readonly bool Left => (Flags & 2) != 0;
}

/// <summary>Twenty floats of a filter's color matrix.</summary>
[System.Runtime.CompilerServices.InlineArray(20)]
public struct ColorMatrix20 { private float element; }

public sealed class WidgetPaint
{
    internal WidgetDraw[] Records = [];
    internal byte[] Labels = [];
    public int Count { get; internal set; }
    public ReadOnlySpan<WidgetDraw> Commands => Records.AsSpan(0, Count);

    public ReadOnlySpan<byte> TextUtf8(int index)
    {
        ref readonly var record = ref Commands[index];
        return Labels.AsSpan(record.TextOffset, record.TextLength);
    }
    /// <summary>A draw's text: its label, or a path's data.</summary>
    public string Text(int index) => Encoding.UTF8.GetString(TextUtf8(index));
    /// <summary>A draw's extra gradient stops, as the widget's hint wrote them.</summary>
    public string Stops(int index)
    {
        ref readonly var record = ref Commands[index];
        return Encoding.UTF8.GetString(Labels.AsSpan(record.StopsOffset, record.StopsLength));
    }
}

public delegate float TextMeasure(ReadOnlySpan<byte> utf8, float fontSize, bool rich);
public delegate int CaretStep(ReadOnlySpan<byte> utf8, int byteOffset, bool forward);

public sealed unsafe partial class WidgetCanvas : IDisposable
{
    private ulong handle;
    [ThreadStatic] private static Dictionary<ulong, (TextMeasure? Width, CaretStep? Step)>? metrics;
    [ThreadStatic] private static bool inCallback;
    [ThreadStatic] private static Exception? callbackFailure;

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    private static float Measure(ulong id, byte* text, int length, float size, int rich)
    {
        try
        {
            inCallback = true;
            float result = metrics![id].Width!(new ReadOnlySpan<byte>(text, length), size, rich != 0);
            if (!float.IsFinite(result) || result < 0) throw new ArgumentOutOfRangeException(nameof(result));
            return result;
        }
        catch (Exception ex) { callbackFailure ??= ex; return 0; }
        finally { inCallback = false; }
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    private static int Step(ulong id, byte* text, int length, int offset, int forward)
    {
        try
        {
            inCallback = true;
            return metrics![id].Step!(new ReadOnlySpan<byte>(text, length), offset, forward != 0);
        }
        catch (Exception ex) { callbackFailure ??= ex; return -1; }
        finally { inCallback = false; }
    }

    public void SetMeasure(TextMeasure? measure, ulong revision, CaretStep? step = null)
    {
        Require(Native.SetMeasure(Handle, measure == null ? null : &Measure, step == null ? null : &Step, revision));
        if (measure == null && step == null) metrics?.Remove(handle);
        else (metrics ??= new())[handle] = (measure, step);
    }

    /// <summary>The width of one line of plain text in canvas units, in the canvas font or a <see cref="Widget.Font"/>.</summary>
    public float MeasureText(ReadOnlySpan<char> text, float fontSize, ulong font = 0)
    {
        int length = Encoding.UTF8.GetByteCount(text);
        Span<byte> data = length <= 512 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(text, data);
        float width;
        fixed (byte* bytes = data) Require(Native.MeasureText(Handle, bytes, length, fontSize, font, out width));
        return width;
    }

    private WidgetCanvas(int mode, ulong entity = 0, float width = 0, float height = 0)
    {
        try
        {
            handle = Native.Create(mode, entity, width, height, sizeof(Widget), sizeof(WidgetEvent), sizeof(Theme), sizeof(WidgetAnimation));
        }
        catch (DllNotFoundException error)
        {
            throw new InvalidOperationException("The Funke.UI native package is not loaded. Check the log's PackageHost lines: " +
                "the package may be missing from the build, skipped as built against another engine, or not resolved as a " +
                "dependency of Funke.UI.CSharp.", error);
        }
        if (handle == 0)
            throw new InvalidOperationException(CreateError() is { Length: > 0 } reason ? reason
                : "Check the script's scene, canvas root, mount ownership and package versions.");
        if (mode is 0 or 3) TrackScreen(this);
    }

    public static WidgetCanvas Mount() => new(0);
    public static WidgetCanvas CreatePreview() => new(1);
    public static WidgetCanvas MountWorld(Entity root, float width, float height) => MountWorld(root.ID, width, height);
    public static WidgetCanvas MountWorld(ulong root, float width, float height) => new(2, root, width, height);
    public static WidgetCanvas Authored(Entity owner) => Authored(owner.ID);
    public static WidgetCanvas Authored(ulong owner) => new(3, owner);

    public void Dispose()
    {
        if (handle == 0) return;
        Native.Destroy(Handle);
        metrics?.Remove(handle);
        handle = 0;
    }

    private ulong Handle => inCallback ? throw new InvalidOperationException("Text measurement callbacks cannot reenter the canvas.")
        : handle != 0 ? handle : throw new ObjectDisposedException(nameof(WidgetCanvas));

    private static int Check(int result)
    {
        if (callbackFailure is { } error)
        {
            callbackFailure = null;
            throw new InvalidOperationException("The preview text callback failed.", error);
        }
        if (result < 0) throw new InvalidOperationException("The UI scene was unloaded or a native operation failed.");
        return result;
    }

    private static void Require(int result)
    {
        if (Check(result) == 0) throw new ArgumentException("Invalid widget, parent, key, or value.");
    }

    public CanvasDraft Snapshot() => CanvasDraft.Read(Handle, 0);

    public void Submit(WidgetTree tree)
    {
        int result;
        fixed (Widget* nodes = tree.Nodes)
        fixed (byte* labels = tree.Labels)
            result = Native.Submit(Handle, nodes, tree.Count, labels, tree.Labels.Length);
        Require(result);
        // A key used twice: the later widget was left out; warn once per key.
        if (result == 2) ReportDuplicates(tree);
    }

    public void SetTheme(Theme theme) => Require(Native.Theme(Handle, &theme));
    public void SetValue(ulong id, float value) => Change(new ValueChange(id, value));
    public void SetScroll(ulong id, float offset) => Change(new ValueChange(id, offset, true));
    public bool TryGetScroll(ulong id, out ScrollMetrics metrics) =>
        Check(Native.GetScroll(Handle, id, out metrics, sizeof(ScrollMetrics))) != 0;
    public bool ScrollIntoView(ulong id) => Check(Native.ScrollIntoView(Handle, id)) != 0;

    private void Change(ValueChange change) => Require(Native.Change(Handle, &change, 1));

    public void Change(ReadOnlySpan<ValueChange> changes)
    {
        fixed (ValueChange* data = changes) Require(Native.Change(Handle, data, changes.Length));
    }

    public void SetText(ulong id, ReadOnlySpan<char> label)
    {
        int length = Encoding.UTF8.GetByteCount(label);
        Span<byte> data = length <= 512 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(label, data);
        fixed (byte* bytes = data) Require(Native.Text(Handle, id, bytes, length));
    }

    public string GetText(ulong id) => id == 0 ? throw new ArgumentOutOfRangeException(nameof(id)) : ReadText(id);
    public string Selection => ReadText(0);
    public bool TryGetSelection(out TextSelection range) =>
        Check(Native.GetSelection(Handle, out range, sizeof(TextSelection))) != 0;
    public bool SetSelection(int anchor, int caret) => Check(Native.SetSelection(Handle, anchor, caret)) != 0;
    /// <summary>Formats the selection of a RichEditing field and focuses it. A field without focus uses the selection it
    /// had when it lost it, so toolbar buttons can format it.</summary>
    public bool Format(ulong field, FormatAction action, uint value = 0) => Check(Native.Format(Handle, field, action, value)) != 0;
    public bool TryGetFormat(ulong field, out TextFormat format) =>
        Check(Native.GetFormat(Handle, field, out format, sizeof(TextFormat))) != 0;
    /// <summary>Links the selection of a RichEditing field to <paramref name="url"/>; empty removes the link (with no
    /// selection, the one around the caret). With no selection, a url goes in as linked text.</summary>
    public bool FormatLink(ulong field, string url)
    {
        ArgumentNullException.ThrowIfNull(url);
        int length = Encoding.UTF8.GetByteCount(url);
        Span<byte> data = length <= 512 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(url, data);
        fixed (byte* bytes = data) return Check(Native.FormatLink(Handle, field, bytes, length)) != 0;
    }
    /// <summary>Puts an image (a texture asset UUID, its size in canvas units) in place of the selection of a
    /// RichEditing field: one character on the text's baseline. Screen readers say <paramref name="alt"/> for it
    /// (markup <c>alt="..."</c>); an image without one is skipped.</summary>
    public bool InsertImage(ulong field, ulong texture, float width, float height, string alt = "")
    {
        ArgumentNullException.ThrowIfNull(alt);
        if (alt.Length == 0) return Check(Native.InsertImage(Handle, field, texture, width, height)) != 0;
        int length = Encoding.UTF8.GetByteCount(alt);
        Span<byte> data = length <= 512 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(alt, data);
        fixed (byte* bytes = data) return Check(Native.InsertImageAlt(Handle, field, texture, width, height, bytes, length)) != 0;
    }
    /// <summary>The target of link <paramref name="index"/> of a rich field or RichText label, as a Link event's Value.</summary>
    public bool TryGetLink(ulong id, int index, out string url)
    {
        url = "";
        if (index < 0) return false;
        Span<byte> data = stackalloc byte[512];
        int length;
        fixed (byte* bytes = data) length = Native.GetLink(Handle, id, (uint)index, bytes, data.Length);
        if (length == -2) return false;
        Check(length);
        if (length <= data.Length) { url = Encoding.UTF8.GetString(data[..length]); return true; }
        var buffer = new byte[length];
        fixed (byte* bytes = buffer) length = Check(Native.GetLink(Handle, id, (uint)index, bytes, buffer.Length));
        url = Encoding.UTF8.GetString(buffer, 0, Math.Min(length, buffer.Length));
        return true;
    }
    /// <summary>Where the pointer (the mouse, or a finger while it touches) is, in canvas units; false when there is none.</summary>
    public bool TryGetPointer(out float x, out float y) => Check(Native.GetPointer(Handle, out x, out y)) != 0;
    /// <summary>The control under the pointer, zero when none.</summary>
    public ulong Hovered
    {
        get
        {
            Require(Native.Hovered(Handle, out ulong id));
            return id;
        }
    }
    public bool SetFocus(ulong id) => Check(Native.SetFocus(Handle, id)) != 0;
    public ulong Focused
    {
        get
        {
            Require(Native.Focused(Handle, out ulong id));
            return id;
        }
    }

    private string ReadText(ulong id)
    {
        Span<byte> data = stackalloc byte[512];
        int length;
        fixed (byte* bytes = data) length = Check(Native.ReadText(Handle, id, bytes, data.Length));
        if (length <= data.Length) return Encoding.UTF8.GetString(data[..length]);
        var buffer = new byte[length];
        fixed (byte* bytes = buffer)
            if (Check(Native.ReadText(Handle, id, bytes, length)) != length)
                throw new InvalidOperationException("The label changed during the read.");
        return Encoding.UTF8.GetString(buffer);
    }

    public ulong FocusedField
    {
        get
        {
            Require(Native.FocusedField(Handle, out ulong id));
            return id;
        }
    }

    public bool IsMultiline => Check(Native.IsMultiline(Handle)) != 0;
    public bool CanEdit => Check(Native.CanEdit(Handle)) != 0;
    public bool TryGetDropdown(ulong id, out DropdownState state) =>
        Check(Native.GetDropdown(Handle, id, out state, sizeof(DropdownState))) != 0;
    public bool SetDropdownOpen(ulong id, bool open) => Check(Native.SetDropdownOpen(Handle, id, open ? 1 : 0)) != 0;

    /// <summary>Opens a popup menu at (x, y) in canvas units. The owner receives Select with the chosen index, then
    /// Closed. Replaces any open popup and stays open when the tree is rebuilt while the owner remains.</summary>
    public bool OpenMenu(ulong owner, float x, float y, IReadOnlyList<string> items, int selected = -1)
    {
        ArgumentNullException.ThrowIfNull(items);
        string text = string.Join('\n', items);
        int length = Encoding.UTF8.GetByteCount(text);
        Span<byte> data = length <= 512 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(text, data);
        fixed (byte* bytes = data) return Check(Native.OpenMenu(Handle, owner, x, y, bytes, length, selected)) != 0;
    }
    public bool CloseMenu() => Check(Native.CloseMenu(Handle)) != 0;
    public DragState Drag
    {
        get
        {
            Require(Native.GetDrag(Handle, out var state, sizeof(DragState)));
            return state;
        }
    }
    public bool CancelDrag() => Check(Native.CancelDrag(Handle)) != 0;
    /// <summary>A PointerEvents widget takes over the gestures on it: enclosing scroll views stop following them and no
    /// press under them becomes a click. Call it once a drag is recognized as the widget's own, such as a sideways swipe.</summary>
    public bool ClaimPointer(ulong id) => Check(Native.ClaimPointer(Handle, id)) != 0;
    public bool Perform(ulong id, SemanticAction action) => Check(Native.Perform(Handle, id, action)) != 0;

    public void Semantics(SemanticTree output)
    {
        ArgumentNullException.ThrowIfNull(output);
        output.Count = 0;
        while (true)
        {
            int count, bytes;
            fixed (SemanticNode* records = output.Records)
            fixed (byte* text = output.Labels)
                count = Check(Native.Semantics(Handle, records, output.Records.Length, text, output.Labels.Length, out bytes, sizeof(SemanticNode)));
            if (count <= output.Records.Length && bytes <= output.Labels.Length)
            {
                output.Count = count;
                return;
            }
            if (count > output.Records.Length) output.Records = new SemanticNode[count];
            if (bytes > output.Labels.Length) output.Labels = new byte[bytes];
        }
    }

    /// <summary>Screen canvases only. An authored canvas returns to its component's scaling when the component changes.</summary>
    public CanvasScaling Scaling
    {
        get
        {
            if (Check(Native.GetScaling(Handle, out var scaling, sizeof(CanvasScaling), out _)) == 0)
                throw new InvalidOperationException("Scaling applies to mounted screen canvases.");
            return scaling;
        }
        set
        {
            if (!(value.Factor > 0 && value.Factor <= 100) || value.Mode > ScaleMode.Fixed)
                throw new ArgumentOutOfRangeException(nameof(value), "Use a known mode and a factor above 0 and at most 100.");
            if (Check(Native.SetScaling(Handle, &value, sizeof(CanvasScaling))) == 0)
                throw new InvalidOperationException("Scaling applies to mounted screen canvases.");
        }
    }

    /// <summary>Window pixels per layout unit at the latest layout. One for world canvases and previews.</summary>
    public float ScaleFactor
    {
        get
        {
            Check(Native.GetScaling(Handle, out _, sizeof(CanvasScaling), out float scale));
            return scale;
        }
    }

    public bool ScreenReaderEnabled
    {
        get => Check(Native.ScreenReaderEnabled(Handle)) != 0;
        set => Check(Native.SetScreenReaderEnabled(Handle, value ? 1 : 0));
    }

    /// <summary>The adapter attached at the last player frame. This does not detect whether a reader is running.</summary>
    public ScreenReaderAdapter ScreenReaderAdapter => (ScreenReaderAdapter)Check(Native.ScreenReaderAdapter(Handle));

    /// <summary>Visible bounds in window pixels. View indexes the visible copies of this widget in draw order.</summary>
    public bool TryGetScreenReaderBounds(ulong id, out WidgetRect bounds, uint view = 0) =>
        Check(Native.ScreenReaderBounds(Handle, id, out bounds, view)) != 0;

    /// <summary>Returns the frontmost accessible key on this canvas at a window pixel, or zero.</summary>
    public ulong ScreenReaderHitTest(float x, float y)
    {
        Require(Native.ScreenReaderHitTest(Handle, x, y, out var key));
        return key;
    }

    public bool ApplyKeyboardEdit(KeyboardState field)
    {
        if (field.Text is null) return false;
        int count = Encoding.UTF8.GetByteCount(field.Text);
        Span<byte> data = count <= 512 ? stackalloc byte[count] : new byte[count];
        Encoding.UTF8.GetBytes(field.Text, data);
        fixed (byte* bytes = data)
            return Check(Native.ApplyKeyboardEdit(Handle, bytes, count, field.Anchor, field.Caret, field.MarkStart, field.MarkEnd)) != 0;
    }

    public bool TryGetKeyboardState(out KeyboardState field)
    {
        Span<byte> bytes = stackalloc byte[256];
        while (true)
        {
            int count, anchor, caret, start, end;
            fixed (byte* data = bytes)
            {
                if (Check(Native.GetKeyboardState(Handle, data, bytes.Length, out count, out anchor, out caret, out start, out end)) == 0)
                {
                    field = default;
                    return false;
                }
            }
            if (count <= bytes.Length)
            {
                field = new(Encoding.UTF8.GetString(bytes[..count]), anchor, caret, start, end);
                return true;
            }
            bytes = new byte[count];
        }
    }

    public bool SetComposition(ReadOnlySpan<char> text, int start = -1, int length = 0) => Compose(text, start, length, false);
    public bool CommitComposition(ReadOnlySpan<char> text = default) => Compose(text, 0, 0, true);
    public bool CancelComposition() => Check(Native.CancelComposition(Handle)) != 0;

    private bool Compose(ReadOnlySpan<char> text, int start, int length, bool commit)
    {
        int count = Encoding.UTF8.GetByteCount(text);
        Span<byte> data = count <= 512 ? stackalloc byte[count] : new byte[count];
        Encoding.UTF8.GetBytes(text, data);
        fixed (byte* bytes = data)
            return Check(Native.Compose(Handle, bytes, count, start, length, commit ? 1 : 0)) != 0;
    }

    public bool TryGetComposition(out Composition composition)
    {
        Span<byte> bytes = stackalloc byte[256];
        int count, start, length;
        fixed (byte* data = bytes)
            count = Check(Native.GetComposition(Handle, data, bytes.Length, out start, out length));
        if (count == 0) { composition = default; return false; }
        if (count > bytes.Length)
        {
            bytes = new byte[count];
            fixed (byte* data = bytes)
                if (Check(Native.GetComposition(Handle, data, count, out start, out length)) != count)
                    throw new InvalidOperationException("Composition changed during the read.");
        }
        composition = new(Encoding.UTF8.GetString(bytes[..count]), start, length);
        return true;
    }

    public bool Edit(EditAction action, ReadOnlySpan<char> text = default, bool extend = false)
    {
        int length = Encoding.UTF8.GetByteCount(text);
        Span<byte> data = length <= 512 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(text, data);
        fixed (byte* bytes = data)
            return Check(Native.Edit(Handle, action, bytes, length, extend ? 1 : 0)) != 0;
    }

    /// <summary>Edits of text field <paramref name="field"/> until <see cref="EndEditGroup"/> undo and redo as one step:
    /// undo restores the text and selection from before the group. Groups nest. With <paramref name="joinLast"/> the
    /// group continues the field's latest step, such as indentation added after the Enter that made the line.</summary>
    public bool BeginEditGroup(ulong field, bool joinLast = false) => Check(Native.EditGroup(Handle, field, 1, joinLast ? 1 : 0)) != 0;
    public bool EndEditGroup(ulong field) => Check(Native.EditGroup(Handle, field, 0, 0)) != 0;

    public bool Touch(long finger, Contact phase, float x, float y) =>
        Check(Native.Touch(Handle, finger, phase, x, y)) != 0;
    public void Animate(ulong id, WidgetAnimation animation) => Require(Native.Animate(Handle, id, &animation));
    public bool StopAnimation(ulong id, bool finish = false) => Check(Native.StopAnimation(Handle, id, finish ? 1 : 0)) != 0;

    public WidgetPose GetPose(ulong id)
    {
        Require(Native.Pose(Handle, id, out var pose));
        return pose;
    }

    public int Poll(Span<WidgetEvent> events)
    {
        int count;
        fixed (WidgetEvent* data = events) count = Check(Native.Poll(Handle, data, events.Length));
        if (IsScreen && !IsInspectorCanvas) UiInspector.Watch(this);
        Inspector?.Record(this, events[..count]);
        return count;
    }

    // Includes non-interactive widgets so a design tool can pick labels and containers.
    public ulong HitTest(float x, float y)
    {
        Require(Native.HitTest(Handle, x, y, out var key));
        return key;
    }

    // Local offsets and size rules. TryGetBounds returns the resolved canvas rectangle.
    public WidgetRect GetGeometry(ulong id)
    {
        Require(Native.GetGeometry(Handle, id, out var geometry));
        return geometry;
    }
    public void SetGeometry(ulong id, WidgetRect geometry) => Require(Native.SetGeometry(Handle, id, &geometry));

    public bool TryGetBounds(ulong id, out WidgetRect bounds) => Check(Native.Bounds(Handle, id, out bounds)) != 0;
    public float GetValue(ulong id)
    {
        Require(Native.Value(Handle, id, out float value));
        return value;
    }

    /// <summary>The visible children's shares of a Split, summing to one, in child order; empty for other widgets.</summary>
    public float[] GetSplitShares(ulong id)
    {
        int count = Check(Native.SplitShares(Handle, id, null, 0));
        if (count <= 0) return [];
        var shares = new float[count];
        fixed (float* data = shares) Check(Native.SplitShares(Handle, id, data, count));
        return shares;
    }

    public UiStats Stats
    {
        get
        {
            Require(Native.Stats(Handle, out var stats));
            return stats;
        }
    }

    public void Paint(WidgetPaint output)
    {
        ArgumentNullException.ThrowIfNull(output);
        output.Count = 0;
        while (true)
        {
            int count, bytes;
            fixed (WidgetDraw* records = output.Records)
            fixed (byte* text = output.Labels)
                count = Check(Native.Paint(Handle, records, output.Records.Length, text, output.Labels.Length, out bytes, sizeof(WidgetDraw)));
            if (count <= output.Records.Length && bytes <= output.Labels.Length)
            {
                output.Count = count;
                return;
            }
            if (count > output.Records.Length) output.Records = new WidgetDraw[count];
            if (bytes > output.Labels.Length) output.Labels = new byte[bytes];
        }
    }

    public void Layout(float width, float height, WidgetInsets safe = default) =>
        Require(Native.Preview(Handle, width, height, 0, -1, -1, 0, PreviewInput.None, &safe, 1));

    public (bool Pointer, bool Navigation) Update(float seconds = 0, float x = -1, float y = -1, float wheel = 0,
        PreviewInput input = PreviewInput.None)
    {
        WidgetInsets safe = default;
        int result = Native.Preview(Handle, 1, 1, seconds, x, y, wheel, input, &safe, 2);
        Require(result);
        return ((result & 2) != 0, (result & 4) != 0);
    }

    public (bool Pointer, bool Navigation) Preview(float width, float height, float seconds = 0,
        float x = -1, float y = -1, float wheel = 0, PreviewInput input = PreviewInput.None, WidgetInsets safe = default)
    {
        int result = Native.Preview(Handle, width, height, seconds, x, y, wheel, input, &safe, 7);
        Require(result);
        return ((result & 2) != 0, (result & 4) != 0);
    }
}

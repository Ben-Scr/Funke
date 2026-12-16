using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace Funke.UI.Widgets;

public enum Kind : uint { Stack, Row, Column, Scroll, Box, Text, Image, Button, Toggle, Slider, Progress, Spacer, RichText, TextField, Wrap, Grid, Dropdown }
[Flags]
public enum Options : uint
{
    None = 0, Disabled = 1, SafeArea = 2, BlockPointer = 4, Hidden = 8, ReadOnly = 16, Multiline = 32, Horizontal = 64,
    Draggable = 128, DropTarget = 256, ExcludeSemantics = 512
}
public enum EventType : uint
{
    Click, Change, Scroll, Focus, Blur, Cancel, Edited, Submitted, AnimationEnd,
    Opened, Closed, DragStart, DragEnter, DragLeave, Drop, DragEnd, DragCancel
}
public enum Role : uint { Group, Label, Image, Button, Toggle, Slider, Progress, TextField, Scroll, Grid, Dropdown }
[Flags]
public enum SemanticState : uint
{
    None = 0, Disabled = 1, Focused = 2, ReadOnly = 4, Checked = 8, Expanded = 16, Multiline = 32,
    Draggable = 64, DropTarget = 128, Offscreen = 256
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

[StructLayout(LayoutKind.Sequential)]
public struct WidgetPose()
{
    public float X, Y, Scale = 1, Opacity = 1;
}

[StructLayout(LayoutKind.Sequential)]
public struct WidgetAnimation()
{
    public WidgetPose To = new();
    public float Duration = .25f, Delay;
    public Curve Easing = Curve.Smooth;
    public uint Cycles = 1;
    private uint alternate;
    public bool Alternate { readonly get => alternate != 0; set => alternate = value ? 1u : 0u; }
}
[Flags]
public enum PreviewInput : uint
{
    None = 0, Down = 1, Held = 2, Up = 4, Next = 8, Previous = 16, Left = 32, Right = 64,
    Activate = 128, Cancel = 256, Disabled = 512, Extend = 1024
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
}

[StructLayout(LayoutKind.Sequential)]
public struct Theme()
{
    public uint Surface = 0x263244ff, Foreground = 0xf3f6faff, Accent = 0x45c8aeff;
    public uint Hover = 0x405370ff, Pressed = 0x18202dff, Focus = 0xffce65ff;
    public float FontSize = 18;
}

[StructLayout(LayoutKind.Sequential)]
public struct WidgetEvent
{
    public ulong Id;
    public EventType Type;
    public float Value;
    public ulong Related;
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

    public void Clear() => Count = bytes = 0;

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

    public WidgetTree Add(Widget widget, ReadOnlySpan<char> label = default, ReadOnlySpan<char> accessibleName = default)
    {
        if (Count == widgets.Length) Array.Resize(ref widgets, checked(Count * 2));
        int length = Encoding.UTF8.GetByteCount(label);
        int end = checked(bytes + length + Encoding.UTF8.GetByteCount(accessibleName));
        if (end > labels.Length) Array.Resize(ref labels, Math.Max(end, checked(labels.Length * 2)));
        widget.TextOffset = (uint)bytes;
        widget.TextLength = (uint)Encoding.UTF8.GetBytes(label, labels.AsSpan(bytes));
        widget.NameOffset = (uint)(bytes + length);
        widget.NameLength = (uint)Encoding.UTF8.GetBytes(accessibleName, labels.AsSpan(bytes + length));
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
    public readonly bool Rich => (Flags & 1) != 0;
    public readonly bool Left => (Flags & 2) != 0;
}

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
}

public delegate float TextMeasure(ReadOnlySpan<byte> utf8, float fontSize, bool rich);
public delegate int CaretStep(ReadOnlySpan<byte> utf8, int byteOffset, bool forward);

public sealed unsafe class WidgetCanvas : IDisposable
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

    private WidgetCanvas(int mode, ulong entity = 0, float width = 0, float height = 0)
    {
        handle = Native.Create(mode, entity, width, height, sizeof(Widget), sizeof(WidgetEvent), sizeof(Theme), sizeof(WidgetAnimation));
        if (handle == 0)
            throw new InvalidOperationException("Check the script's scene, canvas root, mount ownership and package versions.");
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
        fixed (Widget* nodes = tree.Nodes)
        fixed (byte* labels = tree.Labels)
            Require(Native.Submit(Handle, nodes, tree.Count, labels, tree.Labels.Length));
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
    public DragState Drag
    {
        get
        {
            Require(Native.GetDrag(Handle, out var state, sizeof(DragState)));
            return state;
        }
    }
    public bool CancelDrag() => Check(Native.CancelDrag(Handle)) != 0;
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
        fixed (WidgetEvent* data = events) return Check(Native.Poll(Handle, data, events.Length));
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

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace Funke.UI.Widgets;

/// <summary>A key used by two widgets of one submission. The later widget (index SecondIndex of the tree) was left out,
/// and widgets naming the key as their parent joined the first one.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct DuplicateKey
{
    public ulong Id, FirstParent, SecondParent;
    public Kind First, Second;
    public uint FirstIndex, SecondIndex;
}

/// <summary>A widget as the canvas holds it: its spec (Value is the current value), label and accessible name.</summary>
public readonly record struct WidgetInfo(Widget Spec, string Text, string AccessibleName);

public sealed unsafe partial class WidgetCanvas
{
    private List<DuplicateKey>? duplicates;
    // Mounted screen canvases, newest last, for tools such as the inspector's shortcut and console command.
    private static readonly List<WeakReference<WidgetCanvas>> s_Screens = [];
    internal UiInspector? Inspector;
    internal bool IsInspectorCanvas;
    internal bool IsScreen;
    // Disposed, or gone with the scene it was on.
    internal bool IsDisposedCanvas => handle == 0 || Native.Focused(handle, out _) < 0;

    /// <summary>Keys submitted twice to this canvas, each listed once, oldest first.</summary>
    public IReadOnlyList<DuplicateKey> DuplicateKeys => duplicates ?? (IReadOnlyList<DuplicateKey>)Array.Empty<DuplicateKey>();
    /// <summary>A key was submitted twice for the first time: the record and the warning text (also in the log).</summary>
    public event Action<DuplicateKey, string>? DuplicateKeyFound;

    /// <summary>The submitted widget with its current value, label and accessible name; false for an unknown key.</summary>
    public bool TryGetWidget(ulong id, out WidgetInfo info)
    {
        info = default;
        Widget spec;
        Span<byte> small = stackalloc byte[256];
        int result, required;
        fixed (byte* text = small) result = Check(Native.WidgetInfo(Handle, id, &spec, sizeof(Widget), text, small.Length, out required));
        if (result == 0) return false;
        byte[]? large = null;
        if (result == 2)
        {
            large = new byte[required];
            fixed (byte* text = large) Check(Native.WidgetInfo(Handle, id, &spec, sizeof(Widget), text, large.Length, out required));
        }
        ReadOnlySpan<byte> utf8 = large != null ? large : small[..required];
        string label = Encoding.UTF8.GetString(utf8[..(int)spec.TextLength]);
        string name = Encoding.UTF8.GetString(utf8.Slice((int)spec.NameOffset, (int)spec.NameLength));
        spec.TextOffset = spec.TextLength = spec.NameOffset = spec.NameLength = 0;
        info = new WidgetInfo(spec, label, name);
        return true;
    }

    /// <summary>The children of <paramref name="id"/> (zero: the root widgets) in tree order. Returns how many there
    /// are, filling at most <paramref name="keys"/>.Length.</summary>
    public int GetChildren(ulong id, Span<ulong> keys)
    {
        fixed (ulong* data = keys) return Check(Native.Widgets(Handle, id, 0, 0, 0, data, keys.Length));
    }

    public ulong[] GetChildren(ulong id)
    {
        int count = GetChildren(id, []);
        var keys = new ulong[count];
        GetChildren(id, keys);
        return keys;
    }

    /// <summary>Every widget under (x, y) in canvas units, front to back as <see cref="HitTest"/> sees them, containers
    /// and labels included. Returns the count, filling at most <paramref name="keys"/>.Length.</summary>
    public int HitTestAll(float x, float y, Span<ulong> keys)
    {
        if (!float.IsFinite(x) || !float.IsFinite(y)) return 0;
        fixed (ulong* data = keys) return Check(Native.Widgets(Handle, 0, 1, x, y, data, keys.Length));
    }

    internal static void TrackScreen(WidgetCanvas canvas)
    {
        canvas.IsScreen = true;
        s_Screens.RemoveAll(w => !w.TryGetTarget(out var c) || c.handle == 0);
        s_Screens.Add(new(canvas));
    }

    /// <summary>Mounted screen canvases that are still alive, oldest first (the inspector's own excluded).</summary>
    internal static List<WidgetCanvas> LiveScreens()
    {
        var live = new List<WidgetCanvas>();
        foreach (var weak in s_Screens)
            if (weak.TryGetTarget(out var c) && !c.IsDisposedCanvas && !c.IsInspectorCanvas) live.Add(c);
        return live;
    }

    private void ReportDuplicates(WidgetTree tree)
    {
        duplicates ??= [];
        int known = duplicates.Count;
        int total = Check(Native.Duplicates(Handle, known, null, 0, sizeof(DuplicateKey)));
        if (total <= known) return;
        var fresh = new DuplicateKey[total - known];
        fixed (DuplicateKey* records = fresh) Check(Native.Duplicates(Handle, known, records, fresh.Length, sizeof(DuplicateKey)));
        foreach (var record in fresh)
        {
            duplicates.Add(record);
            string message = DescribeDuplicate(record, tree);
            global::Funke.Log.Warn(message);
            DuplicateKeyFound?.Invoke(record, message);
        }
    }

    internal static string DescribeDuplicate(in DuplicateKey d, WidgetTree tree)
    {
        string Widget(Kind kind, uint index, ulong parent)
        {
            string text = index < tree.Count ? Encoding.UTF8.GetString(tree.TextUtf8((int)index)) : "";
            text = Ui.Shorten(text, 40);
            text = text.Replace('\n', ' ');
            return $"a {kind}{(text.Length > 0 ? $" \"{text}\"" : "")} (widget #{index}, parent {FormatKey(parent)})";
        }
        var message = new StringBuilder();
        message.Append(CultureInfo.InvariantCulture, $"[Funke.UI] Widget key {FormatKey(d.Id)} is used twice in one tree: ");
        message.Append(Widget(d.First, d.FirstIndex, d.FirstParent)).Append(" and ").Append(Widget(d.Second, d.SecondIndex, d.SecondParent));
        message.Append(CultureInfo.InvariantCulture, $". The {d.Second} was left out and widgets under key {FormatKey(d.Id)} joined the {d.First}.");
        if (tree.DuplicateSite(d.Id) is { } site) message.Append(" Added by ").Append(site).Append('.');
        message.Append(" Give separately built parts their own keys, for example new Ids(\"hud\")[\"crosshair\"].");
        return message.ToString();
    }

    internal static string FormatKey(ulong key) =>
        key > 0xFFFFFF ? $"0x{key:X}" : key.ToString(CultureInfo.InvariantCulture);

    // The first caller outside WidgetTree: the control that builds the widgets, and the game code that runs it.
    internal static string? CallSite(StackTrace trace)
    {
        string? owner = null;
        foreach (var frame in trace.GetFrames())
        {
            var method = frame.GetMethod();
            var type = method?.DeclaringType;
            if (type == null || type == typeof(WidgetTree)) continue;
            string where = $"{type.Name}.{method!.Name}";
            if (frame.GetFileName() is { } file)
                where += $" ({System.IO.Path.GetFileName(file)}:{frame.GetFileLineNumber()})";
            if (type.Namespace == typeof(WidgetTree).Namespace)
            {
                owner ??= where;
                continue;
            }
            return owner == null ? where : $"{owner} via {where}";
        }
        return owner;
    }
}

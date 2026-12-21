using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.Text;

namespace Funke.UI.Widgets;

/// <summary>An event a canvas delivered through Poll, with when it came (Stopwatch ticks).</summary>
public readonly record struct InspectedEvent(long Timestamp, WidgetEvent Event);

/// <summary>
/// A runtime inspector for a screen canvas: point at a widget (Pick, then hover and click or tap) to outline it and see
/// its key, kind, parent chain, laid-out rectangle, style values, options, text, screen-reader role and the events it
/// received; the hierarchy lists every widget. It draws on a canvas layer of its own above the game's. Open it with
/// Ctrl+Shift+I (builds with the developer console and the editor), the console command <c>ui.inspect</c>, or
/// <see cref="Attach"/> from code.
/// </summary>
public sealed class UiInspector : IDisposable
{
    private const int k_MaxEvents = 256, k_MaxRows = 400, k_EventRows = 10;
    private const uint k_Highlight = 0x3fa9ffff, k_Hover = 0xffa23aff;
    // Keys of the inspector's own widgets, clear of hand-written ones.
    private static readonly ulong s_Base = Ids.Of("funke/ui-inspector");
    private static ulong K(int part) => s_Base + (ulong)part;
    private const int k_Panel = 1, k_Header = 2, k_Title = 3, k_Pick = 4, k_Up = 5, k_Canvas = 6, k_Close = 7,
        k_Details = 10, k_TreeTitle = 11, k_Scroll = 12, k_Rows = 13, k_EventTitle = 14, k_Events = 15,
        k_Outline = 20, k_HoverOutline = 24, k_Catcher = 30, k_Line = 100, k_Row = 1000, k_EventLine = 30000;

    private static readonly Shortcuts s_Keys = new();
    private static int s_Frame = -1;
    private static bool? s_ShortcutAvailable;

    /// <summary>The chord that opens and closes the inspector. Default Ctrl+Shift+I.</summary>
    public static KeyChord Shortcut { get; set; } = new(KeyCode.I, Ctrl: true, Shift: true);
    /// <summary>Whether <see cref="Shortcut"/> works; null (the default) enables it in the editor and in builds that
    /// have the developer console.</summary>
    public static bool? ShortcutEnabled { get; set; }
    /// <summary>The open inspector, if any.</summary>
    public static UiInspector? Current { get; private set; }

    private readonly InspectedEvent[] events = new InspectedEvent[k_MaxEvents];
    private int eventHead, eventCount;
    private readonly WidgetTree tree = new();
    private readonly SemanticTree semantics = new();
    private readonly bool ownsView;
    private readonly List<ulong> rows = [];
    private bool dirty = true, picking, scrollToSelection;
    private double sinceBuild;

    private UiInspector(WidgetCanvas target, WidgetCanvas view, bool ownsView)
    {
        Target = target;
        View = view;
        this.ownsView = ownsView;
        view.IsInspectorCanvas = true;
        view.SetTheme(new Theme { FontSize = 15, Radius = 6, Surface = 0x1c2433ff, Hover = 0x2c3a52ff, Transition = 0 });
        target.Inspector = this;
    }

    /// <summary>The canvas being inspected.</summary>
    public WidgetCanvas Target { get; private set; }
    /// <summary>The inspector's own canvas.</summary>
    public WidgetCanvas View { get; }
    /// <summary>The selected widget's key, zero when none.</summary>
    public ulong Selected { get; private set; }
    /// <summary>The widget under the pointer while picking, zero when none.</summary>
    public ulong Hovered { get; private set; }
    /// <summary>While true, the pointer highlights the widget under it and a click or tap selects it (and ends picking).
    /// The game's widgets get no input meanwhile.</summary>
    public bool Picking
    {
        get => picking;
        set { if (picking == value) return; picking = value; Hovered = 0; dirty = true; }
    }
    /// <summary>Width of the panel in the inspector canvas's units.</summary>
    public float PanelWidth { get; set; } = 460;
    public bool IsDisposed { get; private set; }

    /// <summary>Opens the inspector on <paramref name="target"/>, on a screen canvas layer of its own drawn above the
    /// others. An inspector that is already open switches to the target instead.</summary>
    public static UiInspector Attach(WidgetCanvas target) => Attach(target, null);

    /// <summary>As <see cref="Attach(WidgetCanvas)"/>, drawing on <paramref name="view"/> (for example a preview canvas
    /// in tests). The inspector does not dispose a view it was given.</summary>
    public static UiInspector Attach(WidgetCanvas target, WidgetCanvas? view)
    {
        ArgumentNullException.ThrowIfNull(target);
        if (target.IsInspectorCanvas) throw new ArgumentException("The inspector cannot inspect itself.", nameof(target));
        if (Current is { IsDisposed: false } open && view == null)
        {
            open.Retarget(target);
            return open;
        }
        Current?.Dispose();
        bool owns = view == null;
        if (view == null)
        {
            view = WidgetCanvas.Mount();
            // Above every game layer.
            view.SortOrder = 1_000_000;
        }
        var inspector = new UiInspector(target, view, owns);
        Current = inspector;
        inspector.Update();
        return inspector;
    }

    /// <summary>Closes the inspector (also its canvas when it created it).</summary>
    public void Dispose()
    {
        if (IsDisposed) return;
        IsDisposed = true;
        if (Target.Inspector == this) Target.Inspector = null;
        if (ownsView) View.Dispose();
        if (Current == this) Current = null;
    }

    private void Retarget(WidgetCanvas target)
    {
        if (Target == target) return;
        if (Target.Inspector == this) Target.Inspector = null;
        Target = target;
        target.Inspector = this;
        Selected = Hovered = 0;
        eventHead = eventCount = 0;
        dirty = true;
    }

    /// <summary>Selects a widget of the target; false (and no change) for an unknown key.</summary>
    public bool Select(ulong key)
    {
        if (key != 0 && !Target.TryGetWidget(key, out _)) return false;
        if (Selected != key) { Selected = key; dirty = scrollToSelection = true; }
        return true;
    }

    /// <summary>The frontmost widget of the target at (x, y) in its canvas units, zero when none.</summary>
    public ulong WidgetAt(float x, float y)
    {
        Span<ulong> keys = stackalloc ulong[1];
        return Target.HitTestAll(x, y, keys) > 0 ? keys[0] : 0;
    }

    /// <summary>Selects the frontmost widget of the target at (x, y) in its canvas units and returns its key.</summary>
    public ulong PickAt(float x, float y)
    {
        ulong key = WidgetAt(x, y);
        if (key != 0) Select(key);
        return key;
    }

    /// <summary>Events the target delivered through Poll, oldest first, at most the latest 256.</summary>
    public IReadOnlyList<InspectedEvent> Events
    {
        get
        {
            var list = new List<InspectedEvent>(eventCount);
            for (int i = 0; i < eventCount; ++i) list.Add(events[(eventHead + k_MaxEvents - eventCount + i) % k_MaxEvents]);
            return list;
        }
    }

    /// <summary>The events <paramref name="key"/> received (as the widget or the related one), oldest first.</summary>
    public List<InspectedEvent> EventsOf(ulong key)
    {
        var list = new List<InspectedEvent>();
        foreach (var e in Events)
            if (e.Event.Id == key || (key != 0 && e.Event.Related == key)) list.Add(e);
        return list;
    }

    internal void Record(WidgetCanvas canvas, ReadOnlySpan<WidgetEvent> polled)
    {
        if (canvas != Target || polled.IsEmpty) return;
        long now = Stopwatch.GetTimestamp();
        foreach (var e in polled)
        {
            events[eventHead] = new(now, e);
            eventHead = (eventHead + 1) % k_MaxEvents;
            eventCount = Math.Min(eventCount + 1, k_MaxEvents);
            if (e.Id == Selected || (Selected != 0 && e.Related == Selected)) dirty = true;
        }
    }

    // Once per frame from the Poll of a mounted screen canvas: the shortcut and the open inspector's frame.
    internal static void Watch(WidgetCanvas canvas)
    {
        if (s_OpenRequest is { } request)
        {
            s_OpenRequest = null;
            if (!request.IsDisposedCanvas && Current is not { IsDisposed: false }) Attach(request);
        }
        int frame = global::Funke.Time.FrameCount;
        if (frame == s_Frame) return;
        s_Frame = frame;
        if (ShortcutEnabled ?? (s_ShortcutAvailable ??= global::Funke.DevConsole.IsAvailable || global::Funke.Application.IsEditor))
        {
            var chord = Shortcut;
            if (global::Funke.Input.GetKeyDown(chord.Key) && chord.Ctrl == Held(KeyCode.LeftControl, KeyCode.RightControl, KeyCode.LeftSuper, KeyCode.RightSuper)
                && chord.Shift == Held(KeyCode.LeftShift, KeyCode.RightShift) && chord.Alt == Held(KeyCode.LeftAlt, KeyCode.RightAlt))
            {
                if (s_Keys.Bindings.Count == 0 || s_Keys.Bindings[0].Chord != chord)
                {
                    s_Keys.Clear();
                    s_Keys.Add(chord, () => Toggle(s_Polled!), "UI Inspector");
                }
                s_Polled = canvas;
                s_Keys.Handle(chord);
                s_Polled = null;
            }
        }
        if (Current is { IsDisposed: false } open) open.Frame(global::Funke.Time.UnscaledDeltaTime);
    }

    // The canvas whose Poll saw the shortcut: the one the inspector opens on.
    private static WidgetCanvas? s_Polled;
    // A canvas the console asked to inspect, opened from its next Poll.
    private static WidgetCanvas? s_OpenRequest;
    private static bool Held(params KeyCode[] keys)
    {
        foreach (var key in keys) if (global::Funke.Input.GetKey(key)) return true;
        return false;
    }

    private static void Toggle(WidgetCanvas canvas)
    {
        if (Current is { IsDisposed: false } open) open.Dispose();
        else Attach(canvas);
    }

    private void Frame(float seconds)
    {
        if (Target.IsDisposedCanvas || View.IsDisposedCanvas) { Dispose(); return; }
        sinceBuild += seconds;
        Update();
    }

    /// <summary>Handles the panel's input and redraws it when something changed (and at least four times a second,
    /// so it follows the game's UI). Runs by itself each frame on mounted canvases; call it after Preview in tests.</summary>
    public void Update()
    {
        if (IsDisposed) return;
        Span<WidgetEvent> input = stackalloc WidgetEvent[32];
        int count;
        while ((count = View.Poll(input)) > 0)
        {
            foreach (var e in input[..count])
            {
                HandleOwn(e);
                if (IsDisposed) return;
            }
            if (count < input.Length) break;
        }
        if (picking && View.TryGetPointer(out float px, out float py))
        {
            float ratio = Ratio();
            ulong hover = WidgetAt(px * ratio, py * ratio);
            if (hover != Hovered) { Hovered = hover; dirty = true; }
        }
        if (!dirty && sinceBuild < .25) return;
        Rebuild();
    }

    private void HandleOwn(in WidgetEvent e)
    {
        ulong id = e.Id;
        if (id == K(k_Catcher) && e.Type == EventType.PointerDown)
        {
            float ratio = Ratio();
            PickAt(e.X * ratio, e.Y * ratio);
            Picking = false;
            return;
        }
        if (e.Type != EventType.Click) return;
        if (id == K(k_Pick)) Picking = !picking;
        else if (id == K(k_Close)) Dispose();
        else if (id == K(k_Up) && Target.TryGetWidget(Selected, out var info)) Select(info.Spec.Parent);
        else if (id == K(k_Canvas))
        {
            var screens = WidgetCanvas.LiveScreens();
            if (screens.Count > 1) Retarget(screens[(screens.IndexOf(Target) + 1) % screens.Count]);
        }
        else if (id >= K(k_Row) && id < K(k_Row + k_MaxRows) && (int)(id - K(k_Row)) < rows.Count) Select(rows[(int)(id - K(k_Row))]);
    }

    // Target units per inspector unit: the canvases may scale differently.
    private float Ratio()
    {
        float own = View.ScaleFactor, target = Target.ScaleFactor;
        return own > 0 && target > 0 ? own / target : 1;
    }

    private void Rebuild()
    {
        if (IsDisposed) return;
        dirty = false;
        sinceBuild = 0;
        if (Selected != 0 && !Target.TryGetWidget(Selected, out _)) Selected = 0;
        tree.Clear();
        float ratio = Ratio();
        // Outlines first so the panel paints over them.
        if (Selected != 0) AddOutline(k_Outline, Selected, k_Highlight, 1 / ratio);
        if (picking && Hovered != 0 && Hovered != Selected) AddOutline(k_HoverOutline, Hovered, k_Hover, 1 / ratio);
        if (picking)
            tree.Add(new(K(k_Catcher), Kind.Box) { Options = Options.PointerEvents | Options.BlockPointer, Background = 0x00000001, ZIndex = 1 });
        tree.Add(new(K(k_Panel), Kind.Column)
        {
            Width = PanelWidth, AlignX = 1, Padding = 14, Gap = 8, Background = 0x0f141ef2, BorderWidth = 1,
            BorderColor = 0x3b4a63ff, Radius = -1, ZIndex = 10, Options = Options.BlockPointer
        });
        tree.Add(new(K(k_Header), Kind.Row, K(k_Panel)) { Height = 34, Gap = 6 });
        tree.Add(new(K(k_Title), Kind.Text, K(k_Header)) { Style = FontStyle.Bold, FontSize = 17, Align = TextAlign.Left }, "UI Inspector");
        tree.Add(new(K(k_Pick), Kind.Button, K(k_Header)) { Width = 92, Options = picking ? Options.Selected : Options.None,
            Background = picking ? 0x2f6fd0ffu : 0u }, picking ? "Picking…" : "Pick");
        bool hasParent = Selected != 0 && Target.TryGetWidget(Selected, out var selectedInfo) && selectedInfo.Spec.Parent != 0;
        tree.Add(new(K(k_Up), Kind.Button, K(k_Header)) { Width = 52, Options = hasParent ? Options.None : Options.Disabled }, "Up");
        var screens = WidgetCanvas.LiveScreens();
        if (screens.Count > 1)
            tree.Add(new(K(k_Canvas), Kind.Button, K(k_Header)) { Width = 96 }, $"Canvas {screens.IndexOf(Target) + 1}/{screens.Count}");
        tree.Add(new(K(k_Close), Kind.Button, K(k_Header)) { Width = 40 }, "X");

        tree.Add(new(K(k_Details), Kind.Column, K(k_Panel)) { Height = -1, Gap = 2 });
        string details = Selected != 0 ? Describe(Selected)
            : picking ? "Point at a widget and click or tap it." : "Press Pick, or choose a widget below.";
        int line = 0;
        foreach (var text in details.Split('\n'))
        {
            bool head = line == 0;
            tree.Add(new(K(k_Line + line++), Kind.Text, K(k_Details)) { Height = head ? 22 : 18, FontSize = head ? 16 : 13,
                Style = head ? FontStyle.Bold : FontStyle.None, Overflow = TextOverflow.Ellipsis, Align = TextAlign.Left,
                Foreground = head ? 0xffffffffu : 0xc9d3e3ffu }, text);
        }

        tree.Add(new(K(k_TreeTitle), Kind.Text, K(k_Panel)) { Height = 22, FontSize = 14, Style = FontStyle.Bold, Foreground = 0x8fb4ffff, Align = TextAlign.Left }, "Hierarchy");
        tree.Add(new(K(k_Scroll), Kind.Scroll, K(k_Panel)) { Background = 0x0a0e16ff, Radius = 6 });
        tree.Add(new(K(k_Rows), Kind.Column, K(k_Scroll)) { Height = -1, Padding = 4, Gap = 1 });
        rows.Clear();
        AddRows(0, 0);

        tree.Add(new(K(k_EventTitle), Kind.Text, K(k_Panel)) { Height = 22, FontSize = 14, Style = FontStyle.Bold, Foreground = 0x8fb4ffff, Align = TextAlign.Left },
            Selected != 0 ? "Events of the selection" : "Recent events");
        tree.Add(new(K(k_Events), Kind.Column, K(k_Panel)) { Height = -1, Gap = 1 });
        var shown = Selected != 0 ? EventsOf(Selected) : (List<InspectedEvent>)Events;
        long now = Stopwatch.GetTimestamp();
        int first = Math.Max(0, shown.Count - k_EventRows);
        for (int i = shown.Count - 1, n = 0; i >= first; --i, ++n)
            tree.Add(new(K(k_EventLine + n), Kind.Text, K(k_Events)) { Height = 18, FontSize = 13, Foreground = 0xb7c3d6ff, Align = TextAlign.Left },
                DescribeEvent(shown[i], now));
        if (shown.Count == 0)
            tree.Add(new(K(k_EventLine), Kind.Text, K(k_Events)) { Height = 18, FontSize = 13, Foreground = 0x7d8aa0ff, Align = TextAlign.Left }, "None yet");
        View.Submit(tree);
        if (scrollToSelection)
        {
            scrollToSelection = false;
            int index = rows.IndexOf(Selected);
            if (index >= 0) View.ScrollIntoView(K(k_Row + index));
        }
    }

    private void AddOutline(int part, ulong key, uint color, float scale)
    {
        if (!Target.TryGetBounds(key, out var r)) return;
        float x = r.X * scale, y = r.Y * scale, w = Math.Max(r.Width * scale, 1), h = Math.Max(r.Height * scale, 1), t = 2;
        // Four edges rather than one box, so clicks inside still reach the game.
        tree.Add(new(K(part), Kind.Box) { X = x - t, Y = y - t, Width = w + 2 * t, Height = t, Background = color, ZIndex = 5 });
        tree.Add(new(K(part + 1), Kind.Box) { X = x - t, Y = y + h, Width = w + 2 * t, Height = t, Background = color, ZIndex = 5 });
        tree.Add(new(K(part + 2), Kind.Box) { X = x - t, Y = y, Width = t, Height = h, Background = color, ZIndex = 5 });
        tree.Add(new(K(part + 3), Kind.Box) { X = x + w, Y = y, Width = t, Height = h, Background = color, ZIndex = 5 });
    }

    private void AddRows(ulong parent, int depth)
    {
        int count = Target.GetChildren(parent, []);
        if (count == 0) return;
        var keys = new ulong[count];
        Target.GetChildren(parent, keys);
        foreach (ulong key in keys)
        {
            if (rows.Count >= k_MaxRows) return;
            if (!Target.TryGetWidget(key, out var info)) continue;
            int index = rows.Count;
            rows.Add(key);
            string text = info.Text.Replace('\n', ' ');
            if (text.Length > 28) text = text[..28] + "…";
            string label = new string(' ', depth * 3) + info.Spec.Type + " " + WidgetCanvas.FormatKey(key)
                + (text.Length > 0 ? $"  \"{text}\"" : "");
            bool selected = key == Selected;
            tree.Add(new(K(k_Row + index), Kind.Button, K(k_Rows))
            {
                Height = 24, FontSize = 13, Align = TextAlign.Left, Padding = 6, Radius = 4,
                Background = selected ? 0x2f6fd0ffu : 0x151b27ffu, Options = selected ? Options.Selected : Options.None
            }, label);
            AddRows(key, depth + 1);
        }
    }

    private static string DescribeEvent(in InspectedEvent e, long now)
    {
        double ago = (now - e.Timestamp) / (double)Stopwatch.Frequency;
        var ev = e.Event;
        string text = string.Create(CultureInfo.InvariantCulture, $"{ago,5:0.0}s  {ev.Type}  {WidgetCanvas.FormatKey(ev.Id)}  value {ev.Value:0.###}");
        if (ev.Related != 0) text += " related " + WidgetCanvas.FormatKey(ev.Related);
        if (ev.X != 0 || ev.Y != 0) text += string.Create(CultureInfo.InvariantCulture, $"  at {ev.X:0},{ev.Y:0}");
        return text;
    }

    /// <summary>The inspector's description of a widget of the target: kind, key, path, rectangle, style, options,
    /// text, value and screen-reader node, one fact per line. Empty for an unknown key.</summary>
    public string Describe(ulong key)
    {
        if (!Target.TryGetWidget(key, out var info)) return "";
        var w = info.Spec;
        var s = new StringBuilder();
        var ci = CultureInfo.InvariantCulture;
        s.Append(ci, $"{w.Type} {WidgetCanvas.FormatKey(key)}");
        // Parent chain from the root.
        var chain = new List<string>();
        for (ulong p = w.Parent; p != 0 && chain.Count < 64 && Target.TryGetWidget(p, out var up); p = up.Spec.Parent)
            chain.Add($"{up.Spec.Type} {WidgetCanvas.FormatKey(p)}");
        chain.Reverse();
        s.Append("\nPath: ").Append(chain.Count == 0 ? "(root)" : string.Join(" > ", chain));
        s.Append(Target.TryGetBounds(key, out var r)
            ? string.Create(ci, $"\nRect: x {r.X:0.#}  y {r.Y:0.#}  w {r.Width:0.#}  h {r.Height:0.#}")
            : "\nRect: not laid out (hidden or clipped)");
        s.Append(ci, $"\nSize: {Size(w.Width)} x {Size(w.Height)}  offset {w.X:0.#},{w.Y:0.#}  align {w.AlignX:0.##},{w.AlignY:0.##}  weight {w.Weight:0.##}");
        if (w.ZIndex != 0) s.Append(ci, $"  z {w.ZIndex}");
        s.Append(ci, $"\nStyle: background {Color(w.Background)}  text {Color(w.Foreground)}  padding {w.Padding:0.#}  gap {w.Gap:0.#}");
        s.Append(ci, $"\nFont: {(w.FontSize > 0 ? w.FontSize.ToString("0.#", ci) : "theme")}  {w.Style}  radius {w.Radius:0.#}  border {w.BorderWidth:0.#} {Color(w.BorderColor)}");
        s.Append("\nOptions: ").Append(w.Options == Options.None ? "none" : w.Options.ToString().Replace(", ", " | "));
        bool enabled = true, readOnly = (w.Options & Options.ReadOnly) != 0;
        for (ulong k = key; k != 0 && Target.TryGetWidget(k, out var a); k = a.Spec.Parent)
            if ((a.Spec.Options & Options.Disabled) != 0) { enabled = false; break; }
        s.Append("\nEnabled: ").Append(enabled ? "yes" : "no").Append("  read-only: ").Append(readOnly ? "yes" : "no");
        s.Append(ci, $"  value {w.Value:0.###}");
        if (info.Text.Length > 0) s.Append("\nText: \"").Append(info.Text.Length > 120 ? info.Text[..120] + "…" : info.Text).Append('"');
        if (info.AccessibleName.Length > 0) s.Append("\nName: \"").Append(info.AccessibleName).Append('"');
        Target.Semantics(semantics);
        // Absent from the tree: excluded, hidden, offscreen in a closed scroll, or behind an open Modal.
        string role = "none now (excluded, hidden or behind an open modal)";
        for (int i = 0; i < semantics.Count; ++i)
        {
            ref readonly var node = ref semantics.Nodes[i];
            if (node.Id != key) continue;
            string name = Encoding.UTF8.GetString(semantics.NameUtf8(i));
            role = $"{node.Type}{(name.Length > 0 ? $" \"{name}\"" : "")}{(node.State != SemanticState.None ? $" ({node.State})" : "")}";
            break;
        }
        s.Append("\nSemantics: ").Append(role);
        return s.ToString();

        static string Size(float v) => v == 0 ? "fill" : v < 0 ? "fit" : v.ToString("0.#", CultureInfo.InvariantCulture);
        static string Color(uint c) => c == 0 ? "-" : $"#{c:x8}";
    }

    [global::Funke.DevCommand("ui.inspect", Description = "UI inspector: ui.inspect [on|off|pick x y|select key|info|canvas n]")]
    private static string Command(string[] args)
    {
        string verb = args.Length > 0 ? args[0].ToLowerInvariant() : "toggle";
        var screens = WidgetCanvas.LiveScreens();
        if (verb is "toggle" or "on" or "off")
        {
            bool open = Current is { IsDisposed: false };
            if (verb == "off" || (verb == "toggle" && open))
            {
                Current?.Dispose();
                return "UI inspector closed.";
            }
            if (open) return "UI inspector is open.";
            if (screens.Count == 0) return "No mounted screen canvas to inspect.";
            // Mounting needs a script callback: the canvas's next Poll opens it.
            s_OpenRequest = screens[^1];
            return $"UI inspector opens on canvas {screens.Count}/{screens.Count} next frame.";
        }
        if (Current is not { IsDisposed: false } inspector) return "The UI inspector is closed: run ui.inspect first.";
        switch (verb)
        {
            case "pick" when args.Length >= 3 && float.TryParse(args[1], NumberStyles.Float, CultureInfo.InvariantCulture, out float x)
                && float.TryParse(args[2], NumberStyles.Float, CultureInfo.InvariantCulture, out float y):
                ulong picked = inspector.PickAt(x, y);
                inspector.Rebuild();
                return picked == 0 ? "No widget there." : inspector.Describe(picked);
            case "select" when args.Length >= 2 && TryKey(args[1], out ulong key):
                if (!inspector.Select(key)) return "No widget with that key.";
                inspector.Rebuild();
                return inspector.Describe(key);
            case "info":
                return inspector.Selected == 0 ? "Nothing selected." : inspector.Describe(inspector.Selected);
            case "canvas" when args.Length >= 2 && int.TryParse(args[1], out int n) && n >= 1 && n <= screens.Count:
                inspector.Retarget(screens[n - 1]);
                inspector.Rebuild();
                return $"Inspecting canvas {n}/{screens.Count}.";
        }
        return "Usage: ui.inspect [on|off|pick x y|select key|info|canvas n]";
    }

    private static bool TryKey(string text, out ulong key) =>
        text.StartsWith("0x", StringComparison.OrdinalIgnoreCase)
            ? ulong.TryParse(text[2..], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out key)
            : ulong.TryParse(text, NumberStyles.Integer, CultureInfo.InvariantCulture, out key);
}

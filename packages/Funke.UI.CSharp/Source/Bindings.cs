using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>
/// Two-way links between native controls and <see cref="State{T}"/> values, and live values that update every frame
/// without a rebuild. In Build, add controls through the binding helpers (<c>bind.Toggle(tree, widget, sound)</c>): the
/// control shows the state, and the user's changes write it back (which rebuilds the view). Pass every event to
/// <see cref="Handle"/>. <see cref="Live(ulong, Func{float})"/> and <see cref="LiveText"/> push fast-changing numbers or
/// text (a charge bar, a timer) to a widget each <see cref="Update"/> without touching the tree. Call
/// <see cref="Clear"/> at the start of every Build.
/// </summary>
public sealed class Bindings
{
    private readonly Dictionary<ulong, Action<WidgetCanvas, WidgetEvent>> handlers = [];
    private readonly Dictionary<ulong, (Func<float> Read, float Shown)> liveValues = [];
    private readonly Dictionary<ulong, (Func<string> Read, string Shown)> liveTexts = [];
    private readonly List<(ulong, float)> shownValues = [];
    private readonly List<(ulong, string)> shownTexts = [];

    /// <summary>Forgets the links made by the last Build; the next Build makes them again.</summary>
    public void Clear()
    {
        handlers.Clear();
        liveValues.Clear();
        liveTexts.Clear();
    }

    /// <summary>A Toggle or Checkbox showing <paramref name="state"/>.</summary>
    public WidgetTree Toggle(WidgetTree tree, Widget widget, State<bool> state, ReadOnlySpan<char> label = default)
    {
        ArgumentNullException.ThrowIfNull(state);
        widget.Value = state.Value ? 1 : 0;
        handlers[widget.Id] = (_, e) => { if (e.Type == EventType.Change) state.Value = e.Value > .5f; };
        return tree.Add(widget, label);
    }

    /// <summary>A Slider or Progress showing <paramref name="state"/> (0 to 1, or <paramref name="min"/> to
    /// <paramref name="max"/>).</summary>
    public WidgetTree Slider(WidgetTree tree, Widget widget, State<float> state, float min = 0, float max = 1, ReadOnlySpan<char> label = default)
    {
        ArgumentNullException.ThrowIfNull(state);
        float span = max - min;
        widget.Value = span != 0 ? Math.Clamp((state.Value - min) / span, 0, 1) : 0;
        handlers[widget.Id] = (_, e) => { if (e.Type == EventType.Change) state.Value = min + e.Value * span; };
        return tree.Add(widget, label);
    }

    /// <summary>A Segmented, Tabs, Dropdown or Radio choice showing the index in <paramref name="state"/>; the widget's
    /// text lists the choices, one per line.</summary>
    public WidgetTree Choice(WidgetTree tree, Widget widget, State<int> state, ReadOnlySpan<char> choices, ReadOnlySpan<char> accessibleName = default)
    {
        ArgumentNullException.ThrowIfNull(state);
        widget.Value = state.Value;
        handlers[widget.Id] = (_, e) => { if (e.Type == EventType.Change) state.Value = (int)MathF.Round(e.Value); };
        return tree.Add(widget, choices, accessibleName);
    }

    /// <summary>A TextField showing <paramref name="state"/>; typing writes it back as the text changes.</summary>
    public WidgetTree Text(WidgetTree tree, Widget widget, State<string> state, ReadOnlySpan<char> accessibleName = default,
        ReadOnlySpan<char> hint = default)
    {
        ArgumentNullException.ThrowIfNull(state);
        handlers[widget.Id] = (canvas, e) => { if (e.Type == EventType.Edited) state.Value = canvas.GetText(widget.Id); };
        return tree.Add(widget, state.Value ?? "", accessibleName, hint);
    }

    /// <summary>A button that runs <paramref name="action"/> when clicked.</summary>
    public WidgetTree Button(WidgetTree tree, Widget widget, Action action, ReadOnlySpan<char> label, ReadOnlySpan<char> accessibleName = default)
    {
        ArgumentNullException.ThrowIfNull(action);
        handlers[widget.Id] = (_, e) => { if (e.Type == EventType.Click) action(); };
        return tree.Add(widget, label, accessibleName);
    }

    /// <summary>Runs <paramref name="handler"/> for every event of widget <paramref name="id"/>.</summary>
    public void On(ulong id, Action<WidgetEvent> handler)
    {
        ArgumentNullException.ThrowIfNull(handler);
        handlers[id] = (_, e) => handler(e);
    }

    /// <summary>Pushes <paramref name="read"/>'s value to the widget's Value (a Progress, Slider or Toggle) each Update,
    /// without a rebuild.</summary>
    public void Live(ulong id, Func<float> read)
    {
        ArgumentNullException.ThrowIfNull(read);
        liveValues[id] = (read, float.NaN);
    }

    /// <summary>Pushes <paramref name="read"/>'s text to the widget each Update, without a rebuild.</summary>
    public void LiveText(ulong id, Func<string> read)
    {
        ArgumentNullException.ThrowIfNull(read);
        liveTexts[id] = (read, "\0");
    }

    /// <summary>Writes the user's change to the bound state; true when the event belonged to a binding.</summary>
    public bool Handle(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!handlers.TryGetValue(e.Id, out var handler)) return false;
        handler(canvas, e);
        return true;
    }

    /// <summary>Pushes the live values that changed since the last frame.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        // Written back after the loops: a dictionary may not change while it is walked.
        shownValues.Clear();
        foreach (var (id, live) in liveValues)
        {
            float value = live.Read();
            if (value == live.Shown || !Ui.Exists(canvas, id)) continue;
            canvas.SetValue(id, value);
            shownValues.Add((id, value));
        }
        foreach (var (id, value) in shownValues) liveValues[id] = (liveValues[id].Read, value);
        shownTexts.Clear();
        foreach (var (id, live) in liveTexts)
        {
            string text = live.Read() ?? "";
            if (text == live.Shown || !Ui.Exists(canvas, id)) continue;
            canvas.SetText(id, text);
            shownTexts.Add((id, text));
        }
        foreach (var (id, text) in shownTexts) liveTexts[id] = (liveTexts[id].Read, text);
    }
}

/// <summary>
/// Widget keys from names, so separately built parts of a screen cannot collide: <c>Ids.Of("hud/crosshair")</c>
/// always gives the same key, and a scope (<c>var hud = new Ids("hud"); hud["crosshair"]</c>) keeps a part's names apart
/// from another's. Keys are 64-bit hashes with the top bit set, clear of the small numbers written by hand.
/// </summary>
public sealed class Ids(string scope)
{
    public string Scope { get; } = scope ?? "";

    public ulong this[string name] => Of(Scope.Length == 0 ? name : Scope + "/" + name);
    public ulong this[string name, int index] => this[$"{name}#{index}"];

    /// <summary>A scope inside this one.</summary>
    public Ids Child(string name) => new(Scope.Length == 0 ? name : Scope + "/" + name);

    /// <summary>The key for a name (FNV-1a), the same in every run.</summary>
    public static ulong Of(string name)
    {
        ArgumentNullException.ThrowIfNull(name);
        ulong hash = 14695981039346656037;
        foreach (char c in name)
        {
            hash ^= c;
            hash *= 1099511628211;
        }
        // Clear of hand-written keys, and leaves room below for a control's key range.
        return (hash | 0x8000_0000_0000_0000) & 0xFFFF_FFFF_FFFF_0000;
    }
}

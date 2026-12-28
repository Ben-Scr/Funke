using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>A color at a place along a gradient, from 0 to 1.</summary>
public readonly record struct GradientStop(float Position, uint Color);

/// <summary>
/// A gradient editor: the gradient on a bar (over a checkerboard, so transparency shows) with its color stops as
/// markers under it. Tap the bar or the marker track to add a stop with the color found there, drag a marker to move
/// it, drag it well away from the bar (or use the remove button) to remove it; a gradient keeps at least two stops. The chosen
/// stop's color is picked with a <see cref="ColorPicker"/> under the bar, opacity included. Each marker is focusable:
/// the keyboard and screen readers choose one and move it with the arrow keys. Read the result as <see cref="Stops"/>,
/// sample it with <see cref="Evaluate"/>, or put it on a widget with <see cref="ApplyTo"/> (Background, BackgroundEnd
/// and the gradient stops hint). Build it inside a WidgetView's Build, pass every event to HandleEvent and rebuild when
/// Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 1023</c>.
/// </summary>
public sealed class GradientEditor
{
    private const int k_MaxStops = 32, k_MaxChecks = 39;
    private readonly ulong first;
    private readonly List<GradientStop> stops = [new(0, 0x45c8aeff), new(1, 0x6c5ce7ff)];
    private int selected;
    private int dragging = -1;
    private bool removing, pressedEmpty;
    private float downX, downY;

    public GradientEditor(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 1024) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        Picker = new ColorPicker(firstId + 512) { ShowSwatches = false, FieldHeight = 150 };
        Picker.Changed += () => Changed?.Invoke();
        Picker.ColorChanged += color => SetColor(selected, color, false);
        Picker.ColorCommitted += color => SetColor(selected, color, true);
        SyncPicker();
        UiStrings.Track(this, static g => ((GradientEditor)g).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; EndDrag(); Picker.Enabled = value; Changed?.Invoke(); } }
    /// <summary>The gradient and its stops are shown, a stop can be chosen to see its color, but nothing changes.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; EndDrag(); Picker.ReadOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    private bool moved;
    private float grab;
    private void EndDrag() { dragging = -1; removing = pressedEmpty = false; }
    /// <summary>Fires on every change, also while a stop is dragged or its color picked.</summary>
    public event Action<IReadOnlyList<GradientStop>>? GradientChanged;
    /// <summary>Fires when an edit is finished: a stop let go, added, removed or its color settled.</summary>
    public event Action<IReadOnlyList<GradientStop>>? GradientCommitted;

    /// <summary>The picker for the chosen stop's color; set its look (ShowAlpha, ShowHex, Swatches) as you like.</summary>
    public ColorPicker Picker { get; }
    /// <summary>The stops by position.</summary>
    public IReadOnlyList<GradientStop> Stops => stops;
    public int SelectedIndex => selected;
    public bool ShowPicker { get; set; } = true;
    /// <summary>The accessible name; unset reads "gradientEditor.name" from <see cref="UiStrings"/>.</summary>
    public string Name { get => name ?? UiStrings.Get("gradientEditor.name"); set => name = value; }
    private string? name;

    public float BarHeight { get; set; } = 36;
    public float MarkerSize { get; set; } = 22;
    public float FontSize { get; set; } = 17;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint ButtonColor { get; set; } = 0x233048ff;

    private float Inset => (MarkerSize + 4) / 2;
    private ulong Bar => first + 1;
    private ulong Track => first + 2;
    private ulong Fill => first + 3;
    private ulong Input => first + 4;
    private ulong Remove => first + 5;
    private ulong Info => first + 6;
    private ulong Surface => first + 7;
    private ulong Marker(int i) => first + 64 + (ulong)i * 8;

    /// <summary>Replaces the stops; at least two, at most 32.</summary>
    public void SetStops(IEnumerable<GradientStop> value)
    {
        ArgumentNullException.ThrowIfNull(value);
        var list = value.Select(s => new GradientStop(Math.Clamp(float.IsFinite(s.Position) ? s.Position : 0, 0, 1), s.Color)).OrderBy(s => s.Position).Take(k_MaxStops).ToList();
        if (list.Count == 0) list.Add(new(0, 0xffffffff));
        if (list.Count == 1) list.Add(new(1, list[0].Color));
        stops.Clear();
        stops.AddRange(list);
        selected = Math.Clamp(selected, 0, stops.Count - 1);
        SyncPicker();
        Changed?.Invoke();
    }

    /// <summary>The gradient's color at <paramref name="t"/>, blending the neighbouring stops channel by channel.</summary>
    public uint Evaluate(float t)
    {
        t = Math.Clamp(t, 0, 1);
        if (t <= stops[0].Position) return stops[0].Color;
        for (int i = 1; i < stops.Count; ++i)
        {
            if (t > stops[i].Position) continue;
            var a = stops[i - 1];
            var b = stops[i];
            float span = b.Position - a.Position;
            return Mix(a.Color, b.Color, span <= 0 ? 1 : (t - a.Position) / span);
        }
        return stops[^1].Color;
    }

    private static uint Mix(uint a, uint b, float t)
    {
        uint result = 0;
        for (int shift = 0; shift < 32; shift += 8)
        {
            float x = (a >> shift & 255) + ((float)(b >> shift & 255) - (a >> shift & 255)) * t;
            result |= (uint)Math.Clamp(MathF.Round(x), 0, 255) << shift;
        }
        return result;
    }

    /// <summary>The gradient as "position color" pairs, the format of the gradient stops hint ("0 #45c8aeff, 1 #6c5ce7ff").</summary>
    public string ToText() => Gradient.Stops(stops.Select(s => (s.Position, s.Color)).ToArray());

    /// <summary>Reads "position color" pairs separated by commas; colors as #rrggbb or #rrggbbaa, positions 0 to 1 (or percent).</summary>
    public static bool TryParse(string? text, out List<GradientStop> result)
    {
        result = [];
        if (string.IsNullOrWhiteSpace(text)) return false;
        foreach (var part in text.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
        {
            var bits = part.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if (bits.Length != 2) return false;
            string at = bits[0];
            bool percent = at.EndsWith('%');
            if (!float.TryParse(percent ? at[..^1] : at, NumberStyles.Float, CultureInfo.InvariantCulture, out float position)
                || !float.IsFinite(position)) return false;
            if (!ColorPicker.TryParseHex(bits[1], out uint color)) return false;
            result.Add(new(Math.Clamp(percent ? position / 100 : position, 0, 1), color));
        }
        result.Sort((a, b) => a.Position.CompareTo(b.Position));
        return result.Count > 0;
    }

    /// <summary>Puts the gradient on a box or path: Background and BackgroundEnd are its ends and the hint holds every stop.
    /// Pass the returned hint to WidgetTree.Add.</summary>
    public string ApplyTo(ref Widget widget)
    {
        widget.Background = Evaluate(0);
        widget.BackgroundEnd = Evaluate(1);
        return ToText();
    }

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        selected = Math.Clamp(selected, 0, stops.Count - 1);
        tree.Add(new(first, Kind.Column, parent) { Height = -1, Gap = 12 }, "", Name).Part("gradientEditor");
        // One surface takes the presses on the bar and the marker track. The bar is inset by half a marker on each
        // side, so a marker aligned by its stop's position (AlignX) points exactly at that place on the bar.
        float markerTop = BarHeight + 4, inset = Inset, size = MarkerSize + 4;
        tree.Add(new(Surface, Kind.Stack, first) { Height = markerTop + size + 8, Options = Options.PointerEvents });
        tree.Add(new(first + 12, Kind.Row, Surface) { Height = BarHeight, Options = Options.ExcludeSemantics });
        tree.Add(new(first + 13, Kind.Spacer, first + 12) { Width = inset });
        tree.Add(new(Bar, Kind.Stack, first + 12) { Radius = 10, Background = 0xf2f4f8ff, Options = Options.ClipChildren }).Part("gradientEditor.bar");
        tree.Add(new(first + 14, Kind.Spacer, first + 12) { Width = inset });
        // A checkerboard behind the colors, so transparent stops read as such.
        tree.Add(new(first + 8, Kind.Grid, Bar) { Columns = (uint)k_MaxChecks, RowHeight = BarHeight / 2 });
        for (int i = 0; i < k_MaxChecks * 2; ++i)
            tree.Add(new(first + 384 + (ulong)i, Kind.Box, first + 8) { Background = (i / k_MaxChecks + i % k_MaxChecks) % 2 == 0 ? 0xc5cad3ffu : 0x00000001u });
        var fill = new Widget(Fill, Kind.Box, Bar);
        string hint = ApplyTo(ref fill);
        tree.Add(fill, "", "", hint);
        tree.Add(new(first + 9, Kind.Box, Bar) { BorderWidth = 1, BorderColor = 0xffffff30, Radius = 10 }).Part("gradientEditor.barFrame");
        for (int i = 0; i < stops.Count; ++i)
        {
            var stop = stops[i];
            bool chosen = i == selected, lifted = chosen && removing;
            ulong marker = Marker(i);
            float swatch = chosen ? size : MarkerSize;
            tree.Add(new(marker, Kind.Button, Surface)
            {
                Width = size, Height = size + 6, AlignX = stop.Position, Y = markerTop, Padding = 0, Radius = -1, Background = 0x00000001,
                BorderWidth = -1, ZIndex = chosen ? 3 : 2
            }, "", UiStrings.Format("gradientEditor.stop", i + 1, stops.Count, MathF.Round(stop.Position * 100), ColorPicker.HexText(stop.Color)));
            // A pointer up to the bar over a swatch of the stop's color; a stop dragged away fades to show it will go.
            tree.Add(new(marker + 1, Kind.Path, marker)
            {
                Width = 12, Height = 7, AlignX = .5f, Fit = ImageFit.Stretch, Background = chosen ? AccentColor : 0xffffffff, Options = Options.ExcludeSemantics
            }, "M0 0M10 7M5 0L10 7H0Z").Part(chosen ? "gradientEditor.pointer gradientEditor.pointer.chosen" : "gradientEditor.pointer");
            tree.Add(new(marker + 2, Kind.Box, marker)
            {
                Y = 6, AlignX = .5f, Width = swatch, Height = swatch, Radius = 6, Background = lifted ? stop.Color & 0xffffff40 : stop.Color | 255,
                BorderWidth = chosen ? 3 : 2, BorderColor = chosen ? AccentColor : 0xffffffff, ShadowColor = 0x00000070, ShadowBlur = 6, ShadowY = 2,
                Options = Options.ExcludeSemantics
            }).Part(chosen ? "gradientEditor.marker gradientEditor.marker.chosen" : "gradientEditor.marker");
        }
        // Arrow keys and screen readers move the chosen stop through a native slider that draws only its focus ring.
        tree.Add(new(Input, Kind.Slider, Surface) { Height = BarHeight, Radius = 10, Value = stops[selected].Position, Options = Options.Headless },
            "", UiStrings.Format("gradientEditor.stopPosition", selected + 1));
        tree.Add(new(Info, Kind.Row, first) { Height = 40, Gap = 12 }).Part("gradientEditor.info");
        tree.Add(new(first + 10, Kind.Text, Info)
        {
            Width = -1, Height = 40, FontSize = FontSize, Foreground = MutedTextColor, Align = TextAlign.Left
        }, UiStrings.Format("gradientEditor.selected", selected + 1, stops.Count, MathF.Round(stops[selected].Position * 100), ColorPicker.HexText(stops[selected].Color)))
            .Part("gradientEditor.readout");
        tree.Add(new(first + 11, Kind.Spacer, Info));
        tree.Add(new(Remove, Kind.Button, Info)
        {
            Width = -1, Height = 40, Padding = 14, Radius = 10, FontSize = FontSize, Background = ButtonColor, Foreground = TextColor,
            Options = stops.Count <= 2 || readOnly ? Options.Disabled : Options.None
        }, UiStrings.Get("gradientEditor.removeStop"), UiStrings.Format("gradientEditor.removeStopNumber", selected + 1)).Part("button.secondary gradientEditor.remove");
        if (ShowPicker) Picker.Build(tree, first);
    }

    private float PositionAt(WidgetCanvas canvas, float x)
    {
        if (!canvas.TryGetBounds(Surface, out var surface)) return 0;
        return (x - surface.X - Inset) / Math.Max(1, surface.Width - 2 * Inset);
    }

    private int StopAt(WidgetCanvas canvas, float x, float reach)
    {
        if (!canvas.TryGetBounds(Surface, out var surface)) return -1;
        float span = Math.Max(1, surface.Width - 2 * Inset), best = reach;
        int found = -1;
        // The chosen stop wins ties, so stacked stops can be pulled apart.
        for (int i = 0; i < stops.Count; ++i)
        {
            float d = MathF.Abs(surface.X + Inset + stops[i].Position * span - x) - (i == selected ? .5f : 0);
            if (d < best) { best = d; found = i; }
        }
        return found;
    }

    /// <summary>Adds a stop with the gradient's color at that place and chooses it.</summary>
    public int AddStop(float position)
    {
        if (stops.Count >= k_MaxStops) return -1;
        position = Math.Clamp(position, 0, 1);
        var stop = new GradientStop(position, Evaluate(position));
        int index = stops.FindIndex(s => s.Position > position);
        if (index < 0) index = stops.Count;
        stops.Insert(index, stop);
        selected = index;
        SyncPicker();
        Notify(true);
        return index;
    }

    public bool RemoveStop(int index)
    {
        if (stops.Count <= 2 || index < 0 || index >= stops.Count) return false;
        stops.RemoveAt(index);
        selected = Math.Clamp(index > 0 ? index - 1 : 0, 0, stops.Count - 1);
        SyncPicker();
        Notify(true);
        return true;
    }

    public void Select(int index)
    {
        selected = Math.Clamp(index, 0, stops.Count - 1);
        SyncPicker();
        Changed?.Invoke();
    }

    /// <summary>Moves a stop, keeping the list in order; returns its new index.</summary>
    public int MoveStop(int index, float position, bool commit = false)
    {
        if (index < 0 || index >= stops.Count) return index;
        var stop = stops[index] with { Position = Math.Clamp(position, 0, 1) };
        stops.RemoveAt(index);
        int at = stops.FindIndex(s => s.Position > stop.Position);
        if (at < 0) at = stops.Count;
        stops.Insert(at, stop);
        if (selected == index) selected = at;
        else if (index < selected && at >= selected) --selected;
        else if (index > selected && at <= selected) ++selected;
        Notify(commit);
        return at;
    }

    private void SetColor(int index, uint color, bool commit)
    {
        if (readOnly || index < 0 || index >= stops.Count) return;
        if (stops[index].Color == color && !commit) return;
        stops[index] = stops[index] with { Color = color };
        Notify(commit);
    }

    private void SyncPicker()
    {
        if (selected >= 0 && selected < stops.Count && Picker.Color != stops[selected].Color) Picker.Color = stops[selected].Color;
    }

    private void Notify(bool commit)
    {
        GradientChanged?.Invoke(stops);
        if (commit) GradientCommitted?.Invoke(stops);
        Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 1024) return false;
        if (Picker.HandleEvent(canvas, e)) return true;
        if (e.Type == EventType.Click && e.Id >= Marker(0) && e.Id < Marker(k_MaxStops) && (e.Id - Marker(0)) % 8 == 0)
        {
            int index = (int)((e.Id - Marker(0)) / 8);
            if (index < stops.Count && dragging < 0) Select(index);
            return true;
        }
        if (readOnly)
        {
            // Read-only still lets a press choose a stop to see its color.
            if (e.Type == EventType.PointerDown && e.Id == Surface && StopAt(canvas, e.X, MarkerSize) is var hit and >= 0) Select(hit);
            return true;
        }
        if (e.Id == Input && e.Type == EventType.Change)
        {
            MoveStop(selected, e.Value, true);
            canvas.SetValue(Input, stops[selected].Position);
            return true;
        }
        if (e.Id == Remove && e.Type == EventType.Click) { RemoveStop(selected); return true; }
        if (e.Id != Surface) return true;
        switch (e.Type)
        {
            case EventType.PointerDown:
            {
                downX = e.X;
                downY = e.Y;
                removing = false;
                int hit = StopAt(canvas, e.X, MarkerSize * .75f);
                pressedEmpty = hit < 0;
                if (hit >= 0)
                {
                    canvas.ClaimPointer(Surface);
                    dragging = hit;
                    moved = false;
                    grab = stops[hit].Position - PositionAt(canvas, e.X);
                    if (selected != hit) Select(hit);
                }
                return true;
            }
            case EventType.PointerMove when dragging >= 0:
            {
                // Dragged far below the markers, the stop shows as removed and goes on release.
                bool away = canvas.TryGetBounds(Surface, out var surface) && (e.Y > surface.Y + surface.Height + 40 || e.Y < surface.Y - 40) && stops.Count > 2;
                if (away != removing) { removing = away; Changed?.Invoke(); }
                moved |= away || MathF.Abs(e.X - downX) > 3;
                if (!away && moved) dragging = MoveStop(dragging, PositionAt(canvas, e.X) + grab);
                return true;
            }
            case EventType.PointerUp when dragging >= 0:
            {
                int index = dragging;
                dragging = -1;
                if (removing) { removing = false; RemoveStop(index); }
                else if (moved) Notify(true);
                return true;
            }
            case EventType.PointerUp when pressedEmpty:
                pressedEmpty = false;
                // A tap on the bar or the track (not a drag across it) adds a stop there.
                if (MathF.Abs(e.X - downX) + MathF.Abs(e.Y - downY) < 8) AddStop(PositionAt(canvas, e.X));
                return true;
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        BorderColor = p.Border;
        ButtonColor = p.Surface;
        Picker.Apply(p);
        Changed?.Invoke();
    }
}

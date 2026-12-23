using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace Funke.UI.Widgets;

public enum ChartKind { Line, Bar, Donut }

/// <summary>One row of numbers in a chart, drawn in its color. A donut uses the first series, one slice per value.</summary>
public sealed record ChartSeries(string Name, IReadOnlyList<double> Values, uint Color)
{
    /// <summary>Donut slices take these colors in turn; null uses the chart's palette.</summary>
    public IReadOnlyList<uint>? SliceColors { get; init; }
}

/// <summary>
/// Line, bar and donut charts drawn from widgets: grid lines with rounded axis numbers, labels along the bottom, a
/// legend, and a tap or hover that shows the values at that point (or the slice of a donut) in a bubble. Build it
/// inside a WidgetView's Build, pass every event to HandleEvent, call Update every frame and rebuild when Changed fires.
/// It uses the widget keys from <c>firstId</c> up to <c>firstId + 65535</c>; a line or bar chart shows up to 16 series of
/// 900 points.
/// </summary>
public sealed class Chart
{
    private const int k_MaxSeries = 16, k_MaxPoints = 900, k_MaxLabels = 250;
    private readonly ulong first;
    private float plotWidth = 600, plotHeight = 300;
    private int selected = -1;

    public Chart(ulong firstId, ChartKind kind = ChartKind.Line)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 65536) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        Type = kind;
        UiStrings.Track(this, static c => ((Chart)c).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Points cannot be picked or hovered. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>A point, bar group or slice was picked: its index, or -1 when the pick was cleared.</summary>
    public event Action<int>? Selected;

    public ChartKind Type { get; set; }
    public List<ChartSeries> Series { get; } = [];
    /// <summary>One label per point along the bottom; a donut names its slices with them.</summary>
    public List<string> Labels { get; } = [];
    /// <summary>The value axis; null fits the data, rounded to tidy numbers. Bars always include zero.</summary>
    public double? Min { get; set; }
    public double? Max { get; set; }
    public int GridLines { get; set; } = 4;
    public bool ShowLegend { get; set; } = true;
    public bool ShowDots { get; set; } = true;
    /// <summary>Line charts: a curve through the points instead of straight lines.</summary>
    public bool Smooth { get; set; }
    /// <summary>Line charts: each series' area under its line, fading from its color down to clear.</summary>
    public bool ShowArea { get; set; }
    /// <summary>Writes the numbers on the axis and in the bubble; null uses up to two decimals.</summary>
    public Func<double, string>? Format { get; set; }
    /// <summary>Shown under a donut's total in its middle.</summary>
    public string TotalText { get => totalText ?? UiStrings.Get("chart.total"); set => totalText = value; }
    private string? totalText;

    public float LineWidth { get; set; } = 3;
    public float FontSize { get; set; } = 16;
    public float AxisWidth { get; set; } = 52;
    /// <summary>The donut's ring as a share of its radius.</summary>
    public float RingShare { get; set; } = .38f;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint GridColor { get; set; } = 0xffffff14;
    public uint TooltipColor { get; set; } = 0x0d1219f2;
    /// <summary>What the chart sits on; bars and slices that are not picked fade toward it.</summary>
    public uint Background { get; set; } = 0x1a2232ff;
    public uint[] Palette { get; set; } = [0x45c8aeff, 0x6c8ae2ff, 0xf2c14eff, 0xe25c7aff, 0x9b7be2ff, 0x5cb6e2ff, 0xe2735cff, 0x4fae74ff];

    /// <summary>The picked index, or -1.</summary>
    public int SelectedIndex => selected;

    public string Text(double value) => Format?.Invoke(value) ?? value.ToString("#,0.##", CultureInfo.InvariantCulture);

    public void Select(int index)
    {
        int count = Type == ChartKind.Donut ? Series.FirstOrDefault()?.Values.Count ?? 0 : Points;
        index = index >= 0 && index < count ? index : -1;
        if (index == selected) return;
        selected = index;
        Selected?.Invoke(index);
        Changed?.Invoke();
    }

    private int Points => Series.Count == 0 ? 0 : Math.Min(k_MaxPoints, Series.Max(s => s.Values.Count));
    private ulong Plot => first + 60;
    private ulong Segment(int series, int point) => first + 1000 + (ulong)series * 2000 + (ulong)point;
    private ulong Dot(int series, int point) => Segment(series, point) + 1000;
    private ulong Piece(int n) => first + 40_000 + (ulong)n;

    // Tidy axis ends and step: 1, 2, 2.5 or 5 times a power of ten.
    private (double Low, double High, double Step) Axis()
    {
        var values = Series.Take(k_MaxSeries).SelectMany(s => s.Values.Take(k_MaxPoints)).Where(double.IsFinite).ToList();
        double low = Min ?? (values.Count > 0 ? values.Min() : 0), high = Max ?? (values.Count > 0 ? values.Max() : 1);
        if (Type == ChartKind.Bar) { low = Math.Min(low, 0); high = Math.Max(high, 0); }
        if (high <= low) high = low + 1;
        int lines = Math.Clamp(GridLines, 1, 20);
        double raw = (high - low) / lines, power = Math.Pow(10, Math.Floor(Math.Log10(raw)));
        double step = new[] { 1, 2, 2.5, 5, 10 }.Select(f => f * power).First(s => s >= raw);
        double start = Min ?? Math.Floor(low / step) * step, end = Max ?? Math.Ceiling(high / step) * step;
        if (end <= start) end = start + step;
        return (start, end, step);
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
        tree.Add(new(first, Kind.Column, parent) { Gap = 10 }, "", ChartName()).Part("chart");
        // The data may have shrunk since the choice.
        if (selected >= (Type == ChartKind.Donut ? Series.FirstOrDefault()?.Values.Count ?? 0 : Points)) selected = -1;
        if (ShowLegend && Series.Count > 0) BuildLegend(tree);
        if (Type == ChartKind.Donut) { BuildDonut(tree); return; }

        var (low, high, step) = Axis();
        tree.Add(new(first + 40, Kind.Row, first) { Gap = 8 });
        tree.Add(new(first + 41, Kind.Stack, first + 40) { Width = AxisWidth, Options = Options.ExcludeSemantics });
        tree.Add(new(Plot, Kind.Stack, first + 40) { Options = Options.PointerEvents | Options.ExcludeSemantics }).Part("chart.plot");
        // A fixed Max need not be a step: the last line stays inside the plot.
        int lines = (int)Math.Floor((high - low) / step + 1e-6);
        for (int k = 0; k <= Math.Min(lines, 20); ++k)
        {
            double value = low + k * step;
            float y = plotHeight * (1 - (float)((value - low) / (high - low)));
            tree.Add(new(first + 330 + (ulong)k, Kind.Box, Plot) { Y = y, Height = 1, Background = GridColor }).Part("chart.gridLine");
            tree.Add(new(first + 100 + (ulong)k, Kind.Text, first + 41)
            {
                // Kept inside the axis, so the top and bottom numbers are not cut off.
                Y = Math.Clamp(y - FontSize * .7f, 0, Math.Max(0, plotHeight - FontSize * 1.4f)), Height = FontSize * 1.4f, FontSize = FontSize * .85f, Foreground = MutedTextColor, Align = TextAlign.Right
            }, Text(value)).Part("chart.axisLabel");
        }
        int points = Points;
        float X(int j) => points <= 1 ? plotWidth / 2 : Type == ChartKind.Bar ? (j + .5f) * plotWidth / points : j * plotWidth / (points - 1);
        float Y(double v) => plotHeight * (1 - (float)((Math.Clamp(v, low, high) - low) / (high - low)));
        for (int s = 0; s < Math.Min(Series.Count, k_MaxSeries); ++s)
        {
            var series = Series[s];
            int n = Math.Min(series.Values.Count, k_MaxPoints);
            if (Type == ChartKind.Bar)
            {
                int count = Math.Min(Series.Count, k_MaxSeries);
                float group = plotWidth / Math.Max(1, points), bar = group * .72f / count;
                for (int j = 0; j < n; ++j)
                {
                    if (!double.IsFinite(series.Values[j])) continue;
                    float top = Y(Math.Max(series.Values[j], 0)), bottom = Y(Math.Min(series.Values[j], 0));
                    tree.Add(new(Segment(s, j), Kind.Box, Plot)
                    {
                        X = X(j) - group * .36f + s * bar, Y = top, Width = Math.Max(1, bar - 2), Height = Math.Max(1, bottom - top),
                        Radius = Math.Min(5, bar / 3), Background = selected < 0 || selected == j ? series.Color : Dim(series.Color)
                    }).Part(selected == j ? "chart.bar chart.bar.selected" : "chart.bar");
                }
                continue;
            }
            if (n > 1)
            {
                // One shape per series, in plot units: the line, and under it the area down to the axis.
                // A value that is not a number leaves a gap.
                var line = new PathData();
                string area = "";
                float floor = Y(Math.Max(low, Math.Min(0, high)));
                for (int from = 0; from < n; ++from)
                {
                    var path = new List<(float X, float Y)>();
                    for (; from < n && double.IsFinite(series.Values[from]); ++from) path.Add((X(from), Y(series.Values[from])));
                    if (path.Count < 2) continue;
                    var part = new PathData();
                    if (Smooth) part.Smooth(path); else part.Polyline(path);
                    if (Smooth) line.Smooth(path); else line.Polyline(path);
                    area += (area.Length > 0 ? " " : "") + part + $" L{path[^1].X.ToString("0.##", CultureInfo.InvariantCulture)} {floor.ToString("0.##", CultureInfo.InvariantCulture)}" +
                        $" L{path[0].X.ToString("0.##", CultureInfo.InvariantCulture)} {floor.ToString("0.##", CultureInfo.InvariantCulture)} Z";
                }
                if (ShowArea && area.Length > 0)
                {
                    tree.Add(new(Segment(s, 1), Kind.Path, Plot)
                    {
                        Background = Ui.Fade(series.Color, 0x66), BackgroundEnd = Ui.Fade(series.Color, 0), GradientAngle = 90, Options = Options.ExcludeSemantics
                    }, area).Part("chart.area");
                }
                if (area.Length > 0) tree.Add(new(Segment(s, 0), Kind.Path, Plot)
                {
                    BorderWidth = LineWidth, BorderColor = series.Color, Options = Options.ExcludeSemantics
                }, line.ToString()).Part("chart.line");
            }
            if (ShowDots || n == 1)
                for (int j = 0; j < n; ++j)
                {
                    if (!double.IsFinite(series.Values[j])) continue;
                    float size = j == selected ? LineWidth * 4 : LineWidth * 2.4f;
                    tree.Add(new(Dot(s, j), Kind.Box, Plot)
                    {
                        X = X(j) - size / 2, Y = Y(series.Values[j]) - size / 2, Width = size, Height = size, Radius = size / 2,
                        Background = series.Color, BorderWidth = j == selected ? 2 : -1, BorderColor = 0xffffffff
                    }).Part(j == selected ? "chart.dot chart.dot.selected" : "chart.dot");
                }
        }
        if (Labels.Count > 0)
        {
            tree.Add(new(first + 61, Kind.Stack, first) { Height = FontSize * 1.5f, Options = Options.ExcludeSemantics });
            // Labels thin out so they do not overlap: every second, third, ... one when they are crowded.
            int labels = Math.Min(Labels.Count, points);
            int every = Math.Max(1, Math.Max((int)Math.Ceiling(points * FontSize * 3.2f / Math.Max(1, plotWidth)), (labels + k_MaxLabels - 1) / k_MaxLabels));
            for (int j = 0; j < labels; j += every)
            {
                // Centered under its point; one that would stick out past an end lines up with that end instead.
                float left = AxisWidth + 8 + X(j) - 60, limit = AxisWidth + 8 + plotWidth - 120;
                tree.Add(new(first + 400 + (ulong)(j / every), Kind.Text, first + 61)
                {
                    X = Math.Clamp(left, 0, Math.Max(0, limit)), Width = 120, FontSize = FontSize * .85f, Foreground = MutedTextColor,
                    Align = left > limit ? TextAlign.Right : left < 0 ? TextAlign.Left : TextAlign.Center
                }, Labels[j]).Part("chart.label");
            }
        }
        if (selected >= 0 && selected < points) BuildBubble(tree, X(selected),
            Series.Where(s => selected < s.Values.Count && double.IsFinite(s.Values[selected])).Select(s => Y(s.Values[selected])).DefaultIfEmpty(plotHeight / 2).Min());
    }

    private string ChartName() =>
        string.Join("; ", Series.Take(k_MaxSeries).Select(s => $"{s.Name}: {string.Join(", ", s.Values.Take(50).Select(Text))}"));

    private void BuildLegend(WidgetTree tree)
    {
        tree.Add(new(first + 1, Kind.Wrap, first) { Height = -1, Gap = 16, Options = Options.ExcludeSemantics }).Part("chart.legend");
        var entries = Type == ChartKind.Donut
            ? Series[0].Values.Take(k_MaxSeries).Select((_, i) => (Name: i < Labels.Count ? Labels[i] : $"{i + 1}", Color: SliceColor(i))).ToList()
            : Series.Take(k_MaxSeries).Select(s => (s.Name, s.Color)).ToList();
        for (int i = 0; i < entries.Count; ++i)
        {
            ulong row = first + 2 + (ulong)i * 2;
            tree.Add(new(row, Kind.Row, first + 1) { Width = -1, Height = FontSize * 1.5f, Gap = 8 });
            tree.Add(new(row + 1, Kind.Box, row) { Width = 12, Height = 12, AlignY = .5f, Radius = 3, Background = entries[i].Color }).Part("chart.legendSwatch");
            tree.Add(new(first + 62_000 + (ulong)i, Kind.Text, row) { Width = -1, AlignY = .5f, FontSize = FontSize * .9f, Foreground = TextColor }, entries[i].Name).Part("chart.legendText");
        }
    }

    private uint Dim(uint color)
    {
        uint Channel(int shift) => (uint)Math.Round(((color >> shift) & 255) * .45 + ((Background >> shift) & 255) * .55) << shift;
        return Channel(24) | Channel(16) | Channel(8) | 255;
    }

    private uint SliceColor(int i)
    {
        var own = Series.Count > 0 ? Series[0].SliceColors : null;
        if (own is { Count: > 0 }) return own[i % own.Count];
        return Palette.Length > 0 ? Palette[i % Palette.Length] : 0x45c8aeff;
    }

    private void BuildBubble(WidgetTree tree, float x, float y)
    {
        ulong bubble = first + 39_000;
        tree.Add(new(first + 39_010, Kind.Box, Plot) { X = x, Width = 1, Background = Ui.Fade(TextColor, 0x40) }).Part("chart.cursor");
        float width = 170, left = Math.Clamp(x + 14, 0, Math.Max(0, plotWidth - width));
        if (x + 14 + width > plotWidth) left = Math.Max(0, x - 14 - width);
        tree.Add(new(bubble, Kind.Column, Plot)
        {
            X = left, Y = Math.Clamp(y - 20, 0, Math.Max(0, plotHeight - 100)), Width = width, Height = -1, Padding = 10, Gap = 4,
            Radius = 10, Background = TooltipColor, BorderWidth = 1, BorderColor = Ui.Fade(TextColor, 0x30), ZIndex = 5
        }).Part("chart.tooltip");
        if (selected < Labels.Count)
            tree.Add(new(bubble + 1, Kind.Text, bubble) { Height = FontSize * 1.4f, FontSize = FontSize * .85f, Foreground = MutedTextColor, Align = TextAlign.Left }, Labels[selected])
                .Part("chart.tooltipLabel");
        for (int s = 0; s < Math.Min(Series.Count, k_MaxSeries); ++s)
        {
            if (selected >= Series[s].Values.Count || !double.IsFinite(Series[s].Values[selected])) continue;
            ulong row = bubble + 2 + (ulong)s * 3;
            tree.Add(new(row, Kind.Row, bubble) { Height = FontSize * 1.4f, Gap = 6 });
            tree.Add(new(row + 1, Kind.Box, row) { Width = 8, Height = 8, AlignY = .5f, Radius = 4, Background = Series[s].Color });
            tree.Add(new(row + 2, Kind.Text, row) { AlignY = .5f, FontSize = FontSize * .9f, Foreground = TextColor, Align = TextAlign.Left, Style = FontStyle.Bold },
                Text(Series[s].Values[selected])).Part("chart.tooltipValue");
        }
    }

    private void BuildDonut(WidgetTree tree)
    {
        tree.Add(new(Plot, Kind.Stack, first) { Options = Options.PointerEvents | Options.ExcludeSemantics }).Part("chart.plot");
        if (Series.Count == 0) return;
        var values = Series[0].Values.Select(v => Math.Max(0, double.IsFinite(v) ? v : 0)).ToList();
        double total = values.Sum();
        float radius = Math.Min(plotWidth, plotHeight) / 2 - 4, thick = radius * RingShare, mid = radius - thick / 2;
        float cx = plotWidth / 2, cy = plotHeight / 2;
        int piece = 0;
        double start = -Math.PI / 2;
        for (int i = 0; i < values.Count && total > 0; ++i)
        {
            double sweep = values[i] / total * Math.PI * 2;
            // The picked slice stands out by 4 units on each side of the ring.
            float grow = i == selected ? 4 : 0;
            uint color = selected < 0 || selected == i ? SliceColor(i) : Dim(SliceColor(i));
            if (sweep > 0 && piece < 4096)
                tree.Add(new(Piece(piece++), Kind.Path, Plot) { Background = color, Options = Options.ExcludeSemantics },
                    // Each slice reaches a little under the next one, so no seam shows between them.
                    new PathData().Ring(cx, cy, mid + thick / 2 + grow, mid - thick / 2 - grow, (float)(start * 180 / Math.PI), (float)(sweep * 180 / Math.PI) + (i + 1 < values.Count ? .5f : 0)).ToString())
                    .Part(i == selected ? "chart.slice chart.slice.selected" : "chart.slice");
            start += sweep;
        }
        bool picked = selected >= 0 && selected < values.Count;
        string big = picked ? Text(values[selected]) : Text(total);
        string small = picked ? (selected < Labels.Count ? Labels[selected] : $"{selected + 1}") + $" · {values[selected] / Math.Max(1e-9, total):0%}" : TotalText;
        tree.Add(new(first + 39_990, Kind.Column, Plot) { Width = radius * 1.2f, Height = -1, AlignX = .5f, AlignY = .5f, Gap = 2 });
        tree.Add(new(first + 39_991, Kind.Text, first + 39_990) { Height = FontSize * 2.2f, FontSize = FontSize * 1.7f, Style = FontStyle.Bold, Foreground = TextColor }, big).Part("chart.centerValue");
        tree.Add(new(first + 39_992, Kind.Text, first + 39_990) { Height = FontSize * 1.4f, FontSize = FontSize * .9f, Foreground = MutedTextColor }, small).Part("chart.centerLabel");
    }

    /// <summary>Follows the plot's size.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (canvas.TryGetBounds(Plot, out var plot) && plot.Width > 0 && plot.Height > 0 &&
            (MathF.Abs(plot.Width - plotWidth) > .5f || MathF.Abs(plot.Height - plotHeight) > .5f))
        {
            (plotWidth, plotHeight) = (plot.Width, plot.Height);
            Changed?.Invoke();
        }
    }

    private int Pick(WidgetCanvas canvas, float x, float y)
    {
        if (!canvas.TryGetBounds(Plot, out var plot)) return -1;
        float px = x - plot.X, py = y - plot.Y;
        if (Type == ChartKind.Donut)
        {
            if (Series.Count == 0) return -1;
            float dx = px - plotWidth / 2, dy = py - plotHeight / 2, radius = Math.Min(plotWidth, plotHeight) / 2 - 4;
            float distance = MathF.Sqrt(dx * dx + dy * dy);
            if (distance > radius + 8 || distance < radius * (1 - RingShare) - 8) return -1;
            double angle = (Math.Atan2(dy, dx) + Math.PI / 2 + Math.PI * 4) % (Math.PI * 2);
            var values = Series[0].Values.Select(v => Math.Max(0, double.IsFinite(v) ? v : 0)).ToList();
            double total = values.Sum(), at = 0;
            for (int i = 0; i < values.Count && total > 0; ++i)
            {
                at += values[i] / total * Math.PI * 2;
                if (angle <= at) return i;
            }
            return -1;
        }
        int points = Points;
        if (points == 0) return -1;
        float share = Math.Clamp(px / Math.Max(1, plotWidth), 0, 1);
        return Type == ChartKind.Bar ? Math.Min(points - 1, (int)(share * points)) : (int)Math.Round(share * (points - 1));
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Id >= first && e.Id < first + 65536) return true;
        if (e.Id < first || e.Id >= first + 65536) return false;
        if (e.Id != Plot) return true;
        switch (e.Type)
        {
            case EventType.PointerDown:
            {
                int index = Pick(canvas, e.X, e.Y);
                // A second tap on the same spot clears the bubble.
                Select(index == selected && Type == ChartKind.Donut ? -1 : index);
                return true;
            }
            case EventType.PointerMove when Type != ChartKind.Donut:
                Select(Pick(canvas, e.X, e.Y));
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
        GridColor = p.Line;
        TooltipColor = Ui.Fade(p.Panel, 0xf2);
        Background = p.Panel;
        Changed?.Invoke();
    }
}

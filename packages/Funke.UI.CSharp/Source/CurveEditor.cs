using System;
using System.Collections.Generic;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>Ready shapes for <see cref="CurveEditor.ApplyPreset"/>, on the 0 to 1 square.</summary>
public enum CurvePreset { Linear, EaseIn, EaseOut, EaseInOut, Constant, Overshoot, Bell }

/// <summary>
/// An animation curve editor for the engine's <see cref="Graph"/> (the curve fields of scripts): keys joined by cubic
/// curves, each with an in and an out handle. Tap a key to choose it and drag it (it stays between its neighbours);
/// drag a handle of the chosen key to shape the curve (the other handle follows unless <see cref="BrokenTangents"/>);
/// double-tap empty space to add a key there; remove the chosen key with the toolbar's bin or Delete. Drag the
/// background to pan, pinch or use the toolbar to zoom, and Fit to see the whole curve. The toolbar's shapes replace
/// the curve with a preset. Keys are focusable buttons, and the chosen key's time and value move with the arrow keys.
/// Build it inside a WidgetView's Build, pass every event to HandleEvent, call Update every frame (it follows the plot's
/// size) and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 4095</c>.
/// </summary>
public sealed class CurveEditor
{
    private const int k_MaxKeys = 256, k_MaxLabels = 24;
    private readonly ulong first;
    private Graph curve;
    private int selected = -1;
    private float minX = -.05f, maxX = 1.05f, minY = -.1f, maxY = 1.1f;
    private float plotW = 600, plotH = 300;
    // What a press is doing: 0 nothing, 1 moving a key, 2 the in handle, 3 the out handle, 4 panning.
    private int mode;
    private float grabX, grabY;
    private float pinchMinX, pinchMaxX, pinchMinY, pinchMaxY;
    private int fingers;
    private TapTracker taps;

    public CurveEditor(ulong firstId, Graph? curve = null)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 4096) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        this.curve = curve ?? new Graph();
        Fit();
        UiStrings.Track(this, static c => ((CurveEditor)c).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; EndInput(); Changed?.Invoke(); } }
    /// <summary>Keys can be chosen and the view panned and zoomed, but the curve does not change.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; EndInput(); Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    // A press that is cut off (disabled, or gone from the screen) gets no release.
    private void EndInput() { fingers = 0; mode = 0; }
    /// <summary>Fires on every change, also while a key or handle is dragged.</summary>
    public event Action<Graph>? CurveChanged;
    /// <summary>Fires when an edit is finished: a drag let go, a key added or removed, a preset applied.</summary>
    public event Action<Graph>? CurveCommitted;
    public event Action<int>? SelectionChanged;

    /// <summary>The curve being edited; its Keys list is changed in place.</summary>
    public Graph Curve
    {
        get => curve;
        set { curve = value ?? new Graph(); mode = 0; Deselect(); Fit(); }
    }
    public IReadOnlyList<CurveKey> Keys => curve.Keys;
    public int SelectedIndex => selected;
    /// <summary>The handles of a key move apart; otherwise moving one turns the other to keep the curve smooth.</summary>
    public bool BrokenTangents { get; set; }
    /// <summary>Keys land on multiples of these when added or dragged; zero places them freely.</summary>
    public float SnapX { get; set; }
    public float SnapY { get; set; }
    public bool ShowToolbar { get; set; } = true;
    public bool ShowGrid { get; set; } = true;
    /// <summary>The accessible name; unset reads "curveEditor.name" from <see cref="UiStrings"/>.</summary>
    public string Name { get => name ?? UiStrings.Get("curveEditor.name"); set => name = value; }
    private string? name;
    /// <summary>Writes axis and readout numbers; null shows up to two decimals.</summary>
    public Func<float, string>? Format { get; set; }
    /// <summary>The range of the view: time across, value up.</summary>
    public (float MinX, float MaxX, float MinY, float MaxY) View => (minX, maxX, minY, maxY);

    /// <summary>Height of the plot; zero fills the parent.</summary>
    public float Height { get; set; } = 320;
    public float FontSize { get; set; } = 15;
    public float LineWidth { get; set; } = 2.5f;
    public uint Background { get; set; } = 0x131a26ff;
    public uint GridColor { get; set; } = 0xffffff12;
    public uint AxisColor { get; set; } = 0xffffff30;
    public uint CurveColor { get; set; } = 0x45c8aeff;
    public uint KeyColor { get; set; } = 0xffffffff;
    public uint HandleColor { get; set; } = 0xf2c14eff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint ButtonColor { get; set; } = 0x233048ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;

    private ulong Toolbar => first + 1;
    private ulong AddButton => first + 3;
    private ulong DeleteButton => first + 4;
    private ulong ZoomOut => first + 5;
    private ulong ZoomIn => first + 6;
    private ulong FitButton => first + 7;
    private ulong Readout => first + 8;
    private ulong Plot => first + 10;
    private ulong TimeInput => first + 20;
    private ulong ValueInput => first + 21;
    private ulong Preset(int p) => first + 32 + (ulong)p * 2;
    private ulong Key(int k) => first + 1024 + (ulong)k * 8;

    public string Text(float v) => Format?.Invoke(v) ?? v.ToString("0.##", CultureInfo.InvariantCulture);

    // Canvas units in the plot from curve units and back.
    private float SX(float x) => (x - minX) / Math.Max(1e-6f, maxX - minX) * plotW;
    private float SY(float y) => plotH - (y - minY) / Math.Max(1e-6f, maxY - minY) * plotH;
    private float CX(float sx) => minX + sx / Math.Max(1, plotW) * (maxX - minX);
    private float CY(float sy) => minY + (plotH - sy) / Math.Max(1, plotH) * (maxY - minY);

    private void Deselect()
    {
        if (selected < 0) return;
        selected = -1;
        SelectionChanged?.Invoke(-1);
    }

    /// <summary>Frames the whole curve, handles included.</summary>
    public void Fit()
    {
        var keys = curve.Keys;
        if (keys.Count == 0) { minX = 0; maxX = 1; minY = 0; maxY = 1; Changed?.Invoke(); return; }
        float x0 = keys[0].Position.X, x1 = keys[^1].Position.X, y0 = float.MaxValue, y1 = float.MinValue;
        foreach (var k in keys)
        {
            y0 = Math.Min(y0, Math.Min(k.Position.Y, Math.Min(k.Position.Y + k.InTangent.Y, k.Position.Y + k.OutTangent.Y)));
            y1 = Math.Max(y1, Math.Max(k.Position.Y, Math.Max(k.Position.Y + k.InTangent.Y, k.Position.Y + k.OutTangent.Y)));
        }
        if (x1 - x0 < 1e-3f) { x0 -= .5f; x1 += .5f; }
        if (y1 - y0 < 1e-3f) { y0 -= .5f; y1 += .5f; }
        float padX = (x1 - x0) * .06f, padY = (y1 - y0) * .12f;
        minX = x0 - padX; maxX = x1 + padX; minY = y0 - padY; maxY = y1 + padY;
        Changed?.Invoke();
    }

    /// <summary>Zooms by <paramref name="factor"/> (above 1 zooms in) around a point in plot units from its top left.</summary>
    public void ZoomAt(float factor, float x, float y)
    {
        if (!(factor > 0)) return;
        float cx = CX(x), cy = CY(y);
        float w = Math.Clamp((maxX - minX) / factor, 1e-3f, 1e5f), h = Math.Clamp((maxY - minY) / factor, 1e-3f, 1e5f);
        float fx = x / Math.Max(1, plotW), fy = 1 - y / Math.Max(1, plotH);
        minX = cx - w * fx; maxX = minX + w;
        minY = cy - h * fy; maxY = minY + h;
        Changed?.Invoke();
    }

    /// <summary>Replaces the curve with a ready shape on the 0 to 1 square.</summary>
    public void ApplyPreset(CurvePreset preset)
    {
        if (readOnly) return;
        static CurveKey K(float x, float y, float ix, float iy, float ox, float oy) => new(new(x, y), new(ix, iy), new(ox, oy));
        curve.Keys = preset switch
        {
            CurvePreset.EaseIn => [K(0, 0, -.2f, 0, .42f, 0), K(1, 1, -.2f, -.2f, .2f, .2f)],
            CurvePreset.EaseOut => [K(0, 0, -.2f, -.2f, .2f, .2f), K(1, 1, -.42f, 0, .2f, 0)],
            CurvePreset.EaseInOut => [K(0, 0, -.2f, 0, .42f, 0), K(1, 1, -.42f, 0, .2f, 0)],
            CurvePreset.Constant => [K(0, 1, -.2f, 0, .33f, 0), K(1, 1, -.33f, 0, .2f, 0)],
            CurvePreset.Overshoot => [K(0, 0, -.2f, 0, .34f, 1.56f), K(1, 1, -.36f, 0, .2f, 0)],
            CurvePreset.Bell => [K(0, 0, -.2f, 0, .2f, 0), K(.5f, 1, -.25f, 0, .25f, 0), K(1, 0, -.2f, 0, .2f, 0)],
            _ => [K(0, 0, -.2f, -.2f, .33f, .33f), K(1, 1, -.33f, -.33f, .2f, .2f)]
        };
        Deselect();
        Fit();
        Notify(true);
    }

    // Names are UiStrings keys.
    private static readonly (CurvePreset Preset, string Name)[] s_Presets =
    [
        (CurvePreset.Linear, "curveEditor.linear"), (CurvePreset.EaseIn, "curveEditor.easeIn"), (CurvePreset.EaseOut, "curveEditor.easeOut"),
        (CurvePreset.EaseInOut, "curveEditor.easeInOut"), (CurvePreset.Constant, "curveEditor.constant"), (CurvePreset.Overshoot, "curveEditor.overshoot"),
        (CurvePreset.Bell, "curveEditor.bell")
    ];

    private bool SnapPosition(ref float x, ref float y)
    {
        if (SnapX > 0) x = MathF.Round(x / SnapX) * SnapX;
        if (SnapY > 0) y = MathF.Round(y / SnapY) * SnapY;
        return float.IsFinite(x) && float.IsFinite(y);
    }

    /// <summary>Adds a key and returns its index, or -1 if the time is taken or the edit is invalid.</summary>
    public int AddKey(float x, float y)
    {
        var keys = curve.Keys;
        if (readOnly || keys.Count >= k_MaxKeys || !SnapPosition(ref x, ref y)) return -1;
        int at = keys.FindIndex(k => k.Position.X >= x);
        if (at < 0) at = keys.Count;
        else if (keys[at].Position.X == x) return -1;
        float left = at > 0 ? x - keys[at - 1].Position.X : .2f, right = at < keys.Count ? keys[at].Position.X - x : .2f;
        // The handles follow the curve's slope there, so adding a key on the curve does not bend it.
        float slope = (curve.Evaluate(x + 1e-3f) - curve.Evaluate(x - 1e-3f)) / 2e-3f;
        if (!float.IsFinite(slope) || keys.Count < 2) slope = 0;
        float l = Math.Max(1e-3f, left / 3), r = Math.Max(1e-3f, right / 3);
        if (!float.IsFinite(l) || !float.IsFinite(r) || !float.IsFinite(l * slope) || !float.IsFinite(r * slope)) return -1;
        keys.Insert(at, new CurveKey(new(x, y), new(-l, -l * slope), new(r, r * slope)));
        ClampHandles(at - 1);
        ClampHandles(at);
        ClampHandles(at + 1);
        Select(at);
        Notify(true);
        return at;
    }

    public bool RemoveKey(int index)
    {
        if (readOnly || index < 0 || index >= curve.Keys.Count || curve.Keys.Count <= 2) return false;
        curve.Keys.RemoveAt(index);
        selected = -1;
        SelectionChanged?.Invoke(-1);
        Notify(true);
        return true;
    }

    public void Select(int index)
    {
        int next = index >= 0 && index < curve.Keys.Count ? index : -1;
        if (next == selected) return;
        selected = next;
        SelectionChanged?.Invoke(selected);
        Changed?.Invoke();
    }

    /// <summary>Moves a key, kept between its neighbours; its handles move along.</summary>
    public void MoveKey(int index, float x, float y, bool commit = false)
    {
        var keys = curve.Keys;
        if (readOnly || index < 0 || index >= keys.Count || !SnapPosition(ref x, ref y)) return;
        float previous = index > 0 ? keys[index - 1].Position.X : float.NegativeInfinity;
        float next = index + 1 < keys.Count ? keys[index + 1].Position.X : float.PositiveInfinity;
        if (x == previous || x == next) return;
        float lo = previous + 1e-3f, hi = next - 1e-3f;
        float time = lo <= hi ? Math.Clamp(x, lo, hi) : lo / 2 + hi / 2;
        // A small gap can round away at large times. Only commit strictly ordered keys.
        if (time <= previous || time >= next) return;
        var k = keys[index];
        k.Position = new(time, y);
        keys[index] = k;
        ClampHandles(index - 1);
        ClampHandles(index);
        ClampHandles(index + 1);
        Notify(commit);
    }

    // A handle reaches no further than the neighbouring key, so the curve's time keeps rising (as Evaluate needs).
    private void ClampHandles(int index)
    {
        var keys = curve.Keys;
        if (index < 0 || index >= keys.Count) return;
        var k = keys[index];
        float back = index > 0 ? k.Position.X - keys[index - 1].Position.X : float.MaxValue;
        float ahead = index < keys.Count - 1 ? keys[index + 1].Position.X - k.Position.X : float.MaxValue;
        k.InTangent = Limit(new(Math.Min(0, k.InTangent.X), k.InTangent.Y), back);
        k.OutTangent = Limit(new(Math.Max(0, k.OutTangent.X), k.OutTangent.Y), ahead);
        keys[index] = k;
    }

    private static Vector2 Limit(Vector2 handle, float reach)
    {
        if (MathF.Abs(handle.X) <= reach || handle.X == 0) return handle;
        float s = reach / MathF.Abs(handle.X);
        return new(handle.X * s, handle.Y * s);
    }

    /// <summary>Sets a handle of a key (in: <paramref name="outHandle"/> false) as an offset from the key.</summary>
    public void SetHandle(int index, bool outHandle, float dx, float dy, bool commit = false)
    {
        var keys = curve.Keys;
        if (index < 0 || index >= keys.Count) return;
        var k = keys[index];
        var handle = new Vector2(outHandle ? Math.Max(0, dx) : Math.Min(0, dx), dy);
        if (outHandle) k.OutTangent = handle; else k.InTangent = handle;
        if (!BrokenTangents && MathF.Abs(handle.X) > 1e-5f)
        {
            // The other handle keeps its length in time and turns to the same slope.
            float slope = handle.Y / handle.X;
            if (outHandle) { float ix = Math.Min(-1e-3f, k.InTangent.X); k.InTangent = new(ix, ix * slope); }
            else { float ox = Math.Max(1e-3f, k.OutTangent.X); k.OutTangent = new(ox, ox * slope); }
        }
        keys[index] = k;
        ClampHandles(index);
        Notify(commit);
    }

    private void Notify(bool commit)
    {
        CurveChanged?.Invoke(curve);
        if (commit) CurveCommitted?.Invoke(curve);
        Changed?.Invoke();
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
        var keys = curve.Keys;
        if (selected >= keys.Count) selected = -1;
        tree.Add(new(first, Kind.Column, parent) { Height = Height == 0 ? 0 : -1, Gap = 10 }, "", Name).Part("curveEditor");
        if (ShowToolbar) BuildToolbar(tree);
        tree.Add(new(Plot, Kind.Stack, first)
        {
            Height = Height, Radius = 12, Background = Background, Options = Options.PointerEvents | Options.ClipChildren
        }, "", UiStrings.Format("curveEditor.summary", Name, keys.Count)).Part("curveEditor.plot");
        if (ShowGrid) BuildGrid(tree);
        // Flat lines before the first and after the last key: the curve holds those values.
        if (keys.Count > 0)
        {
            var hold = new PathData()
                .MoveTo(0, SY(keys[0].Position.Y)).LineTo(SX(keys[0].Position.X), SY(keys[0].Position.Y))
                .MoveTo(SX(keys[^1].Position.X), SY(keys[^1].Position.Y)).LineTo(plotW, SY(keys[^1].Position.Y));
            tree.Add(new(first + 13, Kind.Path, Plot) { BorderWidth = LineWidth * .7f, BorderColor = CurveColor & 0xffffff80, Gap = 6, Options = Options.ExcludeSemantics },
                hold.ToString()).Part("curveEditor.hold");
            // Each segment is the same cubic curve the engine samples; mapping to the screen keeps it a cubic.
            var line = new PathData().MoveTo(SX(keys[0].Position.X), SY(keys[0].Position.Y));
            for (int i = 1; i < keys.Count; ++i)
            {
                var a = keys[i - 1];
                var b = keys[i];
                line.CubicTo(SX(a.Position.X + a.OutTangent.X), SY(a.Position.Y + a.OutTangent.Y),
                    SX(b.Position.X + b.InTangent.X), SY(b.Position.Y + b.InTangent.Y), SX(b.Position.X), SY(b.Position.Y));
            }
            tree.Add(new(first + 14, Kind.Path, Plot) { BorderWidth = LineWidth, BorderColor = CurveColor, Options = Options.ExcludeSemantics }, line.ToString())
                .Part("curveEditor.curve");
        }
        for (int i = 0; i < Math.Min(keys.Count, k_MaxKeys); ++i)
        {
            var k = keys[i];
            ulong id = Key(i);
            float x = SX(k.Position.X), y = SY(k.Position.Y);
            bool chosen = i == selected;
            if (chosen && !readOnly)
            {
                float ix = SX(k.Position.X + k.InTangent.X), iy = SY(k.Position.Y + k.InTangent.Y);
                float ox = SX(k.Position.X + k.OutTangent.X), oy = SY(k.Position.Y + k.OutTangent.Y);
                tree.Add(new(id + 1, Kind.Path, Plot) { BorderWidth = 1.5f, BorderColor = HandleColor & 0xffffffb0, Options = Options.ExcludeSemantics },
                    new PathData().MoveTo(ix, iy).LineTo(x, y).LineTo(ox, oy).ToString()).Part("curveEditor.handleLine");
                tree.Add(new(id + 2, Kind.Box, Plot) { X = ix - 6, Y = iy - 6, Width = 12, Height = 12, Radius = 6, Background = HandleColor, ZIndex = 2,
                    Options = Options.ExcludeSemantics }).Part("curveEditor.handle");
                tree.Add(new(id + 3, Kind.Box, Plot) { X = ox - 6, Y = oy - 6, Width = 12, Height = 12, Radius = 6, Background = HandleColor, ZIndex = 2,
                    Options = Options.ExcludeSemantics }).Part("curveEditor.handle");
            }
            // A diamond on a clear, slightly larger button, so it is easy to hit and to focus.
            float size = chosen ? 20 : 16;
            tree.Add(new(id, Kind.Button, Plot)
            {
                X = x - 12, Y = y - 12, Width = 24, Height = 24, Padding = 0, Radius = 12, Background = 0x00000001, BorderWidth = -1, ZIndex = 3
            }, "", KeyName(i, keys.Count, k, chosen));
            tree.Add(new(id + 4, Kind.Path, id)
            {
                Width = size, Height = size, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, Background = chosen ? AccentColor : KeyColor, BorderWidth = 2,
                BorderColor = chosen ? KeyColor : Background, Options = Options.ExcludeSemantics
            }, "M0 0M16 16M8 1L15 8L8 15L1 8Z").Part(chosen ? "curveEditor.key curveEditor.key.chosen" : "curveEditor.key");
        }
        if (selected >= 0 && !readOnly)
        {
            // Arrow keys move the chosen key through native sliders that draw only their focus ring.
            var k = keys[selected];
            float lo = selected > 0 ? keys[selected - 1].Position.X : minX, hi = selected < keys.Count - 1 ? keys[selected + 1].Position.X : maxX;
            tree.Add(new(TimeInput, Kind.Slider, Plot) { Radius = 12, Value = hi > lo ? Math.Clamp((k.Position.X - lo) / (hi - lo), 0, 1) : 0, Options = Options.Headless },
                "", UiStrings.Format("curveEditor.keyTime", selected + 1, Text(k.Position.X)));
            tree.Add(new(ValueInput, Kind.Slider, Plot) { Radius = 12, Value = Math.Clamp((k.Position.Y - minY) / Math.Max(1e-6f, maxY - minY), 0, 1), Options = Options.Headless },
                "", UiStrings.Format("curveEditor.keyValue", selected + 1, Text(k.Position.Y)));
        }
    }

    private void BuildToolbar(WidgetTree tree)
    {
        tree.Add(new(Toolbar, Kind.Row, first) { Height = 40, Gap = 6 }).Part("curveEditor.toolbar");
        for (int p = 0; p < s_Presets.Length; ++p)
        {
            ulong id = Preset(p);
            tree.Add(new(id, Kind.Button, Toolbar) { Width = 46, Height = 40, Padding = 0, Radius = 10, Background = ButtonColor, BorderWidth = -1,
                Options = readOnly ? Options.Disabled : Options.None }, "", UiStrings.Get(s_Presets[p].Name)).Part("button.icon curveEditor.preset");
            tree.Add(new(id + 1, Kind.Path, id) { Width = 26, Height = 20, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = TextColor,
                Options = Options.ExcludeSemantics }, PresetIcon(s_Presets[p].Preset)).Part("button.icon.glyph");
        }
        tree.Add(new(first + 2, Kind.Spacer, Toolbar));
        string readout = selected >= 0 && selected < curve.Keys.Count
            ? UiStrings.Format("curveEditor.selected", selected + 1, Text(curve.Keys[selected].Position.X), Text(curve.Keys[selected].Position.Y))
            : UiStrings.Format("curveEditor.count", curve.Keys.Count);
        tree.Add(new(Readout, Kind.Text, Toolbar) { Width = -1, Height = 40, Padding = 8, FontSize = FontSize, Foreground = MutedTextColor }, readout)
            .Part("curveEditor.readout");
        IconButton(tree, AddButton, KitIcons.Plus, UiStrings.Get("curveEditor.addKey"), readOnly || curve.Keys.Count >= k_MaxKeys);
        IconButton(tree, DeleteButton, KitIcons.Trash, UiStrings.Get("curveEditor.deleteKey"), readOnly || selected < 0 || curve.Keys.Count <= 2);
        IconButton(tree, ZoomOut, KitIcons.Minus, UiStrings.Get("common.zoomOut"), false, "M0 0M24 24M10.5 4A6.5 6.5 0 1 1 10.49 4ZM15.5 15.5L20.5 20.5M7.5 10.5H13.5");
        IconButton(tree, ZoomIn, KitIcons.Plus, UiStrings.Get("common.zoomIn"), false, "M0 0M24 24M10.5 4A6.5 6.5 0 1 1 10.49 4ZM15.5 15.5L20.5 20.5M10.5 7.5V13.5M7.5 10.5H13.5");
        IconButton(tree, FitButton, KitIcons.Fit, UiStrings.Get("curveEditor.fit"), false);
    }

    private void IconButton(WidgetTree tree, ulong id, string icon, string name, bool disabled, string? custom = null)
    {
        tree.Add(new(id, Kind.Button, Toolbar) { Width = 40, Height = 40, Padding = 0, Radius = 10, Background = ButtonColor, BorderWidth = -1,
            Options = disabled ? Options.Disabled : Options.None }, "", name).Part("button.icon curveEditor.tool");
        tree.Add(new(id + 200, Kind.Path, id) { Width = 18, Height = 18, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = TextColor,
            Options = Options.ExcludeSemantics }, custom ?? icon).Part("button.icon.glyph");
    }

    private string KeyName(int i, int count, CurveKey k, bool chosen)
    {
        string text = UiStrings.Format("curveEditor.key", i + 1, count, Text(k.Position.X), Text(k.Position.Y));
        return chosen ? UiStrings.Format("common.chosen", text) : text;
    }

    // A small drawing of each preset for its button, on a 26 by 20 grid.
    private static string PresetIcon(CurvePreset preset) => preset switch
    {
        CurvePreset.EaseIn => "M0 0M26 20M2 18C12 18 20 14 24 2",
        CurvePreset.EaseOut => "M0 0M26 20M2 18C6 6 14 2 24 2",
        CurvePreset.EaseInOut => "M0 0M26 20M2 18C12 18 14 2 24 2",
        CurvePreset.Constant => "M0 0M26 20M2 6H24",
        CurvePreset.Overshoot => "M0 0M26 20M2 18C8 -6 16 4 24 4",
        CurvePreset.Bell => "M0 0M26 20M2 18C8 18 9 2 13 2C17 2 18 18 24 18",
        _ => "M0 0M26 20M2 18L24 2"
    };

    private static float NiceStep(float range, int lines)
    {
        float raw = range / Math.Max(1, lines), power = MathF.Pow(10, MathF.Floor(MathF.Log10(Math.Max(raw, 1e-9f)))), f = raw / power;
        return (f < 1.5f ? 1 : f < 3 ? 2 : f < 7 ? 5 : 10) * power;
    }

    private void BuildGrid(WidgetTree tree)
    {
        float stepX = NiceStep(maxX - minX, Math.Max(2, (int)(plotW / 90))), stepY = NiceStep(maxY - minY, Math.Max(2, (int)(plotH / 60)));
        var grid = new PathData();
        var axes = new PathData();
        int label = 0;
        for (float x = MathF.Ceiling(minX / stepX) * stepX; x <= maxX && label < k_MaxLabels; x += stepX, ++label)
        {
            float sx = SX(x);
            (MathF.Abs(x) < stepX * 1e-3f ? axes : grid).MoveTo(sx, 0).LineTo(sx, plotH);
            tree.Add(new(first + 64 + (ulong)label, Kind.Text, Plot)
            {
                X = sx + 4, Y = plotH - FontSize * 1.5f, Width = 60, Height = FontSize * 1.4f, FontSize = FontSize * .85f, Foreground = MutedTextColor,
                Align = TextAlign.Left, Options = Options.ExcludeSemantics
            }, Text(MathF.Abs(x) < stepX * 1e-3f ? 0 : x)).Part("curveEditor.gridLabel");
        }
        label = 0;
        for (float y = MathF.Ceiling(minY / stepY) * stepY; y <= maxY && label < k_MaxLabels; y += stepY, ++label)
        {
            float sy = SY(y);
            (MathF.Abs(y) < stepY * 1e-3f ? axes : grid).MoveTo(0, sy).LineTo(plotW, sy);
            if (sy < FontSize * 1.6f || sy > plotH - FontSize * 2) continue;
            tree.Add(new(first + 96 + (ulong)label, Kind.Text, Plot)
            {
                X = 6, Y = sy - FontSize * 1.45f, Width = 60, Height = FontSize * 1.4f, FontSize = FontSize * .85f, Foreground = MutedTextColor,
                Align = TextAlign.Left, Options = Options.ExcludeSemantics
            }, Text(MathF.Abs(y) < stepY * 1e-3f ? 0 : y)).Part("curveEditor.gridLabel");
        }
        // The path's leading moves frame it to the plot, so its lines sit where they were computed.
        tree.Add(new(first + 11, Kind.Path, Plot) { BorderWidth = 1, BorderColor = GridColor, Options = Options.ExcludeSemantics }, grid.ToString()).Part("curveEditor.grid");
        if (!axes.IsEmpty)
            tree.Add(new(first + 12, Kind.Path, Plot) { BorderWidth = 1.5f, BorderColor = AxisColor, Options = Options.ExcludeSemantics }, axes.ToString()).Part("curveEditor.axis");
    }

    /// <summary>Follows the plot's size; call every frame after building. Delete removes the chosen key while the editor has focus.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!Ui.Exists(canvas, Plot)) EndInput();
        if (canvas.TryGetBounds(Plot, out var plot) && plot.Width > 0 && (MathF.Abs(plot.Width - plotW) > .5f || MathF.Abs(plot.Height - plotH) > .5f))
        {
            plotW = plot.Width;
            plotH = plot.Height;
            Changed?.Invoke();
        }
        if (enabled && !readOnly && selected >= 0 && canvas.Focused is var f && f >= first && f < first + 4096 && KitKeys.Down(KeyCode.Delete))
            RemoveKey(selected);
    }

    // A keyboard step moves by one snap unit at least; a smaller one would round back.
    private static float Stepped(float next, float now, float snap) =>
        snap > 0 && next != now && MathF.Abs(next - now) < snap ? now + MathF.Sign(next - now) * snap : next;

    private (int Key, int Part) HitTest(float x, float y)
    {
        var keys = curve.Keys;
        if (selected >= 0 && selected < keys.Count && !readOnly)
        {
            var k = keys[selected];
            for (int part = 3; part >= 2; --part)
            {
                var h = part == 3 ? k.OutTangent : k.InTangent;
                float hx = SX(k.Position.X + h.X), hy = SY(k.Position.Y + h.Y);
                if (MathF.Abs(hx - x) < 12 && MathF.Abs(hy - y) < 12) return (selected, part);
            }
        }
        int best = -1;
        float reach = 14;
        for (int i = 0; i < keys.Count; ++i)
        {
            float d = MathF.Max(MathF.Abs(SX(keys[i].Position.X) - x), MathF.Abs(SY(keys[i].Position.Y) - y));
            if (d < reach) { reach = d; best = i; }
        }
        return (best, best >= 0 ? 1 : 4);
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 4096) return false;
        switch (e.Type)
        {
            case EventType.Click when e.Id == ZoomIn: ZoomAt(1.25f, plotW / 2, plotH / 2); return true;
            case EventType.Click when e.Id == ZoomOut: ZoomAt(1 / 1.25f, plotW / 2, plotH / 2); return true;
            case EventType.Click when e.Id == FitButton: Fit(); return true;
            case EventType.Click when e.Id >= Key(0) && e.Id < Key(k_MaxKeys) && (e.Id - Key(0)) % 8 == 0:
                Select((int)((e.Id - Key(0)) / 8));
                return true;
        }
        if (e.Id != Plot && readOnly) return true;
        if (e.Type == EventType.Click)
        {
            if (e.Id == AddButton)
            {
                // Halfway along the widest gap between keys, on the curve.
                var keys = curve.Keys;
                float x = keys.Count == 0 ? .5f : (minX + maxX) / 2;
                float widest = 0;
                for (int i = 1; i < keys.Count; ++i)
                    if (keys[i].Position.X - keys[i - 1].Position.X > widest) { widest = keys[i].Position.X - keys[i - 1].Position.X; x = keys[i - 1].Position.X + widest / 2; }
                AddKey(x, curve.Evaluate(x));
            }
            else if (e.Id == DeleteButton) RemoveKey(selected);
            else if (e.Id >= Preset(0) && e.Id < Preset(s_Presets.Length) && (e.Id - Preset(0)) % 2 == 0)
                ApplyPreset(s_Presets[(int)(e.Id - Preset(0)) / 2].Preset);
            return true;
        }
        if (e.Type == EventType.Change && (e.Id == TimeInput || e.Id == ValueInput) && selected >= 0 && selected < curve.Keys.Count)
        {
            var keys = curve.Keys;
            var k = keys[selected];
            if (e.Id == TimeInput)
            {
                float lo = selected > 0 ? keys[selected - 1].Position.X : minX, hi = selected < keys.Count - 1 ? keys[selected + 1].Position.X : maxX;
                MoveKey(selected, Stepped(lo + (hi - lo) * e.Value, k.Position.X, SnapX), k.Position.Y, true);
            }
            else MoveKey(selected, k.Position.X, Stepped(minY + (maxY - minY) * e.Value, k.Position.Y, SnapY), true);
            return true;
        }
        if (e.Id != Plot) return true;
        if (!canvas.TryGetBounds(Plot, out var plot)) return true;
        float px = e.X - plot.X, py = e.Y - plot.Y;
        switch (e.Type)
        {
            case EventType.PointerDown:
            {
                if (++fingers == 2) { mode = 0; pinchMinX = minX; pinchMaxX = maxX; pinchMinY = minY; pinchMaxY = maxY; return true; }
                if (fingers > 2) return true;
                taps.Down(px, py);
                var (key, part) = HitTest(px, py);
                if (readOnly && part != 4) { Select(key); mode = 4; }
                else mode = part;
                if (key >= 0 && part == 1) Select(key);
                if (mode == 1)
                {
                    var k = curve.Keys[key];
                    grabX = SX(k.Position.X) - px;
                    grabY = SY(k.Position.Y) - py;
                }
                else { grabX = px; grabY = py; }
                canvas.ClaimPointer(Plot);
                return true;
            }
            case EventType.PointerMove when fingers == 1:
            {
                if (!taps.Move(px, py) && mode != 4) return true;
                if (mode is 1 or 2 or 3 && (selected < 0 || selected >= curve.Keys.Count)) mode = 0;
                if (mode == 1) MoveKey(selected, CX(px + grabX), CY(py + grabY));
                else if (mode is 2 or 3)
                {
                    var k = curve.Keys[selected];
                    SetHandle(selected, mode == 3, CX(px) - k.Position.X, CY(py) - k.Position.Y);
                }
                else if (mode == 4 && taps.Moved)
                {
                    float dx = (px - grabX) / Math.Max(1, plotW) * (maxX - minX), dy = (py - grabY) / Math.Max(1, plotH) * (maxY - minY);
                    minX -= dx; maxX -= dx; minY += dy; maxY += dy;
                    grabX = px;
                    grabY = py;
                    Changed?.Invoke();
                }
                return true;
            }
            case EventType.Pinch:
            {
                float zoom = Math.Max(.05f, e.Value), w = (pinchMaxX - pinchMinX) / zoom, h = (pinchMaxY - pinchMinY) / zoom;
                float cx = (pinchMinX + pinchMaxX) / 2, cy = (pinchMinY + pinchMaxY) / 2;
                minX = cx - w / 2; maxX = cx + w / 2; minY = cy - h / 2; maxY = cy + h / 2;
                Changed?.Invoke();
                return true;
            }
            case EventType.PointerUp:
            {
                fingers = Math.Max(0, fingers - 1);
                int was = mode;
                mode = 0;
                if (fingers > 0) return true;
                if (was is 1 or 2 or 3 && taps.Moved && !readOnly) Notify(true);
                else if (was == 4 && !taps.Moved)
                {
                    if (taps.UpIsDoubleTap(px, py) && !readOnly)
                    {
                        // On or near the curve the new key sits on it, elsewhere where the pointer is.
                        float x = CX(px), y = CY(py), onCurve = curve.Evaluate(x);
                        AddKey(x, MathF.Abs(SY(onCurve) - py) < 20 ? onCurve : y);
                    }
                    else Select(-1);
                }
                return true;
            }
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.IsDark ? 0x131a26ffu : 0xf7f9fcffu;
        GridColor = p.IsDark ? 0xffffff12u : 0x0000000fu;
        AxisColor = p.IsDark ? 0xffffff30u : 0x00000030u;
        CurveColor = p.Accent;
        AccentColor = p.Accent;
        KeyColor = p.IsDark ? 0xffffffffu : 0x1b2330ffu;
        HandleColor = p.IsDark ? 0xf2c14effu : 0xd08a00ffu;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        ButtonColor = p.Surface;
        Changed?.Invoke();
    }
}

using System;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A star rating, such as "4.5 of 5". A tap or drag across the stars picks a value, in whole or half stars
/// (<see cref="AllowHalf"/>); with the mouse the stars under the pointer light up before the click. A second tap on the
/// chosen value clears it when <see cref="AllowClear"/> is set. Arrow keys and screen readers change it like a slider.
/// ReadOnly shows the value without taking input, for review scores. Build it inside a WidgetView's Build, pass every
/// event to HandleEvent, call Update every frame (for the hover preview) and rebuild when Changed fires. It uses the
/// widget keys from <c>firstId</c> up to <c>firstId + 63</c>.
/// </summary>
public sealed class Rating
{
    private const int k_MaxStars = 10;
    private readonly ulong first;
    private double value, hover = -1;
    private bool dragging, moved;
    private double pressedAt = -1;

    public Rating(ulong firstId, double value = 0)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 64) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((Rating)x).Changed?.Invoke());
        // Not snapped yet: AllowHalf is usually set after the constructor, and a starting 3.5 must stay 3.5.
        this.value = Math.Clamp(double.IsFinite(value) ? value : 0, 0, k_MaxStars);
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The stars show the value but take no input. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; hover = -1; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>Fires on every change, also while a finger slides across the stars.</summary>
    public event Action<double>? ValueChanged;
    /// <summary>Fires when the user settles on a value: a tap, the end of a drag, or a key.</summary>
    public event Action<double>? ValueCommitted;

    /// <summary>From 0 (no rating) to <see cref="Stars"/>.</summary>
    public double Value
    {
        get => value;
        set { double next = Fit(value); if (next == this.value) return; this.value = next; Changed?.Invoke(); }
    }
    /// <summary>The value the pointer is resting on, or -1.</summary>
    public double HoverValue => hover;
    /// <summary>How many stars, 1 to 10.</summary>
    public int Stars { get => stars; set { stars = Math.Clamp(value, 1, k_MaxStars); this.value = Math.Min(this.value, stars); } }
    private int stars = 5;
    public bool AllowHalf { get; set; }
    /// <summary>A tap on the chosen value sets it back to zero.</summary>
    public bool AllowClear { get; set; } = true;
    /// <summary>Shows the number after the stars, such as "4.5".</summary>
    public bool ShowValue { get; set; }
    public string Name { get => name ?? UiStrings.Get("rating.name"); set => name = value; }
    private string? name;
    /// <summary>Writes the value for the label and screen readers; null shows "4.5".</summary>
    public Func<double, string>? Format { get; set; }

    public float StarSize { get; set; } = 32;
    public float Gap { get; set; } = 6;
    public float FontSize { get; set; } = 20;
    public uint FilledColor { get; set; } = 0xf2c14eff;
    /// <summary>The stars under the pointer before a click.</summary>
    public uint HoverColor { get; set; } = 0xf7d886ff;
    public uint EmptyColor { get; set; } = 0x2c3a50ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;

    private double Step => AllowHalf ? .5 : 1;
    private ulong StarsBox => first + 1;
    private ulong Input => first + 2;
    private ulong Label => first + 3;
    private ulong Star(int i) => first + 16 + (ulong)i * 4;
    public string Text(double v) => Format?.Invoke(v) ?? v.ToString("0.#", CultureInfo.InvariantCulture);

    private double Fit(double v)
    {
        if (!double.IsFinite(v)) v = 0;
        double step = AllowHalf ? .5 : 1;
        return Math.Clamp(Math.Round(v / step) * step, 0, stars);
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
        float width = stars * StarSize + (stars - 1) * Gap;
        value = Math.Min(value, stars);
        bool previewing = hover >= 0 && !dragging;
        double shown = previewing ? hover : value;
        tree.Add(new(first, Kind.Row, parent) { Width = -1, Height = StarSize, Gap = 12 }).Part("rating");
        tree.Add(new(StarsBox, Kind.Stack, first) { Width = width, Height = StarSize, Options = readOnly ? Options.None : Options.PointerEvents });
        for (int i = 0; i < stars; ++i)
        {
            ulong star = Star(i);
            float fill = (float)Math.Clamp(shown - i, 0, 1);
            tree.Add(new(star, Kind.Stack, StarsBox) { X = i * (StarSize + Gap), Width = StarSize, Height = StarSize, Options = Options.ExcludeSemantics });
            tree.Add(new(star + 1, Kind.Path, star) { Width = StarSize, Height = StarSize, Fit = ImageFit.Contain, Background = EmptyColor }, KitIcons.Star).Part("rating.star");
            if (fill <= 0) continue;
            // The lit part is a full star cut by a box as wide as the share, so half stars split down the middle.
            tree.Add(new(star + 2, Kind.Stack, star) { Width = StarSize * fill, Height = StarSize, Options = Options.ClipChildren });
            tree.Add(new(star + 3, Kind.Path, star + 2) { Width = StarSize, Height = StarSize, Fit = ImageFit.Contain, Background = previewing ? HoverColor : FilledColor },
                KitIcons.Star).Part(previewing ? "rating.star.filled rating.star.hover" : "rating.star.filled");
        }
        // Keyboard focus, arrow keys and screen readers go through a native slider that draws only its focus ring.
        tree.Add(new(Input, Kind.Slider, StarsBox) { Radius = 8, Value = (float)(value / stars), Options = Options.Headless },
            "", UiStrings.Format("rating.value", Name, Text(value), stars));
        if (ShowValue)
            tree.Add(new(Label, Kind.Text, first) { Width = -1, Height = StarSize, FontSize = FontSize, Style = FontStyle.Bold, Foreground = TextColor,
                Options = Options.ExcludeSemantics }, Text(value)).Part("rating.value");
    }

    /// <summary>The value a point on the stars stands for, in canvas units.</summary>
    public double ValueAt(WidgetCanvas canvas, float x)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!canvas.TryGetBounds(StarsBox, out var box) || box.Width <= 0) return value;
        float scale = box.Width / (stars * StarSize + (stars - 1) * Gap), cell = (StarSize + Gap) * scale;
        float local = Math.Clamp(x - box.X, 0, box.Width - 1e-3f);
        int index = Math.Min(stars - 1, (int)(local / cell));
        float within = Math.Clamp((local - index * cell) / (StarSize * scale), 0, 1);
        return AllowHalf && within <= .5f ? index + .5 : index + 1;
    }

    private void Set(double next, bool commit)
    {
        next = Fit(next);
        bool differs = next != value;
        value = next;
        if (differs) ValueChanged?.Invoke(value);
        if (commit) ValueCommitted?.Invoke(value);
        if (differs || commit) Changed?.Invoke();
    }

    /// <summary>Follows the pointer for the hover preview.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        // A press that is disabled or leaves the screen gets no release.
        if (dragging && (!enabled || readOnly || !Ui.Exists(canvas, StarsBox))) dragging = false;
        double next = -1;
        if (enabled && !readOnly && !dragging && canvas.TryGetPointer(out float x, out float y) && canvas.TryGetBounds(StarsBox, out var box) && box.Contains(x, y))
            next = ValueAt(canvas, x);
        if (next == hover) return;
        hover = next;
        Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 64) return false;
        if (readOnly) return true;
        if (e.Id == Input && e.Type == EventType.Change)
        {
            // Keys move the native slider in small steps; each one moves by at least a whole or half star.
            double before = value, next = Fit(e.Value * stars);
            if (next == before && Math.Abs(e.Value * stars - before) > 1e-4) next = Fit(before + Math.Sign(e.Value * stars - before) * Step);
            canvas.SetValue(Input, (float)(next / stars));
            Set(next, true);
            return true;
        }
        if (e.Id != StarsBox) return true;
        switch (e.Type)
        {
            case EventType.PointerDown:
                canvas.ClaimPointer(StarsBox);
                dragging = true;
                pressedAt = value;
                hover = -1;
                moved = ValueAt(canvas, e.X) != pressedAt;
                Set(ValueAt(canvas, e.X), false);
                return true;
            case EventType.PointerMove when dragging:
                moved |= ValueAt(canvas, e.X) != pressedAt;
                Set(ValueAt(canvas, e.X), false);
                return true;
            case EventType.PointerUp when dragging:
            {
                dragging = false;
                double at = ValueAt(canvas, e.X);
                // A tap on the value that was already chosen clears it; a drag that comes back to it keeps it.
                Set(AllowClear && !moved && at == pressedAt ? 0 : at, true);
                return true;
            }
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look; the stars keep their gold.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        EmptyColor = p.IsDark ? 0x34425aff : 0xd5dbe4ff;
        TextColor = p.Text;
        Changed?.Invoke();
    }
}

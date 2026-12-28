using System;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A number with − and + buttons around a text field: a tap steps once, holding steps again and again, faster over
/// time, and the field takes typed numbers (with a comma or a point) when confirmed. Values stay within Min and Max
/// and are shown with Decimals places plus an optional Prefix and Suffix such as "€" or " kg". Build it inside a
/// WidgetView's Build, pass every event to HandleEvent, call Update every frame and rebuild when Changed fires. It uses
/// the widget keys from <c>firstId</c> up to <c>firstId + 15</c>.
/// </summary>
public sealed class NumberField
{
    private readonly ulong first;
    private readonly Repeater repeater = new();
    private double value;

    public NumberField(ulong firstId, double value = 0)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 16) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((NumberField)x).Changed?.Invoke());
        this.value = value;
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The number is shown but cannot be changed by the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    public event Action<double>? ValueChanged;

    public double Value
    {
        get => value;
        set
        {
            double next = Fit(value);
            if (next == this.value) return;
            this.value = next;
            Changed?.Invoke();
        }
    }
    private double min = double.MinValue, max = double.MaxValue;
    public double Min
    {
        get => min;
        set
        {
            if (min == value) return;
            min = value;
            if (max < min) max = min;
            UpdateBounds();
        }
    }
    public double Max
    {
        get => max;
        set
        {
            if (max == value) return;
            max = value;
            if (min > max) min = max;
            UpdateBounds();
        }
    }

    private void UpdateBounds()
    {
        value = Math.Clamp(value, Min, Max);
        Changed?.Invoke();
    }

    public double Step { get; set; } = 1;
    public int Decimals { get; set; }
    public string Prefix { get; set; } = "";
    public string Suffix { get; set; } = "";
    /// <summary>The screen-reader name, such as "Quantity".</summary>
    public string Name { get => name ?? UiStrings.Get("numberField.name"); set => name = value; }
    private string? name;

    public float Width { get; set; } = 220;
    public float Height { get; set; } = 52;
    public float FontSize { get; set; } = 21;
    public float Radius { get; set; } = 12;
    public uint FieldColor { get; set; } = 0x131a26ff;
    public uint ButtonColor { get; set; } = 0x233048ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;

    private ulong Minus => first + 1;
    private ulong Field => first + 2;
    private ulong Plus => first + 3;

    /// <summary>Shows the value in your own words, such as "1 day" and "3 days"; typed text still needs a number.</summary>
    public Func<double, string>? Format { get; set; }

    public string Text => Format?.Invoke(value) ?? Prefix + value.ToString("F" + Math.Clamp(Decimals, 0, 10), CultureInfo.InvariantCulture) + Suffix;

    private double Fit(double number)
    {
        if (double.IsNaN(number)) number = 0;
        number = Math.Round(Math.Clamp(number, Min, Max), Math.Clamp(Decimals, 0, 10));
        return Math.Clamp(number, Min, Max);
    }

    private void Set(double number)
    {
        double next = Fit(number);
        if (next == value) return;
        value = next;
        ValueChanged?.Invoke(value);
        Changed?.Invoke();
    }

    /// <summary>Reads typed text: digits with a point or a comma, with or without the prefix and suffix.</summary>
    public bool TryParse(string? text, out double number)
    {
        number = 0;
        if (text is null) return false;
        var plain = text.Trim();
        if (Prefix.Length > 0 && plain.StartsWith(Prefix.Trim(), StringComparison.Ordinal)) plain = plain[Prefix.Trim().Length..];
        if (Suffix.Length > 0 && plain.EndsWith(Suffix.Trim(), StringComparison.Ordinal)) plain = plain[..^Suffix.Trim().Length];
        plain = plain.Trim();
        // With both marks, or one of them twice, the earlier ones group thousands: 1,234.50 and 1.234,50.
        int mark = plain.LastIndexOfAny([',', '.']);
        if (mark >= 0 && plain.AsSpan(0, mark).IndexOfAny(',', '.') >= 0)
        {
            bool grouped = plain.IndexOf(plain[mark]) != mark;
            string whole = plain[..mark].Replace(",", "").Replace(".", "");
            plain = whole + (grouped ? "" : ".") + plain[(mark + 1)..];
        }
        plain = plain.Replace(',', '.');
        if (!double.TryParse(plain, NumberStyles.Float, CultureInfo.InvariantCulture, out double parsed))
        {
            // Formatted text such as "3 days" can surround the number. Keep any exponent with it.
            var match = System.Text.RegularExpressions.Regex.Match(plain, @"[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?");
            if (!match.Success || !double.TryParse(match.Value, NumberStyles.Float, CultureInfo.InvariantCulture, out parsed)) return false;
        }
        if (!double.IsFinite(parsed)) return false;
        number = parsed;
        return true;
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
        tree.Add(new(first, Kind.Row, parent)
        {
            Width = Width, Height = Height, Gap = 0, Radius = Radius, Background = FieldColor, BorderWidth = 1.5f, BorderColor = BorderColor,
            Options = Options.ClipChildren
        }, "", Name).Part("numberField");
        tree.Add(new(Minus, Kind.Button, first)
        {
            Width = Height, Radius = -1, Padding = 0, FontSize = FontSize * 1.3f, Background = ButtonColor, BorderWidth = -1, Foreground = TextColor,
            Options = Options.PointerEvents | (value <= Min ? Options.Disabled : Options.None)
        }, "−", UiStrings.Format("numberField.decrease", Name)).Part("numberField.button");
        tree.Add(new(Field, Kind.TextField, first)
        {
            Radius = -1, BorderWidth = -1, Background = 0x00000001, FontSize = FontSize, Align = TextAlign.Center, Foreground = TextColor,
            Input = Decimals > 0 ? InputType.Decimal : InputType.Number, MaxLength = 32
        }, Text, Name).Part("numberField.field");
        tree.Add(new(Plus, Kind.Button, first)
        {
            Width = Height, Radius = -1, Padding = 0, FontSize = FontSize * 1.3f, Background = ButtonColor, BorderWidth = -1, Foreground = TextColor,
            Options = Options.PointerEvents | (value >= Max ? Options.Disabled : Options.None)
        }, "+", UiStrings.Format("numberField.increase", Name)).Part("numberField.button");
    }

    public void Update(WidgetCanvas canvas)
    {
        // A held button that is disabled or leaves the screen gets no release.
        if (!enabled || readOnly || !Ui.Exists(canvas, first)) repeater.Stop();
        repeater.Tick();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Id >= first && e.Id < first + 16) return true;
        if (e.Id < first || e.Id >= first + 16) return false;
        int sign = e.Id == Minus ? -1 : e.Id == Plus ? 1 : 0;
        switch (e.Type)
        {
            case EventType.PointerDown when sign != 0:
                repeater.Start(() => Set(value + sign * Step));
                break;
            case EventType.PointerUp when sign != 0:
                repeater.Stop();
                break;
            // Keyboard and screen-reader presses have no pointer, so their click steps.
            case EventType.Click when sign != 0:
                if (repeater.Pressed) repeater.Pressed = false;
                else Set(value + sign * Step);
                break;
            case EventType.Submitted or EventType.Blur when e.Id == Field:
                // Untouched text is not read back: it may be rounded or in words of the app's own (Format).
                if (canvas.GetText(Field) != Text && TryParse(canvas.GetText(Field), out double typed)) Set(typed);
                // Bad input, or a value that clamped to the same number, shows the value again.
                if (canvas.GetText(Field) != Text) canvas.SetText(Field, Text);
                break;
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        FieldColor = p.Panel;
        ButtonColor = p.Surface;
        TextColor = p.Text;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

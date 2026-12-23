using System;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A time of day: hours and minutes with arrows above and below that step on a tap and keep stepping while held, and
/// AM / PM for the 12-hour clock. Build it inline with Build, or as a time button with BuildButton plus BuildPopup.
/// Pass every event to HandleEvent, call Update every frame and rebuild when Changed fires. It uses the widget keys
/// from <c>firstId</c> up to <c>firstId + 63</c>.
/// </summary>
public sealed class TimePicker
{
    private readonly ulong first;
    private readonly Repeater repeater = new();
    private readonly PopupAnchor popup = new();
    private int hour, minute;

    public TimePicker(ulong firstId, TimeSpan? time = null)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 64) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((TimePicker)x).Changed?.Invoke());
        if (time is { } t) Time = t;
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control, closes its popover and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; if (!value) popup.Open = false; Changed?.Invoke(); } }
    /// <summary>The time is shown but cannot be changed by the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    public event Action<TimeSpan>? TimeChanged;

    public TimeSpan Time
    {
        get => new(hour, minute, 0);
        set
        {
            hour = ((value.Hours % 24) + 24) % 24;
            minute = ((value.Minutes % 60) + 60) % 60;
            Changed?.Invoke();
        }
    }
    public bool Use24Hour { get; set; } = true;
    /// <summary>The minutes the arrows step by.</summary>
    public int MinuteStep { get; set; } = 5;
    public string AmText { get; set; } = "AM";
    public string PmText { get; set; } = "PM";

    public float FontSize { get; set; } = 21;
    public float Padding { get; set; } = 16;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint FieldColor { get; set; } = 0x131a26ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;

    public bool IsOpen => popup.Open;
    public string Text => Use24Hour
        ? $"{hour:00}:{minute:00}"
        : $"{(hour % 12 == 0 ? 12 : hour % 12)}:{minute:00} {(hour < 12 ? AmText : PmText)}";

    private ulong Id(int offset) => first + (ulong)offset;
    private ulong Root => Id(0);
    private ulong HourUp => Id(2);
    private ulong HourDown => Id(4);
    private ulong MinuteUp => Id(7);
    private ulong MinuteDown => Id(9);
    private ulong Half => Id(10);
    private ulong Button => Id(20);

    public void Open() { popup.Open = true; Changed?.Invoke(); }
    public void Close() { popup.Open = false; repeater.Stop(); Changed?.Invoke(); }

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent) =>
        Add(tree, new Widget(Root, Kind.Row, parent) { Width = -1, Height = -1, Background = Background, Radius = 16 });

    /// <param name="accessibleName">Null reads "timePicker.name" from <see cref="UiStrings"/>.</param>
    public void BuildButton(WidgetTree tree, ulong parent, string? accessibleName = null)
    {
        int start = tree.Count;
        BuildButtonCore(tree, parent, accessibleName);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildButtonCore(WidgetTree tree, ulong parent, string? accessibleName)
    {
        ArgumentNullException.ThrowIfNull(tree);
        tree.Add(new(Button, Kind.Button, parent) { Width = -1, Padding = 14, Radius = 10, Background = FieldColor, Foreground = TextColor, FontSize = FontSize },
            "", $"{accessibleName ?? UiStrings.Get("timePicker.name")}, {Text}").Part("timePicker.button");
        tree.Add(new(Id(21), Kind.Row, Button) { Width = -1, Gap = 10 });
        tree.Add(new(Id(22), Kind.Text, Id(21)) { Width = -1, AlignY = .5f, FontSize = FontSize, Foreground = AccentColor }, "🕒").Part("timePicker.buttonIcon");
        tree.Add(new(Id(23), Kind.Text, Id(21)) { Width = -1, AlignY = .5f, FontSize = FontSize }, Text).Part("timePicker.buttonText");
    }

    public void BuildPopup(WidgetTree tree, ulong overlay)
    {
        int start = tree.Count;
        BuildPopupCore(tree, overlay);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildPopupCore(WidgetTree tree, ulong overlay)
    {
        popup.Overlay = overlay;
        if (!popup.Open) return;
        var panel = popup.Panel(Root, -1, Background, BorderColor);
        panel.Type = Kind.Row;
        Add(tree, panel);
    }

    private void Add(WidgetTree tree, Widget root)
    {
        ArgumentNullException.ThrowIfNull(tree);
        root.Padding = Padding;
        root.Gap = 10;
        root.Foreground = TextColor;
        tree.Add(root, "", UiStrings.Get("timePicker.name")).Part("timePicker");
        int shownHour = Use24Hour ? hour : hour % 12 == 0 ? 12 : hour % 12;
        Column(tree, Id(1), HourUp, Id(3), HourDown, shownHour.ToString("00", CultureInfo.InvariantCulture), true);
        tree.Add(new(Id(5), Kind.Text, Root) { Width = -1, AlignY = .5f, FontSize = FontSize * 2, Style = FontStyle.Bold, Foreground = MutedTextColor }, ":").Part("timePicker.separator");
        Column(tree, Id(6), MinuteUp, Id(8), MinuteDown, minute.ToString("00", CultureInfo.InvariantCulture), false);
        if (!Use24Hour)
            tree.Add(new(Half, Kind.Segmented, Root)
            {
                Width = 120, Height = 48, AlignY = .5f, Value = hour < 12 ? 0 : 1, FontSize = FontSize * .9f, Accent = AccentColor,
                Options = Options.None
            }, $"{AmText}\n{PmText}", UiStrings.Get("timePicker.amPm")).Part("timePicker.amPm");
    }

    private void Column(WidgetTree tree, ulong column, ulong up, ulong value, ulong down, string text, bool hours)
    {
        tree.Add(new(column, Kind.Column, Root) { Width = 92, Height = -1, Gap = 4 }).Part("timePicker.column");
        tree.Add(new(up, Kind.Button, column)
        {
            Height = 44, Radius = 10, Padding = 0, FontSize = FontSize, Background = 0x00000001, BorderWidth = -1, Foreground = AccentColor,
            Options = Options.PointerEvents
        }, "▲", UiStrings.Get(hours ? "timePicker.nextHour" : "timePicker.nextMinute")).Part("timePicker.arrow");
        tree.Add(new(value, Kind.Text, column)
        {
            Height = FontSize * 2.6f, Radius = 12, FontSize = FontSize * 2, Style = FontStyle.Bold, Background = FieldColor, Foreground = TextColor
        }, text, UiStrings.Format(hours ? "timePicker.hours" : "timePicker.minutes", text)).Part("timePicker.value");
        tree.Add(new(down, Kind.Button, column)
        {
            Height = 44, Radius = 10, Padding = 0, FontSize = FontSize, Background = 0x00000001, BorderWidth = -1, Foreground = AccentColor,
            Options = Options.PointerEvents
        }, "▼", UiStrings.Get(hours ? "timePicker.previousHour" : "timePicker.previousMinute")).Part("timePicker.arrow");
    }

    private void Shift(bool hours, int sign)
    {
        if (hours) hour = (hour + sign + 24) % 24;
        else
        {
            int step = Math.Clamp(MinuteStep, 1, 30);
            // Steps land on multiples of the step, so 07 goes to 10 and then 15.
            minute = sign > 0 ? (minute / step + 1) * step : ((minute + step - 1) / step - 1) * step;
            if (minute >= 60) minute = 0;
            else if (minute < 0) minute = 59 / step * step;
        }
        TimeChanged?.Invoke(Time);
        Changed?.Invoke();
    }

    public void Update(WidgetCanvas canvas)
    {
        // A held arrow that is disabled or leaves the screen gets no release.
        if (!enabled || readOnly || !Ui.Exists(canvas, Root)) repeater.Stop();
        repeater.Tick();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Type != EventType.Cancel && e.Id >= first && e.Id < first + 64) return true;
        if (e.Id < first || e.Id >= first + 64) return false;
        bool arrow = e.Id == HourUp || e.Id == HourDown || e.Id == MinuteUp || e.Id == MinuteDown;
        bool hours = e.Id == HourUp || e.Id == HourDown;
        int sign = e.Id == HourUp || e.Id == MinuteUp ? 1 : -1;
        switch (e.Type)
        {
            case EventType.PointerDown when arrow:
                repeater.Start(() => Shift(hours, sign));
                break;
            case EventType.PointerUp when arrow:
                repeater.Stop();
                break;
            case EventType.Click when arrow:
                if (repeater.Pressed) repeater.Pressed = false;
                else Shift(hours, sign);
                break;
            case EventType.Change when e.Id == Half:
                if ((e.Value >= .5f) != (hour >= 12)) { hour = (hour + 12) % 24; TimeChanged?.Invoke(Time); }
                Changed?.Invoke();
                break;
            case EventType.Click when e.Id == Button:
                if (popup.Open) Close();
                else
                {
                    popup.Place(canvas, Button, Use24Hour ? 250 : 340, 2 * Padding + 44 * 2 + 8 + FontSize * 2.6f);
                    Open();
                }
                break;
            case EventType.Cancel when e.Id == Root:
                Close();
                break;
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Panel;
        FieldColor = p.Surface;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

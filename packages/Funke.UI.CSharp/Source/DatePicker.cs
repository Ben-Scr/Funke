using System;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A calendar to choose a day: a month of days with arrows to the months around it, and a tap on the title for a
/// grid of months. Today has a ring, days outside Min and Max are disabled. Month and day names come from
/// <see cref="UiStrings"/> (not culture data, which phones may lack) unless replaced. Build it inline with Build, or as a date button
/// with BuildButton plus BuildPopup. Pass every event to HandleEvent and rebuild when Changed fires. It uses the widget
/// keys from <c>firstId</c> up to <c>firstId + 255</c>.
/// </summary>
public sealed class DatePicker
{
    private readonly ulong first;
    private readonly PopupAnchor popup = new();
    private DateTime date;
    private int viewYear, viewMonth;
    private bool months;

    public DatePicker(ulong firstId, DateTime? date = null)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 256) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((DatePicker)x).Changed?.Invoke());
        Date = date ?? DateTime.Today;
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control, closes its popover and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; if (!value) popup.Open = false; Changed?.Invoke(); } }
    /// <summary>Months can be browsed but no day can be chosen. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The user chose a day.</summary>
    public event Action<DateTime>? DateChanged;

    /// <summary>The chosen day; the time of day is dropped. Setting it shows its month.</summary>
    public DateTime Date
    {
        get => date;
        set
        {
            date = Clamp(value.Date);
            viewYear = date.Year;
            viewMonth = date.Month;
            Changed?.Invoke();
        }
    }
    private DateTime? min, max;
    public DateTime? Min
    {
        get => min;
        set
        {
            if (min == value?.Date) return;
            min = value?.Date;
            if (max < min) max = min;
            Date = date;
        }
    }
    public DateTime? Max
    {
        get => max;
        set
        {
            if (max == value?.Date) return;
            max = value?.Date;
            if (min > max) min = max;
            Date = date;
        }
    }
    public DayOfWeek FirstDayOfWeek { get; set; } = DayOfWeek.Monday;
    /// <summary>The day marked as today; null uses the device's date.</summary>
    public DateTime? Today { get; set; }
    /// <summary>January first; unset takes datePicker.month.1 to .12 from <see cref="UiStrings"/>.</summary>
    public string[] MonthNames { get => monthNames ?? Names(ref builtMonths, ref monthsRevision, "datePicker.month.", 1, 12); set => monthNames = value; }
    /// <summary>Sunday first, as DayOfWeek counts; unset takes datePicker.day.0 to .6 from <see cref="UiStrings"/>.</summary>
    public string[] DayNames { get => dayNames ?? Names(ref builtDays, ref daysRevision, "datePicker.day.", 0, 7); set => dayNames = value; }
    private string[]? monthNames, dayNames, builtMonths, builtDays;
    private int monthsRevision = -1, daysRevision = -1;
    /// <summary>The text of the date button; null shows "3 Mar 2027".</summary>
    public Func<DateTime, string>? Format { get; set; }
    public bool ShowTodayButton { get; set; } = true;
    public string TodayText { get => todayText ?? UiStrings.Get("datePicker.today"); set => todayText = value; }
    private string? todayText;

    /// <summary>Zero fills the parent (inline only; the popover keeps 380).</summary>
    public float Width { get; set; } = 380;
    public float CellHeight { get; set; } = 44;
    public float FontSize { get; set; } = 19;
    public float Padding { get; set; } = 14;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint OnAccentColor { get; set; } = 0x0f141cff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint FieldColor { get; set; } = 0x131a26ff;

    public bool IsOpen => popup.Open;
    private float PopupWidth => Width > 0 ? Width : 380;
    /// <summary>The month on show.</summary>
    public (int Year, int Month) Shown => (viewYear, viewMonth);

    private ulong Id(int offset) => first + (ulong)offset;
    private ulong Root => Id(0);
    private ulong Previous => Id(2);
    private ulong Title => Id(3);
    private ulong NextButton => Id(4);
    private ulong Day(int cell) => Id(16 + cell);
    private ulong MonthCell(int month) => Id(64 + month);
    private ulong TodayButton => Id(81);
    private ulong Button => Id(90);

    private DateTime Clamp(DateTime day)
    {
        if (Min is { } min && day < min.Date) day = min.Date;
        if (Max is { } max && day > max.Date) day = max.Date;
        return day;
    }

    private bool Allowed(DateTime day) => (Min is not { } min || day >= min.Date) && (Max is not { } max || day <= max.Date);

    public string Text(DateTime day) =>
        Format?.Invoke(day) ?? UiStrings.Format("datePicker.shortDate", day.Day, Short(MonthNames[day.Month - 1]), day.Year);

    private static string Short(string name) => name.Length > 3 ? name[..3] : name;

    // Built once per language, so a build does not make new arrays.
    private static string[] Names(ref string[]? cache, ref int revision, string prefix, int from, int count)
    {
        if (cache is not null && revision == UiStrings.Revision) return cache;
        cache = new string[count];
        for (int i = 0; i < count; ++i) cache[i] = UiStrings.Get(prefix + (from + i).ToString(CultureInfo.InvariantCulture));
        revision = UiStrings.Revision;
        return cache;
    }

    // The first cell of the shown month's grid: the week's first day on or before the 1st.
    // Counted in days since 0001-01-01, since it can lie before the first date there is.
    private int GridStart()
    {
        var firstDay = new DateTime(viewYear, viewMonth, 1);
        int back = ((int)firstDay.DayOfWeek - (int)FirstDayOfWeek + 7) % 7;
        return DateOnly.FromDateTime(firstDay).DayNumber - back;
    }

    private static DateTime? DayAt(int number) =>
        number < 0 || number > DateOnly.MaxValue.DayNumber ? null : DateOnly.FromDayNumber(number).ToDateTime(TimeOnly.MinValue);

    public void Open() { popup.Open = true; months = false; viewYear = date.Year; viewMonth = date.Month; Changed?.Invoke(); }
    public void Close() { popup.Open = false; Changed?.Invoke(); }

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent) => Add(tree, new Widget(Root, Kind.Column, parent) { Width = Width, Height = -1 });

    /// <param name="accessibleName">Null reads "datePicker.date" from <see cref="UiStrings"/>.</param>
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
            "", $"{accessibleName ?? UiStrings.Get("datePicker.date")}, {Text(date)}").Part("datePicker.button");
        tree.Add(new(Id(91), Kind.Row, Button) { Width = -1, Gap = 10 });
        tree.Add(new(Id(92), Kind.Text, Id(91)) { Width = -1, AlignY = .5f, FontSize = FontSize, Foreground = AccentColor }, "📅").Part("datePicker.buttonIcon");
        tree.Add(new(Id(93), Kind.Text, Id(91)) { Width = -1, AlignY = .5f, FontSize = FontSize }, Text(date)).Part("datePicker.buttonText");
    }

    /// <summary>Adds the open popover under <paramref name="overlay"/>, a Stack covering the screen.</summary>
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
        if (popup.Open) Add(tree, popup.Panel(Root, PopupWidth, Background, BorderColor));
    }

    private void Add(WidgetTree tree, Widget root)
    {
        ArgumentNullException.ThrowIfNull(tree);
        root.Padding = Padding;
        root.Gap = 8;
        if (root.Background == 0) { root.Background = Background; root.Radius = 16; }
        root.Foreground = TextColor;
        tree.Add(root, "", UiStrings.Get("datePicker.calendar")).Part("datePicker");
        tree.Add(new(Id(1), Kind.Row, Root) { Height = 44, Gap = 6 });
        tree.Add(new(Previous, Kind.Button, Id(1))
        {
            Width = 44, Radius = 22, Padding = 0, FontSize = FontSize * 1.4f, Background = 0x00000001, BorderWidth = -1, Foreground = TextColor
        }, "‹", UiStrings.Get(months ? "datePicker.previousYear" : "datePicker.previousMonth")).Part("datePicker.arrow");
        tree.Add(new(Title, Kind.Button, Id(1))
        {
            Radius = 10, Padding = 0, FontSize = FontSize * 1.05f, Style = FontStyle.Bold, Background = 0x00000001, BorderWidth = -1,
            Foreground = TextColor
        }, months ? $"{viewYear}" : $"{MonthNames[viewMonth - 1]} {viewYear}  ▾", UiStrings.Get(months ? "datePicker.showDays" : "datePicker.chooseMonth"))
            .Part("datePicker.title");
        tree.Add(new(NextButton, Kind.Button, Id(1))
        {
            Width = 44, Radius = 22, Padding = 0, FontSize = FontSize * 1.4f, Background = 0x00000001, BorderWidth = -1, Foreground = TextColor
        }, "›", UiStrings.Get(months ? "datePicker.nextYear" : "datePicker.nextMonth")).Part("datePicker.arrow");

        if (months)
        {
            tree.Add(new(Id(60), Kind.Grid, Root) { Columns = 3, RowHeight = CellHeight + 8, Gap = 8, Height = -1 });
            for (int m = 1; m <= 12; ++m)
            {
                bool chosen = m == viewMonth;
                tree.Add(new(MonthCell(m), Kind.Button, Id(60))
                {
                    Radius = 10, Padding = 0, FontSize = FontSize, BorderWidth = -1,
                    Background = chosen ? AccentColor : 0x00000001, Foreground = chosen ? OnAccentColor : TextColor
                }, Short(MonthNames[m - 1]), MonthNames[m - 1]).Part(chosen ? "datePicker.month datePicker.month.selected" : "datePicker.month");
            }
        }
        else
        {
            tree.Add(new(Id(5), Kind.Grid, Root) { Columns = 7, RowHeight = 26, Height = -1, Options = Options.ExcludeSemantics });
            for (int i = 0; i < 7; ++i)
            {
                string name = DayNames[((int)FirstDayOfWeek + i) % 7];
                tree.Add(new(Id(6 + i), Kind.Text, Id(5)) { FontSize = FontSize * .78f, Style = FontStyle.Bold, Foreground = MutedTextColor },
                    (name.Length > 2 ? name[..2] : name).ToUpperInvariant()).Part("datePicker.weekday");
            }
            tree.Add(new(Id(13), Kind.Grid, Root) { Columns = 7, RowHeight = CellHeight, Gap = 4, Height = -1 });
            int start = GridStart();
            var today = (Today ?? DateTime.Today).Date;
            for (int cell = 0; cell < 42; ++cell)
            {
                if (DayAt(start + cell) is not { } day)
                {
                    // Before the first or after the last date there is.
                    tree.Add(new(Day(cell), Kind.Spacer, Id(13)));
                    continue;
                }
                bool inMonth = day.Month == viewMonth, chosen = day == date, isToday = day == today, allowed = Allowed(day);
                tree.Add(new(Day(cell), Kind.Button, Id(13))
                {
                    Radius = CellHeight / 2, Padding = 0, FontSize = FontSize, Style = chosen ? FontStyle.Bold : FontStyle.None,
                    Background = chosen ? AccentColor : 0x00000001, Foreground = chosen ? OnAccentColor : inMonth ? TextColor : Ui.Fade(MutedTextColor, 0x90),
                    BorderWidth = isToday && !chosen ? 1.5f : -1, BorderColor = AccentColor,
                    Options = (allowed ? Options.None : Options.Disabled) | (chosen ? Options.Selected : Options.None), Accent = AccentColor
                }, day.Day.ToString(CultureInfo.InvariantCulture), UiStrings.Format("datePicker.dayName", DayNames[(int)day.DayOfWeek], day.Day, MonthNames[day.Month - 1], day.Year))
                    .Part(chosen ? "datePicker.day datePicker.day.selected" : isToday ? "datePicker.day datePicker.day.today" : inMonth ? "datePicker.day" : "datePicker.day datePicker.day.outside");
            }
        }
        if (ShowTodayButton)
        {
            tree.Add(new(Id(80), Kind.Row, Root) { Height = 40 });
            tree.Add(new(Id(82), Kind.Spacer, Id(80)));
            tree.Add(new(TodayButton, Kind.Button, Id(80))
            {
                Width = -1, Padding = 14, Radius = 10, FontSize = FontSize * .95f, Background = 0x00000001, BorderWidth = -1, Foreground = AccentColor,
                Options = Allowed((Today ?? DateTime.Today).Date) ? Options.None : Options.Disabled
            }, TodayText).Part("button.ghost datePicker.today");
        }
    }

    public void ShowMonth(int year, int month)
    {
        var shown = new DateTime(Math.Clamp(year, 1, 9999), 1, 1).AddMonths(Math.Clamp(month, 1, 12) - 1);
        viewYear = shown.Year;
        viewMonth = shown.Month;
        Changed?.Invoke();
    }

    private void Step(int monthsBy)
    {
        int shown = (viewYear - 1) * 12 + viewMonth - 1 + monthsBy;
        if (shown < 0 || shown >= 9999 * 12) return;
        viewYear = shown / 12 + 1;
        viewMonth = shown % 12 + 1;
        Changed?.Invoke();
    }

    private void Choose(DateTime day)
    {
        if (!Allowed(day)) return;
        Date = day;
        DateChanged?.Invoke(date);
        if (popup.Open) Close();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Type == EventType.Click && (e.Id >= Day(0) && e.Id < Day(42) || e.Id == TodayButton)) return true;
        if (e.Id < first || e.Id > Id(255)) return false;
        switch (e.Type)
        {
            case EventType.Click when e.Id == Previous: Step(months ? -12 : -1); break;
            case EventType.Click when e.Id == NextButton: Step(months ? 12 : 1); break;
            case EventType.Click when e.Id == Title: months = !months; Changed?.Invoke(); break;
            case EventType.Click when e.Id >= MonthCell(1) && e.Id <= MonthCell(12):
                viewMonth = (int)(e.Id - MonthCell(0));
                months = false;
                Changed?.Invoke();
                break;
            case EventType.Click when e.Id >= Day(0) && e.Id < Day(42):
                if (DayAt(GridStart() + (int)(e.Id - Day(0))) is { } day) Choose(day);
                break;
            case EventType.Click when e.Id == TodayButton:
                Choose((Today ?? DateTime.Today).Date);
                break;
            case EventType.Click when e.Id == Button:
                if (popup.Open) { Close(); break; }
                popup.Place(canvas, Button, PopupWidth, 2 * Padding + 44 + 8 + 26 + 8 + 6 * (CellHeight + 4) + (ShowTodayButton ? 48 : 0));
                Open();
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
        OnAccentColor = p.OnAccent;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

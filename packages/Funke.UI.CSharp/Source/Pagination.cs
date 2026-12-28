using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>
/// Page navigation for long lists and tables: previous and next arrows around page numbers, with "…" where pages are
/// left out, an optional page size choice and a summary such as "21–40 of 245". Pages count from zero in code and
/// from one on screen. Set <see cref="TotalItems"/> to have the page count follow from the page size, or set
/// <see cref="PageCount"/> directly. Every page button is focusable, so the keyboard and screen readers can use it.
/// Build it inside a WidgetView's Build, pass every event to HandleEvent and rebuild when Changed fires. It uses the
/// widget keys from <c>firstId</c> up to <c>firstId + 63</c>.
/// </summary>
public sealed class Pagination
{
    private const int k_MaxSlots = 15;
    private readonly ulong first;
    private int page, pageCount = 1, pageSize = 20, totalItems = -1;

    public Pagination(ulong firstId, int pageCount = 1)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 64) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        this.pageCount = Math.Max(1, pageCount);
        UiStrings.Track(this, static p => ((Pagination)p).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The current page is shown but the user cannot change it. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The user went to another page: its index, from zero.</summary>
    public event Action<int>? PageChanged;
    /// <summary>The user chose another page size.</summary>
    public event Action<int>? PageSizeChanged;

    /// <summary>The current page, from zero.</summary>
    public int Page { get => page; set { int next = Math.Clamp(value, 0, PageCount - 1); if (next == page) return; page = next; Changed?.Invoke(); } }
    /// <summary>How many pages; follows TotalItems and PageSize when TotalItems is set.</summary>
    public int PageCount
    {
        get => totalItems < 0 ? pageCount : 1 + Math.Max(0, totalItems - 1) / pageSize;
        set { pageCount = Math.Max(1, value); totalItems = -1; page = Math.Min(page, PageCount - 1); Changed?.Invoke(); }
    }
    /// <summary>How many items there are in all, or -1 when only the page count is known.</summary>
    public int TotalItems
    {
        get => totalItems;
        set { totalItems = Math.Max(-1, value); page = Math.Min(page, PageCount - 1); Changed?.Invoke(); }
    }
    public int PageSize
    {
        get => pageSize;
        set { pageSize = Math.Max(1, value); page = Math.Min(page, PageCount - 1); Changed?.Invoke(); }
    }
    /// <summary>The first item of the current page and one past its last, when TotalItems is set.</summary>
    public (int Start, int End) Range
    {
        get
        {
            long start = (long)page * pageSize;
            int limit = totalItems < 0 ? int.MaxValue : totalItems;
            return ((int)Math.Min(start, limit), (int)Math.Min(start + pageSize, limit));
        }
    }
    /// <summary>Page sizes to choose from; empty hides the choice.</summary>
    public List<int> PageSizes { get; } = [];
    /// <summary>Pages shown on each side of the current one.</summary>
    public int Siblings { get; set; } = 1;
    /// <summary>Pages always shown at the start and the end.</summary>
    public int Boundary { get; set; } = 1;
    /// <summary>Shows "21–40 of 245" (needs TotalItems).</summary>
    public bool ShowSummary { get; set; } = true;
    public string Name { get => name ?? UiStrings.Get("pagination.name"); set => name = value; }
    private string? name, pageSizeFormat;
    /// <summary>Writes the summary; gets the first item (from one), the last and the total.</summary>
    public Func<int, int, int, string>? SummaryFormat { get; set; }
    public string PageSizeFormat { get => pageSizeFormat ?? UiStrings.Get("pagination.pageSize"); set => pageSizeFormat = value; }

    public float ButtonSize { get; set; } = 40;
    public float Gap { get; set; } = 6;
    public float FontSize { get; set; } = 18;
    public float Radius { get; set; } = 10;
    public uint ButtonColor { get; set; } = 0x00000001;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint OnAccentColor { get; set; } = 0x0f141cff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;

    private ulong Previous => first + 1;
    private ulong Next => first + 2;
    private ulong SizeChoice => first + 3;
    private ulong Summary => first + 4;
    private ulong Numbers => first + 5;
    private ulong Slot(int i) => first + 16 + (ulong)i;
    private ulong Dots(int i) => first + 40 + (ulong)i;

    /// <summary>What the bar shows for <paramref name="count"/> pages around <paramref name="current"/> (both from zero):
    /// page indexes, with -1 for each "…".</summary>
    public static List<int> Items(int count, int current, int siblings = 1, int boundary = 1)
    {
        var items = new List<int>();
        count = Math.Max(1, count);
        current = Math.Clamp(current, 0, count - 1);
        siblings = Math.Clamp(siblings, 0, 3);
        boundary = Math.Clamp(boundary, 1, 2);
        // A "…" only stands in for two or more pages; one hidden page shows as itself.
        if (count <= 2 * boundary + 2 * siblings + 3)
        {
            for (int i = 0; i < count; ++i) items.Add(i);
            return items;
        }
        int lo = Math.Max(Math.Min(current - siblings, count - boundary - 2 * siblings - 2), boundary + 1);
        int hi = (int)Math.Min(Math.Max((long)current + siblings, boundary + 2 * siblings + 1), count - boundary - 2);
        for (int i = 0; i < boundary; ++i) items.Add(i);
        items.Add(lo > boundary + 1 ? -1 : boundary);
        for (int i = lo; i <= hi; ++i) if (items[^1] != i) items.Add(i);
        items.Add(hi < count - boundary - 2 ? -1 : count - boundary - 1);
        for (int i = count - boundary; i < count; ++i) if (items[^1] != i) items.Add(i);
        return items;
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
        int count = PageCount;
        page = Math.Clamp(page, 0, count - 1);
        tree.Add(new(first, Kind.Row, parent) { Height = ButtonSize, Gap = 16 }, "", Name).Part("pagination");
        if (ShowSummary && totalItems >= 0)
        {
            var (from, to) = Range;
            string summary = totalItems == 0 ? UiStrings.Get("pagination.noItems") : SummaryFormat?.Invoke(from + 1, to, totalItems)
                ?? UiStrings.Format("pagination.range", (from + 1).ToString("N0", CultureInfo.InvariantCulture), to.ToString("N0", CultureInfo.InvariantCulture),
                    totalItems.ToString("N0", CultureInfo.InvariantCulture));
            tree.Add(new(Summary, Kind.Text, first) { Width = -1, Height = ButtonSize, FontSize = FontSize * .9f, Foreground = MutedTextColor, Align = TextAlign.Left }, summary)
                .Part("pagination.summary");
        }
        tree.Add(new(first + 6, Kind.Spacer, first));
        tree.Add(new(Numbers, Kind.Row, first) { Width = -1, Height = ButtonSize, Gap = Gap });
        Arrow(tree, Previous, KitIcons.ChevronLeft, UiStrings.Get("common.previousPage"), page == 0);
        var items = Items(count, page, Siblings, Boundary);
        for (int i = 0; i < Math.Min(items.Count, k_MaxSlots); ++i)
        {
            int p = items[i];
            if (p < 0)
            {
                tree.Add(new(Dots(i), Kind.Text, Numbers) { Width = ButtonSize * .7f, Height = ButtonSize, FontSize = FontSize, Foreground = MutedTextColor,
                    Options = Options.ExcludeSemantics }, "…").Part("pagination.ellipsis");
                continue;
            }
            bool current = p == page;
            string number = (p + 1).ToString(CultureInfo.InvariantCulture);
            tree.Add(new(Slot(i), Kind.Button, Numbers)
            {
                Width = -1, MinWidth = ButtonSize, Height = ButtonSize, Padding = 8, Radius = Radius, FontSize = FontSize, BorderWidth = -1,
                Background = current ? AccentColor : ButtonColor, Foreground = current ? OnAccentColor : TextColor,
                Style = current ? FontStyle.Bold : FontStyle.None, Options = current ? Options.Selected : Options.None
            }, number, UiStrings.Format(current ? "pagination.currentPage" : "pagination.page", number))
                .Part(current ? "pagination.page pagination.page.current" : "pagination.page");
        }
        Arrow(tree, Next, KitIcons.ChevronRight, UiStrings.Get("common.nextPage"), page >= count - 1);
        if (PageSizes.Count > 0)
        {
            var sizes = ShownSizes();
            tree.Add(new(SizeChoice, Kind.Dropdown, first)
            {
                Width = 170, Height = ButtonSize, FontSize = FontSize * .9f, Value = sizes.IndexOf(pageSize), Radius = Radius
            }, string.Join('\n', sizes.Select(s => string.Format(CultureInfo.InvariantCulture, PageSizeFormat, s))), UiStrings.Get("pagination.perPage"))
                .Part("pagination.pageSize");
        }
    }

    // A size in use that is not among the choices is listed first, so the dropdown shows it.
    private List<int> ShownSizes() => PageSizes.Contains(pageSize) ? PageSizes : [pageSize, .. PageSizes];

    private void Arrow(WidgetTree tree, ulong id, string icon, string name, bool disabled)
    {
        tree.Add(new(id, Kind.Button, Numbers)
        {
            Width = ButtonSize, Height = ButtonSize, Padding = 0, Radius = Radius, Background = ButtonColor, BorderWidth = 1.5f, BorderColor = BorderColor,
            Options = disabled ? Options.Disabled : Options.None
        }, "", name).Part("button.icon pagination.arrow");
        tree.Add(new(id + 32, Kind.Path, id)
        {
            Width = ButtonSize * .45f, Height = ButtonSize * .45f, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2.2f,
            BorderColor = TextColor, Options = Options.ExcludeSemantics
        }, icon).Part("button.icon.glyph");
    }

    /// <summary>Goes to a page as if the user chose it: PageChanged fires when it differs.</summary>
    public void Go(int index)
    {
        int next = Math.Clamp(index, 0, PageCount - 1);
        if (next == page) return;
        page = next;
        PageChanged?.Invoke(page);
        Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 64) return false;
        if (readOnly) return true;
        if (e.Type == EventType.Click)
        {
            if (e.Id == Previous) Go(page - 1);
            else if (e.Id == Next) Go(page + 1);
            else if (e.Id >= Slot(0) && e.Id < Slot(k_MaxSlots))
            {
                var items = Items(PageCount, page, Siblings, Boundary);
                int slot = (int)(e.Id - Slot(0));
                if (slot < items.Count && items[slot] >= 0) Go(items[slot]);
            }
        }
        else if (e.Type == EventType.Change && e.Id == SizeChoice)
        {
            int index = (int)e.Value;
            var sizes = ShownSizes();
            if (index < 0 || index >= sizes.Count || sizes[index] <= 0 || sizes[index] == pageSize) return true;
            // The first item on screen stays on screen.
            long firstItem = (long)page * pageSize;
            pageSize = sizes[index];
            int next = (int)Math.Min(firstItem / pageSize, PageCount - 1);
            PageSizeChanged?.Invoke(pageSize);
            if (next != page) { page = next; PageChanged?.Invoke(page); }
            Changed?.Invoke();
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
        OnAccentColor = p.OnAccent;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

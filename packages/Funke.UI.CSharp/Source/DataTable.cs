using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>A column of a DataTable. Change it through its properties; the table rebuilds at once.</summary>
public sealed class TableColumn<T>
{
    private readonly DataTable<T> owner;
    private string title;
    private float width, minWidth = 60;
    private TextAlign align = TextAlign.Left;
    private bool sortable = true, resizable = true, hidden;

    internal TableColumn(DataTable<T> owner, string key, string title, Func<T, string> text, float width)
    {
        this.owner = owner;
        Key = key;
        this.title = title;
        Text = text;
        this.width = width;
    }

    public string Key { get; }
    public Func<T, string> Text { get; }
    public string Title { get => title; set => Set(ref title, value ?? ""); }
    /// <summary>Positive is fixed; zero shares the space the fixed columns leave. Dragging the header edge fixes it.</summary>
    public float Width { get => width; set => Set(ref width, Math.Max(0, value)); }
    public float MinWidth { get => minWidth; set => Set(ref minWidth, Math.Max(16, value)); }
    public TextAlign Align { get => align; set => Set(ref align, value); }
    /// <summary>A click on the header sorts by this column.</summary>
    public bool Sortable { get => sortable; set => Set(ref sortable, value); }
    /// <summary>The header's right edge can be dragged to change the width.</summary>
    public bool Resizable { get => resizable; set => Set(ref resizable, value); }
    public bool Hidden { get => hidden; set => Set(ref hidden, value); }
    /// <summary>Orders the rows when sorting; null compares the cell texts, numbers by value.</summary>
    public Comparison<T>? Compare { get; set; }
    /// <summary>A cell's text color; null or zero uses the table's.</summary>
    public Func<T, uint>? Color { get; set; }
    /// <summary>Builds the cell's content instead of its text: the tree, the cell's widget key, the row, and the first
    /// of 15 consecutive keys reserved for the cell's own widgets.</summary>
    public Action<WidgetTree, ulong, T, ulong>? Cell { get; set; }

    /// <summary>The width at the last build, after sharing and limits.</summary>
    public float ShownWidth { get; internal set; }

    private void Set<TValue>(ref TValue field, TValue value)
    {
        if (EqualityComparer<TValue>.Default.Equals(field, value)) return;
        field = value;
        owner.Refresh();
    }
}

/// <summary>
/// A table with a header row: columns sort with a click on their header and resize at its right edge; rows are chosen
/// with a click (MultiSelect toggles them) and opened with a double click. Only the visible rows are built, so long
/// tables scroll smoothly (up to 10 million units high, 250,000 rows of 40); wide tables scroll sideways with the header. Build it inside a WidgetView's Build, pass
/// every event to HandleEvent, call Update every frame and rebuild when Changed fires. It uses the widget keys from
/// <c>firstId</c> up to <c>firstId + 2^32</c>.
/// </summary>
public sealed class DataTable<T>
{
    private const ulong k_Rows = 0x1_0000, k_Lines = 0x0800_0000, k_Cells = 0x1000_0000, k_Range = 0x1_0000_0000;
    private const int k_MaxColumns = 64, k_KeysPerCell = 16;
    private readonly ulong first;
    private readonly List<TableColumn<T>> columns = [];
    private IReadOnlyList<T> source = [];
    private readonly List<T> rows = [];
    private readonly HashSet<T> selected = [];
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private (int Row, double Time) lastClick = (-1, 0);
    private float offset, viewportWidth = 800, viewportHeight = 400;
    private int firstShown = -1;
    private (int Column, float StartX, float StartWidth)? resizing;
    private string? sortKey;
    private bool descending;

    public DataTable(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - k_Range) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static t => ((DataTable<T>)t).Changed?.Invoke());
    }

    /// <summary>The rows, columns or look changed: rebuild the tree.</summary>
    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Rows can be selected but not sorted, resized or reordered. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The chosen rows changed; the argument is the last chosen row, or default when none is.</summary>
    public event Action<T?>? SelectionChanged;
    /// <summary>A row was double-clicked.</summary>
    public event Action<T>? RowActivated;
    /// <summary>A row was right-clicked; X and Y are canvas units, for OpenMenu.</summary>
    public event Action<T, float, float>? RowContextMenu;
    /// <summary>The sort column (null when unsorted) or direction changed.</summary>
    public event Action<string?, bool>? SortChanged;
    /// <summary>A column was resized with its header edge: its key and new width.</summary>
    public event Action<string, float>? ColumnResized;

    // Sizes in canvas units.
    public float RowHeight { get; set; } = 40;
    public float HeaderHeight { get; set; } = 44;
    public float FontSize { get; set; } = 18;
    public float CellPadding { get; set; } = 14;

    // Colors, 0xRRGGBBAA.
    public uint Background { get; set; } = 0x161d2bff;
    public uint HeaderColor { get; set; } = 0x101622ff;
    public uint StripeColor { get; set; } = 0xffffff07;
    public uint LineColor { get; set; } = 0xffffff12;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;

    public bool MultiSelect { get; set; }
    /// <summary>Rows can be dragged to a new place while no sort column is set: the row follows the pointer and the
    /// rows in between slide aside as it passes. A drop moves the item in Items when that is a writable list, and
    /// raises RowMoved either way.</summary>
    public bool Reorderable { get; set; }
    /// <summary>A row was dragged from one place to another (indices in the shown order).</summary>
    public event Action<T, int, int>? RowMoved;
    public bool Striped { get; set; } = true;
    /// <summary>Shown when there are no rows.</summary>
    public string EmptyText { get => emptyText ?? UiStrings.Get("dataTable.empty"); set => emptyText = value; }
    private string? emptyText;

    public IReadOnlyList<TableColumn<T>> Columns => columns;
    /// <summary>The rows in the order shown, sorted when a sort column is set.</summary>
    public IReadOnlyList<T> Rows => rows;
    /// <summary>The data. The table keeps the list and sorts its own copy; call Refresh after changing the list's items.</summary>
    public IReadOnlyList<T> Items
    {
        get => source;
        set
        {
            source = value ?? [];
            Refresh();
        }
    }
    public IReadOnlyCollection<T> SelectedRows => selected;
    public T? Selected { get; private set; }
    public string? SortColumn => sortKey;
    public bool SortDescending => descending;

    public TableColumn<T> AddColumn(string key, string title, Func<T, string> text, float width = 0)
    {
        ArgumentException.ThrowIfNullOrEmpty(key);
        ArgumentNullException.ThrowIfNull(text);
        if (columns.Count == k_MaxColumns) throw new InvalidOperationException($"A table holds at most {k_MaxColumns} columns.");
        if (columns.Any(c => c.Key == key)) throw new ArgumentException($"A column '{key}' already exists.", nameof(key));
        var column = new TableColumn<T>(this, key, title ?? "", text, width);
        columns.Add(column);
        Refresh();
        return column;
    }

    public TableColumn<T> GetColumn(string key) =>
        columns.Find(c => c.Key == key) ?? throw new ArgumentException($"No column '{key}'.", nameof(key));

    /// <summary>Sorts by a column; null restores the items' own order.</summary>
    public void Sort(string? key, bool descending = false)
    {
        if (key is not null) GetColumn(key);
        sortKey = key;
        this.descending = key is not null && descending;
        SortChanged?.Invoke(sortKey, this.descending);
        Refresh();
    }

    public void Select(T? row, bool add = false)
    {
        if (!add || !MultiSelect) selected.Clear();
        if (row is not null) selected.Add(row);
        Selected = row;
        SelectionChanged?.Invoke(row);
        Changed?.Invoke();
    }

    public bool IsSelected(T row) => selected.Contains(row);

    /// <summary>Sorts again and rebuilds; call after the items changed.</summary>
    public void Refresh()
    {
        rows.Clear();
        rows.AddRange(source);
        var column = sortKey is null ? null : columns.Find(c => c.Key == sortKey);
        if (column is not null)
        {
            var compare = column.Compare;
            var cells = compare is null ? SortCells(rows.Select(column.Text).ToList()) : null;
            // A stable sort keeps equal rows in their original order.
            var ordered = rows.Select((row, index) => (row, index)).ToList();
            ordered.Sort((a, b) =>
            {
                int order = compare is null ? CompareCells(cells![a.index], cells[b.index]) : compare(a.row, b.row);
                if (descending) order = -order;
                return order != 0 ? order : a.index.CompareTo(b.index);
            });
            rows.Clear();
            rows.AddRange(ordered.Select(o => o.row));
        }
        // A press or drag of a row does not carry over to whichever row is at its place now.
        pressRow = -1;
        dragLost = dragRow >= 0;
        bool chosen = Selected is not null;
        Deselect(row => !rows.Contains(row));
        if (chosen && !selected.Contains(Selected!))
        {
            Selected = selected.LastOrDefault();
            SelectionChanged?.Invoke(Selected);
        }
        Changed?.Invoke();
    }

    // A set that only grows since it was cleared lists its items in the order they were added, so the last one is the
    // last chosen; removing in place would lose that.
    private void Deselect(Predicate<T> gone)
    {
        var kept = selected.Where(row => !gone(row)).ToList();
        if (kept.Count == selected.Count) return;
        selected.Clear();
        selected.UnionWith(kept);
    }

    // A column's cells as numbers where they are numbers, read the way that suits more of them: with a point, or as the
    // user's language writes them ("1.234,5").
    private static List<(string Text, double? Number)> SortCells(List<string> texts)
    {
        double? Read(string text, bool invariant) => double.TryParse(text,
            invariant ? System.Globalization.NumberStyles.Float : System.Globalization.NumberStyles.Float | System.Globalization.NumberStyles.AllowThousands,
            invariant ? System.Globalization.CultureInfo.InvariantCulture : System.Globalization.CultureInfo.CurrentCulture, out double number) ? number : null;
        bool point = texts.Count(t => Read(t, true) is not null) >= texts.Count(t => Read(t, false) is not null);
        return texts.ConvertAll(t => (t, Read(t, point)));
    }

    // Numbers by value; texts around them, on the side of the digits where they sort.
    private static int CompareCells((string Text, double? Number) a, (string Text, double? Number) b)
    {
        static int Side((string Text, double? Number) cell) =>
            cell.Number is not null ? 0 : string.Compare(cell.Text, "0", StringComparison.CurrentCultureIgnoreCase) < 0 ? -1 : 1;
        int left = Side(a), right = Side(b);
        if (left != right) return left.CompareTo(right);
        return left == 0 ? a.Number!.Value.CompareTo(b.Number!.Value) : string.Compare(a.Text, b.Text, StringComparison.CurrentCultureIgnoreCase);
    }

    private ulong Root => first;
    private ulong Frame => first + 1;
    private ulong Table => first + 2;
    private ulong Header => first + 3;
    private ulong Body => first + 4;
    private ulong Content => first + 5;
    private ulong HeaderCell(int column) => first + 0x100 + (ulong)column * 8;
    private ulong Grip(int column) => first + 0x100 + (ulong)column * 8 + 5;
    private ulong Row(int index) => first + k_Rows + (ulong)index;
    private ulong Line(int index, int part) => first + k_Lines + (ulong)index * 2 + (ulong)part;
    private ulong Cell(int index, int column) => first + k_Cells + ((ulong)index * k_MaxColumns + (ulong)column) * k_KeysPerCell;

    private float Layout()
    {
        var shown = columns.Where(c => !c.Hidden).ToList();
        float fixedWidth = shown.Where(c => c.Width > 0).Sum(c => Math.Max(c.MinWidth, c.Width));
        int fills = shown.Count(c => c.Width <= 0);
        float share = fills == 0 ? 0 : Math.Max(0, viewportWidth - fixedWidth) / fills;
        float total = 0;
        foreach (var column in shown)
        {
            column.ShownWidth = column.Width > 0 ? Math.Max(column.MinWidth, column.Width) : Math.Max(column.MinWidth, share);
            total += column.ShownWidth;
        }
        return total;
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
        float total = Layout();
        tree.Add(new(Root, Kind.Stack, parent) { Background = Background, Options = Options.ClipChildren }).Part("dataTable");
        // Header and body scroll sideways together; the body scrolls down on its own under the fixed header.
        tree.Add(new(Frame, Kind.Scroll, Root) { Options = Options.Horizontal });
        tree.Add(new(Table, Kind.Column, Frame) { Width = Math.Max(total, viewportWidth) });
        tree.Add(new(Header, Kind.Stack, Table) { Height = HeaderHeight, Background = HeaderColor }).Part("dataTable.header");
        tree.Add(new(first + 6, Kind.Row, Header));
        float x = 0;
        for (int c = 0; c < columns.Count; ++c)
        {
            var column = columns[c];
            if (column.Hidden) continue;
            bool sorted = sortKey == column.Key;
            ulong cell = HeaderCell(c);
            string arrow = sorted ? descending ? "  ▼" : "  ▲" : "";
            if (column.Sortable)
                tree.Add(new(cell, Kind.Button, first + 6)
                {
                    Width = column.ShownWidth, Radius = -1, BorderWidth = -1, Padding = 0, Background = 0x00000001, Foreground = sorted ? TextColor : MutedTextColor
                }, "", sorted ? UiStrings.Format(descending ? "dataTable.sortedDescending" : "dataTable.sortedAscending", column.Title) : column.Title)
                    .Part(sorted ? "dataTable.headerCell dataTable.headerCell.sorted" : "dataTable.headerCell");
            else tree.Add(new(cell, Kind.Stack, first + 6) { Width = column.ShownWidth });
            tree.Add(new(cell + 1, Kind.Text, cell)
            {
                X = CellPadding, Width = column.ShownWidth - 2 * CellPadding, AlignY = .5f, FontSize = FontSize * .9f, Style = FontStyle.Bold,
                Overflow = TextOverflow.Ellipsis, Align = column.Align, Foreground = sorted ? TextColor : MutedTextColor,
                Options = Options.ExcludeSemantics
            }, column.Title.ToUpperInvariant() + arrow).Part(sorted ? "dataTable.headerText dataTable.headerText.sorted" : "dataTable.headerText");
            x += column.ShownWidth;
            if (column.Resizable)
            {
                // A wide invisible grip over the header edge with a thin line in it.
                tree.Add(new(Grip(c), Kind.Stack, Header)
                {
                    X = x - 8, Width = 16, ZIndex = 1, Options = Options.PointerEvents
                }, "", UiStrings.Format("dataTable.resize", column.Title));
                tree.Add(new(Grip(c) + 1, Kind.Box, Grip(c))
                {
                    Width = resizing?.Column == c ? 3 : 1.5f, Height = HeaderHeight * .5f, AlignX = .5f, AlignY = .5f,
                    Background = resizing?.Column == c ? AccentColor : LineColor, Radius = 1
                }).Part("dataTable.grip");
            }
        }
        tree.Add(new(first + 7, Kind.Box, Header) { Height = 1, AlignY = 1, Background = LineColor }).Part("dataTable.line");

        float height = Math.Max(RowHeight, viewportHeight - HeaderHeight);
        if (rows.Count == 0)
        {
            tree.Add(new(first + 8, Kind.Stack, Table) { Height = height });
            tree.Add(new(first + 9, Kind.Text, first + 8)
            {
                Width = -1, Height = -1, AlignX = .5f, Y = 28, FontSize = FontSize, Foreground = MutedTextColor
            }, EmptyText).Part("dataTable.empty");
            return;
        }
        offset = Math.Clamp(offset, 0, Math.Max(0, rows.Count * RowHeight - height));
        firstShown = (int)(offset / RowHeight);
        tree.VirtualList(new(Body, Kind.Scroll, Table) { Height = height }, Content, Row(0), (uint)rows.Count, RowHeight, offset,
            (ui, i, row) => BuildRow(ui, (int)i, row));
    }

    private void BuildRow(WidgetTree tree, int index, Widget row)
    {
        var item = rows[index];
        row.Type = Kind.Button;
        row.Padding = 0;
        row.Radius = -1;
        row.BorderWidth = -1;
        row.Background = Striped && index % 2 == 1 ? StripeColor : 0x00000001;
        row.Accent = AccentColor;
        row.Foreground = TextColor;
        if (selected.Contains(item)) row.Options |= Options.Selected;
        if (Reorderable && sortKey is null && !readOnly) row.Options |= Options.PointerEvents;
        if (index == dragRow)
        {
            // The dragged row is lifted above the others.
            row.ZIndex = 10;
            row.Background = Background;
            row.ShadowColor = 0x00000090;
            row.ShadowBlur = 18;
            row.ShadowY = 6;
        }
        tree.Add(row, "", columns.Count > 0 ? string.Join(", ", columns.Where(c => !c.Hidden).Select(c => c.Text(item))) : "")
            .Part((row.Options & Options.Selected) != 0 ? "dataTable.row dataTable.row.selected" : Striped && index % 2 == 1 ? "dataTable.row dataTable.row.striped" : "dataTable.row");
        ulong line = Line(index, 0);
        tree.Add(new(line, Kind.Row, row.Id) { WidthPercent = 100, HeightPercent = 100 });
        for (int c = 0; c < columns.Count; ++c)
        {
            var column = columns[c];
            if (column.Hidden) continue;
            ulong cell = Cell(index, c);
            tree.Add(new(cell, Kind.Stack, line) { Width = column.ShownWidth, Options = Options.ExcludeSemantics });
            if (column.Cell is { } custom)
            {
                custom(tree, cell, item, cell + 1);
                continue;
            }
            uint color = column.Color?.Invoke(item) ?? 0;
            tree.Add(new(cell + 1, Kind.Text, cell)
            {
                X = CellPadding, Width = column.ShownWidth - 2 * CellPadding, AlignY = .5f, FontSize = FontSize, Overflow = TextOverflow.Ellipsis,
                Align = column.Align, Foreground = color != 0 ? color : TextColor
            }, column.Text(item)).Part("dataTable.cell");
        }
        tree.Add(new(Line(index, 1), Kind.Box, row.Id) { Height = 1, AlignY = 1, Background = LineColor }).Part("dataTable.line");
    }

    /// <summary>Follows the viewport's size.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (canvas.TryGetBounds(Root, out var area) && area.Width > 0 &&
            (MathF.Abs(area.Width - viewportWidth) > .5f || MathF.Abs(area.Height - viewportHeight) > .5f))
        {
            (viewportWidth, viewportHeight) = (area.Width, area.Height);
            Changed?.Invoke();
        }
        // The release of a row or grip that is gone, or of a disabled table, never comes.
        if (dragRow >= 0 && (dragLost || !enabled || readOnly || !Ui.Exists(canvas, Row(dragRow)))) EndDrag(canvas, false);
        if (resizing is { } held && (!enabled || readOnly || !Ui.Exists(canvas, Grip(held.Column))))
        {
            resizing = null;
            Changed?.Invoke();
        }
        if (!Ui.Exists(canvas, Body)) bodyGone = true;
        else if (canvas.TryGetBounds(Body, out _) && canvas.TryGetScroll(Body, out var scroll))
        {
            // A body that left the tree (an empty table, a hidden tab) starts over at the top: back to its place.
            if (bodyGone && scroll.Offset != offset) canvas.SetScroll(Body, offset);
            else if (scroll.Offset != offset)
            {
                offset = scroll.Offset;
                if ((int)(offset / RowHeight) != firstShown) Changed?.Invoke();
            }
            bodyGone = false;
        }
    }
    private bool bodyGone = true;

    private int RowOf(ulong id) => id >= Row(0) && id < Row(0) + (ulong)rows.Count ? (int)(id - Row(0)) : -1;

    private int RowOfCell(ulong id)
    {
        if (id < first + k_Cells || id >= first + k_Range) return -1;
        int index = (int)((id - first - k_Cells) / (k_MaxColumns * k_KeysPerCell));
        return index < rows.Count ? index : -1;
    }

    // The row a point lies on, whichever of its parts is in front there.
    private int RowAt(ulong id)
    {
        if (RowOf(id) is >= 0 and var row) return row;
        if (id >= Line(0, 0) && id < Line(rows.Count, 0)) return (int)((id - Line(0, 0)) / 2);
        return RowOfCell(id);
    }

    private int ColumnOf(ulong id, ulong part)
    {
        if (id < first + 0x100 || id >= first + 0x100 + k_MaxColumns * 8) return -1;
        ulong at = id - first - 0x100;
        return at % 8 == part && (int)(at / 8) < columns.Count ? (int)(at / 8) : -1;
    }

    private int pressRow = -1, dragRow = -1, dragTarget = -1;
    private float pressY;
    private bool dragLost;

    // Rows between the dragged row's place and its target move one row toward the gap; the others go back.
    private void ShiftRows(WidgetCanvas canvas)
    {
        for (int j = firstShown; j < Math.Min(rows.Count, firstShown + 64); ++j)
        {
            if (j == dragRow || !Ui.Exists(canvas, Row(j))) continue;
            float shift = j > dragRow && j <= dragTarget ? -RowHeight : j < dragRow && j >= dragTarget ? RowHeight : 0;
            canvas.Animate(Row(j), new WidgetAnimation { To = new WidgetPose { Y = shift }, Duration = .15f, Easing = Curve.Smooth, Channels = AnimationChannels.Y });
        }
    }

    private void EndDrag(WidgetCanvas canvas, bool drop)
    {
        int from = dragRow, to = dragTarget;
        dragRow = dragTarget = pressRow = -1;
        dragLost = false;
        for (int j = firstShown; j < Math.Min(rows.Count, firstShown + 64); ++j)
            if (Ui.Exists(canvas, Row(j)))
                canvas.Animate(Row(j), new WidgetAnimation { To = new WidgetPose(), Duration = 0, Channels = AnimationChannels.Y });
        if (drop && from >= 0 && to >= 0 && from != to && from < rows.Count && to < rows.Count)
        {
            var item = rows[from];
            if (source is IList<T> { IsReadOnly: false } list && sortKey is null && from < list.Count)
            {
                list.RemoveAt(from);
                list.Insert(Math.Min(to, list.Count), item);
                Refresh();
            }
            else
            {
                rows.RemoveAt(from);
                rows.Insert(to, item);
                Changed?.Invoke();
            }
            RowMoved?.Invoke(item, from, to);
            return;
        }
        Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        int row = RowOf(e.Id), header = ColumnOf(e.Id, 0), grip = ColumnOf(e.Id, 5);
        switch (e.Type)
        {
            case EventType.PointerDown when row >= 0 && Reorderable && sortKey is null && !readOnly:
                if (dragRow >= 0) EndDrag(canvas, false);
                pressRow = row;
                pressY = e.Y;
                return true;
            case EventType.PointerMove when row >= 0 && pressRow == row:
            {
                float dy = e.Y - pressY;
                if (dragRow < 0)
                {
                    if (MathF.Abs(dy) < 8) return true;
                    // Moved far enough: the row is dragged, and neither a scroll nor a click takes the gesture.
                    canvas.ClaimPointer(e.Id);
                    dragRow = dragTarget = row;
                    Changed?.Invoke();
                }
                canvas.Animate(Row(dragRow), new WidgetAnimation { To = new WidgetPose { Y = dy }, Duration = 0, Channels = AnimationChannels.Y });
                int target = Math.Clamp(dragRow + (int)MathF.Round(dy / RowHeight), 0, rows.Count - 1);
                if (target != dragTarget)
                {
                    dragTarget = target;
                    ShiftRows(canvas);
                }
                return true;
            }
            case EventType.PointerUp when row >= 0 && pressRow >= 0:
                if (dragRow >= 0) EndDrag(canvas, true);
                else pressRow = -1;
                return true;
            case EventType.Scroll when e.Id == Body:
                offset = e.Value;
                if ((int)(offset / RowHeight) != firstShown) Changed?.Invoke();
                return true;
            case EventType.Click when header >= 0 && columns[header].Sortable && !readOnly:
            {
                // Ascending, descending, then back to the items' own order.
                string key = columns[header].Key;
                if (sortKey != key) Sort(key);
                else if (!descending) Sort(key, true);
                else Sort(null);
                return true;
            }
            case EventType.PointerDown when grip >= 0 && !readOnly:
                resizing = (grip, e.X, columns[grip].ShownWidth);
                Changed?.Invoke();
                return true;
            case EventType.PointerMove when grip >= 0 && resizing?.Column == grip:
            {
                var column = columns[grip];
                float width = MathF.Round(Math.Max(column.MinWidth, resizing.Value.StartWidth + e.X - resizing.Value.StartX));
                if (width != column.Width)
                {
                    column.Width = width;
                    ColumnResized?.Invoke(column.Key, width);
                }
                return true;
            }
            case EventType.PointerUp when grip >= 0:
                resizing = null;
                Changed?.Invoke();
                return true;
            case EventType.Click when row >= 0:
            {
                var item = rows[row];
                double now = clock.Elapsed.TotalSeconds;
                bool twice = lastClick.Row == row && now - lastClick.Time < .4;
                lastClick = twice ? (-1, 0) : (row, now);
                if (twice)
                {
                    RowActivated?.Invoke(item);
                    return true;
                }
                if (MultiSelect && selected.Contains(item))
                {
                    Deselect(r => selected.Comparer.Equals(r, item));
                    Selected = selected.LastOrDefault();
                    SelectionChanged?.Invoke(Selected);
                    Changed?.Invoke();
                }
                else Select(item, MultiSelect);
                return true;
            }
            case EventType.ContextMenu when RowAt(e.Id) >= 0:
            {
                var item = rows[RowAt(e.Id)];
                if (!selected.Contains(item)) Select(item);
                RowContextMenu?.Invoke(item, e.X, e.Y);
                return true;
            }
            default:
                return e.Id >= first && e.Id < first + k_Range;
        }
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Panel;
        HeaderColor = p.Background;
        StripeColor = p.IsDark ? 0xffffff07u : 0x00000008u;
        LineColor = p.Line;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        Changed?.Invoke();
    }
}

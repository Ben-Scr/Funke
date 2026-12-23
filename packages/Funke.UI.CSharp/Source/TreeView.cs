using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>Where a dragged node lands relative to the row it is dropped on.</summary>
public enum TreeDropPosition { Before, Inside, After }

/// <summary>A node of a TreeView. Change it through the view, or call the view's Refresh after changing it.</summary>
public sealed class TreeNode
{
    internal readonly List<TreeNode> children = [];

    internal TreeNode(string key, string label) { Key = key; Label = label; }

    public string Key { get; }
    public string Label { get; set; }
    /// <summary>Text drawn left of the label, such as an emoji or a symbol; empty draws none.</summary>
    public string Icon { get; set; } = "";
    /// <summary>Zero draws the icon in the text color.</summary>
    public uint IconColor { get; set; }
    /// <summary>Muted text at the right end of the row, such as a count.</summary>
    public string Detail { get; set; } = "";
    public TreeNode? Parent { get; internal set; }
    public IReadOnlyList<TreeNode> Children => children;
    public bool Expanded { get; set; }
    /// <summary>The node can be dragged to another place.</summary>
    public bool Movable { get; set; } = true;
    /// <summary>Other nodes may be dropped into this one.</summary>
    public bool AcceptsChildren { get; set; } = true;
    /// <summary>Your own data for the node.</summary>
    public object? Tag { get; set; }
    public int Depth => Parent is null ? 0 : Parent.Depth + 1;

    public bool IsAncestorOf(TreeNode node)
    {
        for (var p = node.Parent; p is not null; p = p.Parent)
            if (p == this) return true;
        return false;
    }
}

/// <summary>
/// A tree of expandable rows, like a scene hierarchy or a file browser. Only the visible rows are built, so trees of any
/// size scroll smoothly. Rows are chosen with a click (MultiSelect toggles them), opened with a double click and, with
/// AllowDragging, dragged before, after or into other rows. Build it inside a WidgetView's Build, pass every event to
/// HandleEvent, call Update every frame and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up
/// to <c>firstId + 2^32</c>.
/// </summary>
public sealed class TreeView
{
    private const ulong k_Rows = 0x100, k_Parts = 0x1000_0000, k_Range = 0x1_0000_0000;
    private const int k_PartsPerRow = 16;
    private readonly ulong first;
    private readonly Dictionary<string, TreeNode> nodes = [];
    private readonly List<TreeNode> roots = [];
    private readonly List<TreeNode> visible = [];
    private readonly HashSet<string> selected = [];
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private string filter = "";
    private float offset, viewport = 400;
    private int firstShown = -1;
    private (int Row, double Time) lastClick = (-1, 0);
    // The node being dragged and where it would land.
    private TreeNode? dragged;
    private (int Row, TreeDropPosition Position) landing = (-1, TreeDropPosition.Inside);

    public TreeView(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - k_Range) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static t => ((TreeView)t).Changed?.Invoke());
    }

    /// <summary>The tree or its look changed: rebuild the tree.</summary>
    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Entries can be opened and selected but not dragged. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The chosen node changed; null when none is chosen.</summary>
    public event Action<string?>? SelectionChanged;
    /// <summary>A node was double-clicked.</summary>
    public event Action<string>? NodeActivated;
    /// <summary>A node was expanded (true) or collapsed (false).</summary>
    public event Action<string, bool>? NodeToggled;
    /// <summary>A dragged node was moved: its key, its new parent's key (null at the top) and its index there.</summary>
    public event Action<string, string?, int>? NodeMoved;
    /// <summary>A row was right-clicked; X and Y are canvas units, for OpenMenu.</summary>
    public event Action<string, float, float>? NodeContextMenu;
    /// <summary>Asked before a drop moves a node: the node, its new parent (null at the top) and index. False refuses.</summary>
    public Func<TreeNode, TreeNode?, int, bool>? CanMove { get; set; }

    // Sizes in canvas units.
    public float RowHeight { get; set; } = 36;
    public float Indent { get; set; } = 22;
    public float FontSize { get; set; } = 18;
    public float RowRadius { get; set; } = 7;
    public float Padding { get; set; } = 6;

    // Colors, 0xRRGGBBAA.
    public uint Background { get; set; } = 0x00000001;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint GuideColor { get; set; } = 0xffffff14;

    public bool MultiSelect { get; set; }
    /// <summary>Rows can be dragged before, after or into other rows.</summary>
    public bool AllowDragging { get; set; }
    /// <summary>A faint line left of each child row, under its parent's arrow.</summary>
    public bool ShowGuides { get; set; } = true;
    /// <summary>Shown when the tree is empty or nothing matches the filter.</summary>
    public string EmptyText { get => emptyText ?? UiStrings.Get("treeView.empty"); set => emptyText = value; }
    private string? emptyText;
    /// <summary>The drag group of the rows; change it if other draggables in the canvas use this one.</summary>
    public uint DragGroup { get; set; } = 0x7EE0;

    public IReadOnlyList<TreeNode> Roots => roots;
    public int Count => nodes.Count;
    /// <summary>Every node, in no particular order.</summary>
    public IEnumerable<TreeNode> Nodes => nodes.Values;
    public TreeNode? Find(string key) => nodes.TryGetValue(key, out var node) ? node : null;
    public TreeNode this[string key] => Find(key) ?? throw new ArgumentException($"No node '{key}'.", nameof(key));
    /// <summary>The last chosen node, or null.</summary>
    public string? Selected { get; private set; }
    public IReadOnlyCollection<string> SelectedKeys => selected;
    /// <summary>The number of rows shown: expanded and matching the filter.</summary>
    public int VisibleCount => visible.Count;

    /// <summary>Shows only nodes whose label contains this text, case ignored, with their ancestors; empty shows all.</summary>
    public string Filter
    {
        get => filter;
        set { filter = value ?? ""; Notify(); }
    }

    public TreeNode Add(string key, string label, string? parent = null, string icon = "")
    {
        ArgumentException.ThrowIfNullOrEmpty(key);
        if (nodes.ContainsKey(key)) throw new ArgumentException($"A node '{key}' already exists.", nameof(key));
        var owner = parent is null ? null : this[parent];
        var node = new TreeNode(key, label ?? "") { Icon = icon ?? "", Parent = owner };
        (owner?.children ?? roots).Add(node);
        nodes[key] = node;
        Notify();
        return node;
    }

    /// <summary>Removes the node and everything under it.</summary>
    public bool Remove(string key)
    {
        if (!nodes.TryGetValue(key, out var node)) return false;
        (node.Parent?.children ?? roots).Remove(node);
        bool chosen = false;
        foreach (var gone in Walk(node))
        {
            nodes.Remove(gone.Key);
            if (gone == dragged) dragged = null;
            chosen |= selected.Contains(gone.Key);
        }
        if (chosen) Deselect(k => !nodes.ContainsKey(k));
        if (chosen) SetSelected(selected.LastOrDefault());
        Notify();
        return true;
    }

    // A set that only grows since it was cleared lists its keys in the order they were added, so the last one is the last
    // chosen; removing in place would lose that.
    private void Deselect(Predicate<string> gone)
    {
        var kept = selected.Where(k => !gone(k)).ToList();
        selected.Clear();
        selected.UnionWith(kept);
    }

    public void Clear()
    {
        dragged = null;
        nodes.Clear();
        roots.Clear();
        bool chosen = selected.Count > 0;
        selected.Clear();
        if (chosen) SetSelected(null);
        Notify();
    }

    /// <summary>Moves a node under <paramref name="parent"/> (null for the top) at <paramref name="index"/>.</summary>
    public void Move(string key, string? parent, int index)
    {
        var node = this[key];
        var owner = parent is null ? null : this[parent];
        if (owner == node || owner is not null && node.IsAncestorOf(owner))
            throw new ArgumentException("A node cannot move into itself.", nameof(parent));
        var from = node.Parent?.children ?? roots;
        var to = owner?.children ?? roots;
        int old = from.IndexOf(node);
        from.RemoveAt(old);
        if (from == to && old < index) --index;
        to.Insert(Math.Clamp(index, 0, to.Count), node);
        node.Parent = owner;
        Notify();
    }

    public void Expand(string key) => SetExpanded(this[key], true);
    public void Collapse(string key) => SetExpanded(this[key], false);
    public void Toggle(string key) => SetExpanded(this[key], !this[key].Expanded);

    public void ExpandAll()
    {
        foreach (var node in nodes.Values) node.Expanded = node.children.Count > 0;
        Notify();
    }

    public void CollapseAll()
    {
        foreach (var node in nodes.Values) node.Expanded = false;
        Notify();
    }

    /// <summary>Expands the node's ancestors and scrolls its row into view at the next Update.</summary>
    public void Reveal(string key)
    {
        for (var p = this[key].Parent; p is not null; p = p.Parent) p.Expanded = true;
        reveal = key;
        Notify();
    }
    private string? reveal;

    /// <summary>Chooses a node; with <paramref name="add"/> it joins the chosen ones (MultiSelect). Null clears.</summary>
    public void Select(string? key, bool add = false)
    {
        if (key is not null && !nodes.ContainsKey(key)) throw new ArgumentException($"No node '{key}'.", nameof(key));
        if (!add || !MultiSelect) selected.Clear();
        if (key is not null) selected.Add(key);
        SetSelected(key);
        Notify();
    }

    public bool IsSelected(string key) => selected.Contains(key);

    /// <summary>Call after changing nodes' labels, icons or other settings directly.</summary>
    public void Refresh() => Notify();

    private void SetSelected(string? key)
    {
        Selected = key;
        SelectionChanged?.Invoke(key);
    }

    private void SetExpanded(TreeNode node, bool expanded)
    {
        if (node.Expanded == expanded) return;
        node.Expanded = expanded;
        NodeToggled?.Invoke(node.Key, expanded);
        Notify();
    }

    private void Notify() => Changed?.Invoke();

    private static IEnumerable<TreeNode> Walk(TreeNode node)
    {
        yield return node;
        foreach (var child in node.children)
            foreach (var n in Walk(child)) yield return n;
    }

    private ulong Root => first;
    private ulong Scroll => first + 1;
    private ulong Content => first + 2;
    private ulong Ghost => first + 3;
    private ulong Row(int index) => first + k_Rows + (ulong)index;
    private ulong Part(int index, int part) => first + k_Parts + (ulong)index * k_PartsPerRow + (ulong)part;

    private bool Matches(TreeNode node) =>
        filter.Length == 0 || node.Label.Contains(filter, StringComparison.OrdinalIgnoreCase) || node.children.Any(Matches);

    private void Flatten(List<TreeNode> list)
    {
        foreach (var node in list)
        {
            if (!Matches(node)) continue;
            visible.Add(node);
            if (node.children.Count > 0 && (node.Expanded || filter.Length > 0)) Flatten(node.children);
        }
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
        visible.Clear();
        Flatten(roots);
        tree.Add(new(Root, Kind.Stack, parent) { Background = Background, Options = Options.ClipChildren }).Part("treeView");
        if (visible.Count == 0)
        {
            tree.Add(new(first + 4, Kind.Text, Root) { Width = -1, Height = -1, AlignX = .5f, Y = 24, FontSize = FontSize, Foreground = MutedTextColor },
                EmptyText).Part("treeView.empty");
            return;
        }
        int count = visible.Count;
        float limit = Math.Max(0, count * RowHeight - viewport);
        offset = Math.Clamp(offset, 0, limit);
        firstShown = (int)(offset / RowHeight);
        tree.VirtualList(new(Scroll, Kind.Scroll, Root) { Height = viewport }, Content, Row(0), (uint)count, RowHeight, offset,
            (ui, i, row) => BuildRow(ui, (int)i, row));
        if (dragged is not null)
        {
            tree.Add(new(Ghost, Kind.Row, Root)
            {
                Width = -1, Height = RowHeight, Padding = 12, Gap = 8, Radius = RowRadius, Background = 0x263244f0, ZIndex = 100,
                BorderWidth = 1, BorderColor = Fade(AccentColor, 0x90), ShadowColor = 0x00000080, ShadowBlur = 12, ShadowY = 4,
                X = ghost.X, Y = ghost.Y, Options = Options.ExcludeSemantics
            }).Part("treeView.ghost");
            if (dragged.Icon.Length > 0)
                tree.Add(new(first + 5, Kind.Text, Ghost) { Width = -1, AlignY = .5f, FontSize = FontSize, Foreground = dragged.IconColor }, dragged.Icon);
            tree.Add(new(first + 6, Kind.Text, Ghost) { Width = -1, AlignY = .5f, FontSize = FontSize, Foreground = TextColor }, dragged.Label);
        }
    }
    private (float X, float Y) ghost;

    private void BuildRow(WidgetTree tree, int index, Widget row)
    {
        var node = visible[index];
        bool chosen = selected.Contains(node.Key), parent = node.children.Count > 0;
        bool target = landing.Row == index && dragged is not null;
        int depth = node.Depth;
        row.Type = Kind.Button;
        row.Padding = 0;
        row.Radius = RowRadius;
        row.Background = target && landing.Position == TreeDropPosition.Inside ? Fade(AccentColor, 0x38) : 0x00000001;
        row.BorderWidth = target && landing.Position == TreeDropPosition.Inside ? 1.5f : -1;
        row.BorderColor = AccentColor;
        row.Foreground = TextColor;
        row.FontSize = FontSize;
        row.Options = (chosen ? Options.Selected : Options.None) |
            (AllowDragging && !readOnly && node.Movable ? Options.Draggable : Options.None) | (AllowDragging && !readOnly ? Options.DropTarget : Options.None);
        // The tree draws its own drop marks and dragged row, so the native tint and label stay off.
        row.Accent = AllowDragging ? AccentColor & 0xffffff00 : AccentColor;
        row.DragGroup = DragGroup;
        tree.Add(row, "", node.Label).Part(chosen ? "treeView.row treeView.row.selected" : "treeView.row");

        ulong line = Part(index, 0);
        tree.Add(new(line, Kind.Row, row.Id) { WidthPercent = 100, HeightPercent = 100, Gap = 6, Padding = 4 });
        // A zero width would fill the row, so top-level rows have no indent widget at all.
        if (depth > 0) tree.Add(new(Part(index, 1), Kind.Spacer, line) { Width = depth * Indent });
        if (parent)
            tree.Add(new(Part(index, 2), Kind.Button, line)
            {
                Width = 24, Height = 24, AlignY = .5f, Radius = 6, Padding = 0, Background = 0x00000001, BorderWidth = -1,
                FontSize = FontSize, Foreground = MutedTextColor
            }, node.Expanded || filter.Length > 0 ? "▾" : "▸", UiStrings.Format(node.Expanded ? "treeView.collapse" : "treeView.expand", node.Label))
                .Part("treeView.arrow");
        else tree.Add(new(Part(index, 2), Kind.Spacer, line) { Width = 24 });
        if (node.Icon.Length > 0)
            tree.Add(new(Part(index, 3), Kind.Text, line)
            {
                Width = -1, AlignY = .5f, FontSize = FontSize, Foreground = node.IconColor != 0 ? node.IconColor : TextColor,
                Options = Options.ExcludeSemantics
            }, node.Icon).Part("treeView.icon");
        tree.Add(new(Part(index, 4), Kind.Text, line)
        {
            AlignY = .5f, FontSize = FontSize, Overflow = TextOverflow.Ellipsis, Align = TextAlign.Left, Foreground = TextColor,
            Options = Options.ExcludeSemantics
        }, node.Label).Part(chosen ? "treeView.label treeView.label.selected" : "treeView.label");
        if (node.Detail.Length > 0)
            tree.Add(new(Part(index, 5), Kind.Text, line)
            {
                Width = -1, AlignY = .5f, FontSize = FontSize * .85f, Foreground = MutedTextColor, Options = Options.ExcludeSemantics
            }, node.Detail).Part("treeView.detail");
        tree.Add(new(Part(index, 6), Kind.Spacer, line) { Width = 4 });

        // A faint line under the parent's arrow ties the children to it.
        if (ShowGuides && depth > 0)
            tree.Add(new(Part(index, 7), Kind.Box, row.Id)
            {
                X = 4 + (depth - 1) * Indent + 11, Width = 1.5f, Background = GuideColor, Options = Options.ExcludeSemantics
            }).Part("treeView.guide");
        if (target && landing.Position != TreeDropPosition.Inside)
            tree.Add(new(Part(index, 8), Kind.Box, row.Id)
            {
                X = 4 + depth * Indent + 28, Height = 3, Radius = 1.5f, Background = AccentColor,
                AlignY = landing.Position == TreeDropPosition.Before ? 0 : 1, Options = Options.ExcludeSemantics
            }).Part("treeView.dropMark");
    }

    /// <summary>Follows the viewport's size, a reveal request and the dragged row.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (canvas.TryGetBounds(Root, out var area) && area.Height > 0 && MathF.Abs(area.Height - viewport) > .5f)
        {
            viewport = area.Height;
            Notify();
        }
        if (reveal is not null && visible.Count > 0)
        {
            int index = visible.FindIndex(n => n.Key == reveal);
            reveal = null;
            if (index >= 0)
            {
                float top = index * RowHeight;
                if (top < offset) offset = top;
                else if (top + RowHeight > offset + viewport) offset = top + RowHeight - viewport;
                else index = -1;
                if (index >= 0)
                {
                    Notify();
                    pendingScroll = true;
                }
            }
        }
        else if (pendingScroll && canvas.TryGetBounds(Scroll, out _))
        {
            pendingScroll = scrollGone = false;
            canvas.SetScroll(Scroll, offset);
        }
        else if (!Ui.Exists(canvas, Scroll)) scrollGone = true;
        else if (!pendingScroll && canvas.TryGetBounds(Scroll, out _) && canvas.TryGetScroll(Scroll, out var scroll))
        {
            // A list that left the tree (no matches, a hidden tab) starts over at the top: back to its place.
            if (scrollGone && scroll.Offset != offset) canvas.SetScroll(Scroll, offset);
            else if (scroll.Offset != offset)
            {
                offset = scroll.Offset;
                if ((int)(offset / RowHeight) != firstShown) Notify();
            }
            scrollGone = false;
        }
        if (dragged is null) return;
        var drag = canvas.Drag;
        if (!drag.Active) return;
        if (canvas.TryGetBounds(Root, out var root))
        {
            ghost = (drag.X - root.X + 14, drag.Y - root.Y - RowHeight / 2);
            if (canvas.TryGetBounds(Ghost, out _))
                canvas.SetGeometry(Ghost, new WidgetRect { X = ghost.X, Y = ghost.Y, Width = -1, Height = RowHeight });
        }
        var next = (-1, TreeDropPosition.Inside);
        int row = RowOf(drag.Target);
        if (row >= 0 && canvas.TryGetBounds(drag.Target, out var bounds))
        {
            var position = Position(visible[row], bounds, drag.Y);
            if (Allowed(dragged, visible[row], position)) next = (row, position);
        }
        if (next != landing)
        {
            landing = next;
            Notify();
        }
    }
    private bool pendingScroll, scrollGone = true;

    private TreeDropPosition Position(TreeNode node, WidgetRect bounds, float y)
    {
        float at = (y - bounds.Y) / Math.Max(1, bounds.Height);
        if (!node.AcceptsChildren) return at < .5f ? TreeDropPosition.Before : TreeDropPosition.After;
        return at < .25f ? TreeDropPosition.Before : at > .75f ? TreeDropPosition.After : TreeDropPosition.Inside;
    }

    private (TreeNode? Parent, int Index) Destination(TreeNode target, TreeDropPosition position)
    {
        if (position == TreeDropPosition.Inside) return (target, target.children.Count);
        var siblings = target.Parent?.children ?? roots;
        int index = siblings.IndexOf(target);
        // Below an expanded parent the drop goes to the top of its children, where the mark shows it.
        if (position == TreeDropPosition.After && target.Expanded && target.children.Count > 0) return (target, 0);
        return (target.Parent, position == TreeDropPosition.Before ? index : index + 1);
    }

    private bool Allowed(TreeNode node, TreeNode target, TreeDropPosition position)
    {
        if (node == target || node.IsAncestorOf(target)) return false;
        var (parent, index) = Destination(target, position);
        if (parent is not null && !parent.AcceptsChildren) return false;
        return CanMove?.Invoke(node, parent, index) ?? true;
    }

    private int RowOf(ulong id) =>
        id >= Row(0) && id < Row(0) + (ulong)visible.Count ? (int)(id - Row(0)) : -1;

    // The row a point lies on, whichever of its parts is in front there.
    private int RowAt(ulong id)
    {
        if (id < first + k_Parts || id >= first + k_Range) return RowOf(id);
        int index = (int)((id - first - k_Parts) / k_PartsPerRow);
        return index < visible.Count ? index : -1;
    }

    private int RowOfPart(ulong id, int part)
    {
        if (id < first + k_Parts || id >= first + k_Range) return -1;
        ulong offsetInParts = id - first - k_Parts;
        int index = (int)(offsetInParts / k_PartsPerRow);
        return (int)(offsetInParts % k_PartsPerRow) == part && index < visible.Count ? index : -1;
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        // Disabling ends a drag, which still has to be cleared up.
        if (!enabled && e.Type is not (EventType.DragEnd or EventType.DragCancel)) return false;
        int row = RowOf(e.Id), arrow = RowOfPart(e.Id, 2);
        switch (e.Type)
        {
            case EventType.Scroll when e.Id == Scroll:
                offset = e.Value;
                if ((int)(offset / RowHeight) != firstShown) Notify();
                return true;
            case EventType.Click when arrow >= 0:
                SetExpanded(visible[arrow], !visible[arrow].Expanded);
                return true;
            case EventType.Click when row >= 0:
            {
                var node = visible[row];
                double now = clock.Elapsed.TotalSeconds;
                bool twice = lastClick.Row == row && now - lastClick.Time < .4;
                lastClick = twice ? (-1, 0) : (row, now);
                if (twice)
                {
                    if (node.children.Count > 0) SetExpanded(node, !node.Expanded);
                    NodeActivated?.Invoke(node.Key);
                    return true;
                }
                if (MultiSelect && selected.Contains(node.Key))
                {
                    Deselect(k => k == node.Key);
                    SetSelected(selected.LastOrDefault());
                }
                else
                {
                    if (!MultiSelect) selected.Clear();
                    selected.Add(node.Key);
                    SetSelected(node.Key);
                }
                Notify();
                return true;
            }
            case EventType.ContextMenu when RowAt(e.Id) >= 0:
            {
                var node = visible[RowAt(e.Id)];
                if (!selected.Contains(node.Key)) Select(node.Key);
                NodeContextMenu?.Invoke(node.Key, e.X, e.Y);
                return true;
            }
            case EventType.DragStart when row >= 0:
                dragged = visible[row];
                landing = (-1, TreeDropPosition.Inside);
                if (canvas.TryGetBounds(Root, out var root)) ghost = (e.X - root.X + 14, e.Y - root.Y - RowHeight / 2);
                Notify();
                return true;
            case EventType.Drop when row >= 0 && dragged is not null:
            {
                var target = visible[row];
                var position = canvas.TryGetBounds(e.Id, out var bounds) ? Position(target, bounds, e.Y) : TreeDropPosition.Inside;
                var node = dragged;
                if (Allowed(node, target, position))
                {
                    var (parent, index) = Destination(target, position);
                    if (position == TreeDropPosition.Inside) target.Expanded = true;
                    Move(node.Key, parent?.Key, index);
                    var siblings = parent?.children ?? roots;
                    NodeMoved?.Invoke(node.Key, parent?.Key, siblings.IndexOf(node));
                }
                return true;
            }
            case EventType.DragEnd or EventType.DragCancel when dragged is not null:
                dragged = null;
                landing = (-1, TreeDropPosition.Inside);
                Notify();
                return true;
            default:
                return e.Id >= first && e.Id < first + k_Range;
        }
    }

    private static uint Fade(uint color, uint alpha) => color & 0xffffff00 | alpha;

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        GuideColor = p.Line;
        Notify();
    }
}

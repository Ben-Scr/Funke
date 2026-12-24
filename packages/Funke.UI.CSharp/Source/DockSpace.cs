using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;

namespace Funke.UI.Widgets;

/// <summary>Where a dragged tab lands on a panel group: joined as a tab, or split off to one side.</summary>
public enum DockSide { Center, Left, Right, Top, Bottom }

/// <summary>A panel of a DockSpace. Its look and what users may do with it can change at any time.</summary>
public sealed class DockPanel
{
    private readonly DockSpace owner;
    private string title, icon = "", tooltip = "";
    private uint iconColor;
    private bool closable, floatable = true, movable = true;

    internal DockPanel(DockSpace owner, string key, string title, DockSpace.PanelBuilder build)
    {
        this.owner = owner;
        Key = key;
        this.title = title;
        Build = build;
    }

    public string Key { get; }
    internal DockSpace.PanelBuilder Build { get; }
    public string Title { get => title; set => Set(ref title, value ?? ""); }
    /// <summary>Text drawn left of the title, such as an emoji or a symbol; empty draws none.</summary>
    public string Icon { get => icon; set => Set(ref icon, value ?? ""); }
    /// <summary>Zero draws the icon in the tab's text color.</summary>
    public uint IconColor { get => iconColor; set => Set(ref iconColor, value); }
    /// <summary>Shown when the pointer rests on the tab.</summary>
    public string Tooltip { get => tooltip; set => Set(ref tooltip, value ?? ""); }
    /// <summary>The tab has a close button.</summary>
    public bool Closable { get => closable; set => Set(ref closable, value); }
    /// <summary>The panel may become a floating window.</summary>
    public bool Floatable { get => floatable; set => Set(ref floatable, value); }
    /// <summary>The tab can be dragged to another place; false pins the panel where it is.</summary>
    public bool Movable { get => movable; set => Set(ref movable, value); }

    private void Set<T>(ref T field, T value)
    {
        if (EqualityComparer<T>.Default.Equals(field, value)) return;
        field = value;
        owner.Notify();
    }
}

/// <summary>
/// Dockable panels like an IDE's: panels sit as tabs in groups, groups share the space in resizable splits, and a tab
/// dragged onto a group's cross of drop targets joins it or splits it off to a side; dropped on the dock's outer
/// targets it takes a whole edge, on a tab it is inserted there, and anywhere else it floats as a window. A preview
/// shows the space a drop takes. Build it inside a WidgetView's Build, pass every event to HandleEvent, call Update
/// every frame and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 65535</c>.
/// </summary>
public sealed class DockSpace
{
    /// <summary>Adds a panel's widgets under <paramref name="content"/>, the panel's content area.</summary>
    public delegate void PanelBuilder(WidgetTree tree, ulong content);

    private abstract class Area { public int Number; }
    private sealed class Group : Area
    {
        public readonly List<string> Tabs = [];
        public int Active;
        // Tabs that do not fit the tab bar; the bar's overflow menu lists them.
        public HashSet<string> Hidden = [];
        public TabFit Fit;
    }
    // How a tab strip deals with too little room. The unchosen tabs first lose their close buttons (Compact), then share the
    // room with shortened titles (Squeezed), then show only their icons. Tabs that still do not fit go behind the overflow
    // button. The chosen tab keeps its own width at 0, has a fixed one above 0, and below 0 takes the room the others leave.
    // The C++ kit's DockSpace follows the same rules (KitInternal.hpp).
    private record struct TabFit(bool Compact, bool Squeezed, bool IconsOnly, float Chosen)
    {
        // Whether the tabs use up the strip, so the space after them must not take a share.
        public readonly bool Fills => Squeezed || Chosen < 0;
    }
    // Width has the close button in it, Close is what dropping that button saves. Icon is the width without a title, 0 for
    // tabs without an icon.
    private record struct TabSize(float Width, float Close, float Icon);
    private sealed class Branch : Area
    {
        public bool Horizontal;
        public readonly List<Area> Children = [];
        public readonly List<float> Weights = [];
    }
    private sealed class Window(Group group, float x, float y, float width, float height)
    {
        public readonly Group Group = group;
        public float X = x, Y = y, Width = width, Height = height;
    }
    private enum ZoneKind { Side, Tab, Bar, Outer, Float }
    private readonly record struct Zone(ZoneKind Kind, Group? Group, DockSide Side, int Tab);
    // Where a closed panel was, to open it there again.
    // Beside lists every panel of the area next to it, and Share is its own part of that split.
    private sealed record Place(string? Neighbor, DockSide Side, int Index, Window? Floating, List<string>? Beside = null, float Share = .5f);

    [Flags]
    private enum Edge { None = 0, Left = 1, Right = 2, Top = 4, Bottom = 8 }

    private const string k_Reserved = "[]|(),:;";
    private readonly ulong first;
    private ulong next;
    private readonly Dictionary<string, ulong> keys = [];
    private readonly Dictionary<string, DockPanel> panels = [];
    private readonly List<Window> windows = [];
    private readonly Dictionary<string, Place> closedPlaces = [];
    private Area? root;
    private Group? focus;
    private string? dragging;
    private float dragWidth = 420, dragHeight = 300;
    private (float X, float Y) lastDrag;
    private (float Width, float Height) areaSize = (1920, 1080);
    private ulong hover;
    // What the hovered target does, kept from when the drag entered it: Build refills the target table.
    private Zone hovered;
    // The group under the pointer during a drag: only it shows its cross of targets.
    private Group? pointed;
    // A dragged floatable panel tears off at once into this window, which follows the pointer; `torn` is where
    // the pointer holds it and `origin` where the panel was, to put it back when the drag is cancelled.
    private Window? torn;
    private (float X, float Y) tornGrab;
    private Place? origin;
    private int loads;
    // Each group's body in dock-area units from the last frame, for the targets and previews drawn above everything.
    private readonly Dictionary<Group, WidgetRect> bodies = [];

    // What each built widget does, refreshed by Build.
    private readonly Dictionary<ulong, (Group Group, int Tab)> tabs = [];
    private readonly Dictionary<ulong, string> closers = [];
    // The title and icon texts of the last build, whose styles decide how wide tabs want to be.
    private int titleAt = -1, iconAt = -1;
    private (float Size, ulong Font) titleText, iconText;
    private readonly Dictionary<string, TabSize> tabSizes = [];
    private readonly List<TabSize> sizes = [];
    private readonly HashSet<string> nextHidden = [];
    private readonly Dictionary<ulong, Window> windowClosers = [], movers = [], frames = [];
    private readonly Dictionary<ulong, Group> overflows = [];
    private readonly Dictionary<ulong, Zone> zones = [];
    private readonly Dictionary<ulong, Branch> splits = [];
    private readonly Dictionary<ulong, (Window Window, Edge Edges)> grips = [];
    private readonly List<(Group Group, Window? Window)> built = [];
    private ulong area, floatDrop;
    private Window? moving, resizing;
    private Edge resizeEdges;
    private float grabX, grabY;
    private WidgetRect grabRect;

    public DockSpace(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 65536) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = next = firstId;
        UiStrings.Track(this, static d => ((DockSpace)d).Changed?.Invoke());
    }

    /// <summary>Restyles the dock's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.
    /// Panel content is the panels' own and is not touched.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;

    /// <summary>The layout changed (a tab moved, a panel opened, closed or floated, a drop preview moved): rebuild the tree.</summary>
    public event Action? Changed;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The layout is frozen as with Locked and LockSizes, and panels cannot be closed. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>A panel was closed with its close button or Close; it is out of the layout.</summary>
    public event Action<string>? PanelClosed;
    /// <summary>The panel the user works in changed: a tab was chosen, dropped or opened.</summary>
    public event Action<string>? ActivePanelChanged;

    // Sizes in canvas units.
    public float TabHeight { get; set; } = 42;
    public float FontSize { get; set; } = 19;
    public float TabRadius { get; set; } = 7;
    public float GroupRadius { get; set; } = 10;
    public float WindowRadius { get; set; } = 12;
    public float ZoneSize { get; set; } = 46;
    /// <summary>Titles longer than this end in an ellipsis.</summary>
    public float MaxTitleWidth { get; set; } = 220;
    public float MinWindowWidth { get; set; } = 220;
    public float MinWindowHeight { get; set; } = 140;
    /// <summary>The share of the dock a panel dropped on an outer target takes.</summary>
    public float OuterShare { get; set; } = .28f;

    // Colors, 0xRRGGBBAA.
    public uint PanelColor { get; set; } = 0x1a2232ff;
    public uint TabBarColor { get; set; } = 0x131a26ff;
    public uint ActiveTabColor { get; set; } = 0x1a2232ff;
    public uint TabColor { get; set; } = 0x00000001;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint GroupBorder { get; set; } = 0xffffff10;
    public uint WindowBorder { get; set; } = 0x3a4a66ff;
    public uint WindowShadow { get; set; } = 0x000000a0;
    public uint DropZoneColor { get; set; } = 0x202c40f2;
    public uint PreviewColor { get; set; } = 0x45c8ae2e;

    /// <summary>Tabs may be dropped outside the groups to float as windows.</summary>
    public bool AllowFloating { get; set; } = true;
    /// <summary>Tabs may split groups and take the dock's edges; false only lets them join groups.</summary>
    public bool AllowSplitting { get; set; } = true;
    /// <summary>Floating windows can be resized at their edges and corners.</summary>
    public bool ResizableWindows { get; set; } = true;
    /// <summary>The arrangement is fixed: no tab can be dragged and floating windows stay where they are. Panels can
    /// still be chosen and closed; LockSizes also fixes their sizes.</summary>
    public bool Locked { get; set; }
    /// <summary>The sizes are fixed: dividers between docked panels and the edges of floating windows take no drags.
    /// With Locked the whole layout is frozen.</summary>
    public bool LockSizes { get; set; }
    /// <summary>The drag group of tabs and drop targets; change it if other draggables in the canvas use this one.</summary>
    public uint DragGroup { get; set; } = 0xD0C0;

    public IEnumerable<DockPanel> Panels => panels.Values;
    public DockPanel GetPanel(string key) => panels.TryGetValue(key, out var panel) ? panel : throw new ArgumentException($"No panel '{key}'.", nameof(key));
    public bool IsOpen(string key) => Locate(key) is not null;
    public bool IsFloating(string key) => windows.Any(w => w.Group.Tabs.Contains(key));
    /// <summary>The shown panel of the group the user last worked in; null when nothing is open.</summary>
    public string? ActivePanel => focus is { Tabs.Count: > 0 } group && Alive(group) ? group.Tabs[group.Active] : FirstOpen();
    /// <summary>The panel whose tab is being dragged, or null.</summary>
    public string? DraggedPanel => dragging;

    public DockPanel AddPanel(string key, string title, PanelBuilder build, bool closable = false)
    {
        ArgumentNullException.ThrowIfNull(build);
        if (string.IsNullOrEmpty(key) || key.IndexOfAny(k_Reserved.ToCharArray()) >= 0)
            throw new ArgumentException($"Panel keys must be non-empty without any of {k_Reserved}.", nameof(key));
        var panel = new DockPanel(this, key, title ?? "", build) { Closable = closable };
        if (!panels.TryAdd(key, panel)) throw new ArgumentException($"A panel '{key}' already exists.", nameof(key));
        return panel;
    }

    public void SetTitle(string key, string title) => GetPanel(key).Title = title;

    /// <summary>Puts a panel into the layout: next to <paramref name="target"/>'s group, or with no target into the
    /// main area (its first group for Center, a whole edge otherwise).</summary>
    public void Dock(string key, string? target = null, DockSide side = DockSide.Center)
    {
        Require(key);
        Group? group = target is null ? null : Locate(target);
        if (target is not null && group is null) throw new ArgumentException($"Panel '{target}' is not open.", nameof(target));
        if (target == key) return;
        Remove(key);
        if (group is not null) Insert(key, group, side);
        else if (root is null) root = NewGroup(key);
        else
        {
            if (side == DockSide.Center) Join(key, FirstGroup(root), int.MaxValue);
            else root = Wrap(root, NewGroup(key), side, OuterShare);
        }
        Focus(key);
    }

    /// <summary>Opens a panel as a floating window at (x, y) in canvas units of the dock area.</summary>
    public void Float(string key, float x, float y, float width = 420, float height = 300)
    {
        Require(key);
        Remove(key);
        windows.Add(new Window(NewGroup(key), x, y, Math.Max(MinWindowWidth, width), Math.Max(MinWindowHeight, height)));
        Focus(key);
    }

    /// <summary>Shows a panel: chooses its tab and brings its window to the front; a closed panel opens where it was.</summary>
    public void Open(string key)
    {
        Require(key);
        if (IsOpen(key)) { Focus(key); return; }
        closedPlaces.Remove(key, out var place);
        Restore(key, place);
    }

    private void Restore(string key, Place? place)
    {
        if (place?.Floating is { } window) Float(key, window.X, window.Y, window.Width, window.Height);
        else if (place is not null && RestoreBeside(key, place)) return;
        else if (place?.Neighbor is { } neighbor && Locate(neighbor) is { } group)
        {
            if (place.Side == DockSide.Center) { Join(key, group, place.Index); Focus(key); }
            else Dock(key, neighbor, place.Side);
        }
        else Dock(key);
    }

    // Puts a panel back beside the same area with its old share, while that area still exists.
    private bool RestoreBeside(string key, Place place)
    {
        if (root is null || place.Beside is null || FindArea(root, place.Beside) is not { } target) return false;
        bool horizontal = place.Side is DockSide.Left or DockSide.Right, after = place.Side is DockSide.Right or DockSide.Bottom;
        if (root is Branch branch && Parent(branch, target) is { } parent && parent.Horizontal == horizontal)
        {
            int index = parent.Children.IndexOf(target) + (after ? 1 : 0);
            float others = parent.Weights.Sum();
            parent.Children.Insert(index, NewGroup(key));
            parent.Weights.Insert(index, others * place.Share / (1 - place.Share));
        }
        else root = Replace(root, target, inner => Wrap(inner, NewGroup(key), place.Side, place.Share));
        Focus(key);
        return true;
    }

    private static List<string> SortedTabs(Area node)
    {
        var tabs = new List<string>();
        void Collect(Area area)
        {
            if (area is Group group) tabs.AddRange(group.Tabs);
            else foreach (var child in ((Branch)area).Children) Collect(child);
        }
        Collect(node);
        tabs.Sort(StringComparer.Ordinal);
        return tabs;
    }

    // The area that holds exactly these panels.
    private static Area? FindArea(Area node, List<string> tabs)
    {
        if (SortedTabs(node).SequenceEqual(tabs)) return node;
        if (node is Branch branch)
            foreach (var child in branch.Children)
                if (FindArea(child, tabs) is { } found) return found;
        return null;
    }

    /// <summary>Chooses a panel's tab, focuses its group and brings its window to the front.</summary>
    public void Activate(string key)
    {
        if (!IsOpen(key)) throw new ArgumentException($"Panel '{key}' is not open.", nameof(key));
        Focus(key);
    }

    public void Close(string key)
    {
        if (Locate(key) is not { } group) return;
        closedPlaces[key] = Where(key, group);
        Remove(key);
        Notify();
        PanelClosed?.Invoke(key);
    }

    /// <summary>Adds the dock under <paramref name="parent"/>, filling it.</summary>
    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        titleText = iconText = (FontSize, 0);
        titleAt = iconAt = -1;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        if (titleAt >= 0) titleText = (tree.Nodes[titleAt].FontSize, tree.Nodes[titleAt].Font);
        if (iconAt >= 0) iconText = (tree.Nodes[iconAt].FontSize, tree.Nodes[iconAt].Font);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        tabs.Clear(); closers.Clear(); windowClosers.Clear(); movers.Clear(); frames.Clear(); overflows.Clear();
        zones.Clear(); splits.Clear(); grips.Clear(); built.Clear();
        // Keys follow the layout's shape, so they stay few however often panels move.
        int number = 0;
        if (root is not null) Renumber(root, ref number);
        foreach (var window in windows) window.Group.Number = ++number;

        area = Key("root");
        floatDrop = Key("drop");
        bool floating = CanFloat(dragging);
        tree.Add(new(area, Kind.Stack, parent)).Part("dockSpace");
        // While a tab is dragged, a layer behind the groups takes drops that float the panel. It has no children:
        // its transparent accent, which turns off the default hover tint, would pass down to them.
        if (floating)
        {
            zones[floatDrop] = new Zone(ZoneKind.Float, null, DockSide.Center, 0);
            tree.Add(new(floatDrop, Kind.Box, area) { Options = Options.DropTarget, DragGroup = DragGroup, Accent = Quiet });
        }
        if (root is not null) BuildArea(tree, root, area, 1);
        for (int i = 0; i < windows.Count; ++i) BuildWindow(tree, windows[i], i);
        if (dragging is not null && Movable(dragging)) BuildOverlay(tree);
    }

    // The drop targets and the preview of a drop, above every window, including the one being dragged.
    private void BuildOverlay(WidgetTree tree)
    {
        ulong overlay = Key("overlay");
        tree.Add(new(overlay, Kind.Stack, area) { ZIndex = 2000 });
        if (hover != 0 && Space(hovered) is { } space)
            tree.Add(new(Key("overlay/preview"), Kind.Box, overlay)
            {
                X = space.X, Y = space.Y, Width = space.Width, Height = space.Height, Background = PreviewColor,
                BorderWidth = 2, BorderColor = AccentColor, Radius = GroupRadius, Options = Options.Animated
            }).Part("dockSpace.dropPreview");
        // Only the group under the pointer shows its cross, and dropping a group's only tab back onto it changes
        // nothing, so that group shows none.
        if (pointed is { } group && bodies.TryGetValue(pointed, out var body) && !(group.Tabs.Count == 1 && group.Tabs[0] == dragging))
        {
            bool floating = windows.Any(w => w.Group == group);
            float step = ZoneSize + 6, x = body.X + (body.Width - ZoneSize) * .5f, y = body.Y + (body.Height - ZoneSize) * .5f;
            foreach (var side in (ReadOnlySpan<DockSide>)[DockSide.Center, DockSide.Left, DockSide.Right, DockSide.Top, DockSide.Bottom])
            {
                if (side != DockSide.Center && (floating || !AllowSplitting)) break;
                var shape = new Widget(0, Kind.Box)
                {
                    X = x + side switch { DockSide.Left => -step, DockSide.Right => step, _ => 0 },
                    Y = y + side switch { DockSide.Top => -step, DockSide.Bottom => step, _ => 0 }
                };
                string name = UiStrings.Format(side switch
                {
                    DockSide.Left => "dockSpace.dockLeft", DockSide.Right => "dockSpace.dockRight", DockSide.Top => "dockSpace.dockTop",
                    DockSide.Bottom => "dockSpace.dockBottom", _ => "dockSpace.addTo"
                }, Names(group));
                AddZone(tree, Key($"g{group.Number}/zone{(int)side}"), overlay, side, shape, name, group);
            }
        }
        if (root is null || !AllowSplitting) return;
        // The outer targets dock to a whole edge of the dock.
        foreach (var side in (ReadOnlySpan<DockSide>)[DockSide.Left, DockSide.Right, DockSide.Top, DockSide.Bottom])
        {
            const float margin = 14;
            var shape = new Widget(0, Kind.Box)
            {
                AlignX = side switch { DockSide.Left => 0, DockSide.Right => 1, _ => .5f },
                AlignY = side switch { DockSide.Top => 0, DockSide.Bottom => 1, _ => .5f },
                X = side switch { DockSide.Left => margin, DockSide.Right => -margin, _ => 0 },
                Y = side switch { DockSide.Top => margin, DockSide.Bottom => -margin, _ => 0 }
            };
            AddZone(tree, Key($"outer/{side}"), overlay, side, shape, UiStrings.Get(side switch
            {
                DockSide.Left => "dockSpace.edgeLeft", DockSide.Right => "dockSpace.edgeRight", DockSide.Top => "dockSpace.edgeTop", _ => "dockSpace.edgeBottom"
            }));
        }
    }

    // The part of the dock a drop on this target takes, in dock-area units; null for floating, where the window shows it.
    private WidgetRect? Space(Zone zone)
    {
        WidgetRect r;
        float share;
        DockSide side;
        if (zone.Kind == ZoneKind.Outer) { r = new WidgetRect { Width = areaSize.Width, Height = areaSize.Height }; share = OuterShare; side = zone.Side; }
        else if (zone.Group is not null && bodies.TryGetValue(zone.Group, out r)) { share = .5f; side = zone.Kind == ZoneKind.Side ? zone.Side : DockSide.Center; }
        else return null;
        return side switch
        {
            DockSide.Left => r with { Width = r.Width * share },
            DockSide.Right => r with { X = r.X + r.Width * (1 - share), Width = r.Width * share },
            DockSide.Top => r with { Height = r.Height * share },
            DockSide.Bottom => r with { Y = r.Y + r.Height * (1 - share), Height = r.Height * share },
            _ => r,
        };
    }

    /// <summary>Call every frame: it moves the floating preview with the pointer, fits the tabs to their bars and keeps
    /// floating windows inside the dock area.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (area == 0 || !canvas.TryGetBounds(area, out var bounds)) return;
        areaSize = (bounds.Width, bounds.Height);
        bool changed = false;
        bodies.Clear();
        foreach (var (group, _) in built)
            if (canvas.TryGetBounds(Key($"g{group.Number}/body"), out var body))
                bodies[group] = body with { X = body.X - bounds.X, Y = body.Y - bounds.Y };
        if (dragging is not null)
        {
            var drag = canvas.Drag;
            lastDrag = (drag.X - bounds.X, drag.Y - bounds.Y);
            // The torn-off window follows the pointer, held where its tab was grabbed.
            if (torn is not null)
            {
                torn.X = lastDrag.X - tornGrab.X;
                torn.Y = lastDrag.Y - tornGrab.Y;
                Move(canvas, torn);
            }
            // Windows are built last and lie in front, so the last group under the pointer wins; the dragged window
            // itself does not count.
            Group? under = null;
            for (int i = built.Count - 1; i >= 0 && under is null; --i)
                if (built[i].Group != torn?.Group && bodies.TryGetValue(built[i].Group, out var body) && body.Contains(lastDrag.X, lastDrag.Y))
                    under = built[i].Group;
            if (under != pointed) { pointed = under; changed = true; }
        }
        foreach (var (group, window) in built) changed |= FitTabs(canvas, group, window);
        foreach (var window in windows)
        {
            // Keep the title bar reachable when the dock shrinks.
            float x = Math.Clamp(window.X, Math.Min(0, 80 - window.Width), Math.Max(0, bounds.Width - 80));
            float y = Math.Clamp(window.Y, 0, Math.Max(0, bounds.Height - TabHeight));
            if (x == window.X && y == window.Y) continue;
            window.X = x;
            window.Y = y;
            Move(canvas, window);
        }
        if (changed) Notify();
    }

    /// <summary>Handles the dock's own events. Returns true when the event belonged to the dock.</summary>
    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        // Disabling ends a drag, which still has to be cleared up.
        if (!enabled && e.Type is not (EventType.DragEnd or EventType.DragCancel or EventType.PointerUp)) return false;
        switch (e.Type)
        {
            case EventType.Click when tabs.TryGetValue(e.Id, out var tab):
                Focus(tab.Group.Tabs[tab.Tab]);
                return true;
            case EventType.Click when closers.TryGetValue(e.Id, out var closing):
                Close(closing);
                return true;
            case EventType.Click when windowClosers.TryGetValue(e.Id, out var closed):
                foreach (var key in closed.Group.Tabs.Where(k => panels[k].Closable).ToList()) Close(key);
                return true;
            case EventType.Click when overflows.TryGetValue(e.Id, out var listed):
                if (canvas.TryGetBounds(e.Id, out var button))
                    canvas.OpenMenu(e.Id, button.X, button.Y + button.Height, listed.Tabs.Select(Label).ToList(), listed.Active);
                return true;
            case EventType.Select when overflows.TryGetValue(e.Id, out var chosen):
                if (e.Value >= 0 && e.Value < chosen.Tabs.Count) Focus(chosen.Tabs[(int)e.Value]);
                return true;
            case EventType.DragStart when tabs.TryGetValue(e.Id, out var start):
            {
                dragging = start.Group.Tabs[start.Tab];
                hover = 0;
                pointed = null;
                // A floated panel keeps the size it had.
                var window = windows.Find(w => w.Group == start.Group);
                if (window is not null) (dragWidth, dragHeight) = (window.Width, window.Height);
                else if (canvas.TryGetBounds(Key($"g{start.Group.Number}"), out var frame)) (dragWidth, dragHeight) = (frame.Width, frame.Height);
                if (CanFloat(dragging)) TearOff(canvas, e.Id, start.Group, window);
                Notify();
                return true;
            }
            case EventType.DragEnter when zones.TryGetValue(e.Id, out var entered):
                if (hover != e.Id) { hover = e.Id; hovered = entered; Notify(); }
                return true;
            case EventType.DragLeave when zones.ContainsKey(e.Id) || e.Id == hover:
                if (hover == e.Id) { hover = 0; Notify(); }
                return true;
            case EventType.Drop when dragging is not null && zones.TryGetValue(e.Id, out var zone):
                Drop(canvas, zone, e);
                return true;
            case EventType.DragEnd or EventType.DragCancel when dragging is not null || tabs.ContainsKey(e.Id):
                if (dragging is null) return true;
                // A cancelled drag (Escape, or a release outside the dock) puts a torn-off panel back where it was.
                if (torn is not null && e.Type == EventType.DragCancel)
                {
                    string key = dragging;
                    var place = origin;
                    windows.Remove(torn);
                    torn = null;
                    dragging = null;
                    Restore(key, place);
                }
                dragging = null;
                torn = null;
                hover = 0;
                Notify();
                return true;
            case EventType.Change when splits.TryGetValue(e.Id, out var branch):
                // Keep the dragged sizes as weights, so rebuilds lay out the same.
                var shares = canvas.GetSplitShares(e.Id);
                if (shares.Length == branch.Weights.Count)
                    for (int i = 0; i < shares.Length; ++i) branch.Weights[i] = shares[i];
                return true;
            case EventType.PointerDown when movers.TryGetValue(e.Id, out var held):
                // A locked layout keeps floating windows in place; the press still brings the window forward.
                Raise(held);
                if (Locked || readOnly) return true;
                moving = held;
                grabX = e.X - held.X;
                grabY = e.Y - held.Y;
                return true;
            case EventType.PointerDown when grips.TryGetValue(e.Id, out var grip):
                resizing = grip.Window;
                resizeEdges = grip.Edges;
                grabX = e.X;
                grabY = e.Y;
                grabRect = new WidgetRect { X = grip.Window.X, Y = grip.Window.Y, Width = grip.Window.Width, Height = grip.Window.Height };
                Raise(grip.Window);
                return true;
            case EventType.PointerDown when frames.TryGetValue(e.Id, out var pressed):
                Raise(pressed);
                return true;
            case EventType.PointerMove when moving is not null && movers.ContainsKey(e.Id):
                moving.X = e.X - grabX;
                moving.Y = e.Y - grabY;
                Move(canvas, moving);
                return true;
            case EventType.PointerMove when resizing is not null && grips.ContainsKey(e.Id):
                Resize(resizing, e.X - grabX, e.Y - grabY);
                Move(canvas, resizing);
                return true;
            case EventType.PointerUp when movers.ContainsKey(e.Id) || grips.ContainsKey(e.Id):
                moving = resizing = null;
                return true;
            default:
                return tabs.ContainsKey(e.Id) || closers.ContainsKey(e.Id) || splits.ContainsKey(e.Id) || movers.ContainsKey(e.Id)
                    || grips.ContainsKey(e.Id) || zones.ContainsKey(e.Id) || frames.ContainsKey(e.Id) || overflows.ContainsKey(e.Id)
                    || windowClosers.ContainsKey(e.Id);
        }
    }

    /// <summary>The layout as text: splits with their sizes, tab groups with their active tab, and floating windows
    /// from back to front.</summary>
    public string SaveLayout()
    {
        var text = new StringBuilder();
        if (root is not null) Write(text, root);
        foreach (var window in windows)
        {
            text.Append(";F(").Append(Number(window.X)).Append(',').Append(Number(window.Y)).Append(',')
                .Append(Number(window.Width)).Append(',').Append(Number(window.Height)).Append(')');
            Write(text, window.Group);
        }
        return text.ToString();
    }

    /// <summary>Restores a SaveLayout string. Unknown panels are dropped; returns false and keeps the current layout when
    /// the text is malformed.</summary>
    public bool LoadLayout(string layout)
    {
        ArgumentNullException.ThrowIfNull(layout);
        int at = 0;
        Area? nextRoot = null;
        var nextWindows = new List<Window>();
        try
        {
            if (at < layout.Length && layout[at] != ';') nextRoot = Read(layout, ref at);
            while (at < layout.Length)
            {
                Expect(layout, ref at, ";F(");
                float x = ReadNumber(layout, ref at); Expect(layout, ref at, ",");
                float y = ReadNumber(layout, ref at); Expect(layout, ref at, ",");
                float width = ReadNumber(layout, ref at); Expect(layout, ref at, ",");
                float height = ReadNumber(layout, ref at); Expect(layout, ref at, ")");
                if (Read(layout, ref at) is not Group group) return false;
                nextWindows.Add(new Window(group, x, y, Math.Max(MinWindowWidth, width), Math.Max(MinWindowHeight, height)));
            }
        }
        catch (FormatException) { return false; }
        // A panel listed twice keeps its first place.
        var seen = new HashSet<string>();
        root = Prune(nextRoot, seen);
        windows.Clear();
        foreach (var window in nextWindows)
            if (Prune(window.Group, seen) is Group group) windows.Add(new Window(group, window.X, window.Y, window.Width, window.Height));
        foreach (var key in seen) closedPlaces.Remove(key);
        dragging = null;
        torn = moving = resizing = null;
        pointed = null;
        hover = 0;
        focus = null;
        ++loads;
        Notify();
        return true;
    }

    internal void Notify() => Changed?.Invoke();

    // ---- building ----

    private ulong Key(string name)
    {
        if (keys.TryGetValue(name, out var id)) return id;
        if (next - first >= 65536) throw new InvalidOperationException("The dock ran out of its 65536 widget keys.");
        return keys[name] = next++;
    }

    private static void Renumber(Area node, ref int number)
    {
        node.Number = ++number;
        if (node is Branch branch) foreach (var child in branch.Children) Renumber(child, ref number);
    }

    private bool Movable(string? key) => !Locked && !readOnly && key is not null && panels[key].Movable;
    private bool CanFloat(string? key) => Movable(key) && AllowFloating && panels[key!].Floatable;

    private void BuildArea(WidgetTree tree, Area node, ulong parent, float weight)
    {
        if (node is Branch branch)
        {
            // A loaded layout gets splits of its own: the old ones keep sizes the user dragged.
            ulong id = Key(loads == 0 ? $"b{branch.Number}" : $"b{branch.Number}/{loads}");
            splits[id] = branch;
            tree.Add(new(id, Kind.Split, parent)
            {
                Options = (branch.Horizontal ? Options.Horizontal : Options.None) | (LockSizes || readOnly ? Options.ReadOnly : Options.None), Weight = weight, Gap = 6
            });
            for (int i = 0; i < branch.Children.Count; ++i) BuildArea(tree, branch.Children[i], id, Math.Max(branch.Weights[i], 1e-3f));
            return;
        }
        var group = (Group)node;
        ulong frame = Key($"g{group.Number}");
        tree.Add(new(frame, Kind.Column, parent)
        {
            Weight = weight, Background = PanelColor, Radius = GroupRadius, BorderWidth = 1,
            // Focus shows on the chosen tab's accent line; the frame keeps its quiet border.
            BorderColor = GroupBorder, Options = Options.ClipChildren
        }).Part("dockSpace.group");
        BuildGroup(tree, group, frame, null);
    }

    private void BuildGroup(WidgetTree tree, Group group, ulong frame, Window? window)
    {
        built.Add((group, window));
        group.Active = Math.Clamp(group.Active, 0, Math.Max(0, group.Tabs.Count - 1));
        group.Hidden.RemoveWhere(key => !group.Tabs.Contains(key) || group.Tabs[group.Active] == key);
        bool focused = group == focus;
        ulong bar = Key($"g{group.Number}/bar");
        // No vertical padding: the chosen tab sits on the bar's bottom edge, the others float in the middle.
        tree.Add(new(bar, Kind.Row, frame) { Height = TabHeight, Gap = TabGap, Background = TabBarColor, Options = Options.ClipChildren }).Part("dockSpace.tabBar");
        tree.Add(new(Key($"g{group.Number}/lead"), Kind.Spacer, bar) { Width = 2 });
        // The dragged window takes no drops: its own tab is under the pointer the whole time.
        bool joinable = dragging is not null && Movable(dragging) && group != torn?.Group;
        for (int i = 0; i < group.Tabs.Count; ++i)
        {
            if (group.Hidden.Contains(group.Tabs[i])) continue;
            var panel = panels[group.Tabs[i]];
            ulong tab = Key($"t:{panel.Key}");
            tabs[tab] = (group, i);
            bool active = i == group.Active, target = joinable && panel.Key != dragging;
            if (target) zones[tab] = new Zone(ZoneKind.Tab, group, DockSide.Center, i);
            var options = (Movable(panel.Key) ? Options.Draggable : Options.None) | (target ? Options.DropTarget : Options.None);
            var (tabWidth, tabMax) = tabSizes.TryGetValue(panel.Key, out var size) ? WidthOf(group.Fit, size, active) : (-1, 0);
            bool narrow = tabWidth >= 0, iconOnly = group.Fit.IconsOnly && !active && panel.Icon.Length > 0;
            tree.Add(new(tab, Kind.Button, bar)
            {
                // A transparent accent: hovered as a target the tab shows its own border, and dragged off it shows
                // the torn-off window instead of a ghost. Panels that cannot float keep the ghost.
                // The shown tab reaches down to the content and takes the panel's color, rounded only on top, so tab
                // and panel read as one sheet, as in browsers.
                Options = options, DragGroup = DragGroup, Accent = CanFloat(panel.Key) ? Quiet : Fade(AccentColor, 1), Width = tabWidth, MaxWidth = tabMax, Padding = 0, Radius = TabRadius,
                Height = active ? TabHeight - 5 : TabHeight - 10, AlignY = active ? 1 : .5f, RadiusBottomLeft = active ? -1 : 0, RadiusBottomRight = active ? -1 : 0,
                Background = active ? PanelColor : TabColor, BorderWidth = hover == tab ? 1.5f : -1, BorderColor = AccentColor
            }, "", panel.Title, (narrow || iconOnly) && panel.Tooltip.Length == 0 ? panel.Title : panel.Tooltip).Part(active ? "dockSpace.tab dockSpace.tab.active" : "dockSpace.tab");
            ulong line = Key($"t:{panel.Key}/row");
            tree.Add(new(line, Kind.Row, tab) { Width = narrow ? 0 : -1, Gap = TabSpacing });
            tree.Add(new(Key($"t:{panel.Key}/l"), Kind.Spacer, line) { Width = 7 });
            if (panel.Icon.Length > 0)
            {
                tree.Add(new(Key($"t:{panel.Key}/i"), Kind.Text, line)
                {
                    Width = -1, FontSize = FontSize, Foreground = panel.IconColor != 0 ? panel.IconColor : active ? TextColor : MutedTextColor
                }, panel.Icon).Part(active ? "dockSpace.tabIcon dockSpace.tabIcon.active" : "dockSpace.tabIcon");
                iconAt = tree.Count - 1;
            }
            if (!iconOnly)
            {
                tree.Add(new(Key($"t:{panel.Key}/t"), Kind.Text, line)
                {
                    Width = narrow ? 0 : -1, MaxWidth = MaxTitleWidth, FontSize = FontSize, Overflow = TextOverflow.Ellipsis,
                    Foreground = active ? TextColor : MutedTextColor
                }, panel.Title).Part(active ? "dockSpace.tabTitle dockSpace.tabTitle.active" : "dockSpace.tabTitle");
                titleAt = tree.Count - 1;
            }
            bool closer = panel.Closable && !readOnly && (active || !group.Fit.Compact);
            if (closer)
            {
                ulong close = Key($"x:{panel.Key}");
                closers[close] = panel.Key;
                // A button of its own, clear so it always shows the tab's current color: its panel appears only under
                // the pointer, brighter on hover and darker while pressed.
                tree.Add(new(close, Kind.Button, line)
                {
                    Width = CloseSize, Height = CloseSize, AlignY = .5f, Radius = 8, Padding = 0, Background = 0x00000001, BorderWidth = -1
                }, "", UiStrings.Format("dockSpace.closePanel", panel.Title)).Part("dockSpace.tabClose");
                tree.Add(new(Key($"x:{panel.Key}/i"), Kind.Path, close)
                {
                    Width = 12, Height = 12, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2,
                    BorderColor = active ? MutedTextColor : Fade(MutedTextColor, 0xaa), Options = Options.ExcludeSemantics
                }, "M0 0M12 12M2 2L10 10M10 2L2 10").Part("dockSpace.tabCloseGlyph");
            }
            tree.Add(new(Key($"t:{panel.Key}/r"), Kind.Spacer, line) { Width = closer ? 2 : 7 });
            // The chosen tab of the group in use carries an accent line.
            if (active && focused)
                tree.Add(new(Key($"t:{panel.Key}/a"), Kind.Box, tab) { Height = 2.5f, AlignY = 0, AlignX = .5f, WidthPercent = 70, Radius = 1.25f, Background = AccentColor })
                    .Part("dockSpace.tabAccent");
        }
        // The free part of the bar: it moves a window, or adds a dropped tab at the end.
        ulong fill = Key($"g{group.Number}/fill");
        if (window is not null) movers[fill] = window;
        if (joinable) zones[fill] = new Zone(ZoneKind.Bar, group, DockSide.Center, group.Tabs.Count);
        tree.Add(new(fill, Kind.Box, bar)
        {
            Options = (window is not null ? Options.PointerEvents : Options.None) | (joinable ? Options.DropTarget : Options.None),
            DragGroup = DragGroup, Accent = Quiet,
            // Shared room goes to the tabs; a sliver stays to grab the window or to drop at the end.
            Width = group.Fit.Fills ? FreeRoom(window) : 0
        });
        if (group.Hidden.Count > 0)
        {
            ulong more = Key($"g{group.Number}/more");
            overflows[more] = group;
            tree.Add(new(more, Kind.Button, bar)
            {
                Width = OverflowWidth(group.Tabs.Count), Height = TabHeight - 10, AlignY = .5f, Padding = 0, Radius = TabRadius,
                Background = Fade(MutedTextColor, 0x24), BorderWidth = -1, Foreground = TextColor
            }, "", UiStrings.Get("dockSpace.allTabs"), UiStrings.Get("dockSpace.allTabs")).Part("dockSpace.more");
            ulong line = Key($"g{group.Number}/more/row");
            tree.Add(new(line, Kind.Row, more) { Width = -1, AlignX = .5f, Gap = 4, Options = Options.ExcludeSemantics });
            tree.Add(new(Key($"g{group.Number}/more/n"), Kind.Text, line)
            {
                Width = -1, AlignY = .5f, FontSize = FontSize * .9f, Options = Options.ExcludeSemantics
            }, $"+{group.Hidden.Count}").Part("dockSpace.moreCount");
            tree.Add(new(Key($"g{group.Number}/more/i"), Kind.Path, line)
            {
                Width = FontSize * .75f, Height = FontSize * .75f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = TextColor,
                Options = Options.ExcludeSemantics
            }, "M0 0M24 24M5 9L12 16L19 9").Part("dockSpace.moreGlyph");
            tree.Add(new(Key($"g{group.Number}/more/end"), Kind.Spacer, bar) { Width = OverflowEnd });
        }
        if (window is not null && !readOnly && window.Group.Tabs.Any(k => panels[k].Closable))
        {
            ulong close = Key($"w{group.Number}/close");
            windowClosers[close] = window;
            tree.Add(new(close, Kind.Button, bar)
            {
                Width = TabHeight - 10, Height = TabHeight - 10, AlignY = .5f, Radius = TabRadius, Padding = 0, FontSize = FontSize * 1.1f,
                Background = TabColor, BorderWidth = -1,
                Foreground = MutedTextColor
            }, "×", UiStrings.Get("dockSpace.closeWindow")).Part("dockSpace.windowClose");
        }

        ulong body = Key($"g{group.Number}/body");
        // No clip of its own: the frame clips the content to its rounded corners (a square clip here would win and let
        // square content such as a grid or a video poke out at the corners). The inset keeps it inside the border.
        tree.Add(new(body, Kind.Stack, frame) { Padding = 1 });
        if (group.Tabs.Count > 0)
        {
            var shown = panels[group.Tabs[group.Active]];
            ulong content = Key($"p:{shown.Key}");
            tree.Add(new(content, Kind.Stack, body));
            shown.Build(tree, content);
        }
    }

    // A drop target drawn as a small window with the part the panel would take filled in.
    private void AddZone(WidgetTree tree, ulong id, ulong parent, DockSide side, Widget shape, string name, Group? group = null)
    {
        zones[id] = group is null ? new Zone(ZoneKind.Outer, null, side, 0) : new Zone(ZoneKind.Side, group, side, 0);
        bool lit = hover == id;
        shape.Id = id;
        shape.Parent = parent;
        shape.Type = Kind.Box;
        shape.Options = Options.DropTarget;
        shape.DragGroup = DragGroup;
        shape.Accent = Quiet;
        shape.Width = shape.Height = ZoneSize;
        shape.Background = lit ? Fade(AccentColor, 0x40) : DropZoneColor;
        shape.Radius = 10;
        shape.BorderWidth = 1.5f;
        shape.BorderColor = lit ? AccentColor : Fade(MutedTextColor, 0x60);
        shape.ShadowColor = 0x00000070;
        shape.ShadowBlur = 14;
        shape.ShadowY = 4;
        tree.Add(shape, "", name).Part(lit ? "dockSpace.dropZone dockSpace.dropZone.hover" : "dockSpace.dropZone");
        float inner = ZoneSize - 18;
        ulong sketch = Key($"{id}/s");
        uint ink = lit ? AccentColor : Fade(MutedTextColor, 0xd0);
        tree.Add(new(sketch, Kind.Stack, id)
        {
            Width = inner, Height = inner, AlignX = .5f, AlignY = .5f, Radius = 4, BorderWidth = 1.5f, BorderColor = ink,
            Options = Options.ClipChildren
        });
        bool across = side is DockSide.Left or DockSide.Right;
        float share = group is null ? .34f : .5f;
        tree.Add(new(Key($"{id}/f"), Kind.Box, sketch)
        {
            WidthPercent = side == DockSide.Center || !across ? 100 : share * 100,
            HeightPercent = side == DockSide.Center || across ? 100 : share * 100,
            AlignX = side == DockSide.Right ? 1 : 0, AlignY = side == DockSide.Bottom ? 1 : 0,
            Background = Fade(ink, lit ? 0xb0u : 0x70u)
        });
    }

    private void BuildWindow(WidgetTree tree, Window window, int index)
    {
        ulong frame = Key($"w{window.Group.Number}");
        bool focused = window.Group == focus, dragged = window == torn;
        tree.Add(new(frame, Kind.Stack, area)
        {
            X = window.X, Y = window.Y, Width = window.Width, Height = window.Height, ZIndex = dragged ? 1500 : 100 + index,
            Background = PanelColor, Radius = WindowRadius, BorderWidth = 1, BorderColor = WindowBorder,
            ShadowColor = WindowShadow, ShadowBlur = 30, ShadowY = 10, Options = Options.ClipChildren
        }).Part("dockSpace.window");
        // A clear layer behind the content takes the pointer: a press brings the window to the front, and dividers
        // and targets behind the window stay quiet. Without a background it shows no hover tint.
        ulong press = Key($"w{window.Group.Number}/p");
        if (!dragged)
        {
            frames[press] = window;
            tree.Add(new(press, Kind.Box, frame) { Options = Options.PointerEvents });
        }
        ulong column = Key($"w{window.Group.Number}/c");
        tree.Add(new(column, Kind.Column, frame));
        BuildGroup(tree, window.Group, column, window);
        if (!ResizableWindows || LockSizes || readOnly || dragged) return;
        // Invisible handles along the edges and corners resize the window; the corner shows a dotted grip.
        const float edge = 6, corner = 16;
        void Handle(string name, Edge edges, Widget shape)
        {
            ulong id = Key($"w{window.Group.Number}/{name}");
            grips[id] = (window, edges);
            shape.Id = id;
            shape.Parent = frame;
            shape.Type = Kind.Box;
            shape.Options = Options.PointerEvents;
            tree.Add(shape, "", UiStrings.Get("dockSpace.resizeWindow"));
        }
        Handle("l", Edge.Left, new Widget(0, Kind.Box) { Width = edge });
        Handle("r", Edge.Right, new Widget(0, Kind.Box) { Width = edge, AlignX = 1 });
        Handle("t", Edge.Top, new Widget(0, Kind.Box) { Height = edge });
        Handle("b", Edge.Bottom, new Widget(0, Kind.Box) { Height = edge, AlignY = 1 });
        Handle("tl", Edge.Top | Edge.Left, new Widget(0, Kind.Box) { Width = corner, Height = corner });
        Handle("tr", Edge.Top | Edge.Right, new Widget(0, Kind.Box) { Width = corner, Height = corner, AlignX = 1 });
        Handle("bl", Edge.Bottom | Edge.Left, new Widget(0, Kind.Box) { Width = corner, Height = corner, AlignY = 1 });
        Handle("br", Edge.Bottom | Edge.Right, new Widget(0, Kind.Box) { Width = corner + 4, Height = corner + 4, AlignX = 1, AlignY = 1 });
        ulong grip = Key($"w{window.Group.Number}/br");
        uint dot = Fade(MutedTextColor, 0x90);
        int n = 0;
        foreach (var (x, y) in (ReadOnlySpan<(float, float)>)[(-5, -5), (-10, -5), (-5, -10), (-15, -5), (-10, -10), (-5, -15)])
            tree.Add(new(Key($"w{window.Group.Number}/dot{n++}"), Kind.Box, grip)
            {
                Width = 2.5f, Height = 2.5f, Radius = 1.25f, AlignX = 1, AlignY = 1, X = x, Y = y, Background = dot
            });
    }

    // A window made this frame has no widget until the next rebuild, which places it.
    private void Move(WidgetCanvas canvas, Window window)
    {
        ulong frame = Key($"w{window.Group.Number}");
        if (canvas.TryGetBounds(frame, out _))
            canvas.SetGeometry(frame, new WidgetRect { X = window.X, Y = window.Y, Width = window.Width, Height = window.Height });
    }

    // Takes the dragged panel out of its group into a window under the pointer, holding its tab where it was grabbed.
    // The only tab of a window drags the window itself.
    private void TearOff(WidgetCanvas canvas, ulong tabId, Group group, Window? window)
    {
        if (!canvas.TryGetBounds(area, out var bounds) || !canvas.TryGetBounds(tabId, out var tab)) return;
        string key = dragging!;
        var drag = canvas.Drag;
        float x = drag.X - bounds.X, y = drag.Y - bounds.Y;
        origin = Where(key, group);
        if (window is not null && group.Tabs.Count == 1)
        {
            torn = window;
            tornGrab = (Math.Clamp(x - window.X, 0, window.Width), Math.Clamp(y - window.Y, 0, TabHeight));
        }
        else
        {
            float width = Math.Clamp(dragWidth, MinWindowWidth, Math.Max(MinWindowWidth, areaSize.Width * .6f));
            float height = Math.Clamp(dragHeight, MinWindowHeight, Math.Max(MinWindowHeight, areaSize.Height * .7f));
            // The tab opens at the window's top left, inside the bar's padding, held where it was grabbed; a pointer
            // that already left the tab holds it at the nearest point.
            tornGrab = (Math.Clamp(drag.X - tab.X, 0, tab.Width) + 5, Math.Clamp(drag.Y - tab.Y, 0, tab.Height) + 5);
            Remove(key);
            torn = new Window(NewGroup(key), x - tornGrab.X, y - tornGrab.Y, width, height);
            windows.Add(torn);
        }
        windows.Remove(torn);
        windows.Add(torn);
        focus = torn.Group;
    }

    private void Resize(Window window, float dx, float dy)
    {
        var r = grabRect;
        if (resizeEdges.HasFlag(Edge.Right)) window.Width = Math.Max(MinWindowWidth, r.Width + dx);
        if (resizeEdges.HasFlag(Edge.Bottom)) window.Height = Math.Max(MinWindowHeight, r.Height + dy);
        if (resizeEdges.HasFlag(Edge.Left))
        {
            window.Width = Math.Max(MinWindowWidth, r.Width - dx);
            window.X = r.X + r.Width - window.Width;
        }
        if (resizeEdges.HasFlag(Edge.Top))
        {
            window.Height = Math.Max(MinWindowHeight, Math.Min(r.Height - dy, r.Y + r.Height));
            window.Y = r.Y + r.Height - window.Height;
        }
    }

    private WidgetRect FloatRect(float x, float y)
    {
        float width = Math.Clamp(dragWidth, MinWindowWidth, Math.Max(MinWindowWidth, areaSize.Width * .6f));
        float height = Math.Clamp(dragHeight, MinWindowHeight, Math.Max(MinWindowHeight, areaSize.Height * .7f));
        return new WidgetRect
        {
            X = Math.Clamp(x - Math.Min(90, width * .3f), 0, Math.Max(0, areaSize.Width - width)),
            Y = Math.Clamp(y - TabHeight * .5f, 0, Math.Max(0, areaSize.Height - height)),
            Width = width, Height = height
        };
    }

    private const float TabGap = 3, TabSpacing = 7, OverflowEnd = 2;
    private float CloseSize => Math.Min(30, TabHeight - 10);
    private float OverflowWidth(int count) => FontSize * (count > 10 ? 3.5f : 2.9f);
    private static float FreeRoom(Window? window) => window is null ? 8 : 24;

    // The width of a tab button under a fit; the maximum stops shared room at the tab's own width.
    private static (float Width, float Max) WidthOf(TabFit fit, TabSize size, bool chosen)
    {
        if (chosen ? fit.Chosen < 0 : fit.Squeezed && !(fit.IconsOnly && size.Icon > 0)) return (0, chosen ? size.Width : size.Width - size.Close);
        return (chosen && fit.Chosen > 0 ? fit.Chosen : -1, 0);
    }

    // Adapts the tabs to their bar and hides those that would become unreadable, always keeping the chosen one; returns
    // whether the bar has to be built again.
    private bool FitTabs(WidgetCanvas canvas, Group group, Window? window)
    {
        if (group.Tabs.Count == 0 || !canvas.TryGetBounds(Key($"g{group.Number}/bar"), out var bar)) return false;
        float room = bar.Width - 2 - TabGap - FreeRoom(window) - 2;
        if (window is not null && !readOnly && window.Group.Tabs.Any(k => panels[k].Closable)) room -= TabHeight - 10 + TabGap;
        bool resized = false;
        sizes.Clear();
        foreach (var key in group.Tabs)
        {
            var panel = panels[key];
            float icon = panel.Icon.Length > 0 ? canvas.MeasureText(panel.Icon, iconText.Size, iconText.Font) : 0;
            // The close button and its gap, less the wider end of a tab without one.
            float close = panel.Closable && !readOnly ? CloseSize + TabSpacing - 5 : 0;
            float width = Math.Min(MaxTitleWidth, canvas.MeasureText(panel.Title, titleText.Size, titleText.Font)) + 4 * TabSpacing + close;
            var size = new TabSize(width + (icon > 0 ? icon + TabSpacing : 0), close, icon > 0 ? icon + 4 * TabSpacing : 0);
            sizes.Add(size);
            if (tabSizes.TryGetValue(key, out var last) && Math.Abs(last.Width - size.Width) <= .5f && last.Close == size.Close && last.Icon == size.Icon) continue;
            resized = true;
            tabSizes[key] = size;
        }
        var fit = Fit(group, room);
        if (fit == group.Fit && !(resized && fit.Fills) && nextHidden.SetEquals(group.Hidden)) return false;
        group.Fit = fit;
        group.Hidden.Clear();
        group.Hidden.UnionWith(nextHidden);
        return true;
    }

    // Picks the fit for `sizes` and lists the tabs to hide in `nextHidden`.
    private TabFit Fit(Group group, float room)
    {
        nextHidden.Clear();
        int chosen = Math.Clamp(group.Active, 0, group.Tabs.Count - 1);
        float readable = FontSize * 6, own = sizes[chosen].Width + TabGap, shortened = Math.Min(own, FontSize * 9 + TabGap);
        bool icons = false;
        float Natural(TabSize t) => (icons && t.Icon > 0 ? t.Icon : t.Width - t.Close) + TabGap;
        float Least(TabSize t) => Math.Min(Natural(t), readable + TabGap);
        float total = own, wanted = 0, needed = 0;
        for (int i = 0; i < sizes.Count; ++i)
        {
            if (i == chosen) continue;
            total += sizes[i].Width + TabGap;
            wanted += Natural(sizes[i]);
            needed += Least(sizes[i]);
        }
        if (total <= room) return default;
        if (shortened + needed > room)
        {
            icons = true;
            wanted = needed = 0;
            for (int i = 0; i < sizes.Count; ++i)
            {
                if (i == chosen) continue;
                wanted += Natural(sizes[i]);
                needed += Least(sizes[i]);
            }
        }
        if (shortened + needed > room && sizes.Count > 1)
        {
            room -= OverflowWidth(sizes.Count) + OverflowEnd + 2 * TabGap;
            wanted = needed = 0;
            for (int i = 0; i < sizes.Count; ++i)
            {
                if (i == chosen) continue;
                if (shortened + needed + Least(sizes[i]) > room) { nextHidden.Add(group.Tabs[i]); continue; }
                wanted += Natural(sizes[i]);
                needed += Least(sizes[i]);
            }
        }
        if (own + wanted <= room) return new TabFit(true, false, icons, 0);
        if (shortened + wanted <= room || wanted <= needed) return new TabFit(true, false, icons, -1);
        return new TabFit(true, true, icons, own + needed > room ? shortened - TabGap : 0);
    }

    private string Label(string key) => panels[key].Icon.Length > 0 ? $"{panels[key].Icon}  {panels[key].Title}" : panels[key].Title;
    private string Names(Group group) => string.Join(", ", group.Tabs.Select(k => panels[k].Title));
    private static uint Fade(uint color, uint alpha) => (color & ~255u) | alpha;
    // A set but transparent accent: the dock draws its own hover feedback on drop targets.
    private const uint Quiet = 0xffffff00;

    // ---- layout model ----

    private void Require(string key)
    {
        if (!panels.ContainsKey(key)) throw new ArgumentException($"No panel '{key}'; add it with AddPanel first.", nameof(key));
    }

    private static Group NewGroup(string key)
    {
        var group = new Group();
        group.Tabs.Add(key);
        return group;
    }

    private Group? Locate(string key)
    {
        foreach (var window in windows) if (window.Group.Tabs.Contains(key)) return window.Group;
        return root is null ? null : Find(root, key);
    }

    private static Group? Find(Area node, string key) => node switch
    {
        Group group => group.Tabs.Contains(key) ? group : null,
        Branch branch => branch.Children.Select(child => Find(child, key)).FirstOrDefault(found => found is not null),
        _ => null,
    };

    private bool Alive(Group group) => windows.Any(w => w.Group == group) || (root is not null && Contains(root, group));
    private static bool Contains(Area node, Group group) => node == group || (node is Branch branch && branch.Children.Any(c => Contains(c, group)));
    private string? FirstOpen()
    {
        var group = root is not null ? FirstGroup(root) : windows.FirstOrDefault()?.Group;
        return group is { Tabs.Count: > 0 } ? group.Tabs[group.Active] : null;
    }
    private static Group FirstGroup(Area node) => node is Group group ? group : FirstGroup(((Branch)node).Children[0]);

    private void Focus(string key)
    {
        var group = Locate(key)!;
        group.Active = group.Tabs.IndexOf(key);
        focus = group;
        if (windows.Find(w => w.Group == group) is { } window) { windows.Remove(window); windows.Add(window); }
        Notify();
        ActivePanelChanged?.Invoke(key);
    }

    private void Raise(Window window)
    {
        if (windows[^1] == window && focus == window.Group) return;
        windows.Remove(window);
        windows.Add(window);
        focus = window.Group;
        Notify();
    }

    private void Drop(WidgetCanvas canvas, Zone zone, in WidgetEvent e)
    {
        string key = dragging!;
        dragging = null;
        hover = 0;
        // Docking somewhere takes the panel out of its torn-off window, which then closes.
        if (zone.Kind != ZoneKind.Float) torn = null;
        switch (zone.Kind)
        {
            case ZoneKind.Float when torn is not null:
            {
                // The torn-off window stays where it was let go; into an empty dock it docks instead.
                var window = torn;
                torn = null;
                if (root is null && windows.Count == 1) { windows.Clear(); root = window.Group; }
                // Let go partly outside, it slides back into the dock.
                window.X = Math.Clamp(window.X, 0, Math.Max(0, areaSize.Width - window.Width));
                window.Y = Math.Clamp(window.Y, 0, Math.Max(0, areaSize.Height - window.Height));
                Focus(key);
                return;
            }
            case ZoneKind.Float:
            {
                canvas.TryGetBounds(area, out var bounds);
                areaSize = (bounds.Width, bounds.Height);
                var rect = FloatRect(e.X - bounds.X, e.Y - bounds.Y);
                if (root is null && windows.All(w => w.Group.Tabs.SequenceEqual([key]))) Dock(key);
                else Float(key, rect.X, rect.Y, rect.Width, rect.Height);
                return;
            }
            case ZoneKind.Outer:
                Remove(key);
                root = root is null ? NewGroup(key) : Wrap(root, NewGroup(key), zone.Side, OuterShare);
                Focus(key);
                return;
            case ZoneKind.Tab:
            {
                // The left half of a tab puts the panel before it, the right half after it.
                int index = zone.Tab;
                if (canvas.TryGetBounds(e.Id, out var tab) && e.X > tab.X + tab.Width * .5f) ++index;
                Join(key, zone.Group!, index);
                Focus(key);
                return;
            }
            case ZoneKind.Bar:
                Join(key, zone.Group!, int.MaxValue);
                Focus(key);
                return;
            default:
                if (Locate(key) == zone.Group && (zone.Side == DockSide.Center || zone.Group!.Tabs.Count == 1)) { Notify(); return; }
                if (zone.Side == DockSide.Center) Join(key, zone.Group!, int.MaxValue);
                else Remove(key, Insert(key, zone.Group!, zone.Side));
                Focus(key);
                return;
        }
    }

    // Puts the panel into a group at an index, from wherever it was; within the group it moves the tab.
    private void Join(string key, Group group, int index)
    {
        int old = group.Tabs.IndexOf(key);
        if (old >= 0)
        {
            group.Tabs.RemoveAt(old);
            if (index > old) --index;
        }
        index = Math.Clamp(index, 0, group.Tabs.Count);
        group.Tabs.Insert(index, key);
        group.Active = index;
        Remove(key, group);
    }

    // Inserts the panel beside a group and returns the group that now holds it.
    private Group Insert(string key, Group target, DockSide side)
    {
        if (side == DockSide.Center || windows.Any(w => w.Group == target))
        {
            if (!target.Tabs.Contains(key)) target.Tabs.Add(key);
            target.Active = target.Tabs.IndexOf(key);
            return target;
        }
        var added = NewGroup(key);
        root = Replace(root!, target, inner => Wrap(inner, added, side, .5f));
        return added;
    }

    private static Area Wrap(Area node, Group added, DockSide side, float share)
    {
        bool before = side is DockSide.Left or DockSide.Top;
        var branch = new Branch { Horizontal = side is DockSide.Left or DockSide.Right };
        branch.Children.Add(before ? added : node);
        branch.Children.Add(before ? node : added);
        branch.Weights.Add(before ? share : 1 - share);
        branch.Weights.Add(before ? 1 - share : share);
        return branch;
    }

    private static Area Replace(Area node, Area target, Func<Area, Area> make)
    {
        if (node == target) return make(node);
        if (node is not Branch branch) return node;
        for (int i = 0; i < branch.Children.Count; ++i)
        {
            if (branch.Children[i] != target) { branch.Children[i] = Replace(branch.Children[i], target, make); continue; }
            var made = make(target);
            // Same direction: the new group becomes a sibling sharing the target's space.
            if (made is Branch inner && inner.Horizontal == branch.Horizontal)
            {
                float weight = branch.Weights[i];
                branch.Children.RemoveAt(i);
                branch.Weights.RemoveAt(i);
                branch.Children.InsertRange(i, inner.Children);
                branch.Weights.InsertRange(i, inner.Weights.Select(w => w * weight));
            }
            else branch.Children[i] = made;
            break;
        }
        return branch;
    }

    // Takes the panel out of whichever group holds it (except `keep`), dropping emptied groups, windows and branches.
    private void Remove(string key, Group? keep = null)
    {
        for (int i = windows.Count - 1; i >= 0; --i)
        {
            var group = windows[i].Group;
            if (group == keep || !Take(group, key)) continue;
            if (group.Tabs.Count == 0) windows.RemoveAt(i);
        }
        if (root is not null) root = Without(root, key, keep);
    }

    private static bool Take(Group group, string key)
    {
        int index = group.Tabs.IndexOf(key);
        if (index < 0) return false;
        group.Tabs.RemoveAt(index);
        group.Hidden.Remove(key);
        if (group.Active > index || group.Active >= group.Tabs.Count) group.Active = Math.Max(0, group.Active - 1);
        return true;
    }

    private static Area? Without(Area node, string key, Group? keep)
    {
        if (node is Group group)
        {
            if (group != keep) Take(group, key);
            return group.Tabs.Count == 0 ? null : group;
        }
        var branch = (Branch)node;
        for (int i = branch.Children.Count - 1; i >= 0; --i)
        {
            var child = Without(branch.Children[i], key, keep);
            if (child is null) { branch.Children.RemoveAt(i); branch.Weights.RemoveAt(i); }
            else branch.Children[i] = child;
        }
        return branch.Children.Count switch { 0 => null, 1 => branch.Children[0], _ => branch };
    }

    private Place Where(string key, Group group)
    {
        if (group.Tabs.Count > 1) return new Place(group.Tabs.First(k => k != key), DockSide.Center, group.Tabs.IndexOf(key), null);
        if (windows.Find(w => w.Group == group) is { } window)
            return new Place(null, DockSide.Center, 0, new Window(new Group(), window.X, window.Y, window.Width, window.Height));
        // Alone in its group: remember a neighbouring panel and the side the panel was on.
        if (root is Branch branch && Parent(branch, group) is { } parent)
        {
            int index = parent.Children.IndexOf(group);
            var sibling = parent.Children[index > 0 ? index - 1 : index + 1];
            bool after = index > 0;
            var side = parent.Horizontal ? after ? DockSide.Right : DockSide.Left : after ? DockSide.Bottom : DockSide.Top;
            float total = parent.Weights.Sum();
            float share = total > 0 ? Math.Clamp(parent.Weights[index] / total, .01f, .99f) : .5f;
            return new Place(FirstGroup(sibling).Tabs[0], side, 0, null, SortedTabs(sibling), share);
        }
        return new Place(null, DockSide.Center, 0, null);
    }

    private static Branch? Parent(Branch branch, Area child)
    {
        if (branch.Children.Contains(child)) return branch;
        foreach (var inner in branch.Children.OfType<Branch>())
            if (Parent(inner, child) is { } found) return found;
        return null;
    }

    private Area? Prune(Area? node, HashSet<string> seen)
    {
        if (node is Group group)
        {
            string? active = group.Active >= 0 && group.Active < group.Tabs.Count ? group.Tabs[group.Active] : null;
            group.Tabs.RemoveAll(tab => !panels.ContainsKey(tab) || !seen.Add(tab));
            int kept = active is null ? -1 : group.Tabs.IndexOf(active);
            group.Active = kept >= 0 ? kept : Math.Clamp(group.Active, 0, Math.Max(0, group.Tabs.Count - 1));
            return group.Tabs.Count == 0 ? null : group;
        }
        if (node is not Branch branch) return null;
        for (int i = 0; i < branch.Children.Count; ++i)
        {
            var child = Prune(branch.Children[i], seen);
            if (child is null) { branch.Children.RemoveAt(i); branch.Weights.RemoveAt(i); --i; }
            else branch.Children[i] = child;
        }
        return branch.Children.Count switch { 0 => null, 1 => branch.Children[0], _ => branch };
    }

    // ---- layout text: H(w:area,w:area) and V(...) for splits, [key,key|active] for groups ----

    private static string Number(float value) => value.ToString("0.####", CultureInfo.InvariantCulture);

    private static void Write(StringBuilder text, Area node)
    {
        if (node is Group group)
        {
            text.Append('[').Append(string.Join(",", group.Tabs)).Append('|').Append(group.Active).Append(']');
            return;
        }
        var branch = (Branch)node;
        text.Append(branch.Horizontal ? "H(" : "V(");
        for (int i = 0; i < branch.Children.Count; ++i)
        {
            if (i > 0) text.Append(',');
            text.Append(Number(branch.Weights[i])).Append(':');
            Write(text, branch.Children[i]);
        }
        text.Append(')');
    }

    private static Area Read(string text, ref int at)
    {
        if (at >= text.Length) throw new FormatException();
        if (text[at] == '[')
        {
            int end = text.IndexOf(']', at);
            int bar = text.IndexOf('|', at);
            if (end < 0 || bar < 0 || bar > end) throw new FormatException();
            var group = new Group();
            foreach (var key in text[(at + 1)..bar].Split(',', StringSplitOptions.RemoveEmptyEntries)) group.Tabs.Add(key);
            if (!int.TryParse(text.AsSpan(bar + 1, end - bar - 1), NumberStyles.Integer, CultureInfo.InvariantCulture, out group.Active))
                throw new FormatException();
            at = end + 1;
            return group;
        }
        if ((text[at] != 'H' && text[at] != 'V') || at + 1 >= text.Length || text[at + 1] != '(') throw new FormatException();
        var branch = new Branch { Horizontal = text[at] == 'H' };
        at += 2;
        while (true)
        {
            float weight = ReadNumber(text, ref at);
            Expect(text, ref at, ":");
            branch.Weights.Add(Math.Max(weight, 1e-3f));
            branch.Children.Add(Read(text, ref at));
            if (at < text.Length && text[at] == ',') { ++at; continue; }
            Expect(text, ref at, ")");
            break;
        }
        return branch;
    }

    private static float ReadNumber(string text, ref int at)
    {
        int start = at;
        while (at < text.Length && (char.IsDigit(text[at]) || text[at] is '.' or '-' or 'E' or 'e' or '+')) ++at;
        if (!float.TryParse(text.AsSpan(start, at - start), NumberStyles.Float, CultureInfo.InvariantCulture, out float value)
            || !float.IsFinite(value)) throw new FormatException();
        return value;
    }

    private static void Expect(string text, ref int at, string token)
    {
        if (string.CompareOrdinal(text, at, token, 0, token.Length) != 0) throw new FormatException();
        at += token.Length;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        PanelColor = p.Panel;
        TabBarColor = p.Background;
        ActiveTabColor = p.Panel;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        GroupBorder = p.Line;
        WindowBorder = p.Border;
        DropZoneColor = Ui.Fade(p.Panel, 0xf2);
        PreviewColor = Ui.Fade(p.Accent, 0x2e);
        Notify();
    }
}

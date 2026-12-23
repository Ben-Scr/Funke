using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>An entry of a <see cref="MenuBar"/> menu: a command, a check item, a submenu (with Items) or a separator.</summary>
public sealed class MenuItem
{
    public MenuItem(string text, Action? invoked = null, string shortcut = "")
    {
        Text = text ?? "";
        Invoked = invoked;
        Shortcut = shortcut ?? "";
    }

    public static MenuItem Separator() => new("") { IsSeparator = true };

    public string Text { get; set; }
    /// <summary>Shown muted at the right, such as "Ctrl+S". <see cref="MenuBar.BindShortcuts"/> makes the keys run the item.</summary>
    public string Shortcut { get; set; }
    public Action? Invoked { get; set; }
    /// <summary>Shows a check mark; checkable items flip it when chosen.</summary>
    public bool Checked { get; set; }
    public bool Checkable { get; set; }
    public bool Enabled { get; set; } = true;
    public bool IsSeparator { get; private init; }
    /// <summary>A submenu: hovering or tapping the item opens these beside it.</summary>
    public List<MenuItem> Items { get; } = [];
    /// <summary>Your own value, such as a command name.</summary>
    public object? Tag { get; set; }
}

/// <summary>
/// A menu bar as in desktop apps and editors: titles in a row, each opening a menu of commands, check items,
/// separators and submenus that open beside their item. While a menu is open, moving the pointer over another title
/// switches to it and over a submenu item opens it; touch opens them with a tap. A tap outside or Escape closes the
/// menus. Build the bar with Build and the menus with BuildPopup on a Stack covering the screen, pass every event to
/// HandleEvent, call Update every frame, and rebuild when Changed fires. It uses the widget keys from <c>firstId</c>
/// up to <c>firstId + 8191</c>.
/// </summary>
public sealed class MenuBar
{
    private const int k_MaxMenus = 32, k_MaxDepth = 4, k_MaxItems = 400;
    private readonly ulong first;
    // The open menu and the submenus open in it: path[0] is the title, path[d] the item at depth d - 1.
    private readonly List<int> path = [];
    private ulong lastHover;
    // When the pointer last switched menus: the click that follows on that title keeps it open.
    private double hoverSwitched = -1;
    private float overlayX, overlayY, overlayWidth = 4000, overlayHeight = 4000;
    private readonly float[] titleX = new float[k_MaxMenus], titleWidth = new float[k_MaxMenus];
    private float barBottom;
    // A context menu: the items open at a point instead of under a title (path[0] is then -1).
    private List<MenuItem>? contextItems;
    private float contextX, contextY;

    public MenuBar(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 8192) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static m => ((MenuBar)m).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the bar's and menus' parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; if (!value) Close(); Changed?.Invoke(); } }
    /// <summary>Menus open but their commands do not run and check items do not flip. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>A command or check item was chosen, after its Invoked ran.</summary>
    public event Action<MenuItem>? Chosen;

    /// <summary>The menus: each item's Text is the title and its Items the menu.</summary>
    public List<MenuItem> Menus { get; } = [];

    public float Height { get; set; } = 44;
    public float FontSize { get; set; } = 17;
    public float RowHeight { get; set; } = 38;
    public float MenuWidth { get; set; } = 260;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint MenuBackground { get; set; } = 0x1f2839ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint OnAccentColor { get; set; } = 0x0f141cff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint LineColor { get; set; } = 0xffffff14;
    public uint HighlightColor { get; set; } = 0x2e3e5aff;

    public bool IsOpen => path.Count > 0;
    public ulong Bar => first;
    private ulong Title(int i) => first + 16 + (ulong)i;
    private ulong Layer => first + 1;
    private ulong Catcher => first + 2;
    // Clear buttons over the titles inside the open layer, so the bar still answers while a menu takes the input.
    private ulong TitleProxy(int i) => first + 64 + (ulong)i;
    private ulong Panel(int depth) => first + 128 + (ulong)depth;
    private ulong Entry(int depth, int index) => first + 1024 + (ulong)depth * 1792 + (ulong)index * 4;

    public void Close()
    {
        if (path.Count == 0) return;
        path.Clear();
        contextItems = null;
        Changed?.Invoke();
    }

    /// <summary>Opens <paramref name="items"/> as a menu at (<paramref name="x"/>, <paramref name="y"/>) in canvas
    /// units, such as where a right-click or long press happened; submenus work as in the bar's menus.</summary>
    public void OpenAt(List<MenuItem> items, float x, float y)
    {
        ArgumentNullException.ThrowIfNull(items);
        contextItems = items;
        contextX = x;
        contextY = y;
        path.Clear();
        path.Add(-1);
        Changed?.Invoke();
    }

    /// <summary>Makes every item with a Shortcut (also in submenus) run on its keys, as if chosen from the menu.</summary>
    public void BindShortcuts(Shortcuts shortcuts)
    {
        ArgumentNullException.ThrowIfNull(shortcuts);
        void Walk(List<MenuItem> items, Func<bool> open)
        {
            foreach (var item in items)
            {
                if (item.Items.Count > 0) { var menu = item; Walk(item.Items, () => menu.Enabled && open()); continue; }
                if (item.IsSeparator || item.Shortcut.Length == 0 || !KeyChord.TryParse(item.Shortcut, out var chord)) continue;
                var target = item;
                shortcuts.Add(chord, () => { if (enabled && target.Enabled && open()) Run(target); }, item.Text);
            }
        }
        foreach (var top in Menus) Walk(top.Items, () => top.Enabled);
    }

    // Runs a command or flips a check item, as a click on it does.
    private void Run(MenuItem item)
    {
        if (readOnly) return;
        if (item.Checkable) item.Checked = !item.Checked;
        path.Clear();
        contextItems = null;
        item.Invoked?.Invoke();
        Chosen?.Invoke(item);
        Changed?.Invoke();
    }

    private List<MenuItem>? RootItems => path.Count == 0 ? null : path[0] == -1 ? contextItems : path[0] < Menus.Count ? Menus[path[0]].Items : null;

    /// <summary>Opens menu <paramref name="index"/>, as a tap on its title does.</summary>
    public void Open(int index)
    {
        if (index < 0 || index >= Math.Min(Menus.Count, k_MaxMenus)) return;
        path.Clear();
        path.Add(index);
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
        tree.Add(new(Bar, Kind.Row, parent)
        {
            Height = Height, Padding = 4, Gap = 2, Background = Background, AlignY = .5f
        }, "", UiStrings.Get("menuBar.name")).Part("menuBar");
        int count = Math.Min(Menus.Count, k_MaxMenus);
        for (int i = 0; i < count; ++i)
        {
            bool open = path.Count > 0 && path[0] == i;
            tree.Add(new(Title(i), Kind.Button, Bar)
            {
                Width = -1, Height = Height - 8, Padding = 12, FontSize = FontSize, Radius = 8, BorderWidth = -1,
                Background = open ? HighlightColor : 0x00000001, Foreground = TextColor,
                Options = Menus[i].Enabled ? 0 : Options.Disabled
            }, Menus[i].Text, Menus[i].Text).Part(open ? "menuBar.title menuBar.title.open" : "menuBar.title");
        }
    }

    /// <summary>Adds the open menus under <paramref name="overlay"/>, a Stack covering the screen.</summary>
    public void BuildPopup(WidgetTree tree, ulong overlay)
    {
        int start = tree.Count;
        BuildPopupCore(tree, overlay);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildPopupCore(WidgetTree tree, ulong overlay)
    {
        ArgumentNullException.ThrowIfNull(tree);
        if (RootItems is not { } items) return;
        bool context = path[0] == -1;
        // One popover holds every open menu, so moving between them keeps the input inside.
        tree.Add(new(Layer, Kind.Stack, overlay) { Options = Options.Popover, ZIndex = 3000 }, "", UiStrings.Get("menuBar.menus"));
        // A clear button under the menus: a tap beside them closes them.
        tree.Add(new(Catcher, Kind.Stack, Layer) { Options = Options.PointerEvents | Options.ExcludeSemantics });
        int count = context ? 0 : Math.Min(Menus.Count, k_MaxMenus);
        for (int i = 0; i < count; ++i)
            tree.Add(new(TitleProxy(i), Kind.Button, Layer)
            {
                X = titleX[i], Y = barBottom - Height + 4, Width = Math.Max(1, titleWidth[i]), Height = Height - 8, Background = 0x00000001,
                BorderWidth = -1, Options = Menus[i].Enabled ? 0 : Options.Disabled
            }, "", Menus[i].Text);
        float x = context ? contextX - overlayX : titleX[path[0]], y = context ? contextY - overlayY : barBottom + 4;
        for (int depth = 0; depth < Math.Min(path.Count, k_MaxDepth); ++depth)
        {
            float height = PanelHeight(items);
            // Submenus open to the right of their item, or to the left when there is no room.
            if (x + MenuWidth > overlayWidth) x = depth == 0 ? Math.Max(0, overlayWidth - MenuWidth) : Math.Max(0, x - 2 * MenuWidth);
            y = Math.Clamp(y, 0, Math.Max(0, overlayHeight - height));
            BuildPanel(tree, depth, items, x, y);
            if (depth + 1 >= path.Count) break;
            int open = path[depth + 1];
            if (open < 0 || open >= items.Count || items[open].Items.Count == 0) break;
            // The submenu's top lines up with the top of its item.
            y += Offset(items, open);
            // Right at the parent menu's edge.
            x += MenuWidth;
            items = items[open].Items;
        }
    }

    private float RowOf(MenuItem item) => item.IsSeparator ? 9 : RowHeight;
    private float PanelHeight(List<MenuItem> items)
    {
        float height = 12;
        for (int i = 0; i < Math.Min(items.Count, k_MaxItems); ++i) height += RowOf(items[i]);
        return height;
    }
    private float Offset(List<MenuItem> items, int index)
    {
        float y = 6;
        for (int i = 0; i < index; ++i) y += RowOf(items[i]);
        return y;
    }

    private void BuildPanel(WidgetTree tree, int depth, List<MenuItem> items, float x, float y)
    {
        ulong panel = Panel(depth);
        tree.Add(new(panel, Kind.Column, Layer)
        {
            X = x, Y = y, Width = MenuWidth, Height = -1, Padding = 6, Radius = 12, Background = MenuBackground, BorderWidth = 1,
            BorderColor = BorderColor, ShadowColor = 0x00000090, ShadowBlur = 24, ShadowY = 8, ZIndex = 10 + depth
        }, "", depth > 0 ? UiStrings.Get("menuBar.submenu") : path[0] >= 0 ? Menus[path[0]].Text : UiStrings.Get("menuBar.menu")).Part("menuBar.menu");
        int open = depth + 1 < path.Count ? path[depth + 1] : -1;
        for (int i = 0; i < Math.Min(items.Count, k_MaxItems); ++i)
        {
            var item = items[i];
            ulong row = Entry(depth, i);
            if (item.IsSeparator)
            {
                tree.Add(new(row, Kind.Stack, panel) { Height = 9 });
                tree.Add(new(row + 1, Kind.Box, row) { Height = 1, AlignY = .5f, X = 8, Width = MenuWidth - 28, Background = LineColor }).Part("menuBar.separator");
                continue;
            }
            bool submenu = item.Items.Count > 0;
            uint ink = item.Enabled ? TextColor : MutedTextColor;
            tree.Add(new(row, Kind.Button, panel)
            {
                Height = RowHeight, Padding = 0, Radius = 8, BorderWidth = -1, Background = i == open ? HighlightColor : 0x00000001,
                Options = item.Enabled ? 0 : Options.Disabled
            }, "", item.Checkable ? UiStrings.Format(item.Checked ? "common.checked" : "common.notChecked", item.Text) : item.Text)
                .Part(i == open ? "menuBar.item menuBar.item.open" : "menuBar.item");
            if (item.Checked)
                tree.Add(new(row + 1, Kind.Path, row)
                {
                    Width = 14, Height = 14, X = 10, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2.2f, BorderColor = AccentColor,
                    Options = Options.ExcludeSemantics
                }, "M0 0M14 14M2 7.5L5.5 11L12 3.5").Part("menuBar.check");
            tree.Add(new(row + 2, Kind.Text, row)
            {
                X = 34, Width = MenuWidth - 34 - 12 - (item.Shortcut.Length > 0 ? 100 : 24), Height = RowHeight, AlignY = .5f,
                FontSize = FontSize, Foreground = ink, Align = TextAlign.Left, Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics
            }, item.Text).Part(item.Enabled ? "menuBar.itemText" : "menuBar.itemText menuBar.itemText.disabled");
            if (submenu)
                tree.Add(new(row + 3, Kind.Path, row)
                {
                    Width = 10, Height = 10, AlignX = 1, AlignY = .5f, X = -12, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = MutedTextColor,
                    Options = Options.ExcludeSemantics
                }, "M0 0M10 10M3 1L7 5L3 9").Part("menuBar.arrow");
            else if (item.Shortcut.Length > 0)
                tree.Add(new(row + 3, Kind.Text, row)
                {
                    Width = 96, Height = RowHeight, AlignX = 1, AlignY = .5f, X = -12, FontSize = FontSize * .82f, Foreground = MutedTextColor,
                    Align = TextAlign.Right, Options = Options.ExcludeSemantics
                }, item.Shortcut).Part("menuBar.shortcut");
        }
    }

    // Finds which open panel and item a key belongs to.
    private bool Locate(ulong id, out int depth, out int index)
    {
        depth = index = -1;
        if (id < Entry(0, 0) || id >= Entry(k_MaxDepth, 0)) return false;
        ulong offset = id - Entry(0, 0);
        depth = (int)(offset / 1792);
        index = (int)(offset % 1792 / 4);
        return id == Entry(depth, index) && depth < path.Count;
    }

    private List<MenuItem>? ItemsAt(int depth)
    {
        if (RootItems is not { } items) return null;
        for (int d = 1; d <= depth; ++d)
        {
            if (d >= path.Count || path[d] < 0 || path[d] >= items.Count) return null;
            items = items[path[d]].Items;
        }
        return items;
    }

    /// <summary>Follows the pointer while menus are open and keeps the menus' places in step with the bar.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        bool moved = Measure(canvas);
        if (path.Count == 0) { lastHover = 0; if (moved) Changed?.Invoke(); return; }
        ulong hover = canvas.Hovered;
        if (hover == lastHover && !moved) return;
        lastHover = hover;
        bool changed = moved;
        int count = path[0] == -1 ? 0 : Math.Min(Menus.Count, k_MaxMenus);
        if (hover >= TitleProxy(0) && hover < TitleProxy(count))
        {
            int menu = (int)(hover - TitleProxy(0));
            if (path[0] != menu && Menus[menu].Enabled) { path.Clear(); path.Add(menu); changed = true; hoverSwitched = Ui.Now; }
        }
        else if (Locate(hover, out int depth, out int index) && ItemsAt(depth) is { } items && index < items.Count && !items[index].IsSeparator)
        {
            // Over an item: its submenu opens, deeper ones close.
            int keep = depth + 1;
            bool opens = items[index].Items.Count > 0 && items[index].Enabled && depth + 1 < k_MaxDepth;
            if (path.Count > keep && (!opens || path[keep] != index)) { path.RemoveRange(keep, path.Count - keep); changed = true; }
            if (opens && path.Count == keep) { path.Add(index); changed = true; }
        }
        if (changed) Changed?.Invoke();
    }

    // The overlay's and titles' places, for the menus; true when they changed.
    private bool Measure(WidgetCanvas canvas)
    {
        bool changed = false;
        float oldBottom = barBottom;
        if (path.Count > 0 && canvas.TryGetBounds(Layer, out var area))
        {
            changed |= area.X != overlayX || area.Y != overlayY || area.Width != overlayWidth || area.Height != overlayHeight;
            (overlayX, overlayY, overlayWidth, overlayHeight) = (area.X, area.Y, area.Width, area.Height);
        }
        if (canvas.TryGetBounds(Bar, out var bar)) barBottom = bar.Y + bar.Height - overlayY;
        changed |= barBottom != oldBottom;
        int count = Math.Min(Menus.Count, k_MaxMenus);
        for (int i = 0; i < count; ++i)
        {
            if (!canvas.TryGetBounds(Title(i), out var title)) continue;
            float x = title.X - overlayX;
            changed |= x != titleX[i] || title.Width != titleWidth[i];
            titleX[i] = x;
            titleWidth[i] = title.Width;
        }
        return changed && path.Count > 0;
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 8192) return false;
        int count = Math.Min(Menus.Count, k_MaxMenus);
        if (e.Type == EventType.Cancel && e.Id == Layer || e.Type == EventType.PointerDown && e.Id == Catcher) { Close(); return true; }
        if (e.Type != EventType.Click) return true;
        if (e.Id >= Title(0) && e.Id < Title(count) || e.Id >= TitleProxy(0) && e.Id < TitleProxy(count))
        {
            int menu = (int)(e.Id >= TitleProxy(0) ? e.Id - TitleProxy(0) : e.Id - Title(0));
            Measure(canvas);
            bool justSwitched = Ui.Now - hoverSwitched < .6;
            hoverSwitched = -1;
            if (path.Count == 0 || path[0] != menu) Open(menu);
            else if (!justSwitched) Close();
            return true;
        }
        if (!Locate(e.Id, out int depth, out int index) || ItemsAt(depth) is not { } items || index >= items.Count) return true;
        var item = items[index];
        if (!item.Enabled || item.IsSeparator) return true;
        if (item.Items.Count > 0)
        {
            // Taps open submenus too, for touch screens.
            path.RemoveRange(depth + 1, path.Count - depth - 1);
            if (depth + 1 < k_MaxDepth) path.Add(index);
            Changed?.Invoke();
            return true;
        }
        Run(item);
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Panel;
        MenuBackground = p.IsDark ? 0x1f2839ff : 0xffffffff;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        OnAccentColor = p.OnAccent;
        BorderColor = p.Border;
        LineColor = p.Line;
        HighlightColor = p.IsDark ? 0x2e3e5aff : 0xe3e9f1ff;
        Changed?.Invoke();
    }
}

/// <summary>
/// A context menu: commands, check items, separators and submenus (the same <see cref="MenuItem"/>s as the menu bar)
/// opened at a point, such as on a right-click or long press. Hovering a submenu item opens it beside; a tap outside or
/// Escape closes it. Open it with Open, build it with BuildPopup on a Stack covering the screen, pass every event to
/// HandleEvent, call Update every frame and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up
/// to <c>firstId + 8191</c>.
/// </summary>
public sealed class ContextMenu
{
    private readonly MenuBar menus;

    public ContextMenu(ulong firstId)
    {
        menus = new MenuBar(firstId);
        menus.Changed += () => Changed?.Invoke();
        menus.Chosen += item => Chosen?.Invoke(item);
    }

    public event Action? Changed;
    /// <summary>A command or check item was chosen, after its Invoked ran.</summary>
    public event Action<MenuItem>? Chosen;
    public bool IsOpen => menus.IsOpen;
    /// <summary>Restyles the menus' parts (the "menuBar.*" classes of their panels and items); null takes the tree's sheet.</summary>
    public StyleSheet? Styles { get => menus.Styles; set => menus.Styles = value; }
    public bool Enabled { get => menus.Enabled; set => menus.Enabled = value; }
    /// <summary>Submenus open but commands do not run.</summary>
    public bool ReadOnly { get => menus.ReadOnly; set => menus.ReadOnly = value; }
    public float FontSize { get => menus.FontSize; set => menus.FontSize = value; }
    public float RowHeight { get => menus.RowHeight; set => menus.RowHeight = value; }
    public float MenuWidth { get => menus.MenuWidth; set => menus.MenuWidth = value; }
    public uint MenuBackground { get => menus.MenuBackground; set => menus.MenuBackground = value; }
    public uint TextColor { get => menus.TextColor; set => menus.TextColor = value; }
    public uint MutedTextColor { get => menus.MutedTextColor; set => menus.MutedTextColor = value; }
    public uint AccentColor { get => menus.AccentColor; set => menus.AccentColor = value; }
    public uint BorderColor { get => menus.BorderColor; set => menus.BorderColor = value; }
    public uint HighlightColor { get => menus.HighlightColor; set => menus.HighlightColor = value; }

    /// <summary>Opens <paramref name="items"/> at (<paramref name="x"/>, <paramref name="y"/>) in canvas units, such as a
    /// ContextMenu or LongPress event's X and Y.</summary>
    public void Open(List<MenuItem> items, float x, float y) => menus.OpenAt(items, x, y);
    public void Close() => menus.Close();
    public void BuildPopup(WidgetTree tree, ulong overlay) => menus.BuildPopup(tree, overlay);
    public void Update(WidgetCanvas canvas) => menus.Update(canvas);
    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e) => menus.HandleEvent(canvas, e);
    public void Apply(UiPalette p) => menus.Apply(p);
}

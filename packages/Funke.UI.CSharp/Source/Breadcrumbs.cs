using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>
/// A breadcrumb trail such as "Home › Levels › Forest › Cave 2": each segment but the last is a link back to that
/// level, the last one is where the user is. When the trail does not fit (or has more than <see cref="MaxVisible"/>
/// segments) the middle ones fold into a "…" button that opens a menu of them. Build it inside a WidgetView's Build,
/// pass every event to HandleEvent, call Update every frame (it folds segments that do not fit) and rebuild when
/// Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 127</c>.
/// </summary>
public sealed class Breadcrumbs
{
    private const int k_MaxSegments = 48;
    private readonly ulong first;
    private readonly List<int> hidden = [];
    private int fitLimit = int.MaxValue;
    private float widthAtFold;

    public Breadcrumbs(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 128) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static b => ((Breadcrumbs)b).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The trail is shown but its links do nothing; the "…" menu still opens to show the full path.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>A segment was chosen: its index.</summary>
    public event Action<int>? Navigated;

    /// <summary>The segments from the root to the current place. Call Changed's handler after changing it, or use SetPath.</summary>
    public List<string> Segments { get; } = [];
    /// <summary>Segments shown at most before the middle ones fold into "…"; at least 2.</summary>
    public int MaxVisible { get; set; } = 5;
    /// <summary>Folds more segments when the trail is wider than its space (Update measures it).</summary>
    public bool AutoCollapse { get; set; } = true;
    /// <summary>A house icon before the first segment.</summary>
    public bool ShowHomeIcon { get; set; } = true;
    /// <summary>Choosing a segment removes the ones after it, like going up in a folder tree.</summary>
    public bool TrimOnNavigate { get; set; }
    public string Name { get => name ?? UiStrings.Get("breadcrumbs.name"); set => name = value; }
    private string? name;

    public float Height { get; set; } = 40;
    public float FontSize { get; set; } = 18;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint LinkColor { get; set; } = 0x8e9bb0ff;
    public uint SeparatorColor { get; set; } = 0x5a6b88ff;
    public uint HoverColor { get; set; } = 0xffffff14;

    /// <summary>The segment indexes folded into "…" at the last build.</summary>
    public IReadOnlyList<int> Hidden => hidden;
    private ulong More => first + 2;
    private ulong Crumb(int i) => first + 16 + (ulong)i;
    private ulong Separator(int i) => first + 64 + (ulong)i;
    private ulong Current => first + 112;

    /// <summary>Replaces the segments.</summary>
    public void SetPath(params string[] segments)
    {
        Segments.Clear();
        Segments.AddRange(segments);
        fitLimit = int.MaxValue;
        Changed?.Invoke();
    }

    /// <summary>Adds a segment at the end, such as when opening a folder.</summary>
    public void Push(string segment)
    {
        Segments.Add(segment);
        Changed?.Invoke();
    }

    private int countAtFold;

    // The segments shown, with -1 where "…" stands.
    private List<int> Shown()
    {
        int count = Math.Min(Segments.Count, k_MaxSegments);
        // A shorter trail than the one that folded may fit again.
        if (count < countAtFold) { fitLimit = int.MaxValue; countAtFold = 0; }
        int limit = Math.Max(2, Math.Min(MaxVisible, fitLimit));
        hidden.Clear();
        var shown = new List<int>();
        if (count <= limit)
        {
            for (int i = 0; i < count; ++i) shown.Add(i);
            return shown;
        }
        // The root and the last segments stay; the ones in between fold.
        shown.Add(0);
        shown.Add(-1);
        int tail = limit - 1;
        for (int i = 1; i < count - tail; ++i) hidden.Add(i);
        for (int i = count - tail; i < count; ++i) shown.Add(i);
        return shown;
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
        tree.Add(new(first, Kind.Row, parent) { Height = Height, Gap = 2, Options = Options.ClipChildren }, "", Name).Part("breadcrumbs");
        var shown = Shown();
        int count = Math.Min(Segments.Count, k_MaxSegments);
        for (int s = 0; s < shown.Count; ++s)
        {
            int i = shown[s];
            if (s > 0)
                tree.Add(new(Separator(s), Kind.Path, first)
                {
                    Width = FontSize * .7f, Height = FontSize * .7f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = SeparatorColor,
                    Options = Options.ExcludeSemantics
                }, KitIcons.ChevronRight).Part("breadcrumbs.separator");
            if (i < 0)
            {
                tree.Add(new(More, Kind.Button, first)
                {
                    Width = Height, Height = Height - 8, AlignY = .5f, Padding = 0, Radius = 8, FontSize = FontSize, Background = 0x00000001,
                    BorderWidth = -1, Foreground = LinkColor
                }, "…", UiStrings.Format("breadcrumbs.more", hidden.Count)).Part("breadcrumbs.more");
                continue;
            }
            bool home = i == 0 && ShowHomeIcon;
            if (i == count - 1)
            {
                // Where the user is: plain bold text, not a link.
                if (home)
                {
                    tree.Add(new(Current, Kind.Row, first) { Width = -1, Height = Height, Gap = 6 }, "", UiStrings.Format("breadcrumbs.currentPage", Segments[i])).Part("breadcrumbs.current");
                    HomeIcon(tree, Current + 1, Current, TextColor);
                    tree.Add(new(Current + 2, Kind.Text, Current) { Width = -1, MaxWidth = 320, Height = Height, FontSize = FontSize, Style = FontStyle.Bold,
                        Foreground = TextColor, Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics }, Segments[i])
                        .Part("breadcrumbs.currentText");
                }
                else
                    tree.Add(new(Current, Kind.Text, first)
                    {
                        Width = -1, MaxWidth = 320, Height = Height, Padding = 6, FontSize = FontSize, Style = FontStyle.Bold, Foreground = TextColor,
                        Overflow = TextOverflow.Ellipsis
                    }, Segments[i], UiStrings.Format("breadcrumbs.currentPage", Segments[i])).Part("breadcrumbs.current breadcrumbs.currentText");
                continue;
            }
            ulong crumb = Crumb(i);
            tree.Add(new(crumb, Kind.Button, first)
            {
                Width = -1, Height = Height - 8, AlignY = .5f, Padding = home ? 0 : 8, Radius = 8, FontSize = FontSize, Background = 0x00000001, BorderWidth = -1,
                Foreground = LinkColor
            }, home ? "" : Segments[i], Segments[i]).Part("breadcrumbs.crumb");
            if (home)
            {
                // Icon and name in a row of their own; the button has no padding, so the row sits centered in it.
                tree.Add(new(first + 115, Kind.Row, crumb) { Width = -1, Height = Height - 8, Gap = 6, Options = Options.ExcludeSemantics });
                tree.Add(new(first + 118, Kind.Spacer, first + 115) { Width = 2 });
                HomeIcon(tree, first + 116, first + 115, LinkColor);
                tree.Add(new(first + 117, Kind.Text, first + 115) { Width = -1, Height = Height - 8, FontSize = FontSize, Foreground = LinkColor }, Segments[i]).Part("breadcrumbs.crumbText");
                tree.Add(new(first + 119, Kind.Spacer, first + 115) { Width = 2 });
            }
        }
    }

    private void HomeIcon(WidgetTree tree, ulong id, ulong parent, uint color) =>
        tree.Add(new(id, Kind.Path, parent)
        {
            Width = FontSize, Height = FontSize, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = color, Options = Options.ExcludeSemantics
        }, KitIcons.Home).Part("breadcrumbs.home");

    /// <summary>Folds segments while the trail is wider than its space, and unfolds them once there is room again.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!AutoCollapse || Segments.Count < 3 || !canvas.TryGetBounds(first, out var row) || row.Width <= 0) return;
        if (fitLimit != int.MaxValue && row.Width > widthAtFold + 1)
        {
            // More room than when it folded: try the whole trail again (it folds again next frame if it still overflows).
            fitLimit = int.MaxValue;
            widthAtFold = 0;
            Changed?.Invoke();
            return;
        }
        int count = Math.Min(Segments.Count, k_MaxSegments);
        // A segment pushed past the clip has no bounds at all.
        bool fits = canvas.TryGetBounds(Current, out var end) && end.Width > 0 && end.X + end.Width <= row.X + row.Width + .5f;
        int shown = count - hidden.Count;
        if (!fits && shown > 2)
        {
            fitLimit = shown - 1;
            widthAtFold = row.Width;
            countAtFold = count;
            Changed?.Invoke();
        }
    }

    /// <summary>Chooses a segment as if the user did.</summary>
    public void Navigate(int index)
    {
        if (index < 0 || index >= Segments.Count) return;
        if (TrimOnNavigate && index < Segments.Count - 1)
        {
            Segments.RemoveRange(index + 1, Segments.Count - index - 1);
            fitLimit = int.MaxValue;
        }
        Navigated?.Invoke(index);
        Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 128) return false;
        switch (e.Type)
        {
            case EventType.Click when e.Id == More:
            {
                if (hidden.Count == 0 || !canvas.TryGetBounds(More, out var at)) return true;
                var names = new List<string>(hidden.Count);
                foreach (int i in hidden) names.Add(Segments[i]);
                canvas.OpenMenu(More, at.X, at.Y + at.Height + 4, names);
                return true;
            }
            case EventType.Select when e.Id == More:
            {
                int choice = (int)e.Value;
                if (!readOnly && choice >= 0 && choice < hidden.Count) Navigate(hidden[choice]);
                return true;
            }
            case EventType.Click when !readOnly && e.Id >= Crumb(0) && e.Id < Crumb(k_MaxSegments):
                Navigate((int)(e.Id - Crumb(0)));
                return true;
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        TextColor = p.Text;
        LinkColor = p.MutedText;
        SeparatorColor = p.IsDark ? 0x5a6b88ffu : 0xa3adbcffu;
        Changed?.Invoke();
    }
}

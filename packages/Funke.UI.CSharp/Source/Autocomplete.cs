using System;
using System.Collections.Generic;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>
/// A text field that suggests completions while typing, like a search box: matching entries appear in a list under
/// the field with the typed part in bold, and a tap fills the field with one. Entries that start with the text come
/// first, then those that contain it. Suggestions come from a fixed list or a function you provide. Build the field
/// with Build and the list with BuildPopup on an overlay covering the screen; pass every event to HandleEvent and
/// rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 255</c>.
/// </summary>
public sealed class Autocomplete
{
    private const int k_MaxShown = 50;
    private readonly ulong first;
    private readonly PopupAnchor popup = new();
    private readonly List<string> shown = [];
    private string text = "";
    private float popupWidth = 300;

    public Autocomplete(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 256) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((Autocomplete)x).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; if (!value) popup.Open = false; Changed?.Invoke(); } }
    /// <summary>The field shows its text but takes no typing. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; if (value) popup.Open = false; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    public event Action<string>? TextChanged;
    /// <summary>A suggestion was picked, or the field was confirmed with Enter: the text.</summary>
    public event Action<string>? Chosen;

    /// <summary>The entries to suggest from.</summary>
    public List<string> Suggestions { get; } = [];
    /// <summary>Suggestions for the typed text instead of the list, such as from a search index.</summary>
    public Func<string, IEnumerable<string>>? Provider { get; set; }
    public int MaxShown { get; set; } = 6;
    /// <summary>Letters to type before the list opens.</summary>
    public int MinLength { get; set; } = 1;
    // Texts left null follow UiStrings, so they change with the language.
    public string Placeholder { get => placeholder ?? UiStrings.Get("autocomplete.placeholder"); set => placeholder = value; }
    public string Name { get => name ?? UiStrings.Get("autocomplete.name"); set => name = value; }
    public string EmptyText { get => emptyText ?? UiStrings.Get("common.noMatches"); set => emptyText = value; }
    private string? placeholder, name, emptyText;

    public float Height { get; set; } = 52;
    public float RowHeight { get; set; } = 44;
    public float FontSize { get; set; } = 20;
    public uint FieldColor { get; set; } = 0x131a26ff;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;

    public string Text
    {
        get => text;
        set { text = value ?? ""; Refresh(); }
    }
    public bool IsOpen => popup.Open;
    public IReadOnlyList<string> Shown => shown;

    private ulong Field => first;
    private ulong List => first + 1;
    private ulong Row(int i) => first + 16 + (ulong)i;

    public void Close()
    {
        if (!popup.Open) return;
        popup.Open = false;
        Changed?.Invoke();
    }

    private void Refresh()
    {
        shown.Clear();
        var typed = text.Trim();
        if (typed.Length >= MinLength)
        {
            var source = (Provider?.Invoke(typed) ?? Suggestions).ToList();
            var hits = source.Where(s => s.Contains(typed, StringComparison.OrdinalIgnoreCase) && !s.Equals(typed, StringComparison.OrdinalIgnoreCase))
                .OrderBy(s => s.StartsWith(typed, StringComparison.OrdinalIgnoreCase) ? 0 : 1)
                .ThenBy(s => s.Length);
            shown.AddRange(hits.Take(Math.Clamp(MaxShown, 1, k_MaxShown)));
            // Typed out in full there is nothing left to suggest, which is not the same as no match.
            if (shown.Count == 0 && source.Exists(s => s.Equals(typed, StringComparison.OrdinalIgnoreCase))) popup.Open = false;
        }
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
        tree.Add(new(Field, Kind.TextField, parent)
        {
            Height = Height, FontSize = FontSize, Background = FieldColor, Foreground = TextColor, Radius = 12, MaxLength = 200
        }, text, Name, Placeholder).Part("autocomplete.field");
    }

    /// <summary>Adds the open list under <paramref name="overlay"/>, a Stack covering the screen.</summary>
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
        popup.Overlay = overlay;
        if (!popup.Open || text.Trim().Length < MinLength) return;
        var panel = popup.Panel(List, popupWidth, Background, BorderColor);
        panel.Padding = 6;
        panel.Gap = 2;
        panel.Radius = 12;
        tree.Add(panel, "", UiStrings.Get("common.suggestions")).Part("autocomplete.list");
        if (shown.Count == 0)
        {
            tree.Add(new(first + 2, Kind.Text, List) { Height = RowHeight, Padding = 12, FontSize = FontSize * .9f, Foreground = MutedTextColor, Align = TextAlign.Left }, EmptyText).Part("autocomplete.empty");
            return;
        }
        var typed = text.Trim();
        for (int i = 0; i < shown.Count; ++i)
        {
            ulong row = Row(i);
            tree.Add(new(row, Kind.Button, List) { Height = RowHeight, Padding = 0, Radius = 8, Background = 0x00000001, BorderWidth = -1 }, "", shown[i]).Part("autocomplete.row");
            tree.Add(new(Row(i) + 64, Kind.RichText, row)
            {
                WidthPercent = 100, Padding = 12, AlignY = .5f, FontSize = FontSize, Foreground = TextColor, Align = TextAlign.Left,
                Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics
            }, Highlight(shown[i], typed)).Part("autocomplete.rowText");
        }
    }

    // The typed part in bold and the accent color; text that could read as markup is shown plain.
    private string Highlight(string entry, string typed)
    {
        int at = entry.IndexOf(typed, StringComparison.OrdinalIgnoreCase);
        if (at < 0 || entry.Contains('<') || entry.Contains('>')) return entry.Replace("<", "‹").Replace(">", "›");
        return $"{entry[..at]}<b><color=#{AccentColor >> 8:X6}>{entry.Substring(at, typed.Length)}</color></b>{entry[(at + typed.Length)..]}";
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 256) return false;
        if (readOnly) return true;
        switch (e.Type)
        {
            case EventType.Edited when e.Id == Field:
                text = canvas.GetText(Field);
                if (canvas.TryGetBounds(Field, out var field)) popupWidth = field.Width;
                popup.Open = text.Trim().Length >= MinLength;
                TextChanged?.Invoke(text);
                Refresh();
                // Placed for the rows it shows, so a list that opens above the field sits right on top of it.
                popup.Place(canvas, Field, popupWidth, 12 + Math.Max(1, shown.Count) * (RowHeight + 2));
                break;
            case EventType.Submitted when e.Id == Field:
                text = canvas.GetText(Field);
                Close();
                Chosen?.Invoke(text);
                break;
            case EventType.Click when e.Id >= Row(0) && e.Id < Row(shown.Count):
                text = shown[(int)(e.Id - Row(0))];
                canvas.SetText(Field, text);
                popup.Open = false;
                shown.Clear();
                TextChanged?.Invoke(text);
                Chosen?.Invoke(text);
                Changed?.Invoke();
                break;
            case EventType.Cancel when e.Id == List:
                Close();
                break;
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        FieldColor = p.Surface;
        Background = p.Panel;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

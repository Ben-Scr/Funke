using System;
using System.Collections.Generic;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>
/// A field that collects tags as chips, such as labels, recipients or search filters. Type and press Enter or a comma
/// to add a tag; each chip's × removes it, and so does Backspace in the empty field (the last chip). Suggestions from a
/// list or your own function appear under the field like <see cref="Autocomplete"/>'s, without the tags already
/// chosen. <see cref="MaxCount"/> limits how many, <see cref="AllowDuplicates"/> and <see cref="Validate"/> decide
/// which are taken. Build the field with Build and the suggestions with BuildPopup on an overlay covering the screen;
/// pass every event to HandleEvent, call Update every frame and rebuild when Changed fires. It uses the widget keys from
/// <c>firstId</c> up to <c>firstId + 1023</c>.
/// </summary>
public sealed class TagInput
{
    private const int k_MaxTags = 100, k_MaxShown = 50;
    private readonly ulong first;
    private readonly List<string> tags = [];
    private readonly List<string> shown = [];
    private readonly PopupAnchor popup = new();
    private string text = "";
    private bool wasEmpty = true;
    private string notice = "";

    public TagInput(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 1024) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static t => ((TagInput)t).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; if (!value) popup.Open = false; Changed?.Invoke(); } }
    /// <summary>The chips are shown without × and the field is hidden. Code can still change the tags.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; popup.Open = false; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    public event Action<string>? TagAdded;
    public event Action<string>? TagRemoved;
    /// <summary>A typed tag was refused: the text and why (duplicate, full, or the Validate message).</summary>
    public event Action<string, string>? TagRejected;

    public IReadOnlyList<string> Tags => tags;
    /// <summary>What is typed but not yet a tag.</summary>
    public string Text { get => text; set { text = value ?? ""; Refresh(); } }
    /// <summary>The most tags; zero is no limit (100 at most).</summary>
    public int MaxCount { get; set; }
    public bool AllowDuplicates { get; set; }
    /// <summary>Only tags from <see cref="Suggestions"/> (or the Provider) are taken.</summary>
    public bool OnlySuggestions { get; set; }
    /// <summary>Checks a typed tag: null takes it, a message refuses it and shows the message under the field.</summary>
    public Func<string, string?>? Validate { get; set; }
    /// <summary>Changes a typed tag before it is added, such as to lower case.</summary>
    public Func<string, string>? Normalize { get; set; }
    /// <summary>Characters that end a tag while typing, besides Enter.</summary>
    public string Separators { get; set; } = ",;";
    public List<string> Suggestions { get; } = [];
    public Func<string, IEnumerable<string>>? Provider { get; set; }
    public int MaxShown { get; set; } = 6;
    public string Placeholder { get => placeholder ?? UiStrings.Get("tagInput.placeholder"); set => placeholder = value; }
    public string Name { get => name ?? UiStrings.Get("tagInput.name"); set => name = value; }
    private string? placeholder, name;
    public bool IsOpen => popup.Open;
    public IReadOnlyList<string> Shown => shown;

    public float Height { get; set; } = 52;
    public float ChipHeight { get; set; } = 34;
    public float FontSize { get; set; } = 19;
    public float RowHeight { get; set; } = 44;
    public float FieldWidth { get; set; } = 180;
    public uint FieldColor { get; set; } = 0x131a26ff;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint ChipColor { get; set; } = 0x233048ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint ErrorColor { get; set; } = 0xe25c5cff;

    private ulong Box => first + 1;
    /// <summary>The text field's key, for focusing it.</summary>
    public ulong Field => first + 2;
    private ulong List => first + 3;
    private ulong Notice => first + 4;
    private ulong Chip(int i) => first + 16 + (ulong)i * 8;
    private ulong Row(int i) => first + 832 + (ulong)i;

    private bool Full => tags.Count >= (MaxCount > 0 ? Math.Min(MaxCount, k_MaxTags) : k_MaxTags);
    private bool Same(string a, string b) => string.Equals(a, b, StringComparison.OrdinalIgnoreCase);

    /// <summary>Adds a tag as if typed; false when it was refused.</summary>
    public bool Add(string tag)
    {
        string value = Normalize?.Invoke(tag?.Trim() ?? "") ?? tag?.Trim() ?? "";
        if (value.Length == 0) return false;
        string? reason = Full ? (MaxCount == 1 ? UiStrings.Get("tagInput.onlyOne") : UiStrings.Format("tagInput.atMost", Math.Min(MaxCount > 0 ? MaxCount : k_MaxTags, k_MaxTags)))
            : !AllowDuplicates && tags.Exists(t => Same(t, value)) ? UiStrings.Format("tagInput.duplicate", value)
            : OnlySuggestions && !Source(value).Any(s => Same(s, value)) ? UiStrings.Format("tagInput.notAChoice", value)
            : Validate?.Invoke(value);
        if (reason is not null)
        {
            notice = reason;
            TagRejected?.Invoke(value, reason);
            Changed?.Invoke();
            return false;
        }
        if (OnlySuggestions) value = Source(value).First(s => Same(s, value));
        tags.Add(value);
        notice = "";
        TagAdded?.Invoke(value);
        Changed?.Invoke();
        return true;
    }

    public bool Remove(string tag)
    {
        int index = tags.FindIndex(t => t == tag);
        if (index < 0) index = tags.FindIndex(t => Same(t, tag));
        if (index < 0) return false;
        RemoveAt(index);
        return true;
    }

    public void RemoveAt(int index)
    {
        if (index < 0 || index >= tags.Count) return;
        string tag = tags[index];
        tags.RemoveAt(index);
        notice = "";
        TagRemoved?.Invoke(tag);
        Refresh();
    }

    /// <summary>Removes the last tag, as Backspace in the empty field does.</summary>
    public bool RemoveLast()
    {
        if (tags.Count == 0) return false;
        RemoveAt(tags.Count - 1);
        return true;
    }

    public void Clear()
    {
        tags.Clear();
        notice = "";
        Changed?.Invoke();
    }

    public void Close()
    {
        if (!popup.Open) return;
        popup.Open = false;
        Changed?.Invoke();
    }

    private IEnumerable<string> Source(string typed) => Provider?.Invoke(typed) ?? Suggestions;

    // The same matching as Autocomplete: entries that start with the text first, then those that contain it.
    private void Refresh()
    {
        shown.Clear();
        var typed = text.Trim();
        if (typed.Length > 0)
        {
            var hits = Source(typed).Where(s => s.Contains(typed, StringComparison.OrdinalIgnoreCase) && (AllowDuplicates || !tags.Exists(t => Same(t, s))))
                .OrderBy(s => s.StartsWith(typed, StringComparison.OrdinalIgnoreCase) ? 0 : 1)
                .ThenBy(s => s.Length);
            shown.AddRange(hits.Take(Math.Clamp(MaxShown, 1, k_MaxShown)));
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
        tree.Add(new(first, Kind.Column, parent) { Height = -1, Gap = 6 }, "",
            tags.Count == 1 ? UiStrings.Format("tagInput.countOne", Name) : UiStrings.Format("tagInput.count", Name, tags.Count)).Part("tagInput");
        tree.Add(new(Box, Kind.Wrap, first)
        {
            Height = -1, MinHeight = Height, Padding = (Height - ChipHeight) / 2, Gap = 8, Radius = 12, Background = FieldColor, BorderWidth = 1.5f,
            BorderColor = BorderColor
        }).Part("tagInput.box");
        for (int i = 0; i < Math.Min(tags.Count, k_MaxTags); ++i)
        {
            ulong chip = Chip(i);
            tree.Add(new(chip, Kind.Row, Box) { Width = -1, Height = ChipHeight, Gap = 2, Radius = ChipHeight / 2, Background = ChipColor }, "", tags[i])
                .Part("tagInput.tag");
            tree.Add(new(chip + 1, Kind.Text, chip)
            {
                Width = -1, MaxWidth = 260, Height = ChipHeight, Padding = 12, FontSize = FontSize * .9f, Foreground = TextColor,
                Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics
            }, tags[i]).Part("tagInput.tagText");
            if (readOnly) continue;
            tree.Add(new(chip + 2, Kind.Button, chip)
            {
                Width = ChipHeight - 6, Height = ChipHeight - 6, AlignY = .5f, Padding = 0, Radius = (ChipHeight - 6) / 2, Background = 0x00000001,
                BorderWidth = -1
            }, "", UiStrings.Format("tagInput.remove", tags[i])).Part("tagInput.remove");
            tree.Add(new(chip + 3, Kind.Path, chip + 2)
            {
                Width = ChipHeight * .36f, Height = ChipHeight * .36f, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2,
                BorderColor = MutedTextColor, Options = Options.ExcludeSemantics
            }, KitIcons.Close).Part("tagInput.removeGlyph");
            tree.Add(new(chip + 4, Kind.Spacer, chip) { Width = 3 });
        }
        if (!readOnly && !Full)
            tree.Add(new(Field, Kind.TextField, Box)
            {
                Width = FieldWidth, Height = ChipHeight, Padding = 6, FontSize = FontSize, Foreground = TextColor, Background = 0x00000001, BorderWidth = -1,
                Radius = -1, MaxLength = 120
            }, text, Name, tags.Count == 0 ? Placeholder : "").Part("tagInput.field");
        if (notice.Length > 0)
            tree.Add(new(Notice, Kind.Text, first) { Height = -1, FontSize = FontSize * .8f, Foreground = ErrorColor, Align = TextAlign.Left, Overflow = TextOverflow.Wrap },
                notice).Part("tagInput.notice");
    }

    /// <summary>Adds the open suggestion list under <paramref name="overlay"/>, a Stack covering the screen.</summary>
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
        if (!popup.Open || readOnly || shown.Count == 0) return;
        var panel = popup.Panel(List, popupWidth, Background, BorderColor);
        panel.Padding = 6;
        panel.Gap = 2;
        panel.Radius = 12;
        tree.Add(panel, "", UiStrings.Get("common.suggestions")).Part("tagInput.popup");
        var typed = text.Trim();
        for (int i = 0; i < Math.Min(shown.Count, k_MaxShown); ++i)
        {
            ulong row = Row(i);
            tree.Add(new(row, Kind.Button, List) { Height = RowHeight, Padding = 0, Radius = 8, Background = 0x00000001, BorderWidth = -1 }, "", shown[i])
                .Part("tagInput.suggestion");
            tree.Add(new(Row(i) + 64, Kind.RichText, row)
            {
                WidthPercent = 100, Padding = 12, AlignY = .5f, FontSize = FontSize, Foreground = TextColor, Align = TextAlign.Left,
                Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics
            }, Highlight(shown[i], typed)).Part("tagInput.suggestionText");
        }
    }

    private float popupWidth = 300;

    private string Highlight(string entry, string typed)
    {
        int at = entry.IndexOf(typed, StringComparison.OrdinalIgnoreCase);
        if (at < 0 || entry.Contains('<') || entry.Contains('>')) return entry.Replace("<", "‹").Replace(">", "›");
        return $"{entry[..at]}<b><color=#{AccentColor >> 8:X6}>{entry.Substring(at, typed.Length)}</color></b>{entry[(at + typed.Length)..]}";
    }

    // Splits typed text at the separators: everything before the last one becomes tags, the rest stays typed.
    private void Commit(WidgetCanvas canvas, string raw, bool all)
    {
        var parts = raw.Split(Separators.ToCharArray());
        int whole = all ? parts.Length : parts.Length - 1;
        for (int i = 0; i < whole; ++i) Add(parts[i]);
        text = all ? "" : parts[^1].TrimStart();
        popup.Open = !all && text.Length > 0;
        if (!Full) canvas.SetText(Field, text);
        Refresh();
    }

    /// <summary>Removes the last chip on Backspace in the empty field; call every frame.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        bool focused = canvas.FocusedField == Field;
        // Only a field that was empty before the key: the Backspace that empties it must not take a chip as well.
        if (focused && enabled && !readOnly && text.Length == 0 && wasEmpty && KitKeys.Down(KeyCode.Backspace)) RemoveLast();
        wasEmpty = text.Length == 0;
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 1024) return false;
        if (readOnly) return true;
        switch (e.Type)
        {
            case EventType.Edited when e.Id == Field:
            {
                string raw = canvas.GetText(Field);
                if (raw.IndexOfAny(Separators.ToCharArray()) >= 0) { Commit(canvas, raw, false); break; }
                text = raw;
                if (notice.Length > 0 && text.Length > 0) notice = "";
                if (canvas.TryGetBounds(Box, out var box)) popupWidth = box.Width;
                popup.Open = text.Trim().Length > 0;
                Refresh();
                popup.Place(canvas, Box, popupWidth, 12 + Math.Max(1, shown.Count) * (RowHeight + 2));
                break;
            }
            case EventType.Submitted when e.Id == Field:
                Commit(canvas, canvas.GetText(Field), true);
                popup.Open = false;
                canvas.SetFocus(Field);
                break;
            case EventType.Click when e.Id >= Row(0) && e.Id < Row(Math.Min(shown.Count, k_MaxShown)):
            {
                string chosen = shown[(int)(e.Id - Row(0))];
                popup.Open = false;
                text = "";
                Add(chosen);
                if (!Full) { canvas.SetText(Field, ""); canvas.SetFocus(Field); }
                Refresh();
                break;
            }
            case EventType.Click when e.Id >= Chip(0) && e.Id < Chip(k_MaxTags) && (e.Id - Chip(0)) % 8 == 2:
                RemoveAt((int)((e.Id - Chip(0)) / 8));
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
        ChipColor = p.IsDark ? 0x2e3e5aff : 0xdde3ecff;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

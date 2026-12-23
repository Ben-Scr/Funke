using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>A button revealed behind a swiped row.</summary>
public sealed record SwipeAction(string Key, string Label, uint Color, string Icon = "")
{
    /// <summary>Swiping the row far enough runs this action without a tap, like "Delete" in a mail app. Only the
    /// action nearest the edge it is revealed from counts.</summary>
    public bool FullSwipe { get; init; }
}

/// <summary>
/// List rows that slide sideways to reveal action buttons: swipe left for the trailing actions (such as Delete), right
/// for the leading ones (such as Archive). A row that is swiped open stays open until it is tapped, swiped back or
/// another row opens. The rows can sit in any list, also in a scroll view: a sideways swipe holds the list still.
/// Build each row with BuildRow inside a WidgetView's Build, pass every event to HandleEvent, call Update every frame
/// and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 2^28</c>.
/// </summary>
public sealed class SwipeRows
{
    private sealed class Row
    {
        public int Slot;
        public float Offset, Target, Width = 400, Leading, Trailing;
        public IReadOnlyList<SwipeAction> Before = [], After = [];
    }

    private const int k_KeysPerRow = 16, k_MaxActions = 4;
    private const ulong k_Range = 0x1000_0000;
    private readonly ulong first;
    private readonly Dictionary<string, Row> rows = [];
    private readonly Dictionary<int, string> slots = [];
    private int nextSlot;
    private double clock;
    // The row under the finger and what the gesture turned out to be.
    private string? active;
    private float startX, startY, startOffset;
    private bool decided, swiping, suppressClick;

    public SwipeRows(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - k_Range) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((SwipeRows)x).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Rows cannot be swiped open. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>An action was chosen: the row's key and the action's key.</summary>
    public event Action<string, string>? ActionInvoked;

    public float ActionWidth { get; set; } = 92;
    public float FontSize { get; set; } = 18;
    public uint TextColor { get; set; } = 0xffffffff;

    /// <summary>The row that is swiped open, or null.</summary>
    public string? OpenRow { get; private set; }

    public void Close()
    {
        if (OpenRow is not null && rows.TryGetValue(OpenRow, out var row)) row.Target = 0;
        OpenRow = null;
    }

    /// <summary>Forgets a row that left the list, so its keys can be used again.</summary>
    public void Forget(string key)
    {
        if (!rows.Remove(key, out var row)) return;
        slots.Remove(row.Slot);
        if (OpenRow == key) OpenRow = null;
    }

    private Row RowFor(string key)
    {
        if (rows.TryGetValue(key, out var row)) return row;
        while (slots.ContainsKey(nextSlot)) nextSlot = (nextSlot + 1) % (int)(k_Range / k_KeysPerRow);
        row = new Row { Slot = nextSlot };
        slots[nextSlot] = key;
        rows[key] = row;
        nextSlot = (nextSlot + 1) % (int)(k_Range / k_KeysPerRow);
        return row;
    }

    private ulong Key(int slot, int part) => first + (ulong)slot * k_KeysPerRow + (ulong)part;

    /// <summary>Adds a swipeable row under <paramref name="parent"/>. <paramref name="shape"/> gives its size, corner
    /// radius and background (its key and type are replaced); <paramref name="content"/> fills the row's face.</summary>
    public void BuildRow(WidgetTree tree, ulong parent, string key, Widget shape, ContentBuilder content,
        IReadOnlyList<SwipeAction>? trailing = null, IReadOnlyList<SwipeAction>? leading = null)
    {
        int start = tree.Count;
        BuildRowCore(tree, parent, key, shape, content, trailing, leading);
        tree.ApplyStyles(start, styles);
        // Read-only is the container's alone: the controls inside are the app's.
        tree.ApplyState(start, enabled, false);
    }

    private void BuildRowCore(WidgetTree tree, ulong parent, string key, Widget shape, ContentBuilder content,
        IReadOnlyList<SwipeAction>? trailing = null, IReadOnlyList<SwipeAction>? leading = null)
    {
        ArgumentNullException.ThrowIfNull(tree);
        ArgumentNullException.ThrowIfNull(content);
        var row = RowFor(key);
        row.After = trailing ?? [];
        row.Before = leading ?? [];
        if (row.After.Count > k_MaxActions || row.Before.Count > k_MaxActions)
            throw new ArgumentException($"A row takes at most {k_MaxActions} actions on each side.");
        row.Trailing = row.After.Count * ActionWidth;
        row.Leading = row.Before.Count * ActionWidth;
        ulong frame = Key(row.Slot, 0), face = Key(row.Slot, 1);
        uint background = shape.Background == 0 ? 0x1a2232ffu : shape.Background;
        shape.Id = frame;
        shape.Parent = parent;
        shape.Type = Kind.Stack;
        shape.Background = 0;
        shape.Options |= Options.PointerEvents | Options.ClipChildren;
        tree.Add(shape).Part("swipeRows.row");
        // The actions are only there while the row is moved, so nothing shows through a translucent face.
        bool shown = row.Offset != 0 || row.Target != 0 || active == key;
        if (shown && row.After.Count > 0) AddActions(tree, row, frame, row.After, false);
        if (shown && row.Before.Count > 0) AddActions(tree, row, frame, row.Before, true);
        tree.Add(new(face, Kind.Stack, frame) { X = row.Offset, Background = background, Radius = shape.Radius }).Part("swipeRows.face");
        content(tree, face);
    }

    private void AddActions(WidgetTree tree, Row row, ulong frame, IReadOnlyList<SwipeAction> actions, bool leading)
    {
        ulong strip = Key(row.Slot, leading ? 2 : 3);
        // As wide as the part the face uncovers; zero would fill the row.
        tree.Add(new(strip, Kind.Row, frame) { Width = Math.Max(1, leading ? row.Offset : -row.Offset), AlignX = leading ? 0 : 1 });
        for (int i = 0; i < actions.Count; ++i)
        {
            var action = actions[i];
            ulong button = Key(row.Slot, (leading ? 4 : 8) + i);
            tree.Add(new(button, Kind.Button, strip)
            {
                Weight = 1, Padding = 4, Radius = -1, BorderWidth = -1, Background = action.Color, Foreground = TextColor,
                FontSize = FontSize, Style = FontStyle.Bold
            }, action.Icon.Length > 0 ? $"{action.Icon}\n{action.Label}" : action.Label, action.Label).Part("swipeRows.action");
        }
    }

    /// <param name="seconds">The frame time; negative measures it.</param>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref clock, seconds);
        // A click to swallow comes in the same frame as the release that caused it.
        suppressClick = false;
        if (active is not null && (!enabled || !rows.TryGetValue(active, out var held) || !Ui.Exists(canvas, Key(held.Slot, 0))))
        {
            // The release never comes: the row slides shut.
            if (swiping && rows.TryGetValue(active, out held)) held.Target = 0;
            if (swiping && OpenRow == active) OpenRow = null;
            active = null;
            swiping = false;
        }
        foreach (var (key, row) in rows)
        {
            if (canvas.TryGetBounds(Key(row.Slot, 0), out var bounds) && bounds.Width > 0) row.Width = bounds.Width;
            if (active == key && swiping) continue;
            if (row.Offset == row.Target) continue;
            float next = row.Offset + (row.Target - row.Offset) * Math.Min(1, dt * 16);
            if (MathF.Abs(next - row.Target) < .5f) next = row.Target;
            bool settled = next == row.Target;
            row.Offset = next;
            Move(canvas, row);
            // Opening shows the actions and closing hides them, both by a rebuild.
            if (settled && row.Target == 0) Changed?.Invoke();
        }
    }

    private void Move(WidgetCanvas canvas, Row row)
    {
        Ui.Place(canvas, Key(row.Slot, 1), x: row.Offset);
        float trailing = Math.Max(0, -row.Offset), leading = Math.Max(0, row.Offset);
        if (Ui.Exists(canvas, Key(row.Slot, 3)))
        {
            var strip = canvas.GetGeometry(Key(row.Slot, 3));
            strip.Width = Math.Max(1, trailing);
            canvas.SetGeometry(Key(row.Slot, 3), strip);
        }
        if (Ui.Exists(canvas, Key(row.Slot, 2)))
        {
            var strip = canvas.GetGeometry(Key(row.Slot, 2));
            strip.Width = Math.Max(1, leading);
            canvas.SetGeometry(Key(row.Slot, 2), strip);
        }
    }

    private (string Key, Row Row, int Part)? Owner(ulong id)
    {
        if (id < first || id >= first + k_Range) return null;
        int slot = (int)((id - first) / k_KeysPerRow);
        if (!slots.TryGetValue(slot, out var key)) return null;
        return (key, rows[key], (int)((id - first) % k_KeysPerRow));
    }

    /// <summary>Also returns true for a click that ends a swipe or closes an open row, so the row's own content
    /// does not react to it.</summary>
    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Type == EventType.Click && suppressClick)
        {
            suppressClick = false;
            return true;
        }
        var owner = Owner(e.Id);
        if (owner is not { } hit) return false;
        var (key, row, part) = hit;
        switch (e.Type)
        {
            case EventType.PointerDown when part == 0 && !readOnly:
                active = key;
                startX = e.X;
                startY = e.Y;
                startOffset = row.Offset;
                decided = swiping = false;
                return true;
            case EventType.PointerMove when part == 0 && active == key:
            {
                float dx = e.X - startX, dy = e.Y - startY;
                if (!decided && MathF.Max(MathF.Abs(dx), MathF.Abs(dy)) > 6)
                {
                    decided = true;
                    swiping = MathF.Abs(dx) > MathF.Abs(dy) && (row.Trailing > 0 || row.Leading > 0 || startOffset != 0);
                    if (swiping)
                    {
                        canvas.ClaimPointer(e.Id);
                        if (OpenRow is not null && OpenRow != key) Close();
                        Changed?.Invoke();
                    }
                }
                if (!swiping) return true;
                float offset = startOffset + dx;
                // Past the actions the row follows the finger with resistance, unless a full swipe action waits there.
                float min = -(FullSwipeAction(row, false) is not null ? row.Width : row.Trailing);
                float max = FullSwipeAction(row, true) is not null ? row.Width : row.Leading;
                if (offset < min) offset = min - MathF.Sqrt(min - offset) * 3;
                if (offset > max) offset = max + MathF.Sqrt(offset - max) * 3;
                row.Offset = row.Target = offset;
                Move(canvas, row);
                return true;
            }
            case EventType.PointerUp when part == 0 && active == key:
            {
                active = null;
                if (!swiping)
                {
                    // A tap on an open row's face closes it instead of acting on its content.
                    if (row.Offset != 0 && canvas.TryGetBounds(Key(row.Slot, 1), out var face) && face.Contains(e.X, e.Y))
                    {
                        suppressClick = true;
                        row.Target = 0;
                        OpenRow = null;
                    }
                    return true;
                }
                swiping = false;
                suppressClick = true;
                Settle(key, row);
                return true;
            }
            case EventType.Click when part >= 4 && !readOnly:
            {
                bool leading = part < 8;
                var actions = leading ? row.Before : row.After;
                int index = part - (leading ? 4 : 8);
                if (index < actions.Count)
                {
                    row.Target = 0;
                    OpenRow = null;
                    ActionInvoked?.Invoke(key, actions[index].Key);
                }
                return true;
            }
            default:
                return true;
        }
    }

    private static SwipeAction? FullSwipeAction(Row row, bool leading)
    {
        var actions = leading ? row.Before : row.After;
        if (actions.Count == 0) return null;
        var edge = leading ? actions[0] : actions[^1];
        return edge.FullSwipe ? edge : null;
    }

    private void Settle(string key, Row row)
    {
        float share = row.Offset / Math.Max(1, row.Width);
        var full = FullSwipeAction(row, share > 0);
        if (full is not null && MathF.Abs(share) > .6f)
        {
            row.Target = share > 0 ? row.Width : -row.Width;
            // Still open for an app that keeps the row, so Close brings it back.
            OpenRow = key;
            ActionInvoked?.Invoke(key, full.Key);
            Changed?.Invoke();
            return;
        }
        if (row.Offset < -row.Trailing / 2 && row.Trailing > 0) { row.Target = -row.Trailing; OpenRow = key; }
        else if (row.Offset > row.Leading / 2 && row.Leading > 0) { row.Target = row.Leading; OpenRow = key; }
        else { row.Target = 0; if (OpenRow == key) OpenRow = null; }
        Changed?.Invoke();
    }
}

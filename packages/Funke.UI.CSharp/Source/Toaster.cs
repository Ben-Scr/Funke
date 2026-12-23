using System;
using System.Collections.Generic;
using System.Linq;

namespace Funke.UI.Widgets;

public enum ToastKind { Info, Success, Warning, Error }
public enum ToastPosition { Bottom, Top }

/// <summary>
/// Short messages that pop up at the bottom or top of the screen and go away by themselves, like "Saved" or
/// "Message deleted · Undo". Each can carry one action button. A sideways swipe or the × dismisses one early, and the
/// timer waits while a finger rests on it. Build it last inside a WidgetView's Build with a Stack covering the screen
/// as the overlay, pass every event to HandleEvent, call Update every frame and rebuild when Changed fires. It uses the
/// widget keys from <c>firstId</c> up to <c>firstId + 2047</c>.
/// </summary>
public sealed class Toaster
{
    private sealed class Toast
    {
        public int Id, Slot;
        public string Text = "", Action = "";
        public Action? OnAction;
        public ToastKind Kind;
        public float Left;
        public bool Held;
    }

    private const int k_Slots = 120, k_KeysPerSlot = 16;
    private readonly ulong first;
    private readonly List<Toast> toasts = [];
    private int nextId = 1, nextSlot;
    private double clock;

    public Toaster(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 2048) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static t => ((Toaster)t).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the toasts' parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>A toast went away: its id, and whether its action was used.</summary>
    public event Action<int, bool>? Dismissed;

    public ToastPosition Position { get; set; } = ToastPosition.Bottom;
    /// <summary>Distance from the screen edge.</summary>
    public float Margin { get; set; } = 32;
    public float MaxWidth { get; set; } = 620;
    public int MaxVisible { get; set; } = 3;
    public float FontSize { get; set; } = 21;
    /// <summary>Default seconds a toast stays; Show can override it.</summary>
    public float Seconds { get; set; } = 3.5f;
    public bool ShowClose { get; set; } = true;
    public uint Background { get; set; } = 0x0d1219f2;
    /// <summary>Glass toasts: the screen behind shows through, blurred and bent at the edges (see Widget.BackdropBlur).
    /// Give Background a low alpha so it tints the glass rather than covering it.</summary>
    public float BackdropBlur { get; set; }
    public float Refraction { get; set; }
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint BorderColor { get; set; } = 0x2c3a50ff;
    public uint ActionColor { get; set; } = 0x45c8aeff;
    public uint SuccessColor { get; set; } = 0x45c8aeff;
    public uint WarningColor { get; set; } = 0xf2c14eff;
    public uint ErrorColor { get; set; } = 0xe25c5cff;
    public uint InfoColor { get; set; } = 0x6cb4ffff;

    public int Count => toasts.Count;
    public IEnumerable<string> Messages => toasts.Select(t => t.Text);

    /// <summary>Shows a message and returns its id. With <paramref name="action"/> it gets a button that runs
    /// <paramref name="onAction"/> and dismisses it. Zero or negative <paramref name="seconds"/> keeps it until dismissed.</summary>
    public int Show(string text, ToastKind kind = ToastKind.Info, string? action = null, Action? onAction = null, float? seconds = null)
    {
        // Toasts that stay keep their slot, and with it their widget keys.
        for (int i = 0; i < k_Slots && toasts.Exists(t => t.Slot == nextSlot); ++i) nextSlot = (nextSlot + 1) % k_Slots;
        var toast = new Toast
        {
            Id = nextId++, Slot = nextSlot, Text = text ?? "", Kind = kind, Action = action ?? "", OnAction = onAction,
            Left = seconds ?? Seconds
        };
        nextSlot = (nextSlot + 1) % k_Slots;
        toasts.Add(toast);
        // The oldest ones make room.
        while (toasts.Count > Math.Max(1, MaxVisible)) Remove(toasts[0], false);
        Changed?.Invoke();
        return toast.Id;
    }

    public bool Dismiss(int id)
    {
        var toast = toasts.Find(t => t.Id == id);
        if (toast is null) return false;
        Remove(toast, false);
        Changed?.Invoke();
        return true;
    }

    public void DismissAll()
    {
        foreach (var toast in toasts.ToList()) Remove(toast, false);
        Changed?.Invoke();
    }

    private void Remove(Toast toast, bool acted)
    {
        toasts.Remove(toast);
        Dismissed?.Invoke(toast.Id, acted);
    }

    private ulong Key(int slot, int part) => first + 8 + (ulong)slot * k_KeysPerSlot + (ulong)part;

    private uint Tint(ToastKind kind) => kind switch
    {
        ToastKind.Success => SuccessColor, ToastKind.Warning => WarningColor, ToastKind.Error => ErrorColor, _ => InfoColor
    };

    private static string Icon(ToastKind kind) => kind switch
    {
        ToastKind.Success => "✓", ToastKind.Warning => "!", ToastKind.Error => "✕", _ => "i"
    };

    public void Build(WidgetTree tree, ulong overlay)
    {
        ArgumentNullException.ThrowIfNull(tree);
        int start = tree.Count;
        BuildCore(tree, overlay);
        tree.ApplyStyles(start, styles);
    }

    private void BuildCore(WidgetTree tree, ulong overlay)
    {
        if (toasts.Count == 0) return;
        bool top = Position == ToastPosition.Top;
        tree.Add(new(first, Kind.Column, overlay)
        {
            Width = 0, MaxWidth = MaxWidth, Height = -1, AlignX = .5f, AlignY = top ? 0 : 1, Y = top ? Margin : -Margin, Gap = 10,
            Padding = 12, ZIndex = 4000
        }).Part("toaster");
        // The newest toast sits nearest the edge.
        var order = top ? Enumerable.Reverse(toasts) : toasts;
        foreach (var toast in order)
        {
            uint tint = Tint(toast.Kind);
            ulong card = Key(toast.Slot, 0);
            tree.Add(new(card, Kind.Row, first)
            {
                Height = -1, MinHeight = 60, Padding = 10, Gap = 12, Radius = 16, Background = Background, BorderWidth = 1.5f,
                BorderColor = BorderColor, ShadowColor = 0x00000090, ShadowBlur = 22, ShadowY = 8, BackdropBlur = BackdropBlur, Refraction = Refraction,
                Options = Options.Animated | Options.PointerEvents
            }, "", toast.Text).Part(toast.Kind switch
            {
                ToastKind.Success => "toaster.toast toaster.toast.success", ToastKind.Warning => "toaster.toast toaster.toast.warning",
                ToastKind.Error => "toaster.toast toaster.toast.error", _ => "toaster.toast toaster.toast.info"
            });
            tree.Add(new(Key(toast.Slot, 1), Kind.Text, card)
            {
                Width = 30, Height = 30, AlignY = .5f, Radius = 15, FontSize = FontSize * .8f, Style = FontStyle.Bold,
                Background = Ui.Fade(tint, 0x33), Foreground = tint, Options = Options.ExcludeSemantics
            }, Icon(toast.Kind)).Part("toaster.icon");
            tree.Add(new(Key(toast.Slot, 2), Kind.Text, card)
            {
                Height = -1, AlignY = .5f, FontSize = FontSize, Overflow = TextOverflow.Wrap, Align = TextAlign.Left, Foreground = TextColor
            }, toast.Text).Part("toaster.text");
            if (toast.Action.Length > 0)
                tree.Add(new(Key(toast.Slot, 3), Kind.Button, card)
                {
                    Width = -1, Height = 40, AlignY = .5f, Padding = 14, Radius = 10, FontSize = FontSize, Style = FontStyle.Bold,
                    Background = 0x00000001, BorderWidth = -1, Foreground = ActionColor
                }, toast.Action).Part("button.ghost toaster.action");
            if (ShowClose)
                tree.Add(new(Key(toast.Slot, 4), Kind.Button, card)
                {
                    Width = 36, Height = 36, AlignY = .5f, Padding = 0, Radius = 18, FontSize = FontSize, Background = 0x00000001,
                    BorderWidth = -1, Foreground = Ui.Fade(TextColor, 0x99)
                }, "×", UiStrings.Get("common.dismiss")).Part("toaster.close");
        }
    }

    /// <param name="seconds">The frame time; negative measures it.</param>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        float dt = Ui.Step(ref clock, seconds);
        bool changed = false;
        foreach (var toast in toasts.ToList())
        {
            // Held toasts wait; toasts shown without a time stay until dismissed.
            if (toast.Held || toast.Left <= 0) continue;
            toast.Left -= dt;
            if (toast.Left <= 0)
            {
                Remove(toast, false);
                changed = true;
            }
        }
        if (changed) Changed?.Invoke();
    }

    private Toast? Owner(ulong id)
    {
        if (id < first + 8 || id >= first + 8 + k_Slots * k_KeysPerSlot) return null;
        int slot = (int)((id - first - 8) / k_KeysPerSlot);
        return toasts.Find(t => t.Slot == slot);
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        var toast = Owner(e.Id);
        if (toast is null) return e.Id >= first && e.Id < first + 2048;
        int part = (int)((e.Id - first - 8) % k_KeysPerSlot);
        switch (e.Type)
        {
            case EventType.Click when part == 3:
                Remove(toast, true);
                toast.OnAction?.Invoke();
                Changed?.Invoke();
                break;
            case EventType.Click when part == 4:
                Remove(toast, false);
                Changed?.Invoke();
                break;
            case EventType.PointerDown when part == 0:
                toast.Held = true;
                break;
            case EventType.PointerUp when part == 0:
                toast.Held = false;
                break;
            case EventType.Swipe when part == 0 && MathF.Abs(e.X) > MathF.Abs(e.Y):
                Remove(toast, false);
                Changed?.Invoke();
                break;
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.IsDark ? 0x0d1219f2u : Ui.Fade(p.Panel, 0xf5);
        TextColor = p.Text;
        BorderColor = p.Border;
        ActionColor = p.Accent;
        Changed?.Invoke();
    }
}

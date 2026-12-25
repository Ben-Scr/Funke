using System;
using System.Collections.Generic;
using Funke;
using Funke.UI.Widgets;

/// <summary>A place on its parent. AX and AY pin it: 0 is left or top, 0.5 the middle, 1 right or bottom. X and Y move it from there.</summary>
public readonly record struct At(float X, float Y, float W, float H, float AX = 0f, float AY = 0f);

/// <summary>One screen layer on the pixel grid of the picture: two units are one pixel of the town, whatever the window size. Keep places and sizes even.
/// Subclasses put their widgets down in Layout; Redraw asks for a new one.</summary>
public abstract class PixelView : WidgetView
{
    public const float Px = 2f;
    protected readonly UiArt Art;
    protected readonly Bindings Bind = new();
    private WidgetTree m_Tree = null!;
    private int m_Size;
    private ulong m_Focus, m_Home, m_At;                            // waits for the ring, where the ring goes back to, and where it is
    private readonly Dictionary<ulong, Action> m_Clicks = new();
    private int m_FocusWait;
    private bool m_Appears;
    private static bool s_Keys;
    /// <summary>While set, only this view answers to the menu keys. The mouse reaches all of them.</summary>
    protected static PixelView? Front { get; set; }
    [ResetOnPlay] private static void Forget() { Front = null; s_Keys = false; }
    protected static ulong Root => Id("root");

    protected PixelView(UiArt art, int order) : base(WidgetCanvas.Mount())
    {
        Art = art; Canvas.SortOrder = order; Canvas.Visible = false;
        Canvas.SetTheme(new Theme { Surface = Look.Button, Foreground = Look.Paper, Accent = Look.Teal, Hover = 0x4a3f86ff, Pressed = Look.Ink, Focus = Look.Teal, FontSize = 16, Radius = 0, BorderWidth = 0, Transition = 0.08f });
    }

    protected abstract void Layout();
    protected sealed override void Build(WidgetTree tree) { m_Tree = tree; Bind.Clear(); Add(new(Root, Kind.Stack)); Layout(); }
    protected override void OnEvent(WidgetEvent e) => Bind.Handle(Canvas, e);
    public void Redraw() => Invalidate();

    public bool Shown => Canvas.Visible;
    public virtual void Show(bool on)
    {
        if (on == Canvas.Visible) return;
        Canvas.Visible = on; Canvas.Interactable = on; if (!on) return;
        Redraw(); m_Appears = true;
    }

    /// <summary>Once per frame.</summary>
    public virtual void Tick()
    {
        int size = PixelCamera.Current is { } c ? c.PixelSize : 2;
        if (size != m_Size) { m_Size = size; Canvas.Scaling = new CanvasScaling(ScaleMode.Fixed, size / Px); Redraw(); }
        if (!Shown) return;
        Update(); Bind.Update(Canvas);
        if (m_Appears)                                               // only now the widgets are there
        {
            m_Appears = false; Canvas.Animate(Root, new WidgetAnimation { To = new WidgetPose { Opacity = 0f }, Duration = 0f, Channels = AnimationChannels.Opacity });
            Canvas.Animate(Root, new WidgetAnimation { Duration = 0.16f, Channels = AnimationChannels.Opacity });
        }
        if (Front != null && Front != this) { if (Canvas.Focused != 0) { m_Focus = m_Home; Canvas.SetFocus(0); } return; }
        Vector2 way = FocusMap.Pressed; bool keys = way != Vector2.Zero || Input.GetKeyDown(KeyCode.Tab);
        if (keys && !s_Keys) { s_Keys = true; m_FocusWait = 1; }         // the first key only brings the ring
        else if (way != Vector2.Zero && m_At != 0) { m_Focus = FocusMap.Next(Canvas, m_Clicks.Keys, m_At, way); m_FocusWait = 1; }
        else if (m_Focus == 0) m_At = Canvas.Focused;
        if (Input.GetMouseButtonDown(MouseButton.Left)) s_Keys = false;
        if (Input.GetKeyDown(KeyCode.Escape) && m_Focus == 0) { m_Focus = m_Home; m_FocusWait = 1; }
        if (m_Focus != 0 && !s_Keys && (Input.GetKeyDown(KeyCode.Enter) || Input.GetGamepadButtonDown(GamepadButton.A)) && m_Clicks.TryGetValue(m_Focus, out Action? go)) { m_Focus = 0; go(); return; }
        // The ring is of no use to a mouse: it waits until keys are used, and a frame longer, because the key that opens a page also clears the focus.
        if (m_Focus != 0 && --m_FocusWait < 0 && s_Keys) { Canvas.SetFocus(m_Focus); m_At = m_Focus; m_Focus = 0; }
    }
    public void Focus(string name) { m_Focus = m_Home = Id(name); m_FocusWait = 1; }
    /// <summary>The ring goes away until the next arrow key.</summary>
    protected void Unfocus() { s_Keys = false; if (Canvas.Focused != 0) Canvas.SetFocus(0); }

    // ---- widgets
    public static ulong Id(string name) => Ids.Of(name);
    public ulong Add(Widget w, string text = "", string name = "") { m_Tree.Add(w, text, name); return w.Id; }
    public static Widget Make(ulong parent, string name, Kind kind, At at) => new(Id(name), kind, parent) { X = at.X, Y = at.Y, Width = at.W, Height = at.H, AlignX = at.AX, AlignY = at.AY, Radius = -1f };

    public ulong Area(ulong parent, string name, At at) => Add(Make(parent, name, Kind.Stack, at));
    public ulong Tile(ulong parent, string name, At at, uint color) => Add(Make(parent, name, Kind.Stack, at) with { Background = color });
    /// <summary>A panel with a hard edge and a hard shadow.</summary>
    public ulong Plate(ulong parent, string name, At at, uint color = Look.Panel, uint edge = Look.Line) =>
        Add(Make(parent, name, Kind.Stack, at) with { Background = color, BorderWidth = Px, BorderColor = edge, ShadowColor = 0x0d0b1a90, ShadowX = Px, ShadowY = Px * 2f });
    public ulong Picture(ulong parent, string name, At at, Texture? picture, uint tint = Look.Paper | 0xffffff00) => Add(Make(parent, name, Kind.Image, at) with { Texture = picture?.UUID ?? 0, Background = picture == null ? 1u : tint });
    /// <summary>A letter is as wide as it is high. Multiples of 16 stay sharp.</summary>
    public ulong Text(ulong parent, string name, string text, float size, uint color, At at, TextAlign align = TextAlign.Left, bool edge = false, bool wrap = false) =>
        Add(Make(parent, name, Kind.Text, at with { Y = at.Y - size * 0.09f, H = wrap ? at.H : size * 1.5f }) with { FontSize = size, Foreground = color, Align = align, Font = Art.Font, Overflow = wrap ? TextOverflow.Wrap : TextOverflow.Clip, TextOutline = edge ? Px : 0f, TextOutlineColor = Look.Fade(Look.Ink, (color & 255u) / 255f) }, text);

    /// <summary>Yellow is the one way on of a screen.</summary>
    public ulong Button(ulong parent, string name, string label, At at, Action click, uint color = Look.Button, float size = 16f, bool bare = false)
    {
        ulong id = Id(name); m_Clicks[id] = () => { Sfx.Play("UiOk", 0.7f); click(); }; Bind.On(id, e => { if (e.Type == EventType.Click) m_Clicks[id](); });
        if (bare) return Add(Make(parent, name, Kind.Button, at) with { Background = 0x00000001u }, "", name);
        ulong b = Add(Make(parent, name, Kind.Button, at) with { Background = color, BorderWidth = Px, BorderColor = color is Look.Button or Look.Off ? Look.Line : Look.Paper, ShadowColor = 0x0d0b1ab0, ShadowY = Px * 2f }, "", label == "" ? name : label);
        if (label != "") Text(b, name + "/label", label, size, Look.On(color), new At(0f, MathF.Round((at.H - size) * 0.5f / Px) * Px, at.W, size), TextAlign.Center); return b;
    }
    /// <summary>Moves a widget away from its place, without a new layout.</summary>
    protected void Pose(string name, float x, float y, float opacity = 1f) => Canvas.Animate(Id(name), new WidgetAnimation { To = new WidgetPose { X = x, Y = y, Opacity = opacity }, Duration = 0f, Channels = AnimationChannels.X | AnimationChannels.Y | AnimationChannels.Opacity });
}

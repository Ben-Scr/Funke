using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>What a <see cref="CameraView"/> shows: a camera rendering into a texture (<see cref="CameraTextureSource"/>)
/// or a source of your own (a test double, a texture you render yourself).</summary>
public interface ICameraSource
{
    /// <summary>The texture the picture is in; it updates in place. 0 while there is none.</summary>
    ulong Texture { get; }
    int Width { get; }
    int Height { get; }
    /// <summary>Asks for a new pixel size; the view calls it when its own size on screen changes.</summary>
    void Resize(int width, int height);
    /// <summary>The 2D world point at a picture point (0..1, origin top-left); false for 3D cameras.</summary>
    bool TryViewportToWorld(Vector2 viewportPoint, out Vector2 world);
    /// <summary>The 3D ray through a picture point (0..1, origin top-left); false for 2D cameras.</summary>
    bool TryViewportPointToRay(Vector2 viewportPoint, out Ray ray);
}

/// <summary>A camera's <see cref="CameraTexture"/> as a camera view's source.</summary>
public sealed class CameraTextureSource(CameraTexture texture) : ICameraSource
{
    public CameraTexture CameraTexture { get; } = texture ?? throw new ArgumentNullException(nameof(texture));
    public ulong Texture => CameraTexture.TextureId;
    public int Width => CameraTexture.Width;
    public int Height => CameraTexture.Height;
    public void Resize(int width, int height) => CameraTexture.Resize(width, height);
    public bool TryViewportToWorld(Vector2 viewportPoint, out Vector2 world) => CameraTexture.TryViewportToWorld(viewportPoint, out world);
    public bool TryViewportPointToRay(Vector2 viewportPoint, out Ray ray) => CameraTexture.TryViewportPointToRay(viewportPoint, out ray);
}

public enum CameraPointerPhase { Down, Move, Up, Wheel, Pinch }

/// <summary>Input on a <see cref="CameraView"/>. Position is on the picture from (0, 0) top-left to (1, 1) bottom-right,
/// Delta the move since the finger's last event in the same units, Pixels the position in texture pixels. Wheel carries
/// the wheel steps in Value (positive away from the user), Pinch the distance ratio since the second finger landed.</summary>
public readonly record struct CameraPointer(CameraPointerPhase Phase, Vector2 Position, Vector2 Delta, Vector2 Pixels,
    float Value, ulong Finger, int Fingers);

/// <summary>
/// A live camera picture inside the UI: a scene preview, a minimap, a mirror or the viewport of an editor-like tool.
/// <see cref="Attach(Camera3D, CameraTextureUpdate)"/> makes a camera render into a texture (it then no longer draws the
/// screen) and the view keeps that texture's pixel size at its own size times the canvas scale, resizing at most every
/// <see cref="ResizeDelay"/> seconds. Pointer, wheel and pinch input over the picture arrive as events in picture
/// coordinates, so tools can orbit, pan and zoom; <see cref="TryGetWorldPoint"/> and <see cref="TryGetRay"/> turn
/// canvas points into the scene. Build it with Build, pass every event to HandleEvent, call Update every frame and
/// rebuild when Changed fires; dispose it when done. It uses the widget keys from <c>firstId</c> up to <c>firstId + 15</c>.
/// </summary>
public sealed class CameraView : IDisposable
{
    private readonly ulong first;
    private ICameraSource? source;
    private CameraTexture? owned;
    private double lastStep;
    private float sinceResize = float.MaxValue;
    private int wantWidth, wantHeight;
    private ulong shownTexture;
    private bool built;
    private readonly Dictionary<ulong, Vector2> fingers = [];

    public CameraView(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 16) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static v => ((CameraView)v).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the view's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; ReleaseFingers(); Changed?.Invoke(); } }
    /// <summary>The picture shows but input on it raises no events. Code can still move the camera.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; ReleaseFingers(); Changed?.Invoke(); } }
    private bool enabled = true, readOnly;

    public event Action<CameraPointer>? PointerDown;
    public event Action<CameraPointer>? PointerMove;
    public event Action<CameraPointer>? PointerUp;
    /// <summary>The mouse wheel over the picture.</summary>
    public event Action<CameraPointer>? Wheel;
    public event Action<CameraPointer>? Pinch;
    /// <summary>The texture changed size, with its new pixel size.</summary>
    public event Action<int, int>? Resized;

    public ICameraSource? Source => source;
    public string Name { get => name ?? UiStrings.Get("cameraView.name"); set => name = value; }
    private string? name;
    /// <summary>The view's size; zero fills the parent. With an Aspect above zero the height follows the width.</summary>
    public float Width { get; set; }
    public float Height { get; set; }
    public float Aspect { get; set; }
    public float Radius { get; set; } = 12;
    /// <summary>Shows behind the picture and where it is transparent (a camera with a Transparent clear).</summary>
    public uint Background { get; set; } = 0x000000ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public float FontSize { get; set; } = 16;
    /// <summary>Texture pixels per window pixel: below one renders fewer pixels and scales up.</summary>
    public float ResolutionScale { get; set; } = 1;
    /// <summary>The largest texture side; the shape is kept.</summary>
    public int MaxPixels { get; set; } = 2048;
    /// <summary>Seconds between texture resizes while the view changes size.</summary>
    public float ResizeDelay { get; set; } = .15f;
    /// <summary>Pointer input over the picture raises events.</summary>
    public bool Interactive { get; set; } = true;
    /// <summary>Update reads the mouse wheel itself when it gets none.</summary>
    public bool ReadMouseWheel { get; set; } = true;

    /// <summary>The picture also shows the screen UI (<see cref="CameraTexture.IncludeScreenUI"/>), passed on to the
    /// attached <see cref="CameraTextureSource"/>; this view then shows itself one frame late, like a mirror.</summary>
    public bool IncludeScreenUI
    {
        get => includeScreenUI;
        set
        {
            includeScreenUI = value;
            if (source is CameraTextureSource camera) camera.CameraTexture.IncludeScreenUI = value;
        }
    }
    private bool includeScreenUI;

    public ulong Root => first;
    private ulong Picture => first + 1;
    private ulong Surface => first + 2;
    private ulong Message => first + 3;

    /// <summary>The texture size the view wants for its size on screen; zero before the first layout.</summary>
    public (int Width, int Height) DesiredPixels => (wantWidth, wantHeight);

    /// <summary>Renders the camera into a texture the view sizes and shows; Close or Dispose returns it to the screen.</summary>
    public CameraTexture Attach(Camera3D camera, CameraTextureUpdate update = CameraTextureUpdate.EveryFrame)
    {
        ArgumentNullException.ThrowIfNull(camera);
        // Let go first: closing afterwards would also close the new texture of the same camera.
        Release();
        return AttachOwned(camera.RenderToTexture(Math.Max(wantWidth, 1), Math.Max(wantHeight, 1), update));
    }

    /// <inheritdoc cref="Attach(Camera3D, CameraTextureUpdate)"/>
    public CameraTexture Attach(Camera2D camera, CameraTextureUpdate update = CameraTextureUpdate.EveryFrame)
    {
        ArgumentNullException.ThrowIfNull(camera);
        // Let go first: closing afterwards would also close the new texture of the same camera.
        Release();
        return AttachOwned(camera.RenderToTexture(Math.Max(wantWidth, 1), Math.Max(wantHeight, 1), update));
    }

    private CameraTexture AttachOwned(CameraTexture texture)
    {
        Attach(new CameraTextureSource(texture));
        owned = texture;
        return texture;
    }

    /// <summary>Shows <paramref name="camera"/>'s picture; the view does not dispose it.</summary>
    public void Attach(ICameraSource camera)
    {
        ArgumentNullException.ThrowIfNull(camera);
        Release();
        source = camera;
        if (includeScreenUI && camera is CameraTextureSource shown) shown.CameraTexture.IncludeScreenUI = true;
        shownTexture = camera.Texture;
        sinceResize = float.MaxValue;
        Changed?.Invoke();
    }

    /// <summary>Lets go of the source; a camera attached by the view draws the screen again.</summary>
    public void Close()
    {
        bool showed = source is not null;
        Release();
        if (showed) Changed?.Invoke();
    }

    private void Release()
    {
        ReleaseFingers();
        owned?.Dispose();
        owned = null;
        source = null;
        shownTexture = 0;
    }

    public void Dispose() => Release();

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
        built = true;
        tree.Add(new(Root, Kind.Stack, parent)
        {
            Width = Width, Height = Height, Aspect = Aspect, Radius = Radius, Background = Background,
            Options = Options.ClipChildren
        }, "", Name).Part("cameraView");
        ulong texture = source?.Texture ?? 0;
        shownTexture = texture;
        // The texture has the view's shape, so stretching only shows while a resize is on its way.
        if (texture != 0)
            tree.Add(new(Picture, Kind.Image, Root) { Texture = texture, Fit = ImageFit.Stretch, Options = Options.ExcludeSemantics });
        else
            tree.Add(new(Message, Kind.Text, Root)
            {
                Width = -1, Height = -1, AlignX = .5f, AlignY = .5f, Padding = 12, FontSize = FontSize, Foreground = TextColor & 0xffffffb0
            }, UiStrings.Get("cameraView.none")).Part("cameraView.message");
        if (Interactive)
            tree.Add(new(Surface, Kind.Stack, Root) { Options = Options.PointerEvents | Options.ExcludeSemantics });
    }

    /// <summary>The texture size for a view of this size in canvas units at a canvas scale (window pixels per unit).</summary>
    public (int Width, int Height) PixelsFor(float width, float height, float scale)
    {
        if (!(width > 0) || !(height > 0) || !(scale > 0)) return (0, 0);
        float factor = scale * Math.Clamp(ResolutionScale, .05f, 4);
        float w = width * factor, h = height * factor;
        float limit = Math.Clamp(MaxPixels, 1, 4096);
        float shrink = Math.Min(1, limit / Math.Max(w, h));
        return (Math.Max(1, (int)MathF.Round(w * shrink)), Math.Max(1, (int)MathF.Round(h * shrink)));
    }

    /// <summary>Keeps the texture at the view's pixel size and shows a replaced texture; call every frame.
    /// <paramref name="wheel"/> is the wheel's steps this frame; NaN reads the mouse wheel when ReadMouseWheel is on.</summary>
    public void Update(WidgetCanvas canvas, float seconds = -1, float wheel = float.NaN)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref lastStep, seconds);
        if (!canvas.TryGetBounds(Root, out var bounds)) return;
        (wantWidth, wantHeight) = PixelsFor(bounds.Width, bounds.Height, canvas.ScaleFactor);
        if (source is null || !built) return;
        if (source.Texture != shownTexture) { Changed?.Invoke(); return; }

        // At most one resize per delay, so dragging a splitter does not reallocate the texture every frame.
        if (sinceResize < float.MaxValue) sinceResize += dt;
        if (wantWidth > 0 && (wantWidth != source.Width || wantHeight != source.Height) && sinceResize >= ResizeDelay)
        {
            sinceResize = 0;
            // A destroyed camera has nothing to resize; the view shows its message until another one is attached.
            try { source.Resize(wantWidth, wantHeight); }
            catch (InvalidOperationException) { return; }
            Resized?.Invoke(wantWidth, wantHeight);
            if (source.Texture != shownTexture) Changed?.Invoke();
        }

        if (float.IsNaN(wheel)) wheel = ReadMouseWheel ? MouseWheel() : 0;
        if (wheel != 0 && enabled && !readOnly && Interactive && canvas.TryGetPointer(out float px, out float py)
            && px >= bounds.X && py >= bounds.Y && px < bounds.X + bounds.Width && py < bounds.Y + bounds.Height)
            Wheel?.Invoke(Make(CameraPointerPhase.Wheel, bounds, px, py, Vector2.Zero, wheel, 0));
    }

    private static float MouseWheel()
    {
        try { return global::Funke.Input.GetScrollWheelDelta(); }
        catch (Exception e) when (e is NullReferenceException or DllNotFoundException or EntryPointNotFoundException) { return 0; }
    }

    private CameraPointer Make(CameraPointerPhase phase, WidgetRect bounds, float x, float y, Vector2 delta, float value, ulong finger)
    {
        var at = new Vector2(bounds.Width > 0 ? (x - bounds.X) / bounds.Width : 0, bounds.Height > 0 ? (y - bounds.Y) / bounds.Height : 0);
        var pixels = new Vector2(at.X * (source?.Width ?? 0), at.Y * (source?.Height ?? 0));
        return new(phase, at, delta, pixels, value, finger, fingers.Count);
    }

    /// <summary>A canvas point (event X and Y) on the picture, (0, 0) top-left to (1, 1) bottom-right; false off it.</summary>
    public bool TryGetViewportPoint(WidgetCanvas canvas, float x, float y, out Vector2 point)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        point = default;
        if (!canvas.TryGetBounds(Root, out var b) || b.Width <= 0 || b.Height <= 0) return false;
        point = new((x - b.X) / b.Width, (y - b.Y) / b.Height);
        return point.X >= 0 && point.Y >= 0 && point.X <= 1 && point.Y <= 1;
    }

    /// <summary>The 2D world point under a canvas point, for a Camera2D source.</summary>
    public bool TryGetWorldPoint(WidgetCanvas canvas, float x, float y, out Vector2 world)
    {
        world = default;
        return source is not null && TryGetViewportPoint(canvas, x, y, out var at) && source.TryViewportToWorld(at, out world);
    }

    /// <summary>The 3D ray under a canvas point, for a Camera3D source; pick with <c>Physics3D.Raycast</c>.</summary>
    public bool TryGetRay(WidgetCanvas canvas, float x, float y, out Ray ray)
    {
        ray = default;
        return source is not null && TryGetViewportPoint(canvas, x, y, out var at) && source.TryViewportPointToRay(at, out ray);
    }

    private void ReleaseFingers() => fingers.Clear();

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 16) return false;
        if (readOnly || e.Id != Surface || !canvas.TryGetBounds(Root, out var bounds)) return true;
        var at = new Vector2(e.X, e.Y);
        switch (e.Type)
        {
            case EventType.PointerDown:
                canvas.ClaimPointer(Surface);
                fingers[e.Related] = at;
                PointerDown?.Invoke(Make(CameraPointerPhase.Down, bounds, e.X, e.Y, Vector2.Zero, 0, e.Related));
                break;
            case EventType.PointerMove:
            {
                // The mouse moves over the view without a press too; Fingers says whether one is down.
                Vector2 delta = fingers.TryGetValue(e.Related, out var last) && bounds.Width > 0 && bounds.Height > 0
                    ? new((at.X - last.X) / bounds.Width, (at.Y - last.Y) / bounds.Height) : Vector2.Zero;
                if (fingers.ContainsKey(e.Related)) fingers[e.Related] = at;
                PointerMove?.Invoke(Make(CameraPointerPhase.Move, bounds, e.X, e.Y, delta, 0, e.Related));
                break;
            }
            case EventType.PointerUp:
                fingers.Remove(e.Related);
                PointerUp?.Invoke(Make(CameraPointerPhase.Up, bounds, e.X, e.Y, Vector2.Zero, 0, e.Related));
                break;
            case EventType.Pinch:
                Pinch?.Invoke(Make(CameraPointerPhase.Pinch, bounds, e.X, e.Y, Vector2.Zero, e.Value, e.Related));
                break;
        }
        return true;
    }

    /// <summary>Takes the palette's background and text colors.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Background;
        TextColor = p.Text;
        Changed?.Invoke();
    }
}

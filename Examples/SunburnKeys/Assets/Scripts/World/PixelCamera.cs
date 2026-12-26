using System;
using System.Collections.Generic;
using Funke;
using Funke.UI;

/// <summary>Draws the 3D town into a small texture and shows it enlarged by a whole number.
/// The camera only ever moves by whole texels, which keeps still things still; what is left of the movement shifts the finished picture on the screen.</summary>
public class PixelCamera : EntityScript
{
    [Header("Parts")]
    public Camera3D? View;
    public Entity? Picture;
    public Material? Look;
    [ToolTip("The materials of all models. They get wet, and they fade where they hide the player.")] public List<Material> Surfaces = new();
    [ToolTip("Materials that draw a pattern texel by texel and have to know how large one is.")] public List<Material> Patterns = new();
    [Header("Picture")]
    [ToolTip("Metres that one texel covers from west to east.")] public float Texel = 0.075f;
    [ToolTip("About how many texels fit on the screen from top to bottom.")] public int Lines = 480;
    [ToolTip("The same on a touchscreen, which is small: everything becomes larger, the buttons too.")] public int TouchLines = 380;
    [ToolTip("How far the camera looks down, in degrees. At 41.81 a street climbs two texels for every three to the side, which gives even steps.")] public float Pitch = 41.81f;
    [ToolTip("45 looks from the south-east corner, so streets run diagonally.")] public float Yaw = 45f;
    public float Distance = 75f;

    /// <summary>The point on the ground in the middle of the screen. CameraFollow sets it.</summary>
    public Vector3 Focus { get; set; }
    /// <summary>What has to stay visible behind buildings, see Veils.</summary>
    public Vector3 Subject { get; set; }
    /// <summary>How far the clouds have drifted, in texels.</summary>
    public float Wind { get; set; }
    /// <summary>Added to the focus for a moment, in metres.</summary>
    public Vector3 Shake { get; set; }
    /// <summary>Screen pixels per texel.</summary>
    public int PixelSize { get; private set; } = 3;
    public static PixelCamera? Current { get; private set; }

    private float m_Told, m_Middle = float.NaN;
    private CameraTexture? m_Texture;
    private RectTransform? m_Rect;
    private Image? m_Image;

    /// <summary>How the camera is turned: X is the right of the picture, Y its top, Z points to the viewer.</summary>
    public Quaternion Facing => Quaternion.Euler(0f, Yaw, 0f) * Quaternion.Euler(-Pitch, 0f, 0f);
    /// <summary>Metres of ground that one row of texels covers.</summary>
    private float Row => Texel / Mathf.Sin(Pitch * Mathf.Deg2Rad);
    /// <summary>The ground in the directions of the screen: X to the right, Y towards the viewer, in texels.</summary>
    public Vector2 ToGrid(Vector3 p) { float a = Yaw * Mathf.Deg2Rad, c = MathF.Cos(a), s = MathF.Sin(a); return new Vector2((p.X * c - p.Z * s) / Texel, (p.X * s + p.Z * c) / Row); }
    public Vector3 FromGrid(Vector2 g, float y = 0f) { float a = Yaw * Mathf.Deg2Rad, c = MathF.Cos(a), s = MathF.Sin(a), u = g.X * Texel, v = g.Y * Row; return new Vector3(u * c + v * s, y, v * c - u * s); }
    /// <summary>Things that stop on whole texels keep their shape while they move.</summary>
    public Vector3 Snap(Vector3 p) { Vector2 g = ToGrid(p); return FromGrid(new Vector2(MathF.Round(g.X), MathF.Round(g.Y)), p.Y); }
    /// <summary>The same for a height above the ground.</summary>
    public float SnapUp(float y) { float step = Texel / MathF.Cos(Pitch * Mathf.Deg2Rad); return MathF.Round(y / step) * step; }
    /// <summary>A direction on the screen, X right and Y up, as one on the ground.</summary>
    public Vector3 OnGround(Vector2 screen) { float a = Yaw * Mathf.Deg2Rad, c = MathF.Cos(a), s = MathF.Sin(a); return new Vector3(screen.X * c - screen.Y * s, 0f, -screen.Y * c - screen.X * s); }
    [ResetOnPlay] private static void Forget() => Current = null;

    public override void OnAwake() { Current = this; if (Pad.Phone) RenderSettings.ShadowQuality = ShadowQualityLevel.Medium; m_Rect = Picture?.GetComponent<RectTransform>(); m_Image = Picture?.GetComponent<Image>(); }
    public override void OnDestroy() { m_Texture?.Dispose(); if (Current == this) Current = null; }

    /// <summary>Puts the camera and the picture in place. CameraFollow calls it once a frame, after the focus is known.</summary>
    public void Apply()
    {
        if (View == null || Transform3D == null || m_Rect == null || m_Image == null) return;
        int width = Math.Max(1, Application.ScreenWidth), height = Math.Max(1, Application.ScreenHeight), size = PixelSize = Math.Max(1, (int)MathF.Round(height / (float)(Pad.On ? TouchLines : Lines)));
        int w = Even(width / size + 3), h = Even(height / size + 3);        // even, so the middle of the picture lies between two texels
        if (m_Texture == null) { m_Texture = View.RenderToTexture(w, h); m_Image.Texture = m_Texture.Texture; }
        else if (m_Texture.Width != w || m_Texture.Height != h) { m_Texture.Resize(w, h); m_Image.Texture = m_Texture.Texture; }        // resizing makes a new picture

        Vector2 place = ToGrid(Focus + Shake); float x = MathF.Round(place.X), z = MathF.Round(place.Y);
        View.Projection = CameraProjection.Orthographic; View.OrthographicSize = h * Texel * 0.5f; View.NearClip = 1f; View.FarClip = Distance * 2f;
        Quaternion q = Facing;
        Transform3D.LocalRotation = q; Transform3D.Position = FromGrid(new Vector2(x, z)) + q * new Vector3(0f, 0f, Distance);
        if (m_Told != Texel) { m_Told = Texel; foreach (Material m in Patterns) m.SetFloat("texel", Texel); Vector3 right = q * new Vector3(1f, 0f, 0f); foreach (Material m in Surfaces) m.SetVector("across", new Vector4(right.X, right.Y, right.Z, Texel)); }
        if (m_Middle != x) { m_Middle = x; foreach (Material m in Surfaces) m.SetFloat("middle", x); }
        Look?.SetFloat("depthRange", View.FarClip - View.NearClip); float pitch = Pitch * Mathf.Deg2Rad;
        Look?.SetVector("place", new Vector4(x, z, Distance, Texel)); Look?.SetVector("tilt", new Vector4(MathF.Cos(pitch), MathF.Sin(pitch), Wind, 0f));

        float unit = Math.Min(width / 1920f, height / 1080f);              // the scale of the interface, see uiScaleMode Fit in project.json
        Vector2 shift = new(-MathF.Round((place.X - x) * size), MathF.Round((place.Y - z) * size));
        // Even picture and odd screen leave half a pixel: keep the corner on a whole one.
        shift += new Vector2((width - w * size) % 2 != 0 ? 0.5f : 0f, (height - h * size) % 2 != 0 ? 0.5f : 0f);
        m_Rect.SizeDelta = new Vector2(w * size, h * size) / unit; m_Rect.AnchoredPosition = shift / unit;
    }

    private static int Even(int v) => v + (v & 1);

    /// <summary>The point at this height above the ground that is seen there. The other way round is ToScreen.</summary>
    public Vector3 FromScreen(Vector2 texel, float y) { Vector2 g = texel - new Vector2(Application.ScreenWidth, Application.ScreenHeight) / (2f * PixelSize) + ToGrid(Focus + Shake); return FromGrid(new Vector2(g.X, g.Y + y * MathF.Cos(Pitch * Mathf.Deg2Rad) / Texel), y); }
    /// <summary>Where a point of the world is on the screen, in texels from the top left corner.</summary>
    public Vector2 ToScreen(Vector3 world)
    {
        Vector2 g = ToGrid(world - (Focus + Shake));
        return new Vector2(g.X, g.Y - world.Y * MathF.Cos(Pitch * Mathf.Deg2Rad) / Texel) + new Vector2(Application.ScreenWidth, Application.ScreenHeight) / (2f * PixelSize);
    }
}

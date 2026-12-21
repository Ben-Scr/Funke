using System;
using Funke.Interop;

namespace Funke;

/// <summary>When a <see cref="CameraTexture"/> renders: every frame, or once per <see cref="CameraTexture.Render"/>.</summary>
public enum CameraTextureUpdate { EveryFrame, OnDemand }

/// <summary>
/// A camera's picture as a texture, from <see cref="Camera2D.RenderToTexture"/> or <see cref="Camera3D.RenderToTexture"/>.
/// The camera then renders into the texture instead of the screen and is never the main camera. Show it with a UI
/// image or a sprite through <see cref="TextureId"/>; the id stays the same when <see cref="Resize"/> changes the size.
/// Dispose returns the camera to the screen. The texture goes when the camera or its scene does.
/// </summary>
public sealed unsafe class CameraTexture : IDisposable
{
    private readonly ulong m_Camera;
    private readonly int m_Dimension;

    internal CameraTexture(ulong camera, int dimension)
    {
        m_Camera = camera;
        m_Dimension = dimension;
    }

    /// <summary>The camera entity.</summary>
    public Entity Camera => new(m_Camera);

    /// <summary>The texture's UUID, usable wherever a texture asset id is; 0 once released.</summary>
    public ulong TextureId => Exchange(0, out _, out _, out _, out _);

    public Texture? Texture => TextureId is var id and not 0 ? new Texture(id) : null;
    public bool IsValid => TextureId != 0;
    public int Width { get { Exchange(0, out int w, out _, out _, out _); return w; } }
    public int Height { get { Exchange(0, out _, out int h, out _, out _); return h; } }
    /// <summary>Frames rendered so far; an OnDemand texture counts one more after each <see cref="Render"/>.</summary>
    public long RenderCount { get { Exchange(0, out _, out _, out _, out long count); return count; } }

    public CameraTextureUpdate Update
    {
        get { Exchange(0, out _, out _, out var update, out _); return update; }
        set => Acquire(m_Camera, m_Dimension, RequestedWidth, RequestedHeight, value);
    }

    /// <summary>
    /// Draws the screen UI (entity UI and Funke.UI screen canvases of the rendered scenes) over the picture, so the
    /// texture shows what the game screen shows: thumbnails, picture-in-picture, recordings. The UI keeps its layout at
    /// the game window's size and is scaled to the texture; give the texture the window's shape to avoid stretching.
    /// A view of this texture inside that UI shows the previous frame. Off by default.
    /// </summary>
    public bool IncludeScreenUI
    {
        get
        {
            float* v = stackalloc float[6];
            ulong texture = 0;
            return Call(0, v, 6, &texture) != 0 && v[5] != 0;
        }
        set
        {
            float* v = stackalloc float[1];
            v[0] = value ? 1 : 0;
            Call(5, v, 1, null);
        }
    }

    // Zero follows the camera's output rectangle on the game surface.
    private int RequestedWidth { get; set; }
    private int RequestedHeight { get; set; }

    /// <summary>New pixel size (each 1 to 4096); the texture keeps its id. Zero follows the camera's output rectangle.</summary>
    public void Resize(int width, int height)
    {
        Acquire(m_Camera, m_Dimension, width, height, Update);
        RequestedWidth = width;
        RequestedHeight = height;
    }

    /// <summary>Renders once at the next frame; for <see cref="CameraTextureUpdate.OnDemand"/> textures.</summary>
    public void Render() => Call(2, null, 0, null);

    /// <summary>The world point at a texture point of a 2D camera (0..1, origin top-left).</summary>
    public bool TryViewportToWorld(Vector2 viewportPoint, out Vector2 world)
    {
        float* v = stackalloc float[6];
        v[0] = viewportPoint.X;
        v[1] = viewportPoint.Y;
        world = default;
        if (m_Dimension != 2 || Call(4, v, 6, null) == 0) return false;
        world = new Vector2(v[0], v[1]);
        return true;
    }

    /// <summary>The ray through a texture point of a 3D camera (0..1, origin top-left), at the texture's aspect.</summary>
    public bool TryViewportPointToRay(Vector2 viewportPoint, out Ray ray)
    {
        float* v = stackalloc float[6];
        v[0] = viewportPoint.X;
        v[1] = viewportPoint.Y;
        ray = default;
        if (m_Dimension != 3 || Call(4, v, 6, null) == 0) return false;
        ray = new Ray(new Vector3(v[0], v[1], v[2]), new Vector3(v[3], v[4], v[5]));
        return true;
    }

    /// <summary>Frees the texture; the camera draws the screen again.</summary>
    public void Dispose() => Call(3, null, 0, null);

    internal static CameraTexture Acquire(ulong camera, int dimension, int width, int height, CameraTextureUpdate update)
    {
        if (width < 0 || height < 0 || width > 4096 || height > 4096)
            throw new ArgumentOutOfRangeException(width < 0 || width > 4096 ? nameof(width) : nameof(height), "Use 0 to 4096 pixels.");
        float* v = stackalloc float[5];
        v[0] = width;
        v[1] = height;
        v[2] = (int)update;
        ulong texture = 0;
        var exchange = NativeCallbacks.Bindings.Camera_ExchangeTexture;
        if (exchange == null) throw new NotSupportedException("Camera textures require a matching engine.");
        if (exchange(camera, dimension, 1, v, 5, &texture) == 0)
            throw new InvalidOperationException("The camera could not render into a texture.");
        return new CameraTexture(camera, dimension) { RequestedWidth = width, RequestedHeight = height };
    }

    internal static CameraTexture? Find(ulong camera, int dimension)
    {
        var exchange = NativeCallbacks.Bindings.Camera_ExchangeTexture;
        float* v = stackalloc float[5];
        ulong texture = 0;
        if (exchange == null || exchange(camera, dimension, 0, v, 5, &texture) == 0) return null;
        return new CameraTexture(camera, dimension) { RequestedWidth = v[3] != 0 ? (int)v[0] : 0, RequestedHeight = v[3] != 0 ? (int)v[1] : 0 };
    }

    private int Call(int op, float* values, int count, ulong* texture)
    {
        var exchange = NativeCallbacks.Bindings.Camera_ExchangeTexture;
        return exchange == null ? 0 : exchange(m_Camera, m_Dimension, op, values, count, texture);
    }

    private ulong Exchange(int op, out int width, out int height, out CameraTextureUpdate update, out long renders)
    {
        float* v = stackalloc float[6];
        ulong texture = 0;
        if (Call(op, v, 6, &texture) == 0)
        {
            width = height = 0;
            update = CameraTextureUpdate.EveryFrame;
            renders = 0;
            return 0;
        }
        width = (int)v[0];
        height = (int)v[1];
        update = v[2] != 0 ? CameraTextureUpdate.OnDemand : CameraTextureUpdate.EveryFrame;
        renders = (long)v[4];
        return texture;
    }
}

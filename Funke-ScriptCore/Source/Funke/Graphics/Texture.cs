using System;
using System.Linq;
using Funke.Graphics;
using Funke.Interop;
using Funke.Jobs;

namespace Funke;

// Sampler filter mode mirrored from `Funke-Engine/src/Graphics/Filter.hpp`.
// Underlying type MUST stay int — the native `enum class Filter` has no
// explicit underlying type, so MSVC picks int (4 bytes), and the blittable
// `NativeSpriteRenderer.FilterMode` / `NativeImage.FilterMode` layouts
// depend on the 4-byte size matching.
public enum TextureFilter
{
    Point = 0,
    Bilinear = 1,
    Trilinear = 2,
    Anisotropic = 3,
    // Sentinel: use the texture's own (import) filter instead of overriding it.
    Default = 4,
}

// Order MUST match Funke-Engine/src/Graphics/DefaultTexture.hpp; adding an entry requires 4 sync sites.
public enum DefaultTexture : byte
{
    Square = 0,
    Pixel = 1,
    Circle = 2,
    Capsule = 3,
    IsometricDiamond = 4,
    HexagonFlatTop = 5,
    HexagonPointedTop = 6,
    NineSliced = 7,
    Invisible = 8,
}

public enum RuntimeTextureLifetime
{
    Automatic,
    ScriptGeneration,
    Manual,
}

public sealed class Texture : IEquatable<Texture>, IDisposable
{
    private ulong m_UUID;
    private readonly RuntimeBuffer? m_RuntimeBuffer;
    public ulong UUID { get => m_RuntimeBuffer?.Disposed == true ? 0 : m_UUID; private set => m_UUID = value; }

    // Runtime/procedural CPU buffers, keyed by synthetic UUID. The native GPU
    // texture is already shared by UUID, so we mirror that: ANY managed Texture
    // wrapper for a given runtime UUID (your Create() handle OR one returned by
    // SpriteRenderer.Texture) resolves to the SAME pixel buffer here. That's
    // why `sprite.Texture.SetPixel(...)` works without holding the original
    // handle. Main-thread only (scripts never touch this concurrently).
    private sealed class RuntimeBuffer
    {
        public byte[] Pixels = Array.Empty<byte>();
        public int Width;
        public int Height;
        public int OutOfBoundsWarnings;
        public ScriptResourceKind Kind;
        public long Generation;
        public long PlaySession;
        public bool Disposed;
    }
    private static readonly System.Collections.Generic.Dictionary<ulong, RuntimeBuffer> s_RuntimeBuffers = new();

    /// <summary>True for a script-created (procedural) texture — it owns a CPU
    /// pixel buffer and must be Dispose()d to free its GPU resource.</summary>
    public bool IsRuntime => m_RuntimeBuffer is { Disposed: false } && UUID != 0;

    internal Texture(ulong assetId)
    {
        UUID = assetId;
        s_RuntimeBuffers.TryGetValue(assetId, out m_RuntimeBuffer);
    }

    // Preserve the entrypoints used by already compiled packages.
    public static Texture? Create(int width, int height, TextureFilter filter)
        => Create(width, height, filter, RuntimeTextureLifetime.Automatic);

    public static Texture? Create(int width, int height, byte[] rgba, TextureFilter filter)
        => Create(width, height, rgba, filter, RuntimeTextureLifetime.Automatic);

    /// <summary>Create on the engine thread; retain while rendering and Dispose at ownership end. Automatic lifetime follows the calling script scope.</summary>
    public static Texture? Create(int width, int height, TextureFilter filter = TextureFilter.Point,
        RuntimeTextureLifetime lifetime = RuntimeTextureLifetime.Automatic)
    {
        if (width <= 0 || height <= 0) return null;
        return Create(width, height, new byte[checked(width * height * 4)], filter, lifetime);
    }

    /// <summary>The supplied RGBA array remains owned by the runtime texture until Dispose or scope cleanup.</summary>
    public static Texture? Create(int width, int height, byte[] rgba, TextureFilter filter = TextureFilter.Bilinear,
        RuntimeTextureLifetime lifetime = RuntimeTextureLifetime.Automatic)
    {
        if (width <= 0 || height <= 0 || rgba == null || rgba.Length < checked(width * height * 4)) return null;
        ScriptResourceScope.EnsureAccepting();
        var buffer = new RuntimeBuffer { Pixels = rgba, Width = width, Height = height,
            Kind = ResolveLifetime(lifetime), Generation = ScriptResourceScope.CurrentGeneration,
            PlaySession = ScriptResourceScope.CurrentPlaySession };
        ulong uuid = InternalCalls.Texture_CreateRuntime(width, height, rgba, (int)filter);
        if (uuid == 0) return null;
        try
        {
            BeforeRuntimeRegistrationForTesting?.Invoke();
            s_RuntimeBuffers.Add(uuid, buffer);
            return new Texture(uuid);
        }
        catch
        {
            if (s_RuntimeBuffers.TryGetValue(uuid, out var registered) && ReferenceEquals(registered, buffer))
                s_RuntimeBuffers.Remove(uuid);
            InternalCalls.Texture_DestroyRuntime(uuid);
            throw;
        }
    }

    private static ScriptResourceKind ResolveLifetime(RuntimeTextureLifetime lifetime) => lifetime switch
    {
        RuntimeTextureLifetime.Automatic => ScriptResourceScope.CurrentKind,
        RuntimeTextureLifetime.ScriptGeneration => ScriptResourceKind.Generation,
        RuntimeTextureLifetime.Manual => ScriptResourceKind.Persistent,
        _ => throw new ArgumentOutOfRangeException(nameof(lifetime)),
    };

    /// <summary>Transfer the shared UUID resource to a new lifetime; Manual resources require Dispose even after reload.</summary>
    public void SetLifetime(RuntimeTextureLifetime lifetime)
    {
        ScriptResourceScope.EnsureAccepting();
        var buffer = RequireBuffer(nameof(SetLifetime));
        buffer.Kind = ResolveLifetime(lifetime);
        buffer.Generation = ScriptResourceScope.CurrentGeneration;
        buffer.PlaySession = ScriptResourceScope.CurrentPlaySession;
    }

    internal static Action? BeforeRuntimeRegistrationForTesting;

    internal static int RuntimeBufferCount => s_RuntimeBuffers.Count;
    internal static long RuntimeBufferBytes => s_RuntimeBuffers.Values.Sum(buffer => (long)buffer.Pixels.Length);

    internal static void CleanupRuntimeTextures(bool playOnly)
    {
        foreach (var pair in s_RuntimeBuffers.ToArray())
        {
            var buffer = pair.Value;
            if (buffer.Kind == ScriptResourceKind.Persistent) continue;
            if (playOnly && (buffer.Kind != ScriptResourceKind.Play || buffer.PlaySession != ScriptResourceScope.PlaySession)) continue;
            if (!playOnly && buffer.Generation != ScriptResourceScope.Generation) continue;
            DestroyRuntimeBuffer(pair.Key, buffer);
        }
    }

    private static void DestroyRuntimeBuffer(ulong uuid, RuntimeBuffer buffer)
    {
        if (buffer.Disposed) return;
        InternalCalls.Texture_DestroyRuntime(uuid);
        s_RuntimeBuffers.Remove(uuid);
        buffer.Disposed = true;
        buffer.Pixels = Array.Empty<byte>();
    }

    /// <summary>
    /// Decodes PNG / JPEG / BMP / TGA bytes (cover art, downloads) to RGBA8 pixels, shrinking it so the longer side is
    /// at most <paramref name="maxSize"/> (0 = keep). Safe to call from worker threads; turn the pixels into a texture
    /// with <see cref="Create(int, int, byte[], TextureFilter, RuntimeTextureLifetime)"/> on the main thread. Returns null for unreadable data.
    /// </summary>
    public static byte[]? DecodeImage(byte[] data, int maxSize, out int width, out int height)
    {
        width = height = 0;
        if (data == null || data.Length == 0)
            return null;
        // With a size cap the result fits a cap-sized buffer, so one decode is enough; otherwise ask for the size first.
        byte[] pixels = new byte[maxSize > 0 ? maxSize * maxSize * 4 : 0];
        int needed = InternalCalls.Image_Decode(data, maxSize, pixels, out width, out height);
        if (needed <= 0)
            return null;
        if (needed > pixels.Length)
        {
            pixels = new byte[needed];
            if (InternalCalls.Image_Decode(data, maxSize, pixels, out width, out height) != needed)
                return null;
        }
        if (pixels.Length != needed)
            Array.Resize(ref pixels, needed);
        return pixels;
    }

    public bool IsValid => UUID != 0 && (IsRuntime || InternalCalls.Texture_LoadAsset(UUID));

    public string Name
    {
        get
        {
            if (UUID == 0)
                return AssetDisplay.NoneLabel;
            if (IsRuntime)
                return "<runtime>";

            string name = InternalCalls.Asset_GetDisplayName(UUID);
            return string.IsNullOrEmpty(name) ? "(Missing Asset)" : name;
        }
    }

    public string Path => (UUID != 0 && !IsRuntime) ? InternalCalls.Asset_GetPath(UUID) : "";
    public int Width => s_RuntimeBuffers.TryGetValue(UUID, out var rb) ? rb.Width : (UUID != 0 ? InternalCalls.Texture_GetWidth(UUID) : 0);
    public int Height => s_RuntimeBuffers.TryGetValue(UUID, out var rb) ? rb.Height : (UUID != 0 ? InternalCalls.Texture_GetHeight(UUID) : 0);

    // ── Per-pixel access (runtime textures only) ────────────────────────
    // All of these operate on the managed CPU buffer; nothing reaches the GPU
    // until Apply(). They work on ANY wrapper for a runtime UUID (including one
    // read back from SpriteRenderer.Texture), since the buffer is keyed by UUID.
    // GetPixel/SetPixel on an asset (file-backed) texture throw — only Create()d
    // textures own a buffer.

    private RuntimeBuffer RequireBuffer(string op)
    {
        if (!s_RuntimeBuffers.TryGetValue(UUID, out var rb))
            throw new InvalidOperationException(
                $"{op} is only valid on a texture created with Texture.Create (this one is a file/asset texture).");
        return rb;
    }

    // Out-of-bounds pixel access is almost always a bug, but SetPixel/GetPixel
    // are per-pixel APIs frequently called inside tight loops — logging every
    // miss would flood the editor log (which does NOT coalesce duplicate lines).
    // So warn, but cap the count per texture and note when the rest are dropped.
    private const int k_MaxOutOfBoundsWarnings = 8;

    private static void WarnOutOfBounds(RuntimeBuffer rb, string op, Vector2Int cell)
    {
        if (rb.OutOfBoundsWarnings >= k_MaxOutOfBoundsWarnings)
            return;
        rb.OutOfBoundsWarnings++;
        string suffix = rb.OutOfBoundsWarnings == k_MaxOutOfBoundsWarnings
            ? " (further out-of-bounds warnings for this texture are suppressed)"
            : "";
        Log.Warn(
            $"Texture.{op}: cell ({cell.X}, {cell.Y}) is outside the texture bounds {rb.Width}x{rb.Height} — " +
            $"valid range is (0, 0) to ({rb.Width - 1}, {rb.Height - 1}); pixel skipped.{suffix}");
    }

    /// <summary>Set one pixel. (0,0) is top-left. An out-of-bounds cell is
    /// skipped and logs a warning (capped per texture to avoid log spam).</summary>
    public void SetPixel(Vector2Int cell, Color color)
    {
        RuntimeBuffer rb = RequireBuffer(nameof(SetPixel));
        if (cell.X < 0 || cell.Y < 0 || cell.X >= rb.Width || cell.Y >= rb.Height)
        {
            WarnOutOfBounds(rb, nameof(SetPixel), cell);
            return;
        }
        int i = (cell.Y * rb.Width + cell.X) * 4;
        rb.Pixels[i + 0] = ToByte(color.R);
        rb.Pixels[i + 1] = ToByte(color.G);
        rb.Pixels[i + 2] = ToByte(color.B);
        rb.Pixels[i + 3] = ToByte(color.A);
    }

    /// <summary>Read one pixel back from the CPU buffer. (0,0) is top-left.
    /// An out-of-bounds cell returns transparent black and logs a warning
    /// (capped per texture to avoid log spam).</summary>
    public Color GetPixel(Vector2Int cell)
    {
        RuntimeBuffer rb = RequireBuffer(nameof(GetPixel));
        if (cell.X < 0 || cell.Y < 0 || cell.X >= rb.Width || cell.Y >= rb.Height)
        {
            WarnOutOfBounds(rb, nameof(GetPixel), cell);
            return new Color(0, 0, 0, 0);
        }
        int i = (cell.Y * rb.Width + cell.X) * 4;
        return new Color(rb.Pixels[i] / 255f, rb.Pixels[i + 1] / 255f, rb.Pixels[i + 2] / 255f, rb.Pixels[i + 3] / 255f);
    }

    /// <summary>
    /// Bulk-set every pixel row-major (length must be Width*Height). Much
    /// faster than per-pixel SetPixel for full-texture writes.
    /// </summary>
    public void SetPixels(Color[] colors)
    {
        RuntimeBuffer rb = RequireBuffer(nameof(SetPixels));
        int count = rb.Width * rb.Height;
        if (colors.Length != count)
            throw new ArgumentException($"SetPixels expected {count} colors, got {colors.Length}.");
        for (int p = 0; p < count; p++)
        {
            int i = p * 4;
            rb.Pixels[i + 0] = ToByte(colors[p].R);
            rb.Pixels[i + 1] = ToByte(colors[p].G);
            rb.Pixels[i + 2] = ToByte(colors[p].B);
            rb.Pixels[i + 3] = ToByte(colors[p].A);
        }
    }

    /// <summary>
    /// Bulk-read every pixel row-major (length Width*Height; (0,0) is top-left)
    /// — the inverse of <see cref="SetPixels"/>, and faster than calling
    /// <see cref="GetPixel"/> per cell. The returned array is a fresh copy of
    /// the CPU buffer; mutating it does not change the texture (write it back
    /// with <see cref="SetPixels"/> + <see cref="Apply"/>). Only valid on a
    /// runtime texture created with <see cref="Create(int, int, TextureFilter, RuntimeTextureLifetime)"/>.
    /// </summary>
    public Color[] GetPixels()
    {
        RuntimeBuffer rb = RequireBuffer(nameof(GetPixels));
        int count = rb.Width * rb.Height;
        Color[] colors = new Color[count];
        for (int p = 0; p < count; p++)
        {
            int i = p * 4;
            colors[p] = new Color(
                rb.Pixels[i + 0] / 255f,
                rb.Pixels[i + 1] / 255f,
                rb.Pixels[i + 2] / 255f,
                rb.Pixels[i + 3] / 255f);
        }
        return colors;
    }

    /// <summary>
    /// Writable view of a runtime texture's CPU pixels: RGBA8, row-major, (0,0) top-left, 4 bytes per pixel
    /// (length Width*Height*4). Write into it, then call <see cref="Apply"/>. For data rebuilt every frame
    /// (simulation fields, video, procedural images) this skips the float-to-byte conversion of
    /// <see cref="SetPixels"/>, and lets a script rewrite only the rows that changed. The view stays valid until the
    /// texture is disposed. Only valid on a texture created with
    /// <see cref="Create(int, int, TextureFilter, RuntimeTextureLifetime)"/>.
    /// </summary>
    public Span<byte> GetPixelData() => RequireBuffer(nameof(GetPixelData)).Pixels;

    /// <summary>Upload all pending CPU-buffer changes to the GPU. Cheap to call
    /// once per batch of edits; the whole image is re-uploaded each call.</summary>
    public void Apply()
    {
        if (s_RuntimeBuffers.TryGetValue(UUID, out var rb))
            InternalCalls.Texture_UpdateRuntime(UUID, rb.Pixels);
        // asset textures are immutable from script — silently no-op
    }

    /// <summary>
    /// Write this texture to a PNG file. Only valid for runtime textures created
    /// with <see cref="Create(int, int, TextureFilter, RuntimeTextureLifetime)"/> (their pixels live in a CPU buffer). The current
    /// CPU buffer is saved as-is, so you do NOT need to call <see cref="Apply"/>
    /// first — Apply only pushes to the GPU. For a file/asset texture the source
    /// image is already on disk; copy <see cref="Path"/> instead.
    /// </summary>
    /// <param name="path">Destination .png path (absolute, or relative to the working directory); the parent folder is created if missing.</param>
    /// <returns>true on success; false if this isn't a runtime texture or the write failed.</returns>
    public bool SaveToPng(string path)
    {
        if (!s_RuntimeBuffers.TryGetValue(UUID, out var rb))
        {
            Log.Error("Texture.SaveToPng is only valid on a runtime texture created with Texture.Create. " +
                      "A file/asset texture is already on disk — copy Texture.Path instead.");
            return false;
        }

        try
        {
            Png.Save(path, rb.Width, rb.Height, rb.Pixels);
            return true;
        }
        catch (Exception e)
        {
            Log.Error($"Texture.SaveToPng failed for '{path}': {e.Message}");
            return false;
        }
    }

    public void Dispose()
    {
        if (UUID != 0 && m_RuntimeBuffer is { Disposed: false })
            DestroyRuntimeBuffer(UUID, m_RuntimeBuffer);
        UUID = 0;
    }

    private static byte ToByte(float v) => (byte)Math.Clamp((int)(v * 255f + 0.5f), 0, 255);

    // Public so packages built in separate assemblies (Pkg.<Name>.dll)
    // can construct managed Texture wrappers from a stored asset GUID
    // without re-implementing the AssetRegistry lookup.
    public static Texture? FromAssetUUID(ulong assetId)
        => AssetManager.LoadByGUID<Texture>(assetId);

    public static Texture? GetDefault(DefaultTexture defaultTexture)
    {
        ulong assetId = InternalCalls.Texture_GetDefaultAssetUUID((byte)defaultTexture);
        return FromAssetUUID(assetId);
    }

    public static Texture? Square            => GetDefault(DefaultTexture.Square);
    public static Texture? Pixel             => GetDefault(DefaultTexture.Pixel);
    public static Texture? Circle            => GetDefault(DefaultTexture.Circle);
    public static Texture? Capsule           => GetDefault(DefaultTexture.Capsule);
    public static Texture? IsometricDiamond  => GetDefault(DefaultTexture.IsometricDiamond);
    public static Texture? HexagonFlatTop    => GetDefault(DefaultTexture.HexagonFlatTop);
    public static Texture? HexagonPointedTop => GetDefault(DefaultTexture.HexagonPointedTop);
    public static Texture? NineSliced        => GetDefault(DefaultTexture.NineSliced);
    public static Texture? Invisible         => GetDefault(DefaultTexture.Invisible);

    public bool Equals(Texture? other) => other is not null && UUID == other.UUID;
    public override bool Equals(object? obj) => obj is Texture other && Equals(other);
    public override int GetHashCode() => UUID.GetHashCode();
    public override string ToString() => Name;
}

using System;
using System.Runtime.InteropServices;
using Funke.Interop;

namespace Funke;

// Values must match the native StorageTextureFormat.
public enum RenderTextureFormat
{
    /// <summary>One 32-bit float channel; the only format a shader can read and write in the same pass (read_write).</summary>
    R32Float = 0,
    /// <summary>Four 16-bit float channels; filtered (bilinear) when a Mesh3D shader samples it.</summary>
    RGBA16Float = 1,
    /// <summary>Four 32-bit float channels; point-sampled in Mesh3D shaders.</summary>
    RGBA32Float = 2,
}

/// <summary>
/// A GPU texture that compute shaders write (<c>// @property storageTexture &lt;name&gt; &lt;format&gt;</c>) and Mesh3D shaders
/// read through a material. It starts zero-filled and lives until <see cref="Destroy"/> or the end of Play mode.
/// </summary>
public sealed class RenderTexture : IEquatable<RenderTexture>, IDisposable
{
    /// <summary>0 once destroyed.</summary>
    public ulong Id { get; private set; }
    public int Width { get; }
    public int Height { get; }
    public RenderTextureFormat Format { get; }

    /// <exception cref="ArgumentException">The size or format is not supported (the reason is in the Console).</exception>
    public RenderTexture(int width, int height, RenderTextureFormat format = RenderTextureFormat.RGBA16Float)
    {
        Id = InternalCalls.RenderTexture_Create(width, height, (int)format);
        if (Id == 0) throw new ArgumentException($"RenderTexture {width}x{height} {format} could not be created; see the Console.");
        Width = width;
        Height = height;
        Format = format;
    }

    /// <summary>False after <see cref="Destroy"/> or the end of the Play session that created it.</summary>
    public bool IsValid => Id != 0 && InternalCalls.RenderTexture_GetInfo(Id, out _, out _, out _);

    /// <summary>Frees the GPU texture; draws and dispatches already queued this frame still complete.</summary>
    public void Destroy()
    {
        if (Id == 0) return;
        InternalCalls.Compute_DestroyResource(Id);
        Id = 0;
    }

    public void Dispose() => Destroy();

    public bool Equals(RenderTexture? other) => other is not null && other.Id == Id;
    public override bool Equals(object? obj) => obj is RenderTexture other && Equals(other);
    public override int GetHashCode() => Id.GetHashCode();
}

/// <summary>
/// A typed GPU buffer (<c>// @property buffer &lt;name&gt; &lt;wgsl type&gt;</c>), e.g. particles or spectrum data.
/// <see cref="Stride"/> must match the WGSL element type (vec4&lt;f32&gt; = 16 bytes, vec3 = 16, f32 = 4).
/// Lives until <see cref="Destroy"/> or the end of Play mode.
/// </summary>
public sealed class ComputeBuffer : IEquatable<ComputeBuffer>, IDisposable
{
    public ulong Id { get; private set; }
    public int Count { get; }
    public int Stride { get; }

    /// <exception cref="ArgumentException">Count or stride is invalid or the buffer exceeds the device limit.</exception>
    public ComputeBuffer(int count, int stride)
    {
        Id = InternalCalls.ComputeBuffer_Create(count, stride);
        if (Id == 0) throw new ArgumentException($"ComputeBuffer({count}, {stride}) could not be created; see the Console.");
        Count = count;
        Stride = stride;
    }

    /// <summary>Uploads <paramref name="data"/> starting at element <paramref name="startIndex"/> (sizeof(T) need not equal Stride).
    /// Uploads land before the frame's dispatches: writing the same range twice in one frame keeps the last data.</summary>
    public void SetData<T>(ReadOnlySpan<T> data, int startIndex = 0) where T : unmanaged
    {
        if (Id == 0) throw new ObjectDisposedException(nameof(ComputeBuffer));
        ReadOnlySpan<byte> bytes = MemoryMarshal.AsBytes(data);
        if (!InternalCalls.ComputeBuffer_SetData(Id, bytes, (long)startIndex * Stride))
            throw new ArgumentException($"{bytes.Length} bytes at element {startIndex} do not fit the buffer ({Count} x {Stride} bytes; sizes are multiples of 4).");
    }

    public void SetData<T>(T[] data, int startIndex = 0) where T : unmanaged => SetData((ReadOnlySpan<T>)data, startIndex);

    public void Destroy()
    {
        if (Id == 0) return;
        InternalCalls.Compute_DestroyResource(Id);
        Id = 0;
    }

    public void Dispose() => Destroy();

    public bool Equals(ComputeBuffer? other) => other is not null && other.Id == Id;
    public override bool Equals(object? obj) => obj is ComputeBuffer other && Equals(other);
    public override int GetHashCode() => Id.GetHashCode();
}

/// <summary>
/// A <c>// @target Compute</c> .wgsl shader. Each object keeps its own parameter values; <see cref="Dispatch(int, int, int)"/>
/// queues the work with the values set at that moment. The engine runs every queued dispatch in call order after the scene
/// update (Update, LateUpdate) and before any camera renders, so materials read the results in the same frame.
/// </summary>
public sealed class ComputeShader : IEquatable<ComputeShader>, IDisposable
{
    // Values of the native ShaderPropertyType.
    private const int k_Float = 0, k_Vec2 = 1, k_Vec3 = 2, k_Vec4 = 3, k_Color = 4, k_Texture = 5, k_StorageTexture = 6, k_StorageBuffer = 7;

    private ulong m_Instance;

    /// <summary>GUID of the .wgsl asset.</summary>
    public ulong UUID { get; }

    internal ComputeShader(ulong assetId)
    {
        UUID = assetId;
    }

    public static ComputeShader? FromAssetUUID(ulong assetId)
        => assetId == 0 ? null : new ComputeShader(assetId);

    /// <summary>Loads a shader by project path, relative to Assets/, e.g. "Shaders/OceanFft.wgsl"; null when there is none.</summary>
    public static ComputeShader? Load(string path) => AssetManager.Load<ComputeShader>(path);

    private ulong Instance
    {
        get
        {
            if (m_Instance == 0) m_Instance = InternalCalls.ComputeShader_Create(UUID);
            return m_Instance;
        }
    }

    public void SetFloat(string name, float value) => Set(name, k_Float, value, 0, 0, 0, 0);
    public void SetInt(string name, int value) => Set(name, k_Float, value, 0, 0, 0, 0);
    public void SetVector(string name, Vector2 value) => Set(name, k_Vec2, value.X, value.Y, 0, 0, 0);
    public void SetVector(string name, Vector3 value) => Set(name, k_Vec3, value.X, value.Y, value.Z, 0, 0);
    public void SetVector(string name, Vector4 value) => Set(name, k_Vec4, value.X, value.Y, value.Z, value.W, 0);
    public void SetColor(string name, Color value) => Set(name, k_Color, value.R, value.G, value.B, value.A, 0);
    /// <summary>A <c>storageTexture</c> property; the format must match the declaration.</summary>
    public void SetTexture(string name, RenderTexture? texture) => Set(name, k_StorageTexture, 0, 0, 0, 0, texture?.Id ?? 0);
    /// <summary>A sampled <c>texture</c> property (an imported texture); null samples the shader's default.</summary>
    public void SetTexture(string name, Texture? texture) => Set(name, k_Texture, 0, 0, 0, 0, texture?.UUID ?? 0);
    /// <summary>A <c>buffer</c> property; the stride must match the declared element type.</summary>
    public void SetBuffer(string name, ComputeBuffer? buffer) => Set(name, k_StorageBuffer, 0, 0, 0, 0, buffer?.Id ?? 0);

    /// <summary>Queues the first <c>@compute</c> kernel with x * y * z workgroups. False when it was not queued (reason in the Console).</summary>
    public bool Dispatch(int x, int y = 1, int z = 1) => InternalCalls.ComputeShader_Dispatch(Instance, null, x, y, z);

    /// <summary>Queues the named <c>@compute</c> function.</summary>
    public bool Dispatch(string kernel, int x, int y = 1, int z = 1) => InternalCalls.ComputeShader_Dispatch(Instance, kernel, x, y, z);

    /// <summary>Queues enough workgroups to cover width x height x depth invocations (the kernel must bounds-check).</summary>
    public bool DispatchThreads(string? kernel, int width, int height = 1, int depth = 1)
    {
        Vector3Int size = GetWorkgroupSize(kernel);
        if (size.X == 0)
        {
            Log.Error($"ComputeShader {UUID}: no kernel '{kernel ?? "(first)"}' or the shader has not parsed; nothing is dispatched");
            return false;
        }
        return InternalCalls.ComputeShader_Dispatch(Instance, kernel,
            (width + size.X - 1) / size.X, (height + size.Y - 1) / size.Y, (depth + size.Z - 1) / size.Z);
    }

    /// <summary>The kernel's <c>@workgroup_size</c> (null = first kernel); zero while the shader has not parsed.</summary>
    public Vector3Int GetWorkgroupSize(string? kernel = null)
    {
        Span<int> size = stackalloc int[3];
        return InternalCalls.ComputeShader_GetKernelSize(Instance, kernel, size) ? new Vector3Int(size[0], size[1], size[2]) : default;
    }

    /// <summary>Releases this object's parameter state; the asset is untouched.</summary>
    public void Dispose()
    {
        if (m_Instance == 0) return;
        InternalCalls.ComputeShader_Destroy(m_Instance);
        m_Instance = 0;
    }

    private void Set(string name, int type, float x, float y, float z, float w, ulong resource)
    {
        ReadOnlySpan<float> values = stackalloc float[4] { x, y, z, w };
        InternalCalls.ComputeShader_SetProperty(Instance, name, type, values, resource);
    }

    public bool Equals(ComputeShader? other) => other is not null && other.UUID == UUID;
    public override bool Equals(object? obj) => obj is ComputeShader other && Equals(other);
    public override int GetHashCode() => UUID.GetHashCode();
}

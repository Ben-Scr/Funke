using System.Runtime.InteropServices;
using Funke.Components;

namespace Funke.Native;

// Direct views of 2D/UI and module-independent component storage for Scene.QueryRef, IJobQuery jobs and command buffers.
// Field names and order are part of the native layout contract checked at startup.

/// <summary>Physics Layer: the collision layer bits of an entity, used by 2D and 3D physics.</summary>
/// <remarks>Physics re-applies it during its next step. <c>Entity.SetLayer</c> also updates existing 2D colliders immediately.</remarks>
[StructLayout(LayoutKind.Sequential)]
public struct NativePhysicsLayer : IComponent
{
    public NativePhysicsLayer() { }

    public ulong Mask = 1;

    internal const string NativeName = "Physics Layer";
}

/// <summary>Animator asset and playback settings; state machine parameters stay on the <see cref="Animator"/> wrapper.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeAnimator : IComponent
{
    public NativeAnimator() { }

    /// <summary>GUID of the .animator controller; 0 = play <see cref="Clip"/>.</summary>
    public ulong Controller;
    /// <summary>GUID of a single .anim clip, used without a controller.</summary>
    public ulong Clip;
    public float Speed = 1f;
    private byte m_UpdateMode;
    public bool ApplyInEditMode;
    private byte m_CullingMode;
    private byte m_DistanceRate;
    public float HalfRateDistance = 20f;
    public float QuarterRateDistance = 40f;

    internal const string NativeName = "Animator";

    public AnimatorUpdateMode UpdateMode
    {
        readonly get => (AnimatorUpdateMode)m_UpdateMode;
        set => m_UpdateMode = (byte)value;
    }

    public AnimationCullingMode CullingMode
    {
        readonly get => (AnimationCullingMode)m_CullingMode;
        set => m_CullingMode = (byte)value;
    }

    public AnimationDistanceRate DistanceRate
    {
        readonly get => (AnimationDistanceRate)m_DistanceRate;
        set => m_DistanceRate = (byte)value;
    }
}

/// <summary>
/// Rect Transform 2D layout input. The world rotation, world scale and resolved rectangle are written by the
/// UI layout pass and are read-only here; set <see cref="LocalRotation"/> and <see cref="LocalScale"/>.
/// </summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeRectTransform : IComponent
{
    public NativeRectTransform() { }

    public Vector2 AnchorMin = new(0.5f, 0.5f);
    public Vector2 AnchorMax = new(0.5f, 0.5f);
    public Vector2 Pivot = new(0.5f, 0.5f);
    public Vector2 AnchoredPosition;
    public Vector2 SizeDelta = new(100f, 100f);
    private float m_RotationRadians;
    private Vector2 m_Scale = new(1f, 1f);
    private float m_LocalRotationRadians;
    public Vector2 LocalScale = new(1f, 1f);
    public bool IgnoreSafeArea;
    public bool FillWidth;
    public bool FillHeight;
    private Vector2 m_ResolvedMin;
    private Vector2 m_ResolvedMax;
    private Vector2 m_ResolvedPivot;
    private bool m_ResolvedValid;

    internal const string NativeName = "Rect Transform 2D";

    /// <summary>Rotation in degrees relative to the parent rect.</summary>
    public float LocalRotation
    {
        readonly get => m_LocalRotationRadians * Mathf.Rad2Deg;
        set => m_LocalRotationRadians = value * Mathf.Deg2Rad;
    }

    /// <summary>World rotation in degrees from the last layout pass.</summary>
    public readonly float Rotation => m_RotationRadians * Mathf.Rad2Deg;
    /// <summary>World scale from the last layout pass.</summary>
    public readonly Vector2 Scale => m_Scale;

    /// <summary>True once the layout pass has placed this rect; until then the Resolved values are zero.</summary>
    public readonly bool IsResolved => m_ResolvedValid;
    /// <summary>Bottom-left corner in UI units from the last layout pass.</summary>
    public readonly Vector2 ResolvedMin => m_ResolvedMin;
    /// <summary>Top-right corner in UI units from the last layout pass.</summary>
    public readonly Vector2 ResolvedMax => m_ResolvedMax;
    public readonly Vector2 ResolvedPivot => m_ResolvedPivot;
}

/// <summary>
/// UI Image appearance. The texture and sprite stay on the <see cref="Funke.UI.Image"/> wrapper,
/// which loads the texture; here they are read-only.
/// </summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeImage : IComponent
{
    public NativeImage() { }

    private TextureHandle m_TextureHandle;
    private ulong m_TextureAssetId;
    public Color Color = new(1f, 1f, 1f, 1f);
    public short SortingOrder;
    public byte SortingLayer;
    private int m_FilterMode = (int)TextureFilter.Bilinear;
    private byte m_Type;
    /// <summary>Slice borders in texture pixels (Sliced and Tiled); all 0 = use the texture's own border.</summary>
    public float BorderLeft;
    public float BorderBottom;
    public float BorderRight;
    public float BorderTop;
    public float BorderScale = 1f;
    /// <summary>GUID of a .material whose shader targets UI; 0 = standard UI shader.</summary>
    public ulong Material;

    internal const string NativeName = "Image";

    public readonly ulong TextureAssetId => m_TextureAssetId;

    public TextureFilter FilterMode
    {
        readonly get => (TextureFilter)m_FilterMode;
        set => m_FilterMode = (int)value;
    }

    public Funke.UI.ImageType Type
    {
        readonly get => (Funke.UI.ImageType)m_Type;
        set => m_Type = (byte)value;
    }
}

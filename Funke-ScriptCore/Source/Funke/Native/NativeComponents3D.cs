using System.Runtime.InteropServices;
using Funke.Components;

namespace Funke.Native;

// Direct views of 3D component storage for Scene.QueryRef, IJobQuery jobs and command buffers.
// Field names and order are part of the native layout contract checked at startup.
// Unlike the wrapper setters, writes here are not clamped: keep values in the Inspector's ranges.

/// <summary>Camera 3D settings. Values take effect at the next render.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeCamera3D : IComponent
{
    public NativeCamera3D() { }

    private byte m_Projection;
    /// <summary>Vertical field of view in degrees.</summary>
    public float FieldOfView = 60f;
    /// <summary>Half the view height in world units (orthographic).</summary>
    public float OrthographicSize = 5f;
    public float NearClip = 0.1f;
    public float FarClip = 1000f;
    public bool PostProcessingEnabled = true;
    private byte m_Background;
    public Color ClearColor = new(0.19f, 0.30f, 0.47f, 1f);
    public Color SkyTopColor = new(0.24f, 0.45f, 0.78f, 1f);
    public Color SkyHorizonColor = new(0.73f, 0.83f, 0.93f, 1f);
    public Color SkyGroundColor = new(0.36f, 0.34f, 0.31f, 1f);
    public float SunSize = 2f;
    public float SkyAmbient = 0.5f;
    /// <summary>GUID of the skybox .material; 0 = procedural sky.</summary>
    public ulong SkyboxMaterial;
    public bool AmbientFromSkybox;
    public bool FogEnabled;
    public Color FogColor = new(0.73f, 0.83f, 0.93f, 1f);
    public float FogStart = 40f;
    public float FogEnd = 160f;
    private byte m_RenderTarget;
    private byte m_ClearMode;
    private int m_RenderOrder;
    private float m_ViewportX;
    private float m_ViewportY;
    private float m_ViewportWidth = 1;
    private float m_ViewportHeight = 1;
    /// <summary>Image-based ambient light and reflections from <see cref="EnvironmentMap"/> or the captured sky.</summary>
    public bool EnvironmentLighting;
    /// <summary>GUID of an equirectangular panorama texture; 0 = capture the camera's sky.</summary>
    public ulong EnvironmentMap;
    public float EnvironmentIntensity = 1f;
    /// <summary>Degrees around +Y applied to <see cref="EnvironmentMap"/> lookups.</summary>
    public float EnvironmentRotation;
    /// <summary>Seconds between recaptures of an animated sky; 0 = only when its inputs change.</summary>
    public float EnvironmentRefreshInterval;
    /// <summary>Air that catches the light of the sun, point and spot lights.</summary>
    public bool VolumetricFog;
    public Color VolumetricFogColor = new(1f, 1f, 1f, 1f);
    public float VolumetricDensity = 0.03f;
    public float VolumetricHeight = 0f;
    public float VolumetricHeightFalloff = 0f;
    public float VolumetricAnisotropy = 0.5f;
    public float VolumetricLightIntensity = 1f;
    public float VolumetricAmbient = 0.25f;
    public float VolumetricDistance = 64f;

    public CameraOutput Output
    {
        readonly get => new((CameraTarget)m_RenderTarget, m_ViewportX, m_ViewportY, m_ViewportWidth,
            m_ViewportHeight, m_RenderOrder, (CameraClear)m_ClearMode);
        set
        {
            m_RenderTarget = (byte)value.Target;
            m_ClearMode = (byte)value.Clear;
            m_RenderOrder = value.Order;
            m_ViewportX = value.X;
            m_ViewportY = value.Y;
            m_ViewportWidth = value.Width;
            m_ViewportHeight = value.Height;
        }
    }

    internal const string NativeName = "Camera 3D";

    public CameraProjection Projection
    {
        readonly get => (CameraProjection)m_Projection;
        set => m_Projection = (byte)value;
    }

    public CameraBackground Background
    {
        readonly get => (CameraBackground)m_Background;
        set => m_Background = (byte)value;
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeDirectionalLight : IComponent
{
    public NativeDirectionalLight() { }

    public Color Color = new(1f, 0.96f, 0.9f, 1f);
    public float Intensity = 1f;
    public Color Ambient = new(0.22f, 0.24f, 0.28f, 1f);
    public bool CastShadows = true;
    /// <summary>Apparent diameter in degrees; above 0 shadow edges soften with the distance to their caster.</summary>
    public float AngularSize;

    internal const string NativeName = "Directional Light";
}

[StructLayout(LayoutKind.Sequential)]
public struct NativePointLight : IComponent
{
    public NativePointLight() { }

    public Color Color = new(1f, 1f, 1f, 1f);
    /// <summary>Keep at 0 or above.</summary>
    public float Intensity = 4f;
    /// <summary>World units; keep at 0 or above.</summary>
    public float Range = 10f;
    /// <summary>Opt-in point/spot shadows; see <see cref="PointLight.CastShadows"/>.</summary>
    public bool CastShadows;
    /// <summary>Scales the shadow depth and normal offsets; 0 to 10.</summary>
    public float ShadowBias = 1f;
    /// <summary>Casters closer to the light than this cast no shadow; 0.01 to 100.</summary>
    public float ShadowNearPlane = 0.1f;

    internal const string NativeName = "Point Light";
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeSpotLight : IComponent
{
    public NativeSpotLight() { }

    public Color Color = new(1f, 1f, 1f, 1f);
    public float Intensity = 6f;
    public float Range = 15f;
    /// <summary>Half angle in degrees with full intensity; 0 to 89.9.</summary>
    public float InnerAngle = 20f;
    /// <summary>Half angle in degrees where the light ends; 0 to 89.9.</summary>
    public float OuterAngle = 30f;
    /// <summary>Opt-in point/spot shadows; see <see cref="PointLight.CastShadows"/>.</summary>
    public bool CastShadows;
    /// <summary>Scales the shadow depth and normal offsets; 0 to 10.</summary>
    public float ShadowBias = 1f;
    /// <summary>Casters closer to the light than this cast no shadow; 0.01 to 100.</summary>
    public float ShadowNearPlane = 0.1f;

    internal const string NativeName = "Spot Light";
}

/// <summary>
/// The mesh and material slots of a Mesh Renderer. Color, Lit and CastShadows stay on the
/// <see cref="MeshRenderer"/> wrapper, because they sit behind non-plain native data.
/// </summary>
/// <remarks>Writing <see cref="CustomMesh"/> here keeps the per-slot material overrides; the wrapper's setter clears them.</remarks>
[StructLayout(LayoutKind.Sequential)]
public struct NativeMeshRenderer : IComponent
{
    public NativeMeshRenderer() { }

    private byte m_Mesh;
    /// <summary>GUID of a mesh asset or a <see cref="Funke.Mesh"/> made with <c>Mesh.Create()</c>; 0 = use <see cref="Mesh"/>.</summary>
    public ulong CustomMesh;
    /// <summary>GUID of the .material; 0 = default material.</summary>
    public ulong Material;

    internal const string NativeName = "Mesh Renderer";

    /// <summary>The built-in primitive drawn while <see cref="CustomMesh"/> is 0.</summary>
    public PrimitiveMesh Mesh
    {
        readonly get => (PrimitiveMesh)m_Mesh;
        set => m_Mesh = (byte)value;
    }
}

/// <summary>The model and material slots of a Skinned Mesh Renderer; playback stays on the wrapper.</summary>
/// <remarks>Writing <see cref="Model"/> here keeps the per-slot material overrides; the wrapper clears them.</remarks>
[StructLayout(LayoutKind.Sequential)]
public struct NativeSkinnedMeshRenderer : IComponent
{
    public ulong Model;
    public ulong Material;

    internal const string NativeName = "Skinned Mesh Renderer";
}

/// <summary>
/// Character Controller 3D. Set <see cref="MoveVelocity"/> every frame to walk; the physics step reads it.
/// Grounding and the resulting velocity are written by the physics step and are read-only here.
/// </summary>
/// <remarks>Changing Radius, Height, Center or SkinWidth rebuilds the collision shape: avoid doing it every frame.</remarks>
[StructLayout(LayoutKind.Sequential)]
public struct NativeCharacterController3D : IComponent
{
    public NativeCharacterController3D() { }

    public float Radius = 0.4f;
    public float Height = 1.8f;
    public Vector3 Center = new(0f, 0.9f, 0f);
    /// <summary>Steepest walkable slope in degrees.</summary>
    public float MaxSlope = 45f;
    public float StepHeight = 0.3f;
    public float SkinWidth = 0.02f;
    public float GravityScale = 1f;
    public bool Interpolate = true;
    public bool HasBody;
    /// <summary>Largest force in newtons dynamic bodies are pushed with.</summary>
    public float PushStrength;
    /// <summary>Desired horizontal velocity in world units per second.</summary>
    public Vector3 MoveVelocity;
    private float m_PendingJumpSpeed;
    private bool m_IsGrounded;
    private bool m_IsOnSteepGround;
    private Vector3 m_Velocity;
    private Vector3 m_GroundNormal;

    internal const string NativeName = "Character Controller 3D";

    public readonly bool IsGrounded => m_IsGrounded;
    public readonly bool IsOnSteepGround => m_IsOnSteepGround;
    /// <summary>Velocity after the last physics step.</summary>
    public readonly Vector3 Velocity => m_Velocity;
    public readonly Vector3 GroundNormal => m_GroundNormal;

    /// <summary>Jumps at the next physics step with this upward speed; ignored while not grounded.</summary>
    public void Jump(float speed)
    {
        if (m_IsGrounded && speed > 0f) m_PendingJumpSpeed = speed;
    }
}

/// <summary>A Reflection Probe; see <see cref="ReflectionProbe"/>.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeReflectionProbe : IComponent
{
    public NativeReflectionProbe() { }

    /// <summary>Full size of the box in world units.</summary>
    public Vector3 BoxSize = new(10f, 10f, 10f);
    /// <summary>Centre of the box relative to the entity, along its axes.</summary>
    public Vector3 BoxOffset;
    /// <summary>World units from the box walls inwards over which the probe fades in.</summary>
    public float BlendDistance = 1f;
    public float Intensity = 1f;
    /// <summary>Where boxes overlap, the higher priority covers the lower one.</summary>
    public int Priority;
    /// <summary>Seconds between captures; 0 = once.</summary>
    public float RefreshInterval;
    public bool BoxProjection = true;
    /// <summary>Physics layers drawn into the capture.</summary>
    public ulong LayerMask = ulong.MaxValue;
    /// <summary>Change it to ask for a new capture.</summary>
    public uint CaptureRequest;

    internal const string NativeName = "Reflection Probe";
}

/// <summary>A Light Probe Volume; see <see cref="LightProbeVolume"/>.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeLightProbeVolume : IComponent
{
    public NativeLightProbeVolume() { }

    /// <summary>Full size of the box in world units.</summary>
    public Vector3 BoxSize = new(20f, 8f, 20f);
    /// <summary>World units between probes.</summary>
    public float ProbeSpacing = 2f;
    /// <summary>World units beyond the box walls over which the volume fades out.</summary>
    public float BlendDistance = 1f;
    public float Intensity = 1f;
    /// <summary>How far the probes see geometry; everything beyond counts as sky.</summary>
    public float CaptureDistance = 50f;
    /// <summary>Seconds between updates of the whole box; 0 = until settled.</summary>
    public float RefreshInterval;
    /// <summary>Probes captured per frame by a repeated update, 1 to 32.</summary>
    public int ProbesPerFrame = 2;
    /// <summary>Where boxes overlap, the higher priority covers the lower one.</summary>
    public int Priority;
    /// <summary>Physics layers the probes see.</summary>
    public ulong LayerMask = ulong.MaxValue;
    /// <summary>Change it to ask for a new capture.</summary>
    public uint CaptureRequest;

    internal const string NativeName = "Light Probe Volume";
}

/// <summary>A Planar Reflection; see <see cref="PlanarReflection"/>.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativePlanarReflection : IComponent
{
    public NativePlanarReflection() { }

    /// <summary>Reflection image size relative to the camera viewport; 0.1 to 1.</summary>
    public float ResolutionScale = 0.5f;
    /// <summary>World units below the plane that are still reflected; 0 to 10.</summary>
    public float ClipOffset = 0.05f;
    /// <summary>Physics layers drawn into the reflection.</summary>
    public ulong LayerMask = ulong.MaxValue;
    public bool IncludeParticles = true;

    internal const string NativeName = "Planar Reflection";
}

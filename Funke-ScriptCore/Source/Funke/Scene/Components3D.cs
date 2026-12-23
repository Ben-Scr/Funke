using Funke.Interop;

namespace Funke;

// Values must match the native PrimitiveMeshType (serialized as int).
public enum PrimitiveMesh
{
    Cube = 0,
    Sphere = 1,
    Plane = 2,
    Cylinder = 3,
}

public enum CameraProjection
{
    Perspective = 0,
    Orthographic = 1,
}

// Values must match the native CameraBackground.
public enum CameraBackground
{
    Skybox = 0,
    SolidColor = 1,
}

// ── Transform3D ─────────────────────────────────────────────────────

/// <summary>Position, rotation (Euler degrees) and scale relative to the parent's Transform3D.</summary>
public class Transform3D : Component
{
    /// <summary>Read/write position relative to the parent; alias of Position.</summary>
    public Vector3 LocalPosition { get => Position; set => Position = value; }

    /// <summary>Position relative to the parent (local space). Transform2D.Position is world space instead; read WorldPosition for the world position.</summary>
    public Vector3 Position
    {
        get => InternalCalls.Transform3D_GetPosition(RequireComponent<Transform3D>());
        set => InternalCalls.Transform3D_SetPosition(RequireComponent<Transform3D>(), value);
    }

    /// <summary>Rotation relative to the parent as Euler angles in degrees: X = pitch, Y = yaw, Z = roll. WorldRotation composes the parents.</summary>
    public Vector3 Rotation
    {
        get => InternalCalls.Transform3D_GetRotation(RequireComponent<Transform3D>());
        set => InternalCalls.Transform3D_SetRotation(RequireComponent<Transform3D>(), value);
    }

    /// <summary>Local rotation; stored as the existing Euler degrees, preserving scene and prefab formats.</summary>
    public Quaternion LocalRotation
    {
        get => Quaternion.Euler(Rotation);
        set => Rotation = value.EulerAngles;
    }

    /// <summary>Composes current ancestor rotations, independent of scale/shear and cached world matrices.</summary>
    public Quaternion WorldRotation
    {
        get => ParentRotation() * LocalRotation;
        set => LocalRotation = Quaternion.Inverse(ParentRotation()) * value;
    }

    internal Quaternion ParentRotation()
    {
        RequireComponent<Transform3D>();
        Quaternion rotation = Quaternion.Identity;
        Entity? parent = Entity.Parent;
        int depth = 0;
        while (parent != null && parent != Entity.Invalid)
        {
            if (++depth > 1024) throw new System.InvalidOperationException("Transform hierarchy exceeds 1024 ancestors or contains a cycle.");
            if (parent.GetComponent<Transform3D>() is { } transform) rotation = transform.LocalRotation * rotation;
            parent = parent.Parent;
        }
        return rotation;
    }

    /// <summary>Sets both local pose fields on the engine thread. Retains authored scale.</summary>
    public void SetLocalPose(Vector3 position, Quaternion rotation)
    {
        Vector3.ValidateFinite(position, nameof(position));
        if (!Quaternion.IsValidRotation(rotation)) throw new System.ArgumentOutOfRangeException(nameof(rotation));
        ulong id = RequireComponent<Transform3D>();
        Vector3 degrees = rotation.EulerAngles;
        InternalCalls.Transform3D_SetPosition(id, position);
        InternalCalls.Transform3D_SetRotation(id, degrees);
    }

    /// <summary>Scale relative to the parent.</summary>
    public Vector3 Scale
    {
        get => InternalCalls.Transform3D_GetScale(RequireComponent<Transform3D>());
        set => InternalCalls.Transform3D_SetScale(RequireComponent<Transform3D>(), value);
    }

    /// <summary>World position composed from the current local poses of this entity and its parents, so it is right in OnStart and directly after a move. Unlike Transform2D.WorldPosition, this has no setter; use SetWorldPosition(position).</summary>
    public Vector3 WorldPosition => InternalCalls.Transform3D_GetWorldPosition(RequireComponent<Transform3D>());

    /// <summary>World-space forward direction (local -Z).</summary>
    public Vector3 Forward => InternalCalls.Transform3D_GetForward(RequireComponent<Transform3D>());
    public Vector3 Right => InternalCalls.Transform3D_GetRight(RequireComponent<Transform3D>());
    public Vector3 Up => InternalCalls.Transform3D_GetUp(RequireComponent<Transform3D>());
}

// ── Camera3D ────────────────────────────────────────────────────────

public sealed class CameraFollowRig : Component
{
    private ulong ComponentId => RequireComponent<CameraFollowRig>();

    public Entity? Target
    {
        get
        {
            ulong target = InternalCalls.CameraFollowRig_GetTarget(ComponentId);
            return target == 0 ? null : new Entity(target);
        }
        set
        {
            if (value?.IsPrefabAsset == true || !InternalCalls.CameraFollowRig_SetTarget(ComponentId, value?.ID ?? 0))
                throw new ArgumentException("Target must be another live entity in the same scene.", nameof(value));
        }
    }

    public Vector3 Offset
    {
        get => InternalCalls.CameraFollowRig_GetOffset(ComponentId);
        set
        {
            if (!float.IsFinite(value.X) || !float.IsFinite(value.Y) || !float.IsFinite(value.Z))
                throw new ArgumentOutOfRangeException(nameof(value));
            InternalCalls.CameraFollowRig_SetOffset(ComponentId, value);
        }
    }

    public float Damping
    {
        get => InternalCalls.CameraFollowRig_GetDamping(ComponentId);
        set
        {
            if (!float.IsFinite(value) || value < 0) throw new ArgumentOutOfRangeException(nameof(value));
            InternalCalls.CameraFollowRig_SetDamping(ComponentId, value);
        }
    }

    public bool Orbit
    {
        get => InternalCalls.CameraFollowRig_GetOrbit(ComponentId);
        set => InternalCalls.CameraFollowRig_SetOrbit(ComponentId, value);
    }

    public float Yaw
    {
        get => InternalCalls.CameraFollowRig_GetYaw(ComponentId);
        set
        {
            if (!float.IsFinite(value)) throw new ArgumentOutOfRangeException(nameof(value));
            InternalCalls.CameraFollowRig_SetYaw(ComponentId, value);
        }
    }

    /// <summary>Orbit pitch in degrees (-89..89), the camera's X rotation: negative looks down at the target
    /// from above (default -15), positive looks up from below.</summary>
    public float Pitch
    {
        get => InternalCalls.CameraFollowRig_GetPitch(ComponentId);
        set
        {
            if (!float.IsFinite(value) || value < -89 || value > 89) throw new ArgumentOutOfRangeException(nameof(value));
            InternalCalls.CameraFollowRig_SetPitch(ComponentId, value);
        }
    }

    public float Distance
    {
        get => InternalCalls.CameraFollowRig_GetDistance(ComponentId);
        set
        {
            if (!float.IsFinite(value) || value <= 0) throw new ArgumentOutOfRangeException(nameof(value));
            InternalCalls.CameraFollowRig_SetDistance(ComponentId, value);
        }
    }

    public bool LookAtTarget
    {
        get => InternalCalls.CameraFollowRig_GetLookAtTarget(ComponentId);
        set => InternalCalls.CameraFollowRig_SetLookAtTarget(ComponentId, value);
    }

    public void Reset() => InternalCalls.CameraFollowRig_Reset(ComponentId);
}

public class Camera3D : Component
{
    public CameraOutput Output
    {
        get => InternalCalls.GetCameraOutput(RequireComponent<Camera3D>(), 3, out _);
        set => InternalCalls.SetCameraOutput(RequireComponent<Camera3D>(), 3, value);
    }

    public CameraPixelRect PixelRect
    {
        get
        {
            InternalCalls.GetCameraOutput(RequireComponent<Camera3D>(), 3, out var rect);
            return rect;
        }
    }

    /// <summary>
    /// Renders this camera into a texture of this pixel size (1 to 4096; 0 follows <see cref="Output"/>'s rectangle on
    /// the game surface) instead of the screen, for UI previews, minimaps and mirrors. Calling it again resizes it.
    /// </summary>
    public CameraTexture RenderToTexture(int width, int height, CameraTextureUpdate update = CameraTextureUpdate.EveryFrame) =>
        CameraTexture.Acquire(RequireComponent<Camera3D>(), 3, width, height, update);

    /// <summary>The texture this camera renders into, null while it draws the screen.</summary>
    public CameraTexture? TargetTexture => CameraTexture.Find(RequireComponent<Camera3D>(), 3);

    /// <summary>Enables this camera's Post Processing effects; global graphics settings must also allow them.</summary>
    public bool PostProcessingEnabled
    {
        get => InternalCalls.Camera3D_GetPostProcessingEnabled(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetPostProcessingEnabled(RequireComponent<Camera3D>(), value);
    }

    /// <summary>Topmost camera of this kind at a game-surface point. A transparent layer of another kind passes input through.</summary>
    public static Camera3D? AtScreenPoint(Vector2 point)
    {
        ulong id = InternalCalls.CameraAt(3, point);
        if (id == ulong.MaxValue) return Main;
        return id == 0 ? null : new Entity(id).GetComponent<Camera3D>();
    }

    public static Camera3D? Main
    {
        get
        {
            ulong entityId = InternalCalls.Camera3D_GetMainEntity();
            if (entityId == 0) return null;
            return new Entity(entityId).GetComponent<Camera3D>();
        }
    }

    /// <summary>
    /// The ray from the camera through a screen point (viewport pixels, origin top-left, as <c>Input.MousePosition</c>
    /// and touch positions). It starts on the near plane; combine it with <c>Physics3D.Raycast(ray, out hit)</c> to pick.
    /// </summary>
    public Ray ScreenPointToRay(Vector2 screenPoint)
    {
        InternalCalls.Camera3D_ScreenPointToRay(RequireComponent<Camera3D>(), screenPoint, out Ray ray);
        return ray;
    }

    /// <summary>False when the camera cannot project the viewport point; pixels use a top-left origin.</summary>
    public bool TryScreenPointToRay(Vector2 screenPoint, out Ray ray)
    {
        ray = default;
        if (!float.IsFinite(screenPoint.X) || !float.IsFinite(screenPoint.Y)) return false;
        ulong id = RequireComponent<Camera3D>();
        CameraOutput output = InternalCalls.GetCameraOutput(id, 3, out var rect);
        if (output.Target != CameraTarget.Automatic && !rect.Contains(screenPoint)) return false;
        if (!InternalCalls.Camera3D_ScreenPointToRay(id, screenPoint, out Ray candidate)
            || !Vector3.IsFinite(candidate.Origin) || !Vector3.IsFinite(candidate.Direction)
            || candidate.Direction.LengthSquared() < 0.5f) return false;
        ray = candidate;
        return true;
    }

    /// <summary>
    /// Screen position (viewport pixels, origin top-left) of a world point; Z is its distance in front of the camera.
    /// Returns false when the point is behind the camera.
    /// </summary>
    public bool WorldToScreenPoint(Vector3 worldPoint, out Vector3 screenPoint) =>
        InternalCalls.Camera3D_WorldToScreenPoint(RequireComponent<Camera3D>(), worldPoint, out screenPoint);

    /// <inheritdoc cref="TryWorldToScreenPoint(Vector3, out Vector3, out ScreenPointStatus)"/>
    public bool TryWorldToScreenPoint(Vector3 worldPoint, out Vector3 screenPoint) => TryWorldToScreenPoint(worldPoint, out screenPoint, out _);

    /// <summary>
    /// Screen position (pixels, origin top-left) of a world point, with its depth in front of the camera in Z. True when the
    /// point is in front of the camera; <paramref name="status"/> then says whether it is <see cref="ScreenPointStatus.Visible"/>
    /// or <see cref="ScreenPointStatus.OutsideViewport"/>. False for <see cref="ScreenPointStatus.BehindCamera"/> (the screen
    /// point keeps the raw projection, Z ≤ 0) and <see cref="ScreenPointStatus.Unavailable"/> (screen point zero).
    /// Near and far clip planes are not tested.
    /// </summary>
    public bool TryWorldToScreenPoint(Vector3 worldPoint, out Vector3 screenPoint, out ScreenPointStatus status)
    {
        screenPoint = default;
        status = ScreenPointStatus.Unavailable;
        ulong id = RequireComponent<Camera3D>();
        // Same surface the native projection uses; zero means the native call has nothing to project onto.
        CameraPixelRect rect = PixelRect;
        Vector2 size = rect.Size;
        if (!Vector3.IsFinite(worldPoint) || !CameraUtility.HasArea(size)) return false;
        InternalCalls.Camera3D_WorldToScreenPoint(id, worldPoint, out Vector3 projected);
        status = CameraUtility.Classify(new Vector2(projected.X, projected.Y) - rect.Origin, projected.Z, size);
        if (status == ScreenPointStatus.Unavailable) return false;
        screenPoint = projected;
        return status != ScreenPointStatus.BehindCamera;
    }

    /// <summary>
    /// The world point at a screen point (pixels, origin top-left) and <paramref name="depth"/>: the distance in front of
    /// the camera along its view axis (local -Z), the Z that <see cref="WorldToScreenPoint"/> returns, not the distance
    /// along the ray. Perspective cameras need a depth above 0; orthographic cameras take any finite depth.
    /// </summary>
    public bool TryScreenToWorldPoint(Vector2 screenPoint, float depth, out Vector3 worldPoint)
    {
        worldPoint = default;
        if (!float.IsFinite(depth) || !TryScreenPointToRay(screenPoint, out Ray ray)) return false;
        if (depth <= 0 && Projection == CameraProjection.Perspective) return false;
        // Measure depth with the native projection so view conventions (rigid camera transform, clamped near plane) match.
        ulong id = RequireComponent<Camera3D>();
        InternalCalls.Camera3D_WorldToScreenPoint(id, ray.Origin, out Vector3 start);
        InternalCalls.Camera3D_WorldToScreenPoint(id, ray.Origin + ray.Direction, out Vector3 step);
        float depthPerUnit = step.Z - start.Z;
        if (!float.IsFinite(start.Z) || !(depthPerUnit > 1e-6f)) return false;
        Vector3 candidate = ray.GetPoint((depth - start.Z) / depthPerUnit);
        if (!Vector3.IsFinite(candidate)) return false;
        worldPoint = candidate;
        return true;
    }

    /// <summary>Throws <see cref="ArgumentOutOfRangeException"/> for a non-finite or (perspective) non-positive depth and
    /// <see cref="InvalidOperationException"/> when the camera cannot project; see <see cref="TryScreenToWorldPoint"/>.</summary>
    public Vector3 ScreenToWorldPoint(Vector2 screenPoint, float depth)
    {
        if (!float.IsFinite(depth) || (depth <= 0 && Projection == CameraProjection.Perspective))
            throw new ArgumentOutOfRangeException(nameof(depth), depth, "Depth must be finite, and above 0 for a perspective camera.");
        return TryScreenToWorldPoint(screenPoint, depth, out Vector3 world)
            ? world
            : throw new InvalidOperationException("Camera cannot project the screen point.");
    }

    /// <summary>Uses Z as the depth, so it inverts <see cref="WorldToScreenPoint"/>.</summary>
    public Vector3 ScreenToWorldPoint(Vector3 screenPoint) => ScreenToWorldPoint(new Vector2(screenPoint.X, screenPoint.Y), screenPoint.Z);

    /// <inheritdoc cref="CameraUtility.ScreenToViewportPoint(Vector2)"/>
    public Vector2 ScreenToViewportPoint(Vector2 screenPoint) => PixelRect.ToViewport(screenPoint);

    /// <inheritdoc cref="CameraUtility.ViewportToScreenPoint(Vector2)"/>
    public Vector2 ViewportToScreenPoint(Vector2 viewportPoint) => PixelRect.ToScreen(viewportPoint);

    public CameraProjection Projection
    {
        get => (CameraProjection)InternalCalls.Camera3D_GetProjection(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetProjection(RequireComponent<Camera3D>(), (int)value);
    }

    /// <summary>Vertical field of view in degrees.</summary>
    public float FieldOfView
    {
        get => InternalCalls.Camera3D_GetFieldOfView(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetFieldOfView(RequireComponent<Camera3D>(), value);
    }

    public float OrthographicSize
    {
        get => InternalCalls.Camera3D_GetOrthographicSize(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetOrthographicSize(RequireComponent<Camera3D>(), value);
    }

    public float NearClip
    {
        get => InternalCalls.Camera3D_GetNearClip(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetNearClip(RequireComponent<Camera3D>(), value);
    }

    public float FarClip
    {
        get => InternalCalls.Camera3D_GetFarClip(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetFarClip(RequireComponent<Camera3D>(), value);
    }

    /// <summary>Used when Background is SolidColor.</summary>
    public Color ClearColor
    {
        get => InternalCalls.Camera3D_GetClearColor(RequireComponent<Camera3D>());
        set => InternalCalls.Camera3D_SetClearColor(RequireComponent<Camera3D>(), value);
    }

    public CameraBackground Background
    {
        get => (CameraBackground)(int)ReadSky()[0];
        set => WriteSky(v => v[0] = (int)value);
    }

    public Color SkyTopColor
    {
        get => ReadSkyColor(1);
        set => WriteSky(v => PutColor(v, 1, value));
    }

    public Color SkyHorizonColor
    {
        get => ReadSkyColor(5);
        set => WriteSky(v => PutColor(v, 5, value));
    }

    public Color SkyGroundColor
    {
        get => ReadSkyColor(9);
        set => WriteSky(v => PutColor(v, 9, value));
    }

    /// <summary>Angular radius in degrees of the sun disc drawn towards the main DirectionalLight; 0 hides it.</summary>
    public float SunSize
    {
        get => ReadSky()[13];
        set => WriteSky(v => v[13] = value);
    }

    /// <summary>How strongly the sky colors light meshes as hemispheric ambient (0 = off).</summary>
    public float SkyAmbient
    {
        get => ReadSky()[14];
        set => WriteSky(v => v[14] = value);
    }

    /// <summary>Light meshes with the <see cref="SkyboxMaterial"/>'s colors (gradient colors, averaged panorama or cube faces) instead of the sky colors above.</summary>
    public bool AmbientFromSkybox
    {
        get => ReadSky()[15] >= 0.5f;
        set => WriteSky(v => v[15] = value ? 1.0f : 0.0f);
    }

    /// <summary>Distance fog over meshes (materials can opt out, e.g. a sky dome).</summary>
    public bool FogEnabled
    {
        get => ReadSky()[16] >= 0.5f;
        set => WriteSky(v => v[16] = value ? 1.0f : 0.0f);
    }

    /// <summary>What distant meshes fade into; match the sky's horizon so they dissolve into it.</summary>
    public Color FogColor
    {
        get => ReadSkyColor(17);
        set => WriteSky(v => PutColor(v, 17, value));
    }

    /// <summary>Distance from the camera where the fog begins.</summary>
    public float FogStart
    {
        get => ReadSky()[21];
        set => WriteSky(v => v[21] = value);
    }

    /// <summary>Distance from the camera where meshes are fully fogged.</summary>
    public float FogEnd
    {
        get => ReadSky()[22];
        set => WriteSky(v => v[22] = value);
    }

    /// <summary>Material whose shader targets Skybox, drawn instead of the gradient when Background is Skybox; null uses the gradient. Sky ambient keeps using the colors above.</summary>
    public Material? SkyboxMaterial
    {
        get => Material.FromAssetUUID(InternalCalls.Camera3D_GetSkyboxMaterial(RequireComponent<Camera3D>()));
        set => InternalCalls.Camera3D_SetSkyboxMaterial(RequireComponent<Camera3D>(), value?.UUID ?? 0);
    }

    /// <summary>Image-based lighting: ambient light and reflections come from <see cref="EnvironmentMap"/>, or the camera's sky captured into a cubemap, blurred by each material's roughness. Off by default.</summary>
    public bool EnvironmentLighting
    {
        get => NativeCamera.EnvironmentLighting;
        set => NativeCamera.EnvironmentLighting = value;
    }

    /// <summary>Equirectangular (2:1) panorama to light and reflect (.hdr = linear HDR, other formats sRGB); null captures the camera's sky.</summary>
    public Texture? EnvironmentMap
    {
        get => Texture.FromAssetUUID(NativeCamera.EnvironmentMap);
        set => NativeCamera.EnvironmentMap = value?.UUID ?? 0;
    }

    /// <summary>Multiplier on the environment's light; 1 is the sky as drawn.</summary>
    public float EnvironmentIntensity
    {
        get => NativeCamera.EnvironmentIntensity;
        set => NativeCamera.EnvironmentIntensity = MathF.Max(value, 0f);
    }

    /// <summary>Degrees around the vertical axis applied to <see cref="EnvironmentMap"/>, like the Panoramic Sky's rotation.</summary>
    public float EnvironmentRotation
    {
        get => NativeCamera.EnvironmentRotation;
        set => NativeCamera.EnvironmentRotation = value;
    }

    /// <summary>Seconds between recaptures of a sky shader that animates on its own; 0 recaptures only when the sky's colors, material, sun or map change.</summary>
    public float EnvironmentRefreshInterval
    {
        get => NativeCamera.EnvironmentRefreshInterval;
        set => NativeCamera.EnvironmentRefreshInterval = MathF.Max(value, 0f);
    }

    /// <summary>Air that catches light: sun shafts through shadows and a glow around point and spot lights. Off by default; quality is <see cref="RenderSettings.VolumetricFog"/>.</summary>
    public bool VolumetricFog
    {
        get => NativeCamera.VolumetricFog;
        set => NativeCamera.VolumetricFog = value;
    }

    /// <summary>Tint of the light the volumetric fog catches.</summary>
    public Color VolumetricFogColor
    {
        get => NativeCamera.VolumetricFogColor;
        set => NativeCamera.VolumetricFogColor = value;
    }

    /// <summary>How much light the air catches per world unit. 0.02 to 0.05 is dusty air, 0.3 thick fog.</summary>
    public float VolumetricDensity
    {
        get => NativeCamera.VolumetricDensity;
        set => NativeCamera.VolumetricDensity = Math.Clamp(value, 0f, 10f);
    }

    /// <summary>World height up to which the fog has its full density.</summary>
    public float VolumetricHeight
    {
        get => NativeCamera.VolumetricHeight;
        set => NativeCamera.VolumetricHeight = Math.Clamp(value, -100000f, 100000f);
    }

    /// <summary>How fast the fog thins out above <see cref="VolumetricHeight"/>; 0 keeps the same density everywhere.</summary>
    public float VolumetricHeightFalloff
    {
        get => NativeCamera.VolumetricHeightFalloff;
        set => NativeCamera.VolumetricHeightFalloff = Math.Clamp(value, 0f, 10f);
    }

    /// <summary>Above 0, fog glows most when looking towards the light; 0 scatters evenly; below 0 it glows with the light behind the camera.</summary>
    public float VolumetricAnisotropy
    {
        get => NativeCamera.VolumetricAnisotropy;
        set => NativeCamera.VolumetricAnisotropy = Math.Clamp(value, -0.95f, 0.95f);
    }

    /// <summary>Multiplier on the light of the sun, point and spot lights in the fog.</summary>
    public float VolumetricLightIntensity
    {
        get => NativeCamera.VolumetricLightIntensity;
        set => NativeCamera.VolumetricLightIntensity = Math.Clamp(value, 0f, 16f);
    }

    /// <summary>How much of the ambient light brightens the fog. Ambient light is not shadowed; keep it low indoors.</summary>
    public float VolumetricAmbient
    {
        get => NativeCamera.VolumetricAmbient;
        set => NativeCamera.VolumetricAmbient = Math.Clamp(value, 0f, 16f);
    }

    /// <summary>World units from the camera that the fog covers.</summary>
    public float VolumetricDistance
    {
        get => NativeCamera.VolumetricDistance;
        set => NativeCamera.VolumetricDistance = Math.Clamp(value, 1f, 1000f);
    }

    private ref Native.NativeCamera3D NativeCamera
    {
        get
        {
            RequireComponent<Camera3D>();
            return ref Entity.GetRefOrThrow<Native.NativeCamera3D>();
        }
    }

    private float[] ReadSky()
    {
        var values = new float[InternalCalls.CameraSkyValueCount];
        InternalCalls.Camera3D_GetSky(RequireComponent<Camera3D>(), values);
        return values;
    }

    private Color ReadSkyColor(int index)
    {
        float[] v = ReadSky();
        return new Color(v[index], v[index + 1], v[index + 2], v[index + 3]);
    }

    private void WriteSky(System.Action<float[]> change)
    {
        float[] values = ReadSky();
        change(values);
        InternalCalls.Camera3D_SetSky(RequireComponent<Camera3D>(), values);
    }

    private static void PutColor(float[] values, int index, Color color)
    {
        values[index] = color.R; values[index + 1] = color.G; values[index + 2] = color.B; values[index + 3] = color.A;
    }
}

// ── MeshRenderer ────────────────────────────────────────────────────

public class MeshRenderer : Component
{
    /// <summary>This renderer's own values for the shader's <c>@property instance</c> declarations.</summary>
    public MaterialInstanceValues InstanceValues => new(RequireComponent<MeshRenderer>());

    /// <summary>Imported material slots. Primitives and geometry-only OBJ files have zero slots.</summary>
    public int MaterialSlotCount => InternalCalls.MeshRenderer_GetMaterialSlotCount(RequireComponent<MeshRenderer>(), 0);
    public string GetMaterialSlotName(int slot)
    {
        CheckMaterialSlot(slot);
        return InternalCalls.MeshRenderer_GetMaterialSlotName(RequireComponent<MeshRenderer>(), 0, slot);
    }
    /// <summary>The override for this slot; null inherits the imported material. A whole-model Material takes precedence.</summary>
    public Material? GetMaterialOverride(int slot)
    {
        CheckMaterialSlot(slot);
        return global::Funke.Material.FromAssetUUID(InternalCalls.MeshRenderer_GetMaterialSlotOverride(RequireComponent<MeshRenderer>(), 0, slot));
    }
    /// <summary>Overrides one imported material. Null restores it; unique material names preserve the assignment across reordering.</summary>
    public void SetMaterialOverride(int slot, Material? material)
    {
        CheckMaterialSlot(slot);
        if (!InternalCalls.MeshRenderer_SetMaterialSlotOverride(RequireComponent<MeshRenderer>(), 0, slot, material?.UUID ?? 0))
            throw new InvalidOperationException("The model material slot is no longer available.");
    }
    private void CheckMaterialSlot(int slot)
    {
        if ((uint)slot >= (uint)MaterialSlotCount) throw new ArgumentOutOfRangeException(nameof(slot));
    }

    /// <summary>Built-in primitive; only drawn while <see cref="CustomMesh"/> is null.</summary>
    public PrimitiveMesh Mesh
    {
        get => (PrimitiveMesh)InternalCalls.MeshRenderer_GetMesh(RequireComponent<MeshRenderer>());
        set => InternalCalls.MeshRenderer_SetMesh(RequireComponent<MeshRenderer>(), (int)value);
    }

    /// <summary>A mesh asset (.obj, .gltf, .glb) drawn instead of the primitive <see cref="Mesh"/>; null draws the primitive.</summary>
    public global::Funke.Mesh? CustomMesh
    {
        get => global::Funke.Mesh.FromAssetUUID(InternalCalls.MeshRenderer_GetCustomMesh(RequireComponent<MeshRenderer>()));
        set => InternalCalls.MeshRenderer_SetCustomMesh(RequireComponent<MeshRenderer>(), value?.UUID ?? 0);
    }

    /// <summary>Whole-model material override; null uses slot overrides/imported materials, or the default for meshes without imported materials.</summary>
    public Material? Material
    {
        get => Material.FromAssetUUID(InternalCalls.MeshRenderer_GetMaterial(RequireComponent<MeshRenderer>()));
        set => InternalCalls.MeshRenderer_SetMaterial(RequireComponent<MeshRenderer>(), value?.UUID ?? 0);
    }

    /// <summary>Tint multiplied into the material's base color.</summary>
    public Color Color
    {
        get => InternalCalls.MeshRenderer_GetColor(RequireComponent<MeshRenderer>());
        set => InternalCalls.MeshRenderer_SetColor(RequireComponent<MeshRenderer>(), value);
    }

    /// <summary>Only used without a material: false draws the flat color and ignores lights.</summary>
    public bool Lit
    {
        get => InternalCalls.MeshRenderer_GetLit(RequireComponent<MeshRenderer>());
        set => InternalCalls.MeshRenderer_SetLit(RequireComponent<MeshRenderer>(), value);
    }

    public bool CastShadows
    {
        get => InternalCalls.MeshRenderer_GetCastShadows(RequireComponent<MeshRenderer>());
        set => InternalCalls.MeshRenderer_SetCastShadows(RequireComponent<MeshRenderer>(), value);
    }
}

// ── SkinnedMeshRenderer ─────────────────────────────────────────────

/// <summary>
/// Draws an animated model (.gltf/.glb with a skin or node animation) and plays its clips,
/// cross-fading between them. The posed model renders like a <see cref="MeshRenderer"/>.
/// </summary>
public class SkinnedMeshRenderer : Component
{
    /// <summary>This renderer's own values for the shader's <c>@property instance</c> declarations.</summary>
    public MaterialInstanceValues InstanceValues => new(RequireComponent<SkinnedMeshRenderer>());

    /// <summary>Imported material slots. Primitives and geometry-only OBJ files have zero slots.</summary>
    public int MaterialSlotCount => InternalCalls.MeshRenderer_GetMaterialSlotCount(RequireComponent<SkinnedMeshRenderer>(), 1);
    public string GetMaterialSlotName(int slot)
    {
        CheckMaterialSlot(slot);
        return InternalCalls.MeshRenderer_GetMaterialSlotName(RequireComponent<SkinnedMeshRenderer>(), 1, slot);
    }
    /// <summary>The override for this slot; null inherits the imported material. A whole-model Material takes precedence.</summary>
    public Material? GetMaterialOverride(int slot)
    {
        CheckMaterialSlot(slot);
        return global::Funke.Material.FromAssetUUID(InternalCalls.MeshRenderer_GetMaterialSlotOverride(RequireComponent<SkinnedMeshRenderer>(), 1, slot));
    }
    /// <summary>Overrides one imported material. Null restores it; unique material names preserve the assignment across reordering.</summary>
    public void SetMaterialOverride(int slot, Material? material)
    {
        CheckMaterialSlot(slot);
        if (!InternalCalls.MeshRenderer_SetMaterialSlotOverride(RequireComponent<SkinnedMeshRenderer>(), 1, slot, material?.UUID ?? 0))
            throw new InvalidOperationException("The model material slot is no longer available.");
    }
    private void CheckMaterialSlot(int slot)
    {
        if ((uint)slot >= (uint)MaterialSlotCount) throw new ArgumentOutOfRangeException(nameof(slot));
    }

    /// <summary>The model asset (.gltf/.glb); a model without a skeleton draws static.</summary>
    public global::Funke.Mesh? Model
    {
        get => global::Funke.Mesh.FromAssetUUID(InternalCalls.SkinnedMeshRenderer_GetAsset(RequireComponent<SkinnedMeshRenderer>(), 0));
        set => InternalCalls.SkinnedMeshRenderer_SetAsset(RequireComponent<SkinnedMeshRenderer>(), 0, value?.UUID ?? 0);
    }

    /// <summary>Whole-model material override; null uses slot overrides/imported materials, or the default for meshes without imported materials.</summary>
    public Material? Material
    {
        get => Material.FromAssetUUID(InternalCalls.SkinnedMeshRenderer_GetAsset(RequireComponent<SkinnedMeshRenderer>(), 1));
        set => InternalCalls.SkinnedMeshRenderer_SetAsset(RequireComponent<SkinnedMeshRenderer>(), 1, value?.UUID ?? 0);
    }

    /// <summary>
    /// Plays <paramref name="clip"/> (a clip name of the model), blending from the current pose over
    /// <paramref name="crossFade"/> seconds. Calling it again for the clip that is already playing does nothing.
    /// </summary>
    public void Play(string clip, float crossFade = 0.2f)
        => InternalCalls.SkinnedMeshRenderer_Play(RequireComponent<SkinnedMeshRenderer>(), clip, crossFade);

    /// <summary>Freezes the current pose.</summary>
    public void Pause() => InternalCalls.SkinnedMeshRenderer_Control(RequireComponent<SkinnedMeshRenderer>(), 0);
    public void Resume() => InternalCalls.SkinnedMeshRenderer_Control(RequireComponent<SkinnedMeshRenderer>(), 1);
    /// <summary>Stops and shows the clip's first frame.</summary>
    public void Stop() => InternalCalls.SkinnedMeshRenderer_Control(RequireComponent<SkinnedMeshRenderer>(), 2);

    /// <summary>Name of the clip that plays (the model's first clip while none is set); empty without clips.</summary>
    public string Clip => InternalCalls.SkinnedMeshRenderer_GetClip(RequireComponent<SkinnedMeshRenderer>());

    /// <summary>False once a non-looping clip reached its end, or after <see cref="Pause"/> / <see cref="Stop"/>.</summary>
    public bool IsPlaying => Read()[4] != 0.0f;

    /// <summary>Play head in seconds.</summary>
    public float Time { get => Read()[3]; set => Write(v => v[3] = value); }
    /// <summary>Playback rate; negative plays backwards.</summary>
    public float Speed { get => Read()[0]; set => Write(v => v[0] = value); }
    public bool Loop { get => Read()[1] != 0.0f; set => Write(v => v[1] = value ? 1.0f : 0.0f); }
    public bool PlayOnAwake { get => Read()[2] != 0.0f; set => Write(v => v[2] = value ? 1.0f : 0.0f); }
    /// <summary>Only used without a material: false draws the flat color and ignores lights.</summary>
    public bool Lit { get => Read()[5] != 0.0f; set => Write(v => v[5] = value ? 1.0f : 0.0f); }
    public bool CastShadows { get => Read()[6] != 0.0f; set => Write(v => v[6] = value ? 1.0f : 0.0f); }

    /// <summary>Tint multiplied into the material's base color.</summary>
    public Color Color
    {
        get { var v = Read(); return new Color(v[7], v[8], v[9], v[10]); }
        set => Write(v => { v[7] = value.R; v[8] = value.G; v[9] = value.B; v[10] = value.A; });
    }

    /// <summary>What the renderer does while it is outside the game camera's view.</summary>
    public AnimationCullingMode CullingMode
    {
        get => (AnimationCullingMode)(int)Read()[11];
        set => Write(v => v[11] = (float)value);
    }

    /// <summary>
    /// Skins a new pose only every 2nd / 4th frame far from the camera. <see cref="Time"/> and <see cref="IsPlaying"/>
    /// stay exact; <see cref="TryGetBone"/> follows the drawn pose.
    /// </summary>
    public AnimationDistanceRate DistanceRate
    {
        get => (AnimationDistanceRate)(int)Read()[12];
        set => Write(v => v[12] = (float)value);
    }

    /// <summary>With <see cref="AnimationDistanceRate.Custom"/>: world units from the camera from which the pose updates every 2nd frame.</summary>
    public float HalfRateDistance { get => Read()[13]; set => Write(v => v[13] = value); }
    /// <summary>With <see cref="AnimationDistanceRate.Custom"/>: world units from the camera from which the pose updates every 4th frame.</summary>
    public float QuarterRateDistance { get => Read()[14]; set => Write(v => v[14] = value); }

    /// <summary>What happens with the root bone's animated motion, also while an <see cref="Animator"/> plays the clips.</summary>
    public RootMotionMode RootMotion
    {
        get => (RootMotionMode)(int)Read()[15];
        set => Write(v => v[15] = (float)value);
    }

    /// <summary>The parts of the root bone's motion that <see cref="RootMotion"/> extracts.</summary>
    public RootMotionAxes RootMotionAxes
    {
        get => (RootMotionAxes)(int)Read()[16];
        set => Write(v => v[16] = (float)value);
    }

    /// <summary>
    /// World-space movement the root motion handed to the current fixed step (read it in <c>OnFixedUpdate</c>). With
    /// <see cref="RootMotionMode.Script"/> moving the entity by it is up to the script; with <see cref="RootMotionMode.Apply"/>
    /// it was already applied. Each frame's motion is handed out exactly once, spread evenly over the fixed steps.
    /// </summary>
    public Vector3 RootMotionDeltaPosition { get { var v = Read(); return new Vector3(v[17], v[18], v[19]); } }

    /// <summary>Turn about the up axis in degrees handed to the current fixed step; see <see cref="RootMotionDeltaPosition"/>.</summary>
    public float RootMotionDeltaYaw => Read()[20];

    /// <summary>Clip names of the model, in file order.</summary>
    public string[] ClipNames
    {
        get
        {
            ulong id = RequireComponent<SkinnedMeshRenderer>();
            var names = new string[InternalCalls.SkinnedMeshRenderer_GetClipCount(id)];
            for (int i = 0; i < names.Length; ++i) names[i] = InternalCalls.SkinnedMeshRenderer_GetClipName(id, i);
            return names;
        }
    }

    /// <summary>Length of a clip in seconds; 0 for an unknown name.</summary>
    public float GetClipLength(string clip)
    {
        ulong id = RequireComponent<SkinnedMeshRenderer>();
        int count = InternalCalls.SkinnedMeshRenderer_GetClipCount(id);
        for (int i = 0; i < count; ++i)
        {
            if (InternalCalls.SkinnedMeshRenderer_GetClipName(id, i) == clip) return InternalCalls.SkinnedMeshRenderer_GetClipDuration(id, i);
        }
        return 0.0f;
    }

    /// <summary>
    /// World position and axes of a bone (or any other node of the model) in the drawn pose, e.g. to attach
    /// a weapon to a hand. False when the model has no node with that name.
    /// </summary>
    public bool TryGetBone(string bone, out Vector3 position, out Vector3 forward, out Vector3 up)
    {
        System.Span<float> v = stackalloc float[InternalCalls.SkinnedMeshBoneValueCount];
        bool found = InternalCalls.SkinnedMeshRenderer_GetBone(RequireComponent<SkinnedMeshRenderer>(), bone, v);
        position = new Vector3(v[0], v[1], v[2]);
        forward = new Vector3(v[3], v[4], v[5]);
        up = new Vector3(v[6], v[7], v[8]);
        return found;
    }

    /// <summary>Names of the model's morph targets (blend shapes), each once, in file order.</summary>
    public string[] MorphNames
    {
        get
        {
            ulong id = RequireComponent<SkinnedMeshRenderer>();
            int count = InternalCalls.SkinnedMeshRenderer_GetMorphCount(id);
            var names = new System.Collections.Generic.List<string>(count);
            var seen = new System.Collections.Generic.HashSet<string>(count);
            for (int i = 0; i < count; ++i)
            {
                string name = InternalCalls.SkinnedMeshRenderer_GetMorphName(id, i);
                if (seen.Add(name)) names.Add(name);
            }
            return names.ToArray();
        }
    }

    /// <summary>The drawn weight of a morph target: the one set here, else the clip's or the model's own. 0 for an unknown name.</summary>
    public float GetMorphWeight(string name)
    {
        ArgumentNullException.ThrowIfNull(name);
        InternalCalls.SkinnedMeshRenderer_GetMorphWeight(RequireComponent<SkinnedMeshRenderer>(), name, out float weight);
        return weight;
    }

    /// <summary>
    /// Sets every morph target called <paramref name="name"/>, usually 0 to 1; other values exaggerate or invert the shape.
    /// It replaces the clip's weight until <see cref="ClearMorphWeight"/>. False when the model has no such target.
    /// </summary>
    public bool SetMorphWeight(string name, float weight)
    {
        ArgumentException.ThrowIfNullOrEmpty(name);
        if (!float.IsFinite(weight)) throw new ArgumentOutOfRangeException(nameof(weight));
        return InternalCalls.SkinnedMeshRenderer_SetMorphWeight(RequireComponent<SkinnedMeshRenderer>(), name, weight);
    }

    /// <summary>Hands a morph target back to the clips and the model's default weight.</summary>
    public void ClearMorphWeight(string name)
    {
        ArgumentNullException.ThrowIfNull(name);
        InternalCalls.SkinnedMeshRenderer_ClearMorphWeight(RequireComponent<SkinnedMeshRenderer>(), name);
    }

    /// <summary>Hands every morph target back to the clips and the model's default weights.</summary>
    public void ClearMorphWeights() => InternalCalls.SkinnedMeshRenderer_ClearMorphWeight(RequireComponent<SkinnedMeshRenderer>(), null);

    private float[] Read()
    {
        var values = new float[InternalCalls.SkinnedMeshRendererValueCount];
        InternalCalls.SkinnedMeshRenderer_Get(RequireComponent<SkinnedMeshRenderer>(), values);
        return values;
    }

    private void Write(System.Action<float[]> change)
    {
        float[] values = Read();
        change(values);
        InternalCalls.SkinnedMeshRenderer_Set(RequireComponent<SkinnedMeshRenderer>(), values);
    }
}

// ── DirectionalLight ────────────────────────────────────────────────

/// <summary>Shines along the entity's Transform3D forward. The first enabled one is the main light (sun disc, shadows).</summary>
public class DirectionalLight : Component
{
    public Color Color
    {
        get => InternalCalls.DirectionalLight_GetColor(RequireComponent<DirectionalLight>());
        set => InternalCalls.DirectionalLight_SetColor(RequireComponent<DirectionalLight>(), value);
    }

    public float Intensity
    {
        get => InternalCalls.DirectionalLight_GetIntensity(RequireComponent<DirectionalLight>());
        set => InternalCalls.DirectionalLight_SetIntensity(RequireComponent<DirectionalLight>(), value);
    }

    public Color Ambient
    {
        get => InternalCalls.DirectionalLight_GetAmbient(RequireComponent<DirectionalLight>());
        set => InternalCalls.DirectionalLight_SetAmbient(RequireComponent<DirectionalLight>(), value);
    }

    /// <summary>Only the main (first) directional light casts shadows.</summary>
    public bool CastShadows
    {
        get => InternalCalls.DirectionalLight_GetCastShadows(RequireComponent<DirectionalLight>());
        set => InternalCalls.DirectionalLight_SetCastShadows(RequireComponent<DirectionalLight>(), value);
    }

    /// <summary>
    /// Apparent diameter of the light in degrees, 0 to 20 (the real sun: 0.53). Above 0, shadow edges are sharp at their caster
    /// and get softer with the distance to it. 0 (default) filters every edge the same. Quality:
    /// <see cref="RenderSettings.SoftShadows"/>.
    /// </summary>
    public float AngularSize
    {
        get => InternalCalls.DirectionalLight_GetAngularSize(RequireComponent<DirectionalLight>());
        set => InternalCalls.DirectionalLight_SetAngularSize(RequireComponent<DirectionalLight>(), value);
    }
}

// ── PointLight ──────────────────────────────────────────────────────

/// <summary>Omnidirectional light at the entity's position; inverse-square falloff that reaches zero at Range.</summary>
public class PointLight : Component
{
    public Color Color
    {
        get { var v = Read(); return new Color(v[0], v[1], v[2], v[3]); }
        set => Write(v => { v[0] = value.R; v[1] = value.G; v[2] = value.B; v[3] = value.A; });
    }

    public float Intensity
    {
        get => Read()[4];
        set => Write(v => v[4] = value);
    }

    /// <summary>World units.</summary>
    public float Range
    {
        get => Read()[5];
        set => Write(v => v[5] = value);
    }

    /// <summary>
    /// Opt-in shadows. Each view has 8 local shadow tiles: a point light takes 6, a spot light 1; lights past the
    /// budget stay unshadowed, nearest lights first. Resolution follows the Shadow Quality setting.
    /// </summary>
    public bool CastShadows
    {
        get => Read()[6] != 0f;
        set => Write(v => v[6] = value ? 1f : 0f);
    }

    /// <summary>Scales the shadow depth and normal offsets: raise against acne, lower against detached shadows.</summary>
    public float ShadowBias
    {
        get => Read()[7];
        set => Write(v => v[7] = value);
    }

    /// <summary>Casters closer to the light than this (world units) cast no shadow.</summary>
    public float ShadowNearPlane
    {
        get => Read()[8];
        set => Write(v => v[8] = value);
    }

    private float[] Read()
    {
        var values = new float[InternalCalls.PointLightValueCount];
        InternalCalls.PointLight_Get(RequireComponent<PointLight>(), values);
        return values;
    }

    private void Write(System.Action<float[]> change)
    {
        float[] values = Read();
        change(values);
        InternalCalls.PointLight_Set(RequireComponent<PointLight>(), values);
    }
}

// ── SpotLight ───────────────────────────────────────────────────────

/// <summary>Cone light along the entity's Transform3D forward with a soft edge between InnerAngle and OuterAngle.</summary>
public class SpotLight : Component
{
    public Color Color
    {
        get { var v = Read(); return new Color(v[0], v[1], v[2], v[3]); }
        set => Write(v => { v[0] = value.R; v[1] = value.G; v[2] = value.B; v[3] = value.A; });
    }

    public float Intensity
    {
        get => Read()[4];
        set => Write(v => v[4] = value);
    }

    /// <summary>World units.</summary>
    public float Range
    {
        get => Read()[5];
        set => Write(v => v[5] = value);
    }

    /// <summary>Half angle in degrees with full intensity.</summary>
    public float InnerAngle
    {
        get => Read()[6];
        set => Write(v => v[6] = value);
    }

    /// <summary>Half angle in degrees where the cone fades to zero.</summary>
    public float OuterAngle
    {
        get => Read()[7];
        set => Write(v => v[7] = value);
    }

    /// <summary>
    /// Opt-in shadows. Each view has 8 local shadow tiles: a point light takes 6, a spot light 1; lights past the
    /// budget stay unshadowed, nearest lights first. Resolution follows the Shadow Quality setting.
    /// </summary>
    public bool CastShadows
    {
        get => Read()[8] != 0f;
        set => Write(v => v[8] = value ? 1f : 0f);
    }

    /// <summary>Scales the shadow depth and normal offsets: raise against acne, lower against detached shadows.</summary>
    public float ShadowBias
    {
        get => Read()[9];
        set => Write(v => v[9] = value);
    }

    /// <summary>Casters closer to the light than this (world units) cast no shadow.</summary>
    public float ShadowNearPlane
    {
        get => Read()[10];
        set => Write(v => v[10] = value);
    }

    private float[] Read()
    {
        var values = new float[InternalCalls.SpotLightValueCount];
        InternalCalls.SpotLight_Get(RequireComponent<SpotLight>(), values);
        return values;
    }

    private void Write(System.Action<float[]> change)
    {
        float[] values = Read();
        change(values);
        InternalCalls.SpotLight_Set(RequireComponent<SpotLight>(), values);
    }
}

// ── ParticleSystem3D ────────────────────────────────────────────────

// Values must match the native ParticleShape3D / ParticleSpace3D / ParticleBlendMode3D.
public enum ParticleShape3D
{
    Sphere = 0,
    Hemisphere = 1,
    Cone = 2,
    Box = 3,
}

public enum ParticleSpace3D
{
    Local = 0,
    World = 1,
}

public enum ParticleRenderMode3D { Billboard, StretchedBillboard, Mesh }

public enum ParticleSimulation3D { Cpu, Gpu }

public enum ParticleCollision3D { Off, Plane, Physics }

public enum ParticleBlendMode3D
{
    Alpha = 0,
    Additive = 1,
}

/// <summary>Camera-facing billboard particles emitted around the entity's Transform3D. Cone and Hemisphere open along local +Y.</summary>
public class ParticleSystem3D : Component
{
    public bool IsEmitting => (State(out _) & 1) != 0;
    public bool IsPlaying => IsEmitting;
    public int ParticleCount { get { State(out int count); return count; } }

    public void Play() => InternalCalls.ParticleSystem3D_Control(RequireComponent<ParticleSystem3D>(), 0);
    /// <summary>Freezes emission and simulation; live particles stay visible.</summary>
    public void Pause() => InternalCalls.ParticleSystem3D_Control(RequireComponent<ParticleSystem3D>(), 1);
    /// <summary>Stops emitting; live particles finish their lifetime.</summary>
    public void Stop() => InternalCalls.ParticleSystem3D_Control(RequireComponent<ParticleSystem3D>(), 2);
    public void Restart() => InternalCalls.ParticleSystem3D_Control(RequireComponent<ParticleSystem3D>(), 3);
    /// <summary>Stops and removes every live particle.</summary>
    public void Clear() => InternalCalls.ParticleSystem3D_Control(RequireComponent<ParticleSystem3D>(), 4);
    /// <summary>Emits immediately, even while stopped (one-shot effects: explosions, impacts).</summary>
    public void Emit(int count) => InternalCalls.ParticleSystem3D_Emit(RequireComponent<ParticleSystem3D>(), count);

    public float LifeTime { get => Read()[0]; set => Write(v => v[0] = value); }
    public float Speed { get => Read()[1]; set => Write(v => v[1] = value); }
    /// <summary>Billboard edge length in world units.</summary>
    public float Size { get => Read()[2]; set => Write(v => v[2] = value); }
    /// <summary>Particles per second.</summary>
    public float EmitOverTime { get => Read()[3]; set => Write(v => v[3] = value); }

    public Color Color
    {
        get { var v = Read(); return new Color(v[4], v[5], v[6], v[7]); }
        set => Write(v => { v[4] = value.R; v[5] = value.G; v[6] = value.B; v[7] = value.A; });
    }

    public bool UseGravity { get => Read()[8] != 0.0f; set => Write(v => v[8] = value ? 1.0f : 0.0f); }

    public Vector3 Gravity
    {
        get { var v = Read(); return new Vector3(v[9], v[10], v[11]); }
        set => Write(v => { v[9] = value.X; v[10] = value.Y; v[11] = value.Z; });
    }

    public int MaxParticles { get => (int)Read()[12]; set => Write(v => v[12] = value); }
    public bool PlayOnAwake { get => Read()[13] != 0.0f; set => Write(v => v[13] = value ? 1.0f : 0.0f); }
    public ParticleBlendMode3D BlendMode { get => (ParticleBlendMode3D)(int)Read()[14]; set => Write(v => v[14] = (int)value); }
    public ParticleSpace3D SimulationSpace { get => (ParticleSpace3D)(int)Read()[15]; set => Write(v => v[15] = (int)value); }
    public ParticleShape3D Shape { get => (ParticleShape3D)(int)Read()[16]; set => Write(v => v[16] = (int)value); }
    public float Radius { get => Read()[17]; set => Write(v => v[17] = value); }
    /// <summary>Half angle in degrees.</summary>
    public float ConeAngle { get => Read()[18]; set => Write(v => v[18] = value); }
    /// <summary>Fraction of velocity lost per second.</summary>
    public float Drag { get => Read()[19]; set => Write(v => v[19] = value); }
    /// <summary>Degrees per second around the view axis.</summary>
    public float AngularVelocity { get => Read()[20]; set => Write(v => v[20] = value); }
    /// <summary>Shades the particles with the scene's ambient, directional, point and spot lights (no shadows).</summary>
    public bool Lit { get => Read()[21] != 0.0f; set => Write(v => v[21] = value ? 1.0f : 0.0f); }
    /// <summary>World distance in front of opaque geometry over which particles fade out; 0 turns soft fading off.</summary>
    public float SoftFadeDistance { get => Read()[22]; set => Write(v => v[22] = value); }
    public ParticleRenderMode3D RenderMode { get => (ParticleRenderMode3D)(int)Read()[23]; set => Write(v => v[23] = (int)value); }
    public float StretchSeconds { get => Read()[24]; set => Write(v => v[24] = value); }
    public Mesh? ParticleMesh
    {
        get
        {
            var v = Read();
            ulong guid = 0;
            for (int i = 0; i < 4; ++i) guid |= (ulong)v[25 + i] << (16 * i);
            return Mesh.FromAssetUUID(guid);
        }
        set => Write(v =>
        {
            ulong guid = value?.UUID ?? 0;
            for (int i = 0; i < 4; ++i) v[25 + i] = (guid >> (16 * i)) & 0xffff;
        });
    }

    /// <summary>Where the particles are simulated; <see cref="IsGpuSimulated"/> tells what is really used.</summary>
    public ParticleSimulation3D Simulation { get => (ParticleSimulation3D)(int)Read()[29]; set => Write(v => v[29] = (int)value); }
    /// <summary>Collisions and sub-emitters always simulate on the CPU.</summary>
    public ParticleCollision3D Collision { get => (ParticleCollision3D)(int)Read()[30]; set => Write(v => v[30] = (int)value); }
    /// <summary>Any point on the collision plane, in world space.</summary>
    public Vector3 PlanePoint
    {
        get { var v = Read(); return new Vector3(v[31], v[32], v[33]); }
        set => Write(v => { v[31] = value.X; v[32] = value.Y; v[33] = value.Z; });
    }
    /// <summary>Points to the side of the plane the particles stay on.</summary>
    public Vector3 PlaneNormal
    {
        get { var v = Read(); return new Vector3(v[34], v[35], v[36]); }
        set => Write(v => { v[34] = value.X; v[35] = value.Y; v[36] = value.Z; });
    }
    /// <summary>Fraction of the speed into the surface that comes back, 0 to 1.</summary>
    public float Bounce { get => Read()[37]; set => Write(v => v[37] = value); }
    /// <summary>Fraction of the speed along the surface that is lost per hit, 0 to 1.</summary>
    public float Friction { get => Read()[38]; set => Write(v => v[38] = value); }
    /// <summary>Collision radius as a fraction of the particle's size.</summary>
    public float CollisionRadius { get => Read()[39]; set => Write(v => v[39] = value); }
    public bool DieOnCollision { get => Read()[40] != 0.0f; set => Write(v => v[40] = value ? 1.0f : 0.0f); }
    /// <summary>Rays per update in Physics mode. Particles take turns beyond it.</summary>
    public int MaxCollisionQueries { get => (int)Read()[41]; set => Write(v => v[41] = value); }

    /// <summary>
    /// Makes the ParticleSystem3D on <paramref name="target"/> emit <paramref name="count"/> particles wherever a particle here
    /// is born, hits something or dies. Null removes it. The target must be in the same scene.
    /// </summary>
    public void SetBirthEmitter(Entity? target, int count = 1) => SetSubEmitter(42, target, count);
    /// <inheritdoc cref="SetBirthEmitter"/>
    public void SetCollisionEmitter(Entity? target, int count = 1) => SetSubEmitter(47, target, count);
    /// <inheritdoc cref="SetBirthEmitter"/>
    public void SetDeathEmitter(Entity? target, int count = 1) => SetSubEmitter(52, target, count);

    private void SetSubEmitter(int index, Entity? target, int count) => Write(v =>
    {
        ulong id = target?.ID ?? 0;
        for (int i = 0; i < 4; ++i) v[index + i] = (id >> (16 * i)) & 0xffff;
        v[index + 4] = count;
    });

    /// <summary>
    /// True while the particles live on the GPU. <see cref="ParticleCount"/> is then an estimate that never reads the GPU
    /// back. False on devices without compute, which simulate on the CPU instead.
    /// </summary>
    public bool IsGpuSimulated => (State(out _) & 4) != 0;

    /// <summary>Null draws soft round dots.</summary>
    public Texture? Texture
    {
        get => Texture.FromAssetUUID(InternalCalls.ParticleSystem3D_GetTexture(RequireComponent<ParticleSystem3D>()));
        set => InternalCalls.ParticleSystem3D_SetTexture(RequireComponent<ParticleSystem3D>(), value?.UUID ?? 0);
    }

    private int State(out int particleCount) => InternalCalls.ParticleSystem3D_GetState(RequireComponent<ParticleSystem3D>(), out particleCount);

    private float[] Read()
    {
        var values = new float[InternalCalls.ParticleSystem3DValueCount];
        InternalCalls.ParticleSystem3D_Get(RequireComponent<ParticleSystem3D>(), values);
        return values;
    }

    private void Write(System.Action<float[]> change)
    {
        float[] values = Read();
        change(values);
        InternalCalls.ParticleSystem3D_Set(RequireComponent<ParticleSystem3D>(), values);
    }
}

// ── ReflectionProbe ─────────────────────────────────────────────────

/// <summary>
/// Captures its surroundings into a cube map. Lit surfaces inside its box reflect that image instead of the camera's
/// environment or sky; screen-space reflections still cover it where they find a hit. The box turns and scales with the
/// entity. The eight probes nearest to a camera are used.
/// </summary>
public class ReflectionProbe : Component
{
    private ref Native.NativeReflectionProbe Data
    {
        get
        {
            RequireComponent<ReflectionProbe>();
            return ref Entity.GetRefOrThrow<Native.NativeReflectionProbe>();
        }
    }

    /// <summary>Centre of the box relative to the entity, along its axes; the capture is taken from the entity itself.</summary>
    public Vector3 BoxOffset
    {
        get => Data.BoxOffset;
        set => Data.BoxOffset = value;
    }

    /// <summary>Full size of the box in world units.</summary>
    public Vector3 BoxSize
    {
        get => Data.BoxSize;
        set => Data.BoxSize = new Vector3(System.MathF.Max(value.X, 0f), System.MathF.Max(value.Y, 0f), System.MathF.Max(value.Z, 0f));
    }

    /// <summary>World units from the box walls inwards over which the probe fades in.</summary>
    public float BlendDistance
    {
        get => Data.BlendDistance;
        set => Data.BlendDistance = System.MathF.Max(value, 0f);
    }

    /// <summary>Lines reflections up with the walls of the box; off treats the image as infinitely far away.</summary>
    public bool BoxProjection
    {
        get => Data.BoxProjection;
        set => Data.BoxProjection = value;
    }

    /// <summary>Brightness of the reflections.</summary>
    public float Intensity
    {
        get => Data.Intensity;
        set => Data.Intensity = System.MathF.Max(value, 0f);
    }

    /// <summary>Where boxes overlap, the higher priority covers the lower one; equal ones: the smaller box.</summary>
    public int Priority
    {
        get => Data.Priority;
        set => Data.Priority = value;
    }

    /// <summary>
    /// Seconds between captures; 0 captures once, and again when the probe is moved or <see cref="Capture"/> is called.
    /// A repeated capture draws one of its six faces per frame.
    /// </summary>
    public float RefreshInterval
    {
        get => Data.RefreshInterval;
        set => Data.RefreshInterval = System.MathF.Max(value, 0f);
    }

    /// <summary>Physics layers drawn into the capture; an entity without a Physics Layer is on layer 1.</summary>
    public ulong LayerMask
    {
        get => Data.LayerMask;
        set => Data.LayerMask = value;
    }

    /// <summary>Asks for a new capture, for example after a door opened or the lights changed. It takes six frames.</summary>
    public void Capture() => Data.CaptureRequest++;
}

// ── LightProbeVolume ────────────────────────────────────────────────

/// <summary>
/// A box of light probes. Each captures the light arriving at its place from all directions, so lit surfaces inside the
/// box take sky light and bounced light from them, wherever the camera looks. The box turns and scales with the entity. The
/// four volumes nearest to a camera are used and share 1000 probes.
/// </summary>
public class LightProbeVolume : Component
{
    private ref Native.NativeLightProbeVolume Data
    {
        get
        {
            RequireComponent<LightProbeVolume>();
            return ref Entity.GetRefOrThrow<Native.NativeLightProbeVolume>();
        }
    }

    /// <summary>Full size of the box in world units.</summary>
    public Vector3 BoxSize
    {
        get => Data.BoxSize;
        set => Data.BoxSize = new Vector3(System.MathF.Max(value.X, 0f), System.MathF.Max(value.Y, 0f), System.MathF.Max(value.Z, 0f));
    }

    /// <summary>World units between probes; widened when the box needs more probes than there are. A change starts over.</summary>
    public float ProbeSpacing
    {
        get => Data.ProbeSpacing;
        set => Data.ProbeSpacing = System.MathF.Max(value, 0.05f);
    }

    /// <summary>World units beyond the box walls over which the volume fades out.</summary>
    public float BlendDistance
    {
        get => Data.BlendDistance;
        set => Data.BlendDistance = System.MathF.Max(value, 0f);
    }

    /// <summary>Brightness of the light from the probes; 1 is what they measured.</summary>
    public float Intensity
    {
        get => Data.Intensity;
        set => Data.Intensity = System.MathF.Max(value, 0f);
    }

    /// <summary>How far the probes see geometry; everything beyond counts as sky.</summary>
    public float CaptureDistance
    {
        get => Data.CaptureDistance;
        set => Data.CaptureDistance = System.MathF.Max(value, 1f);
    }

    /// <summary>Seconds between updates of the whole box, for a moving sun or doors; 0 updates until settled, and again when the volume is moved or <see cref="Capture"/> is called.</summary>
    public float RefreshInterval
    {
        get => Data.RefreshInterval;
        set => Data.RefreshInterval = System.MathF.Max(value, 0f);
    }

    /// <summary>Probes captured per frame once all were seen, 1 to 32.</summary>
    public int ProbesPerFrame
    {
        get => Data.ProbesPerFrame;
        set => Data.ProbesPerFrame = System.Math.Clamp(value, 1, 32);
    }

    /// <summary>Where boxes overlap, the higher priority covers the lower one; equal ones: the smaller box.</summary>
    public int Priority
    {
        get => Data.Priority;
        set => Data.Priority = value;
    }

    /// <summary>Physics layers the probes see; an entity without a Physics Layer is on layer 1.</summary>
    public ulong LayerMask
    {
        get => Data.LayerMask;
        set => Data.LayerMask = value;
    }

    /// <summary>Asks for new light, for example after a wall fell or the lights changed. It spreads over several frames.</summary>
    public void Capture() => Data.CaptureRequest++;
}

// ── PlanarReflection ────────────────────────────────────────────────

/// <summary>
/// A mirror plane through the entity's position, facing its up axis: every camera above it renders the scene mirrored
/// at it once per frame, and Mesh3D shaders with <c>// @reflection</c> read the image (sampleReflection). The first
/// enabled one of a scene is used. Costs a second pass over the scene.
/// </summary>
public class PlanarReflection : Component
{
    private ref Native.NativePlanarReflection Data
    {
        get
        {
            RequireComponent<PlanarReflection>();
            return ref Entity.GetRefOrThrow<Native.NativePlanarReflection>();
        }
    }

    /// <summary>Reflection image size relative to the camera viewport, clamped to 0.1 .. 1.</summary>
    public float ResolutionScale
    {
        get => Data.ResolutionScale;
        set => Data.ResolutionScale = System.Math.Clamp(value, 0.1f, 1f);
    }

    /// <summary>World units below the plane that are still reflected (waves dipping under it), clamped to 0 .. 10.</summary>
    public float ClipOffset
    {
        get => Data.ClipOffset;
        set => Data.ClipOffset = System.Math.Clamp(value, 0f, 10f);
    }

    /// <summary>Physics layers drawn into the reflection; an entity without a Physics Layer is on layer 1.</summary>
    public ulong LayerMask
    {
        get => Data.LayerMask;
        set => Data.LayerMask = value;
    }

    /// <summary>Draw 3D particles into the reflection too.</summary>
    public bool IncludeParticles
    {
        get => Data.IncludeParticles;
        set => Data.IncludeParticles = value;
    }
}

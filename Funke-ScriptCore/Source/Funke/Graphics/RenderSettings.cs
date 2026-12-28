using Funke.Interop;

namespace Funke;

public enum UpscaleFilterMode
{
    Point = 0,
    Linear = 1,
}

public enum PostProcessingQualityLevel
{
    Low = 0,
    Medium = 1,
    High = 2,
}

public enum ParticleQualityLevel
{
    Off = 0,
    Low = 1,
    Medium = 2,
    High = 3,
}

public enum ShadowQualityLevel
{
    Off = 0,
    Low = 1,
    Medium = 2,
    High = 3,
}

public enum ToneMappingMode
{
    None = 0,
    Reinhard = 1,
    ACES = 2,
}

/// <summary>
/// Screen-space ambient occlusion of the 3D renderer (GTAO at half resolution): creases, pits and contact points get less
/// ambient and sky light. Direct light is not affected.
/// </summary>
public enum AmbientOcclusionQualityLevel
{
    Off = 0,
    /// <summary>2 directions with 4 steps per side (16 depth samples per pixel).</summary>
    Low = 1,
    /// <summary>3 directions with 8 steps per side (48 depth samples per pixel).</summary>
    High = 2,
}

/// <summary>
/// Screen-space indirect diffuse light of the 3D renderer: one bounce of light from lit surfaces on screen (for example
/// sunlit sand brightening the shaded side of a pit or a red wall tinting the ground next to it), taken from the
/// previous frame's image. Surfaces off screen or hidden behind others give nothing; the ambient and environment light
/// stays as before.
/// </summary>
public enum IndirectDiffuseQualityLevel
{
    Off = 0,
    /// <summary>2 rays with 8 steps per half-resolution pixel.</summary>
    Low = 1,
    /// <summary>4 rays with 12 steps per half-resolution pixel.</summary>
    High = 2,
}

/// <summary>
/// Screen-space reflections of glossy opaque surfaces drawn with the standard 3D shader. Rays march over the scene depth;
/// where they find nothing on screen, the sky or environment reflection stays.
/// </summary>
public enum ScreenSpaceReflectionsQualityLevel
{
    Off = 0,
    /// <summary>24 steps over 30 world units.</summary>
    Low = 1,
    /// <summary>48 steps over 80 world units.</summary>
    High = 2,
}

/// <summary>Quality of volumetric fog; acts only for cameras with <see cref="Camera3D.VolumetricFog"/>.</summary>
public enum VolumetricFogQualityLevel
{
    Off = 0,
    Low = 1,
    High = 2
}

/// <summary>
/// Sun shadows whose edges widen with the distance to the caster. Acts only while the main <see cref="DirectionalLight"/> has
/// an <see cref="DirectionalLight.AngularSize"/> above 0.
/// </summary>
public enum SoftShadowsQualityLevel
{
    Off = 0,
    /// <summary>8 blocker and 16 filter samples.</summary>
    Low = 1,
    /// <summary>16 blocker and 32 filter samples.</summary>
    High = 2,
}

/// <summary>
/// Texture detail in the scene: Half and Quarter skip the top one or two mip levels of every texture that is not
/// Point-filtered. Point textures (pixel art) and UI always keep full resolution.
/// </summary>
public enum TextureQualityLevel
{
    Full = 0,
    Half = 1,
    Quarter = 2,
}

/// <summary>Anisotropic filtering of textures filtered Trilinear or Anisotropic (sharp at grazing angles).</summary>
public enum AnisotropicFilteringLevel
{
    Off = 0,
    X2 = 1,
    X4 = 2,
    X8 = 3,
    X16 = 4,
}

/// <summary>Anti-aliasing of the scene image; UI and gizmos are not affected.</summary>
public enum AntiAliasingMode
{
    Off = 0,
    /// <summary>Fast approximate anti-aliasing: one screen pass, also softens hard texture edges a little.</summary>
    FXAA = 1,
    /// <summary>
    /// 4x multisampling of the 3D scene: smooths the edges of meshes, particles and lines and leaves textures exactly as
    /// they are (pixel art stays sharp). 2D sprites are not smoothed.
    /// </summary>
    MSAA4x = 2,
}

public enum AntiAliasingQualityLevel
{
    Low = 0,
    Medium = 1,
    High = 2,
}

public enum GraphicsApplyStatus
{
    Applied = 0,
    Unchanged = 1,
    /// <summary>Reserved: values out of range are clamped, so no call returns this.</summary>
    InvalidValue = 2,
    NotInitialized = 3,
    WrongThread = 4,
    ShuttingDown = 5,
}

public struct GraphicsSettings
{
    public const float MinRenderScale = 0.25f;
    public const float MaxRenderScale = 1.0f;
    public const float MinShadowDistance = 1.0f;
    public const float MaxShadowDistance = 1000.0f;
    public const int MinShadowCascades = 1;
    public const int MaxShadowCascades = 4;
    public const int MinMaxLights = 1;
    public const int MaxMaxLights = 64;
    public const float MinExposure = 0.01f;
    public const float MaxExposure = 16.0f;
    public const float MinAmbientOcclusionRadius = 0.05f;
    public const float MaxAmbientOcclusionRadius = 10.0f;
    public const float MinAmbientOcclusionIntensity = 0.0f;
    public const float MaxAmbientOcclusionIntensity = 4.0f;
    public const float MinIndirectDiffuseIntensity = 0.0f;
    public const float MaxIndirectDiffuseIntensity = 4.0f;
    public const float MinIndirectDiffuseRadius = 0.25f;
    public const float MaxIndirectDiffuseRadius = 50.0f;

    public GraphicsSettings()
    {
        RenderScale = 1.0f;
        UpscaleFilter = UpscaleFilterMode.Linear;
        PostProcessingEnabled = true;
        PostProcessingQuality = PostProcessingQualityLevel.High;
        ParticleQuality = ParticleQualityLevel.High;
        ShadowQuality = ShadowQualityLevel.Medium;
        ShadowDistance = 40.0f;
        ShadowCascades = 1;
        MaxLights = 16;
        Exposure = 1.0f;
        ToneMapping = ToneMappingMode.ACES;
        AmbientOcclusion = AmbientOcclusionQualityLevel.Off;
        AmbientOcclusionRadius = 1.0f;
        AmbientOcclusionIntensity = 1.0f;
        IndirectDiffuse = IndirectDiffuseQualityLevel.Off;
        IndirectDiffuseIntensity = 1.0f;
        IndirectDiffuseRadius = 5.0f;
        ScreenSpaceReflections = ScreenSpaceReflectionsQualityLevel.Off;
        SoftShadows = SoftShadowsQualityLevel.High;
        HdrSceneColor = false;
        VolumetricFog = VolumetricFogQualityLevel.High;
        TextureQuality = TextureQualityLevel.Full;
        AnisotropicFiltering = AnisotropicFilteringLevel.X16;
        AntiAliasing = AntiAliasingMode.Off;
        AntiAliasingQuality = AntiAliasingQualityLevel.High;
        AnimationDistanceRateEnabled = false;
        AnimationHalfRateDistance = 20.0f;
        AnimationQuarterRateDistance = 40.0f;
    }

    public GraphicsSettings(float renderScale, UpscaleFilterMode upscaleFilter,
        bool postProcessingEnabled, PostProcessingQualityLevel postProcessingQuality,
        ParticleQualityLevel particleQuality)
    {
        RenderScale = renderScale;
        UpscaleFilter = upscaleFilter;
        PostProcessingEnabled = postProcessingEnabled;
        PostProcessingQuality = postProcessingQuality;
        ParticleQuality = particleQuality;
        ShadowQuality = ShadowQualityLevel.Medium;
        ShadowDistance = 40.0f;
        ShadowCascades = 1;
        MaxLights = 16;
        Exposure = 1.0f;
        ToneMapping = ToneMappingMode.ACES;
        AmbientOcclusion = AmbientOcclusionQualityLevel.Off;
        AmbientOcclusionRadius = 1.0f;
        AmbientOcclusionIntensity = 1.0f;
        IndirectDiffuse = IndirectDiffuseQualityLevel.Off;
        IndirectDiffuseIntensity = 1.0f;
        IndirectDiffuseRadius = 5.0f;
        ScreenSpaceReflections = ScreenSpaceReflectionsQualityLevel.Off;
        SoftShadows = SoftShadowsQualityLevel.High;
        HdrSceneColor = false;
        VolumetricFog = VolumetricFogQualityLevel.High;
        TextureQuality = TextureQualityLevel.Full;
        AnisotropicFiltering = AnisotropicFilteringLevel.X16;
        AntiAliasing = AntiAliasingMode.Off;
        AntiAliasingQuality = AntiAliasingQualityLevel.High;
        AnimationDistanceRateEnabled = false;
        AnimationHalfRateDistance = 20.0f;
        AnimationQuarterRateDistance = 40.0f;
    }

    public float RenderScale;
    public UpscaleFilterMode UpscaleFilter;
    public bool PostProcessingEnabled;
    public PostProcessingQualityLevel PostProcessingQuality;
    public ParticleQualityLevel ParticleQuality;

    // 3D renderer
    public ShadowQualityLevel ShadowQuality;
    /// <summary>World units from the camera covered by the directional shadow.</summary>
    public float ShadowDistance;
    /// <summary>Shadow maps the shadow distance is split into, 1 to 4. More keep nearby shadows sharp at long
    /// distances and cost extra shadow draws; 1 is the single map.</summary>
    public int ShadowCascades;
    /// <summary>Lights per frame: directional lights first, then the point/spot lights nearest the camera.</summary>
    public int MaxLights;
    /// <summary>Linear multiplier applied to lit 3D color before tone mapping.</summary>
    public float Exposure;
    public ToneMappingMode ToneMapping;
    /// <summary>Screen-space ambient occlusion; Off by default.</summary>
    public AmbientOcclusionQualityLevel AmbientOcclusion;
    /// <summary>World units within which geometry occludes a point, 0.05 to 10.</summary>
    public float AmbientOcclusionRadius;
    /// <summary>Exponent on the visibility, 0 to 4: 1 is the physically based amount, 0 turns the effect off.</summary>
    public float AmbientOcclusionIntensity;
    /// <summary>Screen-space indirect diffuse light (one light bounce); Off by default.</summary>
    public IndirectDiffuseQualityLevel IndirectDiffuse;
    /// <summary>Multiplier on the bounced light, 0 to 4.</summary>
    public float IndirectDiffuseIntensity;
    /// <summary>World units a ray travels to find a lit surface, 0.25 to 50.</summary>
    public float IndirectDiffuseRadius;
    /// <summary>Screen-space reflections; Off by default.</summary>
    public ScreenSpaceReflectionsQualityLevel ScreenSpaceReflections;
    /// <summary>Soft sun shadows for lights with an Angular Size; High by default.</summary>
    public SoftShadowsQualityLevel SoftShadows;
    /// <summary>Keep 3D light brighter than white until post-processing, so bloom follows its real strength; off by default.</summary>
    public bool HdrSceneColor;
    /// <summary>Quality of volumetric fog for cameras that have it; High by default.</summary>
    public VolumetricFogQualityLevel VolumetricFog;

    // Textures and anti-aliasing (2D and 3D)
    public TextureQualityLevel TextureQuality;
    public AnisotropicFilteringLevel AnisotropicFiltering;
    public AntiAliasingMode AntiAliasing;
    public AntiAliasingQualityLevel AntiAliasingQuality;

    // Animation
    /// <summary>
    /// Animators and SkinnedMeshRenderers whose <see cref="AnimationDistanceRate"/> is ProjectSetting update every 2nd
    /// frame from <see cref="AnimationHalfRateDistance"/> and every 4th from <see cref="AnimationQuarterRateDistance"/>.
    /// </summary>
    public bool AnimationDistanceRateEnabled;
    /// <summary>World units from the camera from which project-rate animations update every 2nd frame.</summary>
    public float AnimationHalfRateDistance;
    /// <summary>World units from the camera from which project-rate animations update every 4th frame.</summary>
    public float AnimationQuarterRateDistance;
}

public static class RenderSettings
{
    /// <summary>
    /// True when the player window's swap chain encodes shader output to sRGB on write. Funke picks a Unorm swap chain
    /// whenever the driver offers one, so this is normally false; always false in the editor, whose Game View is Unorm.
    /// PostProcess shaders need not check it: the engine converts their output for an sRGB target.
    /// </summary>
    public static bool PresentsSrgb => InternalCalls.Graphics_PresentsSrgb();

    public static GraphicsSettings Get() => InternalCalls.RenderSettings_Get();
    public static GraphicsApplyStatus Apply(GraphicsSettings settings)
        => InternalCalls.RenderSettings_Apply(settings);
    public static GraphicsApplyStatus ResetToDefaults()
        => InternalCalls.RenderSettings_ResetToDefaults();

    public static float GetRenderScale() => Get().RenderScale;
    public static GraphicsApplyStatus SetRenderScale(float value)
    {
        var settings = Get();
        settings.RenderScale = value;
        return Apply(settings);
    }

    public static UpscaleFilterMode GetUpscaleFilter() => Get().UpscaleFilter;
    public static GraphicsApplyStatus SetUpscaleFilter(UpscaleFilterMode value)
    {
        var settings = Get();
        settings.UpscaleFilter = value;
        return Apply(settings);
    }

    public static bool IsPostProcessingEnabled() => Get().PostProcessingEnabled;
    public static GraphicsApplyStatus SetPostProcessingEnabled(bool value)
    {
        var settings = Get();
        settings.PostProcessingEnabled = value;
        return Apply(settings);
    }

    public static PostProcessingQualityLevel GetPostProcessingQuality()
        => Get().PostProcessingQuality;
    public static GraphicsApplyStatus SetPostProcessingQuality(PostProcessingQualityLevel value)
    {
        var settings = Get();
        settings.PostProcessingQuality = value;
        return Apply(settings);
    }

    public static ParticleQualityLevel GetParticleQuality() => Get().ParticleQuality;
    public static GraphicsApplyStatus SetParticleQuality(ParticleQualityLevel value)
    {
        var settings = Get();
        settings.ParticleQuality = value;
        return Apply(settings);
    }

    public static ShadowQualityLevel ShadowQuality
    {
        get => Get().ShadowQuality;
        set { var settings = Get(); settings.ShadowQuality = value; Apply(settings); }
    }

    public static float ShadowDistance
    {
        get => Get().ShadowDistance;
        set { var settings = Get(); settings.ShadowDistance = value; Apply(settings); }
    }

    /// <summary>Shadow cascades of the main directional light, 1 to 4. 1 is the single shadow map.</summary>
    public static int ShadowCascades
    {
        get => Get().ShadowCascades;
        set { var settings = Get(); settings.ShadowCascades = value; Apply(settings); }
    }

    public static int MaxLights
    {
        get => Get().MaxLights;
        set { var settings = Get(); settings.MaxLights = value; Apply(settings); }
    }

    public static float Exposure
    {
        get => Get().Exposure;
        set { var settings = Get(); settings.Exposure = value; Apply(settings); }
    }

    public static ToneMappingMode ToneMapping
    {
        get => Get().ToneMapping;
        set { var settings = Get(); settings.ToneMapping = value; Apply(settings); }
    }

    /// <summary>Screen-space ambient occlusion of the 3D renderer; darkens ambient and sky light only.</summary>
    public static AmbientOcclusionQualityLevel AmbientOcclusion
    {
        get => Get().AmbientOcclusion;
        set { var settings = Get(); settings.AmbientOcclusion = value; Apply(settings); }
    }

    /// <summary>World units within which geometry occludes a point; clamped to 0.05..10.</summary>
    public static float AmbientOcclusionRadius
    {
        get => Get().AmbientOcclusionRadius;
        set { var settings = Get(); settings.AmbientOcclusionRadius = value; Apply(settings); }
    }

    /// <summary>Exponent on the visibility (1 = physically based); clamped to 0..4.</summary>
    public static float AmbientOcclusionIntensity
    {
        get => Get().AmbientOcclusionIntensity;
        set { var settings = Get(); settings.AmbientOcclusionIntensity = value; Apply(settings); }
    }

    /// <summary>Screen-space indirect diffuse light of the 3D renderer (one bounce of the lit surfaces on screen).</summary>
    public static IndirectDiffuseQualityLevel IndirectDiffuse
    {
        get => Get().IndirectDiffuse;
        set { var settings = Get(); settings.IndirectDiffuse = value; Apply(settings); }
    }

    /// <summary>Multiplier on the bounced light; clamped to 0..4.</summary>
    public static float IndirectDiffuseIntensity
    {
        get => Get().IndirectDiffuseIntensity;
        set { var settings = Get(); settings.IndirectDiffuseIntensity = value; Apply(settings); }
    }

    /// <summary>World units a ray travels to find a lit surface; clamped to 0.25..50.</summary>
    public static float IndirectDiffuseRadius
    {
        get => Get().IndirectDiffuseRadius;
        set { var settings = Get(); settings.IndirectDiffuseRadius = value; Apply(settings); }
    }

    /// <summary>Screen-space reflections of glossy opaque surfaces with the standard 3D shader.</summary>
    public static ScreenSpaceReflectionsQualityLevel ScreenSpaceReflections
    {
        get => Get().ScreenSpaceReflections;
        set { var settings = Get(); settings.ScreenSpaceReflections = value; Apply(settings); }
    }

    /// <summary>
    /// Keeps 3D light that is brighter than white until post-processing: bloom, screen-space reflections and indirect light
    /// then follow the real strength of a light instead of its clipped display color.
    /// </summary>
    public static bool HdrSceneColor
    {
        get => Get().HdrSceneColor;
        set { var settings = Get(); settings.HdrSceneColor = value; Apply(settings); }
    }

    /// <summary>Quality of the fog of cameras with <see cref="Camera3D.VolumetricFog"/>; Off hides it.</summary>
    public static VolumetricFogQualityLevel VolumetricFog
    {
        get => Get().VolumetricFog;
        set { var settings = Get(); settings.VolumetricFog = value; Apply(settings); }
    }

    /// <summary>Quality of sun shadows that soften with distance; see <see cref="DirectionalLight.AngularSize"/>.</summary>
    public static SoftShadowsQualityLevel SoftShadows
    {
        get => Get().SoftShadows;
        set { var settings = Get(); settings.SoftShadows = value; Apply(settings); }
    }

    public static float RenderScale
    {
        get => GetRenderScale();
        set => SetRenderScale(value);
    }

    public static UpscaleFilterMode UpscaleFilter
    {
        get => GetUpscaleFilter();
        set => SetUpscaleFilter(value);
    }

    public static bool PostProcessingEnabled
    {
        get => IsPostProcessingEnabled();
        set => SetPostProcessingEnabled(value);
    }

    public static PostProcessingQualityLevel PostProcessingQuality
    {
        get => GetPostProcessingQuality();
        set => SetPostProcessingQuality(value);
    }

    public static ParticleQualityLevel ParticleQuality
    {
        get => GetParticleQuality();
        set => SetParticleQuality(value);
    }

    public static TextureQualityLevel GetTextureQuality() => Get().TextureQuality;
    public static GraphicsApplyStatus SetTextureQuality(TextureQualityLevel value)
    {
        var settings = Get();
        settings.TextureQuality = value;
        return Apply(settings);
    }

    public static AnisotropicFilteringLevel GetAnisotropicFiltering() => Get().AnisotropicFiltering;
    public static GraphicsApplyStatus SetAnisotropicFiltering(AnisotropicFilteringLevel value)
    {
        var settings = Get();
        settings.AnisotropicFiltering = value;
        return Apply(settings);
    }

    public static AntiAliasingMode GetAntiAliasing() => Get().AntiAliasing;
    public static GraphicsApplyStatus SetAntiAliasing(AntiAliasingMode value)
    {
        var settings = Get();
        settings.AntiAliasing = value;
        return Apply(settings);
    }

    public static AntiAliasingQualityLevel GetAntiAliasingQuality() => Get().AntiAliasingQuality;
    public static GraphicsApplyStatus SetAntiAliasingQuality(AntiAliasingQualityLevel value)
    {
        var settings = Get();
        settings.AntiAliasingQuality = value;
        return Apply(settings);
    }

    /// <summary>Applied at the next frame; samplers are rebuilt then. See <see cref="TextureQualityLevel"/>.</summary>
    public static TextureQualityLevel TextureQuality
    {
        get => GetTextureQuality();
        set => SetTextureQuality(value);
    }

    public static AnisotropicFilteringLevel AnisotropicFiltering
    {
        get => GetAnisotropicFiltering();
        set => SetAnisotropicFiltering(value);
    }

    public static AntiAliasingMode AntiAliasing
    {
        get => GetAntiAliasing();
        set => SetAntiAliasing(value);
    }

    public static AntiAliasingQualityLevel AntiAliasingQuality
    {
        get => GetAntiAliasingQuality();
        set => SetAntiAliasingQuality(value);
    }

    /// <summary>
    /// Fewer updates for Animators and SkinnedMeshRenderers far from the camera (their DistanceRate set to
    /// ProjectSetting); e.g. off on fast PCs and on for phones.
    /// </summary>
    public static bool AnimationDistanceRateEnabled
    {
        get => Get().AnimationDistanceRateEnabled;
        set { var settings = Get(); settings.AnimationDistanceRateEnabled = value; Apply(settings); }
    }

    public static float AnimationHalfRateDistance
    {
        get => Get().AnimationHalfRateDistance;
        set { var settings = Get(); settings.AnimationHalfRateDistance = value; Apply(settings); }
    }

    public static float AnimationQuarterRateDistance
    {
        get => Get().AnimationQuarterRateDistance;
        set { var settings = Get(); settings.AnimationQuarterRateDistance = value; Apply(settings); }
    }
}

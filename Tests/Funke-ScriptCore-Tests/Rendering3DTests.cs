using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

public class Rendering3DTests
{
    [Fact]
    public void GraphicsSettingsDefaultsMatchNative()
    {
        // Mirrors Funke-Engine/src/Core/GraphicsSettings.hpp.
        var settings = new GraphicsSettings();
        Assert.Equal(ShadowQualityLevel.Medium, settings.ShadowQuality);
        Assert.Equal(40.0f, settings.ShadowDistance);
        Assert.Equal(1, settings.ShadowCascades);
        Assert.Equal(1, GraphicsSettings.MinShadowCascades);
        Assert.Equal(4, GraphicsSettings.MaxShadowCascades);
        Assert.Equal(16, settings.MaxLights);
        Assert.Equal(1.0f, settings.Exposure);
        Assert.Equal(ToneMappingMode.ACES, settings.ToneMapping);
        Assert.Equal(64, GraphicsSettings.MaxMaxLights);

        var legacy = new GraphicsSettings(0.5f, UpscaleFilterMode.Point, false, PostProcessingQualityLevel.Low, ParticleQualityLevel.Off);
        Assert.Equal(ShadowQualityLevel.Medium, legacy.ShadowQuality);
        Assert.Equal(1, legacy.ShadowCascades);
        Assert.Equal(16, legacy.MaxLights);
    }

    [Fact]
    public void EnumValuesMatchNative()
    {
        Assert.Equal(0, (int)CameraBackground.Skybox);
        Assert.Equal(1, (int)CameraBackground.SolidColor);
        Assert.Equal(3, (int)ShadowQualityLevel.High);
        Assert.Equal(2, (int)ToneMappingMode.ACES);
    }

    [Fact]
    public void PackedLayoutsMatchScriptBindings3D()
    {
        Assert.Equal(16, InternalCalls.MaterialValueCount);
        Assert.Equal(9, InternalCalls.PointLightValueCount);
        Assert.Equal(11, InternalCalls.SpotLightValueCount);
        Assert.Equal(23, InternalCalls.CameraSkyValueCount);
        Assert.Equal(57, InternalCalls.ParticleSystem3DValueCount);
        Assert.Equal(21, InternalCalls.SkinnedMeshRendererValueCount);
        Assert.Equal(9, InternalCalls.SkinnedMeshBoneValueCount);
    }

    [Fact]
    public void RootMotionEnumsMatchNative()
    {
        // RootMotionMode and RootMotionAxis in SkeletalAnimation.hpp.
        Assert.Equal(1, (int)RootMotionMode.Apply);
        Assert.Equal(2, (int)RootMotionMode.Script);
        Assert.Equal(3, (int)RootMotionMode.InPlace);
        Assert.Equal(1, (int)RootMotionAxes.Horizontal);
        Assert.Equal(2, (int)RootMotionAxes.Vertical);
        Assert.Equal(4, (int)RootMotionAxes.Yaw);
    }

    [Fact]
    public void ParticleEnumsMatchNative()
    {
        Assert.Equal(2, (int)ParticleShape3D.Cone);
        Assert.Equal(3, (int)ParticleShape3D.Box);
        Assert.Equal(1, (int)ParticleSpace3D.World);
        Assert.Equal(1, (int)ParticleBlendMode3D.Additive);
        Assert.Equal(1, (int)ParticleSimulation3D.Gpu);
        Assert.Equal(1, (int)ParticleCollision3D.Plane);
        Assert.Equal(2, (int)ParticleCollision3D.Physics);
    }

    [Fact]
    public void MaterialsCompareByGuid()
    {
        Assert.Null(Material.FromAssetUUID(0));
        Material a = Material.FromAssetUUID(42)!;
        Material b = Material.FromAssetUUID(42)!;
        Assert.Equal(a, b);
        Assert.True(a == b);
        Assert.NotEqual(a, Material.FromAssetUUID(43));
    }
}

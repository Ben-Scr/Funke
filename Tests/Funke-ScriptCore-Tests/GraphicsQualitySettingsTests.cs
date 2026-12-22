using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

public class GraphicsQualitySettingsTests
{
    [Fact]
    public void QualityDefaultsMatchNative()
    {
        // Mirrors Funke-Engine/src/Core/GraphicsSettings.hpp.
        var settings = new GraphicsSettings();
        Assert.Equal(TextureQualityLevel.Full, settings.TextureQuality);
        Assert.Equal(AnisotropicFilteringLevel.X16, settings.AnisotropicFiltering);
        Assert.Equal(AntiAliasingMode.Off, settings.AntiAliasing);
        Assert.Equal(AntiAliasingQualityLevel.High, settings.AntiAliasingQuality);
        Assert.Equal(AmbientOcclusionQualityLevel.Off, settings.AmbientOcclusion);
        Assert.Equal(1.0f, settings.AmbientOcclusionRadius);
        Assert.Equal(1.0f, settings.AmbientOcclusionIntensity);
        Assert.Equal(IndirectDiffuseQualityLevel.Off, settings.IndirectDiffuse);
        Assert.Equal(1.0f, settings.IndirectDiffuseIntensity);
        Assert.Equal(5.0f, settings.IndirectDiffuseRadius);
        Assert.Equal(ScreenSpaceReflectionsQualityLevel.Off, settings.ScreenSpaceReflections);
        Assert.Equal(SoftShadowsQualityLevel.High, settings.SoftShadows);
        Assert.False(settings.HdrSceneColor);
        Assert.Equal(VolumetricFogQualityLevel.High, settings.VolumetricFog);

        var legacy = new GraphicsSettings(0.5f, UpscaleFilterMode.Point, false, PostProcessingQualityLevel.Low, ParticleQualityLevel.Off);
        Assert.Equal(TextureQualityLevel.Full, legacy.TextureQuality);
        Assert.Equal(AnisotropicFilteringLevel.X16, legacy.AnisotropicFiltering);
        Assert.Equal(AntiAliasingMode.Off, legacy.AntiAliasing);
        Assert.Equal(AntiAliasingQualityLevel.High, legacy.AntiAliasingQuality);
        Assert.Equal(AmbientOcclusionQualityLevel.Off, legacy.AmbientOcclusion);
        Assert.Equal(1.0f, legacy.AmbientOcclusionRadius);
        Assert.Equal(1.0f, legacy.AmbientOcclusionIntensity);
        Assert.Equal(IndirectDiffuseQualityLevel.Off, legacy.IndirectDiffuse);
        Assert.Equal(1.0f, legacy.IndirectDiffuseIntensity);
        Assert.Equal(5.0f, legacy.IndirectDiffuseRadius);
        Assert.Equal(ScreenSpaceReflectionsQualityLevel.Off, legacy.ScreenSpaceReflections);
        Assert.Equal(SoftShadowsQualityLevel.High, legacy.SoftShadows);
    }

    [Fact]
    public void QualityEnumValuesMatchNative()
    {
        Assert.Equal(0, (int)TextureQualityLevel.Full);
        Assert.Equal(2, (int)TextureQualityLevel.Quarter);
        Assert.Equal(0, (int)AnisotropicFilteringLevel.Off);
        Assert.Equal(4, (int)AnisotropicFilteringLevel.X16);
        Assert.Equal(1, (int)AntiAliasingMode.FXAA);
        Assert.Equal(2, (int)AntiAliasingMode.MSAA4x);
        Assert.Equal(2, (int)AntiAliasingQualityLevel.High);
        Assert.Equal(0, (int)AmbientOcclusionQualityLevel.Off);
        Assert.Equal(1, (int)AmbientOcclusionQualityLevel.Low);
        Assert.Equal(2, (int)AmbientOcclusionQualityLevel.High);
        Assert.Equal(0, (int)IndirectDiffuseQualityLevel.Off);
        Assert.Equal(1, (int)IndirectDiffuseQualityLevel.Low);
        Assert.Equal(2, (int)IndirectDiffuseQualityLevel.High);
        Assert.Equal(1, (int)ScreenSpaceReflectionsQualityLevel.Low);
        Assert.Equal(2, (int)ScreenSpaceReflectionsQualityLevel.High);
    }
}

[Collection(NativeCallbacksCollection.Name)]
public unsafe class RenderSettingsQualityBindingTests
{
    // What the engine holds after RenderSettings::Apply; ApplyQuality reports Unchanged for equal values like the native side.
    private static int s_TextureQuality;
    private static int s_Anisotropy = (int)AnisotropicFilteringLevel.X16;
    private static int s_AntiAliasing;
    private static int s_AntiAliasingQuality = (int)AntiAliasingQualityLevel.High;
    private static int s_ApplyQualityCalls;
    private static int? s_ForcedStatus;
    // Ambient occlusion quality, radius, intensity, then indirect diffuse quality, intensity, radius, then screen-space reflections and soft shadows.
    private static float[] s_AmbientOcclusion = { 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 5.0f, 0.0f, 2.0f, 0.0f, 2.0f };

    [Fact]
    public void PropertiesWriteTheNativeSettingsAndReadThemBack()
    {
        RunWithFakes(() =>
        {
            RenderSettings.TextureQuality = TextureQualityLevel.Half;
            RenderSettings.AnisotropicFiltering = AnisotropicFilteringLevel.X4;
            RenderSettings.AntiAliasing = AntiAliasingMode.FXAA;
            RenderSettings.AntiAliasingQuality = AntiAliasingQualityLevel.Low;

            Assert.Equal(1, s_TextureQuality);
            Assert.Equal(2, s_Anisotropy);
            Assert.Equal(1, s_AntiAliasing);
            Assert.Equal(0, s_AntiAliasingQuality);
            Assert.Equal(TextureQualityLevel.Half, RenderSettings.TextureQuality);
            Assert.Equal(AnisotropicFilteringLevel.X4, RenderSettings.AnisotropicFiltering);
            Assert.Equal(AntiAliasingMode.FXAA, RenderSettings.AntiAliasing);
            Assert.Equal(AntiAliasingQualityLevel.Low, RenderSettings.AntiAliasingQuality);

            GraphicsSettings snapshot = RenderSettings.Get();
            Assert.Equal(TextureQualityLevel.Half, snapshot.TextureQuality);
            Assert.Equal(AntiAliasingMode.FXAA, snapshot.AntiAliasing);
        });
    }

    [Fact]
    public void SetMethodsReturnTheApplyStatus()
    {
        RunWithFakes(() =>
        {
            Assert.Equal(GraphicsApplyStatus.Applied, RenderSettings.SetAntiAliasing(AntiAliasingMode.FXAA));
            Assert.Equal(GraphicsApplyStatus.Unchanged, RenderSettings.SetAntiAliasing(AntiAliasingMode.FXAA));
            Assert.Equal(GraphicsApplyStatus.Applied, RenderSettings.SetTextureQuality(TextureQualityLevel.Quarter));
            Assert.Equal(GraphicsApplyStatus.Applied, RenderSettings.SetAnisotropicFiltering(AnisotropicFilteringLevel.Off));
            Assert.Equal(GraphicsApplyStatus.Applied, RenderSettings.SetAntiAliasingQuality(AntiAliasingQualityLevel.Medium));
            Assert.Equal(GraphicsApplyStatus.Applied, RenderSettings.SetAntiAliasing(AntiAliasingMode.MSAA4x));
            Assert.Equal(2, s_AntiAliasing);
            Assert.Equal(AntiAliasingMode.MSAA4x, RenderSettings.AntiAliasing);

            s_ForcedStatus = (int)GraphicsApplyStatus.WrongThread;
            Assert.Equal(GraphicsApplyStatus.WrongThread, RenderSettings.SetTextureQuality(TextureQualityLevel.Full));
        });
    }

    [Fact]
    public void AmbientOcclusionRoundTripsThroughTheNativeSettings()
    {
        RunWithFakes(() =>
        {
            Assert.Equal(AmbientOcclusionQualityLevel.Off, RenderSettings.AmbientOcclusion);
            RenderSettings.AmbientOcclusion = AmbientOcclusionQualityLevel.High;
            RenderSettings.AmbientOcclusionRadius = 0.5f;
            RenderSettings.AmbientOcclusionIntensity = 1.5f;
            Assert.Equal(new[] { 2.0f, 0.5f, 1.5f, 0.0f, 1.0f, 5.0f, 0.0f, 2.0f, 0.0f, 2.0f }, s_AmbientOcclusion);
            GraphicsSettings snapshot = RenderSettings.Get();
            Assert.Equal(AmbientOcclusionQualityLevel.High, snapshot.AmbientOcclusion);
            Assert.Equal(0.5f, snapshot.AmbientOcclusionRadius);
            Assert.Equal(1.5f, snapshot.AmbientOcclusionIntensity);
        });
    }

    [Fact]
    public void IndirectDiffuseRoundTripsThroughTheNativeSettings()
    {
        RunWithFakes(() =>
        {
            Assert.Equal(IndirectDiffuseQualityLevel.Off, RenderSettings.IndirectDiffuse);
            RenderSettings.AmbientOcclusion = AmbientOcclusionQualityLevel.Low;
            RenderSettings.IndirectDiffuse = IndirectDiffuseQualityLevel.Low;
            RenderSettings.IndirectDiffuseIntensity = 2.0f;
            RenderSettings.IndirectDiffuseRadius = 8.0f;
            // Ambient occlusion keeps its value when indirect light changes, and the other way round.
            Assert.Equal(new[] { 1.0f, 1.0f, 1.0f, 1.0f, 2.0f, 8.0f, 0.0f, 2.0f, 0.0f, 2.0f }, s_AmbientOcclusion);
            GraphicsSettings snapshot = RenderSettings.Get();
            Assert.Equal(IndirectDiffuseQualityLevel.Low, snapshot.IndirectDiffuse);
            Assert.Equal(2.0f, snapshot.IndirectDiffuseIntensity);
            Assert.Equal(8.0f, snapshot.IndirectDiffuseRadius);
            Assert.Equal(AmbientOcclusionQualityLevel.Low, snapshot.AmbientOcclusion);
        });
    }

    [Fact]
    public void ScreenSpaceReflectionsRoundTripThroughTheNativeSettings()
    {
        RunWithFakes(() =>
        {
            Assert.Equal(ScreenSpaceReflectionsQualityLevel.Off, RenderSettings.ScreenSpaceReflections);
            foreach (var quality in new[] { ScreenSpaceReflectionsQualityLevel.High, ScreenSpaceReflectionsQualityLevel.Low, ScreenSpaceReflectionsQualityLevel.Off })
            {
                RenderSettings.ScreenSpaceReflections = quality;
                Assert.Equal(new[] { 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 5.0f, (float)(int)quality, 2.0f, 0.0f, 2.0f }, s_AmbientOcclusion);
                Assert.Equal(quality, RenderSettings.Get().ScreenSpaceReflections);
            }
            RenderSettings.SoftShadows = SoftShadowsQualityLevel.Low;
            Assert.Equal(1.0f, s_AmbientOcclusion[7]);
            Assert.Equal(SoftShadowsQualityLevel.Low, RenderSettings.SoftShadows);
            RenderSettings.HdrSceneColor = true;
            Assert.True(RenderSettings.HdrSceneColor);
            RenderSettings.VolumetricFog = VolumetricFogQualityLevel.Low;
            Assert.Equal(VolumetricFogQualityLevel.Low, RenderSettings.VolumetricFog);
            Assert.Equal(SoftShadowsQualityLevel.Low, RenderSettings.SoftShadows);
        });
    }

    [Fact]
    public void ChangingOneSettingSendsTheOthersUnchanged()
    {
        RunWithFakes(() =>
        {
            s_TextureQuality = (int)TextureQualityLevel.Quarter;
            s_Anisotropy = (int)AnisotropicFilteringLevel.X8;
            RenderSettings.AntiAliasing = AntiAliasingMode.FXAA;
            Assert.Equal(1, s_ApplyQualityCalls);
            Assert.Equal((int)TextureQualityLevel.Quarter, s_TextureQuality);
            Assert.Equal((int)AnisotropicFilteringLevel.X8, s_Anisotropy);
            Assert.Equal((int)AntiAliasingQualityLevel.High, s_AntiAliasingQuality);
        });
    }

    private static void RunWithFakes(Action test)
    {
        s_TextureQuality = (int)TextureQualityLevel.Full;
        s_Anisotropy = (int)AnisotropicFilteringLevel.X16;
        s_AntiAliasing = (int)AntiAliasingMode.Off;
        s_AntiAliasingQuality = (int)AntiAliasingQualityLevel.High;
        s_ApplyQualityCalls = 0;
        s_ForcedStatus = null;
        s_AmbientOcclusion = new[] { 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 5.0f, 0.0f, 2.0f, 0.0f, 2.0f };

        NativeBindingsStruct previous = NativeCallbacks.Bindings;
        try
        {
            NativeBindingsStruct bindings = previous;
            bindings.RenderSettings_Get = &FakeGet;
            bindings.RenderSettings_Apply = &FakeApply;
            bindings.RenderSettings_Get3D = &FakeGet3D;
            bindings.RenderSettings_Apply3D = &FakeApply3D;
            bindings.RenderSettings_GetQuality = &FakeGetQuality;
            bindings.RenderSettings_ApplyQuality = &FakeApplyQuality;
            bindings.RenderSettings_GetAnimation = &FakeGetAnimation;
            bindings.RenderSettings_ApplyAnimation = &FakeApplyAnimation;
            bindings.RenderSettings_GetShadowCascades = &FakeGetShadowCascades;
            bindings.RenderSettings_ApplyShadowCascades = &FakeApplyShadowCascades;
            bindings.RenderSettings_GetAmbientOcclusion = &FakeGetAmbientOcclusion;
            bindings.RenderSettings_ApplyAmbientOcclusion = &FakeApplyAmbientOcclusion;
            NativeCallbacks.Bindings = bindings;
            test();
        }
        finally
        {
            NativeCallbacks.Bindings = previous;
        }
    }

    // ── Fake native side ────────────────────────────────────────────

    [UnmanagedCallersOnly]
    private static void FakeGet(float* renderScale, int* upscaleFilter, int* postProcessingEnabled,
        int* postProcessingQuality, int* particleQuality)
    {
        *renderScale = 1.0f;
        *upscaleFilter = (int)UpscaleFilterMode.Linear;
        *postProcessingEnabled = 1;
        *postProcessingQuality = (int)PostProcessingQualityLevel.High;
        *particleQuality = (int)ParticleQualityLevel.High;
    }

    [UnmanagedCallersOnly]
    private static int FakeApply(float renderScale, int upscaleFilter, int postProcessingEnabled,
        int postProcessingQuality, int particleQuality) => (int)GraphicsApplyStatus.Unchanged;

    [UnmanagedCallersOnly]
    private static void FakeGet3D(int* shadowQuality, float* shadowDistance, int* maxLights, float* exposure, int* toneMapping)
    {
        *shadowQuality = (int)ShadowQualityLevel.Medium;
        *shadowDistance = 40.0f;
        *maxLights = 16;
        *exposure = 1.0f;
        *toneMapping = (int)ToneMappingMode.ACES;
    }

    [UnmanagedCallersOnly]
    private static int FakeApply3D(int shadowQuality, float shadowDistance, int maxLights, float exposure, int toneMapping)
        => (int)GraphicsApplyStatus.Unchanged;

    [UnmanagedCallersOnly]
    private static void FakeGetQuality(int* textureQuality, int* anisotropicFiltering, int* antiAliasing, int* antiAliasingQuality)
    {
        *textureQuality = s_TextureQuality;
        *anisotropicFiltering = s_Anisotropy;
        *antiAliasing = s_AntiAliasing;
        *antiAliasingQuality = s_AntiAliasingQuality;
    }

    [UnmanagedCallersOnly]
    private static int FakeApplyQuality(int textureQuality, int anisotropicFiltering, int antiAliasing, int antiAliasingQuality)
    {
        s_ApplyQualityCalls++;
        if (s_ForcedStatus is int forced) return forced;
        bool changed = textureQuality != s_TextureQuality || anisotropicFiltering != s_Anisotropy
            || antiAliasing != s_AntiAliasing || antiAliasingQuality != s_AntiAliasingQuality;
        s_TextureQuality = textureQuality;
        s_Anisotropy = anisotropicFiltering;
        s_AntiAliasing = antiAliasing;
        s_AntiAliasingQuality = antiAliasingQuality;
        return (int)(changed ? GraphicsApplyStatus.Applied : GraphicsApplyStatus.Unchanged);
    }

    [UnmanagedCallersOnly]
    private static void FakeGetAnimation(float* values, int count)
    {
        for (int i = 0; i < count; i++) values[i] = 0.0f;
    }

    [UnmanagedCallersOnly]
    private static int FakeApplyAnimation(float* values, int count) => (int)GraphicsApplyStatus.Unchanged;

    [UnmanagedCallersOnly]
    private static int FakeGetShadowCascades() => 1;

    [UnmanagedCallersOnly]
    private static int FakeApplyShadowCascades(int cascades) => (int)GraphicsApplyStatus.Unchanged;

    [UnmanagedCallersOnly]
    private static void FakeGetAmbientOcclusion(float* values, int count)
    {
        for (int i = 0; i < count && i < s_AmbientOcclusion.Length; i++) values[i] = s_AmbientOcclusion[i];
    }

    [UnmanagedCallersOnly]
    private static int FakeApplyAmbientOcclusion(float* values, int count)
    {
        bool changed = false;
        for (int i = 0; i < count && i < s_AmbientOcclusion.Length; i++)
        {
            changed |= values[i] != s_AmbientOcclusion[i];
            s_AmbientOcclusion[i] = values[i];
        }
        return (int)(changed ? GraphicsApplyStatus.Applied : GraphicsApplyStatus.Unchanged);
    }
}

[Collection(NativeCallbacksCollection.Name)]
public unsafe class RuntimeTextureLifetimeTests
{
    private static ulong s_NextId;
    private static int s_Destroyed;
    private static int s_Playing;
    private static readonly System.Collections.Generic.HashSet<ulong> s_Native = new();
    [UnmanagedCallersOnly] private static int Playing() => s_Playing;
    [UnmanagedCallersOnly] private static ulong Create(int w, int h, byte* pixels, int filter)
    {
        ulong id = ++s_NextId;
        s_Native.Add(id);
        return id;
    }
    [UnmanagedCallersOnly] private static void Destroy(ulong id)
    {
        if (s_Native.Remove(id)) ++s_Destroyed;
    }

    [Fact]
    public void ScopeCleanupSharesUuidOwnershipAndInvalidatesAllWrappers()
    {
        var saved = NativeCallbacks.Bindings;
        var playing = Funke.Jobs.ScriptResourceScope.IsPlaying;
        NativeCallbacks.Bindings.Texture_CreateRuntime = &Create;
        NativeCallbacks.Bindings.Texture_DestroyRuntime = &Destroy;
        Funke.Jobs.ScriptResourceScope.IsPlaying = &Playing;
        Texture? persistent = null;
        try
        {
            s_Native.Clear(); s_Destroyed = 0; s_Playing = 1;
            Funke.Jobs.ScriptResourceScope.Resume(false);
            int baseline = Texture.RuntimeBufferCount;
            long bytes = Texture.RuntimeBufferBytes;
            Texture.BeforeRuntimeRegistrationForTesting = () => throw new InvalidOperationException("registration probe");
            Assert.Throws<InvalidOperationException>(() => Texture.Create(2, 2));
            Assert.Empty(s_Native);
            Assert.Equal(baseline, Texture.RuntimeBufferCount);
            Assert.Equal(bytes, Texture.RuntimeBufferBytes);
            Texture.BeforeRuntimeRegistrationForTesting = null;
            s_Destroyed = 0;
            persistent = Texture.Create(2, 2, lifetime: RuntimeTextureLifetime.Manual)!;
            var generation = Texture.Create(2, 2, lifetime: RuntimeTextureLifetime.ScriptGeneration)!;
            for (int cycle = 0; cycle < 50; ++cycle)
            {
                s_Playing = 1;
                var texture = Texture.Create(4, 4)!;
                var copy = new Texture(texture.UUID);
                Assert.Equal(baseline + 3, Texture.RuntimeBufferCount);
                Assert.Equal(bytes + 96, Texture.RuntimeBufferBytes);
                texture.SetPixel(new Vector2Int(1, 1), new Color(1, 0, 0, 1));
                Assert.Equal(1, copy.GetPixel(new Vector2Int(1, 1)).R);
                if (cycle % 2 == 0) texture.Dispose();
                s_Playing = 0;
                Texture.CleanupRuntimeTextures(true);
                Funke.Jobs.ScriptResourceScope.EndPlay();
                Assert.False(copy.IsValid);
                Assert.Equal(0ul, copy.UUID);
                Assert.Throws<InvalidOperationException>(() => copy.SetPixel(default, default));
                copy.Dispose(); texture.Dispose();
                Assert.Equal(baseline + 2, Texture.RuntimeBufferCount);
                Assert.Equal(bytes + 32, Texture.RuntimeBufferBytes);
                Assert.Equal(2, s_Native.Count);
                Assert.Equal(cycle + 1, s_Destroyed);
            }
            Texture.CleanupRuntimeTextures(false);
            Assert.False(generation.IsValid);
            Assert.True(persistent.IsValid);
            Assert.Single(s_Native);
            persistent.Dispose(); persistent.Dispose();
            Assert.Equal(baseline, Texture.RuntimeBufferCount);
            Assert.Equal(bytes, Texture.RuntimeBufferBytes);
            Assert.Empty(s_Native);
        }
        finally
        {
            Texture.CleanupRuntimeTextures(false);
            persistent?.Dispose();
            Texture.BeforeRuntimeRegistrationForTesting = null;
            Funke.Jobs.ScriptResourceScope.IsPlaying = playing;
            Funke.Jobs.ScriptResourceScope.Resume(false);
            NativeCallbacks.Bindings = saved;
        }
    }

    [Fact]
    public void PixelDataWritesTheSameBufferAsSetPixels()
    {
        var saved = NativeCallbacks.Bindings;
        var playing = Funke.Jobs.ScriptResourceScope.IsPlaying;
        NativeCallbacks.Bindings.Texture_CreateRuntime = &Create;
        NativeCallbacks.Bindings.Texture_DestroyRuntime = &Destroy;
        Funke.Jobs.ScriptResourceScope.IsPlaying = &Playing;
        Texture? texture = null;
        try
        {
            s_Native.Clear(); s_Destroyed = 0; s_Playing = 1;
            Funke.Jobs.ScriptResourceScope.Resume(false);
            texture = Texture.Create(3, 2, lifetime: RuntimeTextureLifetime.Manual)!;
            var data = texture.GetPixelData();
            Assert.Equal(3 * 2 * 4, data.Length);
            // Pixel (2, 1): row-major, 4 bytes per pixel.
            int i = (1 * 3 + 2) * 4;
            data[i] = 255; data[i + 1] = 128; data[i + 2] = 0; data[i + 3] = 255;
            var c = texture.GetPixel(new Vector2Int(2, 1));
            Assert.Equal(1f, c.R);
            Assert.Equal(128f / 255f, c.G, 5);
            Assert.Equal(0f, c.B);
            // SetPixels writes through the same buffer the view sees.
            var colors = new Color[6];
            colors[0] = new Color(0f, 1f, 0f, 1f);
            texture.SetPixels(colors);
            Assert.Equal(0, texture.GetPixelData()[0]);
            Assert.Equal(255, texture.GetPixelData()[1]);
        }
        finally
        {
            texture?.Dispose();
            Texture.CleanupRuntimeTextures(false);
            Funke.Jobs.ScriptResourceScope.IsPlaying = playing;
            Funke.Jobs.ScriptResourceScope.Resume(false);
            NativeCallbacks.Bindings = saved;
        }
    }
}

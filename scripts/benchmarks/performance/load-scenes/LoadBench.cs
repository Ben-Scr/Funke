using System;
using System.IO;
using System.Linq;
using System.Text.Json;
using Funke;

// PRF-002 load-scene probe. The workload is the authored scene; this system only freezes presentation
// settings, counts what is enabled and writes one memory/visibility checkpoint at the end of the measured window.
public sealed class LoadBench : SceneSystem
{
    private static readonly string s_Scene = Environment.GetEnvironmentVariable("FUNKE_LOADBENCH_SCENE") ?? "";
    private static readonly int s_Expected = int.Parse(Environment.GetEnvironmentVariable("FUNKE_LOADBENCH_COUNT") ?? "-1");
    private static readonly int s_EndFrame = int.Parse(Environment.GetEnvironmentVariable("FUNKE_LOADBENCH_END_FRAME") ?? "0");
    private static readonly string s_Output = Environment.GetEnvironmentVariable("FUNKE_LOADBENCH_OUTPUT") ?? ".";
    private int m_Frame;
    private long m_AllocatedStart;
    private double m_PauseStart;
    private int m_Collections;

    private void Begin()
    {
        Application.VsyncEnabled = false;
        Application.TargetFrameRate = 10000;
        Application.RunningInBackground = true;
        if (s_Scene != "Sprites2D")
            RenderSettings.ShadowQuality = ShadowQualityLevel.Medium;
        foreach (var skin in Query<SkinnedMeshRenderer>())
            skin.CullingMode = AnimationCullingMode.AlwaysAnimate;
        m_AllocatedStart = GC.GetTotalAllocatedBytes(false);
        m_PauseStart = GC.GetTotalPauseDuration().TotalMilliseconds;
        m_Collections = GC.CollectionCount(0);
        Log.Info($"LOADBENCH_BEGIN scene={s_Scene} expected={s_Expected} endFrame={s_EndFrame}");
    }

    public override void OnUpdate()
    {
        if (m_Frame == 0) Begin();
        ++m_Frame;
        if (m_Frame != s_EndFrame) return;
        DebugStats.TryGetSnapshot(out var stats);
        int sprites = Query<SpriteRenderer>().Count(s => s.Entity.IsEnabled && s.Entity.Name.StartsWith("Load"));
        int meshes = Query<MeshRenderer>().Count(m => m.Entity.IsEnabled && m.Entity.Name.StartsWith("Load"));
        int skinned = Query<SkinnedMeshRenderer>().Count(m => m.Entity.IsEnabled && m.Entity.Name.StartsWith("Load"));
        int pointLights = Query<PointLight>().Count(l => l.Entity.IsEnabled);
        int instances = s_Scene switch { "Sprites2D" => sprites, "Lit3D" => meshes, "Animated3D" => skinned, _ => -1 };
        var check = new
        {
            scene = s_Scene, expected = s_Expected, frame = m_Frame, instances, sprites, meshes, skinned, pointLights,
            shadowQuality = RenderSettings.ShadowQuality.ToString(),
            width = Application.ScreenWidth, height = Application.ScreenHeight,
            debugStatsAvailable = stats.Has(DebugMetric.CompletedFrame),
            triangles = stats.Triangles, shadowTriangles = stats.ShadowTriangles, animationsPlaying = stats.AnimationsPlaying,
            processMemoryAvailable = stats.Has(DebugMetric.ProcessMemory),
            workingSetBytes = stats.ProcessWorkingSetBytes, privateCommitBytes = stats.ProcessPrivateCommitBytes,
            textureMemoryBytes = stats.TextureMemoryBytes,
            managedHeapBytes = GC.GetTotalMemory(false),
            managedAllocatedInRunBytes = GC.GetTotalAllocatedBytes(false) - m_AllocatedStart,
            gcPauseInRunMs = GC.GetTotalPauseDuration().TotalMilliseconds - m_PauseStart,
            gen0CollectionsInRun = GC.CollectionCount(0) - m_Collections,
        };
        Directory.CreateDirectory(s_Output);
        File.WriteAllText(Path.Combine(s_Output, "checks.json"), JsonSerializer.Serialize(check, new JsonSerializerOptions { WriteIndented = true }));
        bool ok = instances == s_Expected;
        Log.Info($"LOADBENCH_{(ok ? "COMPLETE" : "MISMATCH")} scene={s_Scene} instances={instances} expected={s_Expected} triangles={stats.Triangles}");
    }
}

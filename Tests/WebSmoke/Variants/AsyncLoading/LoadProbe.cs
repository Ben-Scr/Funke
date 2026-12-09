using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using Funke;

// EDT-024: asynchronous loading in a browser build without threads. Runs one step after the other and polls the
// tasks from OnUpdate, so every frame counted while a load is pending proves the frame loop kept running.
// Ends with "WEBLOAD ok ..." or "WEBLOAD FAILED: ...".
public class LoadProbe : EntityScript
{
    private int m_Step, m_FramesInStep, m_Frames;
    private Task? m_Pending;
    private CancellationTokenSource? m_Cancel;
    private PreloadedScene? m_Preloaded;
    private readonly List<string> m_Results = new();
    private readonly List<SceneLoadPhase> m_Phases = new();
    private bool m_Done;

    private sealed class PhaseLog : IProgress<SceneLoadProgress>
    {
        private readonly List<SceneLoadPhase> m_Phases;
        public PhaseLog(List<SceneLoadPhase> phases) => m_Phases = phases;
        public void Report(SceneLoadProgress value) { if (!m_Phases.Contains(value.Phase)) m_Phases.Add(value.Phase); }
    }

    public override void OnUpdate()
    {
        if (m_Done || ++m_Frames < 30) return;   // let the startup scene settle first
        try { Advance(); }
        catch (Exception e) { Fail(e.Message); }
    }

    private void Advance()
    {
        m_FramesInStep++;
        if (m_Pending is { IsCompleted: false })
        {
            if (m_FramesInStep > 1800) Fail($"step {m_Step} never finished");
            return;
        }
        switch (m_Step)
        {
            case 0:
                Start(SceneManager.LoadSceneAsync("Big", LoadSceneMode.Additive, CancellationToken.None, new PhaseLog(m_Phases)));
                break;
            case 1:
            {
                Scene? scene = ((Task<Scene?>)m_Pending!).Result;
                if (scene == null || !SceneManager.IsSceneLoaded("Big")) { Fail("additive scene did not load"); return; }
                int entities = SceneManager.GetLoadedSceneByName("Big")?.EntityCount ?? 0;
                if (entities != 300) { Fail($"the loaded scene has {entities} of 300 entities"); return; }
                if (!m_Phases.Contains(SceneLoadPhase.Completed)) { Fail("no Completed progress report"); return; }
                m_Results.Add($"scene frames={m_FramesInStep} phases={m_Phases.Count}");
                Start(AssetManager.LoadAsync<Texture>("Textures/Probe.png"));
                break;
            }
            case 2:
                if (((Task<Texture?>)m_Pending!).Result == null) { Fail("texture did not load asynchronously"); return; }
                m_Results.Add($"texture frames={m_FramesInStep}");
                Start(SceneManager.LoadSceneAsync("NoSuchScene", LoadSceneMode.Additive));
                break;
            case 3:
                if (((Task<Scene?>)m_Pending!).Result != null) { Fail("a missing scene loaded"); return; }
                if (SceneManager.GetActiveScene()?.Name != "SampleScene" || !SceneManager.IsSceneLoaded("Big")) { Fail("a failed load damaged the loaded scenes"); return; }
                m_Results.Add("missing=null");
                m_Cancel = new CancellationTokenSource();
                Start(SceneManager.LoadSceneAsync("Other", LoadSceneMode.Additive, m_Cancel.Token));
                m_Cancel.Cancel();
                break;
            case 4:
                if (!m_Pending!.IsCanceled) { Fail("a cancelled load was not reported as cancelled"); return; }
                if (SceneManager.IsSceneLoaded("Other")) { Fail("a cancelled load activated its scene"); return; }
                m_Results.Add("cancelled");
                Start(SceneManager.PreloadSceneAsync("Other"));
                break;
            case 5:
                m_Preloaded = ((Task<PreloadedScene?>)m_Pending!).Result;
                if (m_Preloaded == null) { Fail("preload failed"); return; }
                if (SceneManager.IsSceneLoaded("Other")) { Fail("preload already activated the scene"); return; }
                Start(m_Preloaded.ActivateAsync(LoadSceneMode.Additive));
                break;
            case 6:
                if (((Task<Scene?>)m_Pending!).Result == null || (SceneManager.GetLoadedSceneByName("Other")?.EntityCount ?? 0) != 3) { Fail("preloaded scene did not activate"); return; }
                m_Results.Add("preload+activate");
                SceneManager.UnloadScene("Big");
                m_Done = true;
                Log.Info("WEBLOAD ok " + string.Join(" | ", m_Results));
                break;
        }
    }

    private void Start(Task task)
    {
        m_Pending = task;
        m_Step++;
        m_FramesInStep = 0;
    }

    private void Fail(string reason)
    {
        m_Done = true;
        Log.Error("WEBLOAD FAILED: " + reason);
    }
}

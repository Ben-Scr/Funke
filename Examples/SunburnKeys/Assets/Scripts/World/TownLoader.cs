using System;
using System.Threading.Tasks;
using Funke;

/// <summary>Keeps the pieces of the town around the player loaded and lets the others go. One piece at a time, the nearest first.</summary>
public class TownLoader : EntityScript
{
    public TownData? Town;
    public CameraFollow? View;
    [ToolTip("Metres. The picture reaches about 60 m from the player.")] public float LoadWithin = 95f, UnloadBeyond = 140f;
    [ToolTip("Seconds of driving that are looked ahead.")] public float LookAhead = 1.5f;

    private enum Step : byte { Away, Moving, Here, Sea }
    private Step[] m_Steps = Array.Empty<Step>();
    private bool m_Busy;
    public static TownLoader? Current { get; private set; }
    /// <summary>The start is loaded; the game can begin.</summary>
    public bool Ready { get; private set; }
    public int Loaded { get; private set; }
    /// <summary>Tests: everything stays loaded.</summary>
    public bool KeepAll { get; set; }
    /// <summary>For tests, since the last reset: the longest a piece took, in seconds, and how near to the player it still was missing, in metres.</summary>
    public float Slowest { get; set; }
    public float Nearest { get; set; } = 999f;
    [ResetOnPlay] private static void Forget() => Current = null;

    public override void OnAwake() { Current = this; m_Steps = new Step[Town?.Count ?? 0]; foreach (int i in Town?.Open ?? new()) m_Steps[i] = Step.Sea; }
    public override void OnDestroy() { if (Current == this) Current = null; }
    /// <summary>True where nothing is missing: the ground is there, or there is nothing but sea.</summary>
    public bool Covers(Vector3 p) => Town != null && (Town.At(p) is var i && i < 0 || m_Steps[i] is Step.Here or Step.Sea);

    public override void OnUpdate()
    {
        if (m_Busy || Town == null || View == null) return;
        Vector3 at = View.At, ahead = at + View.Velocity * LookAhead; int next = -1, last = -1; float near = KeepAll ? float.MaxValue : LoadWithin * CameraFollow.Wide, far = UnloadBeyond * CameraFollow.Wide;
        for (int i = 0; i < m_Steps.Length; i++)
        {
            float d = Mathf.Min(Town.Distance(i, at), Town.Distance(i, ahead));
            if (m_Steps[i] == Step.Away && d < near) { near = d; next = i; }
            if (m_Steps[i] == Step.Here && d > far && !KeepAll) { far = d; last = i; }
        }
        if (next >= 0) _ = Change(next, true); else { Ready = true; if (last >= 0) _ = Change(last, false); }
    }

    private async Task Change(int piece, bool load)
    {
        m_Busy = true; m_Steps[piece] = Step.Moving; bool here = false; long began = System.Diagnostics.Stopwatch.GetTimestamp();
        if (load) here = await SceneManager.LoadSceneAsync(Town!.Name(piece), LoadSceneMode.Additive, DestroyToken) != null;
        else await SceneManager.UnloadSceneAsync(Town!.Name(piece));
        if (load && !here && !DestroyToken.IsCancellationRequested) Log.Error($"The town misses {Town.Name(piece)}.");
        if (here && View != null) { Slowest = Mathf.Max(Slowest, (float)System.Diagnostics.Stopwatch.GetElapsedTime(began).TotalSeconds); Nearest = Mathf.Min(Nearest, Town!.Distance(piece, View.At)); }
        m_Steps[piece] = here ? Step.Here : Step.Away; Loaded += here ? 1 : load ? 0 : -1; m_Busy = false;
    }
}

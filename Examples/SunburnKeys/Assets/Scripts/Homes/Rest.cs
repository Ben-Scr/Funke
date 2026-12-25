using System;
using Funke;

/// <summary>It gets dark for a moment, and something is different afterwards: a night in a bed, or a ride in a taxi.</summary>
public class Rest : EntityScript
{
    public Player? Player;
    public float Seconds = 1.8f;
    /// <summary>0 awake, 1 all dark.</summary>
    public float Dark { get; private set; }
    public static Rest? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    private float m_Time = -1f; private Action? m_Half; private string m_Line = "";
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    /// <summary>Saves the game and heals.</summary>
    public void Sleep(HomeRow at) => Go(() => { Player?.Health?.Fill(); Wanted.Current?.Clear(); SaveGame.Current?.Save(at); }, "GAME SAVED");
    public void Ride(Vector3 to) => Go(() => { Sfx.Play("EngineStart", 0.5f); if (Player?.Car != null) Player.Leave(true); Player?.Travel(new Vector3(to.X, 0.05f, to.Z)); }, "");
    private void Go(Action half, string line) { if (m_Time >= 0f || Player == null) return; m_Time = 0f; m_Half = half; m_Line = line; Player.HasControl = false; Player.Person?.Stop(); }
    public override void OnUpdate()
    {
        if (m_Time < 0f || Player == null) return; float was = m_Time; float half = Seconds * 0.5f;
        // Not before the ground at the new place is there.
        if (was < half || TownLoader.Current is { Ready: true }) m_Time += Time.DeltaTime; Dark = Mathf.Clamp01((half - Mathf.Abs(m_Time - half)) / (half * 0.6f));
        if (was < half && m_Time >= half) m_Half?.Invoke();
        if (m_Time < Seconds) return; m_Time = -1f; Dark = 0f; Player.HasControl = true; if (m_Line != "") Screens.Current?.Say(m_Line);
    }
}

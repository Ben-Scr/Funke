using System;
using Funke;

/// <summary>What happens when the player has no health left, or when the police have them: a moment on the ground, then they are somewhere else. The clinic takes cash; the police take the weapons as well.</summary>
public class PlayerFate : EntityScript
{
    public Player? Player;
    [ToolTip("Name of the place in TownData where they wake up.")] public string WakesUpAt = "CLINIC", ReleasedAt = "POLICE";
    [ToolTip("Metres from there into the hall of the station.")] public Vector2 ReleasedInside = new(0f, -6.6f);
    [ToolTip("Seconds on the ground, and in the dark.")] public float LiesFor = 2.6f, DarkFor = 0.9f;
    /// <summary>0 awake, up to 1 everything is dark.</summary>
    public float Dark { get; private set; }
    public bool Out { get; private set; }
    public static PlayerFate? Current { get; private set; }
    public event Action? KnockedOut, WokeUp;
    /// <summary>It was the police.</summary>
    public bool Arrested { get; private set; }
    /// <summary>What the clinic or the police took.</summary>
    public int Bill { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    private float m_Time, m_Ready;

    public override void OnAwake() => Current = this;
    public override void OnStart() { if (Player?.Health is { } h) h.Died += Fall; }
    public override void OnDestroy() { if (Player?.Health is { } h) h.Died -= Fall; if (Current == this) Current = null; }
    private void Fall(PersonHealth h, Hurt how)
    {
        if (Player == null || Out) return;
        if (Player.Car != null) { Player.Leave(true); Player.Fall?.Lie(how.Way * 2f); }
        Arrested = false; End(Wallet.Current is { } w ? w.Lose(w.LostWhenOut) : 0, "Down");
    }
    private void End(int bill, string sound) { Out = true; m_Time = 0f; Bill = bill; Player!.HasControl = false; Sfx.Play(sound, 0.8f); GameTime.Slow(0.45f); KnockedOut?.Invoke(); }
    /// <summary>fine: the share of the cash that is gone.</summary>
    public void Arrest(float fine)
    {
        if (Player is not { Health.Dead: false } p || Out) return; if (p.Car != null) p.Leave(true); p.Fall?.Up(); p.Person?.Stop(); Evidence.Take(p.Arms); Arrested = true; End(Wallet.Current?.Lose(fine) ?? 0, "LockedUp"); p.Look?.Act("Cower");
    }
    public override void OnUpdate()
    {
        if (!Out && Dark <= 0f || Player == null) return;
        m_Time += Time.UnscaledDeltaTime; if (Out) { Dark = Mathf.Clamp01((m_Time - LiesFor) / 0.35f); if (m_Time < LiesFor + 0.35f + DarkFor) return; Wake(); }
        // The picture comes back when the place is loaded and had a moment to fill with cars and people.
        else if (m_Time > 12f || (m_Ready = TownLoader.Current?.Covers(Player.Position) != false ? m_Ready + Time.UnscaledDeltaTime : 0f) > 0.4f) Dark = Mathf.MoveTowards(Dark, 0f, Time.UnscaledDeltaTime * 2.5f);
    }
    private void Wake()
    {
        Out = false; m_Ready = 0f; GameTime.Slow(1f); Player!.Health!.Fill(); Player.Fall?.Up(); Player.Look?.Done(); string place = Arrested ? ReleasedAt : WakesUpAt; if (TownLoader.Current?.Town?.Landmarks.Find(l => l.Name == place) is { } at) Player.Travel(new Vector3(at.X, 0.05f, at.Z) + (Arrested ? new Vector3(ReleasedInside.X, 0f, ReleasedInside.Y) : Vector3.Zero)); Player.HasControl = true; WokeUp?.Invoke();
    }
}

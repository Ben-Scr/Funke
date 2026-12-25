using System;
using System.Collections.Generic;
using Funke;

/// <summary>Plays conversations while the game goes on. TalkView draws the box, GoalView the arrow to a place.</summary>
public class Talks : EntityScript
{
    public Player? Player;
    [ToolTip("Letters a second.")] public float Pace = 42f;
    [ToolTip("Seconds a finished line stays, and more for each letter.")] public float Rest = 1.5f, PerLetter = 0.035f;
    [ToolTip("While it waits for the player: seconds until the box folds away, and until it comes back.")] public float Fold = 7f, Again = 30f;

    public static Talks? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public TalkData? Now { get; private set; }
    public int Index { get; private set; }
    public TalkLine? Line => Now != null && m_Ring <= 0f && Index < Now.Lines.Count ? Now.Lines[Index] : null;
    /// <summary>How much of the text is there.</summary>
    public int Letters { get; private set; }
    public bool Folded { get; private set; }
    /// <summary>Where the player should go.</summary>
    public Vector3? Goal => Line is { Wait: TalkWait.Arrive } l ? new Vector3(l.X, 0f, l.Z) : null;
    public event Action<TalkData>? Ended;
    private readonly Queue<TalkData> m_Next = new();
    private float m_Time, m_Ring, m_Done;
    private Vector3 m_From;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public void Play(TalkData talk) { if (Now == null) Begin(talk); else m_Next.Enqueue(talk); }
    private void Begin(TalkData talk) { Now = talk; m_Ring = talk.Phone ? 1.7f : 0f; if (talk.Phone) Sfx.Play("Ring", 0.5f); Turn(0); }
    private void Turn(int line) { Index = line; Letters = 0; Folded = false; m_Time = m_Done = 0f; m_From = Player?.Position ?? Vector3.Zero; }
    /// <summary>Shows the whole line, or goes on to the next one.</summary>
    public void Skip() { if (Line is not { } l) return; if (Letters < l.Said.Length) Letters = l.Said.Length; else Next(); }
    private void Next()
    {
        if (Now == null) return;
        if (Index + 1 < Now.Lines.Count) { Turn(Index + 1); return; }
        TalkData done = Now; Now = null; Ended?.Invoke(done); if (Now == null && m_Next.TryDequeue(out TalkData? next)) Begin(next);
    }

    public override void OnUpdate()
    {
        if (Now == null || Player is not { HasControl: true } p) return;
        float dt = Time.DeltaTime; if (m_Ring > 0f) { m_Ring -= dt; return; }
        if (Line is not { } line) return;
        m_Time += dt; int shown = Math.Min(line.Said.Length, (int)(m_Time * Pace));
        if (shown > Letters) { if (shown / 3 != Letters / 3 && line.Said[shown - 1] is not (' ' or '.')) Sfx.Play(Now.Speaker?.Voice ?? "Talk", 0.35f); Letters = shown; }
        if (Input.GetKeyDown(KeyCode.Enter) || Input.GetGamepadButtonDown(GamepadButton.DPadRight) || Pad.Pressed(PadKey.Talk)) { Skip(); return; }
        if (Letters < line.Said.Length) return;
        m_Done += dt; if (line.Wait == TalkWait.Nothing) { if (m_Done > Rest + line.Said.Length * PerLetter) Next(); return; }
        Folded = m_Done % Again > Fold; if (m_Done > 0.4f && Fulfilled(line, p)) Next();
    }
    private bool Fulfilled(TalkLine l, Player p) => l.Wait switch
    {
        TalkWait.Walk => p.Car != null || CarEyes.Flat(p.Position, m_From) > 3f,
        TalkWait.Run => p.Car != null || p.Person is { Running: true, Speed: > 4.5f },
        TalkWait.GetIn => p.Car != null,
        TalkWait.Drive => p.Car is { } c && MathF.Abs(c.ForwardSpeed) > 9f,
        TalkWait.Handbrake => p.Car is { Handbrake: true } c && MathF.Abs(c.ForwardSpeed) > 4f,
        TalkWait.Arrive => CarEyes.Flat(p.Position, new Vector3(l.X, 0f, l.Z)) < l.Within && (p.Car == null || p.Car.Velocity.Length() < 5f),
        TalkWait.GetOut => p.Car == null,
        _ => true,
    };
}

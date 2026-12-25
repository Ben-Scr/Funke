using System;
using Funke;

/// <summary>While an officer has the player by the arm, this fills up. Running away or knocking the officer down empties it again; when it is full, the player is arrested.</summary>
public class Handcuffs : EntityScript
{
    public Player? Player;
    /// <summary>0 free, 1 locked up.</summary>
    public float Share { get; private set; }
    public static Handcuffs? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    private int m_Held;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public void Hold(Citizen by) => Hold(by.Body?.Entity, by.Position);
    /// <summary>Also from a boat, whose crew nobody sees.</summary>
    public void Hold(Entity? by, Vector3 at) { if (m_Held == 0 && Share <= 0f) { Speech.Say(by, "GOT YOU!", 1.6f); Sfx.Play("Cuffs", 0.7f, at); } m_Held = 2; }

    public override void OnUpdate()
    {
        if (Player?.Health is { Dead: true } || PlayerFate.Current is { Out: true } || Wanted.Current is not { Rules: { } rules }) { Share = 0f; return; }
        Share = Mathf.Clamp01(Share + Time.DeltaTime * (m_Held > 0 ? 1f / rules.CuffSeconds : -1.2f)); if (m_Held > 0) m_Held--; if (Share < 1f || Mods.Safe) return;
        Share = 0f; PlayerFate.Current?.Arrest(rules.Fine);
    }
}

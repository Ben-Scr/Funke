using System;
using System.Collections.Generic;
using Funke;

public enum Alert { Calm, Seen, Lost }

/// <summary>What the police as a whole know: how much the player has done, where they were seen last, how they looked, and how far they can have come since then.</summary>
public class Wanted : EntityScript
{
    public PoliceData? Rules;
    public sealed class Hot { public Vector3 At; public float Radius, Left; }
    public static Wanted? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;

    public float Points { get; private set; }
    public int Stars { get; private set; }
    /// <summary>What the present stars bring, or nothing.</summary>
    public StarRow? Row => Rules != null && Stars > 0 ? Rules.Stars[Stars - 1] : null;
    public Alert State { get; private set; }
    /// <summary>Where the player was known to be last, and where they were going.</summary>
    public Vector3 Last { get; private set; }
    public Vector3 Going { get; private set; }
    /// <summary>How big the search area is by now.</summary>
    public float Radius { get; private set; }
    /// <summary>Seconds since anybody saw them, and how much of the last star is gone, 0 to 1.</summary>
    public float Unseen { get; private set; }
    public float Faded { get; private set; }
    public readonly Description Looks = new();
    public readonly List<Hot> Hots = new();
    /// <summary>The player has shot not long ago.</summary>
    public bool Armed => m_Armed > 0f;
    /// <summary>More stars; nobody sees them any more; somebody does again; it is over.</summary>
    public event Action? Rose, Hidden, Found, Over;
    private float m_Armed;
    private bool m_Drove;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnStart() { if (PlayerFate.Current is { } fate) fate.KnockedOut += Clear; }

    public bool Inside(Vector3 p) => State == Alert.Lost && CarEyes.Flat(p, Last) < Radius;
    public bool IsHot(Vector3 p) { foreach (Hot h in Hots) if (CarEyes.Flat(h.At, p) < h.Radius) return true; return false; }
    /// <summary>Do they look out for the player at this place? With stars everywhere, afterwards only where it is still hot.</summary>
    public bool Wants(Vector3 p) => !Mods.NoPolice && (Stars > 0 || IsHot(p) && Looks.Fits(Player.Current!));

    /// <summary>A crime that they know of. seen: they were there; otherwise somebody told them about it.</summary>
    public void Add(Crimes.Deed d, bool seen)
    {
        if (Rules == null) return; int before = Stars; Points = MathF.Min(Points + d.Points, Rules.Stars[^1].Points * 1.1f); Stars = Rules.StarsFor(Points); if (d.Kind is Crime.Shooting or Crime.Killing or Crime.ShootPolice or Crime.Gunfire) m_Armed = 45f;
        if (Stars == 0) return; if (Stars > before) { Faded = 0f; Sfx.Play("Star", 0.7f); Rose?.Invoke(); }
        if (seen) Spot(); else if (State != Alert.Seen) { Last = d.At; Going = Vector3.Zero; Looks.Take(d.Looks); m_Drove = d.Looks.KnowsCar; Unseen = Rules.LostAfter; Radius = MathF.Min(Rules.FirstRadius + (Time.ElapsedTime - d.When) * Pace, Row!.Radius); Faded = 0f; State = Alert.Lost; }
        Radio.Crime(d, State == Alert.Seen, Stars > before);
    }
    private float Pace => m_Drove ? Rules!.GrowsCar : Rules!.GrowsFoot;
    /// <summary>At least so many stars, for places where nobody may be and for tests.</summary>
    public void Set(int stars, bool seen = true) { if (Rules == null) return; if (stars <= 0) { Clear(); return; } int before = Stars; Points = MathF.Max(Rules.Stars[Math.Min(stars, Rules.Stars.Count) - 1].Points, stars < Stars ? 0f : Points); Stars = Rules.StarsFor(Points); Faded = 0f; if (seen) Spot(); if (Stars > before) { Sfx.Play("Star", 0.7f); Rose?.Invoke(); } }

    /// <summary>Somebody has them in view and is sure.</summary>
    public void Spot()
    {
        if (Player.Current is not { } p || Rules == null) return; bool again = State != Alert.Seen;
        if (Stars == 0) { Points = Rules.Stars[0].Points; Stars = 1; Sfx.Play("Star", 0.7f); Rose?.Invoke(); }          // recognised in a hot place
        State = Alert.Seen; Unseen = 0f; Faded = 0f; Last = p.Position; Going = p.Car?.Velocity ?? (p.Person?.Velocity ?? Vector3.Zero); Looks.Look(p); m_Drove = p.Car != null; if (again) Found?.Invoke();
    }

    public override void OnUpdate()
    {
        if (Rules == null) return; float dt = Time.DeltaTime; Crimes.Step(dt); m_Armed -= dt; for (int i = Hots.Count - 1; i >= 0; i--) if ((Hots[i].Left -= dt) <= 0f) Hots.RemoveAt(i);
        if (Stars == 0) { Points = MathF.Max(0f, Points - dt * 0.35f); if (Hots.Count == 0) Looks.Forget(); return; }
        Unseen += dt; if (State == Alert.Seen) { if (Unseen < Rules.LostAfter) return; State = Alert.Lost; Radius = Rules.FirstRadius; Faded = 0f; Radio.Lost(); Hidden?.Invoke(); }
        Radius = MathF.Min(Radius + Pace * dt, Row!.Radius); Faded += dt / (Player.Current is { } p && Inside(p.Position) ? Row.Fades : Row.FadesOutside); if (Faded < 1f) return;
        Faded = 0f; if (Stars > 1) { Points = Rules.Stars[Stars - 2].Points; Stars--; Sfx.Play("StarGone", 0.5f); return; }
        Hots.Add(new Hot { At = Last, Radius = Rules.HotRadius, Left = Rules.HotSeconds }); Stars = 0; Points = 0f; State = Alert.Calm; Sfx.Play("Clear", 0.6f); Radio.Over(); Over?.Invoke();
    }
    /// <summary>They have lost the player at this moment.</summary>
    public void Lose() { if (State == Alert.Seen) Unseen = MathF.Max(Unseen, Rules?.LostAfter ?? 0f); }
    /// <summary>Everything is forgotten: after an arrest, a knock-out, a night or in a loaded game.</summary>
    public void Clear() { bool was = Stars > 0; Stars = 0; Points = 0f; State = Alert.Calm; Faded = Unseen = m_Armed = 0f; Hots.Clear(); Looks.Forget(); if (was) Over?.Invoke(); }
}

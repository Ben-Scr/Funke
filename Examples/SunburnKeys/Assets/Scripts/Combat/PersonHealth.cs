using System;
using System.Collections.Generic;
using Funke;

/// <summary>How much a person can take. Everything that hurts somebody calls Take; whoever wants to react listens to Hit and Died.</summary>
public class PersonHealth : EntityScript
{
    public Walker? Walker;
    public PersonLook? Look;
    public PersonFall? Fall;
    public float Max = 100f;
    [ToolTip("How much of a bullet arrives. The player can stand more than the others.")] public float Bullets = 1f;
    [ToolTip("Comes back by itself: points a second, after this many quiet seconds.")] public float Recovery = 0f, QuietSeconds = 9f;
    [ToolTip("Never above this share of the full health.")] [ClampValue(0f, 1f)] public float RecoverTo = 0.5f;

    public float Now { get; private set; } = 100f;
    public float Share => Now / Max;
    public bool Dead => Now <= 0f;
    /// <summary>What is left of an armour vest, 0 to 100. It takes most of a bullet or a blow until it is worn out.</summary>
    public float Vest { get; set; }
    private const float k_VestTakes = 0.75f;
    /// <summary>The mod menu: nothing takes health away.</summary>
    public bool Safe { get; set; }
    public event Action<PersonHealth, Hurt>? Hit, Died;
    /// <summary>The body of another player: a hit is only told to them, and their health is what they say.</summary>
    public Action<Hurt>? Elsewhere { get; set; }
    public void Mirror(float share) => Now = share * Max;
    /// <summary>Everybody who is loaded, also those who wait to be shown.</summary>
    public static readonly List<PersonHealth> All = new();
    [ResetOnPlay] private static void Forget() => All.Clear();
    public Vector3 Position => Transform3D?.Position ?? Vector3.Zero;
    private float m_Quiet;

    public override void OnAwake() { All.Add(this); Now = Max; }
    public override void OnDestroy() => All.Remove(this);
    public override void OnUpdate() { m_Quiet += Time.DeltaTime; if (!Dead && Recovery > 0f && m_Quiet > QuietSeconds && Share < RecoverTo) Now = MathF.Min(Max * RecoverTo, Now + Recovery * Time.DeltaTime); }
    public void Heal(float points) { if (!Dead) Now = MathF.Min(Max, Now + points); }
    public void Set(float now) => Now = Mathf.Clamp(now, 1f, Max);
    public void Fill(float max = 0f) { if (max > 0f) Max = max; Now = Max; }

    public void Take(Hurt h)
    {
        if (Dead || h.Amount <= 0f) return; if (Elsewhere is { } tell) { if (h.How is Blow.Bullet or Blow.Blade) Effects.Wound(h.At, h.Way); else if (h.How is Blow.Fist or Blow.Club) Effects.Play("Puff", h.At, h.Way, 4); tell(h); return; }
        if (h.How == Blow.Bullet) h = h with { Amount = h.Amount * Bullets };
        m_Quiet = 0f; float worn = h.How is Blow.Car or Blow.Fire ? 0f : MathF.Min(Vest, h.Amount * k_VestTakes); if (!Safe) { Vest -= worn; Now = MathF.Max(0f, Now - (h.Amount - worn)); }
        if (h.How is Blow.Bullet or Blow.Blade) Effects.Wound(h.At, h.Way); else if (h.How is Blow.Fist or Blow.Club) Effects.Play("Puff", h.At, h.Way, 4);
        if (Entity.IsEnabled)
        {
            if (Dead) { Fall?.Lie(h.Way * (h.How is Blow.Blast ? 8f : 2.5f)); Sfx.Play("Ouch", 0.6f, Position); Effects.Bleed(Position); }
            else if (h.How == Blow.Blast) Fall?.Push(h.Way * 7f);
            else if (h.How is not (Blow.Car or Blow.Fire)) { if (Fall is not { IsDown: true }) Look?.Strike("Flinch"); if (Dice.Roll() < 0.4f) Sfx.Play("Ouch", 0.35f, Position); }
        }
        Hit?.Invoke(this, h); if (Dead) Died?.Invoke(this, h);
    }
}

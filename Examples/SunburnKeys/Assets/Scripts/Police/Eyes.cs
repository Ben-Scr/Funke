using System;
using Funke;

/// <summary>What one officer, one patrol car or the helicopter can see. Being sure takes a moment, and longer for somebody who does not look like what was reported.</summary>
public sealed class Eyes
{
    /// <summary>0 has no idea, 1 is sure that this is the one they look for.</summary>
    public float Notice { get; private set; }
    /// <summary>The player is in their view right now, whether they recognise them or not.</summary>
    public bool Views { get; private set; }
    public bool Sees => Views && Notice >= 1f;
    private float m_Look = Dice.Roll() * 0.15f;
    private bool m_Free;

    /// <summary>all: they look around, not only ahead. above: from the air, where only roofs are in the way.</summary>
    public void Step(float dt, Vector3 at, Vector3 facing, float range, bool all = false, bool above = false)
    {
        if (Wanted.Current is not { Rules: { } rules } w || Player.Current is not { Health.Dead: false } p || !w.Wants(p.Position)) { Notice = MathF.Max(0f, Notice - dt); Views = false; return; }
        bool known = w.State == Alert.Seen, fits = known || w.Looks.Fits(p); Vector3 to = p.Position - at; to.Y = 0f; float far = to.Length(), reach = fits ? range : MathF.Min(range, above ? rules.Stranger * 1.6f : rules.Stranger);
        bool may = far < reach && (all || far < 3.5f || Vector3.Dot(to / MathF.Max(far, 0.1f), facing) > MathF.Cos(rules.Angle * Mathf.Deg2Rad)); if ((m_Look -= dt) <= 0f) { m_Look = 0.13f; m_Free = may && (above ? Room.Current == null : !Steer.Blocked(at, p.Position)); }
        Views = may && m_Free; if (!Views) { Notice = MathF.Max(0f, Notice - dt * 0.6f); return; }
        Notice = MathF.Min(1f, Notice + dt / Mathf.Lerp(rules.NoticeNear, rules.NoticeFar, far / reach) * (known ? 4f : fits ? 1f : 0.6f) * (w.IsHot(p.Position) ? 1.6f : 1f)); if (Notice >= 1f) w.Spot();
    }
    public void Close() { Notice = 0f; Views = false; }
}

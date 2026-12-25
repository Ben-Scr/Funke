using Funke;

/// <summary>How somebody answers to what is done to them, after their temper.</summary>
public static class CitizenMood
{
    public static void Answer(Citizen c, Reply r, Vector3 at)
    {
        c.Danger = at; if (c.Body == null || c.Doing is Doing.Dead or Doing.Inside) return;
        // On the ground first: the answer comes when they are up again.
        if (c.Fall is { IsDown: true }) { c.Grudge = r; return; }
        switch (r)
        {
            case Reply.Fight: CitizenFight.Begin(c); break;
            case Reply.Shout: c.Free(); c.Doing = Doing.Shout; c.Left = 3f; c.Picture?.Act("Shout"); Speech.Say(c.Body.Entity, c.Extra ? "COME BACK HERE!" : CitizenFear.One(c.Temper.Angry), 2.4f); Sfx.Play("Shout", 0.55f, c.Position); break;
            default: CitizenFear.Run(c, at, 6f); break;
        }
    }
    /// <summary>Somebody hurt them.</summary>
    public static void Hit(Citizen c, Hurt h)
    {
        if (c.Officer is { } o) { OfficerDuty.Hit(c, o, h); return; }
        if (h.How == Blow.Car) { c.Grudge = h.ByPlayer ? c.Temper.Bumped : Reply.Flee; c.Danger = h.At - h.Way * 4f; return; }
        Reply r = h.ByPlayer ? c.Temper.Attacked : Reply.Flee;
        if (r == Reply.Fight && c.Health!.Share < 0.3f && c.Nerve < 0.85f) { r = Reply.Flee; Speech.Say(c.Body?.Entity, "OKAY, OKAY!"); }
        if (c.Doing == Doing.Fight && r == Reply.Fight) { c.Hand = 0.45f; return; }
        Answer(c, r, h.At - h.Way * 3f);
    }
    public static void Die(Citizen c) { c.Officer?.Die(); CashDrops.Current?.From(c, c.Position + c.Facing); c.Free(); c.Doing = Doing.Dead; c.Left = 45f; if (c.Arms is { Now: { } w } arms) { Armoury.Current?.Drop(w, c.Position + c.Facing * 0.8f, w.Magazine); arms.Empty(); } if (c.Owns is { State: CarState.Upset } car) Traffic.Current?.Leave(car); }
}

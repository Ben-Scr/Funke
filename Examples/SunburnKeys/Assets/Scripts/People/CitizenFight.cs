using System;
using Funke;

/// <summary>Somebody goes for the player: runs after them, hits them, pulls them out of a car that stands, and gives up after a while.</summary>
public static class CitizenFight
{
    private static readonly string[] s_Over = { "YEAH, RUN!", "I'LL FIND YOU!", "NEXT TIME!", "COWARD!" }, s_Out = { "GET OUT OF THERE!", "OUT!", "COME OUT!" };

    private const int k_AtOnce = 3;

    public static void Begin(Citizen c)
    {
        if (c.Body == null || Player.Current?.Health is not { Dead: false }) { CitizenFear.Run(c, c.Danger, 5f); return; }
        c.Free(); c.Doing = Doing.Fight; c.Left = c.Temper.FightSeconds; c.Hand = 0.3f; c.Pulls = 0; c.Picture?.Done(); if (c.Picture != null) c.Picture.Panics = false;
        if (c.Arms is { } arms) { arms.Strength = c.Temper.Strength; if (arms.Now != null) arms.Take(arms.Now); arms.Raise(true); }
        Speech.Say(c.Body.Entity, CitizenFear.Angry(c.Temper, c.Owns != null), 2.2f); Sfx.Play("Shout", 0.55f, c.Position);
    }
    public static void End(Citizen c, bool words)
    {
        c.Arms?.Raise(false); if (c.Body != null) c.Body.Eyes = null; if (words) { Speech.Say(c.Body?.Entity, CitizenFear.One(s_Over), 2f); }
        c.Doing = Doing.Stay; c.Left = 0.8f; c.Next = e => { if (e.Owns is { State: CarState.Upset, Shown: true } car && CarEyes.Flat(car.Position, e.Position) < 45f) Drivers.Return(car); else { e.Owns = null; TownPeople.Current!.Errand(e); } };
    }

    public static void Step(Citizen c, float dt)
    {
        if (c.Body is not { } body || c.Arms is not { } arms || Player.Current is not { Health: { } foe } p) { c.Doing = Doing.Stay; c.Left = 1f; c.Next = TownPeople.Current!.Errand; return; }
        c.Left -= dt; c.Hand -= dt; Vector3 to = p.Position - c.Position; to.Y = 0f; float far = to.Length(); Vector3 way = to / MathF.Max(far, 0.05f); if (foe.Dead || c.Left <= 0f || far > 48f) { End(c, !foe.Dead && far < 40f); return; }
        body.Running = true; float pace = c.Temper.RunSpeed / body.RunSpeed; body.Eyes = null;
        if (p.Car is { } car) { AtCar(c, body, arms, p, car, way, pace); return; }
        if (arms.Now is { Kind: WeaponKind.Gun }) { Shoot(c, body, arms, foe, way, far, pace); return; }
        int before = Others(c, far, out Vector3 apart);
        // Three at a time are enough. The rest stands around them and waits for a gap.
        if (before >= k_AtOnce && far < 3.4f) { body.Running = false; body.Eyes = way; body.Wish = apart + (far < 2.5f ? way * -0.6f : Vector3.Zero); c.Hand = MathF.Max(c.Hand, 0.3f); return; }
        if (far > 1.05f || foe.Fall is { IsDown: true } && far > 1.9f) { body.Wish = Steer.Around(c.Position, way, body.Entity, far, ref c.Side) * pace + apart; if (far > 1.7f) return; }
        else body.Wish = apart;
        body.Eyes = way; if (c.Hand > 0f || foe.Fall is { IsDown: true }) return;
        if (arms.Attack(p.Position + new Vector3(0f, 1.2f, 0f))) c.Hand = 0.55f + 0.7f * Dice.Roll();
    }
    /// <summary>How many of the others who fight are closer to the player, and the way that keeps some room between them.</summary>
    private static int Others(Citizen c, float far, out Vector3 apart)
    {
        apart = Vector3.Zero; int closer = 0; Vector3 at = c.Position, foe = Player.Current!.Position;
        foreach (Citizen o in TownPeople.Current!.All)
        {
            if (o == c || o.Doing != Doing.Fight || o.Body == null) continue;
            float theirs = CarEyes.Flat(o.Position, foe); if (theirs < far - 0.02f) closer++;
            Vector3 off = at - o.Position; off.Y = 0f; float d = off.Length(); if (d < 1.2f) apart += (d < 0.05f ? new Vector3(MathF.Cos(far * 40f), 0f, MathF.Sin(far * 40f)) : off / d) * (1.2f - d);
        }
        return closer;
    }
    /// <summary>The player sits in a car: bang on it, and get them out once it stands.</summary>
    private static void AtCar(Citizen c, Walker body, Arms arms, Player p, CarBody car, Vector3 way, float pace)
    {
        float far = car.Distance(c.Position); if (!car.Level(c.Position)) { body.Wish = Vector3.Zero; return; } if (far > 0.75f) { body.Wish = Steer.Around(c.Position, way, body.Entity, far, ref c.Side) * pace; return; }
        body.Wish = Vector3.Zero; body.Eyes = way; if (c.Hand > 0f) return;
        c.Hand = 0.75f; arms.Attack(car.Position); if (car.Velocity.Length() > 2.5f) return;
        if (++c.Pulls == 1) Speech.Say(body.Entity, CitizenFear.One(s_Out)); else if (c.Pulls > 2) { c.Pulls = 0; c.Hand = 1f; p.DragOut(c.Position); }
    }
    private static void Shoot(Citizen c, Walker body, Arms arms, PersonHealth foe, Vector3 way, float far, float pace)
    {
        bool sees = !Steer.Blocked(c.Position, foe.Position); if (far > 13f || !sees) { body.Wish = Steer.Around(c.Position, way, body.Entity, far, ref c.Side) * pace; return; }
        body.Eyes = way; body.Running = false; body.Wish = far < 4.5f ? way * -0.7f : Vector3.Zero; if (c.Hand > 0f) return;
        if (arms.Attack(foe.Position + new Vector3(0f, 1.1f, 0f), 7f)) c.Hand = 0.5f + 0.7f * Dice.Roll();
    }
}

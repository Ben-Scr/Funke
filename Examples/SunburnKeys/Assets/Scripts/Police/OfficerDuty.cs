using System;
using Funke;

/// <summary>What an officer does on foot: run after the player, put handcuffs on them, shoot when it is allowed, search the places around, and go back to the car.</summary>
public static class OfficerDuty
{
    private static readonly string[] s_Car = { "GET OUT OF THE CAR!", "OUT OF THE CAR, NOW!" }, s_Staff = { "HEY! STAFF ONLY!", "YOU CAN'T BE HERE!" };

    /// <summary>They stand at the front desk or behind a road block and keep their eyes open.</summary>
    public static void Mind(Citizen c, Officer o, float dt)
    {
        if (Wanted.Current is not { Rules: { } rules } w || c.Body == null) return; o.Eyes.Step(dt, c.Position, c.Facing, rules.FootSees);
        if (w.State == Alert.Seen && CarEyes.Flat(c.Position, w.Last) < 40f) { c.Free(); c.Doing = Doing.Duty; c.Picture?.Done(); }
    }

    public static void Step(Citizen c, Officer o, float dt)
    {
        if (c.Body is not { } body || c.Arms is not { } arms || Player.Current is not { } p || Wanted.Current is not { Rules: { } rules } w) return;
        c.Hand -= dt; o.Shouts -= dt; body.Eyes = null; bool seen = w.State == Alert.Seen; o.Eyes.Step(dt, c.Position, c.Facing, rules.FootSees, seen && CarEyes.Flat(c.Position, w.Last) < 14f);
        if (w.Row is not { } row || p.Health is { Dead: true }) { Relax(c, o, body, arms, dt); return; }
        if (o.Returns && o.Car is { Shown: true } car) { ToCar(c, o, body, arms, car); return; }
        if (!seen) { Search(c, o, body, arms, w, dt); return; }
        // What one of them sees, all of them know: that is what the radio is for.
        Vector3 goal = o.Eyes.Views ? p.Position : w.Last, to = goal - c.Position; to.Y = 0f; float far = to.Length(), pace = c.Temper.RunSpeed / body.RunSpeed; Vector3 way = to / MathF.Max(far, 0.05f); o.Goal = null; o.Places = 0;
        bool shoots = row.Fire == FireRule.Always || row.Fire == FireRule.WhenShotAt && w.Armed, up = far < 16f && o.Eyes.Views && (shoots || w.Stars > 1); if (arms.Raised != up) arms.Raise(up);
        if (o.Shouts <= 0f && far < 18f && o.Eyes.Views) { o.Shouts = 4f + 3f * Dice.Roll(); Speech.Say(body.Entity, p.Car != null ? CitizenFear.One(s_Car) : CitizenFear.One(o.Unit.Stop), 1.9f); Sfx.Play("Shout", 0.45f, c.Position); }
        if (shoots && o.Eyes.Views && far < o.Unit.Range + 3f && Shoot(c, o, body, arms, p, way, far, pace)) return;
        if (o.Post is { } post && o.Car is { Job: Job.Block } && far > 13f) { Hold(c, body, post, way, pace); return; }
        if (p.Car is { } driven) { AtCar(c, o, body, p, driven, way, far, pace); return; }
        Catch(c, o, body, p, goal, way, far, pace, row);
    }

    /// <summary>After somebody on foot: close enough, they grab them; a runner gets tackled now and then.</summary>
    private static void Catch(Citizen c, Officer o, Walker body, Player p, Vector3 goal, Vector3 way, float far, float pace, StarRow row)
    {
        PoliceData rules = Wanted.Current!.Rules!; Vector3 apart = Apart(c, far); bool down = p.Fall is { IsDown: true }; float speed = p.Person?.Speed ?? 0f;
        if (o.Eyes.Views && far < rules.CuffReach && (row.Arrests || down || p.Arms is { Now: null }))
        {
            body.Eyes = way; body.Running = false; body.Wish = far > 1.1f ? way + apart : apart; if (down || speed < 2.4f) { Handcuffs.Current?.Hold(c); return; }
            if (c.Hand <= 0f && far < 1.5f) { c.Hand = 2.2f; c.Picture?.Strike("PunchR"); if (Dice.Chance(0.55f)) { p.Fall?.Push(way * 3.4f, 1.5f); Sfx.Play("Thud", 0.7f, c.Position); CameraFollow.Current?.Bump(0.5f); } else Sfx.Play("Swing", 0.5f, c.Position); }
            return;
        }
        body.Running = far > 2.6f; Vector3 to = o.Eyes.Views ? goal : PlayerTrail.Current?.Toward(c.Position, goal) ?? goal, line = to - c.Position; line.Y = 0f; if (o.Eyes.Views && far < 9f) body.Eyes = way;
        body.Wish = Steer.Around(c.Position, line, body.Entity, MathF.Max(line.Length(), 0.5f), ref c.Side) * pace + apart;
    }
    /// <summary>The player sits in a car: to the door, and out with them once it stands.</summary>
    private static void AtCar(Citizen c, Officer o, Walker body, Player p, CarBody car, Vector3 way, float far, float pace)
    {
        float near = car.Distance(c.Position); bool slow = car.Velocity.Length() < 3f; body.Eyes = way; if (!car.Level(c.Position)) { body.Wish = Vector3.Zero; return; } if (!slow || near > 14f) { body.Wish = car.Velocity.Length() > 5f && near < 4f ? TownCar.Right(car.Forward) * (Vector3.Dot(way, TownCar.Right(car.Forward)) > 0f ? -1f : 1f) : Vector3.Zero; return; }
        body.Running = near > 2f; if (near > 0.8f) { body.Wish = Steer.Around(c.Position, way, body.Entity, far, ref c.Side) * pace; return; }
        body.Wish = Vector3.Zero; if (c.Hand > 0f) return; c.Hand = 0.6f; if (++c.Pulls < 3) { Sfx.Play("Metal", 0.4f, c.Position); return; }
        c.Pulls = 0; c.Hand = 1f; p.DragOut(c.Position);
    }
    private static bool Shoot(Citizen c, Officer o, Walker body, Arms arms, Player p, Vector3 way, float far, float pace)
    {
        if (arms.Now is not { Kind: WeaponKind.Gun }) return false; if (far > o.Unit.Range) { body.Running = true; body.Wish = Steer.Around(c.Position, way, body.Entity, far, ref c.Side) * pace; return true; }
        body.Eyes = way; body.Running = false; body.Wish = far < 4.5f ? way * -0.6f : Apart(c, far) * 0.6f; if (!arms.Raised) arms.Raise(true); if (c.Hand > 0f) return true; if (InTheWay(c, p.Position)) { body.Wish = TownCar.Right(way) * (c.Id % 2 == 0 ? 0.8f : -0.8f); return true; }
        if (!arms.Attack(p.Position + new Vector3(0f, p.Car != null ? 0.95f : 1.1f, 0f), o.Unit.Unsteady)) return true;
        c.Pulls++; if (c.Pulls >= o.Unit.Burst) { c.Pulls = 0; c.Hand = o.Unit.Pause * (0.7f + 0.6f * Dice.Roll()); } return true;
    }
    /// <summary>One of their own stands in the line of fire.</summary>
    private static bool InTheWay(Citizen c, Vector3 to)
    {
        Vector3 d = to - c.Position; d.Y = 0f; float far = d.Length(); d /= MathF.Max(far, 0.1f);
        foreach (Citizen o in TownPeople.Current!.All) if (o != c && o.Officer != null && o.Body != null && o.Position - c.Position is var v && Vector3.Dot(v, d) is > 0.3f and var ahead && ahead < far && (v - d * ahead) is var off && off.X * off.X + off.Z * off.Z < 0.45f) return true;
        return false;
    }
    private static Vector3 Apart(Citizen c, float far)
    {
        Vector3 apart = Vector3.Zero; foreach (Citizen o in TownPeople.Current!.All) { if (o == c || o.Officer == null || o.Body == null) continue; Vector3 off = c.Position - o.Position; off.Y = 0f; float d = off.Length(); if (d < 1.3f) apart += (d < 0.05f ? new Vector3(MathF.Cos(c.Id), 0f, MathF.Sin(c.Id)) : off / d) * (1.3f - d); }
        return apart;
    }
    private static void Hold(Citizen c, Walker body, Vector3 post, Vector3 look, float pace) { Vector3 d = post - c.Position; d.Y = 0f; float far = d.Length(); body.Running = far > 4f; body.Wish = far > 0.5f ? Steer.Around(c.Position, d, body.Entity, far, ref c.Side) * pace : Vector3.Zero; if (far < 2f) body.Eyes = look; }

    /// <summary>Nobody sees the player: first to where they were last, then from place to place, looking around at each.</summary>
    private static void Search(Citizen c, Officer o, Walker body, Arms arms, Wanted w, float dt)
    {
        if (arms.Raised) arms.Raise(false);
        if (o.Post is { } post && (o.Car == null || o.Car.Job == Job.Block)) { Hold(c, body, post, w.Last - c.Position, 0.6f); if (o.Car == null && CarEyes.Flat(c.Position, post) < 0.7f) { c.Stay(float.MaxValue, "", TownPeople.Current!.Errand); } return; }
        if ((o.Wait -= dt) > 0f && o.Goal == null) { body.Wish = Vector3.Zero; float a = MathF.Atan2(c.Facing.Z, c.Facing.X) + dt * (c.Id % 2 == 0 ? 1.5f : -1.5f); body.Facing = new Vector3(MathF.Cos(a), 0f, MathF.Sin(a)); return; }
        if (o.Goal is { } goal)
        {
            Vector3 to = goal - c.Position; to.Y = 0f; if (to.Length() < 1.4f || o.Wait <= 0f) { o.Goal = null; o.Wait = 1.6f + 1.4f * Dice.Roll(); if (Dice.Chance(0.25f)) Speech.Say(body.Entity, CitizenFear.One(o.Unit.Search), 1.8f); return; }
            body.Running = to.Length() > 12f; body.Wish = Steer.Around(c.Position, to, body.Entity, to.Length(), ref c.Side) * (body.Running ? c.Temper.RunSpeed / body.RunSpeed : 0.85f); return;
        }
        if (++o.Places > 3 && o.Car is { Shown: true }) { o.Returns = true; return; }
        Vector3 around = o.Places == 1 && CarEyes.Flat(c.Position, w.Last) < 30f ? w.Last : c.Position; o.Goal = Place(around, c.Position); o.Wait = 7f;
    }
    /// <summary>A place to look at: some corner of the footpaths around here.</summary>
    private static Vector3 Place(Vector3 around, Vector3 from)
    {
        if (PathMap.Current is not { Nodes.Length: > 0 } map) return around; Vector3 best = around; float good = float.MinValue;
        for (int k = 0; k < 260; k++) { Vector3 n = map.Nodes[(int)(Dice.Roll() * (map.Nodes.Length - 1))]; float d = CarEyes.Flat(n, around); if (d > 26f || CarEyes.Flat(n, from) < 4f) continue; float g = Dice.Roll() * 10f - d * 0.2f; if (g > good) { good = g; best = n; } }
        return best;
    }
    private static void ToCar(Citizen c, Officer o, Walker body, Arms arms, PoliceCar car)
    {
        if (arms.Raised) arms.Raise(false); Vector3 door = car.Body.Door(c.Id % 2 == 0 ? -1 : 1), to = door - c.Position; to.Y = 0f; float far = to.Length(); if (far < 1.2f || car.Body.Distance(c.Position) < 0.7f) { Sfx.Play("DoorShut", 0.4f, c.Position); o.GetIn(); return; }
        body.Running = far > 5f || Wanted.Current!.Stars > 0; body.Wish = Steer.Around(c.Position, to, body.Entity, far, ref c.Side) * 0.95f;
    }
    /// <summary>It is over: back to the car, to the post, or home on foot.</summary>
    private static void Relax(Citizen c, Officer o, Walker body, Arms arms, float dt)
    {
        if (arms.Raised) arms.Raise(false); if (o.Car is { Shown: true } car) { o.Returns = true; ToCar(c, o, body, arms, car); return; }
        if (o.Post is { } post && CarEyes.Flat(post, c.Position) is var d && d < 60f) { Hold(c, body, post, c.Facing, 0.5f); if (d < 0.7f) c.Stay(float.MaxValue, "", TownPeople.Current!.Errand); return; }
        body.Wish = Vector3.Zero; TownPeople.Current!.Errand(c);
    }
    /// <summary>Somebody hurt them. Being knocked over by a car or a fist only costs them time.</summary>
    public static void Hit(Citizen c, Officer o, Hurt h) { if (h.ByPlayer && c.Doing is Doing.Stay or Doing.Walk && c.Fall is not { IsDown: true }) { c.Free(); c.Doing = Doing.Duty; } if (h.ByPlayer) Speech.Say(c.Body?.Entity, CitizenFear.One(o.Car == null && o.Post != null ? s_Staff : o.Unit.Stop), 1.8f); }
}

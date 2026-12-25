using System;
using System.Collections.Generic;
using Funke;

/// <summary>From the third star on: boats that come when the player is on the water. They follow, shoot when it is allowed, and pull a swimmer out.</summary>
public class PoliceBoats : EntityScript
{
    [ToolTip("The prefab, and how many are kept ready.")] public Entity? Boat;
    public int Ready = 2;
    public WeaponData? Gun;
    [ToolTip("Metres from the player at which one appears, outside of the picture.")] public float From = 70f, To = 108f;
    [ToolTip("Seconds between two boats, and how long they stay after the player left the water.")] public float Every = 7f, Stays = 14f;
    [ToolTip("Metres from which they shoot, seconds of shooting and of waiting, and by how many degrees they miss.")] public float Range = 26f, Burst = 0.6f, Pause = 1.9f, Unsteady = 6f;
    public static PoliceBoats? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;

    public sealed class Unit { public Unit(CarBody body) => Body = body; public readonly CarBody Body; public readonly Pilot Pilot = new(); public readonly Eyes Eyes = new(); public bool Here { get; set; } public float Shot { get; set; } public float Time { get; set; } public float Pull { get; set; } }
    public readonly List<Unit> Units = new();
    /// <summary>For tests and the map: how many are out.</summary>
    public int Out { get { int n = 0; foreach (Unit u in Units) if (u.Here) n++; return n; } }
    private float m_Wait, m_Wet;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public bool Is(CarBody car) { foreach (Unit u in Units) if (u.Here && u.Body == car) return true; return false; }

    public override void OnUpdate()
    {
        if (Boat == null || TownLoader.Current is not { Ready: true } || Wanted.Current is not { Rules: { } rules } w || Player.Current is not { } p || CameraFollow.Current is not { } view) return;
        if (Units.Count < Ready) { if (Entity.Instantiate3D(Boat, new Vector3(-40f, -60f - Units.Count * 6f, 0f)).GetComponent<CarBody>() is { } made) { Unit u = new(made); if (made.Damage is { } damage) damage.Shot += h => { if (h.ByPlayer && u.Here) Crimes.Happen(Crime.ShootPolice, u.Body.Position, u); }; made.Entity.IsEnabled = false; Units.Add(u); } return; }
        float dt = Time.DeltaTime; if (dt <= 0f) return; bool wet = Sea.At(p.Position) && p.Position.Y < 2f; m_Wet = wet ? Stays : m_Wet - dt; int want = m_Wet > 0f && p.Health is not { Dead: true } ? w.Row?.Boats ?? 0 : 0;
        if ((m_Wait -= dt) <= 0f && wet && Out < want && w.State == Alert.Seen) { m_Wait = 1f; foreach (Unit u in Units) if (!u.Here) { if (Send(u, p.Position, view)) { m_Wait = Every; if (Out == 1) Radio.Help("POLICE BOATS"); } break; } }
        foreach (Unit u in Units) if (u.Here) Step(u, w, rules, p, view, want > 0, dt);
    }
    /// <summary>Somewhere on open water outside of the picture, better with a free way to the player.</summary>
    private bool Send(Unit u, Vector3 to, CameraFollow view)
    {
        Vector3 best = default; float good = float.MaxValue; for (int k = 0; k < 70; k++)
        {
            float a = Dice.Roll() * MathF.Tau, r = Mathf.Lerp(From, To, Dice.Roll()) * CameraFollow.Wide; Vector3 at = view.At + new Vector3(MathF.Cos(a) * r, 0f, MathF.Sin(a) * r); if (Sea.Back(at).Length() > 0f || TownLoader.Current?.Covers(at) != true || !Clear(at)) continue;
            Vector3 d = to - at; d.Y = 0f; float far = d.Length(), cost = r * 0.3f + (far - Pilot.Open(at, d / far, far)) * 1.5f; if (cost < good) { good = cost; best = at; }
        }
        if (good == float.MaxValue) return false; Vector3 f = to - best; CarBody b = u.Body; b.Entity.IsEnabled = true; b.Damage?.Repair(); b.Place(new Vector3(best.X, Sea.Level, best.Z), MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg, 8f); b.Driven = b.Siren = true; u.Here = true; u.Time = 0f; return true;
    }
    private static bool Clear(Vector3 at) { for (int i = 0; i < 8; i++) if (!Sea.At(at + new Vector3(MathF.Cos(i * 0.785f), 0f, MathF.Sin(i * 0.785f)) * 7f)) return false; foreach (CarBody c in CarBody.All) if (c.Entity.IsEnabled && CarEyes.Flat(c.Position, at) < 12f) return false; return true; }

    private void Step(Unit u, Wanted w, PoliceData rules, Player p, CameraFollow view, bool wanted, float dt)
    {
        CarBody b = u.Body; float seen = CarEyes.Flat(b.Position, view.At), edge = From * CameraFollow.Wide; u.Time += dt; if (b.Damage is { Wrecked: true }) { b.Siren = b.Driven = false; u.Eyes.Close(); if (seen > edge || u.Time > 40f && seen > edge - 12f) { b.Entity.IsEnabled = false; b.Damage.Repair(); u.Here = false; m_Wait = Every * 2f; } return; }
        if (!wanted) { u.Eyes.Close(); b.Siren = false; Vector3 away = b.Position - view.At; away.Y = 0f; u.Pilot.Drive(b, b.Position + away.Normalized() * 40f, 9f, dt); if (seen > edge) { b.Driven = false; b.Entity.IsEnabled = false; u.Here = false; } return; }
        bool sure = w.State == Alert.Seen; u.Eyes.Step(dt, b.Position, b.Forward, rules.CarSees, true); Vector3 goal = sure ? p.Position + w.Going * 0.5f : w.Last + new Vector3(MathF.Cos(u.Time * 0.25f), 0f, MathF.Sin(u.Time * 0.25f)) * MathF.Min(30f, w.Radius * 0.5f); goal.Y = 0f;
        float far = CarEyes.Flat(b.Position, p.Position), his = p.Car?.Velocity.Length() ?? 0f, speed = !sure ? 8f : far > 22f ? 99f : p.Car == null ? MathF.Max(0f, (far - 2.6f) * 0.9f) : MathF.Max(his + (far - 8f) * 0.8f, far > 9f ? 4f : 0f); u.Pilot.Drive(b, goal, speed, dt); if (!sure) return;
        Catch(u, p, far, his, dt); if (w.Row is not { } row || Gun == null || !(row.Fire == FireRule.Always || row.Fire == FireRule.WhenShotAt && w.Armed) || !u.Eyes.Views || far > Range || p.Car == null && far < 7f || (u.Shot -= dt) > 0f || u.Time % (Burst + Pause) > Burst) return;
        u.Shot = Gun.Every; Vector3 from = b.Position + new Vector3(0f, 2f, 0f); Shots.Fire(from, (p.Position + new Vector3(0f, p.Car != null ? 0.9f : 0.5f, 0f) - from).Normalized(), 1.4f, Gun, null, b, Unsteady);
    }
    /// <summary>Beside a swimmer or a boat that has stopped: they reach over.</summary>
    private static void Catch(Unit u, Player p, float far, float his, float dt)
    {
        if (p.Car == null) { if (far < 4.6f && u.Body.Distance(p.Position) < 2.4f && p.Person is { Speed: < 4f }) Handcuffs.Current?.Hold(u.Body.Entity, u.Body.Position); return; }
        u.Pull = his < 2.5f && p.Car.Level(u.Body.Position) && far < 9f ? u.Pull + dt : 0f; if (u.Pull < 2.2f) return; u.Pull = 0f; p.DragOut(u.Body.Position);
    }
}

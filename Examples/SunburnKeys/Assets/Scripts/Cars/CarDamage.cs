using System;
using System.Collections.Generic;
using Funke;
using Funke.Physics;

/// <summary>What a car has been through: dents, broken glass, flat tyres, smoke, fire, and in the end an explosion and a burnt wreck.</summary>
public class CarDamage : EntityScript
{
    public CarBody? Car;
    public EffectData? Smoke, Soot, Flames;
    public AudioSource? Burning;
    [Header("How much it takes")]
    public float Health = 100f;
    [ToolTip("A crash below this change of speed does nothing, and what every m/s above it costs.")] public float From = 3f, PerSpeed = 2.4f;
    [ToolTip("Smoke and fire begin at these shares of the health.")] public float SmokeAt = 0.5f, FireAt = 0.12f;
    [ToolTip("Seconds from the fire to the explosion.")] public float Fuse = 5.5f;
    [ToolTip("How often a bullet near a wheel bursts the tyre.")] [ClampValue(0f, 1f)] public float TyreShare = 0.45f;

    public float Now { get; private set; }
    public bool Burns => m_Fuse > 0f;
    public bool Wrecked { get; private set; }
    /// <summary>Bits for Swatch.wgsl: 64 broken glass, 128 burnt.</summary>
    public int Bits { get; private set; }
    /// <summary>The dents for Swatch.wgsl: front, rear, left and right, five bits each.</summary>
    public float Dents { get { static float Five(float v) => MathF.Round(Mathf.Clamp01(v) * 31f); return Five(m_Dents.X) + Five(m_Dents.Y) * 32f + Five(m_Dents.Z) * 1024f + Five(m_Dents.W) * 32768f; } }
    public bool Flat(int wheel) => m_Flat[wheel];
    /// <summary>Somebody shot at it; it began to burn.</summary>
    public event Action<Hurt>? Shot;
    public event Action? BurningBegan;
    private readonly bool[] m_Flat = new bool[4];
    private Vector4 m_Dents;                                        // front, rear, left, right
    private float m_Fuse, m_Harm, m_Home, m_SmokeRate, m_FireRate, m_OwedSmoke, m_OwedFire;
    private Vector3 m_Place, m_Turn;
    private PersonHealth? m_By;

    public override void OnAwake() { Now = Health; if (Car != null) Car.Damage = this; if (Transform3D != null) { m_Place = Transform3D.Position; m_Turn = Transform3D.Rotation; } }
    public override void OnStart() { if (Car != null) Car.Hit += Crash; Show(); }
    public override void OnDestroy() { if (Car != null) Car.Hit -= Crash; }

    private void Crash(CarBody car, Collision3D hit, float power)
    {
        if (power < From || hit.Other.GetComponent<Rigidbody3D>() is { BodyType: BodyType.Dynamic, Mass: < 100f }) return;
        bool mine = Player.Current?.Car == car; Vector3 at = hit.ContactPoint; Dent(at, (power - From) * 0.055f); Effects.Play("Spark", at, hit.Normal, 4 + (int)MathF.Min(power, 14f)); if (power > 10f) Glass();
        if (car.Guided) return; Lose((power - From) * PerSpeed * (mine ? 0.6f : 1f), null); if (mine && power > 13f) Player.Current!.Health?.Take(new Hurt((power - 13f) * 2f, Blow.Car, at, Vector3.Up));
    }
    public void Take(Hurt h)
    {
        if (Wrecked || Car == null) return; if (Car.Guided) { Party.Hit(Car, h); return; }
        Vector3 to = h.At - Car.Position; Dent(h.At, h.How == Blow.Blast ? 0.7f : h.How == Blow.Club ? 0.1f : 0.03f);
        if (h.How is Blow.Bullet or Blow.Blast && Dice.Chance(0.35f) || h.How == Blow.Club && Dice.Chance(0.3f)) Glass();
        if (h.How == Blow.Bullet && Car.Data is { } d) { float along = Vector3.Dot(to, Car.Forward), side = Vector3.Dot(to, TownCar.Right(Car.Forward)); int w = (along > 0f ? 0 : 2) + (side > 0f ? 1 : 0); if (MathF.Abs(along - (along > 0f ? d.FrontAxle : d.RearAxle)) < 0.7f && Dice.Chance(TyreShare)) Burst(w); }
        Shot?.Invoke(h); Lose(h.Amount, h.By);
    }
    private void Lose(float amount, PersonHealth? by)
    {
        if (Wrecked || amount <= 0f || Mods.Safe && Player.Current?.Car == Car) return;
        m_By = by ?? m_By; Now = MathF.Max(0f, Now - amount); if (Now <= Health * FireAt && !Burns) Ignite(); Show();
    }
    public void Ignite(float fuse = 0f) { if (Wrecked || Burns || Car is { Guided: true }) return; Now = MathF.Min(Now, Health * FireAt); m_Fuse = fuse > 0f ? fuse : Fuse; Sfx.Play("Pop", 0.6f, Car!.Position); Alarm.Raise(Fright.Shot, Car.Position, 9f); Show(); BurningBegan?.Invoke(); }
    public void Burst(int wheel) { if (m_Flat[wheel] || Car is { Guided: true }) return; m_Flat[wheel] = true; Sfx.Play("Pop", 0.7f, Car!.Position); Effects.Play("Dust", Car.Position + Car.Forward * (wheel < 2 ? 1.4f : -1.4f), Vector3.Up, 6); Show(); }
    private void Glass() { if ((Bits & 64) != 0 || Car == null) return; Bits |= 64; Sfx.Play("Glass", 0.6f, Car.Position); Effects.Play("Glass", Car.Position + new Vector3(0f, 1.2f, 0f), Vector3.Up, 14); }
    private void Dent(Vector3 at, float depth)
    {
        if (Car == null) return; Vector3 to = at - Car.Position; float along = Vector3.Dot(to, Car.Forward) / 2.3f, side = Vector3.Dot(to, TownCar.Right(Car.Forward)) / 1.05f;
        if (MathF.Abs(along) > MathF.Abs(side)) { if (along > 0f) m_Dents.X = MathF.Min(1f, m_Dents.X + depth); else m_Dents.Y = MathF.Min(1f, m_Dents.Y + depth); } else if (side < 0f) m_Dents.Z = MathF.Min(1f, m_Dents.Z + depth); else m_Dents.W = MathF.Min(1f, m_Dents.W + depth);
       
    }

    /// <summary>It is under water and stays there until nobody sees the place any more.</summary>
    public void Drown() { if (Wrecked || Car is { Guided: true }) return; Wrecked = true; Now = 0f; m_Fuse = m_Home = 0f; if (Car != null && Traffic.Current?.Of(Car) is { } town) Traffic.Current.Leave(town); Show(); }
    /// <summary>The state that another player tells about their car. It explodes here when it did there.</summary>
    public void Mirror(float now, int bits, int dents, bool burns, bool wrecked)
    {
        if (wrecked && !Wrecked && now <= 0f) { if ((bits & 128) != 0) Explode(); else { Wrecked = true; Show(); } return; }
        if (!wrecked && Wrecked) Repair(); if (Wrecked) return; float d(int i) => (dents >> i * 5 & 31) / 31f; m_Dents = new Vector4(d(0), d(1), d(2), d(3)); Bits = bits; bool same = MathF.Abs(now - Now) < 0.5f && burns == Burns; Now = now; m_Fuse = burns ? 999f : 0f; if (!same) Show();
    }
    /// <summary>As new.</summary>
    public void Repair() { Now = Health; m_Fuse = 0f; Wrecked = false; Bits = 0; Array.Clear(m_Flat); m_Dents = default; m_By = null; Show(); }
    /// <summary>Passes the state on to the driving and to the effects.</summary>
    private void Show()
    {
        if (Car == null) return; float worn = 1f - Now / Health;
        Car.Pull = (m_Flat[1] ? 0.3f : 0f) - (m_Flat[0] ? 0.3f : 0f) + (m_Flat[3] ? 0.12f : 0f) - (m_Flat[2] ? 0.12f : 0f); int flat = 0; foreach (bool f in m_Flat) if (f) flat++;
        Car.Condition = Wrecked ? 0f : (1f - 0.12f * flat) * (worn > 0.6f ? 0.8f : 1f); m_FireRate = Burns || Wrecked && m_Home > 0f ? 40f : 0f;
        m_SmokeRate = Wrecked && m_Home <= 0f ? 0f : Now < Health * SmokeAt ? 4f + 12f * worn : 0f;
    }

    public override void OnUpdate()
    {
        if (Car == null) return; float dt = Time.DeltaTime; Sound(Burns || Wrecked && m_Home > 0f);
        if (m_SmokeRate > 0f) { Vector3 hood = Car.Position + Car.Forward * (Wrecked ? 0.2f : 1.45f) + new Vector3(0f, 0.95f, 0f); Puffs.Flow(Burns || Wrecked ? Soot : Smoke, ref m_OwedSmoke, m_SmokeRate, hood + new Vector3(0f, m_FireRate > 0f ? 0.7f : 0f, 0f), Vector3.Up, Car.Velocity * 0.4f); Puffs.Flow(Flames, ref m_OwedFire, m_FireRate, hood, Vector3.Up, Car.Velocity * 0.6f); }
        if (Wrecked) { if (m_Home > 0f && (m_Home -= dt) <= 0f) Show(); else if (m_Home <= 0f && !Car.Guided && Traffic.Current?.Of(Car) == null && CameraFollow.Current is { } view && CarEyes.Flat(Car.Position, view.At) > 130f) { Car.Place(m_Place, m_Turn.Y); Repair(); } return; }
        if (!Burns) return;
        if ((m_Harm -= dt) <= 0f) { m_Harm = 0.3f; foreach (PersonHealth h in PersonHealth.All) if (h.Entity.IsEnabled && Car.Distance(h.Position) < 0.9f) h.Take(new Hurt(3f, Blow.Fire, h.Position + Vector3.Up, Vector3.Up)); }
        if ((m_Fuse -= dt) <= 0f) Explode();
    }
    private void Sound(bool on) { if (Burning == null) return; float v = on ? 0.5f * GameSettings.Sound * Sfx.Near(Car!.Position) : 0f; if (v < 0.01f || Time.TimeScale == 0f) { if (Burning.IsPlaying) Burning.Stop(); return; } Burning.Volume = v; if (!Burning.IsPlaying) Burning.Play(); }

    public void Explode()
    {
        if (Wrecked || Car == null) return;
        m_Fuse = 0f; Now = 0f; Wrecked = true; Bits = 64 | 128; m_Home = 16f; m_Dents = new Vector4(0.8f, 0.8f, 0.5f, 0.6f); Array.Fill(m_Flat, true); Show();
        bool inside = Player.Current?.Car == Car; if (Traffic.Current?.Of(Car) is { } town) { if (town.State != CarState.Lost && town.Aboard) town.Driver?.Vanish(); Traffic.Current.Leave(town); }
        Vector3 at = Car.Position; if (inside) { Player.Current!.Leave(true); Player.Current.Health?.Take(new Hurt(200f, Blow.Blast, at, Vector3.Up, m_By)); }
        Car.Driven = false; if (Entity.GetComponent<Rigidbody3D>() is { } body) { body.LinearVelocity += new Vector3(0f, 6.5f, 0f); body.AngularVelocity += TownCar.Right(Car.Forward) * (Dice.Roll() * 3f - 1.5f) + Car.Forward * (Dice.Roll() * 4f - 2f); }
        Blast.At(at + new Vector3(0f, 0.6f, 0f), 7.5f, 120f, m_By, Car);
    }
}

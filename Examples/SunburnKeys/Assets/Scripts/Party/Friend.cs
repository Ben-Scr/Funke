using System;
using System.Collections.Generic;
using Funke;

/// <summary>Somebody else who plays along: their person and their car in this town, moved the way they tell. They decide themselves what a hit does to them.</summary>
public sealed class Friend
{
    private static readonly uint[] s_Colors = { 0xff8fc4ff, 0x7fe0ffff, 0xc8f06aff, 0xffd45eff, 0xc79bffff, 0xff9a6bff };
    private const float k_Shown = 95f;

    public readonly string Who; public readonly uint Color;
    public PartyState Now { get; private set; } = new();
    public string Name => Now.Name == "" ? "SOMEBODY" : Now.Name;
    public PersonHealth? Health { get; private set; }
    public CarBody? Car { get; private set; }
    public bool Drives => Now.Car is { Driven: true };
    public Vector3 Position => Drives && Car != null && Car.Entity.IsEnabled ? Car.Position : Drives ? Now.Car!.At : m_Person != null && m_Person.Entity.IsEnabled ? m_Person.Transform3D!.Position : Now.At;
    public Clothes Look => m_Outfit?.Now ?? default;
    /// <summary>When this player last hit them.</summary>
    public float Struck = -9f;

    private readonly Walker? m_Person; private readonly PersonLook? m_Look; private readonly Outfit? m_Outfit; private readonly Arms? m_Arms;
    private string m_Line = "", m_Clothes = ""; private int m_Seen = int.MinValue, m_Weapon = -1; private float m_Age; private bool m_Dead;

    public Friend(string who, int color, Entity person)
    {
        Who = who; Color = s_Colors[color % s_Colors.Length]; Entity e = Entity.Instantiate3D(person, new Vector3(0f, -50f, 0f));
        m_Person = e.GetComponent<Walker>(); m_Look = e.GetComponent<PersonLook>(); m_Outfit = e.GetComponent<Outfit>(); m_Arms = e.GetComponent<Arms>(); Health = e.GetComponent<PersonHealth>();
        if (m_Person != null) m_Person.Guided = true; if (m_Arms != null) m_Arms.Endless = true; if (Health != null) Health.Elsewhere = h => Party.Hit(this, h); e.IsEnabled = false;
    }
    public void Dispose() { LetGo(); if (m_Person != null) m_Person.Entity.Destroy(); Health = null; }

    /// <summary>What they told. The same line again changes nothing.</summary>
    public void Hear(string line, string clothes)
    {
        if (clothes != m_Clothes && m_Outfit != null && m_Person is { Entity.IsEnabled: true }) { m_Clothes = clothes; m_Outfit.Wear(PartyState.Dress(clothes, m_Outfit.Now, Party.Mesh)); }
        if (line == m_Line || PartyState.Read(line) is not { } s) return; m_Line = line; m_Age = 0f; Now = s;
        // Whatever happened before this player came is over.
        int last = m_Seen; foreach (PartyState.Event e in s.Events) { if (last != int.MinValue && e.Number > last) Happen(e); m_Seen = Math.Max(m_Seen, e.Number); } if (m_Seen == int.MinValue) m_Seen = 0;
        if (s.Dead && !m_Dead && Time.ElapsedTime - Struck < 4f) Screens.Current?.Say($"YOU KNOCKED OUT {Name}"); m_Dead = s.Dead; Take(s.Car);
    }

    private void Happen(PartyState.Event e)
    {
        if (Armoury.Current is not { } all) return;
        switch (e.Kind)
        {
            case 'K': m_Look?.Strike(PartyState.Clean(e.S(0), 16), Mathf.Clamp(e.F(1), 0f, 4f)); break;
            case 'S':
                if ((int)e.F(0) is var i && i > 0 && i < all.Weapons.Count && e.V(1) is var from && e.V(4) is var to && Vector3.Distance(from, to) is > 0.2f and < 120f)
                { WeaponData w = all.Weapons[i]; Vector3 way = (to - from).Normalized(); Effects.Play("Flash", from, way, 5); Sfx.Play(w.Sound, w.Volume, from); Tracers.Current?.Draw(from, to); Effects.Play("Dust", to, way * -1f, 3); Alarm.Raise(Fright.Shot, from, w.Loud); }
                break;
            case 'H': if (e.S(0) == PartyLink.Me) Party.Struck(this, new Hurt(Mathf.Clamp(e.F(1), 0f, 150f), (Blow)Math.Clamp((int)e.F(2), 0, 6), e.V(3), Short(e.V(6)), Health)); break;
            case 'C': Party.CarStruck(e.S(0), new Hurt(Mathf.Clamp(e.F(1), 0f, 150f), (Blow)Math.Clamp((int)e.F(2), 0, 6), e.V(3), Short(e.V(6)), Health)); break;
        }
    }
    private static Vector3 Short(Vector3 v) => v.Length() > 1f ? v.Normalized() : v;

    // ---- the car
    private void Take(PartyState.Ride? r)
    {
        if (r == null) { LetGo(); return; }
        CarBody? body = Party.CarOf(r.Id); if (body != Car) LetGo(); if (body != null && !Party.Yields(body, r, this)) return;
        if (body == null) { if (!Near(r.At)) return; body = Party.Make(r); if (body == null) return; }
        bool came = Car != body; Car = body; body.Guided = true; body.Driven = r.Driven; body.Throttle = r.Throttle; body.Handbrake = r.Hand; body.Siren = r.Siren; if (body.Entity.GetComponent<CarDoors>() is { } doors) doors.Locked = false;
        if (Near(r.At) && !body.Entity.IsEnabled) { body.Entity.IsEnabled = true; came = true; } if (came) body.Place(r.At, r.Turn.Y);
        body.Guide(r.At, r.Turn, r.Speed, r.Spin, r.Steered, r.Brakes); body.Damage?.Mirror(r.Health, r.Bits, r.Dents, r.Burns, r.Wrecked);
    }
    /// <summary>It stands where they left it, and belongs to nobody.</summary>
    private void LetGo() { if (Car is { Guided: true } c) { c.Guided = false; c.Driven = false; c.Siren = false; } Car = null; }
    private static bool Near(Vector3 at) => CameraFollow.Current is { } view && CarEyes.Flat(at, view.At) < k_Shown * CameraFollow.Wide;

    // ---- every frame
    public void Tick(float dt)
    {
        m_Age += dt; if (Car is { Guided: true } c && c.Entity.IsEnabled && !Near(Now.Car?.At ?? c.Position)) c.Entity.IsEnabled = false;
        if (m_Person?.Transform3D is not { } t || m_Look == null) return; bool on = !Now.Inside && !Drives && m_Line != "" && Near(Now.At) && TownLoader.Current?.Covers(Now.At) != false;
        // Between two messages they go on the way they went, for a moment.
        Vector3 goal = Now.At + Now.Speed * MathF.Min(m_Age, 0.35f);
        if (on != m_Person.Entity.IsEnabled) { m_Person.Entity.IsEnabled = on; if (!on) return; m_Weapon = -1; t.Position = goal; }
        if (!on) return; Vector3 at = t.Position; at = Vector3.Distance(at, goal) > 5f ? goal : Vector3.Lerp(at, goal, 1f - MathF.Exp(-13f * dt)); float yaw = Now.Facing * Mathf.Deg2Rad; m_Person.Guide(at, new Vector3(-MathF.Sin(yaw), 0f, -MathF.Cos(yaw)), Now.Speed, Now.Pace);
        if (Now.Act != "") m_Look.Act(Now.Act, Now.Once); else m_Look.Done(); m_Look.Hold(Now.Hold); Health?.Mirror(Now.Dead ? 0f : MathF.Max(Now.Health, 0.01f));
        if (Now.Weapon != m_Weapon && Armoury.Current is { } all) { m_Weapon = Now.Weapon; m_Arms?.Take(m_Weapon > 0 && m_Weapon < all.Weapons.Count ? all.Weapons[m_Weapon] : null); }
    }
}

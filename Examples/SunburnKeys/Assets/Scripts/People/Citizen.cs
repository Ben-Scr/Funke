using System;
using System.Collections.Generic;
using Funke;

public enum Doing { Inside, Walk, Stay, Run, Shout, Call, Down, Cower, Fight, Dead, Duty }

/// <summary>Somebody who lives in the town. Near the player with a body (a Walker from the pool of TownPeople), elsewhere a point that walks the same way.</summary>
public sealed class Citizen
{
    public readonly Clothes Look;
    /// <summary>Metres per second, and how brave they are: 0 runs from everything, 1 from nothing.</summary>
    public readonly float Pace, Nerve;
    private readonly TemperData m_Temper;
    private static int s_Made;
    public readonly int Id = s_Made++;
    /// <summary>What they carry, or nothing. Decided once.</summary>
    public readonly WeaponData? Weapon;
    public TemperData Temper => TownPeople.Current?.Fixed(this) ?? m_Temper;
    public Citizen(Clothes look, float pace, TemperData temper) { Look = look; Pace = pace; m_Temper = temper; Nerve = Mathf.Lerp(temper.LeastNerve, temper.MostNerve, Dice.Roll()); if (temper.Weapons.Count > 0 && Dice.Chance(temper.ArmedShare)) Weapon = Dice.Pick(temper.Weapons); }

    public Vector3 Position { get; set; }
    public Vector3 Facing { get; set; } = new(0f, 0f, 1f);
    public Doing Doing { get; set; }
    /// <summary>Seconds left of what they are doing.</summary>
    public float Left { get; set; }
    /// <summary>What to do next. Whoever sends them somewhere decides that.</summary>
    public Action<Citizen>? Next { get; set; }
    public Walker? Body { get; set; }
    public PersonLook? Picture { get; set; }
    public PersonFall? Fall { get; set; }
    public PersonHealth? Health { get; set; }
    public Arms? Arms { get; set; }
    /// <summary>What they do when they are on their feet again.</summary>
    public Reply? Grudge { get; set; }
    /// <summary>The car they got out of to settle something, and go back to.</summary>
    public TownCar? Owns { get; set; }
    /// <summary>In a fight: seconds until the next blow, and how often they pulled at a door.</summary>
    public float Hand { get; set; }
    public int Pulls { get; set; }
    /// <summary>The side they are going around something on.</summary>
    public float Side;
    public Place? Place { get; set; }
    /// <summary>One of the police: they work instead of being afraid.</summary>
    public Officer? Officer { get; set; }
    /// <summary>A crime they saw and have not told anybody about.</summary>
    public Crimes.Deed? Saw { get; set; }
    /// <summary>One too many since their car was stolen. Goes away when nobody looks.</summary>
    public bool Extra { get; set; }
    /// <summary>One of those who walk around all day. When the player has left them far behind, they go on somewhere nearer.</summary>
    public bool Roams { get; set; }
    /// <summary>They have handed over their money already.</summary>
    public bool Broke { get; set; }
    /// <summary>They stand or sit exactly here, whatever is in the way.</summary>
    public Vector3? Seat { get; set; }
    /// <summary>The danger they run from or look at.</summary>
    public Vector3 Danger { get; set; }
    private readonly List<Footstep> m_Way = new();
    private int m_Step;
    private Zebra? m_Over, m_Waits;                                 // the crossing they are on, and the one they wait at
    private float m_Held, m_Aside, m_Turn = 1f, m_Lost;

    public void Walk(IEnumerable<Footstep> way, Action<Citizen> next)
    {
        Free(); m_Way.Clear(); m_Way.AddRange(way); m_Step = 0; m_Held = m_Aside = m_Lost = 0f; Doing = Doing.Walk; Next = next; Picture?.Done();
    }
    /// <summary>Lets go of the crossing and the place they were at. Cars need not wait for them any more.</summary>
    public void Free() { m_Over?.Leave(this); m_Waits?.Leave(this); m_Over = m_Waits = null; if (Place?.Taken == this) Place.Taken = null; Place = null; Seat = null; if (Body != null) Body.Held = false; }
    public void Stay(float seconds, string act, Action<Citizen> next) { Doing = Doing.Stay; Left = seconds; Next = next; if (act != "") Act = act; else Act = ""; Picture?.Done(); if (act != "") Picture?.Act(act); }
    /// <summary>The clip they show while they stay, for the moment they come into view.</summary>
    public string Act { get; private set; } = "";
    public void Vanish() { Free(); Doing = Doing.Inside; Left = float.MaxValue; }

    public void Step(float dt)
    {
        if (Body?.Transform3D is { } t) { Position = t.Position; Facing = Body.Facing; }
        if (Doing == Doing.Dead) { Left -= dt; return; }
        if (Fall is { IsDown: true }) { if (Doing != Doing.Down) { if (Doing == Doing.Fight) { Grudge ??= Reply.Fight; Arms?.Raise(false); if (Body != null) Body.Eyes = null; } Free(); Doing = Doing.Down; } return; }
        if (Officer is { } officer) { if (Doing is Doing.Stay or Doing.Walk) OfficerDuty.Mind(this, officer, dt); else if (Doing != Doing.Inside) { Doing = Doing.Duty; OfficerDuty.Step(this, officer, dt); return; } }
        switch (Doing)
        {
            case Doing.Walk: Go(dt); break;
            case Doing.Stay or Doing.Inside:
                if (Seat is { } seat) { if (Body?.Transform3D is { } b) { Body.Held = true; b.Position = Vector3.MoveTowards(b.Position, seat, 4f * dt); Body.Facing = Facing = Place?.Facing ?? Facing; } else Position = seat; } else if (Body != null) Body.Wish = Vector3.Zero;
                if ((Left -= dt) <= 0f) Next?.Invoke(this); break;
            case Doing.Fight: CitizenFight.Step(this, dt); break;
            default: CitizenFear.Step(this, dt); break;
        }
    }

    private void Go(float dt)
    {
        if (m_Step >= m_Way.Count) { Next?.Invoke(this); return; }
        Footstep step = m_Way[m_Step]; Vector3 to = step.To; bool last = m_Step == m_Way.Count - 1;
        if (m_Step > 0 && step.Over == null && !last && Vector3.Distance(m_Way[m_Step - 1].To, to) > 4f) { Vector3 way = (to - m_Way[m_Step - 1].To).Normalized(); to += TownCar.Right(way) * 0.45f; }      // everybody keeps to the right
        Vector3 d = to - Position; d.Y = 0f; float far = d.Length(), pace = Pace; if (far > 0.01f) d /= far;
        if (m_Over != null && m_Over != step.Over) { m_Over.Leave(this); m_Over = null; }
        if (step.Over is { } zebra && far > 0.6f)
        {
            if (m_Over == null) { bool free = zebra.Free(far / (Pace * 1.2f) + 0.5f); zebra.Step(this, Position, to, free); if (!free) { m_Waits = zebra; Halt(d); return; } m_Over = zebra; m_Waits = null; }
            zebra.Step(this, Position, to, true); pace *= 1.2f;
        }
        if (far < (last && Seat != null ? 1.5f : 0.5f)) { m_Step++; m_Held = m_Lost = 0f; return; }
        if (Body == null) { Position += d * MathF.Min(far, pace * dt); Facing = d; return; }
        // Something in the way: around it, first on the right side, then on the left.
        m_Held = Body.Speed < pace * 0.35f ? m_Held + dt : MathF.Max(0f, m_Held - dt * 2f); m_Lost += dt; if (m_Held > 0.5f) { m_Held = 0f; if (far < 1.9f && !(last && Seat != null)) { m_Step++; m_Lost = 0f; return; } m_Aside = 0.9f; m_Turn = -m_Turn; }
        if (m_Aside > 0f) { m_Aside -= dt; d = (d * 0.35f + TownCar.Right(d) * -m_Turn).Normalized(); }
        if (m_Lost > 14f + far) { Vanish(); Left = 0f; return; }
        Body.Running = false; Body.Wish = d * (pace / Body.WalkSpeed);
    }
    private void Halt(Vector3 look) { if (Body == null) return; Body.Wish = Vector3.Zero; Body.Facing = look; m_Lost = 0f; }
}

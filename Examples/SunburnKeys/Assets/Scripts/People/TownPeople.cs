using System;
using System.Collections.Generic;
using Funke;
using Random = Funke.Random;

/// <summary>Everybody in town who is not the player. Making a body costs more than a millisecond, so all of them are made before the game begins; after that they only change place and clothes.</summary>
public class TownPeople : EntityScript
{
    public Entity? Person;
    [ToolTip("How many can be seen at once.")] public int Count = 44;
    [ToolTip("How many walk around with errands.")] public int Walkers = 110;
    [ToolTip("Everything in here stays loaded, so changing clothes costs nothing.")] public List<WardrobeData> Wardrobes = new();
    [ToolTip("Clothes of the police and the army. Loaded as well, but nobody else wears them.")] public List<WardrobeData> Uniforms = new();
    [ToolTip("Metres. The picture reaches about 60 m from the player.")] public float ShowWithin = 75f, HideBeyond = 92f;

    [ToolTip("The characters, from the most timid to the wildest.")] public List<TemperData> Tempers = new();
    private readonly List<Walker> m_Free = new();
    private readonly Dictionary<PersonHealth, Citizen> m_Of = new();
    private readonly List<Mesh> m_Clothes = new();
    private readonly Random m_Random = new(815u);
    [ToolTip("Metres. Walkers further away than the first go on somewhere nearer than the second.")] public float LeftBehind = 215f, Around = 165f;
    [ToolTip("Share of the errands that lead to a place near the player.")] public float Nearby = 0.6f;
    private int m_Made, m_Touched, m_Asked;
    private float m_Next;
    public readonly List<Citizen> All = new();
    public static TownPeople? Current { get; private set; }
    /// <summary>All bodies are made and all clothes loaded.</summary>
    public bool Ready => m_Made >= Count && m_Touched >= m_Clothes.Count;
    [ResetOnPlay] private static void Forget() => Current = null;
    public Citizen? Of(PersonHealth body) => m_Of.TryGetValue(body, out Citizen? c) ? c : null;
    /// <summary>The mod menu can make everybody timid or wild. Nothing: they are as they are.</summary>
    public TemperData? Fixed(Citizen c) => c.Officer != null || Mods.Mood == TownMood.Mixed || Tempers.Count < 3 ? null : Mods.Mood == TownMood.Timid ? Tempers[0] : Tempers[Tempers.Count - 1 - c.Id % 2];
    private TemperData Temper() { float sum = 0f; foreach (TemperData t in Tempers) sum += t.Weight; float r = m_Random.NextFloat() * sum; foreach (TemperData t in Tempers) if ((r -= t.Weight) <= 0f) return t; return Tempers[^1]; }

    public override void OnAwake()
    {
        Current = this; Alarm.Raised += Hear; if (Pad.Phone) { Count = 26; Walkers = 64; }
        foreach (List<WardrobeData> all in new[] { Wardrobes, Uniforms }) foreach (WardrobeData w in all) foreach (List<Mesh> part in new[] { w.Heads, w.Hats, w.Tops, w.Legs, w.Feet }) foreach (Mesh m in part) if (!m_Clothes.Contains(m)) m_Clothes.Add(m);
    }
    public override void OnDestroy() { Alarm.Raised -= Hear; if (Current == this) Current = null; }
    private void Hear(Fright what, Vector3 at, float within) { foreach (Citizen c in All) if (CarEyes.Flat(c.Position, at) is var d && d < within && d > 0.8f) CitizenFear.Hear(c, what, at); }

    public override void OnUpdate()
    {
        if (!Ready) { Prepare(); return; }
        // The engine drops a model that nobody has asked for in two seconds.
        if ((m_Next -= Time.UnscaledDeltaTime) <= 0f) { m_Next = 0.8f; foreach (Mesh m in m_Clothes) _ = m.VertexCount; }
        if (CameraFollow.Current is not { } view) return;
        float dt = MathF.Min(Time.DeltaTime, 0.1f); CarBody? car = Player.Current?.Car; Vector3 v = car?.Velocity ?? Vector3.Zero; bool wild = v.Length() > 6f;
        for (int i = All.Count - 1; i >= 0; i--) { Citizen c = All[i]; c.Step(dt); if (c.Body == null || c.Doing is not (Doing.Walk or Doing.Stay or Doing.Shout or Doing.Call)) continue; if (wild) Mind(c, car!, v); foreach (TownCar h in CarChase.Now) if (h.Body.Velocity is var w && w.Length() > 6f) Mind(c, h.Body, w); }
        Attend(view.At);
    }
    /// <summary>Jumps aside when the player's car is about to hit them.</summary>
    private static void Mind(Citizen c, CarBody car, Vector3 v)
    {
        Vector3 to = c.Position - car.Position; to.Y = 0f; float t = Vector3.Dot(to, v) / Vector3.Dot(v, v); if (t < 0f || t > 0.5f + c.Nerve * 0.5f || c.Body == null) return;
        if ((to - v * t).Length() < 1.9f) CitizenFear.Leap(c, car.Position, v);
    }

    private void Prepare()
    {
        if (m_Touched < m_Clothes.Count) { _ = m_Clothes[m_Touched++].VertexCount; return; }
        if (Person != null && Entity.Instantiate3D(Person, new Vector3(0f, -50f, 0f)).GetComponent<Walker>() is { } w) { if (w.Entity.GetComponent<PersonHealth>() is { } h) { h.Hit += (b, hurt) => { Crimes.Hurt(b, hurt); if (Of(b) is { } c && !b.Dead) CitizenMood.Hit(c, hurt); }; h.Died += (b, _) => { if (Of(b) is { } c) CitizenMood.Die(c); }; } w.Entity.IsEnabled = false; m_Free.Add(w); }
        if (++m_Made < Count || PathMap.Current is not { } map) return;
        for (int i = 0; i < Walkers; i++) { Place p = map.Places[m_Random.NextInt(0, map.Places.Length)]; Citizen c = Make(p.Row.Clothes); c.Roams = true; c.Position = map.Nodes[p.Row.Node]; c.Doing = Doing.Inside; c.Left = m_Random.NextFloat() * 14f; c.Next = Errand; Bring(c, map, 0f); }
    }
    /// <summary>Sets somebody down on a path around the player, not nearer than this.</summary>
    private bool Bring(Citizen c, PathMap map, float least)
    {
        Vector3 view = CameraFollow.Current?.At ?? Vector3.Zero;
        for (int k = 0; k < 120; k++) if (map.Nodes[m_Random.NextInt(0, map.Nodes.Length)] is var n && CarEyes.Flat(n, view) is var d && d >= least && d < Around) { c.Free(); c.Position = n; c.Doing = Doing.Inside; c.Left = m_Random.NextFloat() * (least > 0f ? 3f : 0.6f); c.Next = Errand; return true; }
        return false;
    }
    public Citizen Make(int wardrobe) { Citizen c = new(Wardrobes[wardrobe % Wardrobes.Count].Pick((uint)m_Random.NextInt(1, 1 << 30)), 1.45f + m_Random.NextFloat() * 0.6f, Temper()); All.Add(c); return c; }

    /// <summary>Sends somebody to another place.</summary>
    public void Errand(Citizen c)
    {
        if (PathMap.Current is not { } map) return;
        // One search for a way in a frame; the others wait a moment.
        if (m_Asked == Time.FrameCount) { if (c.Doing == Doing.Inside) { c.Left = 0.02f; c.Next = Errand; } else c.Stay(0.05f, "", Errand); return; }
        m_Asked = Time.FrameCount; List<Footstep> way = new(); int from = map.Nearest(c.Position); Vector3 view = CameraFollow.Current?.At ?? c.Position; bool near = m_Random.NextFloat() < Nearby;
        for (int i = 0, tries = 0; i < 70 && tries < 5; i++)
        {
            Place p = map.Places[m_Random.NextInt(0, map.Places.Length)]; if (near) for (int k = 0; k < 4; k++) if (map.Places[m_Random.NextInt(0, map.Places.Length)] is var q && q.Taken == null && CarEyes.Flat(q.At, view) < CarEyes.Flat(p.At, view)) p = q;
            if (p.Taken != null || CarEyes.Flat(p.At, c.Position) is < 6f or > 260f) continue; tries++; if (!map.Way(from, p.Row.Node, way)) continue;
            if (p.Row.Use == PlaceUse.Inside) way.Add(new Footstep(p.At)); c.Walk(way, Arrive); c.Place = p; if (p.Row.Use != PlaceUse.Inside) { p.Taken = c; if (p.Row.Use != PlaceUse.Stand) c.Seat = p.At + new Vector3(0f, 0.03f + Ground.Height(p.At), 0f); } return;
        }
        c.Stay(3f, "", Errand);
    }
    private void Arrive(Citizen c)
    {
        if (c.Place is not { } p) { Errand(c); return; }
        float r = m_Random.NextFloat(); c.Facing = p.Facing; if (c.Body != null) c.Body.Facing = p.Facing;
        if (p.Row.Use == PlaceUse.Inside) { Place own = p; c.Vanish(); c.Left = 6f + r * 20f; c.Next = Errand; return; }
        c.Stay(12f + r * 30f, p.Row.Use == PlaceUse.Sit ? "Sit" : p.Row.Use == PlaceUse.Lie ? "Lie" : r < 0.4f ? "Phone" : "", Errand);
    }
    /// <summary>After a fright: people of a standing place or a car go for a walk like everybody else.</summary>
    public void Continue(Citizen c) => Errand(c);

    private void Attend(Vector3 at)
    {
        // Somebody new for every standing place that comes near.
        foreach (StandingPlace s in StandingPlace.All) if (s.Person == null && CarEyes.Flat(s.Position, at) < ShowWithin * CameraFollow.Wide && m_Free.Count > 0) { Citizen c = new(s.Look(), 1.7f, s.Unit?.Temper ?? Temper()) { Position = s.Position, Facing = s.Facing }; if (s.Unit != null) c.Officer = new Officer(s.Unit, null) { Who = c, Post = s.Position }; All.Add(c); s.Person = c; c.Stay(float.MaxValue, s.Act(), Errand); break; }
        bool came = false, fresh = CameraFollow.Current is { Fresh: true };
        for (int i = All.Count - 1; i >= 0; i--)
        {
            Citizen c = All[i]; float d = CarEyes.Flat(c.Position, at); bool dead = c.Doing == Doing.Dead; if (c.Roams && c.Body == null && d > (fresh ? Around : LeftBehind) && i % 8 == Time.FrameCount % 8 && PathMap.Current is { } map) { Bring(c, map, fresh ? 0f : HideBeyond * CameraFollow.Wide); continue; }
            if ((c.Extra || dead) && (d > HideBeyond * CameraFollow.Wide || dead && (c.Body == null || c.Left <= 0f && d > 45f))) { c.Officer?.OutOfSight(); c.Free(); Hide(c); All.RemoveAt(i); if (!c.Extra) Fill(); continue; }
            if (c.Body != null && (d > HideBeyond * CameraFollow.Wide || c.Doing == Doing.Inside)) Hide(c);
            else if (c.Body == null && !came && c.Doing != Doing.Inside && d < ShowWithin * CameraFollow.Wide && m_Free.Count > 0 && TownLoader.Current?.Covers(c.Position) == true) { came = true; Show(c); }
        }
        foreach (StandingPlace s in StandingPlace.All) if (s.Person is { Body: null } gone && CarEyes.Flat(s.Position, at) > HideBeyond * CameraFollow.Wide) { All.Remove(gone); s.Person = null; }
    }
    /// <summary>Somebody new for one who is gone.</summary>
    private void Fill() { if (All.Count >= Walkers + 40 || PathMap.Current is not { } map) return; Place p = map.Places[m_Random.NextInt(0, map.Places.Length)]; Citizen c = Make(p.Row.Clothes); c.Roams = true; c.Position = map.Nodes[p.Row.Node]; c.Left = 5f + m_Random.NextFloat() * 20f; c.Next = Errand; }
    /// <summary>For somebody who appears in the picture for a reason: out of a car. must: when there is no body left, whoever walks furthest away gives up theirs.</summary>
    public void ShowNow(Citizen c, bool must = false)
    {
        if (c.Body != null) return; if (must && m_Free.Count == 0 && CameraFollow.Current is { } view) { Citizen? far = null; float most = 26f; foreach (Citizen o in All) if (o is { Body: not null, Officer: null } && o.Doing is Doing.Walk or Doing.Stay or Doing.Run && CarEyes.Flat(o.Position, view.At) is var d && d > most) { most = d; far = o; } if (far != null) Hide(far); }
        if (m_Free.Count > 0) Show(c);
    }
    /// <summary>Is this body one of the police?</summary>
    public bool IsOfficer(PersonHealth h) => m_Of.TryGetValue(h, out Citizen? c) && c.Officer != null;
    /// <summary>Takes somebody out of the town for good.</summary>
    public void Remove(Citizen c) { c.Free(); Hide(c); All.Remove(c); }
    private void Show(Citizen c)
    {
        Walker w = m_Free[^1]; m_Free.RemoveAt(m_Free.Count - 1); c.Body = w; c.Picture = w.Entity.GetComponent<PersonLook>(); c.Fall = w.Entity.GetComponent<PersonFall>(); c.Health = w.Entity.GetComponent<PersonHealth>(); c.Arms = w.Entity.GetComponent<Arms>(); w.Eyes = null;
        if (c.Health != null) { c.Health.Fill(c.Temper.Health); m_Of[c.Health] = c; } if (c.Arms != null) { c.Arms.Raise(false); c.Arms.Empty(); if (c.Weapon is { } own) { c.Arms.Endless = true; c.Arms.Give(own, own.Magazine); c.Arms.Take(own); } }
        w.Entity.IsEnabled = true; w.Held = w.Thrown = false; w.Dry = true; w.Place(new Vector3(c.Position.X, 0.05f + Ground.Height(c.Position), c.Position.Z), c.Facing); w.Entity.GetComponent<Outfit>()?.Wear(c.Look); c.Picture?.Done(); if (c.Doing == Doing.Stay && c.Act != "") c.Picture?.Act(c.Act);
    }
    private void Hide(Citizen c) { if (c.Body is not { } w) return; c.Position = w.Transform3D!.Position; w.Entity.IsEnabled = false; m_Free.Add(w); if (c.Health != null) m_Of.Remove(c.Health); c.Arms?.Raise(false); c.Body = null; c.Picture = null; c.Fall = null; c.Health = null; c.Arms = null; if (c.Doing is Doing.Run or Doing.Down or Doing.Shout or Doing.Call or Doing.Cower or Doing.Fight) { c.Doing = Doing.Stay; c.Left = 1f; c.Next = Errand; } }
}

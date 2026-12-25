using System;
using System.Collections.Generic;
using Funke;

/// <summary>Puts the cars that stand around in the town there while the player is near. Whoever takes one keeps it; when nobody sees the place any more, another one stands there.</summary>
public class ParkedCars : EntityScript
{
    public ParkedData? Data;
    [ToolTip("Prefabs, in the order that the data counts.")] public List<Entity> Kinds = new();
    [ToolTip("Metres. The picture reaches about 60 m from the player.")] public float ShowWithin = 88f, Picture = 62f, HideBeyond = 108f;
    [ToolTip("How many of them are locked.")] [ClampValue(0f, 1f)] public float LockedShare = 0.5f;
    public static ParkedCars? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    /// <summary>For tests: how many stand there now, and how many were ever made.</summary>
    public int Shown { get; private set; }
    public int Made { get; private set; }
    private CarBody?[] m_Bodies = Array.Empty<CarBody?>();
    private bool[] m_Taken = Array.Empty<bool>();
    private Stack<CarBody>[] m_Free = Array.Empty<Stack<CarBody>>();
    private readonly List<(CarBody Car, int Kind)> m_Loose = new();

    public override void OnAwake() { Current = this; int n = Data?.Cars.Count ?? 0; m_Bodies = new CarBody?[n]; m_Taken = new bool[n]; m_Free = new Stack<CarBody>[Kinds.Count]; for (int i = 0; i < Kinds.Count; i++) m_Free[i] = new(); }
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnUpdate()
    {
        if (Data == null || CameraFollow.Current is not { } view) return; Vector3 at = view.At; bool began = Traffic.Current?.Began == true && !view.Fresh && PlayerFate.Current is not { Dark: >= 1f } && Rest.Current is not { Dark: >= 1f }, came = false;
        for (int i = 0; i < m_Bodies.Length; i++)
        {
            ParkedRow r = Data.Cars[i]; Vector3 place = new(r.X, r.Y + (r.Y < 0f ? 0f : 0.05f), r.Z); float d = CarEyes.Flat(place, at), wide = CameraFollow.Wide;
            if (m_Bodies[i] is { } b)
            {
                if (b.Driven || CarEyes.Flat(b.Position, place) > 2.5f || b.Damage is { Now: < 40f }) { m_Loose.Add((b, r.Kind)); m_Bodies[i] = null; m_Taken[i] = true; Shown--; }
                else if (d > HideBeyond * wide) { Store(b, r.Kind); m_Bodies[i] = null; Shown--; }
            }
            else if (d > HideBeyond * wide + 30f) m_Taken[i] = false;
            else if (!came && !m_Taken[i] && d < ShowWithin * wide && (!began || d > Picture * wide) && TownLoader.Current?.Covers(place) == true && !Stands(place)) { came = true; Show(i, r, place); }
        }
        for (int i = m_Loose.Count - 1; i >= 0; i--) if (m_Loose[i] is var (car, kind) && !car.Guided && CarEyes.Flat(car.Position, at) > HideBeyond * CameraFollow.Wide + 20f && Player.Current is { } p && p.Car != car && p.Last != car) { m_Loose.RemoveAt(i); Store(car, kind); }
    }
    private static bool Stands(Vector3 at) { foreach (CarBody b in CarBody.All) if (b.Entity.IsEnabled && b.Level(at) && CarEyes.Flat(b.Position, at) < 4.5f) return true; return false; }
    private void Store(CarBody b, int kind) { b.Driven = false; b.Damage?.Repair(); b.Entity.IsEnabled = false; m_Free[kind].Push(b); }
    private void Show(int i, ParkedRow r, Vector3 place)
    {
        if (Make(r.Kind, place) is not { } b) return;
        b.Place(place, r.Yaw); b.Driven = false; b.Blink = 0; CarHands.Hold(b); if (b.Data is not { OwnColor: true } && b.Entity.GetComponent<CarLook>() is { Body: { } paint }) paint.Color = new Color(r.R, r.G, r.B);
        float n = MathF.Abs(MathF.Sin(r.X * 12.9898f + r.Z * 78.233f)) * 43758.547f; if (b.Entity.GetComponent<CarDoors>() is { } doors) doors.Locked = n - MathF.Floor(n) < LockedShare && b.Data is { Doors: true }; m_Bodies[i] = b; Shown++;
    }
    private CarBody? Make(int kind, Vector3 at)
    {
        if (m_Free[kind].TryPop(out CarBody? b)) { b.Entity.IsEnabled = true; return b; }
        Made++; return Entity.Instantiate3D(Kinds[kind], at).GetComponent<CarBody>();
    }
    /// <summary>A car of this kind that belongs to nobody, such as the one that waited at a safe house. Others make room for it.</summary>
    public CarBody? Bring(string kind, Vector3 at, float yaw, Color paint)
    {
        int k = Kinds.FindIndex(e => e.Name.StartsWith(kind)); if (k < 0) return null;       // a prefab is called "Coupe.prefab"
        for (int i = 0; i < m_Bodies.Length; i++) if (m_Bodies[i] is { } other && CarEyes.Flat(other.Position, at) < 4.5f) { Store(other, Data!.Cars[i].Kind); m_Bodies[i] = null; m_Taken[i] = true; Shown--; }
        for (int i = m_Loose.Count - 1; i >= 0; i--) if (m_Loose[i] is var (other, was) && other != Player.Current?.Car && CarEyes.Flat(other.Position, at) < 4.5f) { m_Loose.RemoveAt(i); Store(other, was); }
        if (RoadMap.Current is { } map) foreach (CarBody other in CarBody.All.ToArray()) if (other.Entity.IsEnabled && CarEyes.Flat(other.Position, at) < 4.5f && Traffic.Current?.Of(other) is { } c) Traffic.Current.Home(c, map);
        if (Make(k, at) is not { } b) return null;
        b.Place(at, yaw); b.Driven = false; if (b.Data is not { OwnColor: true } && b.Entity.GetComponent<CarLook>() is { Body: { } r }) r.Color = paint; if (b.Entity.GetComponent<CarDoors>() is { } doors) doors.Locked = false; m_Loose.Add((b, k)); return b;
    }
}

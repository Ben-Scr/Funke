using System;
using Funke;

/// <summary>Getting into a car: open doors at once, locked ones through the window, and somebody at the wheel is pulled out first.</summary>
public class PlayerEntry : EntityScript
{
    public Player? Player;
    [Header("Seconds")] public float DoorSeconds = 0.28f, BreakSeconds = 2f, PullSeconds = 0.55f;
    /// <summary>The car, how, and how far it is: 0 to 1.</summary>
    public CarBody? Into { get; private set; }
    public Entry How { get; private set; }
    public float Share => Into == null ? 0f : Mathf.Clamp01(m_Time / Seconds);
    private float Seconds => How == Entry.Locked ? BreakSeconds : How == Entry.Taken ? PullSeconds : DoorSeconds;
    /// <summary>Somebody was pulled out of their car, and the player drives it.</summary>
    public event Action? Robbed;
    private float m_Time;
    private bool m_Pulled;

    public static Entry Of(CarBody car) => car.Driven ? Entry.Taken : car.Entity.GetComponent<CarDoors>() is { Locked: true } ? Entry.Locked : Entry.Open;

    public void Begin(CarBody car)
    {
        if (Into != null || Player is not { OnFoot: true, Person: { } person, Look: { } look }) return;
        Vector3 way = car.Position - person.Transform3D!.Position; way.Y = 0f; person.Stop(); person.Facing = way.Normalized(); Into = car; How = Of(car); m_Time = 0f; m_Pulled = false;
        if (How == Entry.Locked) look.Act("Talk"); else if (car.Data?.Doors != false) Sfx.Play("DoorOpen", 0.6f);
        if (How == Entry.Taken && Traffic.Current?.Of(car) is { } town) town.Pause = 3f;
    }
    private void Stop() { if (Into != null) Player!.Look!.Offset = Vector3.Zero; Player!.Look!.Done(); Into = null; }

    public override void OnUpdate()
    {
        if (Into is not { } car || Player is not { Person: { } person, Look: { } look }) return;
        bool moves = Keys.Axis(KeyCode.D, KeyCode.Right, KeyCode.A, KeyCode.Left) != 0f || Keys.Axis(KeyCode.W, KeyCode.Up, KeyCode.S, KeyCode.Down) != 0f || Pad.Stick != Vector2.Zero;
        if (Player.Fall is { IsDown: true } || car.Distance(person.Transform3D!.Position) > Player.Reach + 1.2f || How == Entry.Locked && moves && Player.HasControl && m_Time > 0.15f) { Stop(); return; }
        m_Time += Time.DeltaTime; Vector3 way = car.Position - person.Transform3D.Position; way.Y = 0f; person.Wish = Vector3.Zero;
        if (How == Entry.Locked)
        {
            if (m_Time < BreakSeconds) return;
            car.Entity.GetComponent<CarDoors>()?.Break(); look.Done(); How = Entry.Open; m_Time = 0f; return;
        }
        if (How == Entry.Taken && !m_Pulled && m_Time > PullSeconds * 0.45f)
        {
            m_Pulled = true; if (Dispatch.Current?.Of(car) is { Aboard: > 0 } unit) { Stop(); unit.Robbed(Player.Position); Crimes.Happen(Crime.Theft, car.Position, car); return; }
            car.Driven = false; if (Traffic.Current?.Of(car) is { } town)
            {
                // Some do not put up with it: they get out by themselves and hit back.
                Crimes.Happen(Crime.Theft, car.Position, car);
                if (Drivers.Resists(town)) { Stop(); Drivers.Confront(town); Alarm.Raise(Fright.Theft, car.Position, 15f); return; }
                Drivers.ThrowOut(town); Alarm.Raise(Fright.Theft, car.Position, 15f);
            }
        }
        look.Offset = way * (0.55f * Share); if (m_Time < Seconds) return;
        if (Traffic.Current?.Of(car) is { } own) Traffic.Current.Leave(own);
        bool robbed = How == Entry.Taken; Into = null; Crimes.Enter(car); Player.Sit(car); if (robbed) Robbed?.Invoke();
    }
}

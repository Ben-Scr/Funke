using System;
using Funke;

/// <summary>Comes from the roof of the station, circles above the place and tells everybody on the ground what it sees. Only a roof hides one from it. It can be shot down; after a while another one comes.</summary>
public class PoliceHelicopter : EntityScript
{
    public Entity? Visual, Rotor, Tail;
    [ToolTip("The circle of its lamp on the ground.")] public Entity? Lamp;
    public AudioSource? Sound;
    public WeaponData? Gun;
    [ToolTip("Metres above the ground, metres per second, and how wide it circles.")] public float Height = 15f, Speed = 30f, Circle = 9f;
    [ToolTip("Seconds of shooting and of waiting, and by how many degrees it misses.")] public float Burst = 0.7f, Pause = 2.2f, Unsteady = 5f;
    [Header("When it is shot at")]
    [ToolTip("What it takes, how far from its middle a bullet still hits it in metres, and the seconds until the next one comes.")] public float Health = 320f, Size = 2.1f, Back = 55f;
    public EffectData? Smoke, Flames;
    public static PoliceHelicopter? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    /// <summary>In the air.</summary>
    public bool Here { get; private set; }
    public Vector3 Position => m_At;
    /// <summary>The middle of it, as high as it flies.</summary>
    public Vector3 Middle => new(m_At.X, m_High + 1.6f, m_At.Z);
    /// <summary>What is left of it. At 0 it falls.</summary>
    public float Now { get; private set; }
    public bool Falls => Here && Now <= 0f;
    public Vector3 Forward => new(-MathF.Sin(m_Yaw), 0f, -MathF.Cos(m_Yaw));
    public readonly Eyes Eyes = new();
    private Vector3 m_At, m_Speed, m_Light;
    private float m_Yaw, m_Turn, m_Round, m_Shot, m_Time, m_High, m_Fell, m_Wait, m_Owed, m_Burning;
    private PersonHealth? m_By;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnStart() => Show(false);
    private void Show(bool on) { Here = on; if (Visual != null) Visual.IsEnabled = on; if (Lamp != null) Lamp.IsEnabled = on; if (!on && Sound is { IsPlaying: true }) Sound.Stop(); if (!on) Eyes.Close(); }

    public override void OnUpdate()
    {
        if (Wanted.Current is not { Rules: { } rules } w || CameraFollow.Current is not { } view || Player.Current is not { } p) return; float dt = Time.DeltaTime; if (dt <= 0f) return; if (Falls) { Fall(dt); return; } if ((m_Wait -= dt) > 0f) return; bool wanted = w.Row is { Helicopter: true };
        Vector3 station = TownLoader.Current?.Town?.Landmarks.Find(l => l.Name == "POLICE") is { } s ? new Vector3(s.X, 0f, s.Z - 14f) : Vector3.Zero;
        if (!Here) { if (!wanted) return; Vector3 to = station - view.At; float far = to.Length(); m_At = far < 130f ? station : view.At + to / far * 130f; m_Speed = Vector3.Zero; m_Light = w.Last; m_High = Height; Now = Health; m_Fell = 0f; Show(true); Radio.Help("HELICOPTER"); }
        m_Time += dt; m_Round += dt * 0.42f; bool seen = w.State == Alert.Seen;
        // Above the player, or in wide circles over the search area.
        Vector3 goal = !wanted ? station : seen ? w.Last + w.Going * 0.6f + new Vector3(MathF.Cos(m_Round), 0f, MathF.Sin(m_Round)) * Circle : w.Last + new Vector3(MathF.Cos(m_Round * 0.8f), 0f, MathF.Sin(m_Round * 1.3f)) * (w.Radius * 0.65f), away = goal - m_At; away.Y = 0f; Vector3 want = away * 0.9f; if (want.Length() > Speed) want = want.Normalized() * Speed;
        m_Speed = Vector3.MoveTowards(m_Speed, want, 13f * dt); m_At += m_Speed * dt; m_At.Y = 0f; if (!wanted && (away.Length() < 4f || CarEyes.Flat(m_At, view.At) > 135f)) { Show(false); return; }
        m_High = Mathf.MoveTowards(m_High, Mathf.Clamp(p.Car is { Height: > 3f } ? p.Position.Y + 2f : Height, Height, 40f), 6f * dt); if (Now < Health * 0.55f) Puffs.Flow(Smoke, ref m_Owed, 5f + 14f * (1f - Now / Health), Middle + Vector3.Up * 0.8f, Vector3.Up, m_Speed * 0.5f);
        Eyes.Step(dt, m_At, Forward, rules.AirSees, true, true); Look(dt, seen ? w.Last : goal); Shine(dt, Eyes.Views ? p.Position : m_At + m_Speed * 0.5f);
        if (w.Row is { HelicopterShoots: true } && seen && Eyes.Views && Gun != null && (m_Shot -= dt) <= 0f && CarEyes.Flat(m_At, p.Position) < 24f) { if (m_Time % (Burst + Pause) > Burst) return; m_Shot = Gun.Every; Vector3 from = m_At + new Vector3(0f, m_High - 1.2f, 0f); Shots.Fire(from, (p.Position + new Vector3(0f, 0.9f, 0f) - from).Normalized(), 2.4f, Gun, null, null, Unsteady); }
    }
    /// <summary>Does a bullet on this way hit it? far: how many metres it flew.</summary>
    public bool Meets(Vector3 from, Vector3 way, float range, out float far)
    {
        far = 0f; if (!Here || Falls) return false; Vector3 to = Middle - from; float along = Vector3.Dot(to, way), off = (to - way * along).Length(); far = along - MathF.Sqrt(MathF.Max(0f, Size * Size - off * off)); return along > 0f && off < Size && far < range;
    }
    public void Take(Hurt h)
    {
        if (!Here || Falls) return; Now -= h.Amount; m_By = h.By; Effects.Play("Spark", h.At, h.Way * -1f, 5); Sfx.Play("Metal", 0.55f, h.At); if (h.ByPlayer) Crimes.Happen(Crime.ShootPolice, Player.Current!.Position, this); if (Now > 0f) return;
        Now = 0f; if (Lamp != null) Lamp.IsEnabled = false; Eyes.Close(); Effects.Play("Fireball", Middle, Vector3.Up, 8); Sfx.Play("Pop", 0.9f, Middle); if (h.ByPlayer) Crimes.Happen(Crime.KillPolice, Player.Current!.Position, this); Radio.Down();
    }
    /// <summary>Spins down and explodes where it lands.</summary>
    private void Fall(float dt)
    {
        m_Fell += 8f * dt; m_High -= m_Fell * dt; m_At += m_Speed * (0.6f * dt); m_Yaw += (2f + m_Fell * 0.35f) * dt; m_Time += dt; Look(dt, m_At + Forward); Puffs.Flow(Smoke, ref m_Owed, 34f, Middle, Vector3.Up, m_Speed * 0.3f); Puffs.Flow(Flames, ref m_Burning, 30f, Middle, Vector3.Up, m_Speed * 0.5f);
        float below = MathF.Max(Sea.Floor(new Vector3(m_At.X, m_High + 2f, m_At.Z), 60f), Sea.Level); if (m_High > below + 0.4f) return;
        Vector3 at = new(m_At.X, below + 0.5f, m_At.Z); Show(false); m_Wait = Back; if (Sea.At(at)) Effects.Play("Splash", at, Vector3.Up, 30); Blast.At(at, 7.5f, 110f, m_By);
    }
    /// <summary>Turns to where it looks, leans into its flight and turns its rotors.</summary>
    private void Look(float dt, Vector3 to)
    {
        if (Visual?.Transform3D is not { } v) return; Vector3 d = m_Speed.Length() > 7f ? m_Speed : to - m_At; float yaw = MathF.Atan2(-d.X, -d.Z), off = MathF.IEEERemainder(yaw - m_Yaw, MathF.Tau); m_Yaw += Mathf.Clamp(off, -1.7f * dt, 1.7f * dt);
        Vector3 at = m_At + new Vector3(0f, m_High + 0.25f * MathF.Sin(m_Time * 1.7f), 0f), f = Forward; float ahead = Vector3.Dot(m_Speed, f), side = Vector3.Dot(m_Speed, TownCar.Right(f)); v.Position = PixelCamera.Current is { } view ? view.Snap(at) : at;
        float step = MathF.Round(m_Yaw * 64f / MathF.Tau) * 360f / 64f; v.LocalRotation = Quaternion.Euler(0f, step, 0f) * Quaternion.Euler(-Mathf.Clamp(ahead * 0.45f, -11f, 11f), 0f, -Mathf.Clamp(side * 0.5f, -12f, 12f)); m_Turn += dt * 1300f;
        if (Rotor?.Transform3D is { } r) r.LocalRotation = Quaternion.Euler(0f, m_Turn % 360f, 0f); if (Tail?.Transform3D is { } t) t.LocalRotation = Quaternion.Euler(m_Turn * 1.3f % 360f, 0f, 0f);
        if (Sound == null) return; float volume = 0.55f * GameSettings.Sound * Sfx.Near(m_At); if (volume < 0.01f) { if (Sound.IsPlaying) Sound.Stop(); return; } Sound.Volume = volume; if (!Sound.IsPlaying) Sound.Play();
    }
    private void Shine(float dt, Vector3 to) { m_Light = Vector3.MoveTowards(m_Light, to, (6f + CarEyes.Flat(m_Light, to) * 4f) * dt); if (Lamp?.Transform3D is { } l) l.Position = new Vector3(m_Light.X, 0.06f + Ground.Height(m_Light), m_Light.Z); }
}

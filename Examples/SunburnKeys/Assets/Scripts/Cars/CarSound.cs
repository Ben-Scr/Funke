using Funke;
using Funke.Physics;

/// <summary>Motor, tyres, loose ground, scraping metal and crashes of a car.</summary>
public class CarSound : EntityScript
{
    public CarBody? Car;
    public CarTrail? Trail;
    public AudioSource? Motor, Tyres, Gravel, Scrape;
    [Header("Motor")]
    public float IdlePitch = 0.55f, GearPitch = 1.05f;
    [ToolTip("Metres per second at which the motor changes up.")] public float GearSpeed = 9f;
    [Header("How loud")]
    public float MotorLoud = 0.3f, TyresLoud = 0.34f, GravelLoud = 0.4f, ScrapeLoud = 0.45f;
    private float m_Pitch = 0.5f, m_Slide, m_Loose, m_Gas;

    public override void OnStart() { if (Car == null) return; Car.Hit += Crash; Car.Landed += Land; foreach (AudioSource? s in new[] { Motor, Tyres, Gravel, Scrape }) if (s != null) s.Bus = Mix.Town; }
    public override void OnDestroy() { if (Car == null) return; Car.Hit -= Crash; Car.Landed -= Land; }
    private void Land(CarBody car, float seconds) => Sfx.Play("Land", Mathf.Clamp01(0.35f + seconds * 0.5f), car.Position);
    private void Crash(CarBody car, Collision3D hit, float power)
    {
        if (!car.Driven) return;
        bool mine = Player.Current?.Car == car; float near = mine ? 1f : Sfx.Near(car.Position); if (power > 6f) Alarm.Raise(Fright.Noise, car.Position, 18f); if (near < 0.03f) return;
        bool light = hit.Other.GetComponent<Rigidbody3D>() is { Mass: < 100f }; float loud = Mathf.Clamp01(power / 12f);
        Sfx.Play(light ? "Prop" : power > 11f ? "Crash" : "Hit", (0.3f + 0.7f * loud) * near); if (mine) CameraFollow.Current?.Bump(loud * (light ? 0.6f : 1.6f));
    }

    public override void OnUpdate()
    {
        if (Car == null) return;
        float dt = Time.DeltaTime, v = Mathf.Abs(Car.ForwardSpeed), gear = v / GearSpeed, share = gear - (int)gear, volume = Car.Driven ? GameSettings.Sound * (Player.Current?.Car == Car ? 1f : Sfx.Near(Car.Position) * 0.55f) : 0f;
        float want = IdlePitch + (gear < 1f ? share : 0.45f + share * 0.55f) * GearPitch + (Car.Grounded == 0 && Car.Ride is not { Takes: true } ? 0.4f : 0f);
        m_Pitch = Mathf.Lerp(m_Pitch, want, Mathf.Clamp01(dt * 9f)); bool loose = Trail is { Loose: true }; float slide = Trail?.Slide ?? 0f;
        m_Slide = Mathf.MoveTowards(m_Slide, loose ? 0f : slide, dt * 6f); m_Loose = Mathf.MoveTowards(m_Loose, loose && Car.Grounded > 1 ? Mathf.Clamp01(v / 18f) * 0.7f + slide * 0.3f : 0f, dt * 5f); m_Gas = Mathf.MoveTowards(m_Gas, Mathf.Abs(Car.Throttle), dt * 5f);
        Loop(Motor, volume * MotorLoud * (0.55f + 0.45f * m_Gas), m_Pitch); Loop(Tyres, volume * TyresLoud * m_Slide, 0.86f + 0.22f * m_Slide);
        Loop(Gravel, volume * GravelLoud * m_Loose, 0.75f + 0.45f * m_Loose); Loop(Scrape, volume * ScrapeLoud * (Trail?.Scrapes ?? 0f), 0.85f + 0.3f * (Trail?.Scrapes ?? 0f));
    }
    private static void Loop(AudioSource? s, float volume, float pitch)
    {
        if (s == null) return;
        if (volume < 0.005f || Time.TimeScale == 0f) { if (s.IsPlaying) s.Stop(); return; }
        s.Volume = volume; s.Pitch = pitch; if (!s.IsPlaying) s.Play();
    }
}

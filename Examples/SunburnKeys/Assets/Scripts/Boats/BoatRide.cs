using Funke;

/// <summary>A boat: slides through the curves, leans into them and lifts its bow. When it is destroyed, it goes down.</summary>
public class BoatRide : Ride
{
    [ToolTip("Metres of water that it needs.")] public float Draft = 0.4f;
    [ToolTip("Degrees at full speed: the bow goes up, and the boat leans into the curve.")] public float Lifts = 5f, Leans = 9f;
    private readonly Hull m_Hull = new();
    private readonly Drowning m_Water = new() { Floats = 5f };

    public override bool Rests => !m_Water.On || m_Water.Seconds < m_Water.Floats;
    public override void Placed() { m_Water.Reset(); m_Hull.Reset(); }
    public override void Step(Rigidbody3D body, CarData d, float dt)
    {
        CarBody car = Car!; if (car.Damage is { Wrecked: true }) { m_Water.Begin(car); m_Water.Step(car, body, 0.1f, dt); (Pitch, Roll, Rise) = (m_Water.Pitch, m_Water.Roll, m_Water.Rise); return; }
        float share = Mathf.Clamp(m_Hull.Step(car, body, d, Draft, dt) / d.TopSpeed, -0.4f, 1f), calm = 1f - 0.6f * Mathf.Abs(share); Pitch = share * Lifts + m_Hull.Bob * 1.1f * calm; Roll = -car.Steered * share * Leans + m_Hull.Sway * 1.8f * calm; Rise = 0.045f * m_Hull.Sway * calm + share * 0.06f;
    }
}

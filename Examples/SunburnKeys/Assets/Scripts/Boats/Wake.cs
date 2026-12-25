using Funke;

/// <summary>The foam behind something that goes through the water, and the spray at its bow.</summary>
public class Wake : EntityScript
{
    public CarBody? Car;
    [ToolTip("The strip of foam. It grows with the speed.")] public Entity? Strip;
    public EffectData? Foam;
    [ToolTip("Metres per second at which the strip has its full length.")] public float Full = 13f;
    [ToolTip("Metres from the middle to the bow and to the stern, and half of the width.")] public float Bow = 2.6f, Stern = 3.2f, Beam = 0.8f;
    private float m_Shown, m_Left, m_Right, m_Behind;

    public override void OnUpdate()
    {
        if (Car == null || Strip?.Transform3D is not { } strip || CameraFollow.Current is not { } view) return;
        float v = Mathf.Abs(Car.ForwardSpeed), dt = Time.DeltaTime; bool wet = Car.Position.Y < Sea.Level + 0.25f && Sea.At(Car.Position) && Car.Damage is not { Wrecked: true } && Car.Entity.IsEnabled;
        m_Shown = Mathf.MoveTowards(m_Shown, wet ? Mathf.Clamp01(v / Full) : 0f, dt * 1.6f); bool on = m_Shown > 0.06f; if (Strip.IsEnabled != on) Strip.IsEnabled = on; if (!on || CarEyes.Flat(Car.Position, view.At) > 70f) return;
        strip.LocalPosition = new Vector3(0f, 0.02f, Car.ForwardSpeed < -0.5f ? -Bow : Stern); strip.Scale = new Vector3(0.7f + 0.3f * m_Shown, 1f, (Car.ForwardSpeed < -0.5f ? -1f : 1f) * (0.25f + 0.75f * m_Shown)); if (!wet) return;
        Vector3 f = Car.Forward, side = TownCar.Right(f), at = new(Car.Position.X, Sea.Level + 0.06f, Car.Position.Z); float rate = m_Shown * m_Shown * 26f;
        Puffs.Flow(Foam, ref m_Behind, rate, at - f * Stern, f * -0.5f + Vector3.Up, Car.Velocity * 0.1f); if (m_Shown < 0.45f) return;
        Puffs.Flow(Foam, ref m_Left, rate * 0.7f, at + f * Bow - side * Beam, side * -1f + Vector3.Up * 0.8f, Car.Velocity * 0.45f); Puffs.Flow(Foam, ref m_Right, rate * 0.7f, at + f * Bow + side * Beam, side + Vector3.Up * 0.8f, Car.Velocity * 0.45f);
    }
}

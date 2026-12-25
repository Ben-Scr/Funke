using Funke;

/// <summary>How something moves that does not roll on wheels. It sits beside CarBody, which asks it instead of its own springs and tyres.</summary>
public abstract class Ride : EntityScript
{
    public CarBody? Car;
    /// <summary>It moves the body right now.</summary>
    public virtual bool Takes => true;
    /// <summary>Metres above the ground or the water.</summary>
    public float Height { get; protected set; }
    /// <summary>How the picture is tilted, in degrees, and lifted, in metres. The body stays level.</summary>
    public float Pitch { get; protected set; }
    public float Roll { get; protected set; }
    public float Rise { get; protected set; }
    /// <summary>It stands or floats: somebody can get in and out.</summary>
    public virtual bool Rests => Height < 1.2f;

    /// <summary>It hangs on something, such as a roof or a kiosk: it wants to go down, and does not.</summary>
    protected bool Stuck => m_Still > 0.7f;
    private float m_Still;
    protected void Watch(Vector3 v, bool wants, float dt) => m_Still = wants && Height > 0.25f && v.Length() < 1.2f ? m_Still + dt : 0f;

    public override void OnAwake() { if (Car != null) Car.Ride = this; }
    /// <summary>One step of the physics.</summary>
    public abstract void Step(Rigidbody3D body, CarData d, float dt);
    /// <summary>It was put somewhere else.</summary>
    public virtual void Placed() { }
}

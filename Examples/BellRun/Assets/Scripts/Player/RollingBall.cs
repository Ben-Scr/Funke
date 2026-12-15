using Funke;

public sealed class RollingBall : EntityScript
{
    public BallSettings Settings = null!;
    public Audio? JumpSound;
    public Audio? Splash;
    public ParticleSystem3D Dust = null!;
    private Rigidbody3D body = null!;
    private Vector3 checkpoint;
    private int groundTicks;
    private float jumpBuffer;
    private float trailTime;

    public override void OnAwake()
    {
        body = GetComponent<Rigidbody3D>()!;
        checkpoint = Transform3D!.Position;
    }

    public void SaveCheckpoint(Vector3 position) => checkpoint = position;

    public void ReturnTo(Vector3 position)
    {
        Transform3D!.Position = position;
        body.LinearVelocity = body.AngularVelocity = Vector3.Zero;
        groundTicks = 0;
        jumpBuffer = 0;
        Log.Info($"[Bell Run] Returned to {position}");
    }

    public override void OnUpdate()
    {
        if (HarborRun.Current is not { Finished: false }) return;
        var pos = Transform3D!.Position;
        if (pos.Y < -2.35f)
        {
            Splash?.PlayOneShot();
            ReturnTo(checkpoint);
            return;
        }
        if (Input.GetKeyDown(KeyCode.Space)) jumpBuffer = .12f;
        var velocity = body.LinearVelocity;
        if (groundTicks > 0 && velocity.Length() > 2 && (trailTime -= Time.DeltaTime) <= 0)
        {
            Dust.Entity.Transform3D!.Position = pos - velocity.Normalized() * .52f - Vector3.Up * .46f;
            Dust.Emit(2);
            trailTime = .055f;
        }
    }

    public override void OnFixedUpdate()
    {
        if (HarborRun.Current == null) return;
        if (HarborRun.Current.Finished)
        {
            body.LinearVelocity = body.AngularVelocity = Vector3.Zero;
            return;
        }
        var input = Input.GetAxis();
        var wish = Vector3.ClampMagnitude(new Vector3(input.X, 0, -input.Y), 1);
        var velocity = body.LinearVelocity;
        velocity.Y = 0;
        float gain = wish.LengthSquared() > 0 ? Settings.Steering : Settings.Braking;
        var acceleration = (wish * Settings.Speed - velocity) * gain;
        var grip = groundTicks > 0 ? 1 : Settings.AirControl;
        body.AddForce(Vector3.ClampMagnitude(acceleration, Settings.Acceleration) * grip,
                      ForceMode3D.Acceleration);
        if (jumpBuffer > 0 && groundTicks > 0)
        {
            body.AddForce(Vector3.Up * Settings.Hop, ForceMode3D.VelocityChange);
            groundTicks = 0;
            jumpBuffer = 0;
            JumpSound?.PlayOneShot(.55f);
            Dust.Emit(6);
            Log.Info("[Bell Run] Hop");
        }
        if (groundTicks > 0) groundTicks--;
        jumpBuffer -= Time.FixedDeltaTime;
    }

    public override void OnCollisionEnter3D(Collision3D hit) => OnCollisionStay3D(hit);

    public override void OnCollisionStay3D(Collision3D hit)
    {
        if (hit.Normal.Y > .65f) groundTicks = 3;
    }
}

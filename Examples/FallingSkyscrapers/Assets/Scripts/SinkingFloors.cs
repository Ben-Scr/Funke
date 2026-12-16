using Funke;

public sealed class SinkingFloors : EntityScript
{
    public float WaterY = -4.25f;
    public ParticleSystem3D Foam = null!;
    public Audio? Plunge;
    private bool wet;

    public override void OnStart()
    {
        float x = Transform3D!.Position.X;
        var body = GetComponent<Rigidbody3D>()!;
        body.LinearVelocity = new Vector3(0, (x - 4.2f) * .44f, 0);
        body.AngularVelocity = new Vector3(x * .33f, 0, x < 0 ? .8f : -.6f);
    }

    public override void OnFixedUpdate()
    {
        if (wet || Transform3D!.Position.Y > WaterY + 1.15f) return;
        wet = true;
        Foam.Emit(34);
        if (Transform3D.Position.X < -3) Plunge?.PlayOneShot(.5f);
    }
}

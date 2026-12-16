using System;
using Funke;

public sealed class TowerDrop : EntityScript
{
    public float HoldSeconds = 2.86f;
    public Entity FloorSection = null!;
    public float PushSpeed = .83f;
    public Audio? Release, Impact, Crack;
    public ParticleSystem3D? Fragments, Dust;

    public bool Released { get; private set; }
    public bool Landed { get; private set; }
    public bool Broken { get; private set; }
    private HingeJoint3D hinge = null!;
    private Rigidbody3D body = null!;
    private float hold;

    public override void OnAwake()
    {
        hinge = GetComponent<HingeJoint3D>()!;
        body = GetComponent<Rigidbody3D>()!;
    }

    public void Drop()
    {
        if (Released) return;
        Released = true;
        // Jolt reports the angle of the stationary world relative to the moving tower.
        hinge.LowerAngle = -MathF.PI / 2;
        body.WakeUp();
        body.AngularVelocity = new Vector3(0, 0, PushSpeed);
        var pivot = hinge.Anchor;
        body.LinearVelocity = new Vector3(pivot.Y, -pivot.X, 0) * PushSpeed;
        Release?.PlayOneShot(.7f);
        Log.Info("[Tower] released");
    }

    public override void OnFixedUpdate()
    {
        if (!Released || Broken) return;
        if (!Landed)
        {
            if (MathF.Abs(hinge.JointAngle) < 1.55f) return;
            Landed = true;
            Impact?.PlayOneShot(.87f);
            Fragments?.Emit(68);
            Dust?.Emit(32);
            Log.Info("[Tower] landed");
            return;
        }

        hold += Time.FixedDeltaTime;
        if (hold < HoldSeconds) return;
        Broken = true;
        // Replace the locked slab with four three-storey sections at the same pose.
        var center = Transform3D!.Position;
        for (int i = 0; i < 4; i++)
        {
            var section = Instantiate(FloorSection);
            section.Transform3D!.Position = center + new Vector3((i - 1.5f) * 2.8f, 0, 0);
            section.Destroy(3);
        }
        Crack?.PlayOneShot(.56f);
        Fragments?.Emit(22);
        Log.Info("[Tower] gave way");
        Entity.IsEnabled = false;
    }
}

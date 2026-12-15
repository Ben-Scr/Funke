using Funke;

public sealed class HarborBell : EntityScript
{
    public int Index;
    public BellSettings Settings = null!;
    public Entity Shell = null!;
    public Entity? Frame;
    public Vector3 Checkpoint;
    public Vector3 Approach;
    public bool Rung { get; private set; }
    public float Station { get; private set; }
    private float cooldown;
    private HingeJoint3D? hinge;

    public override void OnStart()
    {
        Station = Transform3D!.Position.Z;
        hinge = GetComponent<HingeJoint3D>()!;
        hinge.UpperAngle = Settings.SwingLimit * Mathf.Deg2Rad;
        hinge.LowerAngle = -hinge.UpperAngle;
        GetComponent<Rigidbody3D>()!.AngularDrag = Settings.Damping;
    }

    public override void OnUpdate()
    {
        if (HarborRun.Current == null) return;
        cooldown -= Time.DeltaTime;
        // The camera passes through the frame, so hide just its artwork while it occludes the view.
        float distance = Station - HarborRun.Current.Player.Transform3D!.Position.Z;
        bool visible = distance < .8f || distance > 6;
        if (Frame != null && Frame.IsEnabled != visible) Frame.IsEnabled = visible;
        if (Shell.IsEnabled != visible) Shell.IsEnabled = visible;
    }

    public override void OnCollisionEnter3D(Collision3D hit)
    {
        var run = HarborRun.Current;
        if (run == null || hit.Other != run.Player.Entity || cooldown > 0 || run.Finished) return;
        cooldown = .45f;
        float strength = hit.Other.GetComponent<Rigidbody3D>()!.LinearVelocity.Length();
        Settings.Note?.PlayOneShot(Mathf.Clamp(.38f + .1f * strength, .38f, 1));
        if (Rung) return;
        Rung = true;
        GetComponent<ParticleSystem3D>()!.Emit(32);
        run.Register(this);
    }

    internal float Swing => hinge?.JointAngle ?? 0f;
}

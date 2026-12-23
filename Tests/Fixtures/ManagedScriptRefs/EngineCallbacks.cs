using System;
using Funke;

// Reads its own world pose in OnStart, before any transform update has seen the entity.
public sealed class WorldPoseProbe : EntityScript
{
    public float X, Y, Z, ForwardX;

    public override void OnStart()
    {
        Vector3 at = Transform3D!.WorldPosition;
        (X, Y, Z) = (at.X, at.Y, at.Z);
        ForwardX = Transform3D.Forward.X;
    }
}

public sealed class WorldPoseProbe2D : EntityScript
{
    public float X, Y, MovedLocalX;

    public override void OnStart()
    {
        (X, Y) = (Transform2D!.Position.X, Transform2D.Position.Y);
        Entity.Parent!.Transform2D!.Position += new Vector2(5f, 0f);
        Transform2D.Position += new Vector2(1f, 0f);
        MovedLocalX = Transform2D.LocalPosition.X;
    }
}

// Drives along +X until it hits something and records what its own callback saw.
public sealed class HitProbe : EntityScript
{
    public float Speed;
    public string LoadOnHit = "";
    public int Hits;
    public string Other = "";
    public float SpeedInCallback, ImpactX, ImpactSpeed;

    public override void OnFixedUpdate()
    {
        if (Speed > 0f && Hits == 0) GetComponent<Rigidbody3D>()!.LinearVelocity = new Vector3(Speed, 0f, 0f);
    }

    public override void OnCollisionEnter3D(Collision3D collision)
    {
        Hits++;
        Other = collision.Other.Name;
        ImpactX = collision.RelativeVelocity.X;
        ImpactSpeed = Vector3.Dot(collision.RelativeVelocity, collision.Normal);
        SpeedInCallback = GetComponent<Rigidbody3D>()!.LinearVelocity.X;
        if (LoadOnHit.Length > 0) LoadReport.Load(this, LoadOnHit);
    }
}

public sealed class FixedStepLoader : EntityScript
{
    public string Next = "";
    public override void OnFixedUpdate() => LoadReport.Load(this, Next);
}

// Lives in the scene that gets loaded and shows what the script that asked for it went through.
public sealed class LoadReport : EntityScript
{
    private static string s_Error = "", s_ActiveAfterCall = "";
    private static int s_Awakes;

    public string Error = "", ActiveAfterCall = "";
    public int Awakes;

    // Asks twice, as two contacts of one step do, and then keeps using its own entity.
    public static void Load(EntityScript script, string scene)
    {
        try
        {
            if (SceneManager.LoadScene(scene) == null) s_Error = "LoadScene returned null";
            SceneManager.LoadScene(scene);
            script.Transform3D!.Position += Vector3.Up;
            s_ActiveAfterCall = SceneManager.GetActiveScene()?.Name ?? "";
        }
        catch (Exception e) { s_Error = e.GetType().Name; }
    }

    public override void OnAwake() => s_Awakes++;

    public override void OnUpdate() => (Error, ActiveAfterCall, Awakes) = (s_Error, s_ActiveAfterCall, s_Awakes);

    public override void OnDestroy() { (s_Error, s_ActiveAfterCall) = ("", ""); s_Awakes = 0; }
}

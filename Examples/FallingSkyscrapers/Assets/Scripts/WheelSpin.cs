using Funke;

public sealed class WheelSpin : EntityScript
{
    private Transform3D axle = null!;
    private float origin;
    public float Radius = .31f;

    public override void OnStart()
    {
        axle = Entity.Parent!.Transform3D!;
        origin = axle.Position.X;
    }

    public override void OnUpdate()
    {
        float degrees = (origin - axle.Position.X) * 57.29578f / Radius;
        Transform3D!.Rotation = new Vector3(0, 0, degrees % 360);
    }
}

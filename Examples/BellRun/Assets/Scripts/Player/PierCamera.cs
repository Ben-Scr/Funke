using System;
using Funke;

public sealed class PierCamera : EntityScript
{
    public Transform3D Ball = null!;
    public Vector3 Offset = new(0, 2.45f, 4.8f);
    public Vector3 FinishView;
    public Vector3 FinishAngles;
    public float Follow = 11;

    public override void OnUpdate()
    {
        if (HarborRun.Current == null) return;
        var camera = Transform3D!;
        var target = Ball.Position + Offset;
        var rate = Follow;
        if (HarborRun.Current.Finished)
        {
            rate = 3;
            target = FinishView;
            camera.Rotation = Vector3.Lerp(camera.Rotation, FinishAngles, 1 - MathF.Exp(-rate * Time.DeltaTime));
        }
        else
        {
            target.Y = MathF.Max(Offset.Y + .58f, target.Y);
            if ((target - camera.Position).Length() > 10)
                camera.Position = target;
        }
        camera.Position = Vector3.Lerp(camera.Position, target, 1 - MathF.Exp(-rate * Time.DeltaTime));
    }
}

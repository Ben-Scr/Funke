using System;
using Funke;

public sealed class HarborCamera : EntityScript
{
    public Transform3D Bus = null!;
    public Entity Tower = null!;
    public float WidthAtStart = 32;
    private TowerDrop bridge = null!;
    private Vector3 direction;
    private Vector3 focus;
    private Camera3D lens = null!;
    private float timeAfterLanding;

    public override void OnStart()
    {
        lens = GetComponent<Camera3D>()!;
        focus = new Vector3(-1.6f, 3.65f, 0);
        direction = (Transform3D!.Position - focus) / 34f;
    }

    public override void OnUpdate()
    {
        // On a restart the camera can update before the tower script has been created.
        bridge ??= Tower.GetComponent<TowerDrop>()!;
        if (bridge == null) return;
        var pos = Bus.Position;
        if (bridge.Landed) timeAfterLanding += Time.DeltaTime;
        float close = Math.Clamp(timeAfterLanding / 1.35f, 0, 1);
        close = close * close * (3 - 2 * close);
        float follow = Math.Clamp((pos.X+10) / 15, 0, 1);
        float x = -1.6f + follow * 2.3f + close * Math.Max(0, pos.X - 1) * .75f;
        float y = 3.65f - close * 2.7f + Math.Clamp(pos.Y, -3.4f, 0) * .85f;
        focus = Vector3.Lerp(focus, new Vector3(x, y, 0), 1 - MathF.Exp(-6 * Time.DeltaTime));
        float shake = .18f * MathF.Sin(55 * timeAfterLanding) * MathF.Exp(-8 * timeAfterLanding);
        Transform3D!.Position = focus + direction * (34 - close * 9) + new Vector3(0, shake, 0);
        float height = Math.Max(18, WidthAtStart / Math.Max(.3f, Application.AspectRatio));
        lens.FieldOfView = 114.59156f * MathF.Atan(height / 68);
    }
}

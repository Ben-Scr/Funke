using System;
using Funke;

/// <summary>A strip of spikes across the road. It bursts every tyre that rolls over it, except those of the police.</summary>
public class SpikeStrip : EntityScript
{
    [ToolTip("Half of its length in metres.")] public float Half = 3.3f;
    public Vector3 At { get; private set; }
    private Vector3 m_Along;
    /// <summary>along: the direction of the road.</summary>
    public void Lay(Vector3 at, Vector3 along) { At = at; m_Along = along; if (Transform3D is { } t) { t.Position = at with { Y = Ground.Height(at) + 0.02f }; t.Rotation = new Vector3(0f, MathF.Atan2(-along.X, -along.Z) * Mathf.Rad2Deg, 0f); } }

    public override void OnUpdate()
    {
        Vector3 side = TownCar.Right(m_Along); float dt = Time.DeltaTime;
        foreach (CarBody c in CarBody.All)
        {
            if (!c.Entity.IsEnabled || c.Data is not { } d || CarEyes.Flat(c.Position, At) > 8f || !c.Level(At) || c.Kind is not (VehicleKind.Car or VehicleKind.Bike) || c.Damage is not { } damage || Dispatch.Current?.Of(c) is { Job: not Job.Round }) continue;
            float reach = 0.4f + c.Velocity.Length() * dt * 0.5f; for (int i = 0; i < 4; i++) { Vector3 w = c.Position + c.Forward * (i < 2 ? d.FrontAxle : d.RearAxle) + TownCar.Right(c.Forward) * (i % 2 == 0 ? -d.Track : d.Track) - At; if (MathF.Abs(Vector3.Dot(w, m_Along)) < reach && MathF.Abs(Vector3.Dot(w, side)) < Half) damage.Burst(i); }
        }
    }
}

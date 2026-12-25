using System;
using System.Collections.Generic;
using Funke;

/// <summary>Moves a person on foot. Whoever steers it, keys or a Citizen, only sets Wish and Running.</summary>
public class Walker : EntityScript
{
    public CharacterController3D? Body;
    [ToolTip("Metres per second.")] public float WalkSpeed = 2.9f, RunSpeed = 6.4f;
    public float Acceleration = 26f;

    /// <summary>Direction on the ground, up to length 1.</summary>
    public Vector3 Wish { get; set; }
    public bool Running { get; set; }
    /// <summary>Share of the speed that the ground, or the water, leaves them.</summary>
    public float Pace { get; set; } = 1f;
    public Vector3 Facing { get; set; } = new(0f, 0f, 1f);
    /// <summary>They look here while they walk somewhere else, for aiming.</summary>
    public Vector3? Eyes { get; set; }
    /// <summary>They stop at the edge of the water.</summary>
    public bool Dry { get; set; }
    public Vector3 Velocity => m_Velocity;
    /// <summary>A push that does not throw them over.</summary>
    public void Nudge(Vector3 v) { if (!Guided) m_Velocity += v; }
    public float Speed { get; private set; }
    /// <summary>Somebody else moves it, for sitting on things.</summary>
    public bool Held { get; set; }
    /// <summary>Another player moves it, see Friend.</summary>
    public bool Guided { get; set; }
    public void Guide(Vector3 at, Vector3 facing, Vector3 v, float speed) { if (Body != null) Body.GravityScale = 0f; if (Transform3D != null) Transform3D.Position = at; Facing = facing; m_Velocity = v; Speed = speed; }
    /// <summary>It slides over the ground and cannot walk.</summary>
    public bool Thrown { get; set; }
    public void Throw(Vector3 v) { if (Guided) return; Thrown = true; Held = false; Wish = Vector3.Zero; m_Velocity = v; }
    /// <summary>Everybody who is loaded right now.</summary>
    public static readonly List<Walker> All = new();
    [ResetOnPlay] private static void Forget() => All.Clear();
    private Vector3 m_Velocity;

    /// <summary>The way the person was turned in the scene is where it looks. After that only the picture turns, not the body.</summary>
    public override void OnStart()
    {
        All.Add(this);
        if (Transform3D == null || Transform3D.Rotation.Y == 0f) return;
        float yaw = Transform3D.Rotation.Y * Mathf.Deg2Rad; Facing = new Vector3(-MathF.Sin(yaw), 0f, -MathF.Cos(yaw)); Transform3D.Rotation = Vector3.Zero;
    }
    public override void OnDestroy() => All.Remove(this);
    public override void OnUpdate()
    {
        if (Body == null || Transform3D == null || Guided) return;
        if (Held) { Speed = 0f; m_Velocity = Vector3.Zero; return; }
        // Without ground below there is nothing to stand on yet.
        bool ground = TownLoader.Current?.Covers(Transform3D.Position) ?? true; Body.GravityScale = ground ? 1f : 0f; if (!ground) { Stop(); return; }
        if (Thrown) { m_Velocity = Vector3.MoveTowards(m_Velocity, Vector3.Zero, 13f * Time.DeltaTime); Body.Move(m_Velocity); Speed = 0f; return; }
        Vector3 wish = Wish; wish.Y = 0f; if (wish.Length() > 1f) wish = wish.Normalized(); if (Dry && wish.Length() > 0.05f && Deep(wish.Normalized() * 1.1f)) wish = Vector3.Zero;
        m_Velocity = Vector3.MoveTowards(m_Velocity, wish * ((Running ? RunSpeed : WalkSpeed) * Pace), Acceleration * Time.DeltaTime); Body.Move(m_Velocity);
        if (Eyes is { } eyes) Facing = eyes; else if (wish.Length() > 0.1f) Facing = wish.Normalized();
        Vector3 real = Body.Velocity; real.Y = 0f; Speed = Mathf.Min(real.Length(), m_Velocity.Length());
    }
    /// <summary>Is there deep water in this direction, and are they still on dry ground?</summary>
    private bool Deep(Vector3 way) { Vector3 at = Transform3D!.Position, to = at + way; return at.Y > Sea.Level - 0.2f && Sea.At(to) && Sea.Floor(new Vector3(to.X, at.Y + 1f, to.Z), 2.4f) < Sea.Level - 0.3f; }
    /// <summary>Puts the person somewhere else, standing still.</summary>
    public void Place(Vector3 at, Vector3 facing) { if (Transform3D != null) Transform3D.Position = at; Facing = facing; Stop(); }
    public void Stop() { Wish = m_Velocity = Vector3.Zero; Speed = 0f; Body?.Move(Vector3.Zero); }
}

using System;
using Funke;

/// <summary>Leads the camera ahead of the player, on foot or in a car, and glides over when one becomes the other.</summary>
public class CameraFollow : EntityScript
{
    public PixelCamera? View;
    [ToolTip("Seconds of movement that the camera looks ahead.")] public float Ahead = 0.5f;
    public float MostAhead = 14f, Smooth = 3f;
    [ToolTip("How fast the way to a new target is closed.")] public float Glide = 6f;
    [ToolTip("How fast a shake dies away.")] public float Calm = 7f;

    [Header("In the air")]
    [ToolTip("From this height in metres the picture takes in more of the town, and how much more, as a share.")] public float WideFrom = 13f;
    public float Wider = 0.36f;
    /// <summary>How much further the picture reaches than on the ground, 1 or more. Whatever appears out of sight counts with it.</summary>
    public static float Wide { get; private set; } = 1f;

    public static CameraFollow? Current { get; private set; }
    public Vector3 At { get; private set; }
    public Vector3 Velocity { get; private set; }
    /// <summary>The player was just put somewhere else in the town: people and cars may come along and appear in the picture.</summary>
    public bool Fresh => m_Fresh > 0f;
    private float m_Fresh;
    private Entity? m_Target;
    private Vector3 m_Lead, m_Rest;
    private float m_Shake, m_Time, m_Texel, m_Up;
    private bool m_High;
    [ResetOnPlay] private static void Forget() { Current = null; Wide = 1f; }
    public override void OnAwake() => Current = this;

    /// <summary>opening: radius of the hole in walls that hide the target; above: height over it where the hole begins.</summary>
    public void Follow(Entity target, float opening, float above, bool cut = false)
    {
        Vector3 to = target.Transform3D!.WorldPosition; if ((to - At).Length() > 40f) m_Fresh = 0.8f; m_Rest = cut ? Vector3.Zero : m_Rest + At - to; if (cut) { m_Lead = Vector3.Zero; m_Up = Mathf.Max(0f, to.Y - 0.5f); }
        m_Target = target; At = to; Velocity = Vector3.Zero; if (View != null) { View.Opening = opening; View.OpenAbove = above; }
    }
    /// <summary>strength: 1 moves the picture by about eight texels.</summary>
    public void Bump(float strength) => m_Shake = Mathf.Clamp(Mathf.Max(m_Shake, strength), 0f, 2.5f);

    public override void OnUpdate() { if (View == null) return; Move(View); View.Apply(); }

    private void Move(PixelCamera view)
    {
        if (m_Target?.Transform3D is not { } target) return;
        float dt = Time.DeltaTime; if (dt <= 0f) return;
        Vector3 at = target.WorldPosition, v = (at - At) / dt; if ((at - At).Length() > 40f) m_Fresh = 0.8f; else if (TownLoader.Current is { Ready: true }) m_Fresh -= dt;
        At = at; v.Y = 0f;
        if (v.Length() > 90f) { v = Vector3.Zero; m_Lead = Vector3.Zero; }         // put somewhere else
        Velocity = v; Vector3 lead = v * Ahead; if (lead.Length() > MostAhead) lead = lead.Normalized() * MostAhead;
        m_Lead = Vector3.Lerp(m_Lead, lead, 1f - MathF.Exp(-Smooth * dt)); m_Rest *= MathF.Exp(-Glide * dt); m_Rest.Y = 0f;
        // Something high up is seen further away from the camera than the ground below it: look there, but keep some of that ground in the picture.
        m_Up = Mathf.Lerp(m_Up, Mathf.Max(0f, at.Y - 0.5f), 1f - MathF.Exp(-6f * dt)); float yaw = view.Yaw * Mathf.Deg2Rad; Vector3 above = new Vector3(-MathF.Sin(yaw), 0f, -MathF.Cos(yaw)) * (m_Up * 0.78f / MathF.Tan(view.Pitch * Mathf.Deg2Rad));
        m_High = at.Y > (m_High ? WideFrom - 3f : WideFrom); Wide = Mathf.MoveTowards(Wide, m_High ? 1f + Wider : 1f, dt * 0.3f); if (m_Texel == 0f) m_Texel = view.Texel; view.Texel = m_Texel * Wide;
        view.Subject = at; view.Focus = new Vector3(at.X, 0f, at.Z) + above + m_Lead + m_Rest;
        m_Time += dt; m_Shake = Mathf.MoveTowards(m_Shake, 0f, Calm * dt * Mathf.Max(0.3f, m_Shake));
        view.Shake = new Vector3(MathF.Sin(m_Time * 71f), 0f, MathF.Sin(m_Time * 93f + 1f)) * (m_Shake * 0.5f * GameSettings.Shake);
    }
}

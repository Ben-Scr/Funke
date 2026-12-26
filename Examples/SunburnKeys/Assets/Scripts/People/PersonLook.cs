using System;
using System.Collections.Generic;
using Funke;

/// <summary>What is seen of a person: the clip that fits the speed, few pictures a second and few directions, like drawn sprites.</summary>
public class PersonLook : EntityScript
{
    public Walker? Walker;
    public Entity? Visual;
    [ToolTip("Head, top, legs, feet and what is in the hand. All play the same clip, except while the arms do something else.")] public List<SkinnedMeshRenderer> Parts = new();
    [ToolTip("Pictures a second of the clips.")] public float Pictures = 14f;
    [ToolTip("Directions the person is drawn in.")] public int Directions = 16;
    [ToolTip("Speeds at which the feet of the clips do not slide.")] public float WalkClip = 2.3f, RunClip = 5.2f;
    public bool Steps = true;

    /// <summary>Moves the picture away from the body, for a step into a car.</summary>
    public Vector3 Offset { get; set; }
    /// <summary>In deep water: other clips, and nothing in the hands. Lift is how far the picture is above the body.</summary>
    public bool Swims { get; set; }
    public float Lift { get; set; }
    /// <summary>Runs with the arms in the air.</summary>
    public bool Panics { get; set; }
    /// <summary>Shows a clip instead of standing, walking and running. once: it stops at its last picture.</summary>
    public void Act(string clip, bool once = false) { if (m_Act != clip) m_Time = 0f; m_Act = clip; m_Once = once; }
    public void Done() => m_Act = "";
    /// <summary>What is shown right now, for the others in a room, and every strike with its seconds.</summary>
    public string Acts => m_Act; public bool ActsOnce => m_Once; public string Holds => m_Hold;
    public event Action<string, float>? Struck;
    /// <summary>Head and top show this while the legs walk. Nothing: they walk along.</summary>
    public void Hold(string clip) => m_Hold = clip;
    /// <summary>The same once, on top of everything: a punch, a shot. seconds: stretches it to this time.</summary>
    public void Strike(string clip, float seconds = 0f) { m_Strike = clip; m_StrikeTime = 0f; m_StrikePace = seconds > 0f ? Seconds(clip) / seconds : 1f; Struck?.Invoke(clip, seconds); }
    public float Seconds(string clip) => Parts.Count > 0 ? Mathf.Max(Parts[0].GetClipLength(clip), 0.05f) : 0.3f;
    private string m_Clip = "", m_Act = "", m_Hold = "", m_Strike = "";
    private float m_StrikeTime, m_StrikePace = 1f;
    private bool m_Once;
    private float m_Time, m_Yaw;
    private int m_Foot;

    public override void OnUpdate()
    {
        if (Walker == null || Parts.Count == 0 || Transform3D == null || Visual?.Transform3D is not { } look) return;
        float dt = Time.DeltaTime, v = Offset != Vector3.Zero ? WalkClip : Walker.Speed; string clip = m_Act != "" ? m_Act : Swims ? v < 0.25f ? "Tread" : "Swim" : v < 0.25f ? "Idle" : v < 4.2f ? "Walk" : Panics ? "Panic" : "Run"; bool goes = m_Act == "" && clip is not ("Idle" or "Tread");
        if (clip != m_Clip) { m_Clip = clip; m_Time = 0f; m_Foot = 0; }
        float length = Mathf.Max(Parts[0].GetClipLength(clip), 0.1f); m_Time += dt * (!goes ? 1f : v / (clip == "Walk" ? WalkClip : clip == "Swim" ? 1.7f : RunClip) * (Vector3.Dot(Walker.Velocity, Walker.Facing) < -0.3f ? -1f : 1f)); if (m_Once && m_Act != "") m_Time = MathF.Min(m_Time, length - 0.5f / Pictures);
        float picture = (MathF.Floor(m_Time * Pictures) / Pictures % length + length) % length, arms = picture; string above = clip;
        if (m_Act == "" && m_Strike != "") { above = m_Strike; float all = Seconds(m_Strike); arms = MathF.Min(MathF.Floor(m_StrikeTime * 2f * Pictures) / (2f * Pictures), all - 0.01f); if ((m_StrikeTime += dt * m_StrikePace) >= all) m_Strike = ""; }
        else if (m_Act == "" && m_Hold != "" && !Swims) { above = m_Hold; float all = Seconds(m_Hold); arms = MathF.Floor(Time.ElapsedTime * Pictures) / Pictures % all; }
        for (int i = 0; i < Parts.Count; i++) { SkinnedMeshRenderer p = Parts[i]; bool legs = i is 2 or 3; string c = legs ? clip : above; p.Speed = 0f; if (p.Clip != c) p.Play(c, 0f); p.Time = legs ? picture : arms; }
        if (Steps && goes && (int)(m_Time / length * 2f) is var foot && foot != m_Foot) { m_Foot = foot; Sfx.Play(Swims ? "Swim" : TownLoader.Current?.Town?.SoilAt(Transform3D.Position) is Soil.Grass or Soil.Sand ? "StepSoft" : "Step", clip == "Walk" ? 0.16f : 0.3f); }

        float yaw = MathF.Atan2(-Walker.Facing.X, -Walker.Facing.Z) * Mathf.Rad2Deg; m_Yaw += MathF.IEEERemainder(yaw - m_Yaw, 360f) * (1f - MathF.Exp(-16f * dt));
        Vector3 at = Transform3D.Position + Offset; if (PixelCamera.Current is { } camera) at = camera.Snap(at); at.Y += Lift;
        look.LocalPosition = at - Transform3D.Position; look.LocalRotation = Quaternion.Euler(0f, MathF.Round(m_Yaw * Directions / 360f) * 360f / Directions, 0f);
    }
}

using System;
using Funke;

/// <summary>In water that is too deep to stand in, somebody swims. An invisible floor, see the layer Water, carries them just below the surface; the picture is lifted up to it.</summary>
public class Swimmer : EntityScript
{
    public Walker? Walker;
    public PersonLook? Look;
    public Arms? Arms;
    [ToolTip("Metres of water that somebody can still stand in.")] public float Deep = 0.6f;
    [ToolTip("Share of the walking and running speed that is left.")] public float Pace = 0.5f;
    [ToolTip("Metres that they pull themselves up, onto a jetty for example, and the seconds it takes.")] public float Climbs = 1.6f, After = 0.35f;
    public bool Swims { get; private set; }
    private float m_Push;

    public override void OnEnable() => Set(false);
    private void Set(bool on) { Swims = on; m_Push = 0f; if (Look != null) { Look.Swims = on; Look.Lift = 0f; } if (Arms != null) { Arms.Wet = on; if (on) Arms.Raise(false); } if (Walker != null) Walker.Pace = 1f; }

    public override void OnUpdate()
    {
        if (Walker == null || Look == null || Transform3D == null) return;
        Vector3 at = Transform3D.Position; float under = Sea.Level - at.Y; bool on = under > (Swims ? Deep - 0.15f : Deep) && under < 6f;
        if (on != Swims) { Set(on); if (on) { Vector3 top = new(at.X, Sea.Level, at.Z); Effects.Play("Splash", top, Vector3.Up, 12); Sfx.Play("Splash", 0.5f, top); } }
        if (!on) { Walker.Pace = under > 0.05f ? Mathf.Lerp(1f, 0.62f, under / Deep) : 1f; return; }
        Look.Lift = under; if (Walker.Guided) return; Walker.Pace = Pace; Walker.Nudge(Sea.Back(at) * (2f * Time.DeltaTime));
        bool pushes = !Walker.Thrown && Walker.Wish.Length() > 0.4f && Walker.Speed < 0.5f; m_Push = pushes ? m_Push + Time.DeltaTime : 0f; if (m_Push < After) return;
        m_Push = 0f; Vector3 way = Walker.Wish; way.Y = 0f; way = way.Normalized(); Vector3 to = at + way * 0.8f; float deck = Sea.Floor(new Vector3(to.X, at.Y + Climbs + 0.6f, to.Z), Climbs + 0.6f);
        if (deck > Sea.Level && deck < at.Y + Climbs) { Walker.Place(new Vector3(to.X, deck + 0.05f, to.Z), way); Effects.Play("Splash", to, Vector3.Up, 5); }
    }
}

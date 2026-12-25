using Funke;

/// <summary>Shows the state of the lights of the nearest junction.</summary>
public class SignalLamp : EntityScript
{
    public MeshRenderer? Head;
    [ToolTip("0 straight on, 1 turning left, 2 the side road.")] public int Group;
    private int m_Junction = -1; private Lamp? m_Shown;
    public override void OnUpdate()
    {
        if (Signals.Current is not { } s || Head == null || Transform3D == null) return;
        if (m_Junction < 0) m_Junction = s.Nearest(Transform3D.WorldPosition);
        Lamp now = s.State(m_Junction, Group); if (now == m_Shown) return;
        m_Shown = now; Head.InstanceValues.SetVector("own", new Vector4(now == Lamp.Red ? 1f : now == Lamp.Yellow ? 2f : 4f, 0f, 0f, 0f));
    }
}

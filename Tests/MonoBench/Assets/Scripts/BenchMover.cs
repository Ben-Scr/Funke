using System.Diagnostics;
using Funke;

// QAL-021: one of N entities whose per-frame OnUpdate the engine dispatches. The first and the last mover of a
// frame take a timestamp, so (Last - First) / (N - 1) is the cost of one dispatched script update.
public class BenchMover : EntityScript
{
    // 0 = empty update (dispatch only), 1 = also read and write Transform2D.Position through the engine.
    internal static int s_Mode;
    internal static int s_Expected;
    internal static int s_Count;
    internal static long s_First, s_Last;

    private Transform2D? m_Transform;
    private float m_Phase;

    public override void OnStart() => m_Transform = Entity.Transform2D;

    public override void OnUpdate()
    {
        int index = ++s_Count;
        if (index == 1) s_First = Stopwatch.GetTimestamp();

        if (s_Mode == 1 && m_Transform != null)
        {
            Vector2 position = m_Transform.Position;
            position.X += 0.0001f;
            m_Transform.Position = position;
        }
        else
        {
            m_Phase += 0.01f;
        }

        if (index == s_Expected) s_Last = Stopwatch.GetTimestamp();
    }
}

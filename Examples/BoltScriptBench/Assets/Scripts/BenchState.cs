using Funke;

namespace BoltScriptBench;

public struct BenchMotion : Funke.Components.IComponent
{
    public float X, Y, VelocityX, VelocityY;
}

public class BenchState : Component
{
    public int Count;
    public int Mode;
    public bool Ready;
    public bool Requested;
    public bool Valid;
    public long CreateTicks;
    public long RecordTicks;
    public long PlaybackTicks;
    public long MoveTicks;
    public long ReadTicks;
    public long DestroyTicks;
}

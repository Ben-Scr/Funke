using Funke;

// A script that another script references through a serialized field.
public sealed class RefTarget : EntityScript
{
    public int Id;
}

// Holds a serialized reference to a RefTarget on another entity and records what OnAwake saw.
public sealed class RefHolder : EntityScript
{
    public RefTarget? Target;
    public bool SawTargetInAwake;
    public int TargetIdInAwake = -1;

    public override void OnAwake()
    {
        SawTargetInAwake = Target != null;
        TargetIdInAwake = Target?.Id ?? -1;
    }
}

// Records how many probes were awake when each one started.
public sealed class OrderProbe : EntityScript
{
    private static int s_Awake;

    public int Id;
    public OrderProbe? Next;
    public int NextIdInAwake = -1;
    public int AwakeCalls;
    public int StartCalls;
    public int AwakeInStart;

    public override void OnAwake()
    {
        s_Awake++;
        AwakeCalls++;
        NextIdInAwake = Next?.Id ?? -1;
    }

    public override void OnStart()
    {
        StartCalls++;
        AwakeInStart = s_Awake;
    }

    public override void OnDestroy() => s_Awake--;
}

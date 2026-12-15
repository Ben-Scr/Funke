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

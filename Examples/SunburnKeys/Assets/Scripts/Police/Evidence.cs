using System.Collections.Generic;
using Funke;

/// <summary>The weapons that were taken away at an arrest. They lie in the weapon store of the station until somebody gets them back.</summary>
public static class Evidence
{
    public static readonly List<Arms.Owned> Kept = new();
    [ResetOnPlay] public static void Forget() => Kept.Clear();
    public static void Take(Arms? from)
    {
        if (from == null) return;
        foreach (Arms.Owned o in from.All) if (Kept.Find(k => k.Data == o.Data) is { } same) same.Spare += o.Loaded + o.Spare; else Kept.Add(new Arms.Owned { Data = o.Data, Loaded = o.Loaded, Spare = o.Spare });
        from.Empty();
    }
    public static void GiveBack(Arms to) { foreach (Arms.Owned o in Kept) to.Give(o.Data, o.Loaded + o.Spare); Kept.Clear(); }
}

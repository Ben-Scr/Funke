using Funke;

/// <summary>The shelf in the weapon store of the station. Whoever gets this far has their weapons back.</summary>
public class EvidenceLocker : Usable
{
    public EvidenceLocker() { Reach = 2.2f; }
    public override string Label => Evidence.Kept.Count > 0 ? "TAKE YOUR WEAPONS BACK" : "";
    public override void Use() { if (Player.Current?.Arms is not { } arms) return; int n = Evidence.Kept.Count; Evidence.GiveBack(arms); Sfx.Play("Reload", 0.7f); Screens.Current?.Say(n == 1 ? "YOUR WEAPON IS YOURS AGAIN" : $"{n} WEAPONS ARE YOURS AGAIN"); }
}

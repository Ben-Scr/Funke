using System.Collections.Generic;
using Funke;

/// <summary>Where one buys something. With a keeper, somebody has to be there to serve.</summary>
public class Counter : Usable
{
    public ShopData? Shop;
    public StandingPlace? Keeper;
    [ToolTip("Seconds until there is money in the till again.")] public float FullAfter = 240f;
    private static readonly Dictionary<ShopData, float> s_Robbed = new();
    private static readonly List<Counter> s_Counters = new();
    [ResetOnPlay] private static void Forget() { s_Robbed.Clear(); s_Counters.Clear(); }

    public override void OnEnable() { base.OnEnable(); s_Counters.Add(this); }
    public override void OnDisable() { base.OnDisable(); s_Counters.Remove(this); }
    public override void OnDestroy() { base.OnDestroy(); s_Counters.Remove(this); }
    /// <summary>The counter that somebody works at.</summary>
    public static Counter? Of(Citizen c) => s_Counters.Find(k => k.Keeper != null && k.Keeper.Person == c);
    public bool Served => Keeper == null || Keeper.Person is { Doing: Doing.Stay };
    public override string Label => Shop == null || PlayerArms.Current is { Aims: true } ? "" : Served ? Shop.Title : "NOBODY SERVES";
    public override void Use() { if (Shop != null && Served) Screens.Current?.Enter(this); }

    /// <summary>The shopkeeper empties the till and hides.</summary>
    public void Rob()
    {
        if (Shop == null || Keeper?.Person is not { } c || Player.Current is not { } p) return;
        bool empty = s_Robbed.TryGetValue(Shop, out float at) && Time.ElapsedTime < at + FullAfter; s_Robbed[Shop] = empty ? at : Time.ElapsedTime; c.Broke = true;
        Speech.Say(c.Body?.Entity, empty ? "IT'S EMPTY! I SWEAR!" : "OKAY! TAKE IT ALL!", 2.6f); if (!empty) CashDrops.Current?.Drop(At, Shop.TillLeast + (int)(Dice.Roll() * (Shop.TillMost - Shop.TillLeast)));
        c.Free(); c.Danger = p.Position; c.Doing = Doing.Cower; c.Left = 14f; c.Next = f => { f.Broke = false; f.Stay(float.MaxValue, "", TownPeople.Current!.Errand); }; c.Picture?.Act("Cower"); Crimes.Happen(Crime.Robbery, At, this); Alarm.Raise(Fright.Theft, At, 12f);
    }
}

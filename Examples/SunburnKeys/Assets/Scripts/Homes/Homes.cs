using System;
using System.Collections.Generic;
using Funke;

/// <summary>Which safe houses belong to the player.</summary>
public static class Homes
{
    private static readonly HashSet<string> s_Own = new();
    public static event Action? Changed;
    [ResetOnPlay] private static void Forget() { s_Own.Clear(); Changed = null; }
    public static IEnumerable<string> Own => s_Own;
    public static List<HomeRow> All => TownLoader.Current?.Town?.Homes ?? new();
    public static bool Has(HomeRow h) => h.Price <= 0 || s_Own.Contains(h.Id);
    public static void Take(string id) { if (s_Own.Add(id)) Changed?.Invoke(); }
    public static bool Buy(HomeRow h) { if (Has(h) || Wallet.Current?.Pay(h.Price) != true) return false; Take(h.Id); return true; }
    /// <summary>The safe house whose door is near by.</summary>
    public static HomeRow? At(Vector3 p, float within = 12f) { HomeRow? best = null; foreach (HomeRow h in All) if (CarEyes.Flat(new Vector3(h.X, 0f, h.Z), p) is var d && d < within) { within = d; best = h; } return best; }
}

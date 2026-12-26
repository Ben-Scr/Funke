using System;
using System.Collections.Generic;
using Funke;

/// <summary>The way to the others: rooms.js in the web page around the game knows the rooms and carries the lines. Outside a browser there is nobody.</summary>
public static class PartyLink
{
    public readonly record struct OpenRoom(string Code, int People, string Name);

    /// <summary>Why there are no rooms here, or nothing.</summary>
    public static string Problem => OperatingSystem.IsBrowser() ? WebPage.Get("sunburnNoRooms").ToUpperInvariant() : "ROOMS ARE PART OF THE WEB VERSION";
    /// <summary>The room that the player is in, or nothing.</summary>
    public static string Code { get; private set; } = "";
    public static string Me { get; private set; } = "";
    public static List<OpenRoom> Rooms { get; } = new();
    private static string s_Rooms = "";
    [ResetOnPlay] private static void Forget() { Code = Me = s_Rooms = ""; Rooms.Clear(); }

    /// <summary>Asks the page for a room. An empty code opens a new one with this name.</summary>
    public static void Join(string code, string name) => WebPage.Set("sunburnJoin", $"{code}\t{name}");
    public static void Leave() { WebPage.Set("sunburnJoin", "\t"); Code = ""; }
    public static void Tell(string state) => WebPage.Set("sunburnState", state);
    public static void Clothes(string line) => WebPage.Set("sunburnClothes", line);

    public static void Tick()
    {
        Code = WebPage.Get("sunburnRoom"); Me = WebPage.Get("sunburnMe"); string all = WebPage.Get("sunburnRooms"); if (all == s_Rooms) return; s_Rooms = all; Rooms.Clear();
        foreach (string line in all.Split('\n')) if (line.Split('\t') is { Length: 3 } p && int.TryParse(p[1], out int n) && Rooms.Count < 12) Rooms.Add(new OpenRoom(p[0], n, PartyState.Clean(p[2], 24)));
    }
    /// <summary>Everybody else in the room: who, what they do, what they wear.</summary>
    public static IEnumerable<(string Who, string State, string Clothes)> Others() { foreach (string line in WebPage.Get("sunburnOthers").Split('\n')) if (line.Split('\t') is { Length: 3 } p && p[0] != "") yield return (p[0], p[1], p[2]); }
}

using Funke;

/// <summary>The police radio: short lines at the lower edge that tell the player what the police know, and the crackle before them.</summary>
public static class Radio
{
    private static float s_Last;
    [ResetOnPlay] private static void Forget() => s_Last = -99f;
    private static string Place(Vector3 at) => TownLoader.Current?.Town?.DistrictAt(at) ?? "THE COAST";
    private static void Say(string line, float seconds, bool now = false) { if (!now && Time.ElapsedTime - s_Last < 5f) return; s_Last = Time.ElapsedTime; Sfx.Play("Radio", 0.45f); Screens.Current?.Say("POLICE RADIO: " + line, seconds); }

    public static void Crime(Crimes.Deed d, bool seen, bool more) => Say(d.Looks is { KnowsCar: false, KnowsShirt: false } ? $"{d.Name}, {Place(d.At)}" : $"{d.Name}, {Place(d.At)}. {d.Looks.Words}", 4.5f, more);
    public static void Lost() { if (Wanted.Current is { } w) Say($"LOST THEM. LOOKING FOR: {w.Looks.Words}", 4.5f, true); }
    public static void Over() => Say($"CALL IT OFF. KEEP AN EYE ON {Place(Wanted.Current?.Last ?? Vector3.Zero)}", 4.5f, true);
    public static void Alarm(string place) => Say($"ALARM AT {place}", 4f, true);
    public static void Down() => Say("THE HELICOPTER IS DOWN! I REPEAT, IT IS DOWN", 4.5f, true);
    public static void Help(string who) => Say($"{who} ON THE WAY", 3.5f, true);
}

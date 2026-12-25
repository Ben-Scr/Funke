using System.Collections.Generic;
using System.Linq;
using Funke;

/// <summary>Tests: what the people of the town are doing.</summary>
public static class PeopleCommands
{
    [DevCommand("people.tell")] public static void Tell()
    {
        if (TownPeople.Current is not { } t) return;
        Log.Info($"[Test] {t.All.Count} people, {t.All.Count(c => c.Body != null)} seen: {string.Join(", ", t.All.GroupBy(c => c.Doing).Select(g => $"{g.Key} {g.Count()}"))}");
    }
    [DevCommand("fright")] public static void Scare(string within) { if (Player.Current is { } p) Alarm.Raise(Fright.Hurt, p.Position, float.Parse(within)); }
}

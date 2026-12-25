using System.Collections.Generic;
using Funke;

/// <summary>Chance for everything that need not be the same in every game.</summary>
public static class Dice
{
    private static Random s_Random = new(2024u);
    [ResetOnPlay] private static void Forget() => s_Random = new Random(2024u);
    /// <summary>0 to 1.</summary>
    public static float Roll() => s_Random.NextFloat();
    public static bool Chance(float share) => s_Random.NextFloat() < share;
    public static T Pick<T>(IReadOnlyList<T> of) => of[s_Random.NextInt(0, of.Count)];
}

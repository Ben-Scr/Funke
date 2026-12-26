using System;
using Funke;

public enum TownMood { Mixed, Timid, Wild }

/// <summary>What is switched on in the mod menu. It lasts until the game is closed.</summary>
public static class Mods
{
    public static event Action? Changed;
    /// <summary>How fast the game runs, 1 is normal.</summary>
    public static float Pace { get; private set; } = 1f;
    public static bool HudOff { get; private set; }
    /// <summary>The temper of everybody in town.</summary>
    public static TownMood Mood { get; private set; }
    /// <summary>The player cannot be hurt, and their car neither.</summary>
    public static bool Safe { get; private set; }
    public static bool Endless { get; private set; }
    /// <summary>Nobody calls the police, and nobody comes.</summary>
    public static bool NoPolice { get; private set; }
    /// <summary>Shows above every officer what they know.</summary>
    public static bool ShowKnown { get; private set; }
    public static void SetNoPolice(bool on) { NoPolice = on; if (on) Wanted.Current?.Clear(); Changed?.Invoke(); }
    public static void SetShowKnown(bool on) { ShowKnown = on; Changed?.Invoke(); }
    public static void SetMood(TownMood m) { Mood = m; Changed?.Invoke(); }
    public static void SetSafe(bool on) { Safe = on; Changed?.Invoke(); }
    public static void SetEndless(bool on) { Endless = on; Changed?.Invoke(); }
    public static void SetPace(float v) { Pace = v; GameTime.Apply(); Changed?.Invoke(); }
    public static void SetHudOff(bool on) { HudOff = on; Changed?.Invoke(); }
    [ResetOnPlay] public static void Reset() { Pace = 1f; HudOff = Safe = Endless = NoPolice = ShowKnown = false; Mood = TownMood.Mixed; Weather.Hold(null); GameTime.Apply(); Changed?.Invoke(); }
}

/// <summary>The one place that sets how fast time goes. Pause stops it, whatever else is on; with others in the room it always goes on.</summary>
public static class GameTime
{
    private static bool s_Paused;
    private static float s_Slow = 1f;
    [ResetOnPlay] private static void Forget() { s_Paused = false; s_Slow = 1f; }
    public static void Pause(bool on) { s_Paused = on; Apply(); }
    /// <summary>While something has to be chosen quickly, such as a weapon.</summary>
    public static void Slow(float share) { s_Slow = share; Apply(); }
    public static void Apply() => Time.TimeScale = Party.On ? 1f : s_Paused ? 0f : s_Slow * Mods.Pace;
}

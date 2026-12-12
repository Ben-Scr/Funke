namespace Funke;

/// <summary>A kind of touch feedback; the phone picks the matching vibration.</summary>
public enum HapticFeedback
{
    /// <summary>A light tap, e.g. pressing a button.</summary>
    Tap = 0,
    /// <summary>A switch or check box turned on.</summary>
    ToggleOn = 1,
    /// <summary>A switch or check box turned off.</summary>
    ToggleOff = 2,
    /// <summary>Something completed successfully (all tasks done, saved).</summary>
    Confirm = 3,
    /// <summary>An action was refused or failed.</summary>
    Reject = 4,
    /// <summary>A very light tick, e.g. a slider or picker passing a step.</summary>
    Tick = 5,
    /// <summary>A long press was recognized.</summary>
    LongPress = 6,
}

/// <summary>
/// Touch feedback (short vibrations) through the phone's own haptic effects. Android: follows the user's system
/// "touch feedback" setting and needs no permission or build option; newer effects fall back on older versions.
/// Elsewhere a no-op. Safe to call every time something is tapped.
/// </summary>
public static class Haptics
{
    internal const string JavaClass = "dev.funke.player.FunkeHaptics";

    /// <summary>App-level switch, e.g. for a "Vibration" setting. On by default.</summary>
    public static bool Enabled { get; set; } = true;

    /// <summary>True where haptic feedback exists (Android builds).</summary>
    public static bool IsSupported => AndroidBridge.IsAvailable;

    public static void Play(HapticFeedback feedback = HapticFeedback.Tap)
    {
        if (Enabled && IsSupported)
            AndroidBridge.TryCall(JavaClass, "perform", Name(feedback), out _);
    }

    internal static string Name(HapticFeedback feedback) => feedback switch
    {
        HapticFeedback.ToggleOn => "toggleOn",
        HapticFeedback.ToggleOff => "toggleOff",
        HapticFeedback.Confirm => "confirm",
        HapticFeedback.Reject => "reject",
        HapticFeedback.Tick => "tick",
        HapticFeedback.LongPress => "longPress",
        _ => "tap",
    };
}

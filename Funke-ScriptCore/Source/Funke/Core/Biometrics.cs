using System;
using System.Collections.Generic;

namespace Funke;

/// <summary>Whether <see cref="Biometrics.Authenticate"/> can work on this phone.</summary>
public enum BiometricStatus
{
    /// <summary>A fingerprint or face is set up.</summary>
    Available = 0,
    /// <summary>The hardware exists but nothing is enrolled; the device PIN still works where allowed.</summary>
    NotEnrolled = 1,
    /// <summary>No fingerprint reader or face unlock.</summary>
    NoHardware = 2,
    /// <summary>The hardware is busy or broken right now.</summary>
    Unavailable = 3,
    /// <summary>The build lacks the Android option <c>biometrics</c> (USE_BIOMETRIC).</summary>
    NotDeclared = 4,
    /// <summary>Not an Android 9+ build.</summary>
    Unsupported = 5,
}

/// <summary>How a biometric prompt ended.</summary>
public enum BiometricResult
{
    /// <summary>The user proved it is them.</summary>
    Succeeded = 0,
    /// <summary>The user closed the prompt (cancel button, back, or the prompt timed out).</summary>
    Canceled = 1,
    /// <summary>Too many failed attempts; biometrics are locked for a while (or until the device PIN is entered).</summary>
    LockedOut = 2,
    /// <summary>Any other error; logged.</summary>
    Failed = 3,
}

/// <summary>
/// The system fingerprint / face prompt, e.g. to lock a journal or health app. Android 9+: needs the build option
/// <c>biometrics</c>. The app never sees biometric data, only whether the check passed. Elsewhere
/// <see cref="Status"/> is <see cref="BiometricStatus.Unsupported"/> and <see cref="Authenticate"/> returns false.
/// </summary>
public static class Biometrics
{
    internal const string JavaClass = "dev.funke.player.FunkeBiometrics";

    public static BiometricStatus Status => ParseStatus(PlatformRequests.Call(JavaClass, "status"));

    /// <summary>
    /// Shows the prompt. With <paramref name="allowDeviceCredential"/> the user may enter the device PIN, pattern or
    /// password instead (Android 10+), which also works without an enrolled finger. <paramref name="onDone"/> runs on
    /// the main thread; returns false (and never calls back) when the prompt could not open.
    /// </summary>
    public static bool Authenticate(string title, Action<BiometricResult> onDone, string? subtitle = null,
        bool allowDeviceCredential = true, string? cancelLabel = null)
    {
        if (string.IsNullOrWhiteSpace(title)) throw new ArgumentException("The prompt needs a title.", nameof(title));
        if (onDone == null) throw new ArgumentNullException(nameof(onDone));
        if (!PlatformRequests.IsAvailable) return false;
        var args = new Dictionary<string, object?>
        {
            ["title"] = title, ["subtitle"] = subtitle ?? "", ["cancel"] = cancelLabel ?? "",
            ["allowDeviceCredential"] = allowDeviceCredential,
        };
        return PlatformRequests.Start("Biometrics", JavaClass, "authenticate", args, result => onDone(ParseResult(PlatformRequests.Status(result))));
    }

    internal static BiometricStatus ParseStatus(string? value) => value switch
    {
        "available" => BiometricStatus.Available,
        "notEnrolled" => BiometricStatus.NotEnrolled,
        "noHardware" => BiometricStatus.NoHardware,
        "unavailable" => BiometricStatus.Unavailable,
        "notDeclared" => BiometricStatus.NotDeclared,
        _ => BiometricStatus.Unsupported,
    };

    internal static BiometricResult ParseResult(string status) => status switch
    {
        "succeeded" => BiometricResult.Succeeded,
        "canceled" => BiometricResult.Canceled,
        "lockedOut" => BiometricResult.LockedOut,
        _ => BiometricResult.Failed,
    };
}

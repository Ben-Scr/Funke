using System;
using System.Collections.Generic;

namespace Funke;

/// <summary>How a <see cref="TextToSpeech.Speak"/> utterance ended.</summary>
public enum SpeechResult
{
    /// <summary>Spoken to the end.</summary>
    Done = 0,
    /// <summary>Cut off by <see cref="TextToSpeech.Stop"/> or a newer utterance that did not queue.</summary>
    Stopped = 1,
    /// <summary>The phone has no voice for the requested language (the user can install one in the system settings).</summary>
    LanguageMissing = 2,
    /// <summary>No speech engine or another error; logged.</summary>
    Failed = 3,
}

/// <summary>
/// Reads text aloud with the phone's speech engine and voices (offline once a voice is installed). Android: no
/// permission or build option needed. Elsewhere <see cref="Speak"/> returns false.
/// </summary>
public static class TextToSpeech
{
    internal const string JavaClass = "dev.funke.player.FunkeSpeech";

    /// <summary>True where speech output exists (Android builds).</summary>
    public static bool IsSupported => PlatformRequests.IsAvailable;

    /// <summary>
    /// Speaks <paramref name="text"/> (up to about 4000 characters). <paramref name="language"/> is a BCP 47 tag such
    /// as "de-DE" (the phone's language when null); <paramref name="rate"/> and <paramref name="pitch"/> scale around 1.
    /// Without <paramref name="queue"/> it interrupts what is being spoken. <paramref name="onDone"/>, when given, runs
    /// on the main thread once the utterance ends. Returns false when speech is unavailable.
    /// </summary>
    public static bool Speak(string text, string? language = null, float rate = 1f, float pitch = 1f, bool queue = false,
        Action<SpeechResult>? onDone = null)
    {
        if (string.IsNullOrWhiteSpace(text)) throw new ArgumentException("Nothing to say.", nameof(text));
        if (!(rate > 0) || !(pitch > 0)) throw new ArgumentOutOfRangeException(rate > 0 ? nameof(pitch) : nameof(rate), "Rate and pitch must be positive.");
        if (!IsSupported) return false;
        var args = new Dictionary<string, object?>
        {
            ["text"] = text, ["language"] = language ?? "", ["rate"] = rate, ["pitch"] = pitch, ["queue"] = queue,
        };
        return PlatformRequests.Start("TextToSpeech", JavaClass, "speak", args, result =>
        {
            PlatformRequests.WarnIfError("TextToSpeech", result);
            onDone?.Invoke(ParseResult(PlatformRequests.Status(result)));
        });
    }

    /// <summary>Stops speaking and drops queued utterances (their callbacks get <see cref="SpeechResult.Stopped"/>).</summary>
    public static void Stop() => PlatformRequests.Call(JavaClass, "stop");

    /// <summary>True while something is being spoken or waits for the engine.</summary>
    public static bool IsSpeaking => PlatformRequests.Call(JavaClass, "isSpeaking") == "1";

    internal static SpeechResult ParseResult(string status) => status switch
    {
        "done" => SpeechResult.Done,
        "stopped" => SpeechResult.Stopped,
        "noLanguage" => SpeechResult.LanguageMissing,
        _ => SpeechResult.Failed,
    };
}

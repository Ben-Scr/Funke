using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text.Json;
using System.Threading;

namespace Funke;

/// <summary>
/// Asynchronous calls into the player's Java code (share, pickers, camera, location, biometrics, speech, web view).
/// The argument is "&lt;id&gt;\n&lt;json&gt;"; Java answers "ok" when the request started and later sends
/// "&lt;id&gt;\n{"status": ...}" on <see cref="Channel"/>, which runs the request's callback on the main thread.
/// </summary>
internal static class PlatformRequests
{
    internal const string Channel = "funke.requests";

    private static int s_NextId;

    /// <summary>Tests: stands in for Java (class, method, argument) -> answer or null; also makes the features available.</summary>
    internal static Func<string, string, string, string?>? CallOverride;

    internal static bool IsAvailable => CallOverride != null || AndroidBridge.IsAvailable;

    /// <summary>A synchronous call: Java's answer, or null when it failed or off Android.</summary>
    internal static string? Call(string javaClass, string method, string argument = "")
    {
        if (CallOverride != null) return CallOverride(javaClass, method, argument);
        if (!AndroidBridge.IsAvailable) return null;
        return AndroidBridge.TryCall(javaClass, method, argument, out string answer) ? answer : null;
    }

    /// <summary>
    /// Starts a request; <paramref name="onDone"/> gets Java's answer object later. False (and no callback) when Java
    /// refused it, with the reason logged under <paramref name="feature"/>.
    /// </summary>
    internal static bool Start(string feature, string javaClass, string method, Dictionary<string, object?> args, Action<JsonElement> onDone)
    {
        if (!IsAvailable) return false;
        int id = Interlocked.Increment(ref s_NextId);
        Action<string>? handler = null;
        handler = message =>
        {
            if (!TryParseAnswer(message, out int answerId, out JsonElement result) || answerId != id) return;
            AndroidBridge.Unsubscribe(Channel, handler!);
            onDone(result);
        };
        AndroidBridge.Subscribe(Channel, handler);
        string? answer = Call(javaClass, method, id.ToString(CultureInfo.InvariantCulture) + "\n" + JsonSerializer.Serialize(args));
        if (answer == "ok") return true;
        AndroidBridge.Unsubscribe(Channel, handler);
        string reason = Reason(answer);
        Log.Warn($"[{feature}] Not started: {reason}" + reason switch
        {
            "notDeclared" => ". The Android build lacks the permission; set the build profile option (location / biometrics).",
            "noInternetPermission" => ". Add INTERNET to the Android build option permissions.",
            _ => "",
        });
        return false;
    }

    internal static string Reason(string? answer) => answer switch
    {
        null => "the Java call failed (see logcat)",
        _ when answer.StartsWith("error:", StringComparison.Ordinal) => answer.Substring(6),
        _ => answer,
    };

    internal static bool TryParseAnswer(string message, out int id, out JsonElement result)
    {
        id = 0;
        result = default;
        int newline = message.IndexOf('\n');
        if (newline <= 0 || !int.TryParse(message.AsSpan(0, newline), NumberStyles.Integer, CultureInfo.InvariantCulture, out id))
            return false;
        try
        {
            using JsonDocument document = JsonDocument.Parse(message.AsMemory(newline + 1));
            if (document.RootElement.ValueKind != JsonValueKind.Object) return false;
            result = document.RootElement.Clone();
            return true;
        }
        catch (JsonException)
        {
            return false;
        }
    }

    internal static string Status(JsonElement result) => String(result, "status");

    internal static string String(JsonElement result, string name)
        => result.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.String ? value.GetString() ?? "" : "";

    internal static double? Number(JsonElement result, string name)
        => result.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.Number ? value.GetDouble() : null;

    internal static bool Bool(JsonElement result, string name)
        => result.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.True;

    /// <summary>Logs an "error" answer's message; for the callers that only report success or failure.</summary>
    internal static void WarnIfError(string feature, JsonElement result)
    {
        if (Status(result) == "error") Log.Warn($"[{feature}] Failed: {String(result, "message")}");
    }
}

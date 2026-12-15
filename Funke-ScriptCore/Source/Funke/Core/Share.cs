using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;

namespace Funke;

/// <summary>
/// The phone's share sheet: the user picks an app (messenger, mail, notes, cloud drive) to send text or a file to.
/// Android: needs no permission or build option. Elsewhere every call returns false; desktop apps can fall back to
/// <see cref="Application.ClipboardString"/>.
/// </summary>
public static class Share
{
    internal const string JavaClass = "dev.funke.player.FunkeShare";

    /// <summary>True where the share sheet exists (Android builds).</summary>
    public static bool IsSupported => PlatformRequests.IsAvailable;

    /// <summary>
    /// Shares <paramref name="text"/>; <paramref name="subject"/> becomes the subject line in mail apps and
    /// <paramref name="title"/> the sheet's heading. True when the sheet opens.
    /// </summary>
    public static bool Text(string text, string? subject = null, string? title = null)
    {
        if (string.IsNullOrEmpty(text)) throw new ArgumentException("Nothing to share.", nameof(text));
        return Send("text", new Dictionary<string, object?> { ["text"] = text, ["subject"] = subject ?? "", ["title"] = title ?? "" });
    }

    /// <summary>
    /// Shares a file (an exported CSV, a screenshot, a picked photo). The receiving app gets a copy, so the file may
    /// change afterwards. <paramref name="mimeType"/> defaults to one guessed from the extension;
    /// <paramref name="text"/> goes along as a message where the app supports it. True when the sheet opens.
    /// </summary>
    public static bool File(string path, string? mimeType = null, string? text = null, string? title = null)
    {
        if (string.IsNullOrWhiteSpace(path)) throw new ArgumentException("A file path is required.", nameof(path));
        if (!IsSupported) return false;
        string fullPath = Path.GetFullPath(path);
        if (!System.IO.File.Exists(fullPath))
        {
            Log.Warn($"[Share] File not found: {fullPath}");
            return false;
        }
        return Send("file", new Dictionary<string, object?>
        {
            ["path"] = fullPath, ["mime"] = mimeType ?? "", ["text"] = text ?? "", ["title"] = title ?? "",
        });
    }

    private static bool Send(string method, Dictionary<string, object?> args)
    {
        if (!IsSupported) return false;
        string? answer = PlatformRequests.Call(JavaClass, method, JsonSerializer.Serialize(args));
        if (answer == "ok") return true;
        Log.Warn($"[Share] Not shared: {PlatformRequests.Reason(answer)}");
        return false;
    }
}

using System;
using System.Collections.Generic;
using System.Text.Json;

namespace Funke;

/// <summary>A file the user picked, copied into the app's cache.</summary>
public sealed class PickedFile
{
    internal PickedFile(string path, string name, string mimeType, long size)
    {
        Path = path;
        Name = name;
        MimeType = mimeType;
        Size = size;
    }

    /// <summary>Full path of the copy; read it with the usual file APIs. Copies older than a day get deleted.</summary>
    public string Path { get; }
    /// <summary>The name the file had where the user picked it ("Rezept.pdf").</summary>
    public string Name { get; }
    /// <summary>The MIME type the system reported, e.g. "image/jpeg".</summary>
    public string MimeType { get; }
    /// <summary>Size in bytes.</summary>
    public long Size { get; }

    public override string ToString() => $"{Name} ({MimeType}, {Size} bytes)";
}

/// <summary>
/// The system's file and photo pickers. Android: no permission or build option needed; the user grants access to
/// exactly the files they pick, which are copied into the app's cache (move what you keep into
/// <see cref="Application.PersistentDataPath"/>; copies are deleted after a day). Elsewhere every call returns false.
/// </summary>
public static class FilePicker
{
    internal const string JavaClass = "dev.funke.player.FunkeFiles";

    /// <summary>True where the pickers exist (Android builds).</summary>
    public static bool IsSupported => PlatformRequests.IsAvailable;

    /// <summary>
    /// Opens the document picker. <paramref name="mimeTypes"/> limits what can be picked ("application/pdf",
    /// "text/*"; all files when empty). <paramref name="onDone"/> runs on the main thread with the picked files, an
    /// empty list when the user canceled. Returns false (and never calls back) when the picker could not open.
    /// </summary>
    public static bool Pick(Action<IReadOnlyList<PickedFile>> onDone, string[]? mimeTypes = null, bool multiple = false)
        => Start(onDone, mimeTypes ?? Array.Empty<string>(), multiple, images: false);

    /// <summary>
    /// Opens the system photo picker (Android 13+; the document picker limited to images before that). Same callback
    /// rules as <see cref="Pick"/>.
    /// </summary>
    public static bool PickImages(Action<IReadOnlyList<PickedFile>> onDone, bool multiple = false)
        => Start(onDone, Array.Empty<string>(), multiple, images: true);

    private static bool Start(Action<IReadOnlyList<PickedFile>> onDone, string[] mimeTypes, bool multiple, bool images)
    {
        if (onDone == null) throw new ArgumentNullException(nameof(onDone));
        if (!IsSupported) return false;
        var args = new Dictionary<string, object?> { ["mimeTypes"] = mimeTypes, ["multiple"] = multiple, ["images"] = images };
        return PlatformRequests.Start("FilePicker", JavaClass, "pick", args, result => onDone(ReadFiles(result)));
    }

    internal static IReadOnlyList<PickedFile> ReadFiles(JsonElement result)
    {
        PlatformRequests.WarnIfError("FilePicker", result);
        var files = new List<PickedFile>();
        if (PlatformRequests.Status(result) != "ok" || !result.TryGetProperty("files", out JsonElement list) || list.ValueKind != JsonValueKind.Array)
            return files;
        foreach (JsonElement file in list.EnumerateArray())
        {
            string path = PlatformRequests.String(file, "path");
            if (path.Length == 0) continue;
            files.Add(new PickedFile(path, PlatformRequests.String(file, "name"), PlatformRequests.String(file, "mime"),
                (long)(PlatformRequests.Number(file, "size") ?? 0)));
        }
        return files;
    }
}

/// <summary>A photo taken with <see cref="DeviceCamera.TakePhoto"/>: an upright JPEG in the app's cache.</summary>
public sealed class CapturedPhoto
{
    internal CapturedPhoto(string path, int width, int height)
    {
        Path = path;
        Width = width;
        Height = height;
    }

    /// <summary>Full path of the JPEG. Deleted after a day; copy it to keep it.</summary>
    public string Path { get; }
    public int Width { get; }
    public int Height { get; }
}

/// <summary>
/// Takes a photo with the phone's camera app. Android: no permission or build option needed (the camera app does
/// the capturing), unless the manifest declares CAMERA through the permissions option, which then has to be granted.
/// Elsewhere returns false.
/// </summary>
public static class DeviceCamera
{
    /// <summary>True where a camera app can be asked for a photo (Android builds).</summary>
    public static bool IsSupported => PlatformRequests.IsAvailable;

    /// <summary>
    /// Opens the camera. <paramref name="onDone"/> gets the photo, rotated upright and scaled so its longer side is at
    /// most <paramref name="maxSize"/> pixels (0 keeps the full size), or null when the user canceled. Returns false
    /// (and never calls back) when no camera app could open.
    /// </summary>
    public static bool TakePhoto(Action<CapturedPhoto?> onDone, int maxSize = 2048)
    {
        if (onDone == null) throw new ArgumentNullException(nameof(onDone));
        if (maxSize < 0) throw new ArgumentOutOfRangeException(nameof(maxSize), "maxSize must not be negative.");
        if (!IsSupported) return false;
        var args = new Dictionary<string, object?> { ["maxSize"] = maxSize };
        return PlatformRequests.Start("DeviceCamera", FilePicker.JavaClass, "takePhoto", args, result => onDone(ReadPhoto(result)));
    }

    internal static CapturedPhoto? ReadPhoto(JsonElement result)
    {
        PlatformRequests.WarnIfError("DeviceCamera", result);
        string path = PlatformRequests.String(result, "path");
        if (PlatformRequests.Status(result) != "ok" || path.Length == 0) return null;
        return new CapturedPhoto(path, (int)(PlatformRequests.Number(result, "width") ?? 0), (int)(PlatformRequests.Number(result, "height") ?? 0));
    }
}

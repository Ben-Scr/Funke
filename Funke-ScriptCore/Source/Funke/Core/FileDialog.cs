using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Threading.Tasks;
using Funke.Interop;

namespace Funke;

/// <summary>A file type a dialog offers: a name and extensions without dots ("png", "jpg"). No extensions means all files.</summary>
public sealed class FileFilter
{
    public FileFilter(string name, params string[] extensions)
    {
        Name = name ?? "";
        var clean = new List<string>();
        foreach (string extension in extensions ?? Array.Empty<string>())
        {
            string trimmed = (extension ?? "").Trim().TrimStart('*').TrimStart('.');
            if (trimmed.Length > 0 && trimmed.IndexOfAny(new[] { ';', '|', '\n' }) < 0) clean.Add(trimmed);
        }
        Extensions = clean;
    }

    public string Name { get; }
    public IReadOnlyList<string> Extensions { get; }

    /// <summary>Every file.</summary>
    public static FileFilter All => new("All files");

    public override string ToString() => Extensions.Count == 0 ? Name : $"{Name} (*.{string.Join(", *.", Extensions)})";
}

/// <summary>
/// The system's open, save and folder dialogs. They never block: the callback runs on the main thread a frame or more
/// later while the game keeps running, and each method also has a Task variant to await.
/// <list type="bullet">
/// <item>Windows, macOS, Linux: the native dialogs. Picked files keep their place; <see cref="PickedFile.Path"/> is the original.</item>
/// <item>iOS, visionOS: the system document picker. Opened files are copied into the app's tmp folder. <see cref="Save"/>
/// creates the (empty) file where the user chose and gives back its path; that file and picked folders lie outside the
/// app, stay writable for the session and are reopened at every launch while they exist where they were.</item>
/// <item>Android: the system document picker (<see cref="FilePicker"/>) copies picked files into the app's cache, and
/// <see cref="SaveFile"/> writes into a document the user creates with the system's save screen. Documents have content
/// URIs, not paths, so <see cref="Save"/> and <see cref="PickFolder"/> do not exist there: use
/// <see cref="SaveDocument"/> and <see cref="PickFolderAccess"/>, which work on every platform but the Web.</item>
/// <item>Web: open uses the browser's file chooser and copies the files into the virtual file system;
/// <see cref="SaveFile"/> downloads the bytes. No folder dialog, and <see cref="Save"/> (a path to write) does not exist there.</item>
/// </list>
/// For automated runs the environment variable FUNKE_FILE_DIALOG_RESPONSE answers every desktop, iOS and web dialog
/// without showing it: "cancel", or paths separated by '|'. On Android the file funke-file-dialog-response.txt in the
/// app's external files folder (adb push) does the same, with plain files standing in for documents.
/// </summary>
public static class FileDialog
{
    private enum Kind { Open = 0, Save = 1, Folder = 2 }
    private enum Status { Pending = 0, Picked = 1, Canceled = 2, Failed = 3, Unknown = 4 }

    private static readonly List<(ulong Id, Action<Status, string[]> Done)> s_Pending = new();
    private static readonly List<Action> s_Deferred = new();

    /// <summary>Tests: stands in for the native dialogs (kind 0 open, 1 save, 2 folder; filters; multiple) and
    /// returns the picked paths, or null for a cancel.</summary>
    internal static Func<int, IReadOnlyList<FileFilter>, bool, string[]?>? DialogOverride;
    /// <summary>Tests: receives web downloads (file name, bytes) instead of the browser.</summary>
    internal static Func<string, byte[], bool>? DownloadOverride;
    /// <summary>Tests: the platform the dialogs behave like; null is the running one.</summary>
    internal static Platform? PlatformOverride;

    // Without the engine (tools, unit tests) nothing can open; asking Engine.Platform there would call a null binding.
    private static unsafe bool HasEngine => NativeCallbacks.Bindings.FileDialog_IsSupported != null;
    private static Platform Target => PlatformOverride ?? (HasEngine ? Engine.Platform : Platform.Windows);
    private static bool IsAndroid => Target == Platform.Android;
    private static bool IsWeb => Target == Platform.WebGL;
    // The document picker saves under the name it was given; the answer is that file, so nothing may be appended.
    private static bool IsApple => Target == Platform.iOS || Target == Platform.VisionOS;

    /// <summary>True where files can be opened: desktop, iOS, Android and Web.</summary>
    public static bool CanOpen => IsAndroid ? FilePicker.IsSupported : NativeSupported(Kind.Open);
    /// <summary>True where <see cref="Save"/> hands out a path to write: desktop and iOS.</summary>
    public static bool CanSavePath => !IsAndroid && !IsWeb && NativeSupported(Kind.Save);
    /// <summary>True where <see cref="SaveFile"/> works: desktop, iOS, Android and Web.</summary>
    public static bool CanSaveFile => IsAndroid ? PlatformRequests.IsAvailable : (IsWeb && HasEngine) || NativeSupported(Kind.Save);
    /// <summary>True where <see cref="SaveDocument"/> works: desktop, iOS and Android.</summary>
    public static bool CanSaveDocument => IsAndroid ? PlatformRequests.IsAvailable : CanSavePath;
    /// <summary>True where <see cref="PickFolder"/> gives a folder path: desktop and iOS.</summary>
    public static bool CanPickFolder => !IsAndroid && !IsWeb && NativeSupported(Kind.Folder);
    /// <summary>True where <see cref="PickFolderAccess"/> works: desktop, iOS and Android.</summary>
    public static bool CanPickFolderAccess => IsAndroid ? PlatformRequests.IsAvailable : CanPickFolder;

    /// <summary>
    /// Shows the open dialog. <paramref name="onDone"/> gets the picked files, an empty list when the user canceled.
    /// Returns false (and never calls back) where no dialog can open.
    /// </summary>
    public static bool Open(Action<IReadOnlyList<PickedFile>> onDone, FileFilter[]? filters = null, bool multiple = false,
        string? title = null, string? startFolder = null)
    {
        ArgumentNullException.ThrowIfNull(onDone);
        if (IsAndroid) return FilePicker.Pick(onDone, MimeTypes(filters), multiple);
        return Show(Kind.Open, filters, multiple, title, startFolder, (status, paths) =>
        {
            if (status == Status.Failed) Log.Warn("[FileDialog] The open dialog failed; see the engine log.");
            var files = new List<PickedFile>();
            foreach (string path in paths)
            {
                long size = 0;
                try { size = new FileInfo(path).Length; } catch (Exception) { }
                files.Add(new PickedFile(path, System.IO.Path.GetFileName(path), MimeType(path), size));
            }
            onDone(files);
        });
    }

    /// <summary>
    /// Shows the "save as" dialog and gives back the chosen path (null when canceled) for the game to write itself.
    /// Desktop and iOS (see <see cref="CanSavePath"/>); use <see cref="SaveFile"/> for bytes or
    /// <see cref="SaveDocument"/> for a file to write later, which also work on Android. When the user typed no
    /// extension, the first filter's first extension is added (iOS: to the suggested name, before the dialog opens).
    /// </summary>
    public static bool Save(string suggestedName, Action<string?> onDone, FileFilter[]? filters = null, string? title = null,
        string? startFolder = null)
    {
        ArgumentNullException.ThrowIfNull(onDone);
        if (!CanSavePath) return false;
        bool fixedName = IsApple;
        string name = fixedName ? WithExtension(string.IsNullOrWhiteSpace(suggestedName) ? "file" : suggestedName, filters) : suggestedName ?? "";
        string location = string.IsNullOrEmpty(startFolder) ? name : System.IO.Path.Combine(startFolder, name);
        return Show(Kind.Save, filters, false, title, location, (status, paths) =>
        {
            if (status == Status.Failed) Log.Warn("[FileDialog] The save dialog failed; see the engine log.");
            onDone(paths.Length > 0 ? (fixedName ? paths[0] : WithExtension(paths[0], filters)) : null);
        });
    }

    /// <summary>
    /// Shows the "save as" dialog and gives back the chosen file as a <see cref="SavedDocument"/> to write now or
    /// later (null when canceled or failed). Desktop and iOS: the file the user named, created when the game first
    /// writes it (iOS creates it empty right away). Android: the system's save screen creates an empty document and
    /// the app keeps write access to it, also after a restart. Not on the Web (see <see cref="CanSaveDocument"/>).
    /// </summary>
    public static bool SaveDocument(string suggestedName, Action<SavedDocument?> onDone, FileFilter[]? filters = null,
        string? mimeType = null, string? title = null)
    {
        ArgumentNullException.ThrowIfNull(onDone);
        suggestedName = string.IsNullOrWhiteSpace(suggestedName) ? "file" : suggestedName;
        if (IsAndroid)
        {
            if (!PlatformRequests.IsAvailable) return false;
            string name = WithExtension(suggestedName, filters);
            var args = new Dictionary<string, object?> { ["name"] = name, ["mime"] = mimeType ?? MimeType(name) };
            return PlatformRequests.Start("FileDialog", FilePicker.JavaClass, "createDocument", args, result =>
            {
                PlatformRequests.WarnIfError("FileDialog", result);
                string uri = PlatformRequests.String(result, "uri");
                onDone(PlatformRequests.Status(result) == "ok" && uri.Length > 0 ? SavedDocument.ForUri(uri, PlatformRequests.String(result, "name")) : null);
            });
        }
        if (!CanSavePath) return false;
        return Save(suggestedName, path => onDone(path != null ? SavedDocument.ForPath(path) : null), filters, title);
    }

    /// <summary>
    /// Saves <paramref name="data"/> where the user chooses. Desktop: the save dialog, then the bytes are written;
    /// Android: the system's save screen; Web: a download (the browser decides where it goes, so the callback reports
    /// the file name right away). <paramref name="onDone"/> gets the path (desktop), the document's name (Android,
    /// Web) or null when canceled or failed.
    /// </summary>
    public static bool SaveFile(byte[] data, string suggestedName, Action<string?> onDone, FileFilter[]? filters = null,
        string? mimeType = null, string? title = null)
    {
        ArgumentNullException.ThrowIfNull(data);
        ArgumentNullException.ThrowIfNull(onDone);
        suggestedName = string.IsNullOrWhiteSpace(suggestedName) ? "file" : suggestedName;
        mimeType ??= MimeType(suggestedName);
        if (IsWeb)
        {
            if (!Download(WithExtension(suggestedName, filters), data, mimeType)) return false;
            string name = WithExtension(suggestedName, filters);
            s_Deferred.Add(() => onDone(name));
            return true;
        }
        if (IsAndroid)
        {
            if (!PlatformRequests.IsAvailable) return false;
            string staged;
            try
            {
                string folder = System.IO.Path.Combine(Application.TemporaryCachePath, "funke-save");
                Directory.CreateDirectory(folder);
                staged = System.IO.Path.Combine(folder, Guid.NewGuid().ToString("N"));
                File.WriteAllBytes(staged, data);
            }
            catch (Exception error)
            {
                Log.Warn($"[FileDialog] Could not stage the file: {error.Message}");
                return false;
            }
            var args = new Dictionary<string, object?> { ["source"] = staged, ["name"] = WithExtension(suggestedName, filters), ["mime"] = mimeType };
            bool started = PlatformRequests.Start("FileDialog", FilePicker.JavaClass, "save", args, result =>
            {
                PlatformRequests.WarnIfError("FileDialog", result);
                try { File.Delete(staged); } catch (Exception) { }
                onDone(PlatformRequests.Status(result) == "ok" ? PlatformRequests.String(result, "name") : null);
            });
            if (!started) try { File.Delete(staged); } catch (Exception) { }
            return started;
        }
        return Save(suggestedName, path =>
        {
            if (path == null) { onDone(null); return; }
            try { File.WriteAllBytes(path, data); }
            catch (Exception error)
            {
                Log.Warn($"[FileDialog] Could not write {path}: {error.Message}");
                onDone(null);
                return;
            }
            onDone(path);
        }, filters, title);
    }

    /// <summary>
    /// Shows the folder dialog; <paramref name="onDone"/> gets the folder's path or null. Desktop and iOS (on iOS the
    /// folder stays accessible for the session and is reopened at every launch). On Android use <see cref="PickFolderAccess"/>.
    /// </summary>
    public static bool PickFolder(Action<string?> onDone, string? title = null, string? startFolder = null)
    {
        ArgumentNullException.ThrowIfNull(onDone);
        if (!CanPickFolder) return false;
        return Show(Kind.Folder, null, false, title, startFolder, (_, paths) => onDone(paths.Length > 0 ? paths[0] : null));
    }

    /// <summary>
    /// Shows the folder dialog and gives back the folder as a <see cref="PickedFolder"/> to list, read and write its
    /// files, or null when canceled. Desktop, iOS and Android (the system's folder picker; the app keeps access after
    /// a restart). Not on the Web (see <see cref="CanPickFolderAccess"/>).
    /// </summary>
    public static bool PickFolderAccess(Action<PickedFolder?> onDone, string? title = null, string? startFolder = null)
    {
        ArgumentNullException.ThrowIfNull(onDone);
        if (IsAndroid)
        {
            if (!PlatformRequests.IsAvailable) return false;
            return PlatformRequests.Start("FileDialog", FilePicker.JavaClass, "pickFolder", new Dictionary<string, object?>(), result =>
            {
                PlatformRequests.WarnIfError("FileDialog", result);
                string tree = PlatformRequests.String(result, "tree");
                onDone(PlatformRequests.Status(result) == "ok" && tree.Length > 0 ? PickedFolder.ForTree(tree, PlatformRequests.String(result, "name")) : null);
            });
        }
        return PickFolder(path => onDone(path != null ? PickedFolder.ForPath(path) : null), title, startFolder);
    }

    /// <summary><see cref="Open"/> as a task; an empty list when canceled or when no dialog can open.</summary>
    public static Task<IReadOnlyList<PickedFile>> OpenAsync(FileFilter[]? filters = null, bool multiple = false, string? title = null)
    {
        var source = new TaskCompletionSource<IReadOnlyList<PickedFile>>();
        if (!Open(files => source.TrySetResult(files), filters, multiple, title)) source.TrySetResult(Array.Empty<PickedFile>());
        return source.Task;
    }

    /// <summary><see cref="Save"/> as a task; null when canceled or unsupported.</summary>
    public static Task<string?> SaveAsync(string suggestedName, FileFilter[]? filters = null, string? title = null)
    {
        var source = new TaskCompletionSource<string?>();
        if (!Save(suggestedName, path => source.TrySetResult(path), filters, title)) source.TrySetResult(null);
        return source.Task;
    }

    /// <summary><see cref="SaveFile"/> as a task; null when canceled, failed or unsupported.</summary>
    public static Task<string?> SaveFileAsync(byte[] data, string suggestedName, FileFilter[]? filters = null, string? mimeType = null)
    {
        var source = new TaskCompletionSource<string?>();
        if (!SaveFile(data, suggestedName, path => source.TrySetResult(path), filters, mimeType)) source.TrySetResult(null);
        return source.Task;
    }

    /// <summary><see cref="PickFolder"/> as a task; null when canceled or unsupported.</summary>
    public static Task<string?> PickFolderAsync(string? title = null)
    {
        var source = new TaskCompletionSource<string?>();
        if (!PickFolder(path => source.TrySetResult(path), title)) source.TrySetResult(null);
        return source.Task;
    }

    /// <summary><see cref="SaveDocument"/> as a task; null when canceled, failed or unsupported.</summary>
    public static Task<SavedDocument?> SaveDocumentAsync(string suggestedName, FileFilter[]? filters = null, string? mimeType = null)
    {
        var source = new TaskCompletionSource<SavedDocument?>();
        if (!SaveDocument(suggestedName, document => source.TrySetResult(document), filters, mimeType)) source.TrySetResult(null);
        return source.Task;
    }

    /// <summary><see cref="PickFolderAccess"/> as a task; null when canceled or unsupported.</summary>
    public static Task<PickedFolder?> PickFolderAccessAsync(string? title = null)
    {
        var source = new TaskCompletionSource<PickedFolder?>();
        if (!PickFolderAccess(folder => source.TrySetResult(folder), title)) source.TrySetResult(null);
        return source.Task;
    }

    /// <summary>Delivers finished dialogs; runs once a frame on the main thread.</summary>
    internal static void Pump()
    {
        if (s_Deferred.Count > 0)
        {
            var deferred = s_Deferred.ToArray();
            s_Deferred.Clear();
            foreach (var action in deferred) Run(action);
        }
        for (int i = 0; i < s_Pending.Count;)
        {
            var (id, done) = s_Pending[i];
            Status status = Poll(id, out string[] paths);
            if (status == Status.Pending) { ++i; continue; }
            s_Pending.RemoveAt(i);
            Release(id);
            Run(() => done(status, paths));
        }
    }

    private static void Run(Action action)
    {
        try { action(); }
        catch (Exception error) { Log.Error($"[FileDialog] Callback failed: {error}"); }
    }

    private static bool Show(Kind kind, FileFilter[]? filters, bool multiple, string? title, string? location, Action<Status, string[]> done)
    {
        if (DialogOverride != null)
        {
            string[]? answer = DialogOverride((int)kind, filters ?? Array.Empty<FileFilter>(), multiple);
            s_Deferred.Add(() => done(answer != null && answer.Length > 0 ? Status.Picked : Status.Canceled, answer ?? Array.Empty<string>()));
            return true;
        }
        ulong id = ShowNative(kind, EncodeFilters(filters), location ?? "", title ?? "", multiple);
        if (id == 0) return false;
        s_Pending.Add((id, done));
        return true;
    }

    internal static string EncodeFilters(FileFilter[]? filters)
    {
        if (filters == null || filters.Length == 0) return "";
        var text = new StringBuilder();
        foreach (FileFilter filter in filters)
        {
            if (filter == null) continue;
            if (text.Length > 0) text.Append('\n');
            text.Append(filter.Name.Replace('\n', ' ').Replace('|', ' ')).Append('|');
            text.Append(filter.Extensions.Count == 0 ? "*" : string.Join(';', filter.Extensions));
        }
        return text.ToString();
    }

    /// <summary>Adds the first filter's first extension to a name without one.</summary>
    internal static string WithExtension(string path, FileFilter[]? filters)
    {
        if (filters == null || System.IO.Path.HasExtension(path)) return path;
        foreach (FileFilter filter in filters)
            if (filter != null && filter.Extensions.Count > 0) return path + "." + filter.Extensions[0];
        return path;
    }

    internal static string[] MimeTypes(FileFilter[]? filters)
    {
        var types = new List<string>();
        if (filters == null) return types.ToArray();
        foreach (FileFilter filter in filters)
        {
            if (filter == null) continue;
            if (filter.Extensions.Count == 0) return Array.Empty<string>();
            foreach (string extension in filter.Extensions)
            {
                string type = MimeType("x." + extension);
                if (!types.Contains(type)) types.Add(type);
            }
        }
        return types.Contains("application/octet-stream") ? Array.Empty<string>() : types.ToArray();
    }

    /// <summary>The MIME type for a file name's extension; "application/octet-stream" when unknown.</summary>
    public static string MimeType(string fileName) => System.IO.Path.GetExtension(fileName ?? "").ToLowerInvariant() switch
    {
        ".png" => "image/png",
        ".jpg" or ".jpeg" => "image/jpeg",
        ".gif" => "image/gif",
        ".webp" => "image/webp",
        ".bmp" => "image/bmp",
        ".svg" => "image/svg+xml",
        ".txt" or ".log" => "text/plain",
        ".csv" => "text/csv",
        ".md" => "text/markdown",
        ".html" or ".htm" => "text/html",
        ".json" => "application/json",
        ".xml" => "application/xml",
        ".pdf" => "application/pdf",
        ".zip" => "application/zip",
        ".mp3" => "audio/mpeg",
        ".wav" => "audio/wav",
        ".ogg" => "audio/ogg",
        ".mp4" => "video/mp4",
        ".webm" => "video/webm",
        _ => "application/octet-stream",
    };

    // ── Native calls ──────────────────────────────────────────────────

    private static unsafe bool NativeSupported(Kind kind)
    {
        if (DialogOverride != null) return true;
        var fn = NativeCallbacks.Bindings.FileDialog_IsSupported;
        return fn != null && fn((int)kind) != 0;
    }

    private static unsafe ulong ShowNative(Kind kind, string filters, string location, string title, bool multiple)
    {
        var fn = NativeCallbacks.Bindings.FileDialog_Show;
        if (fn == null) return 0;
        byte[] f = Utf8Z(filters), l = Utf8Z(location), t = Utf8Z(title);
        fixed (byte* pf = f) fixed (byte* pl = l) fixed (byte* pt = t)
            return fn((int)kind, pf, pl, pt, multiple ? 1 : 0);
    }

    private static unsafe Status Poll(ulong id, out string[] paths)
    {
        paths = Array.Empty<string>();
        var fn = NativeCallbacks.Bindings.FileDialog_Poll;
        if (fn == null) return Status.Failed;
        int status = 0;
        int required = fn(id, &status, null, 0);
        if ((Status)status != Status.Picked || required <= 0) return (Status)status;
        byte[] buffer = new byte[required + 1];
        fixed (byte* p = buffer) required = fn(id, &status, p, buffer.Length);
        string text = Encoding.UTF8.GetString(buffer, 0, Math.Clamp(required, 0, buffer.Length - 1));
        paths = text.Split('\n', StringSplitOptions.RemoveEmptyEntries);
        return (Status)status;
    }

    private static unsafe void Release(ulong id)
    {
        var fn = NativeCallbacks.Bindings.FileDialog_Release;
        if (fn != null) fn(id);
    }

    private static unsafe bool Download(string name, byte[] data, string mimeType)
    {
        if (DownloadOverride != null) return DownloadOverride(name, data);
        var fn = NativeCallbacks.Bindings.FileDialog_Download;
        if (fn == null) return false;
        byte[] n = Utf8Z(name), m = Utf8Z(mimeType);
        fixed (byte* pn = n) fixed (byte* pm = m) fixed (byte* pd = data)
            return fn(pn, pd, data.Length, pm) != 0;
    }

    internal static byte[] Utf8Z(string value)
    {
        int length = Encoding.UTF8.GetByteCount(value);
        byte[] buffer = new byte[length + 1];
        Encoding.UTF8.GetBytes(value, 0, value.Length, buffer, 0);
        return buffer;
    }
}

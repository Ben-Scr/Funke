using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.Json;

namespace Funke;

/// <summary>
/// A file the user chose to save to with <see cref="FileDialog.SaveDocument"/>. The game writes it (again and again,
/// for example on every autosave) through this object, which works the same everywhere:
/// <list type="bullet">
/// <item>Windows, macOS, Linux, iOS: a plain file; <see cref="Path"/> is set and ordinary file APIs work too.</item>
/// <item>Android: a document behind a content URI, so there is no path. Writes go to a file in the app's cache first
/// and are copied into the document; the app keeps access across restarts.</item>
/// </list>
/// Store <see cref="Id"/> to reach the same file in a later session with <see cref="Restore"/>.
/// </summary>
public sealed class SavedDocument
{
    private SavedDocument(string id, string name, string? path)
    {
        Id = id;
        Name = name;
        Path = path;
    }

    /// <summary>What <see cref="Restore"/> takes: the path, or on Android the document's URI.</summary>
    public string Id { get; }
    /// <summary>The file name the user ended up with ("Level 3.json").</summary>
    public string Name { get; }
    /// <summary>The full path; null on Android, where documents have none.</summary>
    public string? Path { get; }

    internal static SavedDocument ForPath(string path) => new(path, System.IO.Path.GetFileName(path), path);
    internal static SavedDocument ForUri(string uri, string name) => new(uri, name.Length > 0 ? name : uri, null);

    /// <summary>
    /// The document saved earlier under <paramref name="id"/>, or null when it is gone or the app lost access.
    /// iOS reopens access to files outside the app at launch, for as long as they stay where they were.
    /// </summary>
    public static SavedDocument? Restore(string id)
    {
        if (string.IsNullOrEmpty(id)) return null;
        if (!DocumentAccess.IsUri(id)) return File.Exists(id) ? ForPath(id) : null;
        JsonElement? answer = DocumentAccess.Call("documentInfo", new() { ["uri"] = id });
        return answer is { } result && PlatformRequests.Status(result) == "ok" ? ForUri(id, PlatformRequests.String(result, "name")) : null;
    }

    /// <summary>Replaces the file's content. False (with a warning) when it could not be written.</summary>
    public bool WriteAllBytes(byte[] data)
    {
        ArgumentNullException.ThrowIfNull(data);
        if (Path != null) return DocumentAccess.TryFile(() => File.WriteAllBytes(Path, data), "write", Name);
        string staged = DocumentAccess.Stage();
        try
        {
            File.WriteAllBytes(staged, data);
            return Commit(staged);
        }
        catch (IOException error)
        {
            Log.Warn($"[SavedDocument] Could not write {Name}: {error.Message}");
            return false;
        }
        finally
        {
            DocumentAccess.Delete(staged);
        }
    }

    /// <summary>Replaces the file's content with UTF-8 text.</summary>
    public bool WriteAllText(string text) => WriteAllBytes(Encoding.UTF8.GetBytes(text ?? ""));

    /// <summary>The file's content, or null when it could not be read.</summary>
    public byte[]? ReadAllBytes()
    {
        if (Path != null)
        {
            byte[]? bytes = null;
            return DocumentAccess.TryFile(() => bytes = File.ReadAllBytes(Path), "read", Name) ? bytes : null;
        }
        return DocumentAccess.ReadVia("documentRead", new() { ["uri"] = Id }, Name);
    }

    /// <summary>The file's content as UTF-8 text, or null when it could not be read.</summary>
    public string? ReadAllText() => ReadAllBytes() is { } bytes ? Encoding.UTF8.GetString(bytes) : null;

    /// <summary>
    /// A stream that replaces the file's content. On Android it writes a file in the app's cache, which is copied
    /// into the document when the stream is disposed; that copy throws an <see cref="IOException"/> when it fails.
    /// </summary>
    public Stream OpenWrite()
    {
        if (Path != null) return new FileStream(Path, FileMode.Create, FileAccess.Write, FileShare.None);
        string staged = DocumentAccess.Stage();
        return new CommitStream(staged, () =>
        {
            try
            {
                if (!Commit(staged)) throw new IOException($"Could not write {Name}; see the log.");
            }
            finally
            {
                DocumentAccess.Delete(staged);
            }
        });
    }

    private bool Commit(string staged)
    {
        JsonElement? answer = DocumentAccess.Call("documentWrite", new() { ["uri"] = Id, ["source"] = staged });
        return DocumentAccess.IsOk(answer, "SavedDocument", Name);
    }

    public override string ToString() => Path ?? $"{Name} ({Id})";

    private sealed class CommitStream : FileStream
    {
        private Action? m_Commit;

        public CommitStream(string path, Action commit) : base(path, FileMode.Create, FileAccess.Write, FileShare.None) => m_Commit = commit;

        protected override void Dispose(bool disposing)
        {
            base.Dispose(disposing);
            Action? commit = m_Commit;
            m_Commit = null;
            if (disposing) commit?.Invoke();
        }
    }
}

/// <summary>
/// A folder the user granted with <see cref="FileDialog.PickFolderAccess"/>: list, read, write and delete the files
/// directly in it (no subfolders; names are plain file names).
/// <list type="bullet">
/// <item>Windows, macOS, Linux, iOS: a plain folder; <see cref="Path"/> is set.</item>
/// <item>Android: a folder behind a content URI without a path; every call copies through the app's cache and blocks
/// until the system's document provider answers, so keep the files small or call it from a loading screen. The app
/// keeps access across restarts.</item>
/// </list>
/// Store <see cref="Id"/> and reopen the folder in a later session with <see cref="Restore"/>.
/// </summary>
public sealed class PickedFolder
{
    private PickedFolder(string id, string name, string? path)
    {
        Id = id;
        Name = name;
        Path = path;
    }

    /// <summary>What <see cref="Restore"/> takes: the path, or on Android the folder's URI.</summary>
    public string Id { get; }
    /// <summary>The folder's name as the user sees it.</summary>
    public string Name { get; }
    /// <summary>The full path; null on Android.</summary>
    public string? Path { get; }

    internal static PickedFolder ForPath(string path)
    {
        string trimmed = System.IO.Path.TrimEndingDirectorySeparator(path);
        string name = System.IO.Path.GetFileName(trimmed);
        return new PickedFolder(path, name.Length > 0 ? name : trimmed, path);
    }

    internal static PickedFolder ForTree(string tree, string name) => new(tree, name.Length > 0 ? name : tree, null);

    /// <summary>The folder picked earlier under <paramref name="id"/>, or null when it is gone or the app lost access.</summary>
    public static PickedFolder? Restore(string id)
    {
        if (string.IsNullOrEmpty(id)) return null;
        if (!DocumentAccess.IsUri(id)) return Directory.Exists(id) ? ForPath(id) : null;
        JsonElement? answer = DocumentAccess.Call("folderInfo", new() { ["tree"] = id });
        return answer is { } result && PlatformRequests.Status(result) == "ok" ? ForTree(id, PlatformRequests.String(result, "name")) : null;
    }

    /// <summary>The names of the files directly in the folder; empty when it cannot be read.</summary>
    public IReadOnlyList<string> ListFiles()
    {
        var names = new List<string>();
        if (Path != null)
        {
            DocumentAccess.TryFile(() =>
            {
                foreach (string file in Directory.EnumerateFiles(Path)) names.Add(System.IO.Path.GetFileName(file));
            }, "list", Name);
        }
        else if (DocumentAccess.Call("folderList", new() { ["tree"] = Id }) is { } result && DocumentAccess.IsOk(result, "PickedFolder", Name)
            && result.TryGetProperty("files", out JsonElement files) && files.ValueKind == JsonValueKind.Array)
        {
            foreach (JsonElement file in files.EnumerateArray())
            {
                string name = PlatformRequests.String(file, "name");
                if (name.Length > 0) names.Add(name);
            }
        }
        names.Sort(StringComparer.OrdinalIgnoreCase);
        return names;
    }

    /// <summary>Whether a file of that name is directly in the folder.</summary>
    public bool Exists(string name)
    {
        CheckName(name);
        if (Path != null) return File.Exists(System.IO.Path.Combine(Path, name));
        foreach (string file in ListFiles()) if (file == name) return true;
        return false;
    }

    /// <summary>The file's content, or null when it does not exist or could not be read.</summary>
    public byte[]? ReadAllBytes(string name)
    {
        CheckName(name);
        if (Path != null)
        {
            string file = System.IO.Path.Combine(Path, name);
            if (!File.Exists(file)) return null;
            byte[]? bytes = null;
            return DocumentAccess.TryFile(() => bytes = File.ReadAllBytes(file), "read", name) ? bytes : null;
        }
        return DocumentAccess.ReadVia("folderRead", new() { ["tree"] = Id, ["name"] = name }, name);
    }

    /// <summary>The file's content as UTF-8 text, or null.</summary>
    public string? ReadAllText(string name) => ReadAllBytes(name) is { } bytes ? Encoding.UTF8.GetString(bytes) : null;

    /// <summary>Creates or replaces the file. False (with a warning) when it could not be written.</summary>
    public bool WriteAllBytes(string name, byte[] data, string? mimeType = null)
    {
        CheckName(name);
        ArgumentNullException.ThrowIfNull(data);
        if (Path != null) return DocumentAccess.TryFile(() => File.WriteAllBytes(System.IO.Path.Combine(Path, name), data), "write", name);
        string staged = DocumentAccess.Stage();
        try
        {
            File.WriteAllBytes(staged, data);
            JsonElement? answer = DocumentAccess.Call("folderWrite", new()
            {
                ["tree"] = Id, ["name"] = name, ["source"] = staged, ["mime"] = mimeType ?? FileDialog.MimeType(name),
            });
            return DocumentAccess.IsOk(answer, "PickedFolder", name);
        }
        catch (IOException error)
        {
            Log.Warn($"[PickedFolder] Could not write {name}: {error.Message}");
            return false;
        }
        finally
        {
            DocumentAccess.Delete(staged);
        }
    }

    /// <summary>Creates or replaces the file with UTF-8 text.</summary>
    public bool WriteAllText(string name, string text) => WriteAllBytes(name, Encoding.UTF8.GetBytes(text ?? ""), FileDialog.MimeType(name));

    /// <summary>Deletes the file; false when there was none or it could not be deleted.</summary>
    public bool Delete(string name)
    {
        CheckName(name);
        if (Path != null)
        {
            string file = System.IO.Path.Combine(Path, name);
            return File.Exists(file) && DocumentAccess.TryFile(() => File.Delete(file), "delete", name);
        }
        JsonElement? answer = DocumentAccess.Call("folderDelete", new() { ["tree"] = Id, ["name"] = name });
        return answer is { } result && PlatformRequests.Status(result) != "missing" && DocumentAccess.IsOk(result, "PickedFolder", name);
    }

    public override string ToString() => Path ?? $"{Name} ({Id})";

    private static void CheckName(string name)
    {
        if (string.IsNullOrEmpty(name) || name == "." || name == ".." || name.IndexOfAny(new[] { '/', '\\', '\0' }) >= 0)
            throw new ArgumentException($"'{name}' is not a plain file name; PickedFolder reaches only the files directly in the folder.", nameof(name));
    }
}

/// <summary>Shared plumbing of <see cref="SavedDocument"/> and <see cref="PickedFolder"/>.</summary>
internal static class DocumentAccess
{
    /// <summary>Tests: the folder for staged copies; null uses the app's cache.</summary>
    internal static string? StagingOverride;

    internal static bool IsUri(string id) => id.Contains("://", StringComparison.Ordinal);

    internal static string Stage()
    {
        string folder = System.IO.Path.Combine(StagingOverride ?? Application.TemporaryCachePath, "funke-documents");
        Directory.CreateDirectory(folder);
        return System.IO.Path.Combine(folder, Guid.NewGuid().ToString("N"));
    }

    internal static void Delete(string path)
    {
        try { File.Delete(path); } catch (Exception) { }
    }

    /// <summary>A synchronous Java call with a JSON argument; null when it failed or off Android.</summary>
    internal static JsonElement? Call(string method, Dictionary<string, object?> args)
    {
        string? answer = PlatformRequests.Call(FilePicker.JavaClass, method, JsonSerializer.Serialize(args));
        if (answer == null) return null;
        try
        {
            using JsonDocument document = JsonDocument.Parse(answer);
            return document.RootElement.ValueKind == JsonValueKind.Object ? document.RootElement.Clone() : null;
        }
        catch (JsonException)
        {
            Log.Warn($"[FileDialog] Unexpected answer from {method}: {answer}");
            return null;
        }
    }

    internal static bool IsOk(JsonElement? answer, string feature, string name)
    {
        if (answer is not { } result)
        {
            Log.Warn($"[{feature}] {name}: the document call failed (see logcat).");
            return false;
        }
        string status = PlatformRequests.Status(result);
        if (status == "ok") return true;
        Log.Warn($"[{feature}] {name}: {(status == "error" ? PlatformRequests.String(result, "message") : status)}");
        return false;
    }

    internal static byte[]? ReadVia(string method, Dictionary<string, object?> args, string name)
    {
        string staged = Stage();
        try
        {
            args["target"] = staged;
            JsonElement? answer = Call(method, args);
            if (answer is { } result && PlatformRequests.Status(result) == "missing") return null;
            return IsOk(answer, "FileDialog", name) ? File.ReadAllBytes(staged) : null;
        }
        catch (IOException error)
        {
            Log.Warn($"[FileDialog] Could not read {name}: {error.Message}");
            return null;
        }
        finally
        {
            Delete(staged);
        }
    }

    internal static bool TryFile(Action action, string verb, string name)
    {
        try
        {
            action();
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            Log.Warn($"[FileDialog] Could not {verb} {name}: {error.Message}");
            return false;
        }
    }
}

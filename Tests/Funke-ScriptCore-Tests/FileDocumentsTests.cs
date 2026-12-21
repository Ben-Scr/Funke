using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text.Json;
using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

/// <summary>
/// FileDialog.SaveDocument / PickFolderAccess with SavedDocument and PickedFolder: on Android against a stand-in for
/// the Java side that keeps "documents" in a temp folder, and with plain paths as on desktop and iOS.
/// </summary>
[Collection(nameof(PlatformRequestsTests))]
public sealed class FileDocumentsTests : IDisposable
{
    private readonly string m_Root = Path.Combine(Path.GetTempPath(), "funke-documents-test-" + Guid.NewGuid().ToString("N"));
    private readonly List<(string Method, string Argument)> m_Calls = new();

    public FileDocumentsTests()
    {
        Directory.CreateDirectory(Path.Combine(m_Root, "staging"));
        Directory.CreateDirectory(Path.Combine(m_Root, "tree"));
        DocumentAccess.StagingOverride = Path.Combine(m_Root, "staging");
        PlatformRequests.CallOverride = (javaClass, method, argument) =>
        {
            Assert.Equal(FilePicker.JavaClass, javaClass);
            m_Calls.Add((method, argument));
            return FakeJava(method, argument);
        };
    }

    public void Dispose()
    {
        PlatformRequests.CallOverride = null;
        FileDialog.PlatformOverride = null;
        FileDialog.DialogOverride = null;
        DocumentAccess.StagingOverride = null;
        try { Directory.Delete(m_Root, true); } catch (IOException) { }
    }

    // content://test/doc/<name> lives in m_Root/<name>; content://test/tree lists m_Root/tree.
    private string FakeJava(string method, string argument)
    {
        if (method is "createDocument" or "pickFolder") return "ok";
        JsonElement args = JsonDocument.Parse(argument).RootElement;
        string Str(string name) => args.TryGetProperty(name, out JsonElement value) ? value.GetString() ?? "" : "";
        string Document() => Path.Combine(m_Root, Str("uri").Replace("content://test/doc/", ""));
        string InTree() => Path.Combine(m_Root, "tree", Str("name"));
        switch (method)
        {
            case "documentWrite": File.Copy(Str("source"), Document(), true); return "{\"status\":\"ok\"}";
            case "documentRead":
                if (!File.Exists(Document())) return "{\"status\":\"missing\"}";
                File.Copy(Document(), Str("target"), true);
                return "{\"status\":\"ok\"}";
            case "documentInfo": return File.Exists(Document()) ? "{\"status\":\"ok\",\"name\":\"" + Path.GetFileName(Document()) + "\"}" : "{\"status\":\"missing\"}";
            case "folderInfo": return Str("tree") == "content://test/tree" ? "{\"status\":\"ok\",\"name\":\"Saves\"}" : "{\"status\":\"missing\"}";
            case "folderList":
                var files = new List<object>();
                foreach (string file in Directory.GetFiles(Path.Combine(m_Root, "tree")))
                    files.Add(new { name = Path.GetFileName(file), size = new FileInfo(file).Length, mime = "text/plain" });
                return JsonSerializer.Serialize(new { status = "ok", files });
            case "folderWrite": File.Copy(Str("source"), InTree(), true); return "{\"status\":\"ok\"}";
            case "folderRead":
                if (!File.Exists(InTree())) return "{\"status\":\"missing\"}";
                File.Copy(InTree(), Str("target"), true);
                return "{\"status\":\"ok\"}";
            case "folderDelete":
                if (!File.Exists(InTree())) return "{\"status\":\"missing\"}";
                File.Delete(InTree());
                return "{\"status\":\"ok\"}";
            default: return "error:unknown";
        }
    }

    private int LastRequestId => int.Parse(m_Calls[^1].Argument.Split('\n')[0], CultureInfo.InvariantCulture);

    private static void Answer(int id, string json) => AndroidBridge.Simulate(PlatformRequests.Channel, id + "\n" + json);

    [Fact]
    public void AndroidSavedDocumentsAreWrittenThroughJavaAndRestored()
    {
        FileDialog.PlatformOverride = Platform.Android;
        Assert.True(FileDialog.CanSaveDocument);
        Assert.True(FileDialog.CanPickFolderAccess);
        Assert.False(FileDialog.CanSavePath);
        Assert.False(FileDialog.CanPickFolder);

        SavedDocument? saved = null;
        Assert.True(FileDialog.SaveDocument("Level", document => saved = document, new[] { new FileFilter("JSON", "json") }));
        Assert.Equal("createDocument", m_Calls[^1].Method);
        JsonElement args = JsonDocument.Parse(m_Calls[^1].Argument.Split('\n', 2)[1]).RootElement;
        Assert.Equal("Level.json", args.GetProperty("name").GetString());
        Assert.Equal("application/json", args.GetProperty("mime").GetString());
        File.WriteAllBytes(Path.Combine(m_Root, "Level.json"), Array.Empty<byte>());
        Answer(LastRequestId, "{\"status\":\"ok\",\"uri\":\"content://test/doc/Level.json\",\"name\":\"Level.json\"}");

        Assert.NotNull(saved);
        Assert.Null(saved!.Path);
        Assert.Equal("Level.json", saved.Name);
        Assert.True(saved.WriteAllText("{\"stars\":3}"));
        Assert.Equal("{\"stars\":3}", File.ReadAllText(Path.Combine(m_Root, "Level.json")));
        Assert.Equal("{\"stars\":3}", saved.ReadAllText());
        using (Stream stream = saved.OpenWrite())
        {
            stream.Write(new byte[] { 1, 2, 3 });
            Assert.Equal("{\"stars\":3}", File.ReadAllText(Path.Combine(m_Root, "Level.json"))); // copied on dispose
        }
        Assert.Equal(new byte[] { 1, 2, 3 }, File.ReadAllBytes(Path.Combine(m_Root, "Level.json")));
        Assert.Empty(Directory.GetFiles(Path.Combine(m_Root, "staging", "funke-documents")));

        SavedDocument? restored = SavedDocument.Restore(saved.Id);
        Assert.NotNull(restored);
        Assert.Equal(new byte[] { 1, 2, 3 }, restored!.ReadAllBytes());
        Assert.Null(SavedDocument.Restore("content://test/doc/Gone.json"));
    }

    [Fact]
    public void AndroidSaveDocumentCanceledGivesNull()
    {
        FileDialog.PlatformOverride = Platform.Android;
        bool called = false;
        SavedDocument? saved = null;
        Assert.True(FileDialog.SaveDocument("x.txt", document => { called = true; saved = document; }));
        Answer(LastRequestId, "{\"status\":\"canceled\"}");
        Assert.True(called);
        Assert.Null(saved);
    }

    [Fact]
    public void AndroidPickedFoldersListReadWriteAndDelete()
    {
        FileDialog.PlatformOverride = Platform.Android;
        PickedFolder? folder = null;
        Assert.True(FileDialog.PickFolderAccess(picked => folder = picked));
        Assert.Equal("pickFolder", m_Calls[^1].Method);
        Answer(LastRequestId, "{\"status\":\"ok\",\"tree\":\"content://test/tree\",\"name\":\"Saves\"}");

        Assert.NotNull(folder);
        Assert.Equal("Saves", folder!.Name);
        Assert.Null(folder.Path);
        Assert.Empty(folder.ListFiles());
        Assert.True(folder.WriteAllText("b.txt", "second"));
        Assert.True(folder.WriteAllText("a.txt", "first"));
        Assert.Equal(new[] { "a.txt", "b.txt" }, folder.ListFiles());
        Assert.True(folder.Exists("a.txt"));
        Assert.Equal("first", folder.ReadAllText("a.txt"));
        Assert.Null(folder.ReadAllText("missing.txt"));
        Assert.True(folder.Delete("a.txt"));
        Assert.False(folder.Delete("a.txt"));
        Assert.Equal(new[] { "b.txt" }, folder.ListFiles());
        Assert.Throws<ArgumentException>(() => folder.WriteAllText("../escape.txt", "no"));

        Assert.Equal("Saves", PickedFolder.Restore("content://test/tree")!.Name);
        Assert.Null(PickedFolder.Restore("content://test/other"));
    }

    [Fact]
    public void PathFoldersAndDocumentsUseThePlainFiles()
    {
        FileDialog.PlatformOverride = Platform.Windows;
        string tree = Path.Combine(m_Root, "tree");
        FileDialog.DialogOverride = (kind, _, _) => kind == 2 ? new[] { tree } : new[] { Path.Combine(m_Root, "Notes") };
        Assert.True(FileDialog.CanPickFolderAccess);

        PickedFolder? folder = null;
        Assert.True(FileDialog.PickFolderAccess(picked => folder = picked));
        SavedDocument? saved = null;
        Assert.True(FileDialog.SaveDocument("Notes", document => saved = document, new[] { new FileFilter("Text", "txt") }));
        FileDialog.Pump();

        Assert.Equal(tree, folder!.Path);
        Assert.Equal("tree", folder.Name);
        Assert.True(folder.WriteAllText("save.txt", "hi"));
        Assert.Equal("hi", File.ReadAllText(Path.Combine(tree, "save.txt")));
        Assert.Equal(new[] { "save.txt" }, folder.ListFiles());
        Assert.Equal(tree, PickedFolder.Restore(folder.Id)!.Path);

        // Desktop adds the filter's extension to a name typed without one.
        Assert.Equal(Path.Combine(m_Root, "Notes.txt"), saved!.Path);
        Assert.True(saved.WriteAllText("note"));
        Assert.Equal("note", SavedDocument.Restore(saved.Id)!.ReadAllText());
        Assert.Empty(m_Calls);
    }

    [Fact]
    public void IosSaveKeepsThePickedPathAsIs()
    {
        FileDialog.PlatformOverride = Platform.iOS;
        FileDialog.DialogOverride = (_, _, _) => new[] { "/private/var/mobile/Documents/Notes" };
        Assert.True(FileDialog.CanSavePath);
        Assert.True(FileDialog.CanPickFolder);
        string? path = null;
        Assert.True(FileDialog.Save("Notes", picked => path = picked, new[] { new FileFilter("Text", "txt") }));
        FileDialog.Pump();
        Assert.Equal("/private/var/mobile/Documents/Notes", path);
    }
}

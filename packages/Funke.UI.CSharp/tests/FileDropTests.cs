using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Funke;
using Funke.UI.Widgets;

// OS file drops: canvas routing (AcceptFiles, hover enter/leave, DroppedFiles) and FileDropZone with filters,
// Enabled and ReadOnly.
static class FileDropTests
{
    static void Check(bool success, [CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"File drop assertion failed for {expression}");
    }

    public static void Run()
    {
        using var canvas = WidgetCanvas.CreatePreview();
        var events = new WidgetEvent[8];

        // Plain canvas routing.
        canvas.Submit(new WidgetTree()
            .Add(new(1, Kind.Row))
            .Add(new(2, Kind.Box, 1) { Width = 100, Options = Options.AcceptFiles })
            .Add(new(3, Kind.Box, 1) { Width = 100 }));
        canvas.Preview(300, 100);
        canvas.Poll(events);
        Check(canvas.DragFiles(Contact.Begin, 50, 50) && canvas.FileDragTarget == 2);
        Check(canvas.Poll(events) == 1 && events[0].Type == EventType.FileDragEnter && events[0].Id == 2);
        Check(!canvas.DragFiles(Contact.Move, 150, 50) && canvas.FileDragTarget == 0);
        Check(canvas.Poll(events) == 1 && events[0].Type == EventType.FileDragLeave);
        Check(canvas.DragFiles(Contact.End, 50, 50, new[] { "C:/Bilder/Möwe.png", "C:/notes.txt" }));
        Check(canvas.Poll(events) == 1 && events[0].Type == EventType.FilesDropped && events[0].Value == 2 && events[0].X == 50);
        var dropped = canvas.DroppedFiles;
        Check(dropped.Count == 2 && dropped[0] == "C:/Bilder/Möwe.png" && dropped[1] == "C:/notes.txt");

        // FileDropZone: hover look, filters, Enabled and ReadOnly.
        var zone = new FileDropZone(10) { Filters = new[] { new FileFilter("Images", "png", ".JPG") }, Height = 120 };
        int changed = 0;
        IReadOnlyList<string>? received = null, rejected = null;
        zone.Changed += () => ++changed;
        zone.FilesReceived += files => received = files;
        zone.Rejected += files => rejected = files;
        Check(zone.Accepts("a.PNG") && zone.Accepts("b.jpg") && !zone.Accepts("c.txt"));

        void Rebuild()
        {
            var tree = new WidgetTree().Add(new(1, Kind.Column) { Padding = 10 });
            zone.Build(tree, 1);
            canvas.Submit(tree);
            canvas.Preview(300, 200);
        }
        void Pump()
        {
            int count = canvas.Poll(events);
            for (int i = 0; i < count; ++i) zone.HandleEvent(canvas, events[i]);
            if (changed > 0) { changed = 0; Rebuild(); }
        }
        Rebuild();
        Check(canvas.TryGetBounds(10, out var bounds) && bounds.Height == 120);
        Check(canvas.GetText(14) == ".png  .JPG");
        canvas.DragFiles(Contact.Move, 150, 60);
        Pump();
        Check(zone.IsHovering && canvas.GetText(13) == "Release to add");
        canvas.DragFiles(Contact.Move, 150, 180);
        Pump();
        Check(!zone.IsHovering && canvas.GetText(13) == "Drop files here");
        canvas.DragFiles(Contact.Move, 150, 60);
        Pump();
        canvas.DragFiles(Contact.End, 150, 60, new[] { "C:/a.png", "C:/b.txt", "C:/c.jpg" });
        Pump();
        Check(!zone.IsHovering && received is { Count: 2 } && received[1] == "C:/c.jpg" && rejected is { Count: 1 } && rejected[0] == "C:/b.txt");

        // Update catches up with a hover whose events were missed.
        canvas.DragFiles(Contact.Move, 150, 60);
        canvas.Poll(events);
        zone.Update(canvas);
        Check(zone.IsHovering);
        canvas.DragFiles(Contact.Cancel, 0, 0);
        Pump();
        Check(!zone.IsHovering);

        // Read-only and disabled zones take no files.
        received = null;
        zone.ReadOnly = true;
        Pump();
        Check(!canvas.DragFiles(Contact.End, 150, 60, new[] { "C:/a.png" }) && received == null);
        zone.ReadOnly = false;
        zone.Enabled = false;
        Pump();
        Check(!canvas.DragFiles(Contact.End, 150, 60, new[] { "C:/a.png" }) && received == null);
        zone.Enabled = true;
        Pump();
        Check(canvas.DragFiles(Contact.End, 150, 60, new[] { "C:/a.png" }));
        Pump();
        Check(received is { Count: 1 });

        // Palette and helpers of the dialog API that need no native dialog.
        zone.Apply(UiPalette.Light);
        Check(zone.AccentColor == UiPalette.Light.Accent && zone.BackgroundColor == UiPalette.Light.Panel);
        Check(FileDialog.MimeType("Bild.JPEG") == "image/jpeg" && FileDialog.MimeType("x.unknown") == "application/octet-stream");
        Check(new FileFilter("Images", "*.png", ".jpg", "", "a;b").Extensions.Count == 2);
        Console.WriteLine("File drop tests passed.");
    }
}

using System;
using System.Runtime.CompilerServices;
using Funke.UI.Widgets;

// Screen layers: what a layer reports as captured decides whether input falls through to the layer below.
// The scene routing itself needs a player; these checks cover the canvas side and the failure messages.
static class LayerTests
{
    static void Check(bool success, [CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"Layer assertion failed for {expression}");
    }

    public static void Run()
    {
        // Without a running script scene, Mount explains why instead of a generic hint.
        try { WidgetCanvas.Mount().Dispose(); throw new Exception("Mount without a scene accepted"); }
        catch (InvalidOperationException error) { Check(error.Message.Contains("No scene is running a script")); }

        using var top = WidgetCanvas.CreatePreview();
        using var below = WidgetCanvas.CreatePreview();
        try { _ = top.SortOrder; throw new Exception("Preview has a layer"); }
        catch (InvalidOperationException error) { Check(error.Message.Contains("not to previews")); }
        try { top.Modal = true; throw new Exception("Preview accepted Modal"); }
        catch (InvalidOperationException) { }

        // The top layer: a button and a panel that blocks the pointer; the rest is transparent.
        top.Submit(new WidgetTree()
            .Add(new(1, Kind.Stack))
            .Add(new(2, Kind.Button, 1) { X = 10, Y = 10, Width = 80, Height = 40 }, "Top")
            .Add(new(3, Kind.Box, 1) { X = 200, Y = 10, Width = 80, Height = 80, Background = 0x20304a70, Options = Options.BlockPointer }));
        below.Submit(new WidgetTree()
            .Add(new(1, Kind.Stack))
            .Add(new(2, Kind.Button, 1) { X = 100, Y = 100, Width = 80, Height = 40 }, "Below")
            .Add(new(3, Kind.Button, 1) { X = 210, Y = 20, Width = 40, Height = 40 }, "Covered"));
        var events = new WidgetEvent[8];

        // Mirrors the engine chain: the next layer sees the press only when the one above did not capture it.
        (bool Top, bool Below) Tap(float x, float y)
        {
            bool topTook = top.Preview(320, 200, x: x, y: y, input: PreviewInput.Down | PreviewInput.Held).Pointer;
            top.Preview(320, 200, x: x, y: y, input: PreviewInput.Up);
            if (!topTook)
            {
                below.Preview(320, 200, x: x, y: y, input: PreviewInput.Down | PreviewInput.Held);
                below.Preview(320, 200, x: x, y: y, input: PreviewInput.Up);
            }
            else below.Preview(320, 200);
            bool topClick = false, belowClick = false;
            int n = top.Poll(events);
            for (int i = 0; i < n; ++i) topClick |= events[i].Type == EventType.Click;
            n = below.Poll(events);
            for (int i = 0; i < n; ++i) belowClick |= events[i].Type == EventType.Click;
            return (topClick, belowClick);
        }

        Check(Tap(20, 20) == (true, false));      // the top button
        Check(Tap(110, 110) == (false, true));    // transparent on top: falls through
        Check(Tap(220, 30) == (false, false));    // the blocking panel covers the lower button
        Check(Tap(300, 180) == (false, false));   // nothing anywhere
        Console.WriteLine("Layer tests passed");
    }
}

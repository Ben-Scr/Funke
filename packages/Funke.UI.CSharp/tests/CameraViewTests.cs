using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Funke;
using Funke.UI.Widgets;

// CameraView: texture sizing and throttled resizes, input in picture coordinates, world mapping, Enabled and ReadOnly.
static class CameraViewTests
{
    static void Check(bool success, [CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"Camera view assertion failed for {expression}");
    }

    // A 2D camera at the origin showing 10 x 10 world units; its texture id changes only when Replace is called.
    sealed class FakeCamera : ICameraSource
    {
        public ulong Texture { get; set; } = 0x5150;
        public int Width { get; private set; } = 1;
        public int Height { get; private set; } = 1;
        public int Resizes;
        public void Resize(int width, int height) { Width = width; Height = height; ++Resizes; }
        public bool TryViewportToWorld(Vector2 p, out Vector2 world) { world = new((p.X - .5f) * 10, (.5f - p.Y) * 10); return true; }
        public bool TryViewportPointToRay(Vector2 p, out Ray ray) { ray = default; return false; }
    }

    public static void Run()
    {
        using var canvas = WidgetCanvas.CreatePreview();
        var camera = new FakeCamera();
        using var view = new CameraView(100) { Width = 200, Height = 100, ResizeDelay = .1f, ReadMouseWheel = false };
        int changed = 0;
        view.Changed += () => ++changed;
        view.Attach(camera);
        Check(changed == 1 && view.Source == camera);

        void Rebuild()
        {
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            view.Build(tree, 1);
            canvas.Submit(tree);
            canvas.Preview(400, 300);
        }
        Rebuild();
        // The picture is an image of the source's texture with a touch surface over it.
        Check(canvas.TryGetBounds(101, out var picture) && picture.Width == 200 && picture.Height == 100);
        Check(canvas.TryGetBounds(102, out _));

        // The texture follows the view's size in pixels (preview scale 1).
        view.Update(canvas, seconds: .01f);
        Check(view.DesiredPixels == (200, 100) && camera.Resizes == 1 && camera.Width == 200 && camera.Height == 100);
        view.Update(canvas, seconds: .5f);
        Check(camera.Resizes == 1);

        // A view that keeps changing size resizes at most every ResizeDelay seconds.
        int resized = 0;
        view.Resized += (_, _) => ++resized;
        for (int i = 0; i < 10; ++i)
        {
            view.Width = 200 + i * 10;
            Rebuild();
            view.Update(canvas, seconds: .02f);
        }
        Check(resized >= 1 && resized <= 3);
        view.Update(canvas, seconds: .2f);
        Check(camera.Width == 290 && camera.Height == 100);

        // Resolution scale and the size limit keep the shape.
        view.ResolutionScale = .5f;
        Check(view.PixelsFor(290, 100, 2) == (290, 100));
        view.ResolutionScale = 1;
        view.MaxPixels = 256;
        Check(view.PixelsFor(1024, 512, 1) == (256, 128));
        view.MaxPixels = 2048;
        Check(view.PixelsFor(0, 100, 1) == (0, 0));

        // A new texture id from the source asks for a rebuild.
        changed = 0;
        camera.Texture = 0x5151;
        view.Update(canvas, seconds: .01f);
        Check(changed == 1);
        Rebuild();

        // Pointer input arrives in picture coordinates with deltas; a press claims the pointer.
        Check(canvas.TryGetBounds(100, out var root));
        var log = new List<CameraPointer>();
        view.PointerDown += log.Add;
        view.PointerMove += log.Add;
        view.PointerUp += log.Add;
        view.Wheel += log.Add;
        view.Pinch += log.Add;
        float x0 = root.X + root.Width * .25f, y0 = root.Y + root.Height * .5f;
        Check(view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.PointerDown, X = x0, Y = y0 }));
        Check(view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.PointerMove, X = x0 + root.Width * .5f, Y = y0 }));
        Check(view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.PointerUp, X = x0 + root.Width * .5f, Y = y0 }));
        Check(log.Count == 3 && log[0].Phase == CameraPointerPhase.Down && Near(log[0].Position, new(.25f, .5f)));
        Check(log[0].Fingers == 1 && Near(log[0].Pixels, new(camera.Width * .25f, camera.Height * .5f)));
        Check(log[1].Phase == CameraPointerPhase.Move && Near(log[1].Delta, new(.5f, 0)) && Near(log[1].Position, new(.75f, .5f)));
        Check(log[2].Phase == CameraPointerPhase.Up && log[2].Fingers == 0);
        // A hover move without a press has no delta.
        view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.PointerMove, X = x0, Y = y0 });
        Check(log[3].Delta == Vector2.Zero && log[3].Fingers == 0);
        view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.Pinch, Value = 1.5f, X = x0, Y = y0 });
        Check(log[4].Phase == CameraPointerPhase.Pinch && log[4].Value == 1.5f);
        // Events of other controls are not the view's.
        Check(!view.HandleEvent(canvas, new WidgetEvent { Id = 99, Type = EventType.PointerDown }));
        Check(!view.HandleEvent(canvas, new WidgetEvent { Id = 116, Type = EventType.PointerDown }));

        // The wheel counts only with the pointer over the picture.
        log.Clear();
        canvas.Preview(400, 300, x: x0, y: y0);
        view.Update(canvas, seconds: .01f, wheel: 2);
        Check(log.Count == 1 && log[0].Phase == CameraPointerPhase.Wheel && log[0].Value == 2);
        canvas.Preview(400, 300, x: root.X + root.Width + 20, y: y0);
        view.Update(canvas, seconds: .01f, wheel: 2);
        Check(log.Count == 1);

        // Canvas points map to the picture and through the source into the world.
        Check(view.TryGetViewportPoint(canvas, root.X + root.Width / 2, root.Y, out var top) && Near(top, new(.5f, 0)));
        Check(view.TryGetWorldPoint(canvas, root.X + root.Width, root.Y + root.Height, out var corner) && Near(corner, new(5, -5)));
        Check(!view.TryGetWorldPoint(canvas, root.X - 10, root.Y, out _) && !view.TryGetRay(canvas, x0, y0, out _));

        // ReadOnly keeps the picture but raises no input; disabled takes no events at all and dims.
        log.Clear();
        view.ReadOnly = true;
        Check(view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.PointerDown, X = x0, Y = y0 }) && log.Count == 0);
        view.Update(canvas, seconds: .01f, wheel: 1);
        Check(log.Count == 0);
        view.ReadOnly = false;
        view.Enabled = false;
        Check(!view.HandleEvent(canvas, new WidgetEvent { Id = 102, Type = EventType.PointerDown, X = x0, Y = y0 }));
        var dimmed = new WidgetTree();
        view.Build(dimmed, 0);
        Check((dimmed.Nodes[0].Options & Options.Disabled) != 0);
        view.Enabled = true;

        // Screen UI in the picture is opt-in; a source that is not a camera texture keeps it as a setting only.
        Check(!view.IncludeScreenUI);
        view.IncludeScreenUI = true;
        Check(view.IncludeScreenUI && view.Source == camera);
        view.IncludeScreenUI = false;

        // Without a source or a texture the view says so; Apply takes the palette.
        view.Close();
        var empty = new WidgetTree();
        view.Build(empty, 0);
        Check(empty.Count == 3 && empty.Nodes[1].Type == Kind.Text);
        view.Apply(UiPalette.Light);
        Check(view.Background == UiPalette.Light.Background && view.TextColor == UiPalette.Light.Text);
        Check(!view.TryGetWorldPoint(canvas, x0, y0, out _));
        try { _ = new CameraView(ulong.MaxValue - 4); throw new Exception("Key range overflow accepted"); }
        catch (ArgumentOutOfRangeException) { }
        Console.WriteLine("Camera view tests passed.");
    }

    static bool Near(Vector2 a, Vector2 b) => MathF.Abs(a.X - b.X) < 1e-3f && MathF.Abs(a.Y - b.Y) < 1e-3f;
}

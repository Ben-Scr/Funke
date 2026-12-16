using System;
using System.IO;
using Funke;
using Funke.UI.Widgets;

// Attach to World in the disposable AuthoredMenu player fixture.
public sealed class WorldReaderProbe : EntityScript
{
    private int frame;
    private WidgetCanvas? world, hud;
    private WidgetRect original;

    private static void Check(bool success, string message)
    {
        if (!success) throw new InvalidOperationException(message);
    }

    public override void OnUpdate()
    {
        string? report = Environment.GetEnvironmentVariable("FUNKE_WORLD_READER_REPORT");
        if (report == null || frame >= 16) return;
        try
        {
            if (++frame < 5) return;
            world ??= WidgetCanvas.Authored(Entity);
            hud ??= WidgetCanvas.Authored(5459632293263028036);
            Check(hud.TryGetScreenReaderBounds(3, out var field), "missing HUD field");
            Check(hud.ScreenReaderHitTest(field.X + 2, field.Y + 2) == 3, "HUD field hit");
            switch (frame)
            {
                case 5:
                    Check(world.ScreenReaderAdapter == hud.ScreenReaderAdapter, "different adapters");
                    Check(world.TryGetScreenReaderBounds(3, out original), "missing world toggle");
                    Check(!world.TryGetScreenReaderBounds(3, out _, 1), "unexpected second view");
                    Check(original.Height > 0 && original.Width > original.Height, "initial dimensions");
                    Transform2D!.RotationDegrees = 45;
                    break;
                case 7:
                    Check(world.TryGetScreenReaderBounds(3, out var rotated) && rotated.Height > original.Height, "stale rotation");
                    Check(world.ScreenReaderHitTest(rotated.X + 1, rotated.Y + 1) != 3, "empty corner");
                    Check(world.ScreenReaderHitTest(rotated.X + rotated.Width / 2, rotated.Y + rotated.Height / 2) == 3, "rotated center");
                    Transform2D!.Position = new Vector2(1000, 0);
                    break;
                case 9:
                    Check(!world.TryGetScreenReaderBounds(3, out _) && world.ScreenReaderAdapter == ScreenReaderAdapter.None, "offscreen");
                    Transform2D!.Position = new Vector2(7, 0);
                    Transform2D.RotationDegrees = 0;
                    break;
                case 11:
                    Check(world.TryGetScreenReaderBounds(3, out _), "return from offscreen");
                    world.ScreenReaderEnabled = false;
                    break;
                case 13:
                    Check(world.ScreenReaderAdapter == ScreenReaderAdapter.None && !world.TryGetScreenReaderBounds(3, out _), "opt out");
                    world.ScreenReaderEnabled = true;
                    break;
                case 16:
                    Check(world.TryGetScreenReaderBounds(3, out var restored) && Math.Abs(restored.X - original.X) < 1, "restore");
                    File.WriteAllText(report, "world reader passed");
                    break;
            }
        }
        catch (Exception ex)
        {
            frame = 16;
            File.WriteAllText(report, ex.ToString());
        }
    }

    public override void OnDestroy()
    {
        world?.Dispose();
        hud?.Dispose();
    }
}

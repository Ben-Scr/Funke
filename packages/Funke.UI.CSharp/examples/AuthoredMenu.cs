using System;
using System.Globalization;
using Funke;
using Funke.UI.Widgets;

// Attach to the owner of the Widget Canvas in AuthoredMenu.scene.
public sealed class AuthoredMenu : EntityScript
{
    private WidgetCanvas? canvas;

    public override void OnStart()
    {
        canvas = WidgetCanvas.Authored(Entity);
        canvas.SetText(2, "<b>Player</b> <color=#66DDAB>profile</color>");
        canvas.Animate(1, new() { To = new() { X = 24 }, Duration = .35f, Easing = Curve.BackOut });
    }

    public override void OnUpdate()
    {
        if (canvas == null) return;
        Span<WidgetEvent> events = stackalloc WidgetEvent[16];
        int count = canvas.Poll(events);
        for (int i = 0; i < count; ++i)
        {
            if (events[i].Id == 3 && events[i].Type == EventType.Submitted)
                canvas.SetText(2, $"<b>Submitted</b> · {new StringInfo(canvas.GetText(3)).LengthInTextElements} chars");
        }
    }

    public override void OnDestroy() => canvas?.Dispose();
}

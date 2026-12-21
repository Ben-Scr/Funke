using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.CompilerServices;
using Funke;
using Funke.UI.Widgets;

// Duplicate-key reports and the runtime UI inspector.
static class InspectorTests
{
    static void Check(bool success, [CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"Inspector assertion failed for {expression}");
    }

    static void Click(WidgetCanvas canvas, float width, float height, float x, float y)
    {
        canvas.Preview(width, height, x: x, y: y, input: PreviewInput.Down | PreviewInput.Held);
        canvas.Preview(width, height, x: x, y: y, input: PreviewInput.Up);
    }

    static WidgetItem Find(WidgetCanvas canvas, Func<WidgetItem, bool> match) =>
        canvas.Snapshot().Items.FirstOrDefault(match) ?? throw new Exception("No such inspector widget");

    public static void Run()
    {
        DuplicateKeys();
        Inspector();
        Console.WriteLine("Duplicate key and UI inspector tests passed.");
    }

    static void DuplicateKeys()
    {
        using var canvas = WidgetCanvas.CreatePreview();
        var warnings = new List<string>();
        void OnLog(string message) { if (message.Contains("used twice")) warnings.Add(message); }
        Log.LogMessage += OnLog;
        var found = new List<DuplicateKey>();
        canvas.DuplicateKeyFound += (record, _) => found.Add(record);
        var tree = new WidgetTree()
            .Add(new(1, Kind.Column))
            .Add(new(8, Kind.Text, 1) { Height = 20 }, "Crosshair")
            .Add(new(2, Kind.Column, 1))
            .Add(new(8, Kind.Button, 2) { Height = 30 }, "Resume")
            .Add(new(9, Kind.Text, 8), "inside");
        try
        {
            // Every frame resubmits the same mistake; it is reported once.
            for (int frame = 0; frame < 3; ++frame) canvas.Submit(tree);
            Check(warnings.Count == 1 && found.Count == 1 && canvas.DuplicateKeys.Count == 1);
            string warning = warnings[0];
            Check(warning.Contains("key 8") && warning.Contains("Text \"Crosshair\"") && warning.Contains("Button \"Resume\"")
                && warning.Contains("widget #1") && warning.Contains("widget #3") && warning.Contains("Ids("));
#if DEBUG
            // Debug builds name the code that added the second widget.
            Check(warning.Contains("Added by InspectorTests.DuplicateKeys"));
#endif
            var d = canvas.DuplicateKeys[0];
            Check(d.Id == 8 && d.First == Kind.Text && d.Second == Kind.Button && d.FirstParent == 1 && d.SecondParent == 2
                && d.FirstIndex == 1 && d.SecondIndex == 3);
            // The rest of the tree works: the first widget stays, the later one's child joined it.
            Check(canvas.TryGetWidget(8, out var kept) && kept.Spec.Type == Kind.Text && kept.Text == "Crosshair");
            Check(canvas.GetChildren(8).SequenceEqual([9ul]) && canvas.GetChildren(1).SequenceEqual([8ul, 2ul]));
            // A new duplicate is a new report; scoped keys avoid the clash altogether.
            canvas.Submit(new WidgetTree().Add(new(1, Kind.Column)).Add(new(5, Kind.Box, 1)).Add(new(5, Kind.Box, 1)));
            Check(warnings.Count == 2 && canvas.DuplicateKeys.Count == 2);
            var hud = new Ids("hud");
            var menu = new Ids("menu");
            canvas.Submit(new WidgetTree().Add(new(1, Kind.Column)).Add(new(hud["title"], Kind.Text, 1), "HUD")
                .Add(new(menu["title"], Kind.Text, 1), "Menu"));
            Check(warnings.Count == 2 && canvas.GetChildren(1).Length == 2);
        }
        finally { Log.LogMessage -= OnLog; }
    }

    static void Inspector()
    {
        using var target = WidgetCanvas.CreatePreview();
        target.Submit(new WidgetTree()
            .Add(new(1, Kind.Column) { Padding = 10, Gap = 10, Background = 0x202020ff })
            .Add(new(2, Kind.Button, 1) { Height = 40, FontSize = 20 }, "Play", "Start the game")
            .Add(new(3, Kind.Row, 1) { Height = 30, Gap = 10 })
            .Add(new(4, Kind.Toggle, 3) { Width = 50, Options = Options.ReadOnly })
            .Add(new(5, Kind.Text, 3), "Score"));
        target.Preview(400, 300);
        using var view = WidgetCanvas.CreatePreview();
        var inspector = UiInspector.Attach(target, view);
        try
        {
            Check(UiInspector.Current == inspector && inspector.Selected == 0);
            // Native queries: frontmost widget at a point, every widget there, a widget's spec and children.
            Check(inspector.WidgetAt(30, 30) == 2 && inspector.WidgetAt(30, 65) == 4 && inspector.WidgetAt(395, 295) == 1);
            Span<ulong> hits = stackalloc ulong[4];
            Check(target.HitTestAll(30, 65, hits) == 3 && hits[0] == 4 && hits[1] == 3 && hits[2] == 1);
            Check(target.GetChildren(0).SequenceEqual([1ul]) && target.GetChildren(3).SequenceEqual([4ul, 5ul]));
            Check(target.TryGetWidget(2, out var button) && button.Text == "Play" && button.AccessibleName == "Start the game"
                && button.Spec.FontSize == 20 && button.Spec.Parent == 1 && !target.TryGetWidget(77, out _));

            // Picking selects the widget and describes it.
            Check(inspector.PickAt(30, 30) == 2 && inspector.Selected == 2);
            string about = inspector.Describe(2);
            Check(about.StartsWith("Button 2") && about.Contains("Path: Column 1") && about.Contains("Rect: x 10  y 10  w 380  h 40")
                && about.Contains("Text: \"Play\"") && about.Contains("Semantics: Button \"Start the game\"") && about.Contains("Enabled: yes"));
            string toggle = inspector.Describe(4);
            Check(toggle.Contains("Path: Column 1 > Row 3") && toggle.Contains("ReadOnly") && toggle.Contains("read-only: yes")
                && toggle.Contains("Size: 50 x fill"));
            Check(inspector.Describe(1).Contains("background #202020ff") && inspector.Describe(77) == "");
            // A plain labelled button reads as a Button named by its label; an open modal hides it from screen readers,
            // which the inspector reports instead of a role.
            using (var plain = WidgetCanvas.CreatePreview())
            {
                var tree = new WidgetTree().Add(new(1, Kind.Column)).Add(new(100, Kind.Button, 1) { Height = 60 }, "Play");
                plain.Submit(tree);
                plain.Preview(400, 300);
                using var plainView = WidgetCanvas.CreatePreview();
                var probe = UiInspector.Attach(plain, plainView);
                Check(probe.Describe(100).Contains("Semantics: Button \"Play\""));
                plain.Submit(tree.Add(new(200, Kind.Column) { Options = Options.Modal, Width = 100, Height = 100 }));
                plain.Preview(400, 300);
                Check(probe.Describe(100).Contains("Semantics: none now") && probe.Describe(200).Contains("Semantics: Group"));
                probe.Dispose();
            }
            inspector = UiInspector.Attach(target, view);
            Check(inspector.Select(2));

            // The event log records what the target's Poll delivered.
            Click(target, 400, 300, 30, 30);
            Span<WidgetEvent> polled = stackalloc WidgetEvent[8];
            int count = target.Poll(polled);
            Check(count > 0 && inspector.EventsOf(2).Any(e => e.Event.Type == EventType.Click));
            Check(inspector.Events.Count == count && inspector.EventsOf(5).Count == 0);

            // The panel shows the selection, the hierarchy and the outline.
            inspector.Update();
            view.Preview(1200, 600);
            var items = view.Snapshot().Items;
            Check(items.Any(i => i.Text == "UI Inspector") && items.Any(i => i.Text == "Button 2"));
            Check(items.Any(i => i.Text.Contains("Toggle 4")) && items.Any(i => i.Text.Contains("Click  2")));
            Check(items.Count(i => i.Spec.Type == Kind.Box && i.Spec.Background == 0x3fa9ffff) == 4);

            // A hierarchy row selects its widget.
            var row = Find(view, i => i.Spec.Type == Kind.Button && i.Text.Contains("Toggle 4"));
            Check(view.TryGetBounds(row.Spec.Id, out var r));
            Click(view, 1200, 600, r.X + 10, r.Y + r.Height / 2);
            inspector.Update();
            Check(inspector.Selected == 4);

            // Pick mode: a tap on the game area selects the widget under it and ends picking.
            var pick = Find(view, i => i.Text == "Pick");
            Check(view.TryGetBounds(pick.Spec.Id, out var p));
            Click(view, 1200, 600, p.X + p.Width / 2, p.Y + p.Height / 2);
            inspector.Update();
            Check(inspector.Picking);
            view.Preview(1200, 600, x: 30, y: 65);
            inspector.Update();
            Check(inspector.Hovered == 4);
            Click(view, 1200, 600, 30, 70);
            inspector.Update();
            Check(!inspector.Picking && inspector.Selected == 4);
            Click(view, 1200, 600, 30, 30);
            inspector.Update();
            Check(inspector.Selected == 4);

            // Up goes to the parent; X closes the inspector.
            var up = Find(view, i => i.Text == "Up");
            Check(view.TryGetBounds(up.Spec.Id, out var u));
            Click(view, 1200, 600, u.X + u.Width / 2, u.Y + u.Height / 2);
            inspector.Update();
            Check(inspector.Selected == 3);
            var close = Find(view, i => i.Text == "X");
            Check(view.TryGetBounds(close.Spec.Id, out var c));
            Click(view, 1200, 600, c.X + c.Width / 2, c.Y + c.Height / 2);
            inspector.Update();
            Check(inspector.IsDisposed && UiInspector.Current == null);
            // A closed inspector records nothing more.
            Click(target, 400, 300, 30, 30);
            Check(target.Poll(polled) > 0 && inspector.Events.Count == count);
        }
        finally { inspector.Dispose(); }
    }
}

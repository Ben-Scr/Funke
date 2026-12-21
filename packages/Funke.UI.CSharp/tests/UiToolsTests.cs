using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Funke;
using Funke.UI.Widgets;

// Shortcuts, context menus, virtual grids and wraps, style sheets, bindings and named keys.
static class UiToolsTests
{
    static void Check(bool success, [CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"UI tools assertion failed for {expression}");
    }

    sealed class StateHost : WidgetView
    {
        public int Builds;
        public StateHost() : base(WidgetCanvas.CreatePreview()) { }
        public State<T> Make<T>(T value) => CreateState(value);
        protected override void Build(WidgetTree widgets) { ++Builds; widgets.Add(new(1, Kind.Stack)); }
    }

    public static void Run()
    {
        // Key chords read the usual spellings and print back the same way.
        Check(KeyChord.Parse("Ctrl+Shift+S") == new KeyChord(KeyCode.S, Ctrl: true, Shift: true));
        Check(KeyChord.Parse("cmd+z") == new KeyChord(KeyCode.Z, Ctrl: true) && KeyChord.Parse("F5").Key == KeyCode.F5);
        Check(KeyChord.Parse("Ctrl++").Key == KeyCode.Equal && KeyChord.Parse("Alt+Delete").ToString() == "Alt+Delete");
        Check(!KeyChord.TryParse("Ctrl+Shift", out _) && !KeyChord.TryParse("Ctrl+Nope", out _));
        // Shortcuts run their action; while a field is edited, its own keys stay with it but Ctrl+S still runs.
        var keys = new Shortcuts();
        int saved = 0, copied = 0, deleted = 0;
        keys.Add("Ctrl+S", () => ++saved, "Save").Add("Ctrl+C", () => ++copied).Add("Delete", () => ++deleted);
        Check(keys.Handle(KeyChord.Parse("Ctrl+S")) && saved == 1);
        Check(keys.Handle(KeyChord.Parse("Ctrl+S"), editing: true) && saved == 2);
        Check(!keys.Handle(KeyChord.Parse("Ctrl+C"), editing: true) && copied == 0 && keys.Handle(KeyChord.Parse("Ctrl+C")) && copied == 1);
        Check(!keys.Handle(KeyChord.Parse("Delete"), editing: true) && keys.Handle(KeyChord.Parse("Delete")) && deleted == 1);
        keys.Enabled = false;
        Check(!keys.Handle(KeyChord.Parse("Ctrl+S")) && saved == 2);
        // A menu bar's shortcuts run its items, check items flip, disabled items stay quiet.
        var bar = new MenuBar(80000);
        bool wrapped = false;
        var file = new MenuItem("File");
        file.Items.Add(new MenuItem("Save", () => ++saved, "Ctrl+S"));
        var view = new MenuItem("View");
        view.Items.Add(new MenuItem("Wrap", () => wrapped = true, "Alt+W") { Checkable = true });
        view.Items.Add(new MenuItem("Zoom", () => saved = -100, "Ctrl+=") { Enabled = false });
        bar.Menus.Add(file);
        bar.Menus.Add(view);
        var menuKeys = new Shortcuts();
        bar.BindShortcuts(menuKeys);
        Check(menuKeys.Handle(KeyChord.Parse("Ctrl+S")) && saved == 3);
        Check(menuKeys.Handle(KeyChord.Parse("Alt+W")) && wrapped && view.Items[0].Checked);
        menuKeys.Handle(KeyChord.Parse("Ctrl+="));
        Check(saved == 3);

        // A context menu opens at a point; hovering its submenu item opens the submenu, a tap runs the command.
        using (var canvas = WidgetCanvas.CreatePreview())
        {
            var events = new WidgetEvent[64];
            var semantics = new SemanticTree();
            var context = new ContextMenu(90000);
            bool dirty = true;
            string? ran = null;
            context.Changed += () => dirty = true;
            var items = new List<MenuItem> { new("Rename", () => ran = "rename") };
            var send = new MenuItem("Send to");
            send.Items.Add(new MenuItem("Desktop", () => ran = "desktop"));
            items.Add(send);
            void Step(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
            {
                if (dirty)
                {
                    dirty = false;
                    var tree = new WidgetTree().Add(new(1, Kind.Stack));
                    context.BuildPopup(tree, 1);
                    canvas.Submit(tree);
                }
                canvas.Preview(800, 600, 1 / 60f, x: x, y: y, input: input);
                int count = canvas.Poll(events);
                for (int i = 0; i < count; ++i) context.HandleEvent(canvas, events[i]);
                context.Update(canvas);
            }
            WidgetRect? Find(string name)
            {
                canvas.Semantics(semantics);
                for (int i = 0; i < semantics.Count; ++i)
                    if (System.Text.Encoding.UTF8.GetString(semantics.NameUtf8(i)) == name) return semantics.Nodes[i].Bounds;
                return null;
            }
            Step();
            context.Open(items, 100, 200);
            Step();
            Step();
            Check(context.IsOpen && Find("Rename") is { } rename && Math.Abs(rename.X - 106) < 2);
            var sendTo = Find("Send to")!.Value;
            for (int i = 0; i < 4; ++i) Step(sendTo.X + 20, sendTo.Y + sendTo.Height / 2);
            var desktop = Find("Desktop");
            Check(desktop is { } d && d.X >= sendTo.X + sendTo.Width - 1);
            var at = desktop!.Value;
            Step(at.X + 20, at.Y + at.Height / 2, PreviewInput.Down | PreviewInput.Held);
            Step(at.X + 20, at.Y + at.Height / 2, PreviewInput.Up);
            Step();
            Check(ran == "desktop" && !context.IsOpen);
        }

        // Virtual grid: columns from the width, cells stretched, only the rows in view (plus overscan) built.
        var grid = VirtualLayouts.GetGridRange(500, 300, 0, 1000, 120, 100, 10, stretch: true, overscanRows: 1);
        Check(grid.Columns == 3 && Math.Abs(grid.CellWidth - 160) < .01f && grid.First == 0 && grid.End == 12);
        Check(Math.Abs(grid.ContentHeight - (334 * 110 - 10)) < .01f);
        var scrolled = VirtualLayouts.GetGridRange(500, 300, 1100, 1000, 120, 100, 10, overscanRows: 0);
        Check(scrolled.First == 30 && scrolled.End == 39);
        var gridTree = new WidgetTree().Add(new(1, Kind.Stack));
        int built = 0;
        gridTree.VirtualGrid(new(2, Kind.Scroll, 1) { Width = 500, Height = 300 }, 3, 100, 1000, 120, 100, 0,
            (t, i, cell) => { ++built; t.Add(cell); }, gap: 10, overscanRows: 0);
        Check(built == 9 && gridTree.Count == 3 + 9);
        // Virtual wrap: greedy lines; only the lines in view are built.
        var wrap = VirtualLayouts.LayoutWrap(100, 10, i => 30, 20, 10);
        Check(wrap.Lines == 5 && wrap.LineOf(1) == 0 && wrap.LineOf(2) == 1 && Math.Abs(wrap.ContentHeight - 140) < .01f);
        var wrapTree = new WidgetTree().Add(new(1, Kind.Stack));
        int wrapped2 = 0;
        wrapTree.VirtualWrap(new(2, Kind.Scroll, 1) { Width = 100, Height = 25 }, 3, 100, wrap, i => 30, 30, (t, i, w) => { ++wrapped2; t.Add(w); }, 0);
        Check(wrapped2 == 2);

        // Style sheets: classes fill what the widget leaves unset, first class first, then the kind's defaults.
        var sheet = new StyleSheet()
            .Define("card", new Style { Background = 0x112233ff, Radius = 12, Padding = 8 })
            .Define("big", new Style { Padding = 30, FontSize = 30 })
            .Define("warn", new Style { BasedOn = new Style { Radius = 4, Foreground = 0xff0000ff }, Background = 0xffaa00ff })
            .ForKind(Kind.Button, new Style { Radius = 99, FontSize = 18 });
        var styled = sheet.Apply(new Widget(5, Kind.Button) { Background = 0x000001ff }, "card big");
        Check(styled.Background == 0x000001ff && styled.Radius == 12 && styled.Padding == 8 && styled.FontSize == 30);
        var warned = sheet.Apply(new Widget(6, Kind.Text), "warn");
        Check(warned.Background == 0xffaa00ff && warned.Radius == 4 && warned.Foreground == 0xff0000ff);
        bool threw = false;
        try { sheet.Apply(new Widget(7, Kind.Text), "missing"); } catch (KeyNotFoundException) { threw = true; }
        Check(threw);
        var defaults = StyleSheet.Default(UiPalette.Light);
        Check(defaults.Apply(new Widget(8, Kind.Button), "primary").Background == UiPalette.Light.Accent);

        // Bindings: the control shows the state and writes the user's change back; live values skip rebuilds.
        var host = new StateHost();
        var sound = host.Make(true);
        var volume = host.Make(.5f);
        var name = host.Make("Aria");
        var bind = new Bindings();
        float charge = 0;
        void Compose()
        {
            bind.Clear();
            var tree = new WidgetTree().Add(new(1, Kind.Column));
            bind.Toggle(tree, new Widget(2, Kind.Toggle, 1) { Height = 40 }, sound, "Sound");
            bind.Slider(tree, new Widget(3, Kind.Slider, 1) { Height = 40 }, volume, 0, 100);
            bind.Text(tree, new Widget(4, Kind.TextField, 1) { Height = 40 }, name, "Name");
            tree.Add(new(5, Kind.Progress, 1) { Height = 10 });
            bind.Live(5, () => charge);
            host.Canvas.Submit(tree);
        }
        Compose();
        host.Canvas.Preview(400, 300, 1 / 60f);
        Check(host.Canvas.GetValue(2) == 1 && Math.Abs(host.Canvas.GetValue(3) - .005f) < .001f && host.Canvas.GetText(4) == "Aria");
        Check(bind.Handle(host.Canvas, new WidgetEvent { Id = 2, Type = EventType.Change, Value = 0 }) && !sound.Value);
        bind.Handle(host.Canvas, new WidgetEvent { Id = 3, Type = EventType.Change, Value = .25f });
        Check(Math.Abs(volume.Value - 25) < .001f);
        host.Canvas.SetFocus(4);
        host.Canvas.Edit(EditAction.SelectAll);
        host.Canvas.Edit(EditAction.Insert, "Bram");
        bind.Handle(host.Canvas, new WidgetEvent { Id = 4, Type = EventType.Edited });
        Check(name.Value == "Bram");
        charge = .7f;
        bind.Update(host.Canvas);
        host.Canvas.Preview(400, 300, 1 / 60f);
        Check(Math.Abs(host.Canvas.GetValue(5) - .7f) < .001f);

        // Timeline: no overlaps by default; ripple trims move later clips, ripple deletes close the gap.
        var timeline = new Timeline(1_000_000) { Duration = 20, Snapping = false };
        var lane = timeline.AddTrack("T");
        var other = timeline.AddTrack("U");
        var a = timeline.AddClip(lane, 0, 4, "A");
        var b = timeline.AddClip(lane, 6, 4, "B");
        var c = timeline.AddClip(lane, 12, 2, "C");
        var u = timeline.AddClip(other, 0, 10, "Wide");
        timeline.MoveClip(a, 3);
        Check(a.Start == 2);
        // Dropped onto B, C has no room there and stays; into the gap after B it fits.
        timeline.MoveClip(c, 6.5);
        Check(c.Start == 12);
        timeline.MoveClip(c, 10.5);
        Check(c.Start == 10.5);
        timeline.MoveClip(b, 6, other);
        Check(timeline.TrackOf(b) == lane && b.Start == 6);
        timeline.AllowOverlap = true;
        timeline.MoveClip(a, 3);
        Check(a.Start == 3);
        timeline.AllowOverlap = false;
        timeline.MoveClip(a, 0);
        timeline.RemoveClip(b, ripple: true);
        Check(c.Start == 6.5 && a.Start == 0 && u.Start == 0);
        using (var canvas = WidgetCanvas.CreatePreview())
        {
            var events = new WidgetEvent[64];
            var semantics = new SemanticTree();
            var ripple = new Timeline(2_000_000) { Duration = 20, Snapping = false, Ripple = true, ShowToolbar = false, PixelsPerSecond = 40 };
            var row = ripple.AddTrack("Row");
            var first = ripple.AddClip(row, 0, 4, "First");
            var second = ripple.AddClip(row, 5, 3, "Second");
            void Step(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
            {
                var tree = new WidgetTree().Add(new(1, Kind.Stack));
                ripple.Build(tree, 1);
                canvas.Submit(tree);
                canvas.Preview(1000, 400, 1 / 60f, x: x, y: y, input: input);
                int count = canvas.Poll(events);
                for (int i = 0; i < count; ++i) ripple.HandleEvent(canvas, events[i]);
                ripple.Update(canvas, 1 / 60f);
            }
            Step();
            Step();
            canvas.Semantics(semantics);
            WidgetRect clip = default;
            for (int i = 0; i < semantics.Count; ++i)
                if (System.Text.Encoding.UTF8.GetString(semantics.NameUtf8(i)).StartsWith("First on Row")) clip = semantics.Nodes[i].Bounds;
            Check(clip.Width > 100);
            // Drag First's end one second (40 units) right: Second follows by a second.
            float ex = clip.X + clip.Width - 3, ey = clip.Y + clip.Height / 2;
            Step(ex, ey, PreviewInput.Down | PreviewInput.Held);
            for (int i = 1; i <= 4; ++i) Step(ex + i * 10, ey, PreviewInput.Held);
            Step(ex + 40, ey, PreviewInput.Up);
            Check(Math.Abs(first.Length - 5) < .05 && Math.Abs(second.Start - 6) < .05 && first.Start == 0);
        }

        // Named keys: stable, scoped apart, clear of small hand-written keys and of a control's key range.
        var hud = new Ids("hud");
        Check(hud["crosshair"] == Ids.Of("hud/crosshair") && hud["crosshair"] != new Ids("menu")["crosshair"]);
        Check(hud["slot", 2] != hud["slot", 3] && (hud["crosshair"] & 0xFFFF) == 0 && hud["crosshair"] > 1UL << 63);
        Check(hud.Child("bar")["x"] == Ids.Of("hud/bar/x"));
    }
}

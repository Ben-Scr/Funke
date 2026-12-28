using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using Funke;
using Funke.UI.Widgets;

// Tag input, rating, pagination, wizard, breadcrumbs, code, curve, gradient and timeline editors, driven through real
// pointer, keyboard and screen-reader input on a preview canvas.
static class ControlsBatchTests
{
    static void Check(bool success, [System.Runtime.CompilerServices.CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"Controls batch assertion failed for {expression}");
    }

    sealed class Harness : IDisposable
    {
        public readonly WidgetCanvas Canvas = WidgetCanvas.CreatePreview();
        private readonly SemanticTree semantics = new();
        private readonly WidgetEvent[] events = new WidgetEvent[64];
        public bool Dirty = true;
        public Action<WidgetTree> Build = _ => { };
        public Func<WidgetEvent, bool> Handle = _ => false;
        public Action Update = () => { };
        public float Width = 1000, Height = 700;
        public int Rebuilds;

        // In WidgetView's order: events first, then the rebuild, so a rebuild never carries text older than the field's.
        public void Frame(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
        {
            Submit();
            Canvas.Preview(Width, Height, 1 / 60f, x: x, y: y, input: input);
            int count;
            do
            {
                count = Canvas.Poll(events);
                for (int i = 0; i < count; ++i) Handle(events[i]);
            } while (count == events.Length);
            Update();
            Submit();
        }

        private void Submit()
        {
            if (!Dirty) return;
            Dirty = false;
            ++Rebuilds;
            var tree = new WidgetTree().Add(new(1, Kind.Stack)).Add(new(2, Kind.Column, 1) { Padding = 20, Gap = 12 });
            Build(tree);
            Canvas.Submit(tree);
        }

        public void Settle() { Frame(); Frame(); Frame(); }

        public bool TryNamed(string name, out WidgetRect bounds, out ulong id)
        {
            Canvas.Semantics(semantics);
            for (int i = 0; i < semantics.Count; ++i)
                if (System.Text.Encoding.UTF8.GetString(semantics.NameUtf8(i)) == name)
                {
                    bounds = semantics.Nodes[i].Bounds;
                    id = semantics.Nodes[i].Id;
                    return true;
                }
            bounds = default;
            id = 0;
            return false;
        }

        public WidgetRect Named(string name) => TryNamed(name, out var r, out _) ? r : throw new Exception($"No widget named '{name}'");
        public ulong IdOf(string name) => TryNamed(name, out _, out var id) ? id : throw new Exception($"No widget named '{name}'");
        public bool Shows(string name) => TryNamed(name, out _, out _);
        public WidgetRect Bounds(ulong id) => Canvas.TryGetBounds(id, out var r) ? r : throw new Exception($"No bounds for {id}");
        public static (float X, float Y) Middle(WidgetRect r) => (r.X + r.Width / 2, r.Y + r.Height / 2);

        public void Tap((float X, float Y) at)
        {
            Frame(at.X, at.Y, PreviewInput.Down | PreviewInput.Held);
            Frame(at.X, at.Y, PreviewInput.Up);
            Frame();
        }

        public void Drag((float X, float Y) from, (float X, float Y) to, int steps = 4)
        {
            Frame(from.X, from.Y, PreviewInput.Down | PreviewInput.Held);
            for (int i = 1; i <= steps; ++i)
                Frame(from.X + (to.X - from.X) * i / steps, from.Y + (to.Y - from.Y) * i / steps, PreviewInput.Held);
            Frame(to.X, to.Y, PreviewInput.Up);
            Frame();
        }

        public void Dispose() => Canvas.Dispose();
    }

    public static void Run()
    {
        RatingTests();
        PaginationTests();
        BreadcrumbTests();
        WizardTests();
        TagInputTests();
        GradientTests();
        CurveTests();
        TimelineTests();
        RippleTrimTests(true);
        RippleTrimTests(false);
        CodeEditorTests();
        StateTests();
        ContainerTests();
        PickerTests();
        ListTests();
        DockTests();
        DockTabFitTests();
        CodeEditorUndoTests();
        ValueControlTests();
        CanvasEditorTests();
        SourceViewTests();
        Console.WriteLine("Controls batch (tags, rating, pages, wizard, breadcrumbs, code, curve, gradient, timeline) passed.");
    }

    // Containers: their state stays theirs, nested sheets win, and gestures that lose their release end.
    static void ContainerTests()
    {
        var tree = new WidgetTree().Add(new(1, Kind.Stack));
        var accordion = new Accordion(1000) { ReadOnly = true };
        accordion.Sections.Add(new AccordionSection("One", (t, c) => t.Add(new(50, Kind.Toggle, c)), true));
        accordion.Build(tree, 1);
        int toggle = 0;
        while (tree.Nodes[toggle].Id != 50) ++toggle;
        Check((tree.Nodes[toggle].Options & Options.ReadOnly) == 0);

        // The inner control's own sheet comes before the one of the control around it.
        var inner = new Rating(3000, 2) { Styles = new StyleSheet().Define("rating.star.filled", new Style { Background = 0x112233ff }) };
        var outer = new Accordion(5000) { Styles = new StyleSheet().Define("rating.star.filled", new Style { Background = 0x445566ff }) };
        outer.Sections.Add(new AccordionSection("One", inner.Build, true));
        tree = new WidgetTree().Add(new(1, Kind.Stack));
        outer.Build(tree, 1);
        int star = 0;
        while (tree.PartOf(star) != "rating.star.filled") ++star;
        Check(tree.Nodes[star].Background == 0x112233ff);

        var looping = new Carousel(1000) { Loop = true };
        int announced = 0;
        looping.IndexChanged += page => { announced = page; Check(page == looping.Index); };
        looping.Build(new WidgetTree(), 1, 3, (_, _, _) => { });
        looping.Previous();
        Check(looping.Index == 2 && announced == 2);
        looping.Next();
        Check(looping.Index == 0);
        foreach (int target in new[] { -1, int.MinValue, int.MaxValue })
        {
            looping.Go(target, false);
            Check(looping.Index == (target % 3 + 3) % 3);
        }
        looping.Build(new WidgetTree(), 1, 0, (_, _, _) => { });
        Check(looping.Index == 0);

        // Two looping pages: the neighbour shows on the side it is dragged in from. One page shows at all.
        foreach (int pages in new[] { 1, 2 })
        {
            using var h = new Harness { Width = 640 };
            var carousel = new Carousel(1000) { Loop = true, ShowArrows = false, ShowDots = false };
            carousel.Changed += () => h.Dirty = true;
            h.Build = t => carousel.Build(t, 2, pages, (t2, page, i) => t2.Add(new(100 + (ulong)i, Kind.Text, page), $"Page {i}"));
            h.Handle = e => carousel.HandleEvent(h.Canvas, e);
            h.Update = () => carousel.Update(h.Canvas, 1 / 60f);
            h.Settle();
            Check(h.Bounds(100).X is > 0 and < 50);
            if (pages == 1) continue;
            h.Frame(400, 100, PreviewInput.Down | PreviewInput.Held);
            foreach (float x in new[] { 350f, 300, 250, 250 }) h.Frame(x, 100, PreviewInput.Held);
            Check(h.Bounds(101).X > 300);
            foreach (float x in new[] { 450f, 550, 550 }) h.Frame(x, 100, PreviewInput.Held);
            Check(h.Bounds(101).X < 50);
            // Disabled in the middle of the swipe, it springs back.
            carousel.Enabled = false;
            h.Frame(550, 100, PreviewInput.Up);
            for (int i = 0; i < 60; ++i) h.Frame();
            Check(!carousel.IsPaused && MathF.Abs(h.Bounds(100).X - 20) < 1);
        }

        var nav = new Navigator(1000) { Transition = PageTransition.None };
        foreach (var key in new[] { "home", "detail", "home" }) nav.Push(key, key, (t, p) => { });
        Check(nav.PopToRoot() && nav.Depth == 1);

        // A toast that stays keeps its slot however many come after it.
        var toaster = new Toaster(1000) { MaxVisible = 2 };
        toaster.Show("Stays", seconds: 0);
        for (int i = 0; i < 119; ++i) toaster.Dismiss(toaster.Show("Goes"));
        toaster.Show("New");
        tree = new WidgetTree().Add(new(1, Kind.Stack));
        toaster.Build(tree, 1);
        var ids = new HashSet<ulong>();
        for (int i = 0; i < tree.Count; ++i) Check(ids.Add(tree.Nodes[i].Id));

        var crumbs = new Breadcrumbs(1000) { Name = "Path" };
        using var narrow = new Harness { Width = 300 };
        crumbs.Changed += () => narrow.Dirty = true;
        narrow.Build = t => crumbs.Build(t, 2);
        narrow.Update = () => crumbs.Update(narrow.Canvas);
        crumbs.SetPath("Home", "Documents", "Projects", "Games", "Funke", "Assets");
        for (int i = 0; i < 8; ++i) narrow.Frame();
        Check(crumbs.Hidden.Count > 0);
        crumbs.Segments.RemoveRange(1, 3);
        crumbs.Segments[1] = "A";
        crumbs.Segments[2] = "B";
        narrow.Dirty = true;
        for (int i = 0; i < 4; ++i) narrow.Frame();
        Check(crumbs.Hidden.Count == 0);
    }

    static void PickerTests()
    {
        // The ends of the calendar build and step without leaving it.
        foreach (var day in new[] { DateTime.MinValue, DateTime.MaxValue })
        {
            var calendar = new DatePicker(1000, day) { FirstDayOfWeek = DayOfWeek.Sunday };
            calendar.Build(new WidgetTree().Add(new(1, Kind.Stack)), 1);
            Check(calendar.Date == day.Date);
        }

        using var h = new Harness();
        var time = new TimePicker(1000, new TimeSpan(9, 50, 0)) { MinuteStep = 25 };
        time.Changed += () => h.Dirty = true;
        h.Build = t => time.Build(t, 2);
        h.Handle = e => time.HandleEvent(h.Canvas, e);
        h.Update = () => time.Update(h.Canvas);
        h.Settle();
        h.Tap(Harness.Middle(h.Bounds(1007)));
        Check(time.Time.Minutes == 0);
        h.Tap(Harness.Middle(h.Bounds(1009)));
        Check(time.Time.Minutes == 50);
        // Disabled while an arrow is held, it stops.
        var up = Harness.Middle(h.Bounds(1002));
        h.Frame(up.X, up.Y, PreviewInput.Down | PreviewInput.Held);
        time.Enabled = false;
        h.Frame(up.X, up.Y, PreviewInput.Up);
        int hour = time.Time.Hours;
        System.Threading.Thread.Sleep(500);
        h.Frame();
        Check(time.Time.Hours == hour);
        time.Open();
        time.Enabled = true;
        time.Enabled = false;
        Check(!time.IsOpen);

        // A drag that comes back to the first value keeps it; AllowHalf may follow Stars.
        var rating = new Rating(2000, 3.5) { Stars = 5, AllowHalf = true };
        Check(rating.Value == 3.5);
        rating.Value = 3;
        using var stars = new Harness();
        rating.Changed += () => stars.Dirty = true;
        stars.Build = t => rating.Build(t, 2);
        stars.Handle = e => rating.HandleEvent(stars.Canvas, e);
        stars.Settle();
        var box = stars.Bounds(2001);
        stars.Drag((box.X + 4 * 38 + 28, box.Y + 16), (box.X + 2 * 38 + 28, box.Y + 16));
        Check(rating.Value == 3);

        var pages = new Pagination(3000) { TotalItems = 100 };
        pages.PageSizes.AddRange([25, 50]);
        var tree = new WidgetTree().Add(new(1, Kind.Stack));
        pages.Build(tree, 1);
        bool listed = false;
        for (int i = 0; i < tree.Count; ++i)
            listed |= tree.Nodes[i].Type == Kind.Dropdown && tree.Nodes[i].Value == 0
                && System.Text.Encoding.UTF8.GetString(tree.TextUtf8(i)).Split('\n').Length == 3;
        Check(listed);
    }

    static void ListTests()
    {
        using var h = new Harness { Width = 640, Height = 440 };
        var items = Enumerable.Range(0, 200).Select(i => $"Row {i}").ToList();
        var table = new DataTable<string>(10_000_000) { Items = items, Reorderable = true };
        table.AddColumn("name", "Name", r => r);
        string? asked = null;
        table.RowContextMenu += (r, _, _) => asked = r;
        table.Changed += () => h.Dirty = true;
        h.Build = t => table.Build(t, 2);
        h.Handle = e => table.HandleEvent(h.Canvas, e);
        h.Update = () => table.Update(h.Canvas);
        ulong body = 10_000_004;
        h.Settle();
        // Emptied and filled again, a scrolled table still shows rows where it stands.
        h.Canvas.SetScroll(body, 4000);
        h.Settle();
        table.Items = [];
        h.Settle();
        table.Items = items;
        h.Settle();
        h.Frame();
        Check(h.Canvas.TryGetScroll(body, out var scroll) && scroll.Offset == 4000 && h.Shows($"Row {(int)(scroll.Offset / table.RowHeight) + 1}"));
        // A drag whose row is refreshed away moves nothing, also not at the next click.
        h.Canvas.SetScroll(body, 0);
        h.Settle();
        var moves = 0;
        table.RowMoved += (_, _, _) => ++moves;
        var row = Harness.Middle(h.Named("Row 5"));
        h.Frame(row.X, row.Y, PreviewInput.Down | PreviewInput.Held);
        h.Frame(row.X, row.Y - 60, PreviewInput.Held);
        h.Frame(row.X, row.Y - 100, PreviewInput.Held);
        table.Items = items.Take(3).ToList();
        h.Frame(row.X, row.Y - 100, PreviewInput.Held);
        h.Frame(row.X, row.Y - 100, PreviewInput.Up);
        h.Settle();
        h.Tap(Harness.Middle(h.Named("Row 1")));
        Check(moves == 0 && table.Selected == "Row 1");
        // Of equal rows the dragged one moves.
        table.Items = new List<string> { "a", "b", "a" };
        h.Settle();
        var first = h.Named("b");
        h.Drag((first.X + 50, first.Y + 60), (first.X + 50, first.Y - 20));
        Check(moves == 1 && table.Items.SequenceEqual(["a", "a", "b"]));
        // Numbers sort by value the way the column writes them, with texts beside them.
        var culture = System.Globalization.CultureInfo.CurrentCulture;
        System.Globalization.CultureInfo.CurrentCulture = System.Globalization.CultureInfo.GetCultureInfo("de-DE");
        try
        {
            table.Items = new List<string> { "10,5", "n/a", "1.200", "9,5" };
            table.Sort("name");
            Check(table.Rows.SequenceEqual(["9,5", "10,5", "1.200", "n/a"]));
            table.Items = new List<string> { "10.5", "9.25" };
            Check(table.Rows.SequenceEqual(["9.25", "10.5"]));
        }
        finally { System.Globalization.CultureInfo.CurrentCulture = culture; }

        // The last chosen row counts, however many were deselected in between.
        var tree = new TreeView(20_000_000) { MultiSelect = true };
        foreach (var key in new[] { "A", "B", "C", "D" }) tree.Add(key, "Node " + key);
        using var view = new Harness { Width = 640, Height = 440 };
        string? menu = null;
        tree.Changed += () => view.Dirty = true;
        tree.NodeContextMenu += (key, _, _) => menu = key;
        view.Build = t => tree.Build(t, 2);
        view.Handle = e => tree.HandleEvent(view.Canvas, e);
        view.Update = () => tree.Update(view.Canvas);
        view.Settle();
        foreach (var key in new[] { "A", "B", "C", "A", "D", "C" }) view.Tap(Harness.Middle(view.Named("Node " + key)));
        Check(tree.Selected == "D");
        // A right-click on the label opens the row's menu.
        var label = view.Named("Node B");
        view.Frame(label.X + 60, label.Y + label.Height / 2, PreviewInput.Secondary);
        view.Frame();
        Check(menu == "B");

        // A grid that got shorter while scrolled shows its end.
        var range = VirtualLayouts.GetGridRange(400, 300, 50_000, 20, 90, 90);
        Check(range.First < range.End && range.End == 20);
    }

    static void DockTests()
    {
        // A closed panel comes back beside the same area with its share of it.
        foreach (var layout in new[] { "H(0.25:[a|0],0.75:[b|0])", "H(0.25:[a|0],0.75:V(0.5:[b|0],0.5:[c|0]))", "H(0.2:[b|0],0.3:[a|0],0.5:[c|0])" })
        {
            var dock = NewDock();
            Check(dock.LoadLayout(layout));
            dock.Close("a");
            dock.Open("a");
            if (layout.StartsWith("H(0.2:")) Check(dock.SaveLayout().Split(':').Length == 4);
            else Check(Shares(dock.SaveLayout()) == Shares(layout));
        }
        // The active tab stays active when an unknown one before it is dropped.
        var known = NewDock();
        Check(known.LoadLayout("[gone,a,b|1]") && known.SaveLayout() == "[a,b|0]" && known.ActivePanel == "a");
        Check(known.LoadLayout("[a,b|1]") && known.ActivePanel == "b");
        // With only windows open, a panel docks into the window it names.
        known = NewDock();
        known.Float("a", 0, 0);
        known.Dock("b", "a");
        Check(known.IsFloating("b"));

        static DockSpace NewDock()
        {
            var dock = new DockSpace(1000);
            foreach (var key in new[] { "a", "b", "c" }) dock.AddPanel(key, key, (t, p) => { });
            return dock;
        }
        // Weights are relative: only their share of the split counts.
        static string Shares(string layout)
        {
            var parts = System.Text.RegularExpressions.Regex.Matches(layout, @"[\d.]+(?=:)").Select(m => float.Parse(m.Value, System.Globalization.CultureInfo.InvariantCulture)).ToArray();
            float total = parts[0] + parts[1];
            return System.Text.RegularExpressions.Regex.Replace(layout, @"[\d.]+(?=:)", "") + $" {parts[0] / total:0.00}";
        }
    }

    // Tabs shorten, then show icons, before they hide; they stay inside their strip, also with a restyled title.
    static void DockTabFitTests()
    {
        string[] names = ["Inspector", "Behavior Tree", "Animator", "Project Settings", "Log"];
        using var canvas = WidgetCanvas.CreatePreview();
        var dock = new DockSpace(1000);
        foreach (var name in names) dock.AddPanel(name, name, (t, p) => { }, closable: name != "Inspector");
        bool dirty = true;
        int rebuilds = 0;
        dock.Changed += () => dirty = true;
        Check(dock.LoadLayout("[Inspector,Behavior Tree,Animator,Project Settings,Log|1]"));
        var semantics = new SemanticTree();
        var events = new WidgetEvent[64];
        float width = 900;

        void Frame(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
        {
            if (dirty)
            {
                dirty = false;
                ++rebuilds;
                var tree = new WidgetTree().Add(new(1, Kind.Stack));
                dock.Build(tree, 1);
                canvas.Submit(tree);
            }
            canvas.Preview(width, 400, 1 / 60f, x: x, y: y, input: input);
            int count = canvas.Poll(events);
            for (int i = 0; i < count; ++i) dock.HandleEvent(canvas, events[i]);
            dock.Update(canvas);
        }
        void Resize(float to)
        {
            width = to;
            for (int i = 0; i < 4; ++i) Frame();
            Check(!dirty);
        }
        WidgetRect? Named(string name)
        {
            canvas.Semantics(semantics);
            for (int i = 0; i < semantics.Count; ++i)
                if (System.Text.Encoding.UTF8.GetString(semantics.NameUtf8(i)) == name && semantics.Nodes[i].Bounds.Y < dock.TabHeight) return semantics.Nodes[i].Bounds;
            return null;
        }
        int Visible()
        {
            int count = 0;
            float end = 0;
            foreach (var name in names)
            {
                if (Named(name) is not { } tab) continue;
                ++count;
                Check(tab.X >= end && tab.X + tab.Width <= width + .5f && tab.Width > 35);
                end = tab.X + tab.Width;
            }
            if (Named("All tabs") is { } more) Check(more.X >= end && more.X + more.Width <= width + .5f);
            Check(Named(dock.ActivePanel!) is not null && (count == names.Length) == (Named("All tabs") is null));
            return count;
        }
        void Click(WidgetRect r)
        {
            Frame(r.X + 12, r.Y + 12, PreviewInput.Down | PreviewInput.Held);
            Frame(r.X + 12, r.Y + 12, PreviewInput.Up);
            Resize(width);
        }

        Check(Math.Abs(canvas.MeasureText("abcd", 20) - 2 * canvas.MeasureText("ab", 20)) < .01f && canvas.MeasureText("", 20) == 0);
        Resize(1000);
        Check(Visible() == 5 && Named("Close Log") is not null);
        Resize(690);
        Check(Visible() == 5 && Named("Close Log") is null && Named("Close Behavior Tree") is not null);
        int before = rebuilds;
        Resize(686);
        Check(Visible() == 5 && rebuilds == before);
        for (float w = 680; w >= 180; w -= 20) { Resize(w); Check(Visible() >= 1); }
        Resize(300);
        Check(Named("Log") is null);
        Click(Named("All tabs")!.Value);
        var paint = new WidgetPaint();
        canvas.Paint(paint);
        WidgetRect? entry = null;
        for (int i = 0; i < paint.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(paint.TextUtf8(i)) == "Log") entry = paint.Commands[i].Bounds;
        Check(entry is not null);
        Click(entry!.Value);
        Check(dock.ActivePanel == "Log" && Visible() >= 1);
        // Tabs with icons collapse to them instead of hiding.
        foreach (var name in names) dock.GetPanel(name).Icon = "#";
        Resize(420);
        Check(Visible() == 5);
        Click(Named("Inspector")!.Value);
        Check(dock.ActivePanel == "Inspector");
        // A sheet's larger titles count too.
        dock.Styles = new StyleSheet().Define("dockSpace.tabTitle", new Style { FontSize = 30 });
        for (float w = 1400; w >= 180; w -= 40) { Resize(w); Check(Visible() >= 1); }
    }

    static void CodeEditorUndoTests()
    {
        using var h = new Harness { Width = 1000, Height = 700 };
        var editor = new CodeEditor(9_000_000, "    a\nb") { Height = 500 };
        editor.Changed += () => h.Dirty = true;
        h.Build = t => editor.Build(t, 2);
        h.Handle = e => editor.HandleEvent(h.Canvas, e);
        h.Update = () => editor.Update(h.Canvas);
        h.Settle();
        // Undoing a joined line brings back the line break alone, and it can be redone.
        Check(h.Canvas.SetFocus(editor.Field) && h.Canvas.SetSelection(6, 6) && h.Canvas.Edit(EditAction.Backspace));
        h.Settle();
        Check(editor.Text == "    ab" && h.Canvas.Edit(EditAction.Undo));
        h.Settle();
        Check(editor.Text == "    a\nb" && h.Canvas.TryGetSelection(out var after) && after.CanRedo);
        // Shift+Tab with a lone caret keeps it in its place.
        Check(h.Canvas.SetSelection(5, 5) && editor.Indent(h.Canvas, true));
        h.Settle();
        Check(editor.Text == "a\nb" && h.Canvas.TryGetSelection(out var caret) && caret.Anchor == 1 && caret.Caret == 1);
        h.Canvas.SetSelection(3, 3);
        h.Settle();
        h.Canvas.SetFocus(0);
        editor.Text = "x";
        Check(editor.Caret == (1, 2));
    }

    static void ValueControlTests()
    {
        // Leaving a field that was not typed in keeps its value, however it is written.
        using var h = new Harness();
        var number = new NumberField(1000, .5) { Decimals = 2, Format = v => $"{v * 100:0}%" };
        number.Changed += () => h.Dirty = true;
        h.Build = t => number.Build(t, 2);
        h.Handle = e => number.HandleEvent(h.Canvas, e);
        h.Settle();
        Check(h.Canvas.SetFocus(1002));
        h.Settle();
        h.Canvas.SetFocus(0);
        h.Settle();
        Check(number.Value == .5);
        foreach (var (typed, value) in new[] { ("1,234.50", 1234.5), ("1.234,50", 1234.5), ("1,234,567", 1234567.0), ("2,5", 2.5), ("3 days", 3.0) })
            Check(number.TryParse(typed, out double read) && read == value);
        foreach (string invalid in new[] { "1e999", "weight 1e999 kg", new string('9', 400), new string('9', 400) + " kg", "NaN", "Infinity" })
            Check(!number.TryParse(invalid, out _));
        Check(number.TryParse("2.5e-2", out double small) && small == .025);
        Check(number.TryParse("mass -2,5E+3 kg", out double mass) && mass == -2500);

        var range = new RangeSlider(2000, 20, 80) { Step = .125 };
        range.Low = 85;
        Check(range.Low == 85 && range.High == 85 && range.Text(.125) == "0.125");
        range.High = 10;
        Check(range.Low == 10 && range.High == 10);

        // Symbols and translated modifiers read back; numbers are no key names.
        foreach (var chord in new[] { new KeyChord(KeyCode.Semicolon, Ctrl: true), new KeyChord(KeyCode.LeftBracket, Shift: true, Alt: true), new KeyChord(KeyCode.Backslash) })
            Check(KeyChord.TryParse(chord.ToString(), out var same) && same == chord);
        Check(!KeyChord.TryParse("Ctrl+123", out _));
        var bar = new MenuBar(3000);
        int ran = 0;
        var tools = new MenuItem("Tools");
        tools.Items.Add(new MenuItem("Run", () => ++ran, "Ctrl+R"));
        bar.Menus.Add(tools);
        var keys = new Shortcuts();
        bar.BindShortcuts(keys);
        keys.Handle(KeyChord.Parse("Ctrl+R"));
        tools.Enabled = false;
        keys.Handle(KeyChord.Parse("Ctrl+R"));
        Check(ran == 1);

        // A gap in a series, a fixed top between two steps and many labels: everything stays valid and inside.
        using var c = new Harness();
        var chart = new Chart(100_000) { Min = 0, Max = 95, GridLines = 4 };
        chart.Series.Add(new ChartSeries("Gap", [1, double.NaN, 3, 4], 0xffffffff));
        foreach (var kind in new[] { ChartKind.Line, ChartKind.Bar })
        {
            chart.Type = kind;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            chart.Build(tree, 1);
            c.Canvas.Submit(tree);
            for (int i = 0; i < tree.Count; ++i) Check(System.Text.Encoding.UTF8.GetString(tree.TextUtf8(i)) != "100");
        }
        chart.Series.Clear();
        chart.Series.Add(new ChartSeries("Many", Enumerable.Range(0, 900).Select(i => (double)(i % 90)).ToArray(), 0xffffffff));
        chart.Labels.AddRange(Enumerable.Range(0, 900).Select(i => $"L{i}"));
        var many = new WidgetTree().Add(new(1, Kind.Stack));
        chart.Build(many, 1);
        c.Canvas.Submit(many);
        int last = 0;
        for (int i = 0; i < many.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(many.TextUtf8(i)) is ['L', .. var n]) last = int.Parse(n);
        Check(last > 700);
    }

    // Timeline, curve, gradient and node graph.
    static void CanvasEditorTests()
    {
        var gradient = new GradientEditor(1000);
        gradient.SetStops(Enumerable.Range(0, 32).Select(i => new GradientStop(i / 31f, 0xff0000ff)));
        var tree = new WidgetTree().Add(new(1, Kind.Stack));
        gradient.Build(tree, 1);
        var ids = new HashSet<ulong>();
        for (int i = 0; i < tree.Count; ++i) Check(ids.Add(tree.Nodes[i].Id));
        gradient.SetStops([new(0, 1), new(.5f, 2), new(1, 3)]);
        gradient.Select(1);
        gradient.MoveStop(0, .8f);
        Check(gradient.Stops[gradient.SelectedIndex].Color == 2);

        // A key between two others leaves the curve a function of time.
        var curve = new CurveEditor(5000);
        curve.ApplyPreset(CurvePreset.Linear);
        int inserted = curve.AddKey(.1f, .1f);
        var saved = curve.Keys.ToArray();
        int edits = 0;
        curve.CurveChanged += _ => ++edits;
        Check(curve.AddKey(.1f, 4) == -1);
        Check(curve.AddKey(float.NaN, 1) == -1);
        curve.SnapX = .1f;
        Check(curve.AddKey(.101f, 4) == -1);
        curve.MoveKey(inserted, .99f, 7, true);
        Check(curve.SelectedIndex == inserted && saved.SequenceEqual(curve.Keys) && edits == 0);
        curve.SnapX = 0;
        for (int i = 0; i <= 20; ++i) Check(MathF.Abs(curve.Curve.Evaluate(i / 20f) - i / 20f) < .02f);
        curve.AddKey(.9995f, 1);
        int between = curve.AddKey(.9998f, 1);
        curve.MoveKey(between, .5f, 1);
        Check(curve.Keys[between].Position.X is > .999f and < 1);
        int far = curve.AddKey(1e6f, 1);
        int last = curve.AddKey(1e6f + 1, 2);
        curve.MoveKey(last, 5, 1);
        Check(curve.Keys[last].Position.X > curve.Keys[far].Position.X);

        using var h = new Harness { Width = 1000, Height = 500 };
        foreach (bool locked in new[] { false, true })
        {
            var ripple = new Timeline(8_000_000);
            var row = ripple.AddTrack("Ripple");
            var firstClip = ripple.AddClip(row, 0, 1);
            var middleClip = ripple.AddClip(row, 1, 1);
            var lastClip = ripple.AddClip(row, 2, 1);
            middleClip.Locked = locked;
            Check(ripple.RemoveClip(firstClip, true));
            Check(middleClip.Start == (locked ? 1 : 0) && lastClip.Start == middleClip.End);
        }

        var gaps = new Timeline(8_000_000);
        var lane = gaps.AddTrack("Exact fit");
        gaps.AddClip(lane, 0, .2);
        gaps.AddClip(lane, .3, .2);
        var insert = gaps.AddClip(lane, 1, .1);
        gaps.MoveClip(insert, .2);
        Check(insert.Start == .2);
        var otherLane = gaps.AddTrack("Other");
        gaps.MoveClip(insert, 1, otherLane);
        gaps.MoveClip(insert, .2, lane);
        Check(insert.Start == .2 && gaps.TrackOf(insert) == lane);
        var tooLong = gaps.AddClip(otherLane, 1, .11);
        gaps.MoveClip(tooLong, .2, lane);
        Check(tooLong.Start == 1 && gaps.TrackOf(tooLong) == otherLane);

        var timeline = new Timeline(8_000_000) { Duration = 10, PixelsPerSecond = 50, SnapStep = 100 };
        var track = new TimelineTrack("V");
        var a = new TimelineClip { Label = "A", Start = 1, Length = 2.03 };
        track.Clips.Add(a);
        track.Clips.Add(new TimelineClip { Label = "B", Start = 5, Length = 2 });
        timeline.Tracks.Add(track);
        var names = new SemanticTree();
        timeline.Changed += () => h.Dirty = true;
        h.Build = t => timeline.Build(t, 2);
        h.Handle = e => timeline.HandleEvent(h.Canvas, e);
        h.Update = () => timeline.Update(h.Canvas, 1 / 60f);
        h.Settle();
        // The end of a moved clip snaps to the next one.
        WidgetRect Clip(TimelineClip c) { h.Canvas.Semantics(names); for (int i = 0; i < names.Count; ++i) if (System.Text.Encoding.UTF8.GetString(names.NameUtf8(i)).StartsWith(c.Label + " clip") || System.Text.Encoding.UTF8.GetString(names.NameUtf8(i)).StartsWith(c.Label + " on")) return names.Nodes[i].Bounds; throw new Exception("No clip " + c.Label); }
        var at = Harness.Middle(Clip(a));
        h.Drag(at, (at.X + 1.9f * 50, at.Y));
        Check(Math.Abs(a.End - 5) < 1e-6);
        // A press cut off by Enabled does not count as a finger later on.
        at = Harness.Middle(Clip(a));
        h.Frame(at.X, at.Y, PreviewInput.Down | PreviewInput.Held);
        timeline.Enabled = false;
        h.Frame(at.X, at.Y, PreviewInput.Up);
        h.Settle();
        timeline.Enabled = true;
        h.Settle();
        h.Drag(at, (at.X - 50, at.Y));
        Check(a.End < 4.5);
        // A new timeline over the same tracks gives a new clip a key of its own.
        var second = new Timeline(8_000_000);
        second.Tracks.Add(track);
        var added = new TimelineClip { Label = "C", Start = 8, Length = 1 };
        track.Clips.Add(added);
        tree = new WidgetTree().Add(new(1, Kind.Stack));
        second.Build(tree, 1);
        ids.Clear();
        for (int i = 0; i < tree.Count; ++i) Check(ids.Add(tree.Nodes[i].Id));

        using var g = new Harness { Width = 1000, Height = 700 };
        var graph = new NodeGraph(600_000) { Snap = 10, MultiSelect = true };
        graph.AddNode("a", "One", 13, 13).Output("o", "Out", "x");
        graph.AddNode("b", "Two", 300, 13).Input("i", "In", "x");
        var moves = new List<string>();
        graph.NodeMoved += moves.Add;
        graph.Changed += () => g.Dirty = true;
        g.Build = t => graph.Build(t, 2);
        g.Handle = e => graph.HandleEvent(g.Canvas, e);
        g.Update = () => graph.Update(g.Canvas);
        g.Settle();
        (float X, float Y) Head(string name) { var r = g.Named(name); return (r.X + r.Width / 2, r.Y + 10); }
        // A tap chooses without moving; dragging one of two chosen nodes moves both.
        g.Tap(Head("One node"));
        g.Tap(Head("Two node"));
        Check(graph["a"].X == 13 && moves.Count == 0 && graph.SelectedNodes.Count == 2);
        var head = Head("One node");
        g.Drag(head, (head.X + 107, head.Y));
        Check(graph["a"].X == 120 && graph["b"].X == 410 && moves.Count == 2 && graph.SelectedNodes.Count == 2);
        System.Threading.Thread.Sleep(420);
        graph.ReadOnly = true;
        g.Settle();
        g.Tap(Head("One node"));
        Check(graph["a"].X == 120 && graph.SelectedNodes.Count == 1);
    }

    sealed class LostCamera : ICameraSource
    {
        public ulong Texture { get; set; }
        public int Width => 0;
        public int Height => 0;
        public int Tries;
        public void Resize(int width, int height) { ++Tries; throw new InvalidOperationException("The camera is gone."); }
        public bool TryViewportToWorld(Vector2 p, out Vector2 world) { world = default; return false; }
        public bool TryViewportPointToRay(Vector2 p, out Ray ray) { ray = default; return false; }
    }

    static void SourceViewTests()
    {
        // A destroyed camera shows the message instead of throwing every frame.
        using var h = new Harness();
        using var view = new CameraView(1000) { Width = 200, Height = 100, ReadMouseWheel = false };
        var lost = new LostCamera();
        view.Changed += () => h.Dirty = true;
        h.Build = t => view.Build(t, 2);
        h.Update = () => view.Update(h.Canvas, 1 / 60f);
        view.Attach(lost);
        h.Settle();
        Check(lost.Tries == 1);

        // Unmuting gives each video its own volume back; Close stops an attached one and shows it.
        var player = new VideoView(2000);
        var quiet = new FakeVideo { Volume = .3f };
        int changes = 0;
        player.Changed += () => ++changes;
        player.Attach(new FakeVideo { Volume = .8f });
        player.Muted = true;
        player.Attach(quiet, play: true);
        Check(quiet.Volume == 0);
        player.Muted = false;
        changes = 0;
        player.Close();
        Check(quiet.Volume == .3f && !quiet.IsPlaying && changes == 1);
        // A fullscreen message without a video can still be left.
        player.FullscreenParent = 1;
        player.Fullscreen = true;
        player.HandleEvent(h.Canvas, new WidgetEvent { Id = player.Root, Type = EventType.Cancel });
        Check(!player.Fullscreen);
    }

    static void RatingTests()
    {
        using var h = new Harness();
        var rating = new Rating(1000) { Name = "Score" };
        var committed = new List<double>();
        rating.Changed += () => h.Dirty = true;
        rating.ValueCommitted += committed.Add;
        h.Build = t => rating.Build(t, 2);
        h.Handle = e => rating.HandleEvent(h.Canvas, e);
        h.Update = () => rating.Update(h.Canvas);
        h.Settle();
        var stars = h.Named("Score, 0 of 5");
        Check(MathF.Abs(stars.Width - (5 * 32 + 4 * 6)) < 1);
        // A tap on the fourth star gives four; a tap on the same value clears it.
        float cell = 38;
        h.Tap((stars.X + cell * 3 + 16, stars.Y + 16));
        Check(rating.Value == 4 && committed[^1] == 4);
        h.Tap((stars.X + cell * 3 + 16, stars.Y + 16));
        Check(rating.Value == 0);
        // Half stars: the left half of the third star is 2.5; a drag follows the finger.
        rating.AllowHalf = true;
        h.Tap((stars.X + cell * 2 + 6, stars.Y + 16));
        Check(rating.Value == 2.5);
        h.Drag((stars.X + 4, stars.Y + 16), (stars.X + cell * 4 + 30, stars.Y + 16));
        Check(rating.Value == 5 && committed[^1] == 5);
        // The pointer resting on the stars previews a value without changing it.
        h.Frame(stars.X + cell + 4, stars.Y + 16);
        h.Frame(stars.X + cell + 4, stars.Y + 16);
        Check(rating.HoverValue == 1.5 && rating.Value == 5);
        h.Frame(5, 650);
        Check(rating.HoverValue == -1);
        // Screen readers and arrow keys step by a half star.
        ulong input = h.IdOf("Score, 5 of 5");
        Check(h.Canvas.Perform(input, SemanticAction.Decrement));
        h.Settle();
        Check(rating.Value == 4.5);
        Check(h.Canvas.SetFocus(input));
        h.Frame(input: PreviewInput.Left);
        h.Settle();
        Check(rating.Value == 4);
        // Read-only shows the stars but takes no taps.
        rating.ReadOnly = true;
        h.Settle();
        h.Tap((stars.X + 6, stars.Y + 16));
        Check(rating.Value == 4);
    }

    static void PaginationTests()
    {
        Check(Pagination.Items(5, 2).SequenceEqual([0, 1, 2, 3, 4]));
        Check(Pagination.Items(20, 0).SequenceEqual([0, 1, 2, 3, 4, -1, 19]));
        Check(Pagination.Items(20, 10).SequenceEqual([0, -1, 9, 10, 11, -1, 19]));
        Check(Pagination.Items(20, 19).SequenceEqual([0, -1, 15, 16, 17, 18, 19]));
        Check(Pagination.Items(20, 3).SequenceEqual([0, 1, 2, 3, 4, -1, 19]));
        Check(Pagination.Items(20, 4).SequenceEqual([0, -1, 3, 4, 5, -1, 19]));
        using var h = new Harness();
        var large = new Pagination(4000) { TotalItems = int.MaxValue, PageSize = 20, Page = int.MaxValue };
        Check(large.PageCount == 107374183 && large.Range == (2147483640, int.MaxValue));
        large.TotalItems = 2147483640;
        Check(large.PageCount == 107374182 && large.Range == (2147483620, 2147483640));
        large.TotalItems = 0;
        Check(large.PageCount == 1 && large.Range == (0, 0));
        large.TotalItems = int.MaxValue;
        large.PageSize = int.MaxValue;
        Check(large.PageCount == 1 && large.Range == (0, int.MaxValue));
        var last = Pagination.Items(int.MaxValue, int.MaxValue - 1, 3);
        Check(last.Contains(int.MaxValue - 3) && last[^1] == int.MaxValue - 1);
        large.PageCount = int.MaxValue;
        large.PageSize = 2;
        large.Page = int.MaxValue - 1;
        Check(large.Range == (int.MaxValue, int.MaxValue));
        large.PageSizes.AddRange([2, 4]);
        large.HandleEvent(h.Canvas, new WidgetEvent { Id = 4003, Type = EventType.Change, Value = 1 });
        Check(large.Page == 1073741823);

        var pages = new Pagination(2000) { TotalItems = 245, PageSize = 20 };
        pages.PageSizes.AddRange([10, 20, 50]);
        var visited = new List<int>();
        pages.Changed += () => h.Dirty = true;
        pages.PageChanged += visited.Add;
        h.Build = t => pages.Build(t, 2);
        h.Handle = e => pages.HandleEvent(h.Canvas, e);
        h.Settle();
        Check(pages.PageCount == 13 && h.Shows("Page 1, current page") && h.Shows("Page 13") && !h.Shows("Page 7"));
        Check(h.Canvas.GetText(2004) == "1–20 of 245");
        h.Tap(Harness.Middle(h.Named("Next page")));
        Check(pages.Page == 1 && visited[^1] == 1);
        h.Tap(Harness.Middle(h.Named("Page 13")));
        Check(pages.Page == 12 && h.Shows("Page 13, current page") && h.Canvas.GetText(2004) == "241–245 of 245");
        // The last page has no next.
        h.Tap(Harness.Middle(h.Named("Next page")));
        Check(pages.Page == 12);
        // A new page size keeps the first item on screen: item 241 is on page 5 of 50.
        pages.HandleEvent(h.Canvas, new WidgetEvent { Id = 2003, Type = EventType.Change, Value = 2 });
        h.Settle();
        Check(pages.PageSize == 50 && pages.Page == 4 && pages.PageCount == 5);
        pages.ReadOnly = true;
        h.Settle();
        h.Tap(Harness.Middle(h.Named("Previous page")));
        Check(pages.Page == 4);
    }

    static void BreadcrumbTests()
    {
        using var h = new Harness();
        var trail = new Breadcrumbs(3000) { MaxVisible = 4, AutoCollapse = false };
        trail.SetPath("Home", "Worlds", "Forest", "Deep woods", "Cave", "Level 2", "Room B", "Chest");
        var went = new List<int>();
        trail.Changed += () => h.Dirty = true;
        trail.Navigated += went.Add;
        h.Build = t => trail.Build(t, 2);
        h.Handle = e => trail.HandleEvent(h.Canvas, e);
        h.Update = () => trail.Update(h.Canvas);
        h.Settle();
        Check(trail.Hidden.SequenceEqual([1, 2, 3, 4]) && h.Shows("Chest, current page") && h.Shows("Level 2") && !h.Shows("Forest"));
        h.Tap(Harness.Middle(h.Named("Room B")));
        Check(went[^1] == 6);
        // "…" opens a menu of the folded levels; choosing one navigates there.
        h.Tap(Harness.Middle(h.Named("Show 4 more levels")));
        Check(h.Canvas.CloseMenu());
        trail.HandleEvent(h.Canvas, new WidgetEvent { Id = 3002, Type = EventType.Select, Value = 1 });
        Check(went[^1] == 2);
        trail.TrimOnNavigate = true;
        h.Tap(Harness.Middle(h.Named("Home")));
        Check(went[^1] == 0 && trail.Segments.Count == 1);
        // Too narrow for the whole trail: it folds until the current level fits.
        trail.SetPath("Home", "Worlds", "Forest", "Deep woods", "Cave", "Level 2");
        trail.MaxVisible = 10;
        trail.AutoCollapse = true;
        h.Width = 420;
        for (int i = 0; i < 12; ++i) h.Frame();
        Check(trail.Hidden.Count > 0 && h.Canvas.TryGetBounds(3112, out var last) && last.X + last.Width <= 420 - 20 + 1);
        h.Width = 1000;
        for (int i = 0; i < 12; ++i) h.Frame();
        Check(trail.Hidden.Count == 0);
    }

    static void WizardTests()
    {
        using var h = new Harness();
        var shortened = new Wizard(4000);
        int checks = 0, finishes = 0;
        shortened.Add("One", validate: () => { ++checks; return null; });
        shortened.Add("Two");
        shortened.Go(1);
        shortened.Steps.RemoveAt(1);
        shortened.Finished += () => ++finishes;
        Check(shortened.TryNext() && checks == 1 && finishes == 1 && shortened.Current == 0);
        shortened.Steps.Clear();
        Check(!shortened.TryNext());
        for (int i = 0; i < 17; ++i) shortened.Steps.Add(new WizardStep(i.ToString()));
        shortened.Go(16);
        Check(shortened.Current == 15 && shortened.IsLast && shortened.TryNext() && finishes == 2);
        shortened.Build(new WidgetTree(), 1);
        Check(shortened.Current == 15 && shortened.IsLast);

        var wizard = new Wizard(4000);
        bool named = false, finished = false;
        wizard.Add("Account", (t, c) => t.Add(new(90_000, Kind.Text, c) { Height = 30 }, "Your name"), () => named ? null : "Enter a name first");
        wizard.Add("Shipping", (t, c) => t.Add(new(90_001, Kind.Text, c) { Height = 30 }, "Address")).Subtitle = "Optional";
        wizard.Add("Payment");
        wizard.Changed += () => h.Dirty = true;
        wizard.Finished += () => finished = true;
        h.Build = t => wizard.Build(t, 2);
        h.Handle = e => wizard.HandleEvent(h.Canvas, e);
        h.Settle();
        Check(h.Shows("Step 1 of 3, Account, current") && h.Shows("Step 2 of 3, Shipping, not done") && h.Canvas.GetText(90_000) == "Your name");
        h.Tap(Harness.Middle(h.Named("Next")));
        Check(wizard.Current == 0 && wizard.Error == "Enter a name first" && h.Canvas.GetText(4005) == "Enter a name first");
        named = true;
        h.Tap(Harness.Middle(h.Named("Next")));
        Check(wizard.Current == 1 && wizard.IsDone(0) && wizard.Error == "" && h.Shows("Step 1 of 3, Account, done") && h.Canvas.GetText(90_001) == "Address");
        // A done step is a button back to it; a visited one ahead is too.
        h.Tap(Harness.Middle(h.Named("Step 1 of 3, Account, done")));
        Check(wizard.Current == 0);
        h.Tap(Harness.Middle(h.Named("Step 2 of 3, Shipping, not done")));
        Check(wizard.Current == 1);
        h.Tap(Harness.Middle(h.Named("Next")));
        Check(wizard.IsLast && h.Shows("Finish"));
        h.Tap(Harness.Middle(h.Named("Back")));
        Check(wizard.Current == 1);
        h.Tap(Harness.Middle(h.Named("Next")));
        h.Tap(Harness.Middle(h.Named("Finish")));
        Check(finished && wizard.IsDone(2));
        // The circles sit evenly, the lines between them level with their middles.
        var c1 = h.Bounds(4000 + 16 + 1);
        var c2 = h.Bounds(4000 + 16 + 8 + 1);
        var line = h.Bounds(4000 + 16 + 6);
        Check(MathF.Abs(line.Y + line.Height / 2 - (c1.Y + c1.Height / 2)) < .6f && c2.X > c1.X);
    }

    static void TagInputTests()
    {
        using var h = new Harness();
        var tags = new TagInput(5000) { MaxCount = 4 };
        tags.Suggestions.AddRange(["gamma", "garnet", "delta", "alpha"]);
        var rejected = new List<string>();
        tags.Changed += () => h.Dirty = true;
        tags.TagRejected += (tag, why) => rejected.Add(why);
        h.Build = t => { tags.Build(t, 2); tags.BuildPopup(t, 1); };
        h.Handle = e => tags.HandleEvent(h.Canvas, e);
        h.Update = () => tags.Update(h.Canvas);
        h.Settle();
        Check(h.Canvas.SetFocus(tags.Field));
        // A comma ends a tag; Enter ends one too.
        Check(h.Canvas.Edit(EditAction.Insert, "alpha,"));
        h.Settle();
        Check(tags.Tags.SequenceEqual(["alpha"]) && h.Canvas.GetText(tags.Field) == "");
        Check(h.Canvas.SetFocus(tags.Field) && h.Canvas.Edit(EditAction.Insert, " Beta ") && h.Canvas.Edit(EditAction.Submit));
        h.Settle();
        Check(tags.Tags.SequenceEqual(["alpha", "Beta"]));
        // Duplicates are refused (any case) and say why.
        Check(h.Canvas.SetFocus(tags.Field) && h.Canvas.Edit(EditAction.Insert, "ALPHA") && h.Canvas.Edit(EditAction.Submit));
        h.Settle();
        Check(tags.Tags.Count == 2 && rejected[^1].Contains("already") && h.Canvas.GetText(5004).Contains("already"));
        // Suggestions leave out tags already chosen; a tap adds one.
        Check(h.Canvas.SetFocus(tags.Field) && h.Canvas.Edit(EditAction.Insert, "a"));
        h.Settle();
        Check(tags.IsOpen && !tags.Shown.Contains("alpha") && tags.Shown.Contains("gamma"));
        h.Tap(Harness.Middle(h.Named("garnet")));
        Check(tags.Tags.SequenceEqual(["alpha", "Beta", "garnet"]) && !tags.IsOpen && h.Canvas.GetText(tags.Field) == "");
        // A chip's × removes it.
        h.Tap(Harness.Middle(h.Named("Remove Beta")));
        Check(tags.Tags.SequenceEqual(["alpha", "garnet"]));
        Check(tags.RemoveLast() && tags.Tags.SequenceEqual(["alpha"]));
        // At the limit the field goes away until a tag is removed.
        Check(tags.Add("x") && tags.Add("y") && tags.Add("z") && !tags.Add("w"));
        h.Settle();
        Check(!Ui_Exists(h.Canvas, tags.Field) && tags.Tags.Count == 4);
        tags.ReadOnly = true;
        h.Settle();
        Check(!h.Shows("Remove alpha") && h.Shows("alpha"));
    }

    static bool Ui_Exists(WidgetCanvas canvas, ulong id)
    {
        try { canvas.GetGeometry(id); return true; }
        catch (ArgumentException) { return false; }
    }

    static void GradientTests()
    {
        using var h = new Harness { Height = 900 };
        var gradient = new GradientEditor(6000);
        gradient.SetStops([new(0, 0x000000ff), new(1, 0xffffffff)]);
        var commits = 0;
        gradient.Changed += () => h.Dirty = true;
        gradient.GradientCommitted += _ => ++commits;
        h.Build = t => gradient.Build(t, 2);
        h.Handle = e => gradient.HandleEvent(h.Canvas, e);
        h.Settle();
        Check(gradient.Evaluate(.5f) == 0x808080ffu && gradient.Evaluate(-1) == 0x000000ffu);
        Check(gradient.ToText() == "0 #000000ff, 1 #ffffffff");
        Check(GradientEditor.TryParse(gradient.ToText(), out var roundTrip) && roundTrip.SequenceEqual(gradient.Stops));
        foreach (string invalid in new[] { "NaN", "Infinity", "-Infinity", "1e999", "-1e999" })
        {
            Check(!GradientEditor.TryParse($"{invalid} #ff0000, 1 #00ff00", out _));
            Check(!GradientEditor.TryParse($"0 #ff0000, {invalid}% #00ff00", out _));
        }
        Check(GradientEditor.TryParse("0 #ff0000, 50% #00ff0080, 1 #0000ff", out var parsed) && parsed.Count == 3 && parsed[1].Position == .5f && parsed[1].Color == 0x00ff0080u);
        // The bar fill carries the ends and the stops hint.
        var paint = new WidgetPaint();
        h.Canvas.Paint(paint);
        bool hinted = false;
        for (int i = 0; i < paint.Count; ++i) hinted |= paint.Commands[i].Owner == 6003 && paint.Stops(i).Contains("#ffffffff");
        Check(hinted);
        // A tap on the bar adds a stop with the color there; markers point at their place.
        var bar = h.Bounds(6001);
        h.Tap((bar.X + bar.Width / 4, bar.Y + bar.Height / 2));
        Check(gradient.Stops.Count == 3 && MathF.Abs(gradient.Stops[1].Position - .25f) < .01f && gradient.SelectedIndex == 1 && commits == 1);
        Check((gradient.Stops[1].Color >> 24) is >= 0x3c and <= 0x44);
        var marker = h.Bounds(6000 + 64 + 8);
        Check(MathF.Abs(marker.X + marker.Width / 2 - (bar.X + bar.Width / 4)) < 1.5f);
        // Dragging the marker moves the stop; its color stays.
        uint color = gradient.Stops[1].Color;
        h.Drag(Harness.Middle(marker), (bar.X + bar.Width * .75f, marker.Y + marker.Height / 2));
        Check(MathF.Abs(gradient.Stops[1].Position - .75f) < .01f && gradient.Stops[1].Color == color && commits == 2);
        // The picker sets the chosen stop's color.
        Check(h.Canvas.SetFocus(6000 + 512 + 102) && h.Canvas.Edit(EditAction.SelectAll) && h.Canvas.Edit(EditAction.Insert, "#ff0000") && h.Canvas.Edit(EditAction.Submit));
        h.Settle();
        Check(gradient.Stops[1].Color == 0xff0000ffu);
        // Arrow keys and screen readers move it too.
        Check(h.Canvas.Perform(6004, SemanticAction.Decrement));
        h.Settle();
        Check(gradient.Stops[1].Position < .75f);
        h.Tap(Harness.Middle(h.Named("Remove stop 2")));
        Check(gradient.Stops.Count == 2);
        // Dragging a stop far off the bar removes it; two stops always stay.
        gradient.AddStop(.5f);
        h.Settle();
        marker = h.Bounds(6000 + 64 + 8);
        h.Drag(Harness.Middle(marker), (marker.X, marker.Y + 220), 6);
        Check(gradient.Stops.Count == 2);
        gradient.ReadOnly = true;
        h.Settle();
        h.Tap((bar.X + bar.Width / 2, bar.Y + bar.Height / 2));
        Check(gradient.Stops.Count == 2);
        var box = new Widget(1, Kind.Box);
        string hint = gradient.ApplyTo(ref box);
        Check(box.Background == 0x000000ffu && box.BackgroundEnd == 0xffffffffu && hint.StartsWith("0 #000000ff"));
    }

    static void CurveTests()
    {
        using var h = new Harness { Height = 600 };
        var graph = new Graph();
        var editor = new CurveEditor(7000, graph);
        int commits = 0;
        editor.Changed += () => h.Dirty = true;
        editor.CurveCommitted += _ => ++commits;
        h.Build = t => editor.Build(t, 2);
        h.Handle = e => editor.HandleEvent(h.Canvas, e);
        h.Update = () => editor.Update(h.Canvas);
        h.Settle();
        Check(h.Shows("Key 1 of 2, time 0, value 0") && h.Shows("Key 2 of 2, time 1, value 1"));
        h.Tap(Harness.Middle(h.Named("Ease in")));
        Check(commits == 1 && graph.Keys[0].OutTangent.X == .42f && graph.Evaluate(.25f) < .2f && MathF.Abs(graph.Evaluate(1) - 1) < 1e-4f);
        h.Settle();
        // A double tap on the curve adds a key on it.
        var plot = h.Bounds(7010);
        var (mx, my, mnY, mxY) = editor.View;
        float Sx(float x) => plot.X + (x - mx) / (my - mx) * plot.Width;
        float Sy(float y) => plot.Y + plot.Height - (y - mnY) / (mxY - mnY) * plot.Height;
        float onCurve = graph.Evaluate(.5f);
        h.Tap((Sx(.5f), Sy(onCurve)));
        h.Tap((Sx(.5f), Sy(onCurve)));
        Check(graph.Keys.Count == 3 && MathF.Abs(graph.Keys[1].Position.X - .5f) < .02f && MathF.Abs(graph.Keys[1].Position.Y - onCurve) < .02f && editor.SelectedIndex == 1);
        // Dragging the key moves it; it cannot pass its neighbours.
        h.Drag((Sx(graph.Keys[1].Position.X), Sy(graph.Keys[1].Position.Y)), (Sx(.6f), Sy(.8f)));
        Check(MathF.Abs(graph.Keys[1].Position.X - .6f) < .02f && MathF.Abs(graph.Keys[1].Position.Y - .8f) < .02f);
        h.Drag((Sx(.6f), Sy(.8f)), (Sx(1.4f), Sy(.8f)));
        Check(graph.Keys[1].Position.X < 1 && graph.Keys.Count == 3);
        // The out handle sets the slope; the in handle turns with it.
        var key = graph.Keys[1];
        var handle = (Sx(key.Position.X + key.OutTangent.X), Sy(key.Position.Y + key.OutTangent.Y));
        h.Drag(handle, (handle.Item1, handle.Item2 - 40));
        key = graph.Keys[1];
        Check(key.OutTangent.Y > 0 && MathF.Abs(key.InTangent.Y / key.InTangent.X - key.OutTangent.Y / key.OutTangent.X) < 1e-3f);
        // Arrow keys move the chosen key's value.
        float before = graph.Keys[1].Position.Y;
        Check(h.Canvas.Perform(7021, SemanticAction.Increment));
        h.Settle();
        Check(graph.Keys[1].Position.Y > before);
        h.Tap(Harness.Middle(h.Named("Delete key")));
        Check(graph.Keys.Count == 2);
        // Zoom and pan change the view, not the curve.
        var view = editor.View;
        h.Tap(Harness.Middle(h.Named("Zoom in")));
        Check(editor.View.MaxX - editor.View.MinX < view.MaxX - view.MinX);
        h.Drag((plot.X + 300, plot.Y + 150), (plot.X + 200, plot.Y + 150));
        Check(editor.View.MinX > view.MinX && graph.Keys.Count == 2);
        editor.ReadOnly = true;
        h.Settle();
        h.Tap(Harness.Middle(h.Named("Linear")));
        Check(graph.Keys[0].OutTangent.X == .42f);
    }

    static void RippleTrimTests(bool locked)
    {
        using var h = new Harness { Width = 1100 };
        var timeline = new Timeline(8_000_000) { Duration = 20, PixelsPerSecond = 50, Ripple = true, Snapping = false };
        var row = timeline.AddTrack("Ripple");
        var first = timeline.AddClip(row, 1, 2);
        var next = timeline.AddClip(row, 3, 1);
        var barrier = timeline.AddClip(row, 5, 1);
        var last = timeline.AddClip(row, 6, 1);
        barrier.Locked = locked;
        timeline.Changed += () => h.Dirty = true;
        h.Build = t => timeline.Build(t, 2);
        h.Handle = e => timeline.HandleEvent(h.Canvas, e);
        h.Update = () => timeline.Update(h.Canvas, 0);
        h.Settle();
        var area = h.Bounds(8_000_013);
        float y = area.Y + timeline.RulerHeight + timeline.TrackHeight / 2;
        void Trim(float delta)
        {
            float x = area.X + (float)(first.End * timeline.PixelsPerSecond) - 6.25f;
            h.Drag((x, y), (x + delta, y));
            Check(first.End == next.Start && next.End <= barrier.Start && barrier.End == last.Start);
        }
        Trim(100);
        Check(first.End == (locked ? 4 : 5) && barrier.Start == (locked ? 5 : 7));
        Trim(-50);
        Check(first.End == (locked ? 3 : 4) && barrier.Start == (locked ? 5 : 6));
    }

    static void TimelineTests()
    {
        using var h = new Harness { Width = 1100 };
        var timeline = new Timeline(8_000_000) { Duration = 20, PixelsPerSecond = 50 };
        var anim = timeline.AddTrack("Animation", 0x45c8aeff);
        var audio = timeline.AddTrack("Audio", 0xf2c14eff);
        var walk = timeline.AddClip(anim, 1, 3, "Walk");
        var jump = timeline.AddClip(anim, 6, 2, "Jump");
        var music = timeline.AddClip(audio, 0, 8, "Music");
        int commits = 0;
        timeline.Changed += () => h.Dirty = true;
        timeline.ClipCommitted += _ => ++commits;
        h.Build = t => timeline.Build(t, 2);
        h.Handle = e => timeline.HandleEvent(h.Canvas, e);
        h.Update = () => timeline.Update(h.Canvas, 0);
        h.Settle();
        var area = h.Bounds(8_000_013);
        float X(double t) => area.X + (float)((t - timeline.Offset) * timeline.PixelsPerSecond);
        float Lane(int t) => area.Y + timeline.RulerHeight + t * timeline.TrackHeight + timeline.TrackHeight / 2;
        Check(h.Shows("Walk on Animation, from 0:01.00 to 0:04.00"));
        // Dragging a clip moves it and its start snaps to the end of another clip nearby.
        h.Drag((X(2), Lane(0)), (X(2) + 2.1f * 50 - 3, Lane(0)));
        Check(Math.Abs(walk.Start - 3) < 1e-6 && commits == 1 && timeline.Selected == walk);
        // The end snaps to the next clip's start (6) when dragged near it.
        h.Drag((X(walk.End) - 3, Lane(0)), (X(6) - 4, Lane(0)));
        Check(Math.Abs(walk.End - 6) < 1e-6 && walk.Start == 3);
        // Dragged down, the clip moves to the audio track (where Music fills the lane, so only with overlaps allowed).
        timeline.AllowOverlap = true;
        h.Drag((X(4), Lane(0)), (X(4), Lane(1)));
        Check(timeline.TrackOf(walk) == audio && anim.Clips.Count == 1);
        // The ruler scrubs the playhead; snapping is off when switched off.
        h.Drag((X(1), area.Y + 10), (X(7.33), area.Y + 10));
        Check(Math.Abs(timeline.Playhead - 7.33) < .03);
        h.Tap(Harness.Middle(h.Named("Snapping on")));
        Check(!timeline.Snapping);
        // Playing runs the playhead; it stops at the end.
        timeline.Playhead = 19;
        timeline.Playing = true;
        timeline.Update(h.Canvas, .5f);
        Check(Math.Abs(timeline.Playhead - 19.5) < 1e-6);
        timeline.Update(h.Canvas, 1);
        Check(timeline.Playhead == 20 && !timeline.Playing);
        // Zoom and keyboard.
        double pps = timeline.PixelsPerSecond;
        h.Tap(Harness.Middle(h.Named("Zoom in")));
        Check(timeline.PixelsPerSecond > pps);
        h.Tap(Harness.Middle(h.Named("Fit timeline")));
        Check(timeline.Offset == 0 && timeline.PixelsPerSecond * 20 <= area.Width);
        timeline.Select(jump);
        h.Settle();
        double start = jump.Start;
        Check(h.Canvas.Perform(8_000_019, SemanticAction.Increment));
        h.Settle();
        Check(jump.Start > start);
        h.Tap(Harness.Middle(h.Named("Delete clip")));
        Check(anim.Clips.Count == 0 && timeline.Selected is null);
        timeline.ReadOnly = true;
        h.Settle();
        double musicStart = music.Start;
        h.Drag((X(1), Lane(1)), (X(3), Lane(1)));
        Check(music.Start == musicStart);
    }

    static void CodeEditorTests()
    {
        // Colors: keywords, types, strings, comments and numbers in C#; keys and values in JSON.
        var code = new CodeEditor(9_000_000, "public class A { // hi\n    int x = 42; string s = \"<b>\";\n/* open\nstill */ var y = Foo(1);\n}");
        string blue = $"<color=#{code.KeywordColor >> 8:x6}>", green = $"<color=#{code.CommentColor >> 8:x6}>";
        Check(code.MarkupOf(0).StartsWith(blue + "public</color>") && code.MarkupOf(0).Contains(green + "<i>// hi</i></color>"));
        // Bold tokens (keywords by default) go to the line's bold copy; everything else there is clear.
        string bold = $"<color=#{code.KeywordColor:x8}>";
        Check(code.BoldMarkupOf(0) == bold + "public</color> " + bold + "class</color>");
        Check(code.BoldMarkupOf(1).StartsWith("    " + bold + "int</color> <color=#ffffff00>x</color>") && code.BoldMarkupOf(1).EndsWith(bold + "string</color>")
            && code.BoldMarkupOf(2) == "");
        Check(code.BoldMarkupOf(3).Contains("<color=#ffffff00>still */</color>") && code.BoldMarkupOf(3).EndsWith(bold + "var</color>"));
        Check(code.MarkupOf(1).Contains($"<color=#{code.NumberColor >> 8:x6}>42</color>") && code.MarkupOf(1).Contains("&quot;") == false
            && code.MarkupOf(1).Contains($"<color=#{code.StringColor >> 8:x6}>\"&lt;b&gt;\"</color>"));
        Check(code.MarkupOf(2) == green + "<i>/* open</i></color>" && code.MarkupOf(3).StartsWith(green + "<i>still */</i></color>"));
        // The theme decides: a bold comment, a plain keyword.
        code.Theme[CodeToken.Comment] = code.Theme[CodeToken.Comment] with { Bold = true, Italic = false };
        code.Theme[CodeToken.Keyword] = new(0x112233ffu);
        Check(code.MarkupOf(2) == green + "/* open</color>" && code.BoldMarkupOf(2) == $"<color=#{code.CommentColor:x8}>/* open</color>");
        Check(code.MarkupOf(0).StartsWith("<color=#112233>public</color>") && code.BoldMarkupOf(1) == "");
        code.Theme = CodeTheme.Light();
        Check(code.MarkupOf(0).StartsWith("<color=#0000ff>public</color>") && code.BoldMarkupOf(0).StartsWith("<color=#0000ffff>public"));
        Check(code.MarkupOf(3).Contains($"<color=#{code.MethodColor >> 8:x6}>Foo</color>"));
        var json = new CodeEditor(9_000_000, "{ \"name\": \"Aria\", \"level\": 7, \"ok\": true }", CodeLanguage.Json);
        Check(json.MarkupOf(0).Contains($"<color=#{json.PropertyColor >> 8:x6}>\"name\"</color>") && json.MarkupOf(0).Contains($"<color=#{json.StringColor >> 8:x6}>\"Aria\"</color>"));

        using var h = new Harness { Width = 1000, Height = 700 };
        var editor = new CodeEditor(9_000_000, "class A\n{\n}\n") { Height = 500 };
        string? changed = null;
        editor.Changed += () => h.Dirty = true;
        editor.TextChanged += t => changed = t;
        h.Build = t => editor.Build(t, 2);
        h.Handle = e => editor.HandleEvent(h.Canvas, e);
        h.Update = () => editor.Update(h.Canvas);
        h.Settle();
        // The colored line sits exactly where the field draws its text.
        var field = h.Bounds(editor.Field);
        var line0 = h.Bounds(9_000_000 + 0x100000);
        Check(MathF.Abs(line0.X - (field.X + 12)) < .01f && MathF.Abs(line0.Y - (field.Y + 4)) < .01f && MathF.Abs(line0.Height - 17 * 1.3f) < .01f);
        // The bold copy of "class" sits a bold stroke to the right of it, the same width.
        var heavy0 = h.Bounds(9_000_000 + 0xf00000);
        Check(MathF.Abs(heavy0.X - (line0.X + 17 * .035f)) < .01f && MathF.Abs(heavy0.Y - line0.Y) < .01f && heavy0.Width > 0 && heavy0.Width <= line0.Width);
        // Enter after "{" indents the new line; "}" between brackets lands on its own line below.
        Check(h.Canvas.SetFocus(editor.Field) && h.Canvas.SetSelection(9, 9));
        h.Frame();
        Check(editor.Caret == (2, 2));
        Check(h.Canvas.Edit(EditAction.NewLine));
        h.Settle();
        Check(editor.Text == "class A\n{\n    \n}\n" && changed == editor.Text && editor.Caret == (3, 5));
        // One undo takes back the Enter and the indentation and brackets it brought; redo brings them back.
        Check(h.Canvas.Edit(EditAction.Undo));
        h.Settle();
        Check(editor.Text == "class A\n{\n}\n" && editor.Caret == (2, 2));
        Check(h.Canvas.Edit(EditAction.Redo));
        h.Settle();
        Check(editor.Text == "class A\n{\n    \n}\n" && editor.Caret == (3, 5));
        Check(h.Canvas.Edit(EditAction.Insert, "int x;"));
        h.Settle();
        Check(editor.MarkupOf(2).Contains($"<color=#{editor.KeywordColor >> 8:x6}>int</color>") && h.Canvas.GetText(9_000_000 + 0x100000 + 2).Contains("int</color> x;"));
        // Tab indents to the next stop; with several lines chosen it indents them all, Shift+Tab takes it back.
        Check(h.Canvas.SetSelection(0, 0) && editor.Indent(h.Canvas, false));
        h.Settle();
        Check(editor.Text.StartsWith("    class A"));
        Check(h.Canvas.SetSelection(0, 20) && editor.Indent(h.Canvas, false));
        h.Settle();
        Check(editor.Text.StartsWith("        class A\n    {\n        int x;"));
        Check(editor.Indent(h.Canvas, true));
        h.Settle();
        Check(editor.Text.StartsWith("    class A\n{\n    int x;"));
        Check(h.Canvas.Edit(EditAction.Undo));
        h.Settle();
        // Undo takes the whole block back in one step, with the selection it had, and the editor follows it.
        Check(editor.Text.StartsWith("        class A\n    {\n        int x;") && h.Canvas.TryGetSelection(out var block)
            && block.Anchor == 0 && block.Caret == 36);
        Check(h.Canvas.Edit(EditAction.Redo));
        h.Settle();
        Check(editor.Text.StartsWith("    class A\n{\n    int x;") && h.Canvas.TryGetSelection(out block) && block.Anchor == 0 && block.Caret == 24);
        Check(h.Canvas.Edit(EditAction.Undo));
        h.Settle();

        // Thousands of lines: only those in view are built, and a keystroke costs little.
        var big = new System.Text.StringBuilder();
        for (int i = 0; i < 3000; ++i) big.Append("    public static int Value").Append(i).Append("(int x) => x * ").Append(i).Append("; // line ").Append(i).Append('\n');
        var clock = Stopwatch.StartNew();
        editor.Text = big.ToString();
        h.Settle();
        double load = clock.Elapsed.TotalMilliseconds;
        // New text in a focused field puts the caret at its end, and the view follows it there.
        Check(editor.LineCount == 3001 && !Ui_Exists(h.Canvas, 9_000_000 + 0x100000 + 500) && Ui_Exists(h.Canvas, 9_000_000 + 0x100000 + 2999));
        Check(h.Canvas.SetFocus(editor.Field) && h.Canvas.SetSelection(27, 27));
        h.Settle();
        h.Settle();
        Check(Ui_Exists(h.Canvas, 9_000_000 + 0x100000 + 3) && !Ui_Exists(h.Canvas, 9_000_000 + 0x100000 + 2999));
        int rebuilds = h.Rebuilds;
        clock.Restart();
        for (int i = 0; i < 60; ++i)
        {
            h.Canvas.Edit(EditAction.Insert, "x");
            h.Frame();
        }
        double typing = clock.Elapsed.TotalMilliseconds / 60;
        // Typing patches the colored line in place; the tree is rebuilt only when the longest line outgrows its room.
        Check(editor.LineCount == 3001 && editor.Text.StartsWith("    public static int Valuexxxx") && h.Rebuilds - rebuilds <= 3);
        clock.Restart();
        for (int i = 0; i < 20; ++i)
        {
            h.Canvas.Edit(EditAction.NewLine);
            h.Frame();
        }
        double newline = clock.Elapsed.TotalMilliseconds / 20;
        Check(editor.LineCount == 3021);
        // Indenting all of it is one undo step.
        string unindented = editor.Text;
        Check(h.Canvas.SetSelection(0, System.Text.Encoding.UTF8.GetByteCount(unindented)));
        clock.Restart();
        Check(editor.Indent(h.Canvas, false));
        h.Settle();
        double blockIndent = clock.Elapsed.TotalMilliseconds;
        Check(editor.Text != unindented && h.Canvas.Edit(EditAction.Undo));
        h.Settle();
        Check(editor.Text == unindented);
        // Moving to the end scrolls there and builds those lines.
        editor.GoToLine(h.Canvas, 3000);
        h.Settle();
        h.Settle();
        Check(Ui_Exists(h.Canvas, 9_000_000 + 0x100000 + 2999) && editor.Caret.Line == 3000);
        Console.WriteLine($"Code editor, 3000 lines: load {load:0.0} ms, keystroke {typing:0.00} ms, new line {newline:0.00} ms, indent all {blockIndent:0} ms (C# + native layout, preview).");
        editor.ReadOnly = true;
        h.Settle();
        string kept = editor.Text;
        Check(h.Canvas.SetFocus(editor.Field));
        h.Canvas.Edit(EditAction.Insert, "nope");
        h.Settle();
        Check(editor.Text == kept);
    }

    // Disabled controls dim their root and take no input; read-only ones mark their native value controls.
    static void StateTests()
    {
        var tree = new WidgetTree().Add(new(1, Kind.Stack));
        var rating = new Rating(100) { Enabled = false };
        rating.Build(tree, 1);
        var pages = new Pagination(200) { ReadOnly = true, PageCount = 3 };
        pages.PageSizes.Add(10);
        pages.Build(tree, 1);
        var timeline = new Timeline(1000);
        timeline.Enabled = false;
        timeline.Build(tree, 1);
        Check(tree.Nodes.ToArray().First(w => w.Id == 100).Options.HasFlag(Options.Disabled));
        Check(tree.Nodes.ToArray().First(w => w.Id == 203).Options.HasFlag(Options.ReadOnly));
        Check(tree.Nodes.ToArray().First(w => w.Id == 1000).Options.HasFlag(Options.Disabled));
        using var canvas = WidgetCanvas.CreatePreview();
        Check(!rating.HandleEvent(canvas, new WidgetEvent { Id = 101, Type = EventType.PointerDown }));
    }
}

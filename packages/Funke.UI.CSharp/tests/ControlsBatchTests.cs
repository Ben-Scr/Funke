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
        CodeEditorTests();
        StateTests();
        Console.WriteLine("Controls batch (tags, rating, pages, wizard, breadcrumbs, code, curve, gradient, timeline) passed.");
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

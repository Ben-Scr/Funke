using System;
using System.Collections.Generic;
using System.Linq;
using Funke.UI.Widgets;

static void Check(bool success, [System.Runtime.CompilerServices.CallerArgumentExpression("success")] string expression = "")
{
    if (!success) throw new Exception($"Funke.UI bridge assertion failed for {expression}");
}

// Limit changes update the view without emitting user input events.
{
    var span = new RangeSlider(1) { Max = 10 };
    var dial = new CircularSlider(101, 0, 100, 75) { Max = 10 };
    var number = new NumberField(201, 75) { Max = 10 };
    var date = new DatePicker(301, new DateTime(2026, 1, 1)) { Max = new DateTime(2025, 1, 1) };
    Check(span.High == 10 && dial.Fraction == 1 && number.Value == 10 && date.Date.Year == 2025);
    int refresh = 0, limitEdits = 0;
    span.Changed += () => refresh++;
    span.RangeChanged += (_, _) => limitEdits++;
    dial.Changed += () => refresh++;
    dial.ValueChanged += _ => limitEdits++;
    number.Changed += () => refresh++;
    number.ValueChanged += _ => limitEdits++;
    date.Changed += () => refresh++;
    date.DateChanged += _ => limitEdits++;
    span.Max = 5;
    dial.Max = 5;
    number.Max = 5;
    date.Max = new DateTime(2024, 12, 31);
    Check(refresh == 4 && limitEdits == 0);
    Check(span.High == 5 && dial.Value == 5 && number.Value == 5 && date.Shown == (2024, 12));
    span.MinGap = 9;
    span.Min = 3;
    Check(span.Low == 3 && span.High == 5 && limitEdits == 0);
    var gap = new RangeSlider(501, 20, 25) { MinGap = 10 };
    Check(gap.High - gap.Low >= 10);
}

using var canvas = WidgetCanvas.CreatePreview();
Check(!WidgetScene.UnmountAll() && !WidgetScene.RestoreAuthored());
canvas.SetTheme(new Theme { FontSize = 22 });
var tree = new WidgetTree()
    .Add(new(1, Kind.Column) { Gap = 4 })
    .Add(new(2, Kind.Button, 1) { Height = 44 }, "Öffnen 🎮")
    .Add(new(3, Kind.Progress, 1) { Height = 12 })
    .Add(new(4, Kind.Toggle, 1) { Height = 20 });

Check(tree.TextUtf8(1).SequenceEqual("Öffnen 🎮"u8) && tree.TextUtf8(2).IsEmpty);
canvas.Submit(tree);
Check(canvas.Preview(320, 200, x: 10, y: 10, input: PreviewInput.Down | PreviewInput.Held).Pointer);
Check(canvas.Preview(320, 200, x: 10, y: 10, input: PreviewInput.Up).Navigation);
Span<WidgetEvent> events = stackalloc WidgetEvent[8];
Check(canvas.Poll(events) == 2 && events[1].Type == EventType.Click && events[1].Id == 2);
Check(canvas.TryGetBounds(3, out var bar) && bar.Y == 48 && bar.Width == 320);
var patches = canvas.Stats.Patches;
canvas.Change([new(3, .75f), new(4, 1)]);
canvas.SetText(2, "閉じる");
// The progress bar and label patch in place; the toggle slides over its default 0.18 s instead.
Check(canvas.GetValue(3) == .75f && canvas.GetValue(4) == 1 && canvas.Stats.Patches == patches + 2);
canvas.Preview(320, 200, input: PreviewInput.Next);
canvas.Preview(320, 200, input: PreviewInput.Activate);
Check(canvas.Poll(events) == 3 && events[2].Type == EventType.Change && events[2].Value == 0);
// A second widget with a used key is left out and reported instead of failing the whole tree.
canvas.Submit(tree.Add(new(2, Kind.Text)));
Check(canvas.DuplicateKeys.Count == 1 && canvas.DuplicateKeys[0].Second == Kind.Text && canvas.TryGetWidget(2, out var kept)
    && kept.Spec.Type == Kind.Button);
canvas.Dispose();
try { canvas.SetValue(3, 0); throw new Exception("Disposed canvas accepted"); }
catch (ObjectDisposedException) { }

using var view = new Counter();
view.Update();
view.Canvas.Preview(120, 80);
view.Update();
Check(view.Builds == 1);
view.Canvas.Preview(120, 80, input: PreviewInput.Next);
view.Canvas.Preview(120, 80, input: PreviewInput.Activate);
view.Update();
Check(view.Builds == 2 && view.Canvas.GetValue(2) == .5f);
view.Canvas.Preview(120, 80);
Check(view.Canvas.Stats.Layouts == 1);
using (var charge = new ChargeBar())
{
    charge.Update();
    for (int frame = 1; frame <= 120; ++frame)
    {
        charge.SetCharge(frame / 120f);
        charge.Update();
        charge.Canvas.Preview(200, 80);
        Check(charge.Canvas.GetValue(2) == frame / 120f);
    }
    Check(charge.Builds == 1);
    charge.Rename("Full");
    charge.Update();
    Check(charge.Builds == 2 && charge.Canvas.GetValue(2) == 1 && charge.Canvas.GetText(3) == "100 %");
}
using (var choices = WidgetCanvas.CreatePreview())
{
    choices.Submit(new WidgetTree()
        .Add(new(1, Kind.Column) { Width = Size.Fill, Height = Size.Fit })
        .Add(new(2, Kind.Segmented, 1) { Height = 40 }, "Low\nMedium\nHigh"));
    choices.Preview(300, 100);
    choices.Preview(300, 100, x: 250, y: 20, input: PreviewInput.Down);
    choices.Preview(300, 100, x: 250, y: 20, input: PreviewInput.Up);
    Span<WidgetEvent> chosen = stackalloc WidgetEvent[8];
    int chosenCount = choices.Poll(chosen), index = -1;
    foreach (var e in chosen[..chosenCount]) if (e.Type == EventType.Change) index = e.Index;
    Check(index == 2);
}
var list = new WidgetTree().VirtualList(new(1, Kind.Scroll) { Height = 120 }, 2, 100,
    100000, 24, 0, static (ui, i, row) => ui.Add(row, i.ToString()));
Check(list.Count == 9);
view.Canvas.Submit(list);
view.Canvas.Preview(120, 120, x: 10, y: 10, wheel: -1);
Check(view.Canvas.GetValue(1) == 40);
using var advanced = WidgetCanvas.CreatePreview();
advanced.Submit(new WidgetTree()
    .Add(new(1, Kind.TextField) { Height = 32 }, "Café")
    .Add(new(2, Kind.RichText) { Height = 32, Y = 40 }, "<b>Rich</b>")
    .Add(new(3, Kind.Slider) { Height = 20, Y = 80, Material = 456 })
    .Add(new(4, Kind.Toggle) { Height = 20, Y = 110 }));
advanced.Preview(200, 150, input: PreviewInput.Next);
Check(advanced.FocusedField == 1 && advanced.Edit(EditAction.SelectAll));
Check(advanced.Selection == "Café" && advanced.Edit(EditAction.Insert, "日本語"));
Check(advanced.Edit(EditAction.Backspace) && advanced.GetText(1) == "日本");
advanced.SetText(1, new string('ß', 600));
Check(advanced.GetText(1).Length == 600);
Check(advanced.Touch(12, Contact.Begin, 20, 85));
Check(advanced.Touch(13, Contact.Begin, 20, 115));
Check(advanced.Touch(12, Contact.End, 70, 85));
Check(advanced.Touch(13, Contact.End, 20, 115));
// The knob center follows the finger: (70 - knob/2) / (width - knob) with a 20-unit knob on a 200-unit slider.
Check(Math.Abs(advanced.GetValue(3) - 60f / 180f) < .001f && advanced.GetValue(4) == 1);
advanced.Animate(2, new() { To = new() { X = 100, Opacity = .5f }, Duration = 1, Easing = Curve.Linear });
advanced.Preview(200, 150, .5f);
Check(advanced.GetPose(2).X == 50 && advanced.GetPose(2).Opacity == .75f);
Check(advanced.StopAnimation(2, true) && advanced.GetPose(2).X == 100);
Check(advanced.GetText(2) == "<b>Rich</b>");
var paint = new WidgetPaint();
advanced.Paint(paint);
bool material = false, rich = false, field = false;
for (int i = 0; i < paint.Count; ++i)
{
    var cmd = paint.Commands[i];
    material |= cmd.Material == 456 && cmd.Bounds.Y == 80;
    rich |= cmd.Rich && paint.TextUtf8(i).SequenceEqual("<b>Rich</b>"u8);
    field |= cmd.Left && paint.TextUtf8(i).Length == 1200;
}
Check(material && rich && field);
advanced.Submit(new WidgetTree().Add(new(20, Kind.Text) { Options = Options.SafeArea }, "Å"));
advanced.Preview(200, 150, safe: new(5, 6, 8, 9));
advanced.Paint(paint);
Check(paint.Count == 1 && paint.TextUtf8(0).SequenceEqual("Å"u8));
Check(paint.Commands[0].Bounds.Width == 187 && paint.Commands[0].Bounds.Y == 6);
advanced.Submit(new WidgetTree());
advanced.Paint(paint);
Check(paint.Count == 0);
using var notes = WidgetCanvas.CreatePreview();
notes.Submit(new WidgetTree()
    .Add(new(1, Kind.Stack) { X = 10, Width = 260 })
    .Add(new(2, Kind.TextField, 1) { Options = Options.Multiline, Height = 100 })
    .Add(new(3, Kind.Text, 1) { Height = 20, Y = 120 }, "Caption"));
notes.Preview(320, 200, input: PreviewInput.Next);
Check(notes.IsMultiline && notes.FocusedField == 2);
Check(notes.Edit(EditAction.Insert, "Café\r\n東京"));
Check(notes.Edit(EditAction.NewLine) && notes.GetText(2) == "Café\n東京\n");
Check(notes.Edit(EditAction.Up) && notes.Edit(EditAction.End, extend: true));
Check(notes.Selection == "東京");
Check(notes.Edit(EditAction.DocumentStart) && notes.Edit(EditAction.Down));
Check(notes.Edit(EditAction.DocumentEnd, extend: true) && notes.Selection == "東京\n");
Check(notes.Edit(EditAction.Submit));
int eventCount = notes.Poll(events);
Check(eventCount == 4 && events[eventCount - 1].Type == EventType.Submitted);
Check(notes.HitTest(20, 130) == 3 && notes.HitTest(1, 1) == 0);
var geometry = notes.GetGeometry(2);
Check(geometry.Width == 0 && geometry.Height == 100);
geometry.X = 16;
geometry.Width = 72;
notes.SetGeometry(2, geometry);
Check(notes.HitTest(20, 20) == 1 && notes.HitTest(30, 20) == 2);
Check(notes.TryGetBounds(2, out var resolved) && resolved.X == 26 && resolved.Width == 72);
notes.Paint(paint);
Check(paint.Count > 3);
try { notes.SetGeometry(2, new() { Height = float.NaN }); throw new Exception("Invalid size accepted"); }
catch (ArgumentException) { }
Check(notes.GetGeometry(2).Width == 72);
Check(!WidgetScene.TryGetSelection(out _) && !WidgetScene.CanUndo && !WidgetScene.CanRedo);
Check(!WidgetScene.Save() && !WidgetScene.Undo() && !WidgetScene.Redo());
try { WidgetScene.Open(1); throw new Exception("Editor operation accepted outside editor"); }
catch (InvalidOperationException) { }
var snapshot = notes.Snapshot();
Check(snapshot.Items.Count == 3 && snapshot[2].Text == "Café\n東京\n" && snapshot[2].Spec.Width == 72);
try { snapshot.Commit(); throw new Exception("Untargeted commit accepted"); }
catch (InvalidOperationException) { }
using var copy = WidgetCanvas.CreatePreview();
snapshot.Preview(copy);
Check(copy.GetText(2) == notes.GetText(2));
var range = WidgetTree.GetListRange(200, 200, 500, 20, 1);
Check(range.First == 9 && range.End == 21 && range.ContentHeight == 10000);
Check(notes.Focused == 2 && notes.SetSelection(6, 12) && notes.Selection == "東京");
Check(!notes.SetSelection(7, 12));
Check(notes.Edit(EditAction.Insert, "Paris"));
Check(notes.TryGetSelection(out var selection) && selection.CanUndo && !selection.CanRedo);
Check(notes.Edit(EditAction.Undo) && notes.Selection == "東京");
Check(notes.TryGetSelection(out selection) && selection.Anchor == 6 && selection.Caret == 12 && selection.CanRedo);
Check(notes.Edit(EditAction.Redo) && notes.GetText(2) == "Café\nParis\n");
Check(notes.Edit(EditAction.WordLeft) && notes.Edit(EditAction.WordRight, extend: true) && notes.Selection == "Paris\n");
Check(notes.Edit(EditAction.DeleteWordLeft) && notes.GetText(2) == "Café\n");
Check(notes.Edit(EditAction.DocumentStart) && notes.Edit(EditAction.DeleteWordRight) && notes.GetText(2) == "");
Check(notes.SetFocus(0) && !notes.TryGetSelection(out _) && !notes.SetFocus(3));

using var strip = WidgetCanvas.CreatePreview();
strip.Submit(new WidgetTree().VirtualList(new(1, Kind.Scroll) { Width = 120, Options = Options.Horizontal },
    2, 100, 1000, 40, 0, static (list, _, item) => { item.Type = Kind.Button; list.Add(item); }));
strip.Layout(300, 100);
Check(strip.SetFocus(104) && strip.Focused == 104 && strip.FocusedField == 0);
Check(strip.TryGetScroll(1, out var metrics) && metrics.Horizontal && metrics.Offset == 80
    && metrics.Viewport == 120 && metrics.Limit == 39880);
Check(strip.ScrollIntoView(100) && strip.TryGetBounds(100, out var first) && first.Contains(0, 0) && !first.Contains(40, 0));
Check(!strip.TryGetScroll(100, out _) && !strip.ScrollIntoView(500));
strip.Submit(new WidgetTree().Add(new(3, Kind.Wrap) { Height = -1, Gap = 5 })
    .Add(new(4, Kind.Button, 3) { Width = 70, Height = 30 })
    .Add(new(5, Kind.Button, 3) { Width = 70, Height = 30 }));
strip.Layout(140, 200);
Check(strip.TryGetBounds(5, out var wrapped) && wrapped.Y == 35);
strip.Layout(150, 200);
Check(strip.TryGetBounds(5, out wrapped) && wrapped.X == 75 && wrapped.Y == 0);

using var measured = WidgetCanvas.CreatePreview();
measured.SetMeasure(static (text, size, rich) => rich ? 105 : text.Length * 10, 1,
    static (text, offset, forward) => forward ? text.Length : 0);
measured.Submit(new WidgetTree()
    .Add(new(1, Kind.RichText) { Width = -1, Height = 20 }, "<b>Rich</b>")
    .Add(new(2, Kind.TextField) { Y = 40, Height = 40 }, "123"));
measured.Layout(320, 100);
Check(measured.TryGetBounds(1, out var richRect) && richRect.Width == 105);
Check(measured.Update(input: PreviewInput.Next).Navigation);
Check(measured.Edit(EditAction.Backspace) && measured.GetText(2) == "");
measured.SetMeasure(static (text, size, rich) => throw new FormatException("Bad measure"), 2);
try { measured.Layout(320, 100); throw new Exception("Callback exception lost"); }
catch (InvalidOperationException e) when (e.InnerException is FormatException) { }
measured.SetMeasure(null, 3);
measured.Layout(320, 100);
Check(measured.TryGetBounds(1, out richRect) && richRect.Width > 0);
using var form = WidgetCanvas.CreatePreview();
var formTree = new WidgetTree()
    .Add(new(1, Kind.Grid) { Columns = 2, RowHeight = 48, Gap = 4 })
    .Add(new(2, Kind.Dropdown, 1) { Value = 1 }, "Low\nMedium\nHigh", "Quality")
    .Add(new(3, Kind.TextField, 1) { Options = Options.Multiline }, "ABC", "表示名")
    .Add(new(4, Kind.Button, 1) { Options = Options.Draggable, DragGroup = 7 }, "Card")
    .Add(new(5, Kind.Box, 1) { Options = Options.DropTarget, DragGroup = 7 }, "", "Hand")
    .Add(new(6, Kind.Text, 1) { Options = Options.ExcludeSemantics }, "Decoration");
Check(formTree.AccessibleNameUtf8(2).SequenceEqual("表示名"u8));
form.Submit(formTree);
form.Layout(404, 180);
Check(form.TryGetBounds(3, out var cell) && cell.X == 204 && cell.Width == 200 && cell.Height == 48);
Check(form.SetDropdownOpen(2, true) && form.Perform(2, SemanticAction.Increment));
Check(form.TryGetDropdown(2, out var dropdown) && dropdown.Open && dropdown.Highlighted == 2 && dropdown.Count == 3);
var semantics = new SemanticTree();
form.Semantics(semantics);
Check(semantics.Count == 5 && semantics.Nodes[1].Type == Role.Dropdown && semantics.Nodes[1].Parent == 1);
Check(semantics.Nodes[1].State.HasFlag(SemanticState.Expanded) && semantics.TextUtf8(1).SequenceEqual("High"u8));
Check(semantics.NameUtf8(2).SequenceEqual("表示名"u8) && semantics.Nodes[2].Actions.HasFlag(SemanticAction.Focus));
Check(form.Perform(2, SemanticAction.Activate) && form.GetValue(2) == 2);
Check(form.SetFocus(3) && form.CanEdit && form.SetSelection(0, 3));
Check(form.SetComposition("東京", 3, 3) && form.GetText(3) == "ABC");
Check(form.TryGetComposition(out var ime) && ime == new Composition("東京", 3, 3));
Check(form.Snapshot()[3].AccessibleName == "表示名" && form.Snapshot()[3].Text == "ABC");
Check(form.CommitComposition() && form.GetText(3) == "東京" && form.Edit(EditAction.Undo));
Check(form.SetComposition(new string('é', 200)) && form.TryGetComposition(out ime) && ime.Start == 400);
Check(form.CancelComposition() && !form.TryGetComposition(out _) && form.Selection == "ABC");
while (form.Poll(events) != 0) { }
Check(form.ScreenReaderEnabled && form.ScreenReaderAdapter == ScreenReaderAdapter.None);
Check(!form.TryGetScreenReaderBounds(3, out var unpublished) && unpublished.Width == 0);
Check(!form.TryGetScreenReaderBounds(3, out _, 1) && form.ScreenReaderHitTest(50, 70) == 0);
form.ScreenReaderEnabled = false;
form.Semantics(semantics);
Check(!form.ScreenReaderEnabled && semantics.Count == 5);
form.ScreenReaderEnabled = true;
var marked = new KeyboardState("東京", 6, 3, 0, 6);
Check(form.ApplyKeyboardEdit(marked) && form.TryGetKeyboardState(out var keyboard) && keyboard == marked);
Check(!form.ApplyKeyboardEdit(new("東京", 1, 1)) && form.GetText(3) == "ABC");
Check(form.ApplyKeyboardEdit(new("東京", 6, 6)) && form.GetText(3) == "東京" && form.Edit(EditAction.Undo));
Check(form.ApplyKeyboardEdit(new("", 0, 0)) && form.TryGetKeyboardState(out keyboard) && keyboard.Text == "");
var longField = new KeyboardState(new string('é', 300) + "🙂", 600, 604);
Check(form.ApplyKeyboardEdit(longField) && form.TryGetKeyboardState(out keyboard) && keyboard == longField);
Check(form.Edit(EditAction.Undo) && form.Edit(EditAction.Undo) && form.GetText(3) == "ABC");
Check(form.SetFocus(0) && !form.TryGetKeyboardState(out _) && !form.ApplyKeyboardEdit(marked));
int edits = 0;
while ((eventCount = form.Poll(events)) > 0)
    foreach (var e in events[..eventCount])
        if (e.Type == EventType.Edited) ++edits;
Check(edits == 6);
Check(form.Perform(4, SemanticAction.PickUp) && form.Drag.Source == 4 && form.CancelDrag());
form.Poll(events);
form.Update(x: 50, y: 70, input: PreviewInput.Down);
form.Update(x: 250, y: 70, input: PreviewInput.Held);
Check(form.Drag.Active && form.Drag.Target == 5 && form.Drag.X == 250);
form.Update(x: 250, y: 70, input: PreviewInput.Up);
bool dropped = false;
foreach (var evt in events[..form.Poll(events)])
    dropped |= evt.Type == EventType.Drop && evt.Id == 5 && evt.Related == 4;
Check(dropped && !form.Drag.Active);

// Theme corners and borders reach controls; widget values override them.
using (var shapes = WidgetCanvas.CreatePreview())
{
    shapes.SetTheme(new Theme { Radius = 8, BorderWidth = 2, Border = 0x112233ff });
    shapes.Submit(new WidgetTree()
        .Add(new(1, Kind.Column))
        .Add(new(2, Kind.Button, 1) { Height = 40 }, "Rounded")
        .Add(new(3, Kind.Box, 1) { Height = 40, Background = 0x00ff00ff, Radius = 12, BorderWidth = 3, BorderColor = 0xff0000ff }));
    shapes.Preview(200, 200);
    var shapePaint = new WidgetPaint();
    shapes.Paint(shapePaint);
    bool buttonRounded = false, buttonBorder = false, boxRounded = false, boxBorder = false;
    foreach (var d in shapePaint.Commands)
    {
        buttonRounded |= d.Ring == 0 && d.Radius == 8 && d.Bounds.Y == 0;
        buttonBorder |= d.Ring == 2 && d.Radius == 8 && d.Color == 0x112233ff;
        boxRounded |= d.Ring == 0 && d.Radius == 12 && d.Color == 0x00ff00ff;
        boxBorder |= d.Ring == 3 && d.Color == 0xff0000ff;
    }
    Check(buttonRounded && buttonBorder && boxRounded && boxBorder);
    bool negativeRejected = false;
    try { shapes.SetTheme(new Theme { Radius = -1 }); } catch (ArgumentException) { negativeRejected = true; }
    Check(negativeRejected);
}

// Scaling belongs to mounted screen canvases; previews lay out in the size they are given.
Check(form.ScaleFactor == 1);
Check(new CanvasScaling().Factor == 1 && new CanvasScaling().Mode == ScaleMode.Project);
bool rejected = false;
try { _ = form.Scaling; } catch (InvalidOperationException) { rejected = true; }
Check(rejected);
rejected = false;
try { form.Scaling = new CanvasScaling(ScaleMode.Fixed, 0); } catch (ArgumentOutOfRangeException) { rejected = true; }
Check(rejected);
rejected = false;
try { form.Scaling = new CanvasScaling(ScaleMode.Fixed, 2); } catch (InvalidOperationException) { rejected = true; }
Check(rejected);
// Components, menus, rotation and right to left cross the bridge intact.
using (var kit = WidgetCanvas.CreatePreview())
{
    var items = new WidgetTree()
        .Add(new(1, Kind.Segmented) { Width = 300, Height = 40 }, "A\nB\nC")
        .Add(new(2, Kind.Checkbox) { Width = 200, Height = 40, Y = 50 }, "Check")
        .Add(new(3, Kind.Text) { Options = Options.RightToLeft, Width = 200, Height = 40, Y = 100 }, "Text");
    kit.Submit(items);
    kit.Preview(400, 300, x: 250, y: 20, input: PreviewInput.Down | PreviewInput.Held);
    kit.Preview(400, 300, x: 250, y: 20, input: PreviewInput.Up);
    Check(kit.GetValue(1) == 2);
    kit.Preview(400, 300, x: 300, y: 120, input: PreviewInput.Secondary);
    var menuEvents = new WidgetEvent[8];
    int found = kit.Poll(menuEvents);
    bool context = false;
    for (int i = 0; i < found; ++i) context |= menuEvents[i].Type == EventType.ContextMenu && menuEvents[i].Id == 3;
    Check(context);
    Check(kit.OpenMenu(3, 20, 120, ["Copy", "Paste"]) && kit.CloseMenu() && !kit.CloseMenu());
    kit.Animate(2, new WidgetAnimation { To = new() { Rotation = 30 }, Duration = 0, Channels = AnimationChannels.Rotation });
    Check(kit.GetPose(2).Rotation == 30 && kit.GetPose(2).Opacity == 1);
    var kitPaint = new WidgetPaint();
    kit.Paint(kitPaint);
    bool turned = false, rtl = false;
    foreach (var draw in kitPaint.Commands)
    {
        turned |= draw.Rotation == 30;
        rtl |= draw.RightToLeft;
    }
    Check(turned && rtl);
    Check(new Theme().Scrim == 0x0000008c);
    // The native Theme ends with the scrollbar fields; canvases refuse a mismatched size at creation.
    Check(new Theme().ScrollbarWidth == 6 && System.Runtime.CompilerServices.Unsafe.SizeOf<Theme>() == 64 && (uint)Options.NoScrollbar == 4194304);
    Check(UiPalette.Dark.ToTheme().Scrollbar != 0);
}
// Docking: tabs join, split off, reorder, overflow, close and float through the real drag path; layouts save and load.
using (var dockCanvas = WidgetCanvas.CreatePreview())
{
    var dock = new DockSpace(10_000);
    foreach (var (key, title) in new[] { ("a", "Alpha"), ("b", "Beta"), ("c", "Gamma") })
        dock.AddPanel(key, title, (t, content) => t.Add(new(20_000 + (ulong)key[0], Kind.Text, content), title + " body"));
    dock.Dock("a");
    dock.Dock("b");
    dock.Dock("c", "a", DockSide.Right);
    Check(dock.SaveLayout() == "H(0.5:[a,b|1],0.5:[c|0])" && dock.ActivePanel == "c");
    bool dirty = true;
    var closedPanels = new List<string>();
    dock.Changed += () => dirty = true;
    dock.PanelClosed += closedPanels.Add;
    var dockPaint = new WidgetPaint();
    var dockSemantics = new SemanticTree();
    var dockEvents = new WidgetEvent[64];
    float width = 806, height = 600;
    void Frame(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
    {
        // Like a WidgetView: rebuild when the dock changed, then one frame of input.
        if (dirty)
        {
            dirty = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            dock.Build(tree, 1);
            dockCanvas.Submit(tree);
        }
        dockCanvas.Preview(width, height, 1 / 60f, x: x, y: y, input: input);
        int count = dockCanvas.Poll(dockEvents);
        for (int i = 0; i < count; ++i) dock.HandleEvent(dockCanvas, dockEvents[i]);
        dock.Update(dockCanvas);
    }
    // These read the last frame: a frame without input here would end a drag.
    (float X, float Y) Center(string text, float minX = 0)
    {
        dockCanvas.Paint(dockPaint);
        for (int i = dockPaint.Count - 1; i >= 0; --i)
            if (System.Text.Encoding.UTF8.GetString(dockPaint.TextUtf8(i)) == text && dockPaint.Commands[i].Bounds.X >= minX)
            {
                var b = dockPaint.Commands[i].Bounds;
                return (b.X + b.Width / 2, b.Y + b.Height / 2);
            }
        throw new Exception($"No '{text}' drawn");
    }
    WidgetRect Named(string name)
    {
        dockCanvas.Semantics(dockSemantics);
        for (int i = 0; i < dockSemantics.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(dockSemantics.NameUtf8(i)) == name) return dockSemantics.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    bool Shows(string name)
    {
        try { Named(name); return true; } catch (Exception) { return false; }
    }
    (float X, float Y) Middle(WidgetRect r) => (r.X + r.Width / 2, r.Y + r.Height / 2);
    bool Previewing()
    {
        dockCanvas.Paint(dockPaint);
        foreach (ref readonly var draw in dockPaint.Commands)
            // The preview fades in, so its alpha rises up to the preview color's; accents share the hue but are opaquer.
            if ((draw.Color & ~255u) == (dock.PreviewColor & ~255u) && (draw.Color & 255) is > 0 and <= 0x2e && draw.Bounds.Width > 100) return true;
        return false;
    }
    bool previewed = false;
    // Only the group under the pointer shows its targets, so the pointer passes over `via` first.
    void Drag((float X, float Y) from, Func<(float X, float Y)> to, (float X, float Y)? via = null)
    {
        Frame(from.X, from.Y, PreviewInput.Down | PreviewInput.Held);
        Frame(from.X + 20, from.Y + 20, PreviewInput.Held);
        Frame(from.X + 20, from.Y + 20, PreviewInput.Held);
        if (via is { } over)
        {
            Frame(over.X, over.Y, PreviewInput.Held);
            Frame(over.X, over.Y, PreviewInput.Held);
        }
        var target = to();
        Frame(target.X, target.Y, PreviewInput.Held);
        // Entering a target rebuilds the dock with the preview; the release follows without another move.
        Frame(target.X, target.Y, PreviewInput.Held);
        previewed = Previewing();
        Frame(target.X, target.Y, PreviewInput.Up);
        Frame();
    }
    Frame();
    // Beta onto the middle of Gamma's cross joins Gamma's group, and the preview covers that group.
    bool single = false;
    Drag(Center("Beta"), () => { single = !Shows("Add to Alpha, Beta"); return Middle(Named("Add to Gamma")); }, (604, 420));
    Check(single);
    Check(dock.SaveLayout() == "H(0.5:[a|0],0.5:[c,b|1])" && previewed && dock.ActivePanel == "b");
    // Alpha onto the bottom of that group's cross splits it top and bottom.
    Drag(Center("Alpha"), () => Middle(Named("Dock bottom of Gamma, Beta")), (604, 420));
    Check(dock.SaveLayout() == "V(0.5:[c,b|1],0.5:[a|0])" && previewed);
    // A divider drag resizes and the new sizes become the saved weights.
    Frame(403, 300);
    Frame(403, 300, PreviewInput.Down | PreviewInput.Held);
    Frame(403, 240, PreviewInput.Held);
    Frame(403, 240, PreviewInput.Up);
    Check(dock.SaveLayout() == "V(0.399:[c,b|1],0.601:[a|0])");
    // A locked layout keeps its sizes and tabs: the same divider drag and a tab drag change nothing.
    dock.Locked = dock.LockSizes = true;
    dirty = true;
    Frame();
    Frame(403, 240);
    Frame(403, 240, PreviewInput.Down | PreviewInput.Held);
    Frame(403, 320, PreviewInput.Held);
    Frame(403, 320, PreviewInput.Up);
    var lockedTab = Center("Alpha");
    Frame(lockedTab.X, lockedTab.Y, PreviewInput.Down | PreviewInput.Held);
    Frame(lockedTab.X + 40, lockedTab.Y + 40, PreviewInput.Held);
    Frame(20, 300, PreviewInput.Held);
    Frame(20, 300, PreviewInput.Up);
    Frame();
    Check(dock.SaveLayout() == "V(0.399:[c,b|1],0.601:[a|0])");
    dock.Locked = dock.LockSizes = false;
    dirty = true;
    Frame();
    // The outer target on the left edge gives Alpha a whole side of the dock.
    Drag(Center("Alpha"), () => Middle(Named("Dock at the left edge")));
    Check(dock.SaveLayout() == "H(0.28:[a|0],0.72:[c,b|1])" && previewed);
    // Dropping Gamma on the right half of the Beta tab moves it behind Beta.
    Drag(Center("Gamma"), () => { var beta = Center("Beta"); return (beta.X + 8, beta.Y); });
    Check(dock.SaveLayout() == "H(0.28:[a|0],0.72:[b,c|1])");
    // Beta dropped on empty content floats as a window with its group's size; its title bar moves it.
    Drag(Center("Beta"), () => (700, 500));
    string floating = dock.SaveLayout();
    Check(floating.StartsWith("H(0.28:[a|0],0.72:[c|0]);F(", StringComparison.Ordinal) && floating.EndsWith("[b|0]", StringComparison.Ordinal) && dock.IsFloating("b"));
    var beta = Center("Beta");
    Frame(beta.X + 150, beta.Y, PreviewInput.Down | PreviewInput.Held);
    Frame(beta.X + 100, beta.Y - 30, PreviewInput.Held);
    Frame(beta.X + 100, beta.Y - 30, PreviewInput.Up);
    var moved = Center("Beta");
    Check(Math.Abs(moved.X - (beta.X - 50)) < .5f && Math.Abs(moved.Y - (beta.Y - 30)) < .5f);
    // Locked, the floating window stays where it is; with its sizes locked it has no resize handles.
    dock.Locked = dock.LockSizes = true;
    dirty = true;
    Frame();
    Frame(moved.X + 150, moved.Y, PreviewInput.Down | PreviewInput.Held);
    Frame(moved.X + 100, moved.Y - 30, PreviewInput.Held);
    Frame(moved.X + 100, moved.Y - 30, PreviewInput.Up);
    var stayed = Center("Beta");
    dockCanvas.Semantics(dockSemantics);
    bool handles = false;
    for (int i = 0; i < dockSemantics.Count; ++i) handles |= System.Text.Encoding.UTF8.GetString(dockSemantics.NameUtf8(i)) == "Resize window";
    Check(Math.Abs(stayed.X - moved.X) < .5f && Math.Abs(stayed.Y - moved.Y) < .5f && !handles);
    dock.Locked = dock.LockSizes = false;
    dirty = true;
    Frame();
    // The window's lower right corner resizes it.
    var grip = Named("Resize window");
    string before = dock.SaveLayout();
    dockCanvas.Semantics(dockSemantics);
    WidgetRect corner = default;
    for (int i = 0; i < dockSemantics.Count; ++i)
        if (System.Text.Encoding.UTF8.GetString(dockSemantics.NameUtf8(i)) == "Resize window" && dockSemantics.Nodes[i].Bounds.Width == 20)
            corner = dockSemantics.Nodes[i].Bounds;
    Check(corner.Width == 20);
    Frame(corner.X + 10, corner.Y + 10, PreviewInput.Down | PreviewInput.Held);
    Frame(corner.X - 30, corner.Y - 20, PreviewInput.Held);
    Frame(corner.X - 30, corner.Y - 20, PreviewInput.Up);
    Check(dock.SaveLayout() != before);
    // A closable panel closes from its tab and opens where it was.
    string window = dock.SaveLayout();
    dock.GetPanel("b").Closable = true;
    dock.GetPanel("b").Icon = "#";
    Frame();
    Check(Center("#").X < Center("Beta").X);
    var close = Middle(Named("Close Beta"));
    Frame(close.X, close.Y, PreviewInput.Down | PreviewInput.Held);
    Frame(close.X, close.Y, PreviewInput.Up);
    Frame();
    Check(!dock.IsOpen("b") && closedPanels.SequenceEqual(["b"]) && dock.SaveLayout() == "H(0.28:[a|0],0.72:[c|0])");
    dock.Open("b");
    Frame();
    Check(dock.SaveLayout() == window && dock.ActivePanel == "b");
    // Tabs that do not fit list in the bar's overflow menu, and choosing one there shows it.
    foreach (var key in new[] { "d", "e", "f" })
        dock.AddPanel(key, "Panel with a long title " + key, (t, content) => { });
    Check(dock.LoadLayout("[a,b,c,d,e,f|5]"));
    width = 420;
    Frame();
    Frame();
    var more = Named("All tabs");
    Frame(more.X + 5, more.Y + 5, PreviewInput.Down | PreviewInput.Held);
    Frame(more.X + 5, more.Y + 5, PreviewInput.Up);
    Frame();
    var alpha = Center("Alpha", more.X - 300);
    Frame(alpha.X, alpha.Y, PreviewInput.Down | PreviewInput.Held);
    Frame(alpha.X, alpha.Y, PreviewInput.Up);
    Frame();
    Check(dock.SaveLayout() == "[a,b,c,d,e,f|0]");
    width = 806;
    // Dragging a tab tears its panel off at once into a window that follows the pointer; Escape puts it back.
    Check(dock.LoadLayout("H(0.5:[a,b|1],0.5:[c|0])"));
    Frame();
    var grabbed = Center("Beta");
    Frame(grabbed.X, grabbed.Y, PreviewInput.Down | PreviewInput.Held);
    Frame(grabbed.X + 30, grabbed.Y + 200, PreviewInput.Held);
    Frame(grabbed.X + 30, grabbed.Y + 200, PreviewInput.Held);
    Frame(grabbed.X + 30, grabbed.Y + 200, PreviewInput.Held);
    Check(dock.SaveLayout().StartsWith("H(0.5:[a|0],0.5:[c|0]);F(", StringComparison.Ordinal) && dock.IsFloating("b") && dock.DraggedPanel == "b");
    var following = Center("Beta");
    Check(Math.Abs(following.X - (grabbed.X + 30)) < dock.TabHeight && Math.Abs(following.Y - (grabbed.Y + 200)) < dock.TabHeight);
    Frame(grabbed.X + 30, grabbed.Y + 200, PreviewInput.Held | PreviewInput.Cancel);
    Frame();
    Check(dock.SaveLayout() == "H(0.5:[a,b|1],0.5:[c|0])" && dock.DraggedPanel is null);
    // Without floating a tab dropped on open content stays where it was; a locked dock drags nothing.
    Check(dock.LoadLayout("H(0.5:[a|0],0.5:[c|0])"));
    dock.AllowFloating = false;
    Frame();
    Drag(Center("Alpha"), () => (600, 500));
    Check(dock.SaveLayout() == "H(0.5:[a|0],0.5:[c|0])" && !previewed);
    dock.AllowFloating = true;
    dock.Locked = true;
    Frame();
    Drag(Center("Alpha"), () => Center("Gamma"));
    Check(dock.SaveLayout() == "H(0.5:[a|0],0.5:[c|0])" && dock.DraggedPanel is null);
    dock.Locked = false;
    // Layouts round-trip, and garbage keeps the current layout.
    string saved = dock.SaveLayout();
    Check(dock.LoadLayout("H(0.5:[a|0],0.5:[c,b|0])") && dock.SaveLayout() == "H(0.5:[a|0],0.5:[c,b|0])");
    Check(dock.LoadLayout(saved) && dock.SaveLayout() == saved);
    Check(!dock.LoadLayout("H(0.5:[a|0]") && dock.SaveLayout() == saved);
    Check(dock.LoadLayout("[a,ghost,a|0]") && dock.SaveLayout() == "[a|0]");
}
// Color picker, tree view and table: driven through real pointer input on a preview canvas.
{
    using var host = WidgetCanvas.CreatePreview();
    var kitPaint2 = new WidgetPaint();
    var uiSemantics = new SemanticTree();
    var uiEvents = new WidgetEvent[64];
    bool dirty = true;
    Action<WidgetTree> build = _ => { };
    Func<WidgetEvent, bool> handle = _ => false;
    Action update = () => { };
    float width = 900, height = 640;
    void Frame(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
    {
        if (dirty)
        {
            dirty = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            build(tree);
            host.Submit(tree);
        }
        host.Preview(width, height, 1 / 60f, x: x, y: y, input: input);
        int count = host.Poll(uiEvents);
        for (int i = 0; i < count; ++i) handle(uiEvents[i]);
        update();
    }
    WidgetRect Named(string name)
    {
        host.Semantics(uiSemantics);
        for (int i = 0; i < uiSemantics.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(uiSemantics.NameUtf8(i)) == name) return uiSemantics.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    (float X, float Y) Middle(WidgetRect r) => (r.X + r.Width / 2, r.Y + r.Height / 2);
    void Tap((float X, float Y) at, PreviewInput extra = PreviewInput.None)
    {
        Frame(at.X, at.Y, PreviewInput.Down | PreviewInput.Held | extra);
        Frame(at.X, at.Y, PreviewInput.Up | extra);
        Frame();
    }
    void Drag((float X, float Y) from, (float X, float Y) to)
    {
        Frame(from.X, from.Y, PreviewInput.Down | PreviewInput.Held);
        Frame(from.X + 12, from.Y + 12, PreviewInput.Held);
        Frame(from.X + 12, from.Y + 12, PreviewInput.Held);
        Frame(to.X, to.Y, PreviewInput.Held);
        Frame(to.X, to.Y, PreviewInput.Held);
        Frame(to.X, to.Y, PreviewInput.Up);
        Frame();
    }

    // Color math and hex text.
    Check(ColorPicker.FromHsv(0, 1, 1) == 0xff0000ffu && ColorPicker.FromHsv(240, 1, .5f, 128) == 0x00008080u);
    Check(ColorPicker.ToHsv(0x00ff00ff) == (120f, 1f, 1f));
    Check(ColorPicker.TryParseHex("#abc", out uint parsed) && parsed == 0xaabbccffu);
    Check(ColorPicker.TryParseHex("11223344", out parsed) && parsed == 0x11223344u && !ColorPicker.TryParseHex("#12345", out _));
    Check(ColorPicker.HexText(0x3b82f6ff) == "#3B82F6" && ColorPicker.HexText(0x3b82f680) == "#3B82F680");

    var picker = new ColorPicker(5000, 0x808080ff);
    var committed = new List<uint>();
    picker.Changed += () => dirty = true;
    picker.ColorCommitted += committed.Add;
    build = t => picker.Build(t, 1);
    handle = e => picker.HandleEvent(host, e);
    Frame();
    // Gray keeps hue 0; the svField's top right corner is that hue at full strength, whatever the drag overshoots.
    var svField = Named("Saturation and brightness");
    Drag((svField.X + 40, svField.Y + 40), (svField.X + svField.Width + 50, svField.Y - 50));
    Check(picker.Color == 0xff0000ffu && committed[^1] == 0xff0000ffu);
    var hueBar = Named("Hue 0°");
    Tap((hueBar.X + hueBar.Width / 2, hueBar.Y + hueBar.Height / 2));
    Check(MathF.Abs(picker.Hue - 180) < 4 && (picker.Color >> 8) is >= 0x00f0e0 and <= 0x00ffff);
    // Black keeps the hue, so the svField does not jump to red.
    Drag((svField.X + 40, svField.Y + 40), (svField.X + 40, svField.Y + svField.Height + 40));
    Check(picker.Brightness == 0 && MathF.Abs(picker.Hue - 180) < 4);
    picker.Color = 0x000000ff;
    Check(MathF.Abs(picker.Hue - 180) < 4);
    var opacity = Named("Opacity 100%");
    Tap((opacity.X + 2, opacity.Y + opacity.Height / 2));
    Check((picker.Color & 255) == 0 && committed[^1] == picker.Color);
    Tap(Middle(Named("#3B82F6")));
    Check(picker.Color == 0x3b82f6ffu && committed[^1] == 0x3b82f6ffu);
    // Typing a hex code applies it when confirmed; nonsense restores the current color's text.
    Check(host.SetFocus(5000 + 102) && host.Edit(EditAction.SelectAll) && host.Edit(EditAction.Insert, "#112233") && host.Edit(EditAction.Submit));
    Frame();
    Frame();
    Check(picker.Color == 0x112233ffu && host.GetText(5000 + 102) == "#112233");
    Check(host.SetFocus(5000 + 102) && host.Edit(EditAction.SelectAll) && host.Edit(EditAction.Insert, "zz") && host.Edit(EditAction.Submit));
    Frame();
    Frame();
    Check(picker.Color == 0x112233ffu && host.GetText(5000 + 102) == "#112233");
    // As a button with a popover: a click opens it below the button, a tap outside closes it.
    picker.ShowSwatches = false;
    build = t =>
    {
        t.Add(new(2, Kind.Column, 1) { Padding = 20, Gap = 10 });
        t.Add(new(3, Kind.Text, 2) { Height = 30 }, "Tint");
        picker.BuildButton(t, 2);
        picker.BuildPopup(t, 1);
    };
    dirty = true;
    Frame();
    var colorButton = Named("Color #112233");
    Tap(Middle(colorButton));
    Check(picker.IsOpen);
    Frame();
    Check(host.TryGetBounds(5000, out var popup) && popup.Y >= colorButton.Y + colorButton.Height && popup.X == colorButton.X);
    Tap((width - 10, height - 10));
    Check(!picker.IsOpen);

    // Tree view.
    var treeView = new TreeView(1_000_000) { AllowDragging = true };
    string? chosen = null, activated = null;
    var moves = new List<string>();
    treeView.Changed += () => dirty = true;
    treeView.SelectionChanged += key => chosen = key;
    treeView.NodeActivated += key => activated = key;
    treeView.NodeMoved += (key, parent, index) => moves.Add($"{key}>{parent}@{index}");
    treeView.Add("world", "World", icon: "🌍");
    treeView.Add("a", "Alpha", "world");
    treeView.Add("b", "Beta", "world");
    treeView.Add("c", "Gamma", "world");
    treeView.Add("d", "Delta", "c").Detail = "3";
    build = t => treeView.Build(t, 1);
    handle = e => treeView.HandleEvent(host, e);
    update = () => treeView.Update(host);
    dirty = true;
    Frame();
    Frame();
    Check(treeView.VisibleCount == 1);
    Tap(Middle(Named("Expand World")));
    Check(treeView.VisibleCount == 4 && treeView["world"].Expanded);
    Tap(Middle(Named("Alpha")));
    Check(chosen == "a" && treeView.IsSelected("a"));
    Tap(Middle(Named("Gamma")));
    Tap(Middle(Named("Gamma")));
    Check(activated == "c" && treeView["c"].Expanded && treeView.VisibleCount == 5);
    treeView.Filter = "delt";
    Frame();
    Check(treeView.VisibleCount == 3);
    treeView.Filter = "";
    Frame();
    // Dropped on the middle of Beta, Alpha moves into it; on Beta's upper edge, before it.
    var betaRow = Named("Beta");
    Drag(Middle(Named("Alpha")), Middle(betaRow));
    Check(treeView["a"].Parent?.Key == "b" && moves[^1] == "a>b@0" && treeView["b"].Expanded);
    betaRow = Named("Beta");
    Drag(Middle(Named("Gamma")), (betaRow.X + 60, betaRow.Y + 3));
    Check(treeView["world"].Children[0].Key == "c" && moves[^1] == "c>world@0");
    // A node never moves into its own subtree.
    Drag(Middle(Named("Beta")), Middle(Named("Alpha")));
    Check(treeView["a"].Parent?.Key == "b" && treeView["b"].Parent?.Key == "world");
    // Only the visible rows are built.
    for (int i = 0; i < 5000; ++i) treeView.Add($"n{i}", $"Node {i}", "world");
    Frame();
    Frame();
    host.Semantics(uiSemantics);
    Check(treeView.VisibleCount > 5000 && uiSemantics.Count < 120);
    treeView.Reveal("n4000");
    Frame();
    Frame();
    Frame();
    Check(Named("Node 4000").Y >= 0 && Named("Node 4000").Y < height);

    // Table.
    var table = new DataTable<(string Name, int Level, string Score)>(2_000_000);
    table.Changed += () => dirty = true;
    (string, int, string)? opened = null;
    table.RowActivated += row => opened = row;
    table.AddColumn("name", "Name", r => r.Name);
    table.AddColumn("level", "Level", r => r.Level.ToString(), 120).Compare = (x, y) => x.Level.CompareTo(y.Level);
    table.AddColumn("score", "Score", r => r.Score, 140).Align = TextAlign.Right;
    table.Items = [("Mira", 12, "9.5"), ("Bren", 3, "10"), ("Ash", 7, "100")];
    build = t => table.Build(t, 1);
    handle = e => table.HandleEvent(host, e);
    update = () => table.Update(host);
    dirty = true;
    Frame();
    Frame();
    Tap(Middle(Named("Level")));
    Check(table.SortColumn == "level" && table.Rows[0].Name == "Bren");
    Tap(Middle(Named("Level, sorted ascending")));
    Check(table.SortDescending && table.Rows[0].Name == "Mira");
    Tap(Middle(Named("Level, sorted descending")));
    Check(table.SortColumn is null && table.Rows[0].Name == "Mira" && table.Rows[1].Name == "Bren");
    // Number texts sort by value.
    Tap(Middle(Named("Score")));
    Check(table.Rows.Select(r => r.Score).SequenceEqual(["9.5", "10", "100"]));
    Tap(Middle(Named("Ash, 7, 100")));
    Check(table.Selected.Name == "Ash");
    Tap(Middle(Named("Ash, 7, 100")));
    Check(opened?.Item1 == "Ash");
    // Rows drag to a new place while no sort is set: the others slide aside, the drop moves the item in the list.
    var crew = new List<(string Name, int Level, string Score)> { ("Mira", 12, "9.5"), ("Bren", 3, "10"), ("Ash", 7, "100") };
    table.Sort(null);
    table.Reorderable = true;
    table.Items = crew;
    (string, int, string)? moved = null;
    table.RowMoved += (item, from, to) => moved = item;
    Frame();
    Frame();
    var mira = Middle(Named("Mira, 12, 9.5"));
    Frame(mira.X, mira.Y, PreviewInput.Down | PreviewInput.Held);
    for (int i = 1; i <= 8; ++i) Frame(mira.X, mira.Y + i * 10, PreviewInput.Held);
    Frame(mira.X, mira.Y + 80, PreviewInput.Up);
    Frame();
    Check(moved?.Item1 == "Mira" && crew[0].Name == "Bren" && crew[2].Name == "Mira" && table.Rows[2].Name == "Mira");
    table.Reorderable = false;
    // The name column fills the rest; dragging its edge fixes its width, and wide tables scroll sideways.
    float nameWidth = table.GetColumn("name").ShownWidth;
    Check(MathF.Abs(nameWidth - (width - 260)) < 1);
    var grip = Middle(Named("Resize Name"));
    Drag(grip, (grip.X + 400, grip.Y));
    Check(table.GetColumn("name").Width > nameWidth + 300);
    Frame();
    Check(host.TryGetScroll(2_000_000 + 1, out var sideways) && sideways.Horizontal && sideways.Limit > 300);
    table.Items = Enumerable.Range(0, 100_000).Select(i => ($"Row {i}", i, $"{i * 3}")).ToList();
    Frame();
    Frame();
    host.Semantics(uiSemantics);
    Check(table.Rows.Count == 100_000 && uiSemantics.Count < 200);
    table.Items = [];
    Frame();
    Check(System.Linq.Enumerable.Range(0, 1).Any(_ => { host.Paint(kitPaint2); for (int i = 0; i < kitPaint2.Count; ++i) if (System.Text.Encoding.UTF8.GetString(kitPaint2.TextUtf8(i)) == "No entries") return true; return false; }));
}
// App controls: navigation, sheets, toasts, swipe rows, pull to refresh, date, time and number input.
{
    using var app = WidgetCanvas.CreatePreview();
    var appSemantics = new SemanticTree();
    var appEvents = new WidgetEvent[128];
    bool redo = true;
    Action<WidgetTree> make = _ => { };
    Func<WidgetEvent, bool> route = _ => false;
    Action<float> tick = _ => { };
    const float W = 800, H = 1000;
    void Step(float x = -1, float y = -1, PreviewInput input = PreviewInput.None, float dt = 1 / 60f)
    {
        if (redo)
        {
            redo = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            make(tree);
            app.Submit(tree);
        }
        app.Preview(W, H, dt, x: x, y: y, input: input);
        int count = app.Poll(appEvents);
        for (int i = 0; i < count; ++i) route(appEvents[i]);
        tick(dt);
    }
    void Settle(int frames = 40) { for (int i = 0; i < frames; ++i) Step(); }
    WidgetRect Find(string name)
    {
        app.Semantics(appSemantics);
        for (int i = 0; i < appSemantics.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(appSemantics.NameUtf8(i)) == name) return appSemantics.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    bool Has(string name) { try { Find(name); return true; } catch (Exception) { return false; } }
    (float X, float Y) Mid(WidgetRect r) => (r.X + r.Width / 2, r.Y + r.Height / 2);
    void Press((float X, float Y) at)
    {
        Step(at.X, at.Y, PreviewInput.Down | PreviewInput.Held);
        Step(at.X, at.Y, PreviewInput.Up);
        Step();
    }
    void Pull((float X, float Y) from, (float X, float Y) to, int steps = 6)
    {
        Step(from.X, from.Y, PreviewInput.Down | PreviewInput.Held);
        for (int i = 1; i <= steps; ++i)
            Step(from.X + (to.X - from.X) * i / steps, from.Y + (to.Y - from.Y) * i / steps, PreviewInput.Held);
        Step(to.X, to.Y, PreviewInput.Up);
        Step();
    }

    // Navigator: push slides the new page in over the old one, back returns, a drag from the left edge goes back.
    var nav = new Navigator(300_000);
    nav.Changed += () => redo = true;
    nav.Push("home", "Home", (t, page) => t.Add(new(310_000, Kind.Text, page), "Home page"));
    make = t => nav.Build(t, 1);
    route = e => nav.HandleEvent(app, e);
    tick = dt => nav.Update(app, dt);
    Step();
    Check(nav.Current == "home" && !nav.CanGoBack && !nav.Back() && !Has("Back"));
    nav.Push("detail", "Detail", (t, page) => t.Add(new(310_001, Kind.Text, page), "Detail page"));
    Step();
    Step();
    Check(nav.Busy && app.TryGetBounds(300_016, out _));
    float midway = app.GetPose(300_017).X;
    Check(midway > 0 && midway < W);
    Settle();
    Check(!nav.Busy && nav.Current == "detail" && !app.TryGetBounds(300_016, out _) && app.GetPose(300_017).X == 0);
    Press(Mid(Find("Back")));
    Settle();
    Check(nav.Current == "home" && !nav.CanGoBack && app.TryGetBounds(300_016, out _) && !app.TryGetBounds(300_017, out _));
    nav.Push("detail", "Detail", (t, page) => t.Add(new(310_001, Kind.Text, page), "Detail page"));
    Settle();
    Pull((6, 500), (600, 500));
    Settle();
    Check(nav.Current == "home");
    // A short edge drag springs back.
    nav.Push("detail", "Detail", (t, page) => t.Add(new(310_001, Kind.Text, page), "Detail page"));
    Settle();
    Pull((6, 500), (80, 500), 3);
    Settle();
    Check(nav.Current == "detail" && app.GetPose(300_017).X == 0);
    nav.Replace("other", "Other", (t, page) => t.Add(new(310_002, Kind.Text, page), "Other page"));
    Step();
    Check(nav.Keys.SequenceEqual(["home", "other"]) && nav.PopToRoot());
    Settle();
    Check(nav.Depth == 1);

    // Bottom sheet: opens at its first detent, a drag on the handle moves it up, a tap outside closes it.
    var sheet = new BottomSheet(320_000) { Title = "Share", Content = (t, body) => t.Add(new(330_000, Kind.Button, body) { Height = 50 }, "Copy link") };
    int sheetClosed = 0;
    sheet.Changed += () => redo = true;
    sheet.Closed += () => ++sheetClosed;
    make = t => sheet.Build(t, 1);
    route = e => sheet.HandleEvent(app, e);
    tick = dt => sheet.Update(app, dt);
    redo = true;
    Step();
    sheet.Open();
    Settle();
    Check(sheet.IsOpen && app.TryGetBounds(320_000, out var shown) && MathF.Abs(shown.Height - (H * .5f + sheet.Radius)) < 2 && Has("Copy link"));
    var grip = app.TryGetBounds(320_001, out var g) ? Mid(g) : default;
    Pull(grip, (grip.X, grip.Y - 400));
    Settle();
    Check(sheet.Detent == 1 && app.TryGetBounds(320_000, out shown) && shown.Height > H * .9f);
    Press((W / 2, 20));
    Settle();
    Check(!sheet.IsOpen && sheetClosed == 1 && !app.TryGetBounds(320_000, out _));
    sheet.Open();
    Settle();
    grip = app.TryGetBounds(320_001, out g) ? Mid(g) : default;
    Pull(grip, (grip.X, H - 10));
    Settle();
    Check(!sheet.IsOpen && sheetClosed == 2);
    sheet.Open(1);
    sheet.Detents.Clear();
    sheet.Build(new WidgetTree(), 1);
    Check(sheet.Detent == 0 && sheet.Detents.Count == 1);
    sheet.Detents.Clear();
    sheet.SetDetent(1);
    Check(sheet.Detent == 0 && sheet.Detents[0] == .5f);
    sheet.Detents.Add(.8f);
    sheet.SetDetent(1);
    Check(sheet.Detent == 1);
    sheet.Close();
    sheet.Detents.Clear();
    sheet.Build(new WidgetTree(), 1);
    Check(sheet.Detent == 0);
    Settle();

    // Toasts: the oldest make room, they time out, an action runs and dismisses its toast, sticky ones stay.
    var toaster = new Toaster(340_000) { MaxVisible = 3 };
    toaster.Changed += () => redo = true;
    make = t => toaster.Build(t, 1);
    route = e => toaster.HandleEvent(app, e);
    tick = dt => toaster.Update(app, dt);
    redo = true;
    for (int i = 0; i < 4; ++i) toaster.Show($"Message {i}");
    Step();
    Check(toaster.Count == 3 && !toaster.Messages.Contains("Message 0"));
    Step(dt: 4);
    Step();
    Check(toaster.Count == 0);
    bool undone = false;
    toaster.Show("Deleted", ToastKind.Success, "Undo", () => undone = true);
    int sticky = toaster.Show("Offline", ToastKind.Error, seconds: 0);
    Step();
    Press(Mid(Find("Undo")));
    Check(undone && toaster.Count == 1);
    Step(dt: 30);
    Check(toaster.Count == 1);
    Press(Mid(Find("Dismiss")));
    Check(toaster.Count == 0 && !toaster.Dismiss(sticky));

    // Swipe rows inside a pull-to-refresh list: a sideways swipe opens a row without scrolling or clicking it,
    // a full swipe deletes, a pull from the top refreshes, and a vertical drag still scrolls.
    var swipes = new SwipeRows(400_000);
    var refresh = new PullToRefresh(350_000);
    var invoked = new List<string>();
    int rowClicks = 0, refreshes = 0;
    swipes.Changed += () => redo = true;
    refresh.Changed += () => redo = true;
    swipes.ActionInvoked += (row, action) => invoked.Add($"{row}:{action}");
    refresh.Refresh += () => ++refreshes;
    var rowsShown = Enumerable.Range(0, 20).Select(i => $"r{i}").ToList();
    SwipeAction[] trailing = [new("flag", "Flag", 0xf2a33aff), new("delete", "Delete", 0xe25c5cff) { FullSwipe = true }];
    SwipeAction[] leading = [new("archive", "Archive", 0x3a7af2ff)];
    make = t => refresh.Build(t, 1, 360_000, (u, holder) =>
    {
        u.Add(new(360_000, Kind.Scroll, holder));
        u.Add(new(360_001, Kind.Column, 360_000) { Height = -1, Gap = 2 });
        foreach (var key in rowsShown)
            swipes.BuildRow(u, 360_001, key, new Widget(0, Kind.Box) { Height = 80, Background = 0x1a2232ff },
                (v, face) => v.Add(new(370_000 + ulong.Parse(key[1..]), Kind.Button, face), $"Mail {key}"), trailing, leading);
    });
    route = e =>
    {
        if (swipes.HandleEvent(app, e) || refresh.HandleEvent(app, e)) return true;
        if (e.Type == EventType.Click && e.Id >= 370_000) ++rowClicks;
        return false;
    };
    tick = dt => { swipes.Update(app, dt); refresh.Update(app, dt); };
    redo = true;
    Step();
    Step();
    Press(Mid(Find("Mail r2")));
    Check(rowClicks == 1);
    var row0 = Mid(Find("Mail r0"));
    Pull(row0, (row0.X - 150, row0.Y + 4));
    Settle();
    Check(swipes.OpenRow == "r0" && rowClicks == 1 && app.TryGetScroll(360_000, out var listScroll) && listScroll.Offset == 0 && Has("Delete"));
    Press(Mid(Find("Delete")));
    Check(invoked[^1] == "r0:delete" && swipes.OpenRow is null);
    Settle();
    var row1 = Mid(Find("Mail r1"));
    Pull(row1, (row1.X - 120, row1.Y));
    Settle();
    Check(swipes.OpenRow == "r1");
    // A tap on an open row closes it and does not reach its content.
    Press(Mid(Find("Mail r1")));
    Settle();
    Check(swipes.OpenRow is null && rowClicks == 1);
    var row3 = Mid(Find("Mail r3"));
    Pull(row3, (row3.X - W * .75f, row3.Y), 8);
    Settle();
    Check(invoked[^1] == "r3:delete");
    var row4 = Mid(Find("Mail r4"));
    Pull(row4, (row4.X + 150, row4.Y));
    Settle();
    Check(swipes.OpenRow == "r4" && Has("Archive"));
    swipes.Close();
    Settle();
    // Pulled down from the top, starting on a row: the list refreshes and the row stays shut.
    var row5 = Mid(Find("Mail r5"));
    Pull(row5, (row5.X, row5.Y + 300), 8);
    Check(refreshes == 1 && refresh.Refreshing && swipes.OpenRow is null && rowClicks == 1);
    Settle();
    Check(MathF.Abs(refresh.Distance - refresh.IndicatorHeight) < 1);
    refresh.EndRefresh();
    Settle();
    Check(refresh.Distance == 0 && !refresh.Refreshing);
    // A short pull springs back without refreshing; dragging up scrolls the list.
    Pull(row5, (row5.X, row5.Y + 60), 4);
    Settle();
    Check(refreshes == 1 && refresh.Distance == 0);
    Pull((W / 2, 800), (W / 2, 300), 6);
    Check(app.TryGetScroll(360_000, out listScroll) && listScroll.Offset > 200 && refreshes == 1);

    // Date picker: weeks start on Monday, days outside Min are disabled, the title switches to months.
    var calendar = new DatePicker(410_000, new DateTime(2027, 3, 15)) { Today = new DateTime(2027, 3, 10) };
    DateTime? picked = null;
    calendar.Changed += () => redo = true;
    calendar.DateChanged += d => picked = d;
    make = t => calendar.Build(t, 1);
    route = e => calendar.HandleEvent(app, e);
    tick = _ => { };
    redo = true;
    Step();
    Check(app.TryGetBounds(410_016, out var firstCell) && Find("Monday, 1 March 2027").X == firstCell.X);
    Press(Mid(Find("Wednesday, 17 March 2027")));
    Check(picked == new DateTime(2027, 3, 17) && calendar.Date == new DateTime(2027, 3, 17));
    Press(Mid(Find("Next month")));
    Check(calendar.Shown == (2027, 4));
    Press(Mid(Find("Choose a month")));
    Press(Mid(Find("June")));
    Check(calendar.Shown == (2027, 6));
    calendar.Min = new DateTime(2027, 6, 10);
    Check(redo && calendar.Date == new DateTime(2027, 6, 10));
    Step();
    Press(Mid(Find("Wednesday, 9 June 2027")));
    Check(calendar.Date == new DateTime(2027, 6, 10) && picked == new DateTime(2027, 3, 17));
    Press(Mid(Find("Friday, 11 June 2027")));
    Check(calendar.Date == new DateTime(2027, 6, 11));
    // As a button with a popover: choosing a day closes it.
    make = t =>
    {
        t.Add(new(2, Kind.Column, 1) { Padding = 20, Height = -1 });
        calendar.BuildButton(t, 2, "Due");
        calendar.BuildPopup(t, 1);
    };
    redo = true;
    Step();
    Press(Mid(Find("Due, 11 Jun 2027")));
    Check(calendar.IsOpen);
    Press(Mid(Find("Monday, 14 June 2027")));
    Check(!calendar.IsOpen && calendar.Date == new DateTime(2027, 6, 14));

    // Time picker: steps land on the minute step, hours wrap, AM / PM flips half a day.
    var clock = new TimePicker(420_000, new TimeSpan(9, 7, 0)) { MinuteStep = 5 };
    clock.Changed += () => redo = true;
    make = t => clock.Build(t, 1);
    route = e => clock.HandleEvent(app, e);
    tick = _ => clock.Update(app);
    redo = true;
    Step();
    Press(Mid(Find("Next minute")));
    Check(clock.Time == new TimeSpan(9, 10, 0));
    Press(Mid(Find("Previous hour")));
    Check(clock.Time == new TimeSpan(8, 10, 0) && clock.Text == "08:10");
    clock.Use24Hour = false;
    redo = true;
    Step();
    Check(clock.Text == "8:10 AM");
    var half = Find("AM or PM");
    Press((half.X + half.Width * .75f, half.Y + half.Height / 2));
    Check(clock.Time == new TimeSpan(20, 10, 0) && clock.Text == "8:10 PM");

    // Number field: steps clamp, the buttons disable at the ends, typed numbers take a comma.
    var amount = new NumberField(430_000, 9) { Min = 0, Max = 10, Step = 2, Name = "Amount" };
    amount.Changed += () => redo = true;
    make = t => amount.Build(t, 1);
    route = e => amount.HandleEvent(app, e);
    tick = _ => amount.Update(app);
    redo = true;
    Step();
    Press(Mid(Find("Increase Amount")));
    Check(amount.Value == 10);
    app.Semantics(appSemantics);
    bool plusDisabled = false;
    for (int i = 0; i < appSemantics.Count; ++i)
        if (System.Text.Encoding.UTF8.GetString(appSemantics.NameUtf8(i)) == "Increase Amount")
            plusDisabled = (appSemantics.Nodes[i].State & SemanticState.Disabled) != 0;
    Check(plusDisabled);
    Press(Mid(Find("Decrease Amount")));
    Check(amount.Value == 8);
    amount.Decimals = 1;
    amount.Suffix = " kg";
    redo = true;
    Step();
    Check(app.SetFocus(430_002) && app.Edit(EditAction.SelectAll) && app.Edit(EditAction.Insert, "3,5") && app.Edit(EditAction.Submit));
    Step();
    Step();
    Check(amount.Value == 3.5 && app.GetText(430_002) == "3.5 kg");
    Check(app.SetFocus(430_002) && app.Edit(EditAction.SelectAll) && app.Edit(EditAction.Insert, "lots") && app.Edit(EditAction.Submit));
    Step();
    Step();
    Check(amount.Value == 3.5 && app.GetText(430_002) == "3.5 kg");
}
// Range slider, carousel, autocomplete, charts, badges, placeholders and palettes.
{
    using var ui = WidgetCanvas.CreatePreview();
    var uiTree = new SemanticTree();
    var uiQueue = new WidgetEvent[128];
    var uiPaint = new WidgetPaint();
    bool stale = true;
    Action<WidgetTree> compose = _ => { };
    Func<WidgetEvent, bool> deliver = _ => false;
    Action<float> advance = _ => { };
    const float CW = 800, CH = 900;
    void Tick(float x = -1, float y = -1, PreviewInput input = PreviewInput.None, float dt = 1 / 60f)
    {
        if (stale)
        {
            stale = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            compose(tree);
            ui.Submit(tree);
        }
        ui.Preview(CW, CH, dt, x: x, y: y, input: input);
        int count = ui.Poll(uiQueue);
        for (int i = 0; i < count; ++i) deliver(uiQueue[i]);
        advance(dt);
    }
    void Ticks(int frames = 40) { for (int i = 0; i < frames; ++i) Tick(); }
    WidgetRect Spot(string name)
    {
        ui.Semantics(uiTree);
        for (int i = 0; i < uiTree.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(uiTree.NameUtf8(i)) == name) return uiTree.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    (float X, float Y) Centre(WidgetRect r) => (r.X + r.Width / 2, r.Y + r.Height / 2);
    void Touch((float X, float Y) at) { Tick(at.X, at.Y, PreviewInput.Down | PreviewInput.Held); Tick(at.X, at.Y, PreviewInput.Up); Tick(); }
    void Slide((float X, float Y) from, (float X, float Y) to, int steps = 6)
    {
        Tick(from.X, from.Y, PreviewInput.Down | PreviewInput.Held);
        for (int i = 1; i <= steps; ++i) Tick(from.X + (to.X - from.X) * i / steps, from.Y + (to.Y - from.Y) * i / steps, PreviewInput.Held);
        Tick(to.X, to.Y, PreviewInput.Up);
        Tick();
    }
    bool Draws(string text)
    {
        ui.Paint(uiPaint);
        for (int i = 0; i < uiPaint.Count; ++i) if (System.Text.Encoding.UTF8.GetString(uiPaint.TextUtf8(i)) == text) return true;
        return false;
    }

    // Range slider: a press moves the nearer knob, the knobs keep their gap, a knob steps when activated.
    var price = new RangeSlider(500_000, 20, 80) { Min = 0, Max = 100, Step = 5, MinGap = 10, Name = "Price" };
    (double, double)? committed = null;
    price.Changed += () => stale = true;
    price.RangeCommitted += (lo, hi) => committed = (lo, hi);
    compose = t => { t.Add(new(2, Kind.Column, 1) { Padding = 40, Height = -1 }); price.Build(t, 2); };
    deliver = e => price.HandleEvent(ui, e);
    advance = _ => { };
    Tick();
    Check(ui.TryGetBounds(500_001, out var track));
    float At(double v) => track.X + 13 + (float)(v / 100) * (track.Width - 26);
    Touch((At(90), track.Y + track.Height / 2));
    Check(price.Low == 20 && price.High == 90 && committed == (20, 90));
    Slide((At(20), track.Y + track.Height / 2), (At(95), track.Y + track.Height / 2));
    Check(price.Low == 80 && price.High == 90);
    Check(Draws("80  –  90") && Spot("Minimum Price, 80").Width > 0);
    price.Low = 0;
    price.High = 100;
    Tick();
    Check(ui.Perform(500_006, SemanticAction.Activate));
    Tick();
    Check(price.Low == 5);

    // Carousel: a swipe turns the page, a short one springs back, the arrows step, the list does not loop.
    var pages = new Carousel(510_000) { ShowArrows = true };
    int shownPage = 0;
    pages.Changed += () => stale = true;
    pages.IndexChanged += i => shownPage = i;
    compose = t =>
    {
        t.Add(new(2, Kind.Stack, 1) { Height = 400 });
        pages.Build(t, 2, 4, (u, page, i) => u.Add(new(520_000 + (ulong)i, Kind.Text, page), $"Slide {i + 1}"));
    };
    deliver = e => pages.HandleEvent(ui, e);
    advance = dt => pages.Update(ui, dt);
    stale = true;
    Ticks(5);
    Check(Draws("Slide 1") && !Draws("Slide 3"));
    Slide((600, 200), (200, 205));
    Ticks();
    Check(pages.Index == 1 && shownPage == 1 && ui.TryGetBounds(520_001, out var slide) && MathF.Abs(slide.X) < 1);
    Slide((400, 200), (330, 200), 3);
    Ticks();
    Check(pages.Index == 1);
    Touch(Centre(Spot("Next page")));
    Ticks();
    Check(pages.Index == 2);
    pages.Go(3);
    Ticks();
    Slide((200, 200), (700, 200));
    Ticks();
    Check(pages.Index == 2);
    Slide((700, 200), (100, 200));
    Ticks();
    Slide((700, 200), (100, 200));
    Ticks();
    Check(pages.Index == 3);
    // A tap on a dot shows its page.
    Touch(Centre(Spot("Page 1 of 4")));
    Ticks();
    Check(pages.Index == 0);
    // Automatic turns fill the shown page's bar, then turn the page.
    pages.AutoPlay = .5f;
    stale = true;
    Ticks(5);
    Check(ui.TryGetBounds(510_160, out var storyBar) && storyBar.Width > 0);
    Ticks(40);
    Check(pages.Index >= 1);
    pages.AutoPlay = 0;

    // Autocomplete: typing lists matches, starts first, with the typed part highlighted; a tap fills the field.
    var search = new Autocomplete(530_000) { Name = "Item search" };
    search.Suggestions.AddRange(["Frost Bow", "Ember Blade", "Iron Shield", "Frostfire Staff", "Bow of Frost"]);
    string? chosenItem = null;
    search.Changed += () => stale = true;
    search.Chosen += s => chosenItem = s;
    compose = t => { t.Add(new(2, Kind.Column, 1) { Padding = 40, Height = -1 }); search.Build(t, 2); search.BuildPopup(t, 1); };
    deliver = e => search.HandleEvent(ui, e);
    advance = _ => { };
    stale = true;
    Tick();
    Check(ui.SetFocus(530_000) && ui.Edit(EditAction.Insert, "fro"));
    Tick();
    Tick();
    Check(search.IsOpen && search.Shown.SequenceEqual(["Frost Bow", "Frostfire Staff", "Bow of Frost"]));
    Check(ui.Edit(EditAction.Insert, "s"));
    Tick();
    Tick();
    Check(search.Shown.Count == 3 && search.Text == "fros");
    var suggestionList = Spot("Suggestions");
    Check(ui.TryGetBounds(530_000, out var searchField) && suggestionList.Y >= searchField.Y + searchField.Height);
    Touch(Centre(Spot("Frostfire Staff")));
    Check(chosenItem == "Frostfire Staff" && !search.IsOpen && ui.GetText(530_000) == "Frostfire Staff");

    // Path data: commands, ready shapes and invariant numbers.
    Check(new PathData().MoveTo(0, 0).LineTo(10.5f, 2).CubicTo(1, 2, 3, 4, 5, 6).Close().ToString() == "M0 0 L10.5 2 C1 2 3 4 5 6 Z");
    Check(new PathData().Rectangle(0, 0, 40, 20, 4).ToString().Split('A').Length == 5);
    Check(new PathData().Ring(50, 50, 40, 20, 0, 360).ToString().Split('M').Length == 3);
    Check(new PathData().Ring(50, 50, 40, 20, -90, 270).ToString().Split('A').Length == 7);
    string smooth = new PathData().Smooth([(0, 10), (10, 0), (20, 10)]).ToString();
    Check(smooth.StartsWith("M0 10 C") && smooth.Split('C').Length == 3);

    // Charts: a line chart draws one stroked path per series, a tap shows the values; bars and a donut pick by place.
    var chart = new Chart(540_000) { Format = v => $"{v:0}" };
    chart.Series.Add(new ChartSeries("Gold", [10, 40, 25, 60], 0xf2c14eff));
    chart.Series.Add(new ChartSeries("Gems", [5, 15, 30, 20], 0x9b7be2ff));
    chart.Labels.AddRange(["Mon", "Tue", "Wed", "Thu"]);
    int picked = -2;
    chart.Changed += () => stale = true;
    chart.Selected += i => picked = i;
    compose = t => { t.Add(new(2, Kind.Column, 1) { Padding = 30 }); chart.Build(t, 2); };
    deliver = e => chart.HandleEvent(ui, e);
    advance = _ => chart.Update(ui);
    stale = true;
    Tick();
    Tick();
    Tick();
    ui.Paint(uiPaint);
    int strokes = 0;
    string goldLine = "";
    for (int i = 0; i < uiPaint.Count; ++i)
        if (uiPaint.Commands[i].Path && uiPaint.Commands[i].Stroke == 0xf2c14eff) { ++strokes; goldLine = uiPaint.Text(i); }
    Check(strokes == 1 && goldLine.Split('L').Length == 4 && Draws("60") && Draws("Thu") && Draws("Gems"));
    chart.Smooth = chart.ShowArea = true;
    stale = true;
    Tick();
    ui.Paint(uiPaint);
    int areas = 0;
    for (int i = 0; i < uiPaint.Count; ++i)
    {
        var d = uiPaint.Commands[i];
        if (d.Path && d.Stroke == 0xf2c14eff) goldLine = uiPaint.Text(i);
        if (d.Path && d.Stroke == 0 && d.ColorEnd != 0) ++areas;
    }
    Check(areas == 2 && goldLine.Split('C').Length == 4);
    chart.Smooth = chart.ShowArea = false;
    Check(ui.TryGetBounds(540_060, out var plot));
    Touch((plot.X + plot.Width * .98f, plot.Y + plot.Height / 2));
    Check(picked == 3 && Draws("Thu") && Draws("20"));
    chart.Type = ChartKind.Bar;
    chart.Select(-1);
    Tick();
    Touch((plot.X + plot.Width * .1f, plot.Y + plot.Height / 2));
    Check(picked == 0);
    chart.Type = ChartKind.Donut;
    chart.Series.RemoveAt(1);
    chart.Select(-1);
    Tick();
    Tick();
    Check(Draws("135") && Draws("Total") && ui.TryGetBounds(540_060, out plot));
    ui.Paint(uiPaint);
    int slices = 0;
    foreach (ref readonly var d in uiPaint.Commands) if (d.Path && d.Color != 0) ++slices;
    Check(slices == 4);
    // Gold's slices clockwise from the top: Mon 10, Tue 40 (the right side), Wed 25, Thu 60 (the left side).
    float radius = Math.Min(plot.Width, plot.Height) / 2 - 4;
    Touch((plot.X + plot.Width / 2 + radius * .8f, plot.Y + plot.Height / 2));
    Check(picked == 1 && Draws("40") && Draws("Tue · 30%"));
    Touch((plot.X + plot.Width / 2 - radius * .8f, plot.Y + plot.Height / 2));
    Check(picked == 3);

    // Glass boxes and dashed, gradient paths reach the paint list with their settings.
    compose = t =>
    {
        t.Add(new(2, Kind.Stack, 1));
        t.Add(new(3, Kind.Box, 2) { Width = 200, Height = 80, Radius = 24, Background = 0xffffff40, BackdropBlur = 12, Refraction = 8 });
        t.Add(new(4, Kind.Path, 2) { Y = 100, Width = -1, Height = -1, Background = 0xff0000ff, BackgroundEnd = 0x0000ffff, Shape = ShapeStyle.RadialGradient | ShapeStyle.EvenOdd,
            BorderWidth = 3, BorderColor = 0x00ff00ff, Gap = 5, Value = .5f }, new PathData().Circle(30, 30, 30).ToString());
    };
    deliver = _ => false;
    advance = _ => { };
    stale = true;
    Tick();
    ui.Paint(uiPaint);
    bool glassSeen = false, pathSeen = false;
    for (int i = 0; i < uiPaint.Count; ++i)
    {
        var d = uiPaint.Commands[i];
        if (d.Backdrop == 12 && d.Refraction == 8 && d.Opacity == 1 && d.Radius == 24 && d.Color == 0xffffff40) glassSeen = true;
        if (d.Path && d.Radial && d.EvenOdd && d.Stroke == 0x00ff00ff && d.StrokeWidth == 3 && d.Dash == 5 && d.DashOffset == 5
            && d.ColorEnd == 0x0000ffff && MathF.Abs(d.View.Width - 65) < .01f && uiPaint.Text(i).StartsWith("M60 30 A30")) pathSeen = true;
    }
    Check(glassSeen && pathSeen && ui.TryGetBounds(4, out var circle) && circle.Width == 60);
    // Blend modes, inner shadows and gradient stops.
    compose = t =>
    {
        t.Add(new(2, Kind.Stack, 1));
        t.Add(new(3, Kind.Box, 2) { Width = 80, Height = 80, Background = 0xff0000ff, Shape = ShapeStyle.BlendScreen });
        t.Add(new(4, Kind.Box, 2) { Width = 80, Height = 80, X = 100, Background = 0x222222ff, ShadowColor = 0x000000aa, ShadowBlur = 6,
            ShadowX = 2, ShadowY = 3, Shape = ShapeStyle.InnerShadow });
        t.Add(new(5, Kind.Box, 2) { Width = 80, Height = 80, X = 200, Background = 0xff0000ff, BackgroundEnd = 0x0000ffff }, "", "",
            Gradient.Stops((.5f, 0x00ff00ff)));
    };
    stale = true;
    Tick();
    ui.Paint(uiPaint);
    bool screen = false, insetSeen = false, stopsSeen = false;
    for (int i = 0; i < uiPaint.Count; ++i)
    {
        var d = uiPaint.Commands[i];
        screen |= d.Color == 0xff0000ff && d.Blend == 3;
        insetSeen |= d.Inset && d.InsetX == 2 && d.InsetY == 3 && d.Blur == 6;
        stopsSeen |= uiPaint.Stops(i) == "0.5 #00ff00ff";
    }
    Check(screen && insetSeen && stopsSeen);
    // Corners of their own, a filter over a widget, a gradient border.
    compose = t =>
    {
        t.Add(new(2, Kind.Stack, 1));
        t.Add(new(3, Kind.Box, 2) { Width = 80, Height = 80, Background = 0x334455ff, RadiusTopLeft = 24, RadiusBottomRight = -1, Radius = 8,
            BorderWidth = 2, BorderColor = 0xff0000ff, BorderColorEnd = 0x00ff00ff, Sepia = 1 });
    };
    stale = true;
    Tick();
    ui.Paint(uiPaint);
    bool cornersSeen = false, filterSeen = false, borderSeen = false;
    for (int i = 0; i < uiPaint.Count; ++i)
    {
        var d = uiPaint.Commands[i];
        cornersSeen |= d.Cornered && d.CornerTopLeft == 24 && d.CornerTopRight == 8 && d.CornerBottomRight == 0 && d.Owner == 3;
        filterSeen |= d.Filter && MathF.Abs(d.ColorMatrix[0] - .393f) < .001f;
        borderSeen |= d.Ring == 2 && d.StrokeEnd == 0x00ff00ff;
    }
    Check(cornersSeen && filterSeen && borderSeen);

    // Circular slider: a gauge from 135 degrees through 270; taps on the ring pick by angle, drags follow, the gap
    // snaps to the nearer end, the middle is not touchable, steps hold, and keys and screen readers reach it.
    var dial = new CircularSlider(570_000, 0, 100, 40) { Step = 5, Name = "Volume", Caption = "Volume", Size = 240 };
    double dialCommitted = -1;
    dial.Changed += () => stale = true;
    dial.ValueCommitted += v => dialCommitted = v;
    compose = t => { t.Add(new(2, Kind.Stack, 1) { Padding = 20 }); dial.Build(t, 2); };
    deliver = e => dial.HandleEvent(ui, e);
    advance = _ => { };
    stale = true;
    Tick();
    Tick();
    Check(ui.TryGetBounds(570_000, out var dialBox) && dialBox.Width == 240 && Draws("40") && Draws("Volume"));
    float dcx = dialBox.X + 120, dcy = dialBox.Y + 120, ring = 120 - 15 - 2;
    (float X, float Y) RingAt(double degrees) => (dcx + ring * (float)Math.Cos(degrees * Math.PI / 180), dcy + ring * (float)Math.Sin(degrees * Math.PI / 180));
    Touch(RingAt(-90));
    Check(dial.Value == 50 && dialCommitted == 50 && Draws("50"));
    Touch(RingAt(0));
    Check(dial.Value == 85);
    // A tap in the middle does nothing; one in the gap at the bottom-right goes to the end.
    Touch((dcx, dcy));
    Check(dial.Value == 85);
    Touch(RingAt(80));
    Check(dial.Value == 100);
    // Dragging from the top counter-clockwise to the left.
    Slide(RingAt(-90), RingAt(180));
    Check(dial.Value == 15 && dialCommitted == 15 && !dial.IsDragging);
    // Arrow keys step by the slider's own step, and screen readers see a named slider.
    ui.SetFocus(570_004);
    Tick(input: PreviewInput.Right);
    Tick();
    Check(dial.Value == 20 && Draws("20"));
    var dialReader = new SemanticTree();
    ui.Semantics(dialReader);
    bool namedDial = false;
    for (int i = 0; i < dialReader.Count; ++i)
        namedDial |= dialReader.Nodes[i].Id == 570_004 && dialReader.Nodes[i].Type == Role.Slider && dialReader.NameUtf8(i).SequenceEqual("Volume"u8);
    Check(namedDial);
    Check(ui.Perform(570_004, SemanticAction.Increment));
    Tick();
    Check(dial.Value == 25);
    // A full ring keeps a drag from jumping across its start.
    var ringDial = new CircularSlider(580_000, 0, 1, .9) { StartAngle = -90, Sweep = 360, Size = 240 };
    ringDial.Changed += () => stale = true;
    compose = t => { t.Add(new(2, Kind.Stack, 1) { Padding = 20 }); ringDial.Build(t, 2); };
    deliver = e => ringDial.HandleEvent(ui, e);
    stale = true;
    Tick();
    Tick();
    Slide(RingAt(-120), RingAt(-60), 8);
    Check(ringDial.Value == 1);

    // Badges cap counts; placeholders sweep; palettes reach the controls and the canvas theme.
    compose = t =>
    {
        t.Add(new(2, Kind.Stack, 1) { Width = 60, Height = 60 });
        t.Badge(3, 2, "142");
        t.Badge(4, 2, "");
    };
    deliver = _ => false;
    advance = _ => { };
    stale = true;
    Tick();
    Check(Draws("99+") && ui.TryGetBounds(4, out var dotBadge) && dotBadge.Width == 11);
    var loading = new Skeletons(550_000);
    compose = t =>
    {
        loading.Begin();
        t.Add(new(2, Kind.Column, 1) { Padding = 20, Gap = 12, Height = -1 });
        loading.Add(t, 2, new Widget(0, Kind.Box) { Height = 120 });
        t.Add(new(3, Kind.Stack, 2) { Height = 60 });
        loading.AddLines(t, 3, 2);
    };
    advance = _ => loading.Update(ui);
    stale = true;
    Tick();
    Tick();
    float before = ui.GetPose(550_001).X;
    Ticks(20);
    Check(ui.GetPose(550_001).X > before && ui.TryGetBounds(550_008, out var lastLine) && ui.TryGetBounds(550_004, out var firstLine) && lastLine.Width < firstLine.Width);
    var light = UiPalette.Light;
    var table = new DataTable<string>(560_000);
    table.Apply(light);
    Check(table.TextColor == light.Text && table.Background == light.Panel && light.ToTheme().Surface == light.Surface);
    Check(UiPalette.System == UiPalette.Dark || UiPalette.System == UiPalette.Light);
    Console.WriteLine($"System theme: {(SystemTheme.PrefersDark is { } dark ? dark ? "dark" : "light" : "unknown")}");
}
// Node graph: wires by dragging port to port, type checks, detaching, moving, panning, zooming.
{
    using var gc = WidgetCanvas.CreatePreview();
    var gEvents = new WidgetEvent[128];
    var gSem = new SemanticTree();
    var graph = new NodeGraph(600_000) { Snap = 10 };
    bool gDirty = true;
    graph.Changed += () => gDirty = true;
    var added = new List<GraphLink>();
    var removed = new List<GraphLink>();
    (string Node, string Port, bool Output, float X, float Y)? wireDrop = null;
    graph.LinkAdded += added.Add;
    graph.LinkRemoved += removed.Add;
    graph.WireDropped += (n, p, o, x, y) => wireDrop = (n, p, o, x, y);
    graph.AddNode("tex", "Texture", 0, 0).Output("rgb", "Color", "color").Output("a", "Alpha", "float");
    graph.AddNode("mul", "Multiply", 300, 0).Input("a", "A", "color").Input("b", "B", "float").Output("out", "Result", "color");
    graph.AddNode("out", "Output", 600, 0).Input("color", "Color", "color");
    void GStep(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
    {
        if (gDirty)
        {
            gDirty = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            graph.Build(tree, 1);
            gc.Submit(tree);
        }
        gc.Preview(1000, 700, 1 / 60f, x: x, y: y, input: input);
        int count = gc.Poll(gEvents);
        for (int i = 0; i < count; ++i) graph.HandleEvent(gc, gEvents[i]);
        graph.Update(gc);
    }
    WidgetRect GFind(string name)
    {
        gc.Semantics(gSem);
        for (int i = 0; i < gSem.Count; ++i) if (System.Text.Encoding.UTF8.GetString(gSem.NameUtf8(i)) == name) return gSem.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    (float X, float Y) GMid(WidgetRect r) => (r.X + r.Width / 2, r.Y + r.Height / 2);
    void GDrag((float X, float Y) from, (float X, float Y) to, int steps = 6)
    {
        GStep(from.X, from.Y, PreviewInput.Down | PreviewInput.Held);
        for (int i = 1; i <= steps; ++i) GStep(from.X + (to.X - from.X) * i / steps, from.Y + (to.Y - from.Y) * i / steps, PreviewInput.Held);
        GStep(to.X, to.Y, PreviewInput.Up);
        GStep();
    }
    GStep();
    GStep();
    // Color output to the color input wires; the float output does not fit a color input.
    GDrag(GMid(GFind("Output Color of Texture")), GMid(GFind("Input A of Multiply")));
    Check(graph.Links.Count == 1 && added[^1] == new GraphLink("tex", "rgb", "mul", "a"));
    GDrag(GMid(GFind("Output Alpha of Texture")), GMid(GFind("Input A of Multiply")));
    Check(graph.Links.Count == 1);
    GDrag(GMid(GFind("Output Alpha of Texture")), GMid(GFind("Input B of Multiply")));
    GDrag(GMid(GFind("Output Result of Multiply")), GMid(GFind("Input Color of Output")));
    Check(graph.Links.Count == 3);
    // A loop is refused; so is a node feeding itself.
    Check(!graph.Connect("mul", "out", "mul", "a") && graph.Check(new GraphLink("mul", "out", "mul", "a")) is not null);
    // Pulling a wire off an input and dropping it on empty space removes it and reports the place.
    var inputB = GMid(GFind("Input B of Multiply"));
    GDrag(inputB, (inputB.X + 40, inputB.Y + 300));
    Check(graph.Links.Count == 2 && removed[^1] == new GraphLink("tex", "a", "mul", "b") && wireDrop is { Node: "tex", Port: "a", Output: true });
    // Dragging the title bar moves the node onto the snap grid; its wires follow.
    var title = GMid(GFind("Multiply node"));
    float oldX = graph["mul"].X;
    GDrag((title.X, title.Y - GFind("Multiply node").Height / 2 + 10), (title.X + 103, title.Y - GFind("Multiply node").Height / 2 + 57));
    Check(graph["mul"].X == oldX + 100 && graph["mul"].Y == 50 && graph.SelectedNodes.Contains("mul"));
    // Dragging the background pans; a tap on it clears the selection.
    float panX = graph.PanX;
    GDrag((900, 600), (800, 550));
    Check(MathF.Abs(graph.PanX - (panX - 100)) < 1);
    GStep(900, 650, PreviewInput.Down | PreviewInput.Held);
    GStep(900, 650, PreviewInput.Up);
    GStep();
    Check(graph.SelectedNodes.Count == 0);
    // Zoom buttons keep the middle in place; Fit shows every node.
    var middle = ((500 - graph.PanX) / graph.Zoom, (350 - graph.PanY) / graph.Zoom);
    var zoomIn = GMid(GFind("Zoom in"));
    GStep(zoomIn.X, zoomIn.Y, PreviewInput.Down | PreviewInput.Held);
    GStep(zoomIn.X, zoomIn.Y, PreviewInput.Up);
    GStep();
    Check(MathF.Abs(graph.Zoom - 1.25f) < .001f && MathF.Abs((500 - graph.PanX) / graph.Zoom - middle.Item1) < .5f);
    graph.Fit();
    GStep();
    foreach (var node in graph.Nodes)
    {
        float x = node.X * graph.Zoom + graph.PanX, right = (node.X + node.Width) * graph.Zoom + graph.PanX;
        Check(x >= 0 && right <= 1000);
    }
    Check(graph.RemoveNode("mul") && graph.Links.Count == 0);
}
// Menu bar with a submenu, accordion and rich text editor.
{
    using var mc = WidgetCanvas.CreatePreview();
    var mEvents = new WidgetEvent[128];
    var mSem = new SemanticTree();
    var menu = new MenuBar(5000);
    var accordion = new Accordion(20000);
    var editor = new RichTextEditor(30000);
    bool mDirty = true;
    menu.Changed += () => mDirty = true;
    accordion.Changed += () => mDirty = true;
    editor.Changed += () => mDirty = true;
    string? ran = null;
    var file = new MenuItem("File");
    file.Items.Add(new MenuItem("New", () => ran = "new", "Ctrl+N"));
    var recent = new MenuItem("Open recent");
    recent.Items.Add(new MenuItem("notes.txt", () => ran = "notes"));
    file.Items.Add(recent);
    file.Items.Add(MenuItem.Separator());
    var wrap = new MenuItem("Word wrap") { Checkable = true };
    file.Items.Add(wrap);
    menu.Menus.Add(file);
    menu.Menus.Add(new MenuItem("Edit") { Items = { new MenuItem("Undo", () => ran = "undo") } });
    accordion.Sections.Add(new AccordionSection("General", (t, c) => t.Add(new(accordion.Section(0) + 16, Kind.Text, c) { Height = 30 }, "Body one")));
    accordion.Sections.Add(new AccordionSection("Privacy", (t, c) => t.Add(new(accordion.Section(1) + 16, Kind.Text, c) { Height = 30 }, "Body two")));
    accordion.SingleOpen = true;
    editor.Text = "Hello <b>world</b>";
    void MStep(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
    {
        if (mDirty)
        {
            mDirty = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack)).Add(new(2, Kind.Column, 1) { Gap = 10 });
            menu.Build(tree, 2);
            accordion.Build(tree, 2);
            editor.Build(tree, 2);
            menu.BuildPopup(tree, 1);
            mc.Submit(tree);
        }
        mc.Preview(1000, 900, 1 / 60f, x: x, y: y, input: input);
        int count = mc.Poll(mEvents);
        for (int i = 0; i < count; ++i)
            if (!menu.HandleEvent(mc, mEvents[i]) && !accordion.HandleEvent(mc, mEvents[i])) editor.HandleEvent(mc, mEvents[i]);
        menu.Update(mc);
        accordion.Update(mc);
        editor.Update(mc);
    }
    WidgetRect MFind(string name)
    {
        mc.Semantics(mSem);
        for (int i = 0; i < mSem.Count; ++i) if (System.Text.Encoding.UTF8.GetString(mSem.NameUtf8(i)) == name) return mSem.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    bool MHas(string name)
    {
        try { MFind(name); return true; } catch (Exception) { return false; }
    }
    void MTap(string name)
    {
        var r = MFind(name);
        float x = r.X + r.Width / 2, y = r.Y + r.Height / 2;
        MStep(x, y, PreviewInput.Down | PreviewInput.Held);
        MStep(x, y, PreviewInput.Up);
        MStep(x, y);
        MStep(x, y);
    }
    void MHover(string name)
    {
        var r = MFind(name);
        for (int i = 0; i < 3; ++i) MStep(r.X + r.Width / 2, r.Y + r.Height / 2);
    }
    MStep();
    MStep();
    // A tap opens the menu; hovering the submenu item opens its submenu, and choosing in it runs the command.
    MTap("File");
    Check(menu.IsOpen && MHas("New") && !MHas("notes.txt"));
    MHover("Open recent");
    Check(MHas("notes.txt"));
    MTap("notes.txt");
    Check(ran == "notes" && !menu.IsOpen);
    // Hovering another title while open switches menus; check items flip; Escape-like cancel closes.
    MTap("File");
    MHover("Edit");
    Check(MHas("Undo") && !MHas("New"));
    MHover("File");
    MTap("Word wrap, not checked");
    Check(wrap.Checked && !menu.IsOpen);
    // With a menu open, tapping another title (which the pointer passes first) switches to that menu.
    MTap("File");
    MTap("Edit");
    Check(menu.IsOpen && MHas("Undo"));
    MTap("Edit");
    Check(!menu.IsOpen);
    // A tap beside the menus closes them without choosing anything.
    MTap("File");
    Check(menu.IsOpen);
    MStep(900, 880, PreviewInput.Down | PreviewInput.Held);
    MStep(900, 880, PreviewInput.Up);
    MStep();
    Check(!menu.IsOpen);
    // Accordion: one section open at a time.
    MTap("General, collapsed");
    Check(accordion.Sections[0].Expanded && MHas("Body one") || accordion.Sections[0].Expanded);
    MTap("Privacy, collapsed");
    Check(!accordion.Sections[0].Expanded && accordion.Sections[1].Expanded);
    // Rich text: select "Hello", tap Bold; the toolbar lights up and the markup has it.
    Check(mc.SetFocus(editor.Field) && mc.SetSelection(0, 5));
    MStep();
    MTap("Bold");
    Check(editor.Text == "<b>Hello</b> <b>world</b>" && (editor.Format.Styles & TextStyles.Bold) != 0);
    MTap("Color 1");
    Check(editor.Text.StartsWith("<b><color=#ff6b6bff>Hello</color></b>"));
    MTap("Bullet list");
    Check(editor.Text.StartsWith("• ") && editor.Format.Bullets);
}
// Video view: controls follow the source, tapping plays and pauses, the seek bar seeks, idle controls hide.
{
    using var vc = WidgetCanvas.CreatePreview();
    var vEvents = new WidgetEvent[64];
    var vSem = new SemanticTree();
    var fake = new FakeVideo();
    var video = new VideoView(40000) { Width = 640, Height = 360, HideAfter = 1 };
    bool vDirty = true;
    int ends = 0;
    video.Changed += () => vDirty = true;
    video.Ended += () => ++ends;
    var scrub = new FakeVideo { HasFrame = true };
    video.Attach(fake, scrub: scrub);
    void VStep(float x = -1, float y = -1, PreviewInput input = PreviewInput.None, float dt = 1 / 60f)
    {
        if (vDirty)
        {
            vDirty = false;
            var tree = new WidgetTree().Add(new(1, Kind.Stack));
            video.Build(tree, 1);
            vc.Submit(tree);
        }
        vc.Preview(800, 500, dt, x: x, y: y, input: input);
        int count = vc.Poll(vEvents);
        for (int i = 0; i < count; ++i) video.HandleEvent(vc, vEvents[i]);
        video.Update(vc, dt);
    }
    WidgetRect VFind(string name)
    {
        vc.Semantics(vSem);
        for (int i = 0; i < vSem.Count; ++i) if (System.Text.Encoding.UTF8.GetString(vSem.NameUtf8(i)) == name) return vSem.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    bool VHas(string name) { try { VFind(name); return true; } catch (Exception) { return false; } }
    void VTap(string name, int index = 0)
    {
        vc.Semantics(vSem);
        int seen = 0;
        for (int i = 0; i < vSem.Count; ++i)
            if (System.Text.Encoding.UTF8.GetString(vSem.NameUtf8(i)) == name && seen++ == index)
            {
                var r = vSem.Nodes[i].Bounds;
                float x = r.X + r.Width / 2, y = r.Y + r.Height / 2;
                VStep(x, y, PreviewInput.Down | PreviewInput.Held);
                VStep(x, y, PreviewInput.Up);
                VStep();
                return;
            }
        throw new Exception($"No widget named '{name}'");
    }
    VStep();
    VStep();
    // Until the first frame there is a spinner and no big play button; then both play buttons show.
    Check(!VHas("Replay") && VHas("Video controls"));
    fake.HasFrame = true;
    VStep();
    VStep();
    Check(VHas("Play") && VHas("Mute"));
    VTap("Play", 1);
    Check(fake.IsPlaying && VHas("Pause"));
    // Playing, the controls hide after a second without a touch; a tap on the picture brings them back.
    for (int i = 0; i < 80; ++i) { fake.Time += 1 / 60f; VStep(); }
    Check(!VHas("Video controls"));
    VStep(320, 120, PreviewInput.Down | PreviewInput.Held);
    VStep(320, 120, PreviewInput.Up);
    VStep();
    Check(VHas("Video controls") && fake.IsPlaying);
    // With the controls showing, a tap on the picture pauses; a drag across it does not.
    VStep(320, 120, PreviewInput.Down | PreviewInput.Held);
    VStep(320, 120, PreviewInput.Up);
    VStep();
    Check(!fake.IsPlaying);
    VStep(200, 120, PreviewInput.Down | PreviewInput.Held);
    VStep(300, 120, PreviewInput.Held);
    VStep(300, 120, PreviewInput.Up);
    VStep();
    Check(!fake.IsPlaying);
    video.Play();
    VStep();
    // The seek bar seeks, the mute button mutes and restores the volume.
    vc.SetFocus(40012);
    VStep();
    var seekBar = VFind("Position");
    VStep(seekBar.X + seekBar.Width * .75f, seekBar.Y + seekBar.Height / 2, PreviewInput.Down | PreviewInput.Held);
    VStep(seekBar.X + seekBar.Width * .75f, seekBar.Y + seekBar.Height / 2, PreviewInput.Up);
    VStep();
    Check(MathF.Abs(fake.Time - 7.5f) < .6f);
    // Hovering the seek bar shows the frame and time there, from the second source; it leaves with the pointer.
    for (int i = 0; i < 10; ++i) VStep(seekBar.X + seekBar.Width * .25f, seekBar.Y + seekBar.Height / 2);
    Check(MathF.Abs(scrub.Time - 2.5f) < .3f && vc.TryGetBounds(40025, out var thumb) && thumb.Width > 100
        && thumb.Y + thumb.Height < seekBar.Y);
    for (int i = 0; i < 3; ++i) VStep(320, 60);
    Check(!vc.TryGetBounds(40025, out _));
    VTap("Mute");
    Check(video.Muted && fake.Volume == 0);
    VTap("Unmute");
    Check(!video.Muted && fake.Volume == 1);
    // At the end the replay button starts over.
    fake.IsPlaying = false;
    fake.IsAtEnd = true;
    VStep();
    VStep();
    Check(ends == 1 && VHas("Replay"));
    VTap("Replay");
    Check(fake.IsPlaying && fake.Time == 0);
    // Fullscreen covers the screen; its button brings the view back.
    video.FullscreenParent = 1;
    video.Pause();
    VStep();
    VStep();
    VTap("Fullscreen");
    VStep();
    Check(video.Fullscreen && vc.TryGetBounds(40000, out var full) && full.Width == 800 && full.Height == 500);
    // The bar slides to its new place first (it is animated).
    for (int i = 0; i < 30; ++i) VStep();
    VTap("Exit fullscreen");
    VStep();
    vc.TryGetBounds(40000, out var small);
    Check(!video.Fullscreen && small.Width == 640);
}
// Enabled and ReadOnly on the ready-made controls.
{
    using var sc = WidgetCanvas.CreatePreview();
    var sEvents = new WidgetEvent[64];
    var sSem = new SemanticTree();
    var number = new NumberField(70000, 5) { Max = 10 };
    var priceSpan = new RangeSlider(71000, 20, 80);
    var sections = new Accordion(72000);
    sections.Sections.Add(new AccordionSection("One", (t, c) => { }));
    bool sDirty = true;
    number.Changed += () => sDirty = true;
    priceSpan.Changed += () => sDirty = true;
    sections.Changed += () => sDirty = true;
    void SStep(float x = -1, float y = -1, PreviewInput input = PreviewInput.None)
    {
        if (sDirty)
        {
            sDirty = false;
            var tree = new WidgetTree().Add(new(1, Kind.Column) { Gap = 20, Padding = 20 });
            number.Build(tree, 1);
            priceSpan.Build(tree, 1);
            sections.Build(tree, 1);
            sc.Submit(tree);
        }
        sc.Preview(600, 600, 1 / 60f, x: x, y: y, input: input);
        int count = sc.Poll(sEvents);
        for (int i = 0; i < count; ++i)
            if (!number.HandleEvent(sc, sEvents[i]) && !priceSpan.HandleEvent(sc, sEvents[i])) sections.HandleEvent(sc, sEvents[i]);
    }
    WidgetRect SFind(string name)
    {
        sc.Semantics(sSem);
        for (int i = 0; i < sSem.Count; ++i) if (System.Text.Encoding.UTF8.GetString(sSem.NameUtf8(i)) == name) return sSem.Nodes[i].Bounds;
        throw new Exception($"No widget named '{name}'");
    }
    void STap(string name)
    {
        var r = SFind(name);
        SStep(r.X + r.Width / 2, r.Y + r.Height / 2, PreviewInput.Down | PreviewInput.Held);
        SStep(r.X + r.Width / 2, r.Y + r.Height / 2, PreviewInput.Up);
        SStep();
    }
    SStep();
    SStep();
    // Read-only: the number and the section stay as they are; the number's field refuses typing.
    number.ReadOnly = sections.ReadOnly = priceSpan.ReadOnly = true;
    SStep();
    STap("Increase Number");
    STap("One, collapsed");
    Check(number.Value == 5 && !sections.Sections[0].Expanded);
    sc.SetFocus(70002);
    Check(!sc.Edit(EditAction.Insert, "7") && number.Value == 5);
    // Disabled: the canvas takes no input on them at all, even after read-only is off again.
    number.ReadOnly = sections.ReadOnly = priceSpan.ReadOnly = false;
    number.Enabled = sections.Enabled = priceSpan.Enabled = false;
    SStep();
    STap("Increase Number");
    STap("One, collapsed");
    Check(number.Value == 5 && !sections.Sections[0].Expanded);
    double lowBefore = priceSpan.Low;
    var track = SFind("Range");
    SStep(track.X + 4, track.Y + track.Height / 2, PreviewInput.Down | PreviewInput.Held);
    SStep(track.X + track.Width / 2, track.Y + track.Height / 2, PreviewInput.Held);
    SStep(track.X + track.Width / 2, track.Y + track.Height / 2, PreviewInput.Up);
    Check(priceSpan.Low == lowBefore);
    // Back on, both work again.
    number.Enabled = sections.Enabled = priceSpan.Enabled = true;
    SStep();
    STap("Increase Number");
    STap("One, collapsed");
    Check(number.Value == 6 && sections.Sections[0].Expanded);
}
UiToolsTests.Run();
CameraViewTests.Run();
FileDropTests.Run();
RichTextTests.Run();
ControlsBatchTests.Run();
LocStyleTests.Run();
InspectorTests.Run();
LayerTests.Run();
Console.WriteLine("C# bridge and reactive view tests passed.");

sealed class Counter : WidgetView
{
    private readonly State<int> count;
    public int Builds;
    public Counter() : base(WidgetCanvas.CreatePreview()) => count = CreateState(0);
    protected override void Build(WidgetTree widgets)
    {
        ++Builds;
        widgets.Add(new(1, Kind.Button), "Next").Add(new(2, Kind.Progress) { Value = count.Value / 2f });
    }
    protected override void OnEvent(WidgetEvent input)
    {
        if (input.Type == EventType.Click) ++count.Value;
    }
}

// The documented pattern for values that change every frame: a plain field that Build reads, patched on the canvas.
sealed class ChargeBar : WidgetView
{
    private readonly State<string> title;
    private float charge;
    public int Builds;
    public ChargeBar() : base(WidgetCanvas.CreatePreview()) => title = CreateState("Throw");
    public void SetCharge(float value)
    {
        charge = value;
        Canvas.SetValue(2, charge);
        Canvas.SetText(3, $"{charge * 100:0} %");
    }
    public void Rename(string text) => title.Value = text;
    protected override void Build(WidgetTree widgets)
    {
        ++Builds;
        widgets.Add(new(1, Kind.Text) { Height = 20 }, title.Value)
            .Add(new(2, Kind.Progress) { Y = 24, Height = 12, Value = charge })
            .Add(new(3, Kind.Text) { Y = 40, Height = 20 }, $"{charge * 100:0} %");
    }
}

sealed class FakeVideo : IVideoSource
{
    public ulong Texture => 0x1234;
    public float AspectRatio => 16f / 9f;
    public float Length => 10;
    public float Time { get; set; }
    public float Volume { get; set; } = 1;
    public bool Loop { get; set; }
    public bool IsPlaying { get; set; }
    public bool IsAtEnd { get; set; }
    public bool HasFrame { get; set; }
    public bool Play() { if (IsAtEnd) { Time = 0; IsAtEnd = false; } IsPlaying = true; return true; }
    public void Pause() => IsPlaying = false;
}

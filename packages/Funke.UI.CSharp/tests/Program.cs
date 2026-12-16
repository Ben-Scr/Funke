using System;
using Funke.UI.Widgets;

static void Check(bool success, [System.Runtime.CompilerServices.CallerArgumentExpression("success")] string expression = "")
{
    if (!success) throw new Exception($"Funke.UI bridge assertion failed for {expression}");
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
canvas.Change([new(3, .75f), new(4, 1)]);
canvas.SetText(2, "閉じる");
Check(canvas.GetValue(3) == .75f && canvas.GetValue(4) == 1 && canvas.Stats.Patches == 3);
canvas.Preview(320, 200, input: PreviewInput.Next);
canvas.Preview(320, 200, input: PreviewInput.Activate);
Check(canvas.Poll(events) == 3 && events[2].Type == EventType.Change && events[2].Value == 0);
try { canvas.Submit(tree.Add(new(2, Kind.Text))); throw new Exception("Duplicate accepted"); }
catch (ArgumentException) { }
Check(canvas.GetValue(3) == .75f);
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
Check(advanced.GetValue(3) == .35f && advanced.GetValue(4) == 1);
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

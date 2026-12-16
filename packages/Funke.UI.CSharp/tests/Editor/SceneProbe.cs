using System;
using System.IO;
using Funke.Editor;
using Funke.UI.Widgets;

[EditorWindow("Scene authoring checks")]
// Only run against a disposable copy of AuthoredMenu.scene. The test saves its edits.
public sealed class SceneProbe : EditorWindow
{
    private bool ran;
    static void Check(bool state, string msg) { if (!state) throw new Exception(msg); }

    public override void OnGUI()
    {
        if (ran) return;
        var path = Environment.GetEnvironmentVariable("FUNKE_WIDGET_REPORT");
        if (path == null) return;
        ran = true;
        try
        {
            Check(WidgetScene.TryGetSelection(out var s), "no editor context");
            const ulong id = 5459632293263028036;
            File.WriteAllText(path, $"selected {s.Owner} key {s.WidgetId}\n");
            Check(s.Owner == id, "Select Screen in SampleScene");
            var a = WidgetScene.OpenSelected();
            Check(a.Exists, "no screen");
            using (var old = WidgetCanvas.Authored(id))
            {
                Check(WidgetScene.UnmountAll(), "unmount scene");
                try { old.GetText(3); throw new Exception("Mounted handle survived teardown"); }
                catch (InvalidOperationException) {}
                Check(WidgetScene.RestoreAuthored(), "restore scene");
                using var restoredCanvas = WidgetCanvas.Authored(id);
                Check(restoredCanvas.GetText(3) == a[3].Text, "restored authored text");
            }
            File.AppendAllText(path, "scene mounts passed\n");
            if (Environment.GetEnvironmentVariable("FUNKE_WIDGET_VERIFY") == "1")
            {
                Check(a[3].Text == "Saved from C#\n東京" && a[1].Spec.X == 52 && a.Theme.Accent == 0xee945aff && a.Items.Count == 16, "file reload failed");
                Check(a[30].Spec.Columns == 2 && a[30].Spec.RowHeight == 40 && a[31].AccessibleName == "Quality"
                    && a[31].Spec.Value == 1 && a[32].Spec.DragGroup == 7 && a[33].Spec.Options == Options.DropTarget, "interaction reload failed");
                Check(a[10].Spec.Type == Kind.Wrap && a[20].Spec.Options == Options.Horizontal, "layout reload failed");
                File.AppendAllText(path,"reload passed\n");
                return;
            }
            Check(a.Items.Count == 4 && a[3].Text == "Player one\nAdd a short bio.", "Expected a fresh AuthoredMenu.scene");
            var b = WidgetScene.Open(id);
            var prior = a[3].Text;
            Check(!a.Commit(), "no-op created undo");
            using var live = WidgetCanvas.Authored(id);
            live.SetText(3, "Saved from C#\n東京");
            var rect = live.GetGeometry(1);
            rect.X = 52;
            live.SetGeometry(1, rect);
            Check(WidgetScene.Open(id)[3].Text == prior, "Live changes persisted early");
            a.Capture(live);
            a.Theme.Accent = 0xee945aff;
            a.Items.Add(new(new(10, Kind.Wrap, 1) { Height = -1, Gap = 6 }));
            a.Items.Add(new(new(11, Kind.Button, 10) { Width = 112, Height = 32 }, "Profile"));
            a.Items.Add(new(new(12, Kind.Button, 10) { Width = 112, Height = 32 }, "Appearance"));
            a.Items.Add(new(new(13, Kind.Button, 10) { Width = 112, Height = 32 }, "Controls"));
            a.Items.Add(new(new(20, Kind.Scroll, 1) { Height = 38, Options = Options.Horizontal, Gap = 6 }));
            a.Items.Add(new(new(21, Kind.Button, 20) { Width = 126 }, "Previous"));
            a.Items.Add(new(new(22, Kind.Button, 20) { Width = 126 }, "Next"));
            a.Items.Add(new(new(99, Kind.Button, 20) { Width = 126 }, "Finish"));
            a.Items.Add(new(new(30, Kind.Grid, 1) { Height = -1, Columns = 2, RowHeight = 40, Gap = 6 }));
            a.Items.Add(new(new(31, Kind.Dropdown, 30) { Value = 1 }, "Low\nMedium\nHigh", "Quality"));
            a.Items.Add(new(new(32, Kind.Button, 30) { Options = Options.Draggable, DragGroup = 7 }, "Drag card"));
            a.Items.Add(new(new(33, Kind.Box, 30) { Options = Options.DropTarget, DragGroup = 7, Background = 0x37536aff }, "Drop here"));
            Check(a.Commit("Set profile") && WidgetScene.CanUndo, "commit");
            Check(WidgetScene.TryGetSelection(out var dirty) && dirty.IsDirty, "not dirty");
            try { b.Commit(); throw new Exception("Stale draft accepted"); }
            catch (InvalidOperationException) {}
            Check(WidgetScene.Open(id)[3].Text == a[3].Text, "readback");
            File.AppendAllText(path,"commit and stale checks passed\n");
            Check(WidgetScene.Undo() && WidgetScene.CanRedo, "undo failed");
            Check(WidgetScene.Open(id)[3].Text == prior && WidgetScene.Open(id).Items.Count == 4, "undo content");
            Check(WidgetScene.Redo(), "redo failed");
            var restored = WidgetScene.Open(id);
            Check(restored[3].Text == a[3].Text && restored.Items.Count == 16, "redo content");
            using (var rebound = WidgetCanvas.Authored(id))
                Check(rebound.GetText(3) == a[3].Text && rebound.GetGeometry(1).X == 52, "live after redo");
            File.AppendAllText(path,"undo redo passed\n");
            restored.Items.Add(new(new(99,Kind.Text)));
            try { restored.Commit(); throw new Exception("invalid tree accepted"); }
            catch (ArgumentException) {}
            Check(WidgetScene.Open(id).Items.Count == 16, "partial change");
            Check(WidgetScene.Open(id).Remove(), "remove");
            Check(!WidgetScene.Open(id).Exists, "still exists");
            var fresh = WidgetScene.Open(id);
            fresh.Items.Add(new(new(1, Kind.Text), "Created"));
            Check(fresh.Commit(), "create");
            Check(WidgetScene.Undo() && !WidgetScene.Open(id).Exists, "undo create");
            Check(WidgetScene.Undo() && WidgetScene.Open(id).Items.Count == 16, "undo remove");
            File.AppendAllText(path,"invalid, remove and add passed\n");
            Check(WidgetScene.Save(), "save");
            Check(WidgetScene.TryGetSelection(out var saved) && !saved.IsDirty, "still dirty");
            File.AppendAllText(path,"save passed\n");
        }
        catch (Exception ex) { File.AppendAllText(path,ex.ToString()); }
    }
}

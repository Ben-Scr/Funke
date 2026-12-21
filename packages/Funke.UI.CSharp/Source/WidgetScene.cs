using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace Funke.UI.Widgets;

internal enum SceneAction : uint { CanUndo, CanRedo, Undo, Redo, Save }

[StructLayout(LayoutKind.Sequential)]
internal struct CanvasSettings
{
    internal ulong Owner, Session, Generation, Revision;
    internal float Width, Height;
    internal Theme Palette;
    internal CanvasScaling Scale;
}

[StructLayout(LayoutKind.Sequential)]
public struct EditorSelection
{
    public ulong Owner, WidgetId;
    private uint dirty;
    public readonly bool IsDirty => dirty != 0;
}

// Scene-wide commands use the same history as the editor's Edit menu.
public static unsafe class WidgetScene
{
    // Live mounts only. All handles to unmounted canvases become invalid.
    public static bool UnmountAll() => Native.SceneMounts(0) == 1;
    public static bool RestoreAuthored() => Native.SceneMounts(1) == 1;

    public static bool TryGetSelection(out EditorSelection selection) =>
        Native.EditorSelection(out selection, sizeof(EditorSelection)) == 1;

    public static bool CanUndo => Native.SceneAction(SceneAction.CanUndo) == 1;
    public static bool CanRedo => Native.SceneAction(SceneAction.CanRedo) == 1;
    public static bool Undo() => Native.SceneAction(SceneAction.Undo) == 1;
    public static bool Redo() => Native.SceneAction(SceneAction.Redo) == 1;
    public static bool Save() => Native.SceneAction(SceneAction.Save) == 1;

    public static CanvasDraft Open(Entity owner) => Open(owner.ID);
    public static CanvasDraft Open(ulong owner) => CanvasDraft.Read(0, owner);

    public static CanvasDraft OpenSelected()
    {
        if (!TryGetSelection(out var selection) || selection.Owner == 0)
            throw new InvalidOperationException("Select a scene entity in edit mode.");
        return Open(selection.Owner);
    }
}

public sealed class WidgetItem(Widget widget, string text = "", string accessibleName = "", string hint = "")
{
    public Widget Spec = widget;
    public string Text = text;
    public string AccessibleName = accessibleName;
    /// <summary>A text field's placeholder.</summary>
    public string Hint = hint;
}

// No native pointers are retained. The scene and revision are checked on every commit.
public sealed unsafe class CanvasDraft
{
    private CanvasSettings settings;
    public ulong Owner => settings.Owner;
    public bool Exists => settings.Revision != 0;
    public float Width { get => settings.Width; set => settings.Width = value; }
    public float Height { get => settings.Height; set => settings.Height = value; }
    /// <summary>Screen canvases only. New components use Project scaling.</summary>
    public CanvasScaling Scaling { get => settings.Scale; set => settings.Scale = value; }
    public Theme Theme;
    public List<WidgetItem> Items { get; } = new();

    private CanvasDraft() { }

    public WidgetItem this[ulong key] => Items.Find(item => item.Spec.Id == key)
        ?? throw new KeyNotFoundException($"Unknown widget key {key}.");

    private static int Check(int result) => result switch
    {
        -1 => throw new InvalidOperationException("Scene editing requires the editor main thread outside Play and prefab mode."),
        -2 => throw new ArgumentException("Invalid owner, widget tree, dimensions, theme or package version."),
        -3 => throw new InvalidOperationException("The scene or canvas changed. Open a fresh draft before committing."),
        -4 => throw new InvalidOperationException("Another canvas already occupies this screen or world root."),
        < 0 => throw new InvalidOperationException("The native UI operation failed or the scene is unavailable."),
        _ => result
    };

    internal static CanvasDraft Read(ulong handle, ulong owner)
    {
        var draft = new CanvasDraft();
        Widget[] nodes = [];
        byte[] labels = [];
        while (true)
        {
            int result, count, bytes;
            fixed (Widget* records = nodes)
            fixed (byte* data = labels)
                result = Check(Native.Snapshot(handle, owner, ref draft.settings, sizeof(CanvasSettings),
                    records, nodes.Length, data, labels.Length, out count, out bytes, sizeof(Widget)));
            if (result == 0)
            {
                nodes = new Widget[count];
                labels = new byte[bytes];
                continue;
            }
            draft.Theme = draft.settings.Palette;
            draft.Items.EnsureCapacity(count);
            for (int i = 0; i < count; ++i)
            {
                var node = nodes[i];
                var text = Encoding.UTF8.GetString(labels, (int)node.TextOffset, (int)node.TextLength);
                var name = Encoding.UTF8.GetString(labels, (int)node.NameOffset, (int)node.NameLength);
                var hint = Encoding.UTF8.GetString(labels, (int)node.HintOffset, (int)node.HintLength);
                node.TextOffset = node.TextLength = 0;
                node.NameOffset = node.NameLength = 0;
                node.HintOffset = node.HintLength = 0;
                draft.Items.Add(new(node, text, name, hint));
            }
            return draft;
        }
    }

    public WidgetTree Build()
    {
        var tree = new WidgetTree();
        foreach (var item in Items) tree.Add(item.Spec, item.Text, item.AccessibleName, item.Hint);
        return tree;
    }

    public void Capture(WidgetCanvas source)
    {
        var snapshot = source.Snapshot();
        Items.Clear();
        Items.AddRange(snapshot.Items);
        Theme = snapshot.Theme;
    }

    public void Preview(WidgetCanvas target)
    {
        target.Submit(Build());
        target.SetTheme(Theme);
    }

    public bool Commit(string label = "Edit Widget Canvas") => Apply(Build(), label, false);
    public bool Remove(string label = "Remove Widget Canvas") => Apply(new WidgetTree(), label, true);

    private bool Apply(WidgetTree tree, string label, bool remove)
    {
        if (Owner == 0) throw new InvalidOperationException("Use WidgetScene.Open(owner) and Capture to target a scene entity.");
        settings.Palette = Theme;
        fixed (Widget* nodes = tree.Nodes)
        fixed (byte* labels = tree.Labels)
            return Check(Native.Commit(ref settings, sizeof(CanvasSettings), nodes, tree.Count,
                labels, tree.Labels.Length, sizeof(Widget), label, remove ? 1 : 0)) == 1;
    }
}

using System;
using Funke.Editor;
using Funke.UI.Widgets;

[EditorWindow("Widget tools", Menu = "UI/Widget tools")]
public sealed class WidgetTools : EditorWindow
{
    private string status = "";

    public override void OnGUI()
    {
        if (!WidgetScene.TryGetSelection(out var selection))
        {
            EditorGUI.HintLabel("Open a scene and stop Play to edit widgets.");
            return;
        }

        EditorGUI.Heading("Widget Canvas");
        if (selection.WidgetId == 0)
            EditorGUI.HintLabel("Pick a widget in Game View or the Inspector.");
        else
        {
            EditorGUI.Label($"Widget #{selection.WidgetId}");
            if (EditorGUI.Button("Move right by 8 px"))
            {
                try
                {
                    var draft = WidgetScene.Open(selection.Owner);
                    draft[selection.WidgetId].Spec.X += 8;
                    status = draft.Commit("Move widget right") ? "Widget moved." : "No change.";
                }
                catch (Exception error) { status = error.Message; }
            }
        }

        EditorGUI.Separator();
        EditorGUI.Heading("Scene history");
        EditorGUI.HintLabel("These commands affect the entire scene.");
        if (WidgetScene.CanUndo && EditorGUI.Button("Undo")) status = WidgetScene.Undo() ? "Undone." : "Undo blocked.";
        if (WidgetScene.CanRedo && EditorGUI.Button("Redo")) status = WidgetScene.Redo() ? "Redone." : "Redo blocked.";
        if (selection.IsDirty && EditorGUI.Button("Save scene"))
            status = WidgetScene.Save() ? "Saved." : "Save failed. Check the scene path and external changes.";
        EditorGUI.WrappedLabel(status);
    }
}

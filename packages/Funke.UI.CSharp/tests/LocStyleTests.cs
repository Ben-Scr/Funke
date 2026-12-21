using System;
using System.Text;
using Funke.UI.Widgets;

// Built-in control strings through UiStrings (languages, overrides, fallback, refresh) and StyleSheets restyling the
// parts of ready-made controls.
static class LocStyleTests
{
    static void Check(bool success, [System.Runtime.CompilerServices.CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"Localization/style assertion failed for {expression}");
    }

    static int Find(WidgetTree tree, ulong id)
    {
        for (int i = 0; i < tree.Count; ++i)
            if (tree.Nodes[i].Id == id) return i;
        return -1;
    }

    static string Name(WidgetTree tree, ulong id) => Encoding.UTF8.GetString(tree.AccessibleNameUtf8(Find(tree, id)));
    static string Text(WidgetTree tree, ulong id) => Encoding.UTF8.GetString(tree.TextUtf8(Find(tree, id)));

    // The timeline's delete button, found by its name in either language.
    static ulong TimelineDelete(WidgetTree tree, ulong first)
    {
        for (int i = 0; i < tree.Count; ++i)
            if (tree.Nodes[i].Type == Kind.Button && tree.Nodes[i].Parent == first + 1 &&
                Encoding.UTF8.GetString(tree.AccessibleNameUtf8(i)) is "Delete clip" or "Clip löschen") return tree.Nodes[i].Id;
        return 0;
    }

    public static void Run()
    {
        UiStrings.Language = "en";
        UiStrings.ClearOverrides();
        Check(UiStrings.Get("timeline.deleteClip") == "Delete clip");

        var timeline = new Timeline(1000);
        timeline.Tracks.Add(new TimelineTrack("Video"));
        var wizard = new Wizard(5000);
        wizard.Add("One");
        wizard.Add("Two");
        int changed = 0;
        timeline.Changed += () => ++changed;
        wizard.Changed += () => ++changed;

        var tree = new WidgetTree();
        timeline.Build(tree, 0);
        ulong delete = TimelineDelete(tree, 1000);
        Check(delete != 0 && Name(tree, delete) == "Delete clip");
        wizard.Build(tree, 0);
        Check(Text(tree, 5003) == "Next" && Text(tree, 5002) == "Back");

        // German: the controls follow and ask for a rebuild.
        UiStrings.Language = "de";
        Check(changed >= 2 && UiStrings.CurrentLanguage == "de");
        tree.Clear();
        timeline.Build(tree, 0);
        wizard.Build(tree, 0);
        Check(Name(tree, delete) == "Clip löschen");
        Check(Text(tree, 5003) == "Weiter" && Text(tree, 5002) == "Zurück");
        wizard.Go(1);
        tree.Clear();
        wizard.Build(tree, 0);
        Check(Text(tree, 5003) == "Fertig");
        wizard.Go(0);

        // A regional code uses its base language.
        UiStrings.Language = "de-AT";
        Check(UiStrings.Get("common.next") == "Weiter");

        // Per-key overrides: for one language, or for all; null removes.
        UiStrings.Override("common.next", "Vor", "de");
        Check(UiStrings.Get("common.next") == "Vor");
        UiStrings.Override("common.next", "Onward");
        Check(UiStrings.Get("common.next") == "Vor");
        UiStrings.Language = "en";
        Check(UiStrings.Get("common.next") == "Onward");
        tree.Clear();
        wizard.Build(tree, 0);
        Check(Text(tree, 5003) == "Onward");
        UiStrings.Override("common.next", null);
        Check(UiStrings.Get("common.next") == "Next");
        UiStrings.Override("common.next", null, "de");
        // A property set by the game wins over every language.
        wizard.NextText = "Continue";
        UiStrings.Language = "de";
        Check(wizard.NextText == "Continue" && wizard.BackText == "Zurück");
        wizard.NextText = null!;
        Check(wizard.NextText == "Weiter");

        // A language without a built-in set, and keys a set lacks, fall back to English; unknown keys to themselves.
        UiStrings.Language = "fr";
        Check(UiStrings.Get("timeline.deleteClip") == "Delete clip");
        UiStrings.Override("common.back", "Retour", "fr");
        Check(UiStrings.Get("common.back") == "Retour" && UiStrings.Get("common.next") == "Next");
        Check(UiStrings.Get("no.such.key") == "no.such.key");
        Check(UiStrings.Format("common.pageOf", 2, 5) == "Page 2 of 5");
        UiStrings.ClearOverrides();
        UiStrings.Language = "de";
        Check(UiStrings.Format("common.pageOf", 2, 5) == "Seite 2 von 5");
        UiStrings.Language = "en";

        // Every German string has an English one, and the placeholders match.
        var english = UiStrings.BuiltIn("en")!;
        foreach (var (key, value) in UiStrings.BuiltIn("de")!)
        {
            Check(english.ContainsKey(key));
            for (int n = 0; n < 5; ++n)
                Check(value.Contains("{" + n + "}") == english[key].Contains("{" + n + "}"));
        }

        StyleChecks(timeline, wizard);
        UiStrings.Language = "";
        Console.WriteLine("Localized control strings and control style sheets passed.");
    }

    static void StyleChecks(Timeline timeline, Wizard wizard)
    {
        var plain = new WidgetTree();
        timeline.Build(plain, 0);
        wizard.Build(plain, 0);
        var before = plain.Nodes.ToArray();

        // A sheet with no matching classes, or no sheet, leaves the output unchanged.
        var unrelated = new StyleSheet().Define("card", new Style { Background = 0x123456ff });
        var tree = new WidgetTree { Styles = unrelated };
        timeline.Build(tree, 0);
        wizard.Build(tree, 0);
        Check(tree.Count == before.Length);
        for (int i = 0; i < before.Length; ++i)
            Check(tree.Nodes[i].Background == before[i].Background && tree.Nodes[i].Radius == before[i].Radius && tree.Nodes[i].Foreground == before[i].Foreground);

        // The tree-wide sheet restyles the parts; specific classes come after generic ones.
        var icon = new Style { Radius = 4 };
        var sheet = new StyleSheet()
            .Define("button.icon", icon)
            .Define("timeline.tool", new Style { BasedOn = icon, Background = 0xff0000ff })
            .Define("wizard.next", new Style { Background = 0x00ff00ff, Radius = 2, FontSize = 30 })
            .Define("button.primary", new Style { Radius = 99, Foreground = 0x010203ff });
        tree = new WidgetTree { Styles = sheet };
        timeline.Build(tree, 0);
        wizard.Build(tree, 0);
        ulong delete = TimelineDelete(tree, 1000);
        var button = tree.Nodes[Find(tree, delete)];
        Check(button.Background == 0xff0000ff && button.Radius == 4);
        var next = tree.Nodes[Find(tree, 5003)];
        Check(next.Background == 0x00ff00ff && next.Radius == 2 && next.FontSize == 30 && next.Foreground == 0x010203ff);
        Check(tree.PartOf(Find(tree, 5003)) == "button.primary wizard.next");
        // Untagged widgets keep their look.
        Check(tree.Nodes[Find(tree, 5002)].Background == plain.Nodes[Find(plain, 5002)].Background);

        // The control's own sheet wins over the tree's; dropping it restores the default.
        wizard.Styles = new StyleSheet().Define("wizard.back", new Style { Background = 0x0000ffff, BorderWidth = 3 });
        tree.Clear();
        wizard.Build(tree, 0);
        var back = tree.Nodes[Find(tree, 5002)];
        Check(back.Background == 0x0000ffff && back.BorderWidth == 3);
        Check(tree.Nodes[Find(tree, 5003)].Background == plain.Nodes[Find(plain, 5003)].Background);
        wizard.Styles = null;
        tree.Styles = null;
        tree.Clear();
        wizard.Build(tree, 0);
        Check(tree.Nodes[Find(tree, 5002)].Background == plain.Nodes[Find(plain, 5002)].Background);
    }
}

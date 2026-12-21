using System;
using System.Runtime.CompilerServices;
using System.Text;
using Funke;
using Funke.UI.Widgets;

// Rich text: headings, sizes, links, numbered lists and images through the canvas API, RichText labels with
// underline, strike, highlight and clickable links, and the RichTextEditor toolbar.
static class RichTextTests
{
    static void Check(bool success, [CallerArgumentExpression("success")] string expression = "")
    {
        if (!success) throw new Exception($"Rich text assertion failed for {expression}");
    }

    public static void Run()
    {
        Span<WidgetEvent> events = stackalloc WidgetEvent[32];
        using var canvas = WidgetCanvas.CreatePreview();
        const string markup = "<h1>Title</h1>\n<li>one\n<li>two\nsee <link=https://funke.dev>docs</link> <size=30>big</size> <img=77 w=20 h=16>";
        canvas.Submit(new WidgetTree()
            .Add(new(1, Kind.TextField) { Width = 400, Height = 300, Padding = 6, FontSize = 12, Options = Options.Multiline | Options.RichEditing }, markup)
            .Add(new(2, Kind.RichText) { Y = 320, Width = 300, Height = 40, FontSize = 10, Align = TextAlign.Left },
                "go <link=https://funke.dev/docs>here</link> <u>u</u> <s>s</s> <mark=#ff0000>m</mark>"));
        canvas.Preview(500, 400);
        Check(canvas.GetText(1) == markup);
        Check(canvas.SetFocus(1) && canvas.Edit(EditAction.SelectAll) && canvas.Selection == "Title\n1. one\n2. two\nsee docs big \uFFFC");

        // Paragraph and character formats, with the format of the selection.
        canvas.SetText(1, "a\nb");
        Check(canvas.SetFocus(1) && canvas.Edit(EditAction.SelectAll));
        Check(canvas.Format(1, FormatAction.Numbers) && canvas.GetText(1) == "<li>a\n<li>b");
        Check(canvas.TryGetFormat(1, out var format) && format.Numbers && !format.Bullets);
        Check(canvas.Edit(EditAction.DocumentEnd) && canvas.Edit(EditAction.NewLine) && canvas.Edit(EditAction.Insert, "c"));
        Check(canvas.GetText(1) == "<li>a\n<li>b\n<li>c");
        Check(canvas.SetSelection(0, 0) && canvas.Format(1, FormatAction.Heading, 2) && canvas.GetText(1) == "<li><h2>a</h2>\n<li>b\n<li>c");
        Check(canvas.TryGetFormat(1, out format) && format.Heading == 2);
        Check(canvas.Edit(EditAction.Undo) && canvas.GetText(1) == "<li>a\n<li>b\n<li>c");
        Check(canvas.SetSelection(8, 9) && canvas.Format(1, FormatAction.Size, 24) && canvas.GetText(1) == "<li>a\n<li><size=24>b</size>\n<li>c");
        Check(canvas.TryGetFormat(1, out format) && format.Size == 24);
        Check(canvas.FormatLink(1, "https://a.b") && canvas.TryGetFormat(1, out format) && format.Link == 1);
        Check(canvas.TryGetLink(1, (int)format.Link - 1, out var url) && url == "https://a.b" && !canvas.TryGetLink(1, 5, out _));
        Check(canvas.SetSelection(3, 3) && canvas.InsertImage(1, 42, 24, 24) && canvas.GetText(1).StartsWith("<li><img=42 w=24 h=24>a"));
        Check(canvas.Edit(EditAction.Backspace) && canvas.GetText(1).StartsWith("<li>a"));
        // Images with alt text keep it in the markup, quotes escaped.
        Check(canvas.SetSelection(3, 3) && canvas.InsertImage(1, 42, 24, 24, "A \"map\"")
            && canvas.GetText(1).StartsWith("<li><img=42 w=24 h=24 alt=\"A &quot;map&quot;\">a"));
        Check(canvas.Edit(EditAction.Backspace));

        // Links of a RichText label: Tab reaches each, Activate opens it, and screen readers list them as Link nodes.
        canvas.SetText(2, "go <link=https://funke.dev/docs>here</link> or <link=https://funke.dev/b>there</link> <img=5 w=8 h=8 alt=\"Map\">");
        Check(canvas.SetFocus(2) && canvas.Focused == 2);
        canvas.Poll(events);
        canvas.Preview(500, 400, input: PreviewInput.Next);
        canvas.Preview(500, 400, input: PreviewInput.Activate);
        bool second = false;
        for (int i = 0, count = canvas.Poll(events); i < count; ++i)
            second |= events[i].Type == EventType.Link && events[i].Id == 2 && events[i].Value == 1;
        Check(second && canvas.Focused == 2);
        var reader = new SemanticTree();
        canvas.Semantics(reader);
        ulong firstLink = 0;
        int linkNodes = 0;
        bool labelRead = false;
        for (int i = 0; i < reader.Count; ++i)
        {
            string name = Encoding.UTF8.GetString(reader.NameUtf8(i));
            if (reader.Nodes[i].Id == 2) labelRead = name == "go here or there Map";
            // The field above has a link of its own.
            if (reader.Nodes[i].Type != Role.Link || reader.Nodes[i].Parent != 2) continue;
            ++linkNodes;
            if (name == "here") firstLink = reader.Nodes[i].Id;
        }
        Check(labelRead && linkNodes == 2 && firstLink != 0);
        canvas.Poll(events);
        Check(canvas.Perform(firstLink, SemanticAction.Activate));
        bool first = false;
        for (int i = 0, count = canvas.Poll(events); i < count; ++i)
            first |= events[i].Type == EventType.Link && events[i].Id == 2 && events[i].Value == 0;
        Check(first);
        canvas.SetText(2, "go <link=https://funke.dev/docs>here</link> <u>u</u> <s>s</s> <mark=#ff0000>m</mark>");
        Check(canvas.SetFocus(0));

        // A RichText label: highlight and lines are drawn, its links take clicks.
        canvas.Poll(events);
        // The 13-unit line is centered in the 40-unit label at y 320; "here" starts after "go ".
        float y = 320 + 20, x = 3 * 5 + 10;
        canvas.Preview(500, 400, x: x, y: y, input: PreviewInput.Down | PreviewInput.Held);
        canvas.Preview(500, 400, x: x, y: y, input: PreviewInput.Up);
        bool opened = false;
        for (int i = 0, count = canvas.Poll(events); i < count; ++i)
            if (events[i].Type == EventType.Link && events[i].Id == 2)
                opened = canvas.TryGetLink(2, (int)events[i].Value, out url) && url == "https://funke.dev/docs";
        Check(opened);

        // Ctrl+click opens a link of the field being edited.
        canvas.SetText(1, "<link=https://x.y>link</link>");
        Check(canvas.SetFocus(1));
        canvas.Preview(500, 400);
        canvas.Poll(events);
        canvas.Preview(500, 400, x: 6 + 6, y: 4 + 5, input: PreviewInput.Down | PreviewInput.Held | PreviewInput.Command);
        canvas.Preview(500, 400, x: 6 + 6, y: 4 + 5, input: PreviewInput.Up | PreviewInput.Command);
        opened = false;
        for (int i = 0, count = canvas.Poll(events); i < count; ++i) opened |= events[i].Type == EventType.Link && events[i].Id == 1;
        Check(opened);

        // The editor: numbered list and heading from the toolbar, a link through the prompt row, an image on request.
        using var ec = WidgetCanvas.CreatePreview();
        var editorEvents = new WidgetEvent[64];
        var semantics = new SemanticTree();
        var editor = new RichTextEditor(30000) { Text = "one\ntwo" };
        bool dirty = true, asked = false;
        string? clicked = null;
        editor.Changed += () => dirty = true;
        editor.ImageRequested += () => asked = true;
        editor.LinkClicked += target => clicked = target;
        void Step(float px = -1, float py = -1, PreviewInput input = PreviewInput.None)
        {
            if (dirty)
            {
                dirty = false;
                var tree = new WidgetTree().Add(new(1, Kind.Column));
                editor.Build(tree, 1);
                ec.Submit(tree);
            }
            ec.Preview(900, 600, 1 / 60f, x: px, y: py, input: input);
            int count = ec.Poll(editorEvents);
            for (int i = 0; i < count; ++i) editor.HandleEvent(ec, editorEvents[i]);
            editor.Update(ec);
        }
        WidgetRect Find(string name)
        {
            ec.Semantics(semantics);
            for (int i = 0; i < semantics.Count; ++i) if (Encoding.UTF8.GetString(semantics.NameUtf8(i)) == name) return semantics.Nodes[i].Bounds;
            throw new Exception($"No widget named '{name}'");
        }
        void Tap(string name)
        {
            var r = Find(name);
            float px = r.X + r.Width / 2, py = r.Y + r.Height / 2;
            Step(px, py, PreviewInput.Down | PreviewInput.Held);
            Step(px, py, PreviewInput.Up);
            Step(px, py);
            Step(px, py);
        }
        Step();
        Step();
        Check(ec.SetFocus(editor.Field) && ec.Edit(EditAction.SelectAll));
        Step();
        Tap("Numbered list");
        Check(editor.Text == "<li>one\n<li>two" && editor.Format.Numbers);
        // The paragraph style dropdown answers with Change; heading 1 on the first paragraph.
        Check(ec.SetFocus(editor.Field) && ec.SetSelection(3, 3));
        Step();
        editor.HandleEvent(ec, new WidgetEvent { Id = 30004, Type = EventType.Change, Value = 1 });
        Check(editor.Text == "<li><h1>one</h1>\n<li>two" && editor.Format.Heading == 1);
        // The link button opens a row with an address field; Apply links the selection.
        Check(ec.SetFocus(editor.Field) && ec.SetSelection(10, 13));
        Step();
        Tap("Link");
        Step();
        Check(ec.Focused == 30007 && ec.Edit(EditAction.Insert, "https://funke.dev"));
        Step();
        Tap("Apply");
        Check(editor.Text == "<li><h1>one</h1>\n<li><link=https://funke.dev>two</link>" && editor.Format.Link == 1);
        Check(!MHas("Link address"));
        // A link event of the field reports the link's target.
        editor.HandleEvent(ec, new WidgetEvent { Id = editor.Field, Type = EventType.Link, Value = 0 });
        Check(clicked == "https://funke.dev");
        // Images come from the app: the button asks, InsertImage answers.
        Tap("Insert image");
        Check(asked && editor.InsertImage(ec, 99, 24, 24) && editor.Text.Contains("<img=99 w=24 h=24>"));

        bool MHas(string name)
        {
            try { Find(name); return true; } catch (Exception) { return false; }
        }
    }
}

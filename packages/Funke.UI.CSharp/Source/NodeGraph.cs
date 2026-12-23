using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>An input or output of a graph node. Wires join an output to an input of the same Type, unless one of
/// them has an empty Type, which accepts any.</summary>
public sealed record GraphPort(string Key, string Label, string Type = "", uint Color = 0)
{
    /// <summary>Inputs only: more than one wire may arrive here.</summary>
    public bool Multiple { get; init; }
}

/// <summary>A wire from an output of one node to an input of another.</summary>
public readonly record struct GraphLink(string FromNode, string FromPort, string ToNode, string ToPort);

/// <summary>A box in a NodeGraph with a title bar, inputs on the left and outputs on the right.</summary>
public sealed class GraphNode
{
    internal readonly List<GraphPort> inputs = [], outputs = [];

    internal GraphNode(string key, string title, float x, float y) { Key = key; Title = title; X = x; Y = y; }

    public string Key { get; }
    public string Title { get; set; }
    /// <summary>Where the node's top left corner is, in graph units.</summary>
    public float X { get; set; }
    public float Y { get; set; }
    public float Width { get; set; } = 210;
    /// <summary>The title bar's color; zero uses the graph's.</summary>
    public uint Color { get; set; }
    /// <summary>Text left of the title, such as an emoji.</summary>
    public string Icon { get; set; } = "";
    /// <summary>Adds the node's own widgets under the ports, in a body this tall; the builder gets the body's key and
    /// the zoom, to size things with.</summary>
    public Action<WidgetTree, ulong, float>? Content { get; set; }
    public float ContentHeight { get; set; }
    /// <summary>The node can be dragged.</summary>
    public bool Movable { get; set; } = true;
    /// <summary>Your own data for the node.</summary>
    public object? Tag { get; set; }
    public IReadOnlyList<GraphPort> Inputs => inputs;
    public IReadOnlyList<GraphPort> Outputs => outputs;

    public GraphNode Input(string key, string label, string type = "", uint color = 0, bool multiple = false)
    {
        if (inputs.Count == NodeGraph.k_MaxPorts) throw new InvalidOperationException($"A node has at most {NodeGraph.k_MaxPorts} inputs.");
        if (inputs.Any(p => p.Key == key)) throw new ArgumentException($"An input '{key}' already exists.", nameof(key));
        inputs.Add(new GraphPort(key, label, type, color) { Multiple = multiple });
        return this;
    }

    public GraphNode Output(string key, string label, string type = "", uint color = 0)
    {
        if (outputs.Count == NodeGraph.k_MaxPorts) throw new InvalidOperationException($"A node has at most {NodeGraph.k_MaxPorts} outputs.");
        if (outputs.Any(p => p.Key == key)) throw new ArgumentException($"An output '{key}' already exists.", nameof(key));
        outputs.Add(new GraphPort(key, label, type, color));
        return this;
    }
}

/// <summary>
/// A node graph, like a shader, dialogue or quest editor: nodes with inputs and outputs, joined by curved wires.
/// Drag a node by its title bar; drag from an output to an input to wire them (only matching types join, and an input
/// takes one wire unless it allows more); drag a wire off an input to move or remove it; drop a wire on empty space to
/// let the app offer new nodes there. Drag the background to pan, pinch or use the zoom buttons to zoom, tap nodes to
/// select them. Build it inside a WidgetView's Build, pass every event to HandleEvent and rebuild when Changed fires.
/// It uses the widget keys from <c>firstId</c> up to <c>firstId + 2^32</c>.
/// </summary>
public sealed class NodeGraph
{
    internal const int k_MaxPorts = 8;
    private const int k_KeysPerNode = 64, k_KeysPerLink = 32;
    private const ulong k_Nodes = 0x1000, k_Links = 0x100_0000, k_Live = 0xF0_0000, k_Range = 0x1_0000_0000;
    private readonly ulong first;
    private readonly List<GraphNode> nodes = [];
    private readonly Dictionary<string, int> slots = [];
    private readonly List<GraphLink> links = [];
    private readonly HashSet<string> selected = [];
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private int nextSlot;
    private float width = 800, height = 600;
    // What the pointer is doing: moving a node, panning, or pulling a wire from a port.
    private GraphNode? moving;
    private float grabX, grabY, panStartX, panStartY;
    private bool panning, decided;
    private (GraphNode Node, GraphPort Port, bool FromOutput)? pulling;
    private (float X, float Y) wireEnd;
    private (GraphNode Node, GraphPort Port)? hoverPort;
    private int fingers;
    private float pinchZoom = 1;
    private (string Node, double Time) lastTap = ("", 0);
    private ulong pressed;
    private bool claimed;
    private float panGrabX, panGrabY;

    public NodeGraph(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - k_Range) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static g => ((NodeGraph)g).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; EndInput(); Changed?.Invoke(); } }
    /// <summary>Nodes can be selected, panned and zoomed but not moved, wired or deleted. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; EndInput(); Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    // The nodes a drag moves, with their places when it began.
    private readonly List<(GraphNode Node, float X, float Y)> group = [];
    private bool dragged, unselect;
    private float downX, downY;
    // A press that is cut off (disabled, or gone from the screen) gets no release.
    private void EndInput()
    {
        fingers = 0;
        panning = claimed = dragged = unselect = false;
        moving = null;
        pulling = null;
        hoverPort = null;
        group.Clear();
    }
    public event Action<GraphLink>? LinkAdded;
    public event Action<GraphLink>? LinkRemoved;
    /// <summary>A node was let go after a drag: its key.</summary>
    public event Action<string>? NodeMoved;
    public event Action? SelectionChanged;
    /// <summary>A node was double-tapped.</summary>
    public event Action<string>? NodeActivated;
    /// <summary>A wire pulled from a port was dropped on empty space: the node, the port, whether it is an output, and
    /// the place in graph units, for example to open a menu of nodes to add there.</summary>
    public event Action<string, string, bool, float, float>? WireDropped;
    /// <summary>Right-click on a node (key) or on the background (null), with the place in canvas units for OpenMenu.</summary>
    public event Action<string?, float, float>? ContextMenu;
    /// <summary>Asked before a wire is made; false refuses it. Types are checked before.</summary>
    public Func<GraphLink, bool>? CanConnect { get; set; }

    /// <summary>Screen position of the graph's origin, in canvas units.</summary>
    public float PanX { get; set; } = 40;
    public float PanY { get; set; } = 40;
    public float Zoom { get => zoom; set { zoom = Math.Clamp(value, MinZoom, MaxZoom); Changed?.Invoke(); } }
    private float zoom = 1;
    public float MinZoom { get; set; } = .3f;
    public float MaxZoom { get; set; } = 2.5f;
    /// <summary>Moved nodes land on multiples of this; zero places them freely.</summary>
    public float Snap { get; set; } = 10;
    public float GridSize { get; set; } = 40;
    public bool ShowGrid { get; set; } = true;
    public bool ShowZoomButtons { get; set; } = true;
    public bool MultiSelect { get; set; }

    public float HeaderHeight { get; set; } = 34;
    public float RowHeight { get; set; } = 28;
    public float FontSize { get; set; } = 16;
    public float WireWidth { get; set; } = 3;
    public uint Background { get; set; } = 0x10161fff;
    public uint GridColor { get; set; } = 0xffffff0d;
    public uint NodeColor { get; set; } = 0x1f2838f5;
    public uint HeaderColor { get; set; } = 0x2b3a54ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint WireColor { get; set; } = 0xa8b4c8ff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;

    public IReadOnlyList<GraphNode> Nodes => nodes;
    public IReadOnlyList<GraphLink> Links => links;
    public IReadOnlyCollection<string> SelectedNodes => selected;
    public GraphNode? Find(string key) => nodes.Find(n => n.Key == key);
    public GraphNode this[string key] => Find(key) ?? throw new ArgumentException($"No node '{key}'.", nameof(key));
    /// <summary>A wire is being pulled from a port.</summary>
    public bool Wiring => pulling is not null;

    public GraphNode AddNode(string key, string title, float x, float y)
    {
        ArgumentException.ThrowIfNullOrEmpty(key);
        if (slots.ContainsKey(key)) throw new ArgumentException($"A node '{key}' already exists.", nameof(key));
        int limit = (int)((k_Live - k_Nodes) / k_KeysPerNode);
        while (slots.ContainsValue(nextSlot)) nextSlot = (nextSlot + 1) % limit;
        slots[key] = nextSlot;
        nextSlot = (nextSlot + 1) % limit;
        var node = new GraphNode(key, title ?? "", x, y);
        nodes.Add(node);
        Changed?.Invoke();
        return node;
    }

    /// <summary>Removes the node and its wires.</summary>
    public bool RemoveNode(string key)
    {
        var node = Find(key);
        if (node is null) return false;
        foreach (var link in links.Where(l => l.FromNode == key || l.ToNode == key).ToList()) Disconnect(link);
        nodes.Remove(node);
        slots.Remove(key);
        if (selected.Remove(key)) SelectionChanged?.Invoke();
        Changed?.Invoke();
        return true;
    }

    public void Clear()
    {
        foreach (var key in nodes.Select(n => n.Key).ToList()) RemoveNode(key);
    }

    /// <summary>Why a wire cannot be made, or null when it can.</summary>
    public string? Check(GraphLink link)
    {
        var from = Find(link.FromNode);
        var to = Find(link.ToNode);
        var output = from?.outputs.Find(p => p.Key == link.FromPort);
        var input = to?.inputs.Find(p => p.Key == link.ToPort);
        if (output is null || input is null) return UiStrings.Get("nodeGraph.noPort");
        if (from == to) return UiStrings.Get("nodeGraph.self");
        if (output.Type.Length > 0 && input.Type.Length > 0 && output.Type != input.Type) return UiStrings.Format("nodeGraph.typeMismatch", output.Type, input.Type);
        if (links.Contains(link)) return UiStrings.Get("nodeGraph.alreadyWired");
        if (Reaches(link.ToNode, link.FromNode)) return UiStrings.Get("nodeGraph.loop");
        if (CanConnect is { } allow && !allow(link)) return UiStrings.Get("nodeGraph.refused");
        return null;
    }

    public bool AllowLoops { get; set; }

    // Whether wires already lead from one node to another.
    private bool Reaches(string start, string target)
    {
        if (AllowLoops) return false;
        var seen = new HashSet<string>();
        var stack = new Stack<string>([start]);
        while (stack.Count > 0)
        {
            var key = stack.Pop();
            if (key == target) return true;
            if (!seen.Add(key)) continue;
            foreach (var link in links) if (link.FromNode == key) stack.Push(link.ToNode);
        }
        return false;
    }

    /// <summary>Wires an output to an input; an input that takes one wire drops the one it had.</summary>
    public bool Connect(string fromNode, string fromPort, string toNode, string toPort)
    {
        var link = new GraphLink(fromNode, fromPort, toNode, toPort);
        if (Check(link) is not null) return false;
        var input = this[toNode].inputs.Find(p => p.Key == toPort)!;
        if (!input.Multiple)
            foreach (var old in links.Where(l => l.ToNode == toNode && l.ToPort == toPort).ToList()) Disconnect(old);
        links.Add(link);
        LinkAdded?.Invoke(link);
        Changed?.Invoke();
        return true;
    }

    public bool Disconnect(GraphLink link)
    {
        if (!links.Remove(link)) return false;
        LinkRemoved?.Invoke(link);
        Changed?.Invoke();
        return true;
    }

    public void Select(string? key, bool add = false)
    {
        if (!add || !MultiSelect) selected.Clear();
        if (key is not null && slots.ContainsKey(key)) selected.Add(key);
        SelectionChanged?.Invoke();
        Changed?.Invoke();
    }

    /// <summary>Pans and zooms so every node shows.</summary>
    public void Fit(float margin = 40)
    {
        if (nodes.Count == 0) { PanX = PanY = margin; zoom = 1; Changed?.Invoke(); return; }
        float left = nodes.Min(n => n.X), top = nodes.Min(n => n.Y);
        float right = nodes.Max(n => n.X + n.Width), bottom = nodes.Max(n => n.Y + NodeHeight(n));
        zoom = Math.Clamp(Math.Min((width - 2 * margin) / Math.Max(1, right - left), (height - 2 * margin) / Math.Max(1, bottom - top)), MinZoom, Math.Min(1.25f, MaxZoom));
        PanX = (width - (right - left) * zoom) / 2 - left * zoom;
        PanY = (height - (bottom - top) * zoom) / 2 - top * zoom;
        Changed?.Invoke();
    }

    /// <summary>Zooms by <paramref name="factor"/> around a point in canvas units relative to the graph's top left.</summary>
    public void ZoomAt(float factor, float x, float y)
    {
        float next = Math.Clamp(zoom * factor, MinZoom, MaxZoom);
        // The graph point under (x, y) stays under it.
        PanX = x - (x - PanX) * next / zoom;
        PanY = y - (y - PanY) * next / zoom;
        zoom = next;
        Changed?.Invoke();
    }

    public float NodeHeight(GraphNode node) =>
        HeaderHeight + 8 + Math.Max(node.inputs.Count, node.outputs.Count) * RowHeight + (node.ContentHeight > 0 ? node.ContentHeight + 8 : 0) + 8;

    /// <summary>Where a port's dot is, in graph units.</summary>
    public (float X, float Y) PortPosition(GraphNode node, GraphPort port, bool output)
    {
        int index = output ? node.outputs.IndexOf(port) : node.inputs.IndexOf(port);
        return (node.X + (output ? node.Width : 0), node.Y + HeaderHeight + 8 + index * RowHeight + RowHeight / 2);
    }

    private (float X, float Y) Screen((float X, float Y) p) => (p.X * zoom + PanX, p.Y * zoom + PanY);
    private (float X, float Y) Graph(float x, float y) => ((x - PanX) / zoom, (y - PanY) / zoom);

    private ulong Root => first;
    private ulong Key(GraphNode node, int part) => first + k_Nodes + (ulong)slots[node.Key] * k_KeysPerNode + (ulong)part;
    private ulong InDot(GraphNode node, int i) => Key(node, 8 + i * 3);
    private ulong OutDot(GraphNode node, int i) => Key(node, 32 + i * 3);

    private uint PortColor(GraphPort port) => port.Color != 0 ? port.Color : WireColor;

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        // The color sits on its own box: a touchable widget with a background of its own lights up under the pointer.
        tree.Add(new(Root, Kind.Stack, parent) { Options = Options.PointerEvents | Options.ClipChildren }, "", UiStrings.Get("nodeGraph.name")).Part("nodeGraph");
        tree.Add(new(first + 15, Kind.Box, Root) { Background = Background, Options = Options.ExcludeSemantics }).Part("nodeGraph.background");
        if (ShowGrid && GridSize * zoom >= 8)
        {
            // Grid lines across the visible part, moving with the pan.
            float step = GridSize * zoom;
            int k = 0;
            for (float x = PanX % step; x < width && k < 200; x += step, ++k)
                tree.Add(new(first + 16 + (ulong)k, Kind.Box, Root) { X = x, Width = 1, Background = GridColor, Options = Options.ExcludeSemantics }).Part("nodeGraph.gridLine");
            for (float y = PanY % step; y < height && k < 400; y += step, ++k)
                tree.Add(new(first + 16 + (ulong)k, Kind.Box, Root) { Y = y, Height = 1, Background = GridColor, Options = Options.ExcludeSemantics }).Part("nodeGraph.gridLine");
        }
        // Wires under the nodes.
        for (int i = 0; i < links.Count; ++i)
        {
            var link = links[i];
            var from = Find(link.FromNode)!;
            var to = Find(link.ToNode)!;
            var output = from.outputs.Find(p => p.Key == link.FromPort)!;
            var input = to.inputs.Find(p => p.Key == link.ToPort)!;
            bool lit = selected.Contains(from.Key) || selected.Contains(to.Key);
            Wire(tree, first + k_Links + (ulong)i * k_KeysPerLink, Screen(PortPosition(from, output, true)), Screen(PortPosition(to, input, false)),
                lit ? AccentColor : PortColor(output));
        }
        foreach (var node in nodes) BuildNode(tree, node);
        if (pulling is { } pull)
        {
            var start = Screen(PortPosition(pull.Node, pull.Port, pull.FromOutput));
            bool fits = hoverPort is not null;
            var (a, b) = pull.FromOutput ? (start, wireEnd) : (wireEnd, start);
            Wire(tree, first + k_Live, a, b, fits ? AccentColor : Ui.Fade(PortColor(pull.Port), 0xcc));
        }
        if (ShowZoomButtons)
        {
            tree.Add(new(first + 8, Kind.Row, Root) { Width = -1, Height = 40, AlignX = 1, AlignY = 1, X = -12, Y = -12, Gap = 4, Padding = 4, Radius = 12, Background = NodeColor, ZIndex = 100 })
                .Part("nodeGraph.zoomBar");
            ZoomButton(tree, first + 9, "−", UiStrings.Get("common.zoomOut"), 44);
            tree.Add(new(first + 10, Kind.Button, first + 8) { Width = 64, Padding = 0, Radius = 8, FontSize = FontSize * .85f, Background = 0x00000001, BorderWidth = -1, Foreground = MutedTextColor }, $"{zoom * 100:0}%", UiStrings.Get("nodeGraph.actualSize"))
                .Part("nodeGraph.zoomLevel");
            ZoomButton(tree, first + 11, "+", UiStrings.Get("common.zoomIn"), 44);
            ZoomButton(tree, first + 12, UiStrings.Get("nodeGraph.fit"), UiStrings.Get("nodeGraph.fitAll"), 52);
        }
    }

    private void ZoomButton(WidgetTree tree, ulong id, string text, string name, float size) =>
        tree.Add(new(id, Kind.Button, first + 8) { Width = size, Padding = 0, Radius = 8, FontSize = FontSize * 1.2f, Background = 0x00000001, BorderWidth = -1, Foreground = TextColor }, text, name)
            .Part("nodeGraph.zoomButton");

    // A cubic curve leaving the output to the right and entering the input from the left.
    private void Wire(WidgetTree tree, ulong id, (float X, float Y) a, (float X, float Y) b, uint color)
    {
        float reach = Math.Max(40 * zoom, MathF.Abs(b.X - a.X) * .5f);
        var path = new PathData().MoveTo(a.X, a.Y).CubicTo(a.X + reach, a.Y, b.X - reach, b.Y, b.X, b.Y);
        tree.Add(new(id + 1, Kind.Path, Root)
        {
            BorderWidth = WireWidth * Math.Max(.6f, zoom), BorderColor = color, Options = Options.ExcludeSemantics
        }, path.ToString()).Part("nodeGraph.wire");
    }

    private void BuildNode(WidgetTree tree, GraphNode node)
    {
        var (x, y) = Screen((node.X, node.Y));
        float z = zoom, h = NodeHeight(node) * z;
        bool chosen = selected.Contains(node.Key);
        ulong frame = Key(node, 0);
        tree.Add(new(frame, Kind.Stack, Root)
        {
            X = x, Y = y, Width = node.Width * z, Height = h, Radius = 10 * z, Background = NodeColor, BorderWidth = -1,
            ShadowColor = 0x00000080, ShadowBlur = 16 * z, ShadowY = 4 * z, ZIndex = moving == node ? 2 : 1,
            Options = Options.ClipChildren
        }, "", UiStrings.Format("nodeGraph.node", node.Title)).Part(chosen ? "nodeGraph.node nodeGraph.node.chosen" : "nodeGraph.node");
        // The title bar moves the node; it takes the pointer before the graph does.
        ulong header = Key(node, 1);
        tree.Add(new(header, Kind.Row, frame)
        {
            Height = HeaderHeight * z, Padding = 10 * z, Gap = 6 * z, Background = node.Color != 0 ? node.Color : HeaderColor,
            Options = Options.PointerEvents
        }).Part("nodeGraph.header");
        if (node.Icon.Length > 0)
            tree.Add(new(Key(node, 2), Kind.Text, header) { Width = -1, AlignY = .5f, FontSize = FontSize * z, Options = Options.ExcludeSemantics }, node.Icon).Part("nodeGraph.icon");
        tree.Add(new(Key(node, 3), Kind.Text, header)
        {
            AlignY = .5f, FontSize = FontSize * z, Style = FontStyle.Bold, Overflow = TextOverflow.Ellipsis, Align = TextAlign.Left,
            Foreground = TextColor, Options = Options.ExcludeSemantics
        }, node.Title).Part("nodeGraph.title");
        for (int i = 0; i < node.inputs.Count; ++i) Port(tree, node, node.inputs[i], i, false);
        for (int i = 0; i < node.outputs.Count; ++i) Port(tree, node, node.outputs[i], i, true);
        if (node.Content is { } content && node.ContentHeight > 0)
        {
            ulong body = Key(node, 4);
            int rows = Math.Max(node.inputs.Count, node.outputs.Count);
            tree.Add(new(body, Kind.Stack, frame)
            {
                X = 10 * z, Y = (HeaderHeight + 8 + rows * RowHeight) * z, Width = (node.Width - 20) * z, Height = node.ContentHeight * z
            });
            content(tree, body, z);
        }
        // The outline is its own widget on top, so the title bar does not cover its top edge.
        tree.Add(new(Key(node, 5), Kind.Box, frame)
        {
            Radius = 10 * z, BorderWidth = chosen ? 2 : 1, BorderColor = chosen ? AccentColor : BorderColor, ZIndex = 10,
            Options = Options.ExcludeSemantics
        }).Part(chosen ? "nodeGraph.outline nodeGraph.outline.chosen" : "nodeGraph.outline");
    }

    private void Port(WidgetTree tree, GraphNode node, GraphPort port, int index, bool output)
    {
        float z = zoom, dot = 14 * z;
        float rowY = (HeaderHeight + 8 + index * RowHeight) * z;
        bool wired = links.Any(l => output ? l.FromNode == node.Key && l.FromPort == port.Key : l.ToNode == node.Key && l.ToPort == port.Key);
        bool target = hoverPort is { } h && h.Node == node && h.Port == port;
        uint color = PortColor(port);
        ulong id = output ? OutDot(node, index) : InDot(node, index);
        // The dot sits on the node's edge; its touch area is wider than it looks.
        tree.Add(new(id, Kind.Stack, Key(node, 0))
        {
            X = output ? node.Width * z - 22 * z : 0, Y = rowY, Width = 22 * z, Height = RowHeight * z, Options = Options.PointerEvents
        }, "", UiStrings.Format(output ? "nodeGraph.output" : "nodeGraph.input", port.Label, node.Title));
        tree.Add(new(id + 1, Kind.Box, id)
        {
            Width = dot, Height = dot, AlignX = output ? 1 : 0, AlignY = .5f, X = output ? -4 * z : 4 * z, Radius = dot / 2,
            Background = wired || target ? color : NodeColor, BorderWidth = target ? 3 : 2, BorderColor = target ? AccentColor : color,
            Options = Options.ExcludeSemantics
        }).Part(target ? "nodeGraph.port nodeGraph.port.target" : "nodeGraph.port");
        tree.Add(new(id + 2, Kind.Text, Key(node, 0))
        {
            X = output ? node.Width * z / 2 : 24 * z, Y = rowY, Width = node.Width * z / 2 - 24 * z, Height = RowHeight * z, FontSize = FontSize * .9f * z,
            Overflow = TextOverflow.Ellipsis, Align = output ? TextAlign.Right : TextAlign.Left, Foreground = MutedTextColor, Options = Options.ExcludeSemantics
        }, port.Label).Part("nodeGraph.portLabel");
    }

    /// <summary>Follows the graph's size.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!Ui.Exists(canvas, Root)) EndInput();
        if (canvas.TryGetBounds(Root, out var area) && area.Width > 0 &&
            (MathF.Abs(area.Width - width) > .5f || MathF.Abs(area.Height - height) > .5f))
        {
            (width, height) = (area.Width, area.Height);
            Changed?.Invoke();
        }
    }

    // The node and port a dot key belongs to.
    private (GraphNode Node, GraphPort Port, bool Output)? PortOf(ulong id)
    {
        if (id < first + k_Nodes || id >= first + k_Live) return null;
        ulong at = id - first - k_Nodes;
        int slot = (int)(at / k_KeysPerNode), part = (int)(at % k_KeysPerNode);
        var node = nodes.Find(n => slots[n.Key] == slot);
        if (node is null || part < 8 || (part - 8) % 3 != 0) return null;
        bool output = part >= 32;
        int index = (part - (output ? 32 : 8)) / 3;
        var ports = output ? node.outputs : node.inputs;
        return index < ports.Count ? (node, ports[index], output) : null;
    }

    private GraphNode? NodeOf(ulong id, int part)
    {
        if (id < first + k_Nodes || id >= first + k_Live) return null;
        ulong at = id - first - k_Nodes;
        if ((int)(at % k_KeysPerNode) != part) return null;
        int slot = (int)(at / k_KeysPerNode);
        return nodes.Find(n => slots[n.Key] == slot);
    }

    // The nearest port of the other kind that the pulled wire could join, within reach of the pointer.
    private (GraphNode Node, GraphPort Port)? Target(float x, float y)
    {
        if (pulling is not { } pull) return null;
        (GraphNode, GraphPort)? best = null;
        float reach = 26 * Math.Max(.7f, zoom), bestDistance = float.MaxValue;
        foreach (var node in nodes)
            foreach (var port in pull.FromOutput ? node.inputs : node.outputs)
            {
                var (px, py) = Screen(PortPosition(node, port, !pull.FromOutput));
                float d = MathF.Sqrt((px - x) * (px - x) + (py - y) * (py - y));
                if (d > reach || d >= bestDistance) continue;
                var link = pull.FromOutput ? new GraphLink(pull.Node.Key, pull.Port.Key, node.Key, port.Key)
                    : new GraphLink(node.Key, port.Key, pull.Node.Key, pull.Port.Key);
                if (Check(link) is not null) continue;
                best = (node, port);
                bestDistance = d;
            }
        return best;
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + k_Range) return false;
        canvas.TryGetBounds(Root, out var area);
        float lx = e.X - area.X, ly = e.Y - area.Y;
        switch (e.Type)
        {
            case EventType.Click when e.Id == first + 9: ZoomAt(1 / 1.25f, width / 2, height / 2); return true;
            case EventType.Click when e.Id == first + 11: ZoomAt(1.25f, width / 2, height / 2); return true;
            case EventType.Click when e.Id == first + 10: ZoomAt(1 / zoom, width / 2, height / 2); return true;
            case EventType.Click when e.Id == first + 12: Fit(); return true;
            case EventType.PointerDown when !readOnly && PortOf(e.Id) is { } hit:
            {
                canvas.ClaimPointer(e.Id);
                // Only the pressed dot's events steer the wire; the claim sends the graph itself a release.
                pressed = e.Id;
                claimed = true;
                var (node, port, output) = hit;
                if (!output && links.FirstOrDefault(l => l.ToNode == node.Key && l.ToPort == port.Key) is { FromNode: not null } wired && !port.Multiple)
                {
                    // Pulling a wire off an input picks it up by its other end.
                    Disconnect(wired);
                    var from = this[wired.FromNode];
                    pulling = (from, from.outputs.Find(p => p.Key == wired.FromPort)!, true);
                }
                else pulling = (node, port, output);
                wireEnd = (lx, ly);
                hoverPort = Target(lx, ly);
                Changed?.Invoke();
                return true;
            }
            case EventType.PointerMove when pulling is not null && e.Id == pressed:
                wireEnd = (lx, ly);
                hoverPort = Target(lx, ly);
                Changed?.Invoke();
                return true;
            case EventType.PointerUp when pulling is { } pull && e.Id == pressed:
            {
                var target = Target(lx, ly);
                pulling = null;
                hoverPort = null;
                if (target is { } t)
                {
                    if (pull.FromOutput) Connect(pull.Node.Key, pull.Port.Key, t.Node.Key, t.Port.Key);
                    else Connect(t.Node.Key, t.Port.Key, pull.Node.Key, pull.Port.Key);
                }
                else if (PortOf(e.Id) is not { } same || same.Port != pull.Port)
                {
                    var (gx, gy) = Graph(lx, ly);
                    WireDropped?.Invoke(pull.Node.Key, pull.Port.Key, pull.FromOutput, gx, gy);
                }
                Changed?.Invoke();
                return true;
            }
            case EventType.PointerDown when NodeOf(e.Id, 1) is { } node:
            {
                canvas.ClaimPointer(e.Id);
                claimed = true;
                dragged = false;
                // A chosen node may start a drag of the whole choice, so it is let go of on release.
                unselect = MultiSelect && selected.Contains(node.Key);
                Tap(node);
                moving = node;
                group.Clear();
                if (!readOnly && node.Movable)
                    foreach (var other in nodes)
                        if (other == node || (MultiSelect && other.Movable && selected.Contains(node.Key) && selected.Contains(other.Key))) group.Add((other, other.X, other.Y));
                (downX, downY) = (lx, ly);
                (grabX, grabY) = Graph(lx, ly);
                return true;
            }
            case EventType.PointerMove when moving is not null && NodeOf(e.Id, 1) == moving:
            {
                if (!dragged && MathF.Abs(lx - downX) + MathF.Abs(ly - downY) <= 6) return true;
                dragged = true;
                var (gx, gy) = Graph(lx, ly);
                foreach (var (node, x, y) in group) (node.X, node.Y) = (x + gx - grabX, y + gy - grabY);
                if (group.Count > 0) Changed?.Invoke();
                return true;
            }
            case EventType.PointerUp when moving is not null && NodeOf(e.Id, 1) == moving:
            {
                var key = moving.Key;
                moving = null;
                if (dragged)
                {
                    if (Snap > 0)
                        foreach (var (node, _, _) in group) (node.X, node.Y) = (MathF.Round(node.X / Snap) * Snap, MathF.Round(node.Y / Snap) * Snap);
                    foreach (var (node, _, _) in group.ToArray()) NodeMoved?.Invoke(node.Key);
                }
                else if (unselect && selected.Remove(key)) SelectionChanged?.Invoke();
                group.Clear();
                Changed?.Invoke();
                return true;
            }
            // The graph sees presses on nodes and ports too, after them; once they claimed the press it lets go.
            case EventType.PointerDown or EventType.PointerUp when e.Id == Root && claimed:
                if (e.Type == EventType.PointerUp) claimed = false;
                return true;
            case EventType.PointerDown when e.Id == Root:
                ++fingers;
                if (fingers == 2) { pinchZoom = zoom; panning = false; return true; }
                panning = true;
                decided = false;
                panGrabX = lx;
                panGrabY = ly;
                panStartX = PanX;
                panStartY = PanY;
                return true;
            case EventType.PointerMove when e.Id == Root && panning && fingers == 1:
                if (!decided && MathF.Abs(lx - panGrabX) + MathF.Abs(ly - panGrabY) > 6)
                {
                    decided = true;
                    canvas.ClaimPointer(Root);
                }
                if (!decided) return true;
                PanX = panStartX + lx - panGrabX;
                PanY = panStartY + ly - panGrabY;
                Changed?.Invoke();
                return true;
            case EventType.Pinch when e.Id == Root:
            {
                float next = Math.Clamp(pinchZoom * e.Value, MinZoom, MaxZoom);
                ZoomAt(next / zoom, e.X - area.X, e.Y - area.Y);
                return true;
            }
            case EventType.PointerUp when e.Id == Root:
                fingers = Math.Max(0, fingers - 1);
                // A tap on the background clears the selection.
                if (panning && !decided && selected.Count > 0) Select(null);
                panning = false;
                return true;
            case EventType.ContextMenu when !readOnly:
            {
                var node = nodes.LastOrDefault(n =>
                {
                    var (x, y) = Screen((n.X, n.Y));
                    return lx >= x && ly >= y && lx < x + n.Width * zoom && ly < y + NodeHeight(n) * zoom;
                });
                ContextMenu?.Invoke(node?.Key, e.X, e.Y);
                return true;
            }
        }
        return true;
    }

    private void Tap(GraphNode node)
    {
        double now = clock.Elapsed.TotalSeconds;
        bool twice = lastTap.Node == node.Key && now - lastTap.Time < .4;
        lastTap = twice ? ("", 0) : (node.Key, now);
        if (twice) { unselect = false; NodeActivated?.Invoke(node.Key); return; }
        if (!unselect) Select(node.Key, MultiSelect);
        // Picked nodes come to the front, unless the selection's handler removed this one.
        if (nodes.Remove(node)) nodes.Add(node);
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Background;
        GridColor = p.Line;
        NodeColor = Ui.Fade(p.Panel, 0xf5);
        HeaderColor = p.Surface;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        WireColor = p.MutedText;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}

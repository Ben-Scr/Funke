using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace Funke.UI.Widgets;

internal static unsafe class NativeFiles
{
    private const string Lib = "Pkg.Funke.UI.Native";

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_DragFiles")]
    internal static extern int DragFiles(ulong handle, Contact phase, float x, float y, byte* paths, int bytes);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_FileDragTarget")]
    internal static extern int FileDragTarget(ulong handle, out ulong id);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_DroppedFiles")]
    internal static extern int DroppedFiles(ulong handle, byte* dst, int capacity);
}

public sealed unsafe partial class WidgetCanvas
{
    /// <summary>The paths of the latest <see cref="EventType.FilesDropped"/> on this canvas.</summary>
    public IReadOnlyList<string> DroppedFiles
    {
        get
        {
            int length = Check(NativeFiles.DroppedFiles(Handle, null, 0));
            if (length == 0) return Array.Empty<string>();
            var buffer = new byte[length];
            fixed (byte* bytes = buffer)
                if (Check(NativeFiles.DroppedFiles(Handle, bytes, length)) != length)
                    throw new InvalidOperationException("The dropped files changed during the read.");
            return Encoding.UTF8.GetString(buffer).Split('\n', StringSplitOptions.RemoveEmptyEntries);
        }
    }

    /// <summary>The AcceptFiles widget files from the OS hover over, zero when none.</summary>
    public ulong FileDragTarget
    {
        get
        {
            Require(NativeFiles.FileDragTarget(Handle, out ulong id));
            return id;
        }
    }

    /// <summary>
    /// Feeds files dragged from the OS, at (x, y) in canvas units: Begin and Move hover, End drops <paramref name="paths"/>,
    /// Cancel leaves. Mounted canvases get real drops from the engine; this is for previews and tests. Returns whether
    /// an AcceptFiles widget is under the point.
    /// </summary>
    public bool DragFiles(Contact phase, float x, float y, IReadOnlyList<string>? paths = null)
    {
        string text = paths == null ? "" : string.Join('\n', paths);
        byte[] data = Encoding.UTF8.GetBytes(text);
        fixed (byte* bytes = data) return Check(NativeFiles.DragFiles(Handle, phase, x, y, bytes, data.Length)) != 0;
    }
}

/// <summary>
/// A panel that takes files: dropped from Explorer, Finder or the browser page onto it, or picked with its Browse
/// button through <see cref="FileDialog"/> (which also works on phones, where nothing can be dropped). Its dashed
/// border lights up while files hover over it. Filters limit the file types; files that do not match go to Rejected.
/// Build it inside a WidgetView's Build, pass every event to HandleEvent and rebuild when Changed fires. It uses the
/// widget keys from <c>firstId</c> up to <c>firstId + 7</c>.
/// </summary>
public sealed class FileDropZone
{
    private const string UploadIcon = "M0 0M24 24M12 15V4M7 9l5-5 5 5M4 15v4a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-4";
    private readonly ulong first;
    private bool enabled = true, readOnly, hovering;

    public FileDropZone(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 8) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static z => ((FileDropZone)z).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the zone's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>Files dropped or picked that pass the filters.</summary>
    public event Action<IReadOnlyList<string>>? FilesReceived;
    /// <summary>Files dropped that the filters turn away.</summary>
    public event Action<IReadOnlyList<string>>? Rejected;

    /// <summary>False dims the zone; it takes no files and the button does nothing.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; hovering &= value; Changed?.Invoke(); } }
    /// <summary>Shown as usual but takes no files.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; hovering &= !value; Changed?.Invoke(); } }
    /// <summary>True while files are dragged over the zone.</summary>
    public bool IsHovering => hovering;

    public string Title { get => title ?? UiStrings.Get("fileDropZone.title"); set => title = value; }
    private string? title, browseLabel, name;
    /// <summary>The line under the title; null lists the filters' extensions.</summary>
    public string? Hint { get; set; }
    /// <summary>Text of the button that opens the file dialog; empty hides it.</summary>
    public string BrowseLabel { get => browseLabel ?? UiStrings.Get("fileDropZone.browse"); set => browseLabel = value; }
    /// <summary>The file types taken; none takes everything.</summary>
    public FileFilter[] Filters { get; set; } = Array.Empty<FileFilter>();
    /// <summary>Whether the file dialog lets the user pick several files. Drops always take every file that passes.</summary>
    public bool Multiple { get; set; } = true;
    /// <summary>The screen-reader name.</summary>
    public string Name { get => name ?? UiStrings.Get("fileDropZone.name"); set => name = value; }

    public float Height { get; set; } = 180;
    public float Radius { get; set; } = 14;
    public float FontSize { get; set; } = 18;
    public uint BackgroundColor { get; set; } = 0x1a2232ff;
    public uint HoverColor { get; set; } = 0x45c8ae26;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;

    private ulong Zone => first;
    private ulong Content => first + 1;
    private ulong Icon => first + 2;
    private ulong TitleText => first + 3;
    private ulong HintText => first + 4;
    private ulong Browse => first + 5;

    public void Build(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        int start = tree.Count;
        bool takes = enabled && !readOnly;
        bool lit = hovering && takes;
        tree.Add(new(Zone, Kind.Box, parent)
        {
            Height = Height, Radius = Radius, Padding = 16, BorderWidth = lit ? 3 : 2, BorderDash = 8,
            BorderColor = lit ? AccentColor : BorderColor, Background = lit ? HoverColor : BackgroundColor,
            Options = takes ? Options.AcceptFiles : Options.None
        }, "", Name).Part(lit ? "fileDropZone fileDropZone.hover" : "fileDropZone");
        tree.Add(new(Content, Kind.Column, Zone) { Width = -1, Height = -1, AlignX = .5f, AlignY = .5f, Gap = 8 });
        tree.Add(new(Icon, Kind.Path, Content)
        {
            Width = 36, Height = 36, AlignX = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = lit ? AccentColor : MutedTextColor,
            Options = Options.ExcludeSemantics
        }, UploadIcon).Part("fileDropZone.icon");
        tree.Add(new(TitleText, Kind.Text, Content)
        {
            Height = FontSize * 1.4f, FontSize = FontSize, Foreground = TextColor, Align = TextAlign.Center, Options = Options.ExcludeSemantics
        }, lit ? UiStrings.Get("fileDropZone.release") : Title).Part("fileDropZone.title");
        string hint = Hint ?? DescribeFilters();
        if (hint.Length > 0)
            tree.Add(new(HintText, Kind.Text, Content)
            {
                Height = FontSize * 1.2f, FontSize = FontSize * .78f, Foreground = MutedTextColor, Align = TextAlign.Center,
                Options = Options.ExcludeSemantics
            }, hint).Part("fileDropZone.hint");
        if (BrowseLabel.Length > 0 && FileDialog.CanOpen)
            tree.Add(new(Browse, Kind.Button, Content) { Width = -1, Height = FontSize * 2, AlignX = .5f, FontSize = FontSize * .85f, Padding = 10,
                Options = readOnly ? Options.Disabled : Options.None }, BrowseLabel).Part("button.secondary fileDropZone.browse");
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (e.Id < first || e.Id >= first + 8) return false;
        if (!enabled || readOnly) return true;
        switch (e.Type)
        {
            case EventType.FileDragEnter when e.Id == Zone:
                SetHover(true);
                return true;
            case EventType.FileDragLeave when e.Id == Zone:
                SetHover(false);
                return true;
            case EventType.FilesDropped when e.Id == Zone:
                SetHover(false);
                Deliver(canvas.DroppedFiles);
                return true;
            case EventType.Click when e.Id == Browse:
                FileDialog.Open(files =>
                {
                    var paths = new List<string>(files.Count);
                    foreach (PickedFile file in files) paths.Add(file.Path);
                    if (paths.Count > 0) Deliver(paths);
                }, Filters.Length > 0 ? Filters : null, Multiple);
                return true;
        }
        return true;
    }

    /// <summary>Keeps the hover look in step with the canvas when an event was missed (the canvas was rebuilt mid-drag).</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        SetHover(enabled && !readOnly && canvas.FileDragTarget == Zone);
    }

    /// <summary>Whether a path passes the filters.</summary>
    public bool Accepts(string path)
    {
        bool any = false;
        foreach (FileFilter filter in Filters)
        {
            if (filter == null) continue;
            if (filter.Extensions.Count == 0) return true;
            any = true;
            foreach (string extension in filter.Extensions)
                if (path.EndsWith("." + extension, StringComparison.OrdinalIgnoreCase)) return true;
        }
        return !any;
    }

    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        BackgroundColor = p.Panel;
        BorderColor = p.Border;
        AccentColor = p.Accent;
        HoverColor = (p.Accent & 0xffffff00u) | (p.IsDark ? 0x26u : 0x1cu);
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        Changed?.Invoke();
    }

    private void SetHover(bool value)
    {
        if (hovering == value) return;
        hovering = value;
        Changed?.Invoke();
    }

    private void Deliver(IReadOnlyList<string> paths)
    {
        var taken = new List<string>();
        var refused = new List<string>();
        foreach (string path in paths) (Accepts(path) ? taken : refused).Add(path);
        if (taken.Count > 0) FilesReceived?.Invoke(taken);
        if (refused.Count > 0) Rejected?.Invoke(refused);
    }

    private string DescribeFilters()
    {
        var extensions = new List<string>();
        foreach (FileFilter filter in Filters)
            if (filter != null) foreach (string extension in filter.Extensions) extensions.Add("." + extension);
        return extensions.Count == 0 ? "" : string.Join("  ", extensions);
    }
}

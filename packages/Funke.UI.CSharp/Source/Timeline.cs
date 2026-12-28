using System;
using System.Collections.Generic;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>A block of time on a <see cref="TimelineTrack"/>, such as an animation, a sound or a cutscene shot.</summary>
public sealed class TimelineClip
{
    internal uint Key;
    /// <summary>Seconds from the timeline's start.</summary>
    public double Start { get; set; }
    public double Length { get; set; } = 1;
    public double End => Start + Length;
    public string Label { get; set; } = "";
    /// <summary>Zero takes the track's color.</summary>
    public uint Color { get; set; }
    /// <summary>The clip cannot be moved or resized.</summary>
    public bool Locked { get; set; }
    /// <summary>Your own data for the clip.</summary>
    public object? Tag { get; set; }
}

/// <summary>A row of a <see cref="Timeline"/>.</summary>
public sealed class TimelineTrack(string name, uint color = 0x45c8aeff)
{
    public string Name { get; set; } = name;
    public uint Color { get; set; } = color;
    /// <summary>Clips of this track keep still and other clips cannot be dropped on it.</summary>
    public bool Locked { get; set; }
    public List<TimelineClip> Clips { get; } = [];
    /// <summary>Your own data for the track.</summary>
    public object? Tag { get; set; }
}

/// <summary>
/// A timeline like those of animation and video editors: tracks with clips on a time ruler and a playhead. Drag the
/// ruler to scrub; drag a clip to move it in time or to another track, drag its ends to trim it; clips snap to the
/// ruler's steps, to other clips' ends and to the playhead (<see cref="Snapping"/>). Drag empty space to scroll, pinch
/// or use the toolbar to zoom, Fit to see everything. The play button runs the playhead (<see cref="Playing"/>, driven by
/// Update). Clips are focusable buttons; the playhead and the chosen clip move with the arrow keys. Build it inside a
/// WidgetView's Build, pass every event to HandleEvent, call Update every frame and rebuild when Changed fires. It uses the
/// widget keys from <c>firstId</c> up to <c>firstId + 2^23 - 1</c>.
/// </summary>
public sealed class Timeline
{
    private const int k_MaxTracks = 64, k_MaxTicks = 64;
    private const ulong k_Range = 1UL << 23, k_Clips = 0x1000;
    private const uint k_MaxClipKey = (uint)((k_Range - k_Clips) / 4) - 1;
    private readonly ulong first;
    private uint nextKey = 1;
    private double playhead, offset;
    private float areaW = 800;
    private TimelineClip? selected;
    // What a press is doing: 0 nothing, 1 scrubbing, 2 moving a clip, 3 trimming its start, 4 its end, 5 panning.
    private int mode, fingers;
    private double grabStart, grabLength, grabTime;
    private float grabX;
    private double pinchScale;
    private TapTracker taps;
    private bool playing;

    public Timeline(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - k_Range) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static t => ((Timeline)t).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the timeline's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; EndInput(); Changed?.Invoke(); } }
    /// <summary>The playhead can be scrubbed and played, clips chosen and the view scrolled and zoomed, but clips stay put.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; EndInput(); Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    // A press that is cut off (disabled, or gone from the screen) gets no release.
    private void EndInput() { fingers = 0; mode = 0; }
    public event Action<double>? PlayheadChanged;
    /// <summary>A clip moved or was trimmed, also while dragged.</summary>
    public event Action<TimelineClip>? ClipChanged;
    /// <summary>A clip was let go after a drag, or moved by a key.</summary>
    public event Action<TimelineClip>? ClipCommitted;
    public event Action<TimelineClip?>? SelectionChanged;
    public event Action<bool>? PlayingChanged;

    public List<TimelineTrack> Tracks { get; } = [];
    /// <summary>Seconds the timeline spans.</summary>
    public double Duration { get; set; } = 10;
    public double Playhead { get => playhead; set => SetPlayhead(value, false); }
    public TimelineClip? Selected => selected;
    public bool Playing
    {
        get => playing;
        set { if (playing == value) return; playing = value; if (playing && playhead >= Duration) SetPlayhead(0, true); PlayingChanged?.Invoke(playing); Changed?.Invoke(); }
    }
    /// <summary>Playing wraps around at the end instead of stopping.</summary>
    public bool Loop { get; set; }
    /// <summary>Playback speed, 1 is real time.</summary>
    public double Speed { get; set; } = 1;
    /// <summary>Zoom: canvas units per second.</summary>
    public double PixelsPerSecond { get => pps; set { pps = Math.Clamp(value, 4, 4000); Changed?.Invoke(); } }
    private double pps = 80;
    /// <summary>The time at the area's left edge.</summary>
    public double Offset { get => offset; set { offset = Math.Clamp(value, 0, Math.Max(0, Duration - areaW / pps)); Changed?.Invoke(); } }
    public bool Snapping { get; set; } = true;
    /// <summary>Clips on one track may overlap. Off (the default), moving and trimming stop at the neighbouring clips,
    /// and a clip dragged to another track goes there only where it fits.</summary>
    public bool AllowOverlap { get; set; }
    /// <summary>Ripple editing: trimming a clip moves the later clips on its track by as much, and deleting one pulls
    /// them left to close the gap. The toolbar has a switch for it.</summary>
    public bool Ripple { get; set; }
    /// <summary>Seconds clips snap to; zero takes the ruler's step.</summary>
    public double SnapStep { get; set; }
    public double MinClipLength { get; set; } = .1;
    /// <summary>The view scrolls to keep the playhead in sight while playing.</summary>
    public bool FollowPlayhead { get; set; } = true;
    public bool ShowToolbar { get; set; } = true;
    /// <summary>The accessible name; null or unset reads the built-in "timeline.name" from <see cref="UiStrings"/>.</summary>
    public string Name { get => name ?? UiStrings.Get("timeline.name"); set => name = value; }
    private string? name;
    /// <summary>Writes times for the ruler and readout; null writes "1:05.25", or "3.5s" on the ruler.</summary>
    public Func<double, string>? Format { get; set; }

    public float HeaderWidth { get; set; } = 150;
    public float TrackHeight { get; set; } = 46;
    public float RulerHeight { get; set; } = 30;
    public float FontSize { get; set; } = 16;
    public uint Background { get; set; } = 0x131a26ff;
    public uint LaneColor { get; set; } = 0xffffff06;
    public uint HeaderColor { get; set; } = 0x1a2232ff;
    public uint RulerColor { get; set; } = 0x1a2232ff;
    public uint LineColor { get; set; } = 0xffffff14;
    public uint PlayheadColor { get; set; } = 0xe25c5cff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint ButtonColor { get; set; } = 0x233048ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint ClipTextColor { get; set; } = 0x0f141cff;

    private ulong Toolbar => first + 1;
    private ulong PlayButton => first + 2;
    private ulong TimeText => first + 3;
    private ulong SnapButton => first + 5;
    private ulong DeleteButton => first + 6;
    private ulong RippleButton => first + 25;
    private ulong ZoomOut => first + 7;
    private ulong ZoomIn => first + 8;
    private ulong FitButton => first + 9;
    private ulong Body => first + 10;
    private ulong Area => first + 13;
    private ulong Head => first + 16;
    private ulong HeadMark => first + 17;
    private ulong PlayheadInput => first + 18;
    private ulong ClipInput => first + 19;
    private ulong Clip(TimelineClip c) => first + k_Clips + (ulong)c.Key * 4;

    private float AreaHeight => RulerHeight + Math.Min(Tracks.Count, k_MaxTracks) * TrackHeight;
    private float TX(double t) => (float)((t - offset) * pps);
    private double XT(float x) => offset + x / pps;

    public TimelineTrack AddTrack(string name, uint color = 0x45c8aeff)
    {
        if (Tracks.Count >= k_MaxTracks) throw new InvalidOperationException($"A timeline has at most {k_MaxTracks} tracks.");
        var track = new TimelineTrack(name, color);
        Tracks.Add(track);
        Changed?.Invoke();
        return track;
    }

    public TimelineClip AddClip(TimelineTrack track, double start, double length, string label = "", uint color = 0)
    {
        ArgumentNullException.ThrowIfNull(track);
        var clip = new TimelineClip { Start = Math.Max(0, start), Length = Math.Max(MinClipLength, length), Label = label, Color = color };
        track.Clips.Add(clip);
        KeyOf(clip);
        Changed?.Invoke();
        return clip;
    }

    /// <summary>Removes a clip; with <paramref name="ripple"/> the later clips on its track move left to close the gap.</summary>
    public bool RemoveClip(TimelineClip clip, bool ripple = false)
    {
        foreach (var track in Tracks)
            if (track.Clips.Remove(clip))
            {
                if (ripple)
                {
                    double stop = RippleStop(track, clip);
                    foreach (var later in track.Clips)
                        if (!later.Locked && later.Start >= clip.End - 1e-9 && later.Start < stop)
                            later.Start = Math.Max(0, later.Start - clip.Length);
                }
                if (selected == clip) Select(null);
                Changed?.Invoke();
                return true;
            }
        return false;
    }

    public TimelineTrack? TrackOf(TimelineClip clip)
    {
        foreach (var track in Tracks) if (track.Clips.Contains(clip)) return track;
        return null;
    }

    public void Select(TimelineClip? clip)
    {
        if (selected == clip) return;
        selected = clip;
        SelectionChanged?.Invoke(clip);
        Changed?.Invoke();
    }

    private uint KeyOf(TimelineClip clip)
    {
        if (clip.Key != 0) return clip.Key;
        // The clips may come from another timeline and bring their keys along.
        uint key;
        do
        {
            key = nextKey;
            nextKey = nextKey >= k_MaxClipKey ? 1 : nextKey + 1;
        } while (Tracks.Exists(t => t.Clips.Exists(c => c.Key == key)));
        clip.Key = key;
        return clip.Key;
    }

    public string Text(double t)
    {
        if (Format is { } format) return format(t);
        t = Math.Round(Math.Max(0, t), 2);
        int minutes = (int)(t / 60);
        return $"{minutes}:{(t - minutes * 60).ToString("00.00", CultureInfo.InvariantCulture)}";
    }

    private string RulerText(double t) => Format?.Invoke(t) ?? (t < 60 ? t.ToString("0.##", CultureInfo.InvariantCulture) + "s" : Text(t));

    private bool SetPlayhead(double t, bool notify)
    {
        t = Math.Clamp(double.IsFinite(t) ? t : 0, 0, Duration);
        if (t == playhead) return false;
        playhead = t;
        if (notify) PlayheadChanged?.Invoke(playhead);
        return true;
    }

    /// <summary>Shows the whole duration.</summary>
    public void Fit()
    {
        pps = Math.Clamp((areaW - 16) / Math.Max(.1, Duration), 4, 4000);
        offset = 0;
        Changed?.Invoke();
    }

    /// <summary>Zooms by <paramref name="factor"/> (above 1 zooms in) around a point in canvas units from the area's left edge.</summary>
    public void ZoomAt(double factor, float x)
    {
        if (!(factor > 0)) return;
        double at = XT(x);
        pps = Math.Clamp(pps * factor, 4, 4000);
        offset = Math.Clamp(at - x / pps, 0, Math.Max(0, Duration - areaW / pps));
        Changed?.Invoke();
    }

    private static double NiceStep(double seconds)
    {
        double[] steps = [.01, .02, .05, .1, .25, .5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600];
        foreach (double s in steps) if (s >= seconds) return s;
        return 1200;
    }

    private double RulerStep => NiceStep(90 / pps);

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
        if (selected is not null && TrackOf(selected) is null) selected = null;
        tree.Add(new(first, Kind.Column, parent) { Height = -1, Gap = 10 }, "", Name).Part("timeline");
        if (ShowToolbar) BuildToolbar(tree);
        float height = AreaHeight;
        tree.Add(new(Body, Kind.Row, first) { Height = height, Radius = 12, Background = Background, Options = Options.ClipChildren }).Part("timeline.body");
        tree.Add(new(first + 11, Kind.Column, Body) { Width = HeaderWidth, Background = HeaderColor, Options = Options.ExcludeSemantics }).Part("timeline.header");
        tree.Add(new(first + 12, Kind.Box, first + 11) { Height = RulerHeight, Background = RulerColor });
        for (int t = 0; t < Math.Min(Tracks.Count, k_MaxTracks); ++t)
        {
            var track = Tracks[t];
            ulong row = first + 64 + (ulong)t * 4;
            tree.Add(new(row, Kind.Row, first + 11) { Height = TrackHeight, Gap = 10, BorderWidth = -1 });
            tree.Add(new(row + 1, Kind.Box, row) { Width = 4, Height = TrackHeight - 16, AlignY = .5f, Radius = 2, Background = track.Color });
            tree.Add(new(row + 2, Kind.Text, row)
            {
                Height = TrackHeight, FontSize = FontSize, Foreground = track.Locked ? MutedTextColor : TextColor, Align = TextAlign.Left, Overflow = TextOverflow.Ellipsis
            }, track.Name).Part("timeline.trackName");
        }
        tree.Add(new(Area, Kind.Stack, Body) { Options = Options.PointerEvents | Options.ClipChildren }, "", UiStrings.Format("timeline.summary", Name, Tracks.Count));
        for (int t = 0; t < Math.Min(Tracks.Count, k_MaxTracks); ++t)
            tree.Add(new(first + 320 + (ulong)t, Kind.Box, Area)
            {
                Y = RulerHeight + t * TrackHeight, Height = TrackHeight, Background = t % 2 == 0 ? LaneColor : 0x00000001, BorderWidth = -1,
                Options = Options.ExcludeSemantics
            }).Part(t % 2 == 0 ? "timeline.lane" : "timeline.lane.alternate");
        BuildRuler(tree, height);
        // Only the clips in view are built.
        double from = offset, to = offset + areaW / pps;
        for (int t = 0; t < Math.Min(Tracks.Count, k_MaxTracks); ++t)
        {
            var track = Tracks[t];
            foreach (var clip in track.Clips)
            {
                if (clip.End < from || clip.Start > to) continue;
                KeyOf(clip);
                ulong id = Clip(clip);
                bool chosen = clip == selected;
                uint color = clip.Color != 0 ? clip.Color : track.Color;
                float x = TX(clip.Start), w = Math.Max(4, (float)(clip.Length * pps));
                tree.Add(new(id, Kind.Button, Area)
                {
                    X = x, Y = RulerHeight + t * TrackHeight + 5, Width = w, Height = TrackHeight - 10, Padding = 0, Radius = 8, Background = color,
                    BorderWidth = chosen ? 2.5f : 1, BorderColor = chosen ? 0xffffffff : color & 0xffffff00 | 0x60, ZIndex = chosen ? 2 : 1,
                    Options = chosen ? Options.Selected : Options.None
                }, "", ClipName(clip, track, chosen)).Part(chosen ? "timeline.clip timeline.clip.chosen" : "timeline.clip");
                // The label stays readable when the clip starts left of the view.
                float shift = Math.Max(0, -x);
                if (clip.Label.Length > 0 && w - shift > 24)
                    tree.Add(new(id + 1, Kind.Text, id)
                    {
                        X = shift, Width = w - shift, Height = TrackHeight - 10, Padding = 10, FontSize = FontSize * .95f, Foreground = ClipTextColor,
                        Style = FontStyle.Bold, Align = TextAlign.Left, Overflow = TextOverflow.Ellipsis, Options = Options.ExcludeSemantics
                    }, clip.Label).Part("timeline.clipLabel");
                if (chosen && !readOnly && !clip.Locked && !track.Locked)
                {
                    // Grips at both ends show where a drag trims.
                    tree.Add(new(id + 2, Kind.Box, id) { X = 3, Width = 4, Height = TrackHeight * .45f, AlignY = .5f, Radius = 2, Background = 0xffffffcc, Options = Options.ExcludeSemantics });
                    tree.Add(new(id + 3, Kind.Box, id) { X = -3, AlignX = 1, Width = 4, Height = TrackHeight * .45f, AlignY = .5f, Radius = 2, Background = 0xffffffcc, Options = Options.ExcludeSemantics });
                }
            }
        }
        float px = TX(playhead);
        tree.Add(new(Head, Kind.Box, Area) { X = px - 1, Width = 2, Height = height, Background = PlayheadColor, ZIndex = 5, Options = Options.ExcludeSemantics })
            .Part("timeline.playhead");
        tree.Add(new(HeadMark, Kind.Path, Area)
        {
            X = px - 7, Width = 14, Height = 16, Fit = ImageFit.Stretch, Background = PlayheadColor, ZIndex = 5, Options = Options.ExcludeSemantics
        }, "M0 0M14 16M0 0H14V9L7 16L0 9Z").Part("timeline.playhead");
        // Arrow keys move the playhead, and the chosen clip, through native sliders that draw only their focus ring.
        tree.Add(new(PlayheadInput, Kind.Slider, Area) { Height = RulerHeight, Value = (float)(Duration > 0 ? playhead / Duration : 0), Options = Options.Headless },
            "", UiStrings.Format("timeline.playhead", Text(playhead)));
        if (selected is { Locked: false } && !readOnly && TrackOf(selected) is { Locked: false } owner)
        {
            int t = Tracks.IndexOf(owner);
            tree.Add(new(ClipInput, Kind.Slider, Area)
            {
                Y = RulerHeight + t * TrackHeight, Height = TrackHeight, Value = (float)(Duration > selected.Length ? selected.Start / (Duration - selected.Length) : 0),
                Options = Options.Headless
            }, "", UiStrings.Format("timeline.clipStart", selected.Label.Length > 0 ? selected.Label : UiStrings.Get("timeline.clipLower"), Text(selected.Start)));
        }
    }

    private string ClipName(TimelineClip clip, TimelineTrack track, bool chosen)
    {
        string text = UiStrings.Format("timeline.clipOn", clip.Label.Length > 0 ? clip.Label : UiStrings.Get("timeline.clip"), track.Name, Text(clip.Start), Text(clip.End));
        return chosen ? UiStrings.Format("common.chosen", text) : text;
    }

    private void BuildRuler(WidgetTree tree, float height)
    {
        tree.Add(new(first + 14, Kind.Box, Area) { Height = RulerHeight, Background = RulerColor, Options = Options.ExcludeSemantics }).Part("timeline.ruler");
        double step = RulerStep, from = Math.Floor(offset / step) * step, to = offset + areaW / pps;
        var ticks = new PathData();
        var lines = new PathData();
        int label = 0;
        for (double t = from; t <= Math.Min(to, Duration) + 1e-9 && label < k_MaxTicks; t += step, ++label)
        {
            float x = TX(t);
            ticks.MoveTo(x, RulerHeight * .45f).LineTo(x, RulerHeight);
            // Half steps get a short tick.
            float half = TX(t + step / 2);
            ticks.MoveTo(half, RulerHeight * .72f).LineTo(half, RulerHeight);
            lines.MoveTo(x, RulerHeight).LineTo(x, height);
            tree.Add(new(first + 400 + (ulong)label, Kind.Text, Area)
            {
                X = x + 4, Width = 70, Height = RulerHeight * .6f, FontSize = FontSize * .78f, Foreground = MutedTextColor, Align = TextAlign.Left,
                Options = Options.ExcludeSemantics
            }, RulerText(t)).Part("timeline.rulerLabel");
        }
        tree.Add(new(first + 15, Kind.Path, Area) { BorderWidth = 1, BorderColor = MutedTextColor & 0xffffff90, Options = Options.ExcludeSemantics }, ticks.ToString());
        tree.Add(new(first + 20, Kind.Path, Area) { BorderWidth = 1, BorderColor = LineColor, Options = Options.ExcludeSemantics }, lines.ToString());
        // The end of the timeline: everything after it is shaded.
        float end = TX(Duration);
        if (end < areaW)
            tree.Add(new(first + 21, Kind.Box, Area) { X = end, Width = Math.Max(0, areaW - end), Height = height, Background = 0x00000040, Options = Options.ExcludeSemantics });
    }

    private void BuildToolbar(WidgetTree tree)
    {
        tree.Add(new(Toolbar, Kind.Row, first) { Height = 40, Gap = 6 }).Part("timeline.toolbar");
        IconButton(tree, PlayButton, playing ? KitIcons.Pause : KitIcons.Play, UiStrings.Get(playing ? "common.pause" : "common.play"), false, true);
        tree.Add(new(TimeText, Kind.Text, Toolbar) { Width = 170, Height = 40, Padding = 8, FontSize = FontSize * 1.05f, Foreground = TextColor, Align = TextAlign.Left },
            $"{Text(playhead)} / {Text(Duration)}").Part("timeline.time");
        tree.Add(new(first + 4, Kind.Spacer, Toolbar));
        IconButton(tree, SnapButton, KitIcons.Magnet, UiStrings.Get(Snapping ? "timeline.snapOn" : "timeline.snapOff"), false, false, Snapping);
        IconButton(tree, RippleButton, "M0 0M24 24M3 7H11V17H3ZM14 7H21V17H14ZM8 20.5H16M14 18.5L16 20.5L14 22.5", UiStrings.Get(Ripple ? "timeline.rippleOn" : "timeline.rippleOff"),
            readOnly, false, Ripple);
        IconButton(tree, DeleteButton, KitIcons.Trash, UiStrings.Get("timeline.deleteClip"), readOnly || !CanEdit(selected));
        IconButton(tree, ZoomOut, "M0 0M24 24M10.5 4A6.5 6.5 0 1 1 10.49 4ZM15.5 15.5L20.5 20.5M7.5 10.5H13.5", UiStrings.Get("common.zoomOut"), false);
        IconButton(tree, ZoomIn, "M0 0M24 24M10.5 4A6.5 6.5 0 1 1 10.49 4ZM15.5 15.5L20.5 20.5M10.5 7.5V13.5M7.5 10.5H13.5", UiStrings.Get("common.zoomIn"), false);
        IconButton(tree, FitButton, KitIcons.Fit, UiStrings.Get("timeline.fit"), false);
    }

    private void IconButton(WidgetTree tree, ulong id, string icon, string name, bool disabled, bool filled = false, bool on = false)
    {
        tree.Add(new(id, Kind.Button, Toolbar)
        {
            Width = 40, Height = 40, Padding = 0, Radius = 10, Background = on ? AccentColor : ButtonColor, BorderWidth = -1,
            Options = (disabled ? Options.Disabled : Options.None) | (on ? Options.Selected : Options.None)
        }, "", name).Part(on ? "button.icon button.icon.on timeline.tool timeline.tool.on" : "button.icon timeline.tool");
        uint ink = on ? ClipTextColor : TextColor;
        tree.Add(new(id + 32, Kind.Path, id)
        {
            Width = 18, Height = 18, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, Background = filled ? ink : 0, BorderWidth = filled ? 0 : 2,
            BorderColor = ink, Options = Options.ExcludeSemantics
        }, icon).Part("button.icon.glyph");
    }

    /// <summary>Runs the playhead while Playing, follows the area's width and keeps the playhead line in place; call every frame.</summary>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref lastFrame, seconds);
        if (!Ui.Exists(canvas, Area)) EndInput();
        if (canvas.TryGetBounds(Area, out var area) && area.Width > 0 && MathF.Abs(area.Width - areaW) > .5f)
        {
            areaW = area.Width;
            Changed?.Invoke();
        }
        if (!playing || !enabled) return;
        double next = playhead + dt * Speed;
        if (next >= Duration)
        {
            if (Loop) next %= Math.Max(1e-3, Duration);
            else { next = Duration; playing = false; PlayingChanged?.Invoke(false); Changed?.Invoke(); }
        }
        if (!SetPlayhead(next, true)) return;
        if (FollowPlayhead && (TX(playhead) > areaW - 40 || TX(playhead) < 0))
        {
            offset = Math.Clamp(playhead - 40 / pps, 0, Math.Max(0, Duration - areaW / pps));
            Changed?.Invoke();
            return;
        }
        // Moves just the playhead and the readout, without a rebuild.
        float px = TX(playhead);
        Ui.Place(canvas, Head, x: px - 1);
        Ui.Place(canvas, HeadMark, x: px - 7);
        if (Ui.Exists(canvas, TimeText)) canvas.SetText(TimeText, $"{Text(playhead)} / {Text(Duration)}");
    }

    private double lastFrame;

    private bool CanEdit(TimelineClip? clip) => clip is { Locked: false } && TrackOf(clip) is not { Locked: true };

    // Where a time snaps to: the ruler's steps, other clips' ends and the playhead, within 8 canvas units.
    private double Snap(double t, TimelineClip? moving)
    {
        if (!Snapping) return t;
        double reach = 8 / pps, best = t, distance = reach;
        void Try(double candidate)
        {
            double d = Math.Abs(candidate - t);
            if (d < distance) { distance = d; best = candidate; }
        }
        Try(playhead);
        Try(0);
        Try(Duration);
        foreach (var track in Tracks)
            foreach (var c in track.Clips)
                // Clips that a ripple trim pushes along are no fixed place to snap to.
                if (c != moving && !(Ripple && mode is 3 or 4 && followers.Exists(f => f.Clip == c))) { Try(c.Start); Try(c.End); }
        if (best != t) return best;
        double step = SnapStep > 0 ? SnapStep : RulerStep / 2;
        double grid = Math.Round(t / step) * step;
        return Math.Abs(grid - t) <= reach ? grid : t;
    }

    // Moves a clip's start so that either end snaps.
    private double SnapMove(double start, double length, TimelineClip clip)
    {
        double end = start + length, a = Snap(start, clip), b = Snap(end, clip);
        if (b == end) return a;
        return a != start && Math.Abs(a - start) <= Math.Abs(b - end) ? a : b - length;
    }

    /// <summary>Moves a clip, to another track too; kept within the timeline.</summary>
    public void MoveClip(TimelineClip clip, double start, TimelineTrack? track = null, bool commit = false)
    {
        ArgumentNullException.ThrowIfNull(clip);
        start = Math.Clamp(start, 0, Math.Max(0, Duration - clip.Length));
        var from = TrackOf(clip);
        var to = track is not null && !track.Locked ? track : from;
        if (!AllowOverlap && to is not null)
        {
            // Within the gap the clip lands in; another track only takes it where it fits.
            // On another track the clip may shift by at most half its length to fit, so it does not jump away.
            var gap = Gap(to, clip, start + clip.Length / 2);
            bool fits = gap is { } room && room.Hi - room.Lo >= clip.Length - 1e-9;
            double placed = fits ? Math.Clamp(start, gap!.Value.Lo, Math.Max(gap.Value.Lo, gap.Value.Hi - clip.Length)) : start;
            if (!fits || (to != from && Math.Abs(placed - start) > clip.Length / 2))
            {
                if (to == from || from is null) { Changed?.Invoke(); return; }
                to = from;
                placed = clip.Start;
            }
            start = placed;
        }
        clip.Start = start;
        if (to is not null && from is not null && from != to)
        {
            from.Clips.Remove(clip);
            to.Clips.Add(clip);
        }
        ClipChanged?.Invoke(clip);
        if (commit) ClipCommitted?.Invoke(clip);
        Changed?.Invoke();
    }

    // The free span on a track around time `at` that `clip` may use: between the neighbours' ends, ignoring the clip
    // itself; null when `at` falls inside another clip.
    private (double Lo, double Hi)? Gap(TimelineTrack track, TimelineClip clip, double at)
    {
        double lo = 0, hi = Duration;
        foreach (var other in track.Clips)
        {
            if (other == clip) continue;
            double middle = (other.Start + other.End) / 2;
            if (middle <= at) lo = Math.Max(lo, other.End);
            else hi = Math.Min(hi, other.Start);
        }
        return hi >= lo ? (lo, hi) : null;
    }

    // A locked clip divides a track into independent ripple regions.
    private double RippleStop(TimelineTrack track, TimelineClip clip)
    {
        double stop = double.PositiveInfinity;
        if (!AllowOverlap)
            foreach (var later in track.Clips)
                if (later.Locked && later.Start >= clip.End - 1e-9) stop = Math.Min(stop, later.Start);
        return stop;
    }

    private double rippleRoom;

    // Clips after the one being trimmed, with their starts when the trim began, for ripple editing.
    private readonly List<(TimelineClip Clip, double Start)> followers = [];

    private void TrimTo(TimelineClip clip, double start, double end)
    {
        double before = clip.Length;
        if (Ripple)
        {
            // Ripple trims keep the start and change the length; the clips after it follow.
            clip.Length = Math.Min(grabLength + rippleRoom, Math.Max(MinClipLength, end - start));
            double shift = clip.Length - grabLength;
            foreach (var (later, from) in followers) later.Start = Math.Max(0, from + shift);
        }
        else
        {
            clip.Start = start;
            clip.Length = end - start;
        }
        if (clip.Length != before || !Ripple) ClipChanged?.Invoke(clip);
        Changed?.Invoke();
    }

    private (int Track, TimelineClip? Clip, int Part) HitTest(float x, float y)
    {
        if (y < RulerHeight) return (-1, null, 1);
        int t = (int)((y - RulerHeight) / TrackHeight);
        if (t < 0 || t >= Tracks.Count) return (-1, null, 5);
        // The chosen clip wins where clips overlap, then the later one (drawn on top).
        TimelineClip? hit = null;
        foreach (var c in Tracks[t].Clips)
            if (x >= TX(c.Start) - 4 && x <= TX(c.End) + 4 && (hit != selected || hit is null)) hit = c;
        if (hit is null) return (t, null, 5);
        float left = TX(hit.Start), right = TX(hit.End), grip = Math.Min(10, (right - left) / 3);
        int part = x - left <= grip ? 3 : right - x <= grip ? 4 : 2;
        return (t, hit, part);
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + k_Range) return false;
        if (e.Type == EventType.Click)
        {
            if (e.Id == PlayButton) Playing = !playing;
            else if (e.Id == SnapButton) { Snapping = !Snapping; Changed?.Invoke(); }
            else if (e.Id == RippleButton && !readOnly) { Ripple = !Ripple; Changed?.Invoke(); }
            else if (e.Id == DeleteButton && !readOnly && selected is { } clip && CanEdit(clip)) RemoveClip(clip, Ripple);
            else if (e.Id == ZoomIn) ZoomAt(1.5, areaW / 2);
            else if (e.Id == ZoomOut) ZoomAt(1 / 1.5, areaW / 2);
            else if (e.Id == FitButton) Fit();
            else if (e.Id >= first + k_Clips && (e.Id - first - k_Clips) % 4 == 0)
            {
                uint key = (uint)((e.Id - first - k_Clips) / 4);
                foreach (var track in Tracks) foreach (var c in track.Clips) if (c.Key == key) Select(c);
            }
            return true;
        }
        if (e.Type == EventType.Change && e.Id == PlayheadInput)
        {
            // Arrow keys step by a tenth of the ruler's step at least.
            double next = e.Value * Duration, step = RulerStep / 2;
            if (Math.Abs(next - playhead) < step) next = playhead + Math.Sign(next - playhead) * step;
            SetPlayhead(Math.Round(next / step) * step, true);
            canvas.SetValue(PlayheadInput, (float)(playhead / Math.Max(1e-6, Duration)));
            Changed?.Invoke();
            return true;
        }
        if (e.Type == EventType.Change && e.Id == ClipInput && selected is { } moved && !readOnly && CanEdit(moved))
        {
            double room = Math.Max(1e-6, Duration - moved.Length), next = e.Value * room, step = SnapStep > 0 ? SnapStep : RulerStep / 2;
            if (Math.Abs(next - moved.Start) < step) next = moved.Start + Math.Sign(next - moved.Start) * step;
            MoveClip(moved, Math.Round(next / step) * step, commit: true);
            return true;
        }
        if (e.Id != Area || !canvas.TryGetBounds(Area, out var area)) return true;
        float x = e.X - area.X, y = e.Y - area.Y;
        switch (e.Type)
        {
            case EventType.PointerDown:
            {
                if (++fingers == 2) { mode = 0; pinchScale = pps; return true; }
                if (fingers > 2) return true;
                canvas.ClaimPointer(Area);
                taps.Down(x, y);
                grabX = x;
                var (t, clip, part) = HitTest(x, y);
                mode = part;
                if (part == 1) { if (SetPlayhead(XT(x), true)) Changed?.Invoke(); return true; }
                if (clip is null) return true;
                Select(clip);
                var owner = Tracks[t];
                if (readOnly || clip.Locked || owner.Locked) { mode = 5; return true; }
                grabStart = clip.Start;
                grabLength = clip.Length;
                grabTime = XT(x);
                followers.Clear();
                double stop = RippleStop(owner, clip);
                double lastEnd = clip.End;
                foreach (var later in owner.Clips)
                {
                    if (later == clip || later.Locked || later.Start < clip.End - 1e-9 || later.Start >= stop) continue;
                    followers.Add((later, later.Start));
                    lastEnd = Math.Max(lastEnd, later.End);
                }
                rippleRoom = Math.Max(0, stop - lastEnd);
                return true;
            }
            case EventType.PointerMove when fingers == 1:
            {
                bool went = taps.Move(x, y);
                if (mode == 1) { if (SetPlayhead(XT(x), true)) Changed?.Invoke(); return true; }
                if (!went) return true;
                if (mode == 5)
                {
                    offset = Math.Clamp(offset - (x - grabX) / pps, 0, Math.Max(0, Duration - areaW / pps));
                    grabX = x;
                    Changed?.Invoke();
                    return true;
                }
                if (selected is not { } clip) return true;
                if (!CanEdit(clip) || TrackOf(clip) is null || (Ripple && followers.Exists(item => item.Clip.Locked)))
                {
                    mode = 0;
                    return true;
                }
                double delta = XT(x) - grabTime;
                if (mode == 2)
                {
                    int lane = Math.Clamp((int)MathF.Floor((y - RulerHeight) / TrackHeight), 0, Tracks.Count - 1);
                    var target = Tracks[lane].Locked ? null : Tracks[lane];
                    MoveClip(clip, SnapMove(grabStart + delta, clip.Length, clip), target);
                }
                else if (mode == 3)
                {
                    double end = grabStart + grabLength, start = Math.Clamp(Snap(grabStart + delta, clip), 0, end - MinClipLength);
                    // Without overlaps the start stops at the previous clip's end.
                    if (!AllowOverlap && !Ripple && TrackOf(clip) is { } own && Gap(own, clip, end - MinClipLength / 2) is { } room) start = Math.Max(start, room.Lo);
                    if (Ripple) TrimTo(clip, grabStart, grabStart + grabLength - (start - grabStart));
                    else TrimTo(clip, start, end);
                }
                else if (mode == 4)
                {
                    double end = Math.Clamp(Snap(grabStart + grabLength + delta, clip), clip.Start + MinClipLength, Math.Max(Duration, clip.Start + MinClipLength));
                    // Without overlaps (and without ripple, which moves the later clips) the end stops at the next clip.
                    if (!AllowOverlap && !Ripple && TrackOf(clip) is { } own && Gap(own, clip, clip.Start + MinClipLength / 2) is { } room) end = Math.Min(end, room.Hi);
                    TrimTo(clip, clip.Start, end);
                }
                return true;
            }
            case EventType.Pinch:
                ZoomAt(pinchScale * Math.Max(.05f, e.Value) / pps, e.X - area.X);
                return true;
            case EventType.PointerUp:
            {
                fingers = Math.Max(0, fingers - 1);
                int was = mode;
                mode = 0;
                if (fingers > 0) return true;
                if (was is 2 or 3 or 4 && taps.Moved && selected is { } clip) ClipCommitted?.Invoke(clip);
                // A tap on empty lanes lets go of the chosen clip.
                else if (was == 5 && !taps.Moved && HitTest(x, y).Clip is null) Select(null);
                return true;
            }
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.IsDark ? 0x131a26ffu : 0xf7f9fcffu;
        LaneColor = p.IsDark ? 0xffffff06u : 0x00000008u;
        HeaderColor = p.Panel;
        RulerColor = p.Panel;
        LineColor = p.IsDark ? 0xffffff14u : 0x00000014u;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        ButtonColor = p.Surface;
        AccentColor = p.Accent;
        ClipTextColor = p.IsDark ? 0x0f141cffu : 0x0f141cffu;
        Changed?.Invoke();
    }
}

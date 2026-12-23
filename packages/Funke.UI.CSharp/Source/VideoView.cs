using System;

namespace Funke.UI.Widgets;

/// <summary>What a <see cref="VideoView"/> plays: <see cref="VideoPlayer"/> through <see cref="VideoView.Open"/>, or a
/// source of your own (a stream, a test double).</summary>
public interface IVideoSource
{
    /// <summary>The texture the picture is in (it updates in place); 0 while there is none.</summary>
    ulong Texture { get; }
    float AspectRatio { get; }
    float Length { get; }
    float Time { get; set; }
    float Volume { get; set; }
    bool Loop { get; set; }
    bool IsPlaying { get; }
    bool IsAtEnd { get; }
    bool HasFrame { get; }
    bool Play();
    void Pause();
}

/// <summary>A <see cref="VideoPlayer"/> as a video view's source.</summary>
public sealed class VideoPlayerSource(VideoPlayer player) : IVideoSource
{
    public VideoPlayer Player { get; } = player ?? throw new ArgumentNullException(nameof(player));
    public ulong Texture => Player.Texture?.UUID ?? 0;
    public float AspectRatio => Player.AspectRatio;
    public float Length => Player.Length;
    public float Time { get => Player.Time; set => Player.Time = value; }
    public float Volume { get => Player.Volume; set => Player.Volume = value; }
    public bool Loop { get => Player.Loop; set => Player.Loop = value; }
    public bool IsPlaying => Player.IsPlaying;
    public bool IsAtEnd => Player.IsAtEnd;
    public bool HasFrame => Player.HasFrame;
    public bool Play() => Player.Play();
    public void Pause() => Player.Pause();
}

/// <summary>
/// A video with player controls: a play button over the picture while paused, and a bar with play and pause, the
/// time, a seek bar and mute that hides itself while the video plays. Tapping the picture shows the bar, or plays and
/// pauses while it shows. A spinner shows until the first frame is there, and a replay button at the end. Open a file
/// with <see cref="Open"/> (MP4 with H.264/AAC; Windows and Android decode video) or attach any
/// <see cref="IVideoSource"/>. Build it with Build, pass every event to HandleEvent, call Update every frame and
/// rebuild when Changed fires; dispose it when done. It uses the widget keys from <c>firstId</c> up to
/// <c>firstId + 63</c>.
/// </summary>
public sealed class VideoView : IDisposable
{
    private readonly ulong first;
    private IVideoSource? source;
    private bool ownsPlayer;
    private double lastStep;
    private float idle, seekHold;
    private float downX, downY;
    private bool down;
    // A second, silent player of the same file that seeks to the time under the pointer for the preview above the bar.
    private IVideoSource? preview;
    private bool ownsPreview, previewShown;
    private float previewTime = -1, previewSought = -1, previewWait, previewLast = -1;
    private string previewLabel = "";
    private bool controlsShown = true, built, wasPlaying, wasReady, wasEnded, muted;
    private float volumeBeforeMute = 1;
    private string shownTime = "";

    public VideoView(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 64) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static v => ((VideoView)v).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the view's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The video plays and pauses but cannot be sought. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The video reached its end (not when looping).</summary>
    public event Action? Ended;

    /// <summary>The playing source, null before Open or when the file could not be opened.</summary>
    public IVideoSource? Source => source;
    /// <summary>Why nothing plays: set when Open failed, shown over the view.</summary>
    public string Error { get => cannotPlay ? UiStrings.Get("videoView.cannotPlay") : ""; private set => cannotPlay = value.Length > 0; }
    // The only error there is; kept as a flag so its text follows the language.
    private bool cannotPlay;
    public string Name { get => name ?? UiStrings.Get("videoView.name"); set => name = value; }
    private string? name;
    /// <summary>The view's size; zero fills the parent. With Height -1 the height follows the video's shape.</summary>
    public float Width { get; set; }
    public float Height { get; set; } = -1;
    public float Radius { get; set; } = 18;
    public ImageFit Fit { get; set; } = ImageFit.Contain;
    /// <summary>Seconds of playing without a touch before the controls hide; zero keeps them.</summary>
    public float HideAfter { get; set; } = 2.5f;
    public bool ShowControls { get; set; } = true;
    public float FontSize { get; set; } = 17;
    public uint Background { get; set; } = 0x000000ff;
    public uint TextColor { get; set; } = 0xffffffff;
    public uint AccentColor { get; set; } = 0x45c8aeff;

    public bool IsPlaying => source?.IsPlaying ?? false;
    public ulong Root => first;
    private ulong Picture => first + 1;
    private ulong Surface => first + 2;
    private ulong BigPlay => first + 3;
    private ulong Bar => first + 8;
    private ulong PlayButton => first + 9;
    private ulong TimeText => first + 11;
    private ulong Seek => first + 12;
    private ulong MuteButton => first + 13;
    private ulong Spinner => first + 20;
    private ulong Message => first + 21;
    private ulong FullButton => first + 14;
    private ulong Preview => first + 24;

    /// <summary>A Stack covering the screen that the video fills in fullscreen; zero hides the fullscreen button.</summary>
    public ulong FullscreenParent { get; set; }
    /// <summary>The video covers the screen (FullscreenParent); the button, Escape or setting this leaves it.</summary>
    public bool Fullscreen
    {
        get => fullscreen;
        set
        {
            value &= FullscreenParent != 0;
            if (fullscreen == value) return;
            fullscreen = value;
            idle = 0;
            FullscreenChanged?.Invoke(fullscreen);
            Changed?.Invoke();
        }
    }
    private bool fullscreen;
    public event Action<bool>? FullscreenChanged;
    private ulong PreviewImage => first + 25;
    private ulong PreviewTime => first + 26;

    /// <summary>A frame preview with its time above the seek bar while the pointer is over it or drags it.</summary>
    public bool ShowPreview { get; set; } = true;
    public float PreviewWidth { get; set; } = 176;

    /// <summary>Opens a video file; false (with <see cref="Error"/>) when it is missing or this platform has no decoder.</summary>
    public bool Open(string path, bool play = false, bool loop = false)
    {
        Close();
        VideoPlayer? player = null;
        try { player = VideoPlayer.Open(path); }
        catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or InvalidOperationException) { }
        if (player is null)
        {
            cannotPlay = true;
            Changed?.Invoke();
            return false;
        }
        VideoPlayer? scrub = null;
        if (ShowPreview)
        {
            try { scrub = VideoPlayer.Open(path); }
            catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or InvalidOperationException) { }
        }
        Attach(new VideoPlayerSource(player), play, loop, scrub is null ? null : new VideoPlayerSource(scrub));
        ownsPlayer = true;
        ownsPreview = scrub is not null;
        return true;
    }

    /// <summary>Plays <paramref name="video"/>; the view does not dispose it. <paramref name="scrub"/>, a second source of
    /// the same video, shows the frame under the pointer above the seek bar.</summary>
    public void Attach(IVideoSource video, bool play = false, bool loop = false, IVideoSource? scrub = null)
    {
        ArgumentNullException.ThrowIfNull(video);
        Release();
        source = video;
        preview = scrub;
        if (preview is not null) { preview.Volume = 0; preview.Pause(); }
        Error = "";
        source.Loop = loop;
        if (muted) MuteSource(source);
        if (play) source.Play();
        controlsShown = !play;
        idle = 0;
        Changed?.Invoke();
    }

    /// <summary>Stops and lets go of the video, closing it when Open opened it.</summary>
    public void Close()
    {
        bool showed = source is not null;
        Release();
        if (showed) Changed?.Invoke();
    }

    private void Release()
    {
        if (source is VideoPlayerSource owned && ownsPlayer) owned.Player.Dispose();
        else source?.Pause();
        if (preview is VideoPlayerSource scrub && ownsPreview) scrub.Player.Dispose();
        source = null;
        preview = null;
        ownsPlayer = ownsPreview = previewShown = false;
        wasPlaying = wasReady = wasEnded = down = false;
        previewSought = -1;
    }

    public void Dispose() => Release();

    public void Play()
    {
        if (source is null) return;
        source.Play();
        idle = 0;
        Changed?.Invoke();
    }

    public void Pause()
    {
        if (source is null) return;
        source.Pause();
        controlsShown = true;
        Changed?.Invoke();
    }

    public void TogglePlay()
    {
        if (source?.IsPlaying == true) Pause();
        else Play();
    }

    public bool Muted
    {
        get => muted;
        set
        {
            if (muted == value) return;
            muted = value;
            if (source is not null)
            {
                if (muted) MuteSource(source);
                else source.Volume = volumeBeforeMute;
            }
            Changed?.Invoke();
        }
    }

    private void MuteSource(IVideoSource video)
    {
        volumeBeforeMute = video.Volume > 0 ? video.Volume : 1;
        video.Volume = 0;
    }

    private static string Clock(float seconds)
    {
        if (!float.IsFinite(seconds) || seconds < 0) seconds = 0;
        int total = (int)seconds;
        return total >= 3600 ? $"{total / 3600}:{total / 60 % 60:00}:{total % 60:00}" : $"{total / 60}:{total % 60:00}";
    }

    private string TimeLabel() => source is null ? "0:00" : $"{Clock(source.Time)} / {Clock(source.Length)}";
    private float Progress() => source is { Length: > 0 } s ? Math.Clamp(s.Time / s.Length, 0, 1) : 0;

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
        built = true;
        float aspect = source?.AspectRatio is > 0 and var a ? a : 16f / 9f;
        bool full = fullscreen && FullscreenParent != 0;
        // In fullscreen the view moves over the whole screen and takes the input, like a modal.
        tree.Add(new(Root, Kind.Stack, full ? FullscreenParent : parent)
        {
            Width = full ? 0 : Width, Height = full ? 0 : Height < 0 ? 0 : Height, Aspect = !full && Height < 0 ? aspect : 0,
            Radius = full ? -1 : Radius, Background = Background, ZIndex = full ? 5000 : 0,
            Options = Options.ClipChildren | (full ? Options.Modal : 0)
        }, "", Name).Part("videoView");
        bool ready = source is { HasFrame: true } && source.Texture != 0;
        if (source is not null && source.Texture != 0)
            tree.Add(new(Picture, Kind.Image, Root) { Texture = source.Texture, Fit = Fit, Options = Options.ExcludeSemantics });
        // A touch surface over the picture (a button would tint the video on hover): a tap shows the controls, or plays
        // and pauses while they show.
        tree.Add(new(Surface, Kind.Stack, Root) { Options = Options.PointerEvents | Options.ExcludeSemantics });
        if (Error.Length > 0 || source is null)
        {
            tree.Add(new(Message, Kind.Text, Root)
            {
                Width = -1, Height = -1, AlignX = .5f, AlignY = .5f, Padding = 12, FontSize = FontSize, Foreground = TextColor & 0xffffffb0
            }, Error.Length > 0 ? Error : UiStrings.Get("videoView.none")).Part("videoView.message");
            return;
        }
        if (!ready)
            tree.Add(new(Spinner, Kind.Spinner, Root) { Width = 44, Height = 44, AlignX = .5f, AlignY = .5f, Accent = TextColor });
        bool ended = source.IsAtEnd;
        if (ready && (!IsPlaying || ended))
        {
            // The big round button in the middle: play while paused, replay at the end.
            tree.Add(new(BigPlay, Kind.Button, Root)
            {
                Width = 72, Height = 72, AlignX = .5f, AlignY = .5f, Radius = 36, Padding = 0, Background = 0x00000088, BorderWidth = 1.5f,
                BorderColor = 0xffffff40, BackdropBlur = 12, Options = Options.Animated
            }, "", UiStrings.Get(ended ? "videoView.replay" : "common.play")).Part("videoView.bigPlay");
            tree.Add(new(BigPlay + 1, Kind.Path, BigPlay)
            {
                Width = 30, Height = 30, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, Background = ended ? 0 : TextColor,
                BorderWidth = ended ? 3 : 0, BorderColor = TextColor, Options = Options.ExcludeSemantics
            }, ended ? "M0 0M30 30M24 15A9 9 0 1 1 21 8M21 2V8H15" : "M0 0M30 30M10 5.5L24.5 15L10 24.5Z").Part("videoView.bigPlayGlyph");
        }
        if (!ShowControls || !(controlsShown || !IsPlaying)) return;
        tree.Add(new(Bar, Kind.Row, Root)
        {
            Height = 52, AlignY = 1, Padding = 8, Gap = 8, Background = 0x00000001, BackgroundEnd = 0x000000b0, GradientAngle = 90,
            Options = Options.Animated
        }, "", UiStrings.Get("videoView.controls")).Part("videoView.controls");
        ToolButton(tree, PlayButton, IsPlaying ? "M0 0M20 20M5 3H8V17H5ZM12 3H15V17H12Z" : "M0 0M20 20M6 3L16 10L6 17Z", "",
            UiStrings.Get(IsPlaying ? "common.pause" : "common.play"));
        tree.Add(new(TimeText, Kind.Text, Bar)
        {
            Width = -1, FontSize = FontSize * .85f, Foreground = TextColor, Padding = 4, Options = Options.ExcludeSemantics
        }, shownTime = TimeLabel()).Part("videoView.time");
        tree.Add(new(Seek, Kind.Slider, Bar) { Height = 26, AlignY = .5f, Value = Progress(), Accent = AccentColor, Duration = 0 }, "", UiStrings.Get("videoView.position")).Part("videoView.seek");
        ToolButton(tree, MuteButton, "M0 0M20 20M2 7H6L11 3V17L6 13H2Z", muted ? "M0 0M20 20M14 7L19 13M19 7L14 13" : "M0 0M20 20M14 6Q17 10 14 14",
            UiStrings.Get(muted ? "videoView.unmute" : "videoView.mute"));
        if (FullscreenParent != 0)
            ToolButton(tree, FullButton, "", full ? "M0 0M20 20M8 3V8H3M17 8H12V3M12 17V12H17M3 12H8V17" : "M0 0M20 20M3 8V3H8M12 3H17V8M17 12V17H12M8 17H3V12",
                UiStrings.Get(full ? "videoView.exitFullscreen" : "videoView.fullscreen"));
        if (previewShown && ShowPreview)
        {
            float shape = source.AspectRatio > 0 ? source.AspectRatio : 16f / 9f;
            bool picture = preview is not null && preview.Texture != 0;
            float w = picture ? PreviewWidth : 64, h = picture ? PreviewWidth / shape : 0;
            tree.Add(new(Preview, Kind.Column, Root)
            {
                Width = w, Height = -1, AlignY = 1, Y = -60, Gap = 4, ZIndex = 4, Options = Options.ExcludeSemantics
            });
            if (picture)
                tree.Add(new(PreviewImage, Kind.Image, Preview)
                {
                    // An image's Background tints its texture, so none here (black would black out the frame).
                    Height = h, Texture = preview!.Texture, Fit = ImageFit.Cover, Radius = 8, BorderWidth = 2, BorderColor = 0xffffffdd
                });
            tree.Add(new(PreviewTime, Kind.Text, Preview)
            {
                Width = -1, Height = 24, AlignX = .5f, Padding = 6, Radius = 6, Background = 0x000000b0, FontSize = FontSize * .8f,
                Foreground = TextColor
            }, previewLabel = Clock(Math.Max(0, previewTime))).Part("videoView.previewTime");
        }
    }

    // A round bar button with a filled icon and an optional stroked one over it, both on a 20-unit grid.
    private void ToolButton(WidgetTree tree, ulong id, string filled, string stroked, string name)
    {
        tree.Add(new(id, Kind.Button, Bar) { Width = 36, Height = 36, AlignY = .5f, Padding = 0, Radius = 18, Background = 0x00000001, BorderWidth = -1 }, "", name)
            .Part("button.icon videoView.button");
        if (filled.Length > 0)
            tree.Add(new(id + 32, Kind.Path, id)
            {
                Width = 18, Height = 18, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, Background = TextColor, Options = Options.ExcludeSemantics
            }, filled).Part("button.icon.glyph");
        if (stroked.Length > 0)
            tree.Add(new(id + 33, Kind.Path, id)
            {
                Width = 18, Height = 18, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, BorderWidth = 2, BorderColor = TextColor,
                Options = Options.ExcludeSemantics
            }, stroked).Part("button.icon.glyph");
    }

    /// <summary>Moves the time and seek bar, hides idle controls and notices the first frame and the end; call every frame.</summary>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref lastStep, seconds);
        if (source is null || !built) return;
        bool playing = source.IsPlaying, ready = source.HasFrame && source.Texture != 0, ended = source.IsAtEnd;
        bool rebuild = playing != wasPlaying || ready != wasReady || ended != wasEnded;
        if (ended && !wasEnded) { controlsShown = true; Ended?.Invoke(); }
        (wasPlaying, wasReady, wasEnded) = (playing, ready, ended);
        if (playing && controlsShown && HideAfter > 0 && (idle += dt) >= HideAfter && seekHold <= 0)
        {
            controlsShown = false;
            rebuild = true;
        }
        if (seekHold > 0) seekHold -= dt;
        if (rebuild) { Changed?.Invoke(); return; }
        // Time and seek bar move without a rebuild.
        if (!(controlsShown || !playing) || !ShowControls) return;
        string label = TimeLabel();
        if (label != shownTime && Ui.Exists(canvas, TimeText)) { canvas.SetText(TimeText, label); shownTime = label; }
        if (seekHold <= 0 && Ui.Exists(canvas, Seek)) canvas.SetValue(Seek, Progress());
        UpdatePreview(canvas, dt);
    }

    // The preview follows the pointer over the seek bar (or the finger dragging it), seeking the silent player there.
    private void UpdatePreview(WidgetCanvas canvas, float dt)
    {
        if (!ShowPreview || source is null) return;
        float time = -1, x = 0;
        if (canvas.TryGetBounds(Seek, out var bar) && bar.Width > 0 && canvas.TryGetPointer(out float px, out float py)
            && px >= bar.X - 4 && px <= bar.X + bar.Width + 4 && py >= bar.Y - 14 && py <= bar.Y + bar.Height + 14)
        {
            float share = Math.Clamp((px - bar.X) / bar.Width, 0, 1);
            time = share * source.Length;
            x = px;
        }
        bool show = time >= 0;
        if (show != previewShown)
        {
            previewShown = show;
            previewTime = time;
            Changed?.Invoke();
            return;
        }
        if (!show) return;
        idle = 0;
        previewTime = time;
        // A seek decodes from the last keyframe, which can take a while; seeking again cancels it. So the preview seeks
        // about three times a second while the pointer moves, and once more as soon as it rests.
        bool resting = MathF.Abs(time - previewLast) < .05f;
        previewLast = time;
        previewWait -= dt;
        if (preview is not null && MathF.Abs(time - previewSought) > .2f && (previewWait <= 0 || (resting && previewWait < .25f)))
        {
            preview.Time = time;
            previewSought = time;
            previewWait = .3f;
        }
        string label = Clock(time);
        if (label != previewLabel && Ui.Exists(canvas, PreviewTime)) { canvas.SetText(PreviewTime, label); previewLabel = label; }
        if (canvas.TryGetBounds(Root, out var root) && canvas.TryGetBounds(Preview, out var box))
            Ui.Place(canvas, Preview, x: Math.Clamp(x - root.X - box.Width / 2, 6, Math.Max(6, root.Width - box.Width - 6)));
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 64) return false;
        // Also without a video, so a message shown in fullscreen can be left.
        if (e.Type == EventType.Cancel && e.Id == Root) { idle = 0; Fullscreen = false; return true; }
        if (source is null) return true;
        idle = 0;
        if (e.Type == EventType.Change && e.Id == Seek)
        {
            // Dragging the seek bar moves the video; the bar stays where the finger is meanwhile.
            source.Time = Math.Clamp(e.Value, 0, 1) * source.Length;
            seekHold = .4f;
            return true;
        }
        if (e.Id == Surface)
        {
            if (e.Type == EventType.PointerDown) { (down, downX, downY) = (true, e.X, e.Y); return true; }
            // A tap is a press released close to where it began.
            if (e.Type != EventType.PointerUp || !down) return true;
            down = false;
            if (MathF.Abs(e.X - downX) > 12 || MathF.Abs(e.Y - downY) > 12) return true;
            if (!controlsShown && source.IsPlaying && ShowControls) { controlsShown = true; Changed?.Invoke(); }
            else TogglePlay();
            return true;
        }
        if (e.Type != EventType.Click) return true;
        if (e.Id == BigPlay || e.Id == PlayButton)
        {
            if (source.IsAtEnd) source.Time = 0;
            TogglePlay();
        }
        else if (e.Id == MuteButton) Muted = !Muted;
        else if (e.Id == FullButton) Fullscreen = !Fullscreen;
        return true;
    }

    /// <summary>Takes the palette's accent color.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        AccentColor = p.Accent;
        Changed?.Invoke();
    }
}

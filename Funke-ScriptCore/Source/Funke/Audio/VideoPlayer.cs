using Funke.Interop;

namespace Funke;

/// <summary>
/// Plays a video file from disk (MP4 with H.264/AAC everywhere; other formats as far as the platform decoder goes:
/// Media Foundation on Windows, MediaCodec on Android, AVFoundation on iOS, the browser's video element on the Web, where videos must be MP4 or MOV) into a <see cref="Texture"/> that an <c>Image</c> or
/// <c>SpriteRenderer</c> shows. Audio-only files (M4A, MP3) play too, without a texture. Decoding runs on its own
/// thread and the sound is the clock, so the picture stays in sync. Not available on Linux and macOS yet (Open returns null).
/// Dispose it when you're done (typically in <c>OnDestroy</c>); leaving Play mode in the editor closes every player.
/// </summary>
public sealed class VideoPlayer : IDisposable
{
    private uint m_Handle;
    private bool m_Loop;
    private Texture? m_Texture;

    private VideoPlayer(uint handle, string path)
    {
        m_Handle = handle;
        FilePath = path;
        InternalCalls.VideoPlayer_GetInfo(handle, out int width, out int height, out float length, out int flags);
        Width = width;
        Height = height;
        Length = length;
        HasVideo = (flags & 1) != 0;
        HasAudio = (flags & 2) != 0;
    }

    /// <summary>
    /// Opens a file and shows its first frame once decoded (<see cref="HasFrame"/>); call <see cref="Play"/> to start.
    /// Returns null when the file is missing or the format has no decoder on this platform.
    /// </summary>
    public static VideoPlayer? Open(string path)
    {
        if (string.IsNullOrEmpty(path))
            return null;

        uint handle = InternalCalls.VideoPlayer_Open(path);
        return handle == 0 ? null : new VideoPlayer(handle, path);
    }

    /// <summary>
    /// Opens only the sound of a file (an MP4 listened to as an audio drama, or an M4A/MP3): no picture is decoded,
    /// which saves battery, and <see cref="Texture"/> is null. Returns null when the file has no playable audio.
    /// </summary>
    public static VideoPlayer? OpenAudio(string path)
    {
        if (string.IsNullOrEmpty(path))
            return null;

        uint handle = InternalCalls.VideoPlayer_OpenAudio(path);
        return handle == 0 ? null : new VideoPlayer(handle, path);
    }

    public string FilePath { get; }
    public bool IsValid => m_Handle != 0;

    /// <summary>Picture size in pixels; 0 for audio-only files.</summary>
    public int Width { get; }
    public int Height { get; }
    /// <summary>Width / Height, or 16:9 for audio-only files.</summary>
    public float AspectRatio => Height > 0 ? (float)Width / Height : 16f / 9f;
    /// <summary>Total length in seconds; 0 when the file doesn't report one.</summary>
    public float Length { get; }
    public bool HasVideo { get; }
    /// <summary>False when the file has no sound track or audio is off (muted test runs): the picture then runs on its own clock.</summary>
    public bool HasAudio { get; }

    /// <summary>The picture. It updates in place, so assign it once (e.g. <c>image.Texture = player.Texture</c>). Null for audio-only files.</summary>
    public Texture? Texture
    {
        get
        {
            if (m_Texture == null && m_Handle != 0)
            {
                ulong uuid = InternalCalls.VideoPlayer_GetTexture(m_Handle);
                if (uuid != 0)
                    m_Texture = new Texture(uuid);
            }
            return m_Texture;
        }
    }

    public bool IsPlaying => (State(out _) & 1) != 0;
    /// <summary>True once a non-looping player has reached the end.</summary>
    public bool IsAtEnd => (State(out _) & 2) != 0;
    /// <summary>True once the texture shows a decoded frame (after Open and after every seek).</summary>
    public bool HasFrame => (State(out _) & 4) != 0;

    /// <summary>Playback position in seconds. Setting it seeks (clamped to the length); the picture follows within a few frames.</summary>
    public float Time
    {
        get { State(out float time); return time; }
        set { if (m_Handle != 0) InternalCalls.VideoPlayer_Seek(m_Handle, value); }
    }

    /// <summary>Linear gain, 1 = unchanged. Multiplied with the master volume.</summary>
    public float Volume
    {
        get => m_Handle != 0 ? InternalCalls.VideoPlayer_GetVolume(m_Handle) : 0.0f;
        set { if (m_Handle != 0) InternalCalls.VideoPlayer_SetVolume(m_Handle, value); }
    }

    /// <summary>Starts over at the end instead of stopping.</summary>
    public bool Loop
    {
        get => m_Loop;
        set
        {
            m_Loop = value;
            if (m_Handle != 0) InternalCalls.VideoPlayer_SetLoop(m_Handle, value);
        }
    }

    /// <summary>Starts or resumes playback; restarts from the beginning when it had ended.</summary>
    public bool Play() => m_Handle != 0 && InternalCalls.VideoPlayer_Play(m_Handle);
    /// <summary>Stops playback but keeps the position and the current frame.</summary>
    public void Pause() { if (m_Handle != 0) InternalCalls.VideoPlayer_Pause(m_Handle); }
    /// <summary>Stops playback and rewinds to the start.</summary>
    public void Stop() { if (m_Handle != 0) InternalCalls.VideoPlayer_Stop(m_Handle); }

    /// <summary>Closes the file and frees the texture; images still showing it go blank.</summary>
    public void Dispose()
    {
        if (m_Handle == 0)
            return;
        InternalCalls.VideoPlayer_Close(m_Handle);
        m_Handle = 0;
        m_Texture = null;
    }

    private int State(out float time)
    {
        time = 0;
        return m_Handle != 0 ? InternalCalls.VideoPlayer_GetState(m_Handle, out time) : 0;
    }

    public override string ToString() => FilePath;
}

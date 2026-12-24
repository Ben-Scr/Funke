using Funke.Interop;

namespace Funke;

/// <summary>How a spatial sound fades with distance. Values must match the native AudioRolloff.</summary>
public enum AudioRolloff
{
    /// <summary>Volume minDistance / distance: the natural falloff, never quite silent.</summary>
    Logarithmic = 0,
    /// <summary>Volume falls in a straight line from 1 at minDistance to 0 at maxDistance.</summary>
    Linear = 1,
}

/// <summary>
/// A one-shot from <see cref="Audio.StartOneShot(float)"/> while it is queued or playing. Once it finished or was stopped,
/// every call does nothing and returns false, also after its voice was reused for another sound.
/// </summary>
public readonly struct AudioOneShot : IEquatable<AudioOneShot>
{
    private readonly ulong m_Id;

    internal AudioOneShot(ulong id) => m_Id = id;

    /// <summary>False for the default value and for a sound that was neither started nor queued.</summary>
    public bool IsValid => m_Id != 0;

    /// <summary>Queued or playing.</summary>
    public bool IsActive => m_Id != 0 && InternalCalls.Audio_IsOneShotActive(m_Id);

    /// <summary>Replaces the volume it was started with (0 or more; not multiplied with the old value).</summary>
    public bool SetVolume(float volume) => m_Id != 0 && InternalCalls.Audio_SetOneShotVolume(m_Id, volume);

    /// <summary>Moves it to another <see cref="AudioBus"/> while it plays or waits.</summary>
    public bool SetBus(AudioBus bus) => m_Id != 0 && InternalCalls.Audio_SetOneShotBus(m_Id, bus.Id);

    public bool Stop() => m_Id != 0 && InternalCalls.Audio_StopOneShot(m_Id);

    public bool Equals(AudioOneShot other) => m_Id == other.m_Id;
    public override bool Equals(object? obj) => obj is AudioOneShot other && Equals(other);
    public override int GetHashCode() => m_Id.GetHashCode();
    public static bool operator ==(AudioOneShot left, AudioOneShot right) => left.Equals(right);
    public static bool operator !=(AudioOneShot left, AudioOneShot right) => !left.Equals(right);
}

public sealed class Audio : IEquatable<Audio>
{
    public ulong UUID { get; }

    internal Audio(ulong assetId)
    {
        UUID = assetId;
    }

    public bool IsValid => UUID != 0 && InternalCalls.Audio_LoadAsset(UUID);

    public string Name
    {
        get
        {
            if (UUID == 0)
                return AssetDisplay.NoneLabel;

            string name = InternalCalls.Asset_GetDisplayName(UUID);
            return string.IsNullOrEmpty(name) ? "(Missing Asset)" : name;
        }
    }

    public string Path => UUID != 0 ? InternalCalls.Asset_GetPath(UUID) : "";

    /// <summary>
    /// Keeps audio playing when the app is minimized, unfocused or sent to the background (music players, podcasts).
    /// While on, the game also keeps updating there at a low rate without rendering, so scripts can start the next
    /// track. On Android a "playing" notification is shown; the APK needs the build profile option
    /// <c>backgroundAudio</c>, and Android 13+ only shows the notification after <c>POST_NOTIFICATIONS</c> is granted.
    /// Turn it on while something plays and off when the user pauses, so a paused app doesn't keep running.
    /// </summary>
    public static bool PlayInBackground
    {
        get => InternalCalls.Audio_GetPlayInBackground();
        set => InternalCalls.Audio_SetPlayInBackground(value);
    }

    /// <summary>
    /// Volume of everything the game plays, 0 to 1 (clamped); a settings menu's master slider sets it.
    /// Automated runs (<see cref="Application.IsAutomatedRun"/>) stay silent whatever this is set to.
    /// </summary>
    public static float MasterVolume
    {
        get => InternalCalls.Audio_GetMasterVolume();
        set => InternalCalls.Audio_SetMasterVolume(value);
    }

    public void PlayOneShot(float volume = 1.0f)
    {
        if (UUID == 0)
            return;

        InternalCalls.Audio_PlayOneShotAsset(UUID, volume);
    }

    /// <summary>
    /// Plays the clip once like <see cref="PlayOneShot"/> and returns it, so its volume can follow a mixer group or
    /// it can be stopped early. The handle is invalid when the sound was neither started nor queued.
    /// </summary>
    public AudioOneShot StartOneShot(float volume = 1.0f)
        => UUID == 0 ? default : new AudioOneShot(InternalCalls.Audio_PlayOneShotAsset(UUID, volume));

    /// <summary>Plays the clip once into <paramref name="bus"/>, from its first sample on.</summary>
    public AudioOneShot StartOneShot(float volume, AudioBus bus)
        => UUID == 0 ? default : new AudioOneShot(InternalCalls.Audio_PlayOneShotOnBus(UUID, volume, bus.Id));

    /// <summary>
    /// Plays the clip once from a world position: quieter with distance from the listener (the main camera) and
    /// panned to its side. Silent beyond <paramref name="maxDistance"/> with <see cref="AudioRolloff.Linear"/>
    /// (then not started at all); with <see cref="AudioRolloff.Logarithmic"/> the volume is
    /// <c>minDistance / distance</c>, held from <paramref name="maxDistance"/> on. <paramref name="panning"/>
    /// 0 = no left/right panning, 1 = a sound to the side is silent on the other ear; <paramref name="dopplerLevel"/>
    /// shifts the pitch with the listener's motion (0 = off).
    /// </summary>
    public void PlayOneShotAt(Vector3 position, float volume = 1.0f, float minDistance = 1.0f, float maxDistance = 50.0f,
        AudioRolloff rolloff = AudioRolloff.Logarithmic, float panning = 0.8f, float dopplerLevel = 0.0f)
        => PlayOneShotAt(position, false, volume, minDistance, maxDistance, rolloff, panning, dopplerLevel);

    /// <summary>HRTF uses headphone binaural filtering instead of Panning; stereo clips become a mono point source.</summary>
    public void PlayOneShotAt(Vector3 position, bool hrtf, float volume = 1.0f, float minDistance = 1.0f, float maxDistance = 50.0f,
        AudioRolloff rolloff = AudioRolloff.Logarithmic, float panning = 0.8f, float dopplerLevel = 0.0f)
    {
        if (UUID == 0)
            return;

        StartOneShotAt(position, hrtf, volume, minDistance, maxDistance, rolloff, panning, dopplerLevel);
    }

    /// <summary>
    /// <see cref="PlayOneShotAt(Vector3, bool, float, float, float, AudioRolloff, float, float)"/> that returns the
    /// sound for later volume changes or an early stop; invalid when it would be silent at that position.
    /// </summary>
    public AudioOneShot StartOneShotAt(Vector3 position, bool hrtf = false, float volume = 1.0f, float minDistance = 1.0f,
        float maxDistance = 50.0f, AudioRolloff rolloff = AudioRolloff.Logarithmic, float panning = 0.8f, float dopplerLevel = 0.0f,
        AudioBus bus = default)
    {
        if (UUID == 0)
            return default;

        System.Span<float> values = stackalloc float[] {
            position.X, position.Y, position.Z, volume, minDistance, maxDistance, (float)rolloff, panning, dopplerLevel, hrtf ? 1f : 0f, bus.Id };
        return new AudioOneShot(InternalCalls.Audio_PlayOneShotAt(UUID, bus.Id == 0 ? values[..10] : values));
    }

    /// <summary>Plays <paramref name="clip"/> once from a world position; does nothing when it is null.</summary>
    public static void PlayOneShotAt(Audio? clip, Vector3 position, float volume = 1.0f, float maxDistance = 50.0f)
        => clip?.PlayOneShotAt(position, volume, maxDistance: maxDistance);

    public static void PlayOneShotAt(Audio? clip, Vector3 position, bool hrtf, float volume = 1.0f, float maxDistance = 50.0f)
        => clip?.PlayOneShotAt(position, hrtf, volume, maxDistance: maxDistance);

    // Public so packages built in separate assemblies (Pkg.<Name>.dll)
    // can construct managed Audio wrappers from a stored asset GUID
    // without re-implementing the AssetRegistry lookup.
    public static Audio? FromAssetUUID(ulong assetId)
        => AssetManager.LoadByGUID<Audio>(assetId);

    public bool Equals(Audio? other) => other is not null && UUID == other.UUID;
    public override bool Equals(object? obj) => obj is Audio other && Equals(other);
    public override int GetHashCode() => UUID.GetHashCode();
    public override string ToString() => Name;
}

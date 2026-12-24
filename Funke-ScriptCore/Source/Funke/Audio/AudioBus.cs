using Funke.Interop;

namespace Funke;

/// <summary>
/// A mixing bus of the native audio engine: sounds play into a bus, a bus plays into its parent, and each applies its
/// volume and low-pass to everything it carries. The default value is the output itself. Changes glide over about 10 ms,
/// so they don't click. Buses live until they are destroyed or Play mode ends; at most 64 exist at once.
/// The package Funke.AudioMixer builds its groups on them, with names, fades and saved volumes.
/// </summary>
public readonly struct AudioBus : IEquatable<AudioBus>
{
    internal readonly uint Id;

    internal AudioBus(uint id) => Id = id;

    /// <summary>Where every sound plays unless it has a bus.</summary>
    public static AudioBus Output => default;

    /// <summary>
    /// <paramref name="lowPassHz"/> muffles everything above that frequency (12 dB per octave, 0 = off). Returns
    /// <see cref="Output"/> when audio is off or no bus is left.
    /// </summary>
    public static AudioBus Create(AudioBus parent = default, float volume = 1f, float lowPassHz = 0f)
        => new(InternalCalls.AudioBus_Create(parent.Id, volume, lowPassHz));

    /// <summary>False for <see cref="Output"/> and for a destroyed bus; sounds sent to a destroyed bus play to the output.</summary>
    public bool IsValid => Id != 0 && InternalCalls.AudioBus_IsValid(Id);

    /// <summary>Sets parent, volume (0 to 4) and low-pass. False when the bus is gone or the parent is below it.</summary>
    public bool Configure(AudioBus parent, float volume, float lowPassHz = 0f)
        => Id != 0 && InternalCalls.AudioBus_Configure(Id, parent.Id, volume, lowPassHz);

    /// <summary>Its child buses and playing sounds move to its parent.</summary>
    public bool Destroy() => Id != 0 && InternalCalls.AudioBus_Destroy(Id);

    public bool Equals(AudioBus other) => Id == other.Id;
    public override bool Equals(object? obj) => obj is AudioBus other && Equals(other);
    public override int GetHashCode() => (int)Id;
    public static bool operator ==(AudioBus left, AudioBus right) => left.Equals(right);
    public static bool operator !=(AudioBus left, AudioBus right) => !left.Equals(right);
}

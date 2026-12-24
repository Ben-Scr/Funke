---
name: funke-package-audiomixer
description: "Use the Funke.AudioMixer package from C#: volume groups such as Master, Music and SFX, routing AudioSource and AudioStream through a group, group volume, mute, fades, snapshots, saved volumes in PlayerPrefs and binding sliders and toggles of a settings screen. Use when a game needs music and sound volume settings, ducking or pause fades, and when a volume change is ignored or overwritten."
---

# Funke.AudioMixer

## Install and state

- Published 1.1.1; source 1.3.0. Low-pass, `GetBus` and layouts need the source version and an engine with `AudioBus`; the rest is the same in both.
- C# only, namespace `Funke.AudioMixer`. No module needed. See `funke-packages-guide` for installing and checking.
- The static class is `AudioMixer`, inside the namespace of the same name. After `using Funke.AudioMixer;` write `AudioMixer.SetVolume(...)`.

## Model

Groups form a tree. Built in: `Master`, with children `Music` and `SFX`. The loudness of a sound is its own level times the effective volume of its group, which is the group volume times every parent volume, and 0 while the group or any parent is muted. Since 1.3.0 every group is a bus of the native audio engine (`AudioBus`) and can carry a low-pass; earlier versions wrote `AudioSource.Volume`.

Group names are strings. Use the constants `AudioMixer.Master`, `AudioMixer.Music`, `AudioMixer.Sfx` (value `"SFX"`). An unknown name throws `ArgumentException`.

## API

| Member | Meaning |
|---|---|
| `AddGroup(string name, string parent = Master, float volume = 1f)` | adds a group; its saved volume is restored. An existing group is moved |
| `Groups` | `IEnumerable<string>` of group names |
| `GetVolume(group)`, `SetVolume(group, volume)` | linear 0 to 1, clamped |
| `GetVolumeDecibels(group)`, `SetVolumeDecibels(group, decibels)` | -80 dB and below is silence |
| `GetEffectiveVolume(group)` | with parents and mutes applied |
| `IsMuted(group)`, `SetMuted(group, muted)` | mute keeps the volume value |
| `GetLowPass(group)`, `SetLowPass(group, hertz)` | muffles the group and its children above that frequency, 0 = off; not saved with the volumes |
| `GetBus(group)` | the native `AudioBus`, for sounds you start yourself |
| `SaveLayout()`, `LoadLayout(json)` | groups, parents, volumes, mutes and low-pass as versioned JSON; damaged or newer text throws `FormatException` |
| `FadeVolume(group, target, seconds)` | unscaled time, runs while the game is paused, not saved |
| `DefineSnapshot(name, params (string Group, float Volume)[] volumes)` | named set of group volumes |
| `TransitionTo(snapshot, seconds = 0.5f)` | fades to a snapshot |
| `Attach(AudioSource source, string group)` | the source's current `Volume` becomes its own level |
| `Attach(AudioStream stream, string group, float volume = 1f)` | routes a streamed file |
| `Detach(AudioSource)`, `Detach(AudioStream)` | stops following the group |
| `SetSourceVolume(AudioSource source, float volume)` | own level of an attached source |
| `PlayOneShot(Audio? clip, string group = Sfx, float volume = 1f)` | one-shot at the group's current level |
| `BindSlider(Slider slider, string group)` | returns an `Action` that unbinds |
| `BindMuteToggle(Toggle toggle, string group)` | toggle on means audible; returns an `Action` that unbinds |
| `AutoSave` | default true: every `SetVolume` and `SetMuted` writes `PlayerPrefs` |
| `SaveVolumes()`, `LoadVolumes()`, `ResetVolumes()` | explicit save, reload, back to full volume and unmuted |
| `event Action? Changed` | raised after any change |
| `Graph` | the `AudioMixerGraph` behind the facade, for tools and tests |

## Examples

```csharp
using Funke;
using Funke.AudioMixer;

public class MusicPlayer : EntityScript
{
    public Audio? ClickSound;
    private AudioSource? m_Source;

    public override void OnStart()
    {
        AudioMixer.DefineSnapshot("Paused", (AudioMixer.Music, 0.3f), (AudioMixer.Sfx, 0f));
        AudioMixer.DefineSnapshot("Playing", (AudioMixer.Music, 1f), (AudioMixer.Sfx, 1f));

        m_Source = GetComponent<AudioSource>();
        if (m_Source == null) return;
        AudioMixer.Attach(m_Source, AudioMixer.Music);   // follows the Music group from now on
        m_Source.Play();
    }

    public void SetPaused(bool paused) => AudioMixer.TransitionTo(paused ? "Paused" : "Playing", 0.4f);

    public void Click() => AudioMixer.PlayOneShot(ClickSound, AudioMixer.Sfx);

    public override void OnDestroy()
    {
        if (m_Source != null) AudioMixer.Detach(m_Source);
    }
}
```

A settings screen:

```csharp
using System;
using Funke;
using Funke.AudioMixer;
using Funke.UI;

public class AudioSettings : EntityScript
{
    public Entity MusicSlider = Entity.Invalid;
    public Entity SfxSlider = Entity.Invalid;
    public Entity MuteToggle = Entity.Invalid;

    private Action? m_UnbindMusic, m_UnbindSfx, m_UnbindMute;

    public override void OnStart()
    {
        if (MusicSlider.GetComponent<Slider>() is { } music) m_UnbindMusic = AudioMixer.BindSlider(music, AudioMixer.Music);
        if (SfxSlider.GetComponent<Slider>() is { } sfx) m_UnbindSfx = AudioMixer.BindSlider(sfx, AudioMixer.Sfx);
        if (MuteToggle.GetComponent<Toggle>() is { } mute) m_UnbindMute = AudioMixer.BindMuteToggle(mute, AudioMixer.Master);
    }

    public override void OnDestroy()
    {
        m_UnbindMusic?.Invoke();
        m_UnbindSfx?.Invoke();
        m_UnbindMute?.Invoke();
    }
}
```

## Rules

- Attach every `AudioSource` that should obey the settings. A source that was never attached plays at its own `Volume` and ignores all groups.
- After `Attach`, `AudioSource.Volume` stays the source's own level and may be written directly (published 1.1.1 overwrites it: use `AudioMixer.SetSourceVolume` there, which works in both).
- A one-shot follows its group while it plays (1.2.0 and later; 1.1.1 reads the level once). Nothing starts while the level is 0.
- `BindSlider` sets the slider's `MinValue` to 0 and `MaxValue` to 1 itself. A bound slider also moves during fades and snapshot transitions.
- Call the unbind action in `OnDestroy`. Calling it twice is safe.
- Saved values load on first use of the class. `AddGroup` for own groups must run before their saved volume matters, typically in the first scene's `OnStart` or a `GlobalSystem`.
- Fades and snapshot transitions are not saved. A saved volume is what `SetVolume` last wrote, so do not implement pause ducking with `SetVolume`; use `FadeVolume` or `TransitionTo`. Note that a fade changes the group volume itself, so after ducking with a snapshot, transition back with a second snapshot.
- Change volumes through `AudioMixer`, not through `AudioMixer.Graph`: edits on the graph neither update sources nor raise `Changed`.
- A destroyed source or disposed stream is dropped from the mixer on the next change. `Detach` is still the clean way.
- A group cannot be its own ancestor; `AddGroup` throws `ArgumentException` for that and for an unknown parent.
- Main thread only.

## Limits

- One effect: a low-pass per group. No reverb, compression, equalizer or sidechain.
- No per-group pitch or pan.
- No automatic routing by component, tag or scene data. Routing is one `Attach` call per source in code; nothing is stored on the `AudioSource` in the scene.
- No removal or renaming of groups.
- Snapshots hold volumes only, not mutes or filters.
- No spatial settings. 3D sound is set on the `AudioSource` itself, see `funke-script-visuals`.
- The editor window type `AudioMixerWindow` is for the editor only.

Source: Funke-PackageRegistry repository, `packages/Funke.AudioMixer/` (`README.md`, `Source/AudioMixer.cs`, `Source/AudioMixerGraph.cs`).

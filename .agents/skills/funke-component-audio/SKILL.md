---
name: funke-component-audio
description: "The Funke AudioSource component and sound playback: clip assets, volume, pitch, loop, play on awake, 3D (spatial) settings such as min and max distance, rolloff, panning, Doppler and HRTF, music versus sound effects, PlayOneShot versus a source, mixer groups, audio formats and muted test runs. Use when adding sound or music to a Funke game, building a sound-emitting prefab, or when a sound is silent, too quiet, not positional or plays at the wrong time."
---

# AudioSource and sound

## Which tool for which sound

| Sound | Use | Why |
|---|---|---|
| Background music, ambience bed | `AudioSource` with `loop` and `playOnAwake` on a `Music` entity, non-spatial | Starts with the scene, can be paused, faded and routed to the Music group |
| A sound that belongs to an object: engine hum, torch crackle, machine loop, waterfall | `AudioSource` on that object (or a child named after the sound), `spatial: true` | It follows the object; the prefab carries it into every instance |
| Short effects: shot, hit, coin, footstep, UI click | `Audio` field + `clip.PlayOneShot()` or `clip.PlayOneShotAt(position)` | Fire and forget; overlapping copies are fine |
| A one-shot you must stop or fade early | `clip.StartOneShot()` → `AudioOneShot` (`SetVolume`, `Stop`, `IsActive`) | Handle to that one voice |
| A file outside the project (music player, user files) | `AudioStream.Open(path)`, dispose in `OnDestroy` | Streams from disk |
| Music and SFX volume sliders, ducking, pause fades | package `Funke.AudioMixer` (skill `funke-package-audiomixer`) | Groups multiply the source volumes; no duplicate code here |

There is no `AudioListener` component. The listener is the main `Camera3D` of the loaded scenes, or the main `Camera2D` when there is no 3D camera. A 2D game that also has a `Camera3D` hears from the 3D camera.

## Composition

- The sound is a component on the entity that makes it, configured in the Inspector. A hum on the car goes on the car prefab (or its `EngineSound` child), not on a global sound manager that tracks the car's position every frame.
- A reusable emitter (campfire, speaker, alarm) is a prefab with its `AudioSource` set up once. Instances change only what differs through prefab overrides (`"Overrides": { "AudioSource.volume": 0.3 }`).
- Clips are shared assets: many prefabs point at the same `.wav`/`.ogg` GUID. Never copy a clip per instance.
- Sound effects played from scripts come from `public Audio? Hit;` fields assigned in the Inspector (or in a Data Asset when a list of sounds is tuning data), never from a hard-coded path.
- Volumes, pitch and distances are Inspector values or Data Asset values, not constants in code.
- One `AudioSource` plays one clip at a time. Two looping sounds on one object = two child entities, each with its own source.

## AudioSource settings

Scene key `AudioSource`. Defaults are the values when the key is omitted.

| Inspector | Key | Default | Meaning |
|---|---|---|---|
| Play On Awake | `playOnAwake` | `false` | Starts when the scene starts playing and when a prefab with it is instantiated. Disabled entities do not start; disabling an entity stops its source, enabling it again starts it (with Play On Awake). |
| Volume | `volume` | `1` | Linear gain; the Inspector clamps 0..1. Multiplied by `Audio.MasterVolume`. |
| Pitch | `pitch` | `1` | Playback rate; the Inspector clamps 0.1..3. |
| Loop | `loop` | `false` | |
| Clip | `clipAsset` | none | Audio asset GUID as a decimal **string**. A legacy `clip` path is read only when `clipAsset` is missing or does not load. |
| Spatial | `spatial` | `false` | Plays from the entity's world position: quieter with distance from the listener and panned to its side. Off = plain 2D sound the camera never affects. |
| HRTF (Headphones) | `hrtf` | `false` | Binaural headphone filtering (front/back, elevation). Replaces Panning; stereo clips are mixed to mono. Needs `spatial`. |
| Min Distance | `minDistance` | `1` | Full volume up to this distance (world units). |
| Max Distance | `maxDistance` | `50` | Linear rolloff is silent from here; logarithmic stops getting quieter here. |
| Rolloff | `rolloff` | `0` | `0` Logarithmic: volume `minDistance / distance`, never quite silent. `1` Linear: 1 at Min Distance to 0 at Max Distance. |
| Panning | `panning` | `0.8` | 0 = no left/right panning, 1 = a sound fully to one side is silent in the other ear. Ignored with HRTF. |
| Doppler Level | `dopplerLevel` | `0` | Pitch shift from source and listener velocity; 0 = off, 1 = physical. |

The engine writes the spatial keys only when they differ from these defaults, so prefab instances do not show them as overridden.

Choosing distances: Min Distance is the radius of "right next to it"; Max Distance is where it should be gone. For gameplay sounds that must stop at a clear range (an enemy you should not hear across the map), use Linear. For natural ambience, Logarithmic with a Max Distance that caps how faint it gets.

## Files

```json
{ "uuid": "300", "name": "Campfire",
  "Transform3D": { "posX": 4, "posY": 0, "posZ": -2 },
  "AudioSource": { "clipAsset": "10179538252388993279", "volume": 0.6, "loop": true, "playOnAwake": true,
                   "spatial": true, "minDistance": 1, "maxDistance": 12, "rolloff": 1 } }
```

Music in its own entity:

```json
{ "uuid": "310", "name": "Music",
  "AudioSource": { "clipAsset": "<music GUID>", "volume": 0.5, "loop": true, "playOnAwake": true } }
```

- Formats: `.wav`, `.ogg` (Vorbis), `.mp3`, `.flac`. An Opus file fails to load with an error that says to convert it. Prefer mono files for spatial sounds and stereo for music.
- An audio file gets a `.meta` with `"kind": "Audio"` and a GUID: `funke assets guid Assets/Audio/Hit.wav` prints it and writes the `.meta` if missing. With the editor open, write the `.meta` before the file appears, or let the editor make it and read the GUID back.
- Game builds ship the clips that scenes, prefabs and script fields reference by GUID.

## C# API

```csharp
using Funke;

public class Turret : EntityScript
{
    public Audio? FireSound;              // assigned in the Inspector
    public float FireVolume = 0.8f;
    private AudioSource? m_Hum;           // the looping source on this prefab

    public override void OnStart() => m_Hum = GetComponent<AudioSource>();

    public void Fire()
    {
        if (Transform3D != null) FireSound?.PlayOneShotAt(Transform3D.WorldPosition, FireVolume);
    }

    public void PowerDown() => m_Hum?.Stop();
}
```

- `AudioSource`: `Audio` (the clip), `Volume`, `Pitch`, `Loop`, `Play()`, `Pause()`, `Resume()`, `Stop()`, `IsPlaying`, `IsPaused`, `Spatial`, `MinDistance`, `MaxDistance`, `Rolloff` (`AudioRolloff.Logarithmic` / `Linear`), `Panning`, `DopplerLevel`, `Hrtf`.
- Not on `AudioSource`: there is no `PlayOneShot` and no `PlayOnAwake` property in C#. Play on awake is an Inspector/scene setting; one-shots go through the `Audio` clip.
- `Audio`: `PlayOneShot(volume)`, `StartOneShot(volume)`, `PlayOneShotAt(position, volume, minDistance, maxDistance, rolloff, panning, dopplerLevel)` (an overload takes `hrtf`), `StartOneShotAt(...)`, static `Audio.PlayOneShotAt(clip, position, ...)` (null-safe), `Audio.MasterVolume`, `Audio.PlayInBackground`, `Audio.FromAssetUUID(guid)`.
- `PlayOneShotAt` with Linear rolloff beyond `maxDistance` is not started at all.
- Check names with `funke api show AudioSource` and `funke api show Audio`. More playback patterns: `funke-script-visuals`.

## Mixer groups

`AudioMixer.Attach(source, AudioMixer.Music)` makes a source follow the Music group; `AudioMixer.PlayOneShot(clip, AudioMixer.Sfx)` plays a one-shot at the SFX level. Change the level of an attached source with `AudioMixer.SetSourceVolume` (published 1.1.1 overwrites `source.Volume`). Without the package, `AudioBus.Create(parent, volume, lowPassHz)` with `source.Bus`, `stream.Bus` and `clip.StartOneShot(volume, bus)` gives you raw mixing buses. Everything else: `funke-package-audiomixer`.

## Testing

- Automated runs are silent: `Run.ps1`, `funke run` with `--screenshot-at`/`--input-script`/`--quit-at`, and `funke test` start muted (log: `Sound muted: automated run (--sound keeps it on)`). Sounds still play internally. `--mute` mutes a normal run, `--sound` keeps sound on in an automated run. Scripts can check `Application.IsAutomatedRun`.
- To check spatial sound in a muted run, run the console command `audio.spatial` (input script step `{ "at": "1s", "command": "audio.spatial" }`, or `funke editor exec "audio.spatial"`). It logs the listener and every playing spatial sound with distance, gain, pan and left/right gains:
  `Hum.wav at (5.00, 2.00, 0.00): distance 5.39, gain 0.601, pan +0.74, left 0.155, right 0.601, volume 0.50`.
  `audio.spatial x y z [min] [max] [log|linear] [panning]` shows how a sound at that point would be heard, without playing one.
- Non-spatial sounds do not appear in `audio.spatial`; check `IsPlaying` from a `[DevCommand]` or a log line instead.

## Common mistakes

| Symptom | Cause |
|---|---|
| Silent, no error | `playOnAwake` is false and nothing calls `Play()`; or `clipAsset` written as a number (precision loss) or a GUID that is not in a `.meta`; or the entity starts disabled. |
| Silent in your test run only | Automated runs are muted by design; use `audio.spatial` or `--sound`. |
| Positional sound is everywhere at the same volume | `spatial` is off, or the source sits on the camera entity. |
| Positional sound cannot be heard at all | Linear rolloff and the listener is beyond `maxDistance`; or the listener is a `Camera3D` far away in a mostly 2D scene. |
| Music restarts or doubles on scene load | A music source in every level scene. Keep music in one place, for example an additively loaded scene that stays loaded (`funke-script-scenes`), or give each scene its own track on purpose. |
| A sound stops when its object is hidden | Disabling an entity stops its `AudioSource`. Hide the renderer instead, or play the sound with `PlayOneShotAt`. |
| Volume slider has no effect on a source | The source is attached to the mixer and the script writes `source.Volume` (overwritten), or it is not attached at all. |
| Every enemy prefab has its own copy of `growl.wav` | Clips are shared assets; point all prefabs at one GUID. |
| A manager script plays every object's loop and moves it per frame | Put an `AudioSource` with `spatial` on the object; the engine follows its transform. |
| Footstep sounds called from `OnUpdate` timers | Use animation events on the walk clip (`funke-component-animation`). |

Exact keys and types: `funke schema scene` (entity property `AudioSource`). Background: `Github-Docs/Documentation/Engine-Core/Spatial-Audio.md`. Craft (mixing, adaptive music): `game-audio`.

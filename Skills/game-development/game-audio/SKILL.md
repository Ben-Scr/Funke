---
name: game-audio
description: "Create and integrate game audio: sound effects, music and adaptive music, voice, mixing, spatial audio and audio polish. Use when adding sound to a game, when audio is repetitive, clipping, too loud, missing or stuck, or when designing music states or positional sound."
---

# Game audio

Do not claim to have listened when no audio output or analysis was available. Say what was checked and how.

## Plan and integrate

1. Inventory actions, environments, UI and feedback cues. Define the audio style and a priority order.
2. Use licensed or original audio and record where each file comes from (`game-release` → Asset rights). Choose format, sample rate, loop points and what streams from disk.
3. Tie each sound to the game event that confirms it happened.
4. Set up mixer groups, volume controls, attenuation, voice limits and priority. Important cues survive a busy fight. No clipping and no loop cut off abruptly.
5. Test headphones and speakers, silence, repeated actions, scene transitions and, on phones, interruption by the system.

## Assets

- Per sound: identity, sample rate, loop points, loudness target, spatial settings.
- Listen to each loop at its seam, to many effects at once, and to the mix during play.
- Check that every shipped format decodes on every target.

## Layering and mix

1. Split important sounds into attack, body, tail and an environment layer where it helps.
2. Vary pitch and sample choice inside set limits. Cap how many instances of one sound play at once and steal voices by priority.
3. Tune attenuation, occlusion and group levels so stacked effects do not clip.
4. Separate volume controls for master, music and effects, and a visual cue for every sound that matters to play. Loops stop or fade on pause and when their owner is destroyed.

## Music

1. Define motifs and the gameplay intensity states they map to.
2. Prepare loopable stems in a compatible tempo and key.
3. Change state at musical boundaries.
4. Test pause, restart and rapid state changes: no click at a loop, no two stems fighting, and transitions that still respond in time.

## Spatial audio

1. Set attenuation curves and where the listener is.
2. Add occlusion and reverb where the engine supports them.
3. Test moving sources and overlapping sounds.
4. Measure the voice count and keep critical cues at the top of the priority order.

Direction and distance are verified in the running game.

## Voice

1. Voice references, with consent or licence recorded.
2. One recording format; noise edited out; no clipping.
3. Every line maps to a subtitle with timing.
4. Test the mix under gameplay and what happens when a line is interrupted.

## Done when

- Critical cues are audible in a crowded moment, loops are clean and the mix does not clip.
- Voice count is bounded and volume settings work and persist.
- No stuck loop, missing cue or doubled playback after repeated actions and scene changes.

## In Funke

- `AudioSource` for music and loops; a `public Audio? Sfx` field with `PlayOneShot` for effects. Formats: WAV, MP3, Ogg Vorbis, FLAC. Asset details: `funke-assets-and-content` → `Audio`; API: `funke-scripting-guide` → `references/presentation-and-coroutines.md`.
- Volume groups and saved volumes: package `Funke.AudioMixer`. The `GameSettings.cs`, `Sfx.cs` and `MusicPlayer.cs` templates in `funke-make-a-game` cover master, music and effects volume in `PlayerPrefs`.
- Positional sound: the `AudioSource` Spatial setting and `PlayOneShotAt`; guide `Github-Docs/Documentation/Engine-Core/Spatial-Audio.md`.
- Automated runs are muted by the engine (`Application.IsAutomatedRun`), so a scripted test proves that a sound was triggered (log it), not how it sounds. Hearing is a human check; list it in the hand-off.

## Related skills

`game-feel`, `game-animation` (event timing), `game-environment-art` (ambience), `game-accessibility` (subtitles, visual cues), `game-narrative` (dialogue), `game-polish`.

---
name: game-feel
description: "Make controls and feedback feel right: input handling and rebinding, movement response, the feedback stack for actions, hit and impact feedback, and vibration. Use when controls feel laggy, floaty or unresponsive, when actions lack impact, or when implementing input for keyboard, controller and touch."
---

# Game feel

Measure first. "Laggy", "jittery" and "floaty" are found by logging per-frame numbers (delta time, position, speed, input state), not by guessing.

## Input

- Use named actions with rebinding, dead zones, input contexts with priorities (gameplay, menu, text entry) and sensible touch target sizes. Handle a device disconnecting mid-game.
- Prompts and glyphs follow the device in use.
- Test keyboard, controller and touch where supported: focus, latency and simultaneous inputs.

## Movement

1. Follow the whole path from input through simulation and animation to the rendered frame, and measure input-to-action latency.
2. Set acceleration, braking and turning deliberately. Add jump buffering and coyote time only where the genre wants them.
3. Separate input intent from physics. Behaviour is the same at every frame rate.
4. Do not make controls sluggish for the sake of realistic animation.

A robust default: ease the velocity toward `input × maxSpeed` with a clamped acceleration and brake gently without input.

## Feedback stack

For every important action define anticipation, contact and recovery across animation, sound, optional particles and optional camera response.

1. Build a feedback matrix: success, failure, damage, pickup, cooldown, progression, each with its visual, audio, haptic and UI channel.
2. Tie every channel to the authoritative game event and remove duplicate notifications.
3. Scale intensity by importance. Keep strong effects for rare events. A failed action never plays a success cue.
4. Offer accessible alternatives and an intensity setting. Feedback never delays input.

Do not add shake, bloom or particles everywhere, and never let an effect hide information the player needs.

## Impact

- Choose the effect from the confirmed contact: position, surface normal, material, magnitude. Miss, block, hit and critical hit look and sound different.
- Flash, directional debris, sound and optional recoil or hitstop fire from the same contact event. Hitstop stays local or is explicitly synchronized. Game rules do not depend on the presentation.
- Marks on surfaces align to the surface, have a bounded lifetime and count, and do not sit coplanar on it (`game-vfx`).
- Suppress duplicate events and keep the target visible.

## Haptics

- Map discrete events to an intensity and a duration. No continuous or stacked vibration.
- Provide an off switch and an intensity setting, and respect them.
- Vibration stops on pause and on controller disconnect. Test the supported hardware and the fallback.

## Done when

- Input latency, stopping distance and action timing are measured against the target.
- Each feedback category was tested alone and overlapping, with audio off and with reduced motion.
- Cues are distinguishable, on time and truthful. No duplicate feedback, no misleading hit markers, no stuck vibration.
- Before and after recordings were compared at normal speed and slowed down, including rapid direction changes, repeated inputs and low frame rates.

## In Funke

- Input, time and movement API: `funke-scripting-guide` → `references/input-and-movement.md`. Physics movement runs in `OnFixedUpdate`; `Rigidbody2D` interpolation smooths rendering between fixed steps.
- Shake, punch and pop effects: package `Funke.Tween` (`Punch*`, `Shake*`, `Camera2D.Shake`). Particles: `ParticleSystem2D/3D` with `Emit(n)`.
- Vibration: `Haptics.Play(HapticFeedback.Tap)`, `Haptics.Enabled`, `Haptics.IsSupported` (Android only at the moment).
- Measuring: a `[DevCommand]` probe that logs per-frame values, run with `funke run --fixed-step=60 --input-script=…`.

## Related skills

`game-camera`, `game-combat`, `game-animation`, `game-audio`, `game-vfx`, `game-accessibility`.

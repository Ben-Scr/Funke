---
name: game-camera
description: "Design and tune game cameras: projection, follow damping, dead zones, look-ahead, collision, zoom limits, shake and transitions. Use when implementing a camera, when the camera jitters, lags, clips through walls or hides the action, or when adding screen shake."
---

# Game camera

## Base camera

- Specify projection, follow damping, dead zones, look-ahead, collision handling and zoom limits. The camera reads the simulation and never changes it.
- Framing serves gameplay first: hazards and the aim point stay visible.
- For pixel art decide deliberately whether the camera snaps to the pixel grid (`game-pixel-art`).

## Additive layers

- Keep one stable base camera and add recoil, shake and look-ahead as separate layers with bounded amplitude and time-based damping.
- No layer moves the aim independently of the player's input.
- Blend transitions from the current state. Handle interruption, teleport and collision, and reset transient offsets on respawn.
- Offer reduced or disabled shake and motion blur. Do not stack impulses without a cap.

## Done when

- Tested: rapid movement, walls and tight spaces, all supported aspect ratios, respawn and teleport, different frame rates, pixel snapping, the reduced-motion setting.
- Aiming and input stay accurate under shake, and no offset is left over after an effect ends.

## In Funke

- 2D follow and pixel-perfect camera recipe: `funke-make-a-game` → `references/2d-games.md`. 3D: `CameraFollow3D` and `references/3d-games.md`; engine notes in `Github-Docs/Documentation/Engine-Core/Camera-Follow.md`.
- Shake: `Camera2D.Shake` from the `Funke.Tween` package.
- Check several aspect ratios without resizing a window by hand: `funke editor play --size 1080x2400` then `funke editor screenshot`.

## Related skills

`game-feel`, `game-visual-quality`, `game-accessibility`, `game-testing`.

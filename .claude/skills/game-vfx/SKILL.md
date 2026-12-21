---
name: game-vfx
description: "Create and finish visual effects: particles, explosions and shockwaves, projectile trails and beams, decals and surface marks, water, liquid and smoke, flipbook textures, and effect lifecycle and budgets. Use when adding or polishing an effect, or when effects pop, cut off, linger, leak, hide gameplay or cost too much."
---

# Visual effects

Every effect has anticipation, impact and decay, an owner, and a budget. It reads against bright and dark backgrounds and never hides what the player must see.

## Particles

1. Define emitter space, spawn shape, burst or rate, velocity distribution, gravity, drag, lifetime and a fixed seed for previews. Size, opacity and colour follow curves; nothing just disappears.
2. Layer by role: a readable core, secondary debris, sparse residue. Emit from the real contact point. Avoid identical paths and avoid pure randomness.
3. Use the right alpha encoding, blend mode and depth test. Pixel-art effects use native-grid sprites and the game's sampling.
4. Pool emitters, cap live particles and spawn rate. Stopping emission and draining what is alive are separate steps.

## Explosions

1. Separate timed layers: flash, expanding core, shockwave, debris, smoke, residual mark.
2. Shockwaves expand continuously and fade before removal. No hard cut-off and no intersecting transparent shells.
3. Light and sound are short and bounded. The damage radius is decided by game rules and is visible.
4. Expensive lights and physics debris need a budget and a lower quality tier. Offer a reduced-flash option.

## Projectiles, trails and beams

1. Muzzle effects attach to a real socket; trails follow the real projectile position. Visual smoothing never changes hit detection.
2. Define trail width, length, UV flow, fade and sample spacing in world units. Sharp turns and teleports do not connect unrelated points.
3. Beams have charge, active and cooldown phases, end at the actual collision point with a contact effect, and do not pass through walls.
4. Handle miss, impact, expiry and reuse from a pool. A trail drains after its projectile is gone.

## Decals and surface marks

1. Define surface class, lifetime, blend and normal behaviour.
2. Mask textures have clean edge colours (no dark or light fringe).
3. Use the engine's decal projection or a supported depth bias. A quad lying coplanar on a surface flickers.
4. Pool and cap transient marks.

## Water, liquid and smoke

1. Choose between a visual approximation and a simulation by what gameplay needs.
2. Define flow, surface normals and blend mode.
3. The gameplay volume (swim, damage, buoyancy) matches what is drawn.
4. Budget particles and overdraw; check intersections and transparency sorting.

## Effect textures and flipbooks

1. Define phases, frame grid, pivot, blend mode and lifetime.
2. Generate isolated frames at one scale (`game-asset-pipeline`).
3. Check alpha, atlas padding and frame order.
4. Keep the glow layer separate from the opaque core.

## Lifecycle

1. States: start, active, stop emitting, drain, release. One-shot bursts and persistent effects are different things.
2. Define what happens on owner death, scene unload, pooling, pause, teleport and network correction.
3. On reuse, reset timers, material parameters, transforms and trail buffers. No orphaned light, sound or decal.
4. Quality tiers with budgets for emitters, particles, lights, decals and voices. Cosmetic layers degrade before gameplay cues.

## Done when

- Start, peak and end were captured at normal and slow speed: no popping, clipping or detached emitter.
- Repeated spawn and despawn and scene changes return every count to baseline after the drain time.
- Many simultaneous effects on target hardware stay in budget (live count, overdraw, frame time).
- Trajectories and contact points match the collision data; no stale trail and no false hit cue.
- Tested against bright and dark scenes, at low frame rate, paused and resumed.

## In Funke

- `ParticleSystem2D` and `ParticleSystem3D`, with `Emit(n)` for bursts from script. Keys in `funke-make-a-game` → `references/scene-json-components.md`; 3D particle notes in `references/3d-games.md`. Particle counts follow the graphics quality settings (`Github-Docs/Documentation/Engine-Core/Graphics-Settings.md`).
- Spawned effects are prefabs: `Instantiate(prefab, pos)` and `Entity.Destroy(delay)` set to the drain time, or a small pool script.
- Shake, punch and flashes: `Funke.Tween`. Timed layers: coroutines (`await new WaitForSeconds(…)`).
- Funke has no decal projector component. Paint marks into the texture, use a dedicated mesh with a slight offset tested at near and far distance, or use a sprite on its own sorting layer in 2D.
- Transparent 3D surfaces: material **Surface = Transparent** with the transparency modes in `Engine-Core/3D.md` (`game-blender-materials`).

## Related skills

`game-feel` (impact feedback), `game-combat`, `game-rendering`, `game-audio`, `game-environment-art`, `game-performance`, `game-asset-pipeline`.

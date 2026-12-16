---
name: game-environment-art
description: "Build environments that are coherent, readable and alive: terrain and prop families, rule-based placement, storytelling through props and wear, ambient motion, and atmosphere presets for weather, time of day and mood. Use when dressing a level or biome, when a world looks empty, uniform, repetitive or static, or when adding weather, day and night or ambient effects."
---

# Environment art and atmosphere

Inputs: the biome or level brief, the camera, traversal constraints, the asset library and the platform budget.

## Building the environment

1. Define terrain material families, vegetation, landmarks, prop families and transition assets. Work from primary shapes to secondary clusters to sparse small detail.
2. Place by rule: near water, by slope, along paths, by how a settlement is used, with clearances. Correlated clusters and deliberate open areas, never independent uniform scatter. Navigation, collision and the visibility of interactive objects are preserved.
3. Generated worlds: look at several seeds, chunk boundaries, biome transitions and revisited areas. Placement is deterministic and avoids an obvious repeating motif. Authored levels: check routes and sightlines.
4. Render representative scenes at gameplay scale and check foreground occlusion, density, repeated silhouettes, seams, shadows and cost.

## Storytelling through the environment

1. For each location decide who used it, what happened and what is left. Translate that into plausible props, wear, repairs, traces and relationships between objects.
2. Landmarks and optional finds reward looking. Anything the player must understand also gets an explicit cue.
3. For generated worlds author small scenes with placement constraints, rarity and variation. Prevent contradictory combinations and the same scene twice in view.
4. Playtest whether players read the intended meaning. Remove clutter that hides paths or interactive objects.

## Ambient detail

1. Choose detail that fits the place: foliage in wind, drifting dust, ripples, insects, dripping water, snow. Not every effect everywhere.
2. Wind and weather are spatially coherent. Give objects a seeded phase offset and reduce density with distance; nothing sways in unison.
3. Anchor effects to valid surfaces and volumes. Fade them at streaming boundaries and stop them indoors and under cover.
4. Ambient detail stays quieter than gameplay silhouettes and paths.

## Atmosphere presets

1. A preset bundles lighting, fog, palette shift, ambient sound, wind, particles and the transition into and out of it. State which parameters affect gameplay and which are presentation only.
2. Drive every effect from one shared environment state so light direction, wind and sound agree.
3. Test transitions between weather, times of day and indoors and outdoors: exposure, particle density, audio fades, the reduced-motion option. No abrupt reset unless intended.
4. Profile the worst combination and capture each preset at target settings.

## Done when

- No unintended seam and no blocked critical path. Landmarks and interactive objects read at gameplay scale.
- Details support one coherent history per location; generated combinations stay plausible.
- A stationary camera shows no visible loop, chunk popping or emitter build-up.
- Gameplay cues stay readable and audible in every preset, and the worst case is measured.

## In Funke

- Placement by generator: `Tools/` scripts that write scenes and prefab instances with stable ids (`funke-make-a-game` → Generators); tile worlds with `Funke.Tilemap2D`.
- 2D mood: 2D lights (`Github-Docs/Documentation/Engine-Core/Lighting-2D.md`), `PostProcessing2D` (bloom, vignette, colour grading), `ParticleSystem2D`. 3D: sky colours, sun, fog and ambient on `Camera3D`, lights and shadows (`Engine-Core/3D.md`), `ParticleSystem3D`.
- Sway and drift: `Animator` clips or small scripts with a per-entity phase; `Funke.Tween` for one-off motion. Ambient loops: `AudioSource`.
- A preset is a Data Asset holding the values, applied by one script.

## Related skills

`game-world-design`, `game-procedural-generation`, `game-rendering`, `game-vfx`, `game-audio`, `game-visual-quality`, `game-blender-pipeline` (modular kits), `game-accessibility`.

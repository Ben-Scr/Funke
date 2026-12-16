---
name: game-animation-3d
description: "Create and integrate 3D animation: skeletal clips, root motion, locomotion blends, IK and procedural layers, retargeting between rigs, and cloth and hair secondary motion. Use when animating or importing rigged models, or when a 3D character slides, pops, drifts, clips through itself or loses attachments."
---

# 3D animation

Shared rules (motion bible, transitions, events) are in `game-animation`. Rig construction is in `game-blender-rigging`.

## Rig and clip contract

Record skeleton hierarchy, bone names, rest pose, bind transforms, units, axes, handedness, skinning limits, root bone, retarget map and sample rate. Per clip: in place or root motion, event markers, loop mode, contact windows, platform budget. One canonical rig per family of compatible characters.

## Workflow

1. Inspect the imported meshes, rigs and clips and what the engine's animation system can do. An image generator can supply pose references, never a usable skeletal clip.
2. Validate skin weights, bind pose, bone transforms and the retarget map. Check scale and axis conversion, joint limits and deformation at extreme poses. Attachments and weapon sockets survive.
3. Author or retarget key poses and curves with anticipation, contact and recovery. Align footfalls and hand contacts; use IK or authored corrections. Procedural overrides are bounded, with layer masks and additive reference poses defined.
4. Build locomotion blends from measured velocity, turn rate and stride. Define transition durations, sync markers, phase matching, interruption priority and who owns root motion. Displacement is applied once: by root motion or by the physics body, not both.
5. Test combat and interaction clips against real targets, slopes, stairs, obstacles, equipment and camera angles: clipping, foot sliding, joint pops, root drift, attachment alignment. Then rapid state changes, hit reactions, death, pause and different frame rates.
6. Profile animation evaluation, skinning and bone counts on target devices. Use LOD or update throttling only while the visual and gameplay checks still pass.

Do not retarget between incompatible rigs blindly, blend unrelated poses, or let visual root motion override the simulation.

## Retargeting

1. Map bones and rest poses.
2. Normalize units and coordinate conventions.
3. Retarget root and limb motion.
4. Correct IK contacts and twist bones.
5. Keep the source clips.

Check foot sliding, hand contacts and joint limits, and compare representative poses and engine playback.

## Procedural motion

1. Define the base pose and the additive layers.
2. Drive IK and secondary motion from bounded signals, with damping.
3. Fix the update order relative to animation and physics.
4. Reset on teleport.

Stable at every frame rate, with no growing oscillation.

## Cloth and hair

1. Choose bone chains or a solver by budget.
2. Define pins, collision proxies and constraints.
3. Simulate at a fixed step and reset on teleport.
4. Provide a cheaper fallback at distance.

Test extreme motion and intersections; the solver stays stable and inside its cost on the target platform.

## Done when

- Rig compatibility, bind pose and skinning are verified.
- Root motion and physics agree; contact drift and transition discontinuity are inside the stated tolerance.
- Events, layers, IK and attachments hold under interruption and repetition.
- Clips were inspected in the running game from the gameplay camera, and cost is measured.

## In Funke

- Animated models are glTF 2.0 (`.glb` or `.gltf`), exported from Blender with skinning and animation enabled, and drawn by `SkinnedMeshRenderer`.
- Simple playback: `Play(clip, crossFade)` blends over `crossFade` seconds and is safe to call every frame; `Pause`, `Resume`, `Stop`. State machines, transitions and blend trees (idle, walk, run by speed): add an `Animator` and pick the model's clips as **Model Clip** of its states.
- Root motion: the renderer's **Root Motion** setting with **Root Bone** and per-axis options (horizontal, vertical, turning). Decide per clip and keep the physics body the single owner of displacement.
- Cost: **Culling Mode** and **Distance Rate** reduce updates for far or off-screen characters; skinning runs in a GPU compute pass with a CPU fallback.
- Funke has no built-in cloth solver, IK solver or runtime retargeting. Bake those in Blender, or drive bone chains from a script.
- Reference: `Github-Docs/Documentation/Engine-Core/3D.md` (skinned meshes), `Engine-Core/Animation.md`, `funke-make-a-game` → `references/3d-games.md`.

## Related skills

`game-animation`, `game-blender-rigging`, `game-blender-pipeline`, `game-character-design`, `game-physics`, `game-performance`.

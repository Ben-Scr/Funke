---
name: game-blender-rigging
description: "Rig game models in Blender: skeleton hierarchy, rest pose, skin weights, mechanical parts with pivots, attachment sockets, facial rigs with shape keys or bones, and export of rigs and clips. Use when rigging a character, creature, vehicle or prop, or when a rigged model deforms badly, loses weights or breaks on export."
---

# Blender rigging

## Skeleton and weights

- Define the hierarchy, units, axes, rest pose and attachment sockets before binding.
- Apply transforms before binding where appropriate. The bind pose is not changed destructively afterwards.
- Normalize weights and stay within the engine's limit of influences per vertex. Find unweighted vertices. Check extreme joint poses.
- Rigid mechanical parts are separate objects or rigidly weighted, with pivots where the part really turns, and do not push through their neighbours when moved.
- Bake constraints when the exporter cannot carry them.
- After import, verify clips, root motion and socket transforms, with representative poses and transitions, on every LOD.

Animation authoring and playback rules are in `game-animation-3d`.

## Faces

1. Define the set of expressions and visemes.
2. Build shape keys or facial bones against a neutral reference.
3. Test combinations, and jaw and eye contact.
4. Check that the engine supports what was built, and prepare a fallback.

No clipping in the tested expressions, and both the neutral and the animated state survive import.

## Done when

- Every vertex is weighted and no joint collapses or twists at its extreme pose.
- Attachments stay aligned through all clips.
- The rig and its clips round-trip through export into the engine and play there.

## In Funke

- Export glTF 2.0 (`.glb`) with skinning and animation enabled; play with `SkinnedMeshRenderer`, or an `Animator` using the model's clips (`Github-Docs/Documentation/Engine-Core/3D.md`, `Engine-Core/Animation.md`).
- Root motion is opt-in on the renderer (**Root Motion**, **Root Bone**), so name the root bone clearly and keep it at the origin in the rest pose.
- Skinning is evaluated on the GPU where the model fits the device limits, otherwise on the CPU. Keep bone counts modest for phones and measure there.
- Shape keys export as morph targets with their names and animated weights (glTF and FBX). `SkinnedMeshRenderer` plays them with the clip; scripts override them with `SetMorphWeight` (`Engine-Core/3D.md`, Morph targets). In Blender the shape-key action must be active or in the same NLA track as the bone action to land in the same clip.
- Attach equipment by parenting an entity to the character and driving it from the socket bone's transform; verify alignment in every clip.

## Related skills

`game-animation-3d`, `game-blender-pipeline`, `game-blender-modeling`, `game-character-design`.

---
name: game-character-design
description: "Design characters and enemies that read at gameplay scale: role, silhouette, proportions, motifs, readable attack and state cues, and planning for rigs or sprite anchors. Use when designing a player character, an enemy roster or NPCs, or when characters are hard to tell apart in play."
---

# Character design

Inputs: the character's role, camera distance, how it moves, its attack telegraphs, the art direction and the rig or sprite constraints.

1. Define role, silhouette, proportions, visual motif and signature equipment. Produce front, side and back views, or the directional views the game uses. Details that no view shows are design decisions and get written down.
2. Tell characters apart by shape and motion, not by colour alone. Attack range, vulnerability and state changes are readable from the character itself, not only from effects around it.
3. Plan modular equipment, pivots, the skeleton or the sprite anchors before production.
4. Check poses, attachments and silhouette at the real gameplay size.
5. Test recognition in a crowd, in a dark scene and in motion. Compare each new design with the existing roster and reject one that is redundant or unreadable.

## Done when

- Role and silhouette are distinguishable at gameplay scale, also in grayscale.
- Movement and attack cues are readable.
- The model or sprites fit the rig or anchor contract.
- Identity is stable across views and animations (`game-art-direction`).

## In Funke

- 2D: text-grid sprites or generated sheets via `funke-game-art`; one ground anchor and one canvas size per character across all frames.
- 3D: model, rig and animate in Blender, export glTF, play with `SkinnedMeshRenderer` (`game-blender-pipeline`, `game-blender-rigging`).
- Check the roster side by side in a test scene screenshot at the game's camera distance, not in an art tool.

## Related skills

`game-art-direction`, `game-animation`, `game-combat`, `game-ai`, `game-asset-pipeline`, `game-blender-modeling`.

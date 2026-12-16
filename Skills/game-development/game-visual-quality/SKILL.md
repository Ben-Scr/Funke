---
name: game-visual-quality
description: "Bring a game's runtime visuals up to its concept or art direction: plan assets from a reference, reconstruct a concept image as a playable scene, compose scenes for readability and depth, and iterate with runtime screenshots. Use when a game looks like a prototype, when implementing a concept image or mock-up, or for any substantial visual improvement in 2D or 3D."
---

# Visual quality

The goal is a running game that matches the approved look, not a functional approximation of it.

## 1. Fix the target

- Use the supplied concept as the reference. Without one, create one with an image tool if available and authorized, or write the art direction down (`game-art-direction`).
- Decide which details of the concept are essential and which are incidental to that one picture.

## 2. From concept to production

1. Annotate the reference: foreground, midground, background, terrain, props, characters, UI, lighting, effects. Note screen bounds, relative scale, what occludes what, and importance. Separate what gameplay needs from cinematic decoration.
2. Write the asset list: id, source reference, dimensions, pivot, layer, material or alpha mode, variants, acceptance check. Reuse suitable existing assets.
3. Rebuild one representative playable scene at the target camera and resolution before producing more. Compare composition, silhouettes, palette, lighting and detail density with the reference, and record deliberate departures that gameplay required.
4. Check movement, occlusion, interaction and other camera positions. Fix the largest perceptual difference first.

A flattened concept image is not a playable scene. Layers and gameplay objects are separate, and collision is independent of artwork. Rectangles, primitive meshes, flat colours and noise do not stand in for detailed reference art unless that is the style; a temporary asset is labelled as one.

## 3. 2D

- One pixel density, camera scale, projection and texture filtering policy for the whole game.
- Check alpha fringes, padding, atlas bleeding and pivots on every sprite and tile.
- Match palette, edge treatment, light direction, scale, perspective and detail density across assets.
- Inspect at the actual display size, not only enlarged.

## 4. 3D

- Silhouette and proportions before detail.
- Validate topology, normals, UVs, pivots, scale and texture density (`game-blender-pipeline`).
- Set camera, exposure, lighting, shadows and material response before adding post-processing. Bloom and fog do not hide poor geometry.
- When something looks wrong, decide whether it is the asset or a renderer limit before fixing either.

## 5. Composition

1. For each representative game state name the primary focal point and the secondary information. Use value contrast, silhouette, saturation, scale and spacing to rank them.
2. Separate foreground, midground and background by overlap, scale, lighting and atmosphere. Leave quiet space around UI and hazards. Uneven detail density is good.
3. Review screenshots at native size, as a thumbnail and in grayscale, with a moving camera and in a crowded moment. Readable threats outrank cinematic framing.
4. Compare alternatives from the same camera and game state.

## 6. The screenshot loop

1. Build and launch the actual game.
2. Capture representative positions at target resolutions, including the camera that matches the reference.
3. Look at the screenshots. Creating the file is not inspecting it.
4. Compare with the reference, list the largest deviations and their causes.
5. Fix the biggest one, capture again under the same conditions, compare.
6. Repeat while it still improves; three passes is a reasonable minimum for substantial visual work. Check gameplay, readability and performance for regressions each time.

Without runtime capture, do the static checks, report the blocker and mark visual acceptance NOT VERIFIED.

## Review checklist

Rate each applicable area strong, mixed or weak from inspected runtime evidence, and list what was not inspected: reference fidelity and art direction; asset quality and consistency; composition, scale and depth; lighting, colour and materials; animation and effects; UI and gameplay readability; technical cleanliness (seams, halos, flicker, bleeding).

Acceptance: no weak area, no critical visual defect, no unlabelled placeholder, no known gameplay or performance regression.

## In Funke

- Art production, palette, filtering and final-size inspection: `funke-game-art`. The style target is `Design/style-sample.png` with `Design/DesignLanguage.md`.
- Screenshots at game time: `funke run --screenshot-at=…` or `funke editor screenshot` (`game-visual-critique`).
- 2D depth and mood: `PostProcessing2D` (bloom, vignette, colour grading), 2D lights (`Github-Docs/Documentation/Engine-Core/Lighting-2D.md`), `ParticleSystem2D`. 3D: `Engine-Core/3D.md`.
- Generated scenes are regenerated from `Tools/`, not patched by hand.

## Related skills

`game-art-direction`, `game-asset-pipeline`, `game-pixel-art`, `game-environment-art`, `game-rendering`, `game-vfx`, `game-camera`, `game-visual-critique`, `game-blender-pipeline`.

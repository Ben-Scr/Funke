# Sprites, tile sets and animation sheets

## Sprites (characters, props, vegetation, pickups, enemies)

1. Specify footprint, silhouette, facing, anchor, scale and target dimensions.
2. Generate one representative asset per family before variants, with the same reference and camera.
3. Require a complete silhouette, enough padding and no baked ground unless intended.
4. Keep shadow, emissive and interactive parts as separate layers when the game lights or animates them.
5. Use transparent output if the tool supports it. Otherwise choose a background colour that does not occur in the subject, and key it out.
6. Animated sprites follow the sheet rules below.

Check: clean alpha edges, a readable silhouette at gameplay size, feet and pivot consistent across the family, scale against the player reference, and sorting, collision alignment and overlap in a real scene.

## Tile sets

1. Before generating, define tile size, topology (square, hex, isometric), adjacency rules, terrain ids and the corner and edge masks the autotile scheme needs.
2. Produce base tiles, edge and corner transitions, and a controlled number of variants.
3. Use shared boundary references. A generated sheet is not aligned until measured.
4. Cut exact cells. Inspect a 3×3 repeat and mixed-terrain junctions.
5. Validate every legal adjacency, not only opposite edges of one tile.
6. For generated worlds, select variants deterministically from seed and coordinates; test chunk borders, negative coordinates and reload.
7. No baked objects on walkable tiles unless intended.

Reject visible seams, missing masks and inconsistent tile scale. Note which decorative tiles are intentionally not seamless.

## Animation sheets

1. Define states, directions, frame count, timing, pivot and whether the motion moves the character or plays in place.
2. Approve a turnaround and the key poses first.
3. Generate sheets with equal cells, no labels, full silhouettes and one camera, using references for identity and equipment.
4. Inspect every frame. Cut exact cells and align feet or the intended pivot without removing deliberate motion.
5. Fix inconsistent limbs, palette and scale by regenerating the frame. Timing does not hide a bad frame.
6. Define loop points, attack events and transitions. Gameplay hit timing is authored, not guessed from the picture.

Preview every animation at its real speed and size. Check loop continuity, direction changes and event timing, and tell intended motion from jitter. Runtime rules: `game-animation-2d`.

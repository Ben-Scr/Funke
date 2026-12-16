# Pixel-art sprites, tile sets and UI

## Characters, props and directional sprites

1. Define canvas, visible bounds, ground anchor, collision footprint, facing and world scale as separate values. Projection and light direction match the terrain.
2. Make a reference pose and a size line-up before variants. Keep silhouette, clothing, equipment and meaningful colours recognizable. Keep shadows separate when the game lights dynamically.
3. For directional sets state each facing and whether mirroring is allowed. Asymmetric equipment and directional lighting can forbid it.
4. Cut with explicit cell rectangles. Automatic tight cropping moves the anchor. Animation frames keep canvas and pivot; timing and motion are covered by `game-animation-2d`.
5. Compare with the player sprite and the terrain at native size. Test occlusion, sorting, collision and atlas sampling in the game.

Done when all required directions and variants exist, anchors are registered, scale matches the line-up and silhouettes read at native size.

## Terrain tiles and transitions

1. Before generating: tile dimensions, projection, neighbour topology, terrain ids and the transition masks. List the edges, inner and outer corners and diagonal cases the autotile algorithm needs.
2. Generate base tiles and variants with compatible edge motifs. Large landmarks and shadows are separate objects. Use explicit cell coordinates and gutters; a decorative sheet is not an autotile map.
3. Reconstruct the native grid before cutting tiles. Check each permitted adjacency in a repeat preview and a transition matrix. Edges must be equal only where the art requires it, not for every natural texture.
4. Check repeated patterns, seams, corner holes, water and shore continuity, and pixel density. Variant choice is deterministic from world seed and coordinates.
5. Test real chunk boundaries, negative coordinates, camera scrolling and atlas filtering.

Done when the mask-to-tile mapping is complete and adjacency previews and a runtime chunk-boundary capture exist. A missing mask or a visible unintended seam blocks approval.

## UI

1. Follow the widget contracts in `game-ui-assets`. Define logical UI scale, palette, border thickness, icon bounds, font and how states register on the canvas.
2. Generate track, fill, thumb, frame, icons and overlays as separate pieces. No values, labels or assembled controls baked into textures.
3. Slice margins are whole pixels. Tile the edges and centre of patterned art; stretch only uniform regions. Corners stay fixed and ornaments are separate.
4. Reconstruct grid and alpha before slicing. States share one canvas and anchor. Fills are clipped at whole pixels; no fractional transform or smoothing.
5. Test minimum, nominal and maximum sizes; fills at 0, 1, 25, 50, 75, 99 and 100 percent; focus and disabled states; long localized text; every supported display scale. Motion snaps to pixels where needed (`game-ui-animation`).

Done when layers are independent, slice data exists, states align and native-size runtime previews show no distorted border, baked text or fractional blur.

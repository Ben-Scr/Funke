# Opaque, cutout, blended and transmissive surfaces

## Opaque

- Opaque mode, alpha 1, no transmission, depth test and write on. Do not blend without need.
- Plausible metallic and roughness values, normals that fit the material, bevels on edges.
- Check face orientation, back-face culling, closed volume where needed, and shadow casting. A single-sided sheet may be intended; note it.
- glTF: `alphaMode` is `OPAQUE` or absent. Make sure the engine does not start blending only because the image has an alpha channel. Strip unused alpha on a derived copy, not on the source.
- Test silhouettes, shadows, occlusion against other objects, on bright and dark backgrounds, and normal and roughness at gameplay distance.

Opaque surfaces occlude correctly and show no accidental hole or blending.

## Cutout

- An explicit alpha cutoff. Depth is written as for an opaque surface, and the shadow pass uses the same cutoff.
- Keep alpha coverage at distance: without care, mip levels thin out foliage. Use coverage-preserving mips where available, or test and adjust the cutoff.
- Double-sided only where needed.

## Blended

- Decide straight or premultiplied alpha and keep it the same from texture to renderer.
- Depth test on, depth write normally off, with a defined render order.
- Sorting per object does not solve intersecting transparent meshes. Split the geometry, redesign the layers, or use order-independent transparency if the engine has it.

## Transmission

- Specify index of refraction, roughness, thickness or volume, and what the engine cannot do. Have a documented fallback (usually a blended material).
- No duplicate coplanar glass shells. Choose deliberate thickness and normals, and decide between a single-sided pane and a closed volume.

## Export

- Connect image alpha to shader alpha explicitly where needed. Blender's material render method and export options have changed between versions; check the ones in use.
- glTF: `alphaMode` `MASK` or `BLEND`, `alphaCutoff` for `MASK`, `doubleSided`, and the `KHR_materials_transmission`, `volume` and `ior` extensions only if the engine reads them. Transparency in the Blender viewport does not mean the export supports it.

## Edges and texels

- Keep meaningful colour in fully transparent texels next to visible ones and dilate edge colours before mipmaps are generated; otherwise a dark or light halo appears.
- Test compression on alpha textures.
- Check shadows and interaction with particles, decals, water and opaque geometry.

## Mixed-material assets

1. Write a manifest of material slots and surface class per mesh part. Assign faces on purpose. A robot, vehicle or building is not made transparent as a whole because it has a visor or a window.
2. Opaque body and transparent parts are separate primitives or objects where the engine needs that to sort them. Transforms, rig weights, pivots and attachment alignment are kept. No redundant coplanar faces where materials meet.
3. Each class gets its own render order, depth policy and shadow policy. Atlas only textures of compatible classes; saving a draw call is not worth wrong alpha.
4. Windows, visors and tanks: model thickness or a single-sided pane on purpose, what is visible inside, the liquid level as geometry, and moving parts. No overlapping duplicate shells.
5. Export, re-import and check slots, primitive boundaries, sorting, animation and collision. Collision is independent of visual alpha. Profile overdraw and draw calls.

All surface classes keep their assignment, depth, sorting, shadows and animation after export, and nothing opaque is rendered as transparent.

## Transparency test fixture

1. Build a scene with opaque occluders, nested glass and intersecting cards.
2. Orbit the camera and vary distance and lighting; look from inside and outside.
3. Check sorting, culling, depth writes and shadows, against dark, light and checker backgrounds, and with animation.
4. Measure overdraw and note what is unsupported.

No surface disappears without explanation in the tested views; no halo, sorting pop or depth conflict; the fallback is written down.

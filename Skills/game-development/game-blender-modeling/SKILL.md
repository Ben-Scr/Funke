---
name: game-blender-modeling
description: "Model game meshes in Blender: block-out from references, hard-surface and organic modeling, vegetation, reconstructing a model from concept views, clean topology and normals, UV layout, and finding and fixing coplanar faces and z-fighting. Use when building or repairing a 3D mesh, when a model looks like stacked primitives, shades wrongly, flickers, or has bad UVs."
---

# Blender modeling

## From reference to mesh

1. Work from front, side and three-quarter references. Fix dimensions and silhouette before any detail.
2. Block out the primary masses, then secondary functional forms, then small detail sized for how large the object is on screen.
3. Use modifiers deliberately and keep the editable originals.
4. Put the origin at the functional pivot and name objects by purpose.
5. Check the silhouette at gameplay distance and close up, under neutral and game lighting. Compare renders with the references and correct proportions before detailing.

No floating parts, no intersections visible through surfaces and no placeholder geometry in a finished asset. A pile of disconnected primitives is not final art.

## Reconstructing from concept views

1. Establish dimensions and orthographic front, side and rear references.
2. Mark surfaces no view shows; what is built there is invented and gets documented.
3. Block out the silhouette, then secondary shapes and working joints.
4. Compare renders from cameras that match the reference views: landmark ratios and silhouettes, then a rotating view.

## Hard surface

1. Block out the functional silhouette and the clearances of moving parts.
2. Model structural panels and bevels at the intended scale, with consistent edge widths.
3. Use booleans under control and weighted normals where they help.
4. Bake the finest detail instead of modeling it.

Moving parts clear their neighbours. No coplanar faces and no shading seams.

## Organic

1. Establish anatomy and silhouette from references.
2. Sculpt primary forms before detail.
3. Retopologize with loops around joints and the face.
4. Test extreme poses and texture seams.

## Vegetation

1. Build the silhouette and branch structure of the specific species.
2. Alpha cards or geometry, chosen by viewing distance.
3. Set wind weights and stable pivots.
4. Test alpha coverage at distance (mip levels), LOD switches and shadows.

No visible card halo, no heavy overdraw, and wind and LOD keep the silhouette.

## Topology and normals

- Inspect the evaluated mesh (after modifiers) and its triangulation.
- Look for duplicate faces, zero-area triangles, loose vertices, non-manifold edges, inconsistent winding, self-intersections and internal faces.
- Open surfaces and separate shells are fine when intended and noted. Do not merge by distance or force manifold geometry blindly.
- Joints get loops that deform well; no long thin triangles where the mesh bends.
- Control hard edges, custom normals and bevel shading. Check normal direction and the tangent basis again after export.
- Triangulate the same way before baking and at export.
- Look at wireframe and at highlights from a grazing angle; there are no unintended shading breaks.

## UVs

- Set the target texel density and texture resolution. Seams go where they are least visible; unwrap and check distortion with a checker.
- Pack with padding sized for mip levels and compression.
- Find unintended overlap, islands outside 0 to 1 and mirrored-tangent problems. Intended stacking and tiling are noted.
- Freeze triangulation and normals before a tangent-space bake.
- Test the mipmapped texture at gameplay distance.

## Coplanar faces and z-fighting

- Check evaluated geometry in world space across objects, instances and modifiers.
- A conflict needs real overlapping area between coplanar triangles, not touching bounding boxes or a shared edge. Also review nearly coplanar surfaces at the asset's scale.
- Fix by removing the redundant face, building the panel into the surface (inset, extrude, boolean), or moving the detail into the texture or a bake. Stacked planes are not a detail technique.
- Marks on surfaces use the engine's decal path or a tested depth bias, never an arbitrary global offset.
- Check animated poses, LOD switches, mirrored instances, modular seams and collision meshes that render by mistake.
- In the engine, look at depth precision: the near to far clip ratio matters most. Do not change global camera settings untested.
- Move the camera slowly at grazing angles and several distances; record video where possible.

Report which views were tested. Absence of flicker is claimed only for those. For overlapping transparent surfaces, tell a geometry conflict from a sorting artifact (`game-blender-materials`).

## Diagnostics

```
blender -b model.blend --python scripts/export_triangles.py -- triangles.json
python scripts/mesh_audit.py triangles.json --epsilon 1e-6
```

The first writes the world-space triangles of all evaluated meshes; the second reports degenerate or non-finite triangles and pairs of coplanar triangles with overlapping area (needs NumPy). The pair search is quadratic, so use it on single assets, and review each candidate: intended intersections are not defects. `--epsilon` is a world-space tolerance; it is not a simulation of GPU depth precision.

## In Funke

- Units are metres, +Y is up, and a model faces −Z. Export glTF with **+Y Up** and applied transforms.
- Normals: a mesh without normals gets smooth normals computed on import, which is rarely what a hard-surface asset wants. Export them.
- Depth: `Camera3D` Near Clip and Far Clip set the precision. Raise the near clip before reaching for any bias.
- Funke has no decal projector, so marks are texture detail or a separate mesh with a small tested offset.
- Vegetation cards use a **Cutout** material with Alpha Cutoff (`game-blender-materials`).
- Check the result with screenshots from the gameplay camera and a close shot (`game-blender-pipeline` → Validation).

## Related skills

`game-blender-pipeline`, `game-blender-materials`, `game-blender-rigging`, `game-character-design`, `game-art-direction`, `game-rendering`.

# 3D transparency verification (GFX-019)

Reference scene, settings and measurements for the transparency contracts described in [3D → Transparency](3D.md#transparency). Windows 11, AMD Radeon RX 7800 XT, Direct3D 12, Release build, 1280×720, 13 December 2026.

## Reference scene

One scene with every problem case, rendered from six camera positions 12° apart on an orbit (`Tools/gen.py <sorted|improved> <view> [msaa]` in the [evidence archive](Evidence/transparency-windows-x64-2026-12-13.zip)):

| Case | Objects | Sorted (default) | Opt-in setting |
|---|---|---|---|
| Intersecting surfaces | red and blue double-sided planes crossing in an X, centres 0.1 m apart | whichever plane sorts last covers the other completely, also where it is behind; the result flips between views 2 and 3 | Weighted Blended |
| Concave mesh | double-sided torus (Blender source `torus.blend`) | inner-ring triangles show in index order: serrated edges in views 3–5 | Weighted Blended |
| Nested meshes | cube inside a glass sphere with almost the same centre | the cube is drawn on top of the sphere's front surface and looks solid | Weighted Blended |
| Back faces | double-sided sphere | back and front faces in one draw, in triangle order | Sorted Back Faces First |
| Glass shadows | three alpha-0.3 panes with Cast Shadows on | each casts a full shadow | Opaque / Dithered / None |

## Results

- **Default output unchanged.** With every material on the defaults (Sorted, Opaque shadows) the new runtime is pixel-identical to the runtime built before the change: 7 of 7 screenshots (six views without anti-aliasing, one with MSAA 4x), maximum channel difference 0.
- **Improved cases.** In Weighted Blended mode the crossing planes blend along the cut in every view, the torus has no serrated edges, and the nested cube is seen through the sphere. The appearance does not flip between views (`compare-zoom-all-views.png`). The double-sided sphere with Sorted Back Faces First draws its back faces under its front faces in every view. Shadows: an opaque glass shadow leaves the ground at 41 % of the lit ground's display luminance, a dithered one at 93 % and None at 100 % (ACES tone mapping, alpha 0.3).
- **Order independence** (GPU test `GPU weighted blended transparency is independent of submission order and exact for one layer`): two nested cubes with the same centre. Swapping their submission order changes the Sorted image by up to 63 of 255 per channel and the Weighted Blended image by 0. A single layer gives the same pixels in both modes (difference 0).

## Cost

Median GPU pass time over frames 100–300 of a 300-frame trace (`FUNKE_FRAME_TRACE`), best of two runs, reference scene view 2 (6 weighted-blended renderers):

| Mode | Mesh pass | Sorted transparent pass | OIT accumulate | OIT composite | Total |
|---|---|---|---|---|---|
| Sorted, no AA | 0.086 ms | — | — | — | 0.086 ms |
| Improved, no AA | 0.063 ms | 0.012 ms | 0.021 ms | 0.013 ms | 0.109 ms |
| Sorted, MSAA 4x | 0.092 ms | — | — | — | 0.092 ms |
| Improved, MSAA 4x | 0.066 ms | 0.014 ms | 0.031 ms | 0.013 ms | 0.124 ms |

Target memory while a view has weighted-blended surfaces: 9 bytes per pixel (RGBA16F + R8), 8.3 MB at 1280×720; with MSAA 4x the multisampled targets plus resolve copies take 45 bytes per pixel, 41.5 MB. At most two target sizes are kept (Editor View and Game View). Views without weighted-blended surfaces allocate nothing and run the unchanged single pass.

## Limits of the chosen technique

Weighted blended OIT is an approximation; see the list in [3D → Transparency](3D.md#transparency). In short: colour is a distance-weighted average rather than exact ordering, near-opaque layers mix, weighted-blended surfaces are composited before sorted ones, custom shaders always draw sorted, and dithered shadows show their pattern up close.

Not measured: Vulkan, Metal, mobile GPUs and the Web player.

# Textures, generation, baking and compression

## Authoring textures for a model

1. Before producing anything, fix the material reference, UV set, texel density, texture budget, target shader and colour spaces. Choose unique UV textures, a trim sheet, tileable textures or an atlas by what the asset needs.
2. Base colour comes first. Roughness, metallic, height and normal are derived with knowledge of the material or by baking. A grayscale copy of the base colour is not a physically meaningful height or roughness map. All maps register to the same UV layout.
3. Base colour and emissive are sRGB; normal, roughness, metallic, occlusion and masks are non-colour. Confirm normal orientation and channel packing with the engine (glTF: R occlusion, G roughness, B metallic).
4. Check the UV checker, seams, texel density, mip levels, compression, atlas padding and edge dilation. Source textures are lossless; runtime formats are chosen per platform. Alpha is processed separately from RGB.
5. Apply to the real geometry and look close up and at gameplay distance under neutral and game lighting.

No unintended seam, baked lighting, stretching or missing texture; maps are aligned, read correctly and within budget on the exported mesh.

## Generated textures

1. Define material class, physical scale, texel density, resolution and UV target.
2. Generate a flat orthographic surface sample: no perspective, highlights, shadows, text or baked occlusion. A concept render is never wrapped around a mesh.
3. Generate base colour without directional lighting, from a shared material reference. Other maps are derived or authored separately, with their origin noted. Independently generated maps are not aligned with each other and are not claimed to be physically accurate.
4. Check the repeat (a 3×3 preview) and the UV seams.
5. Check maps one by one and on geometry under several light directions: roughness and metallic response, seams, mip levels.
6. No needlessly large maps on mobile. For 2D backgrounds, baked lighting is allowed when the art direction asks for it.

Brief template: `game-asset-pipeline` → `references/imagegen-prompts.md` (Material).

## Baking

1. Keep the source `.blend` and create separate bake targets. Record Blender version, render engine, UV set, resolution, margin, ray distance or cage, and source and target mesh names.
2. Apply or evaluate the intended modifiers. Normals, transforms, UVs and triangulation match what the game will use. High to low: use a cage or a controlled ray distance and isolate unrelated parts so they do not project onto each other.
3. Bake base colour without direct or indirect light unless the style wants it. Bake tangent normals, occlusion, roughness, metallic, emission and masks separately. For values with no bake type, route them through an emission node and restore the material afterwards.
4. Correct colour space per image, margin large enough for the mip levels, consistent UV registration. No transparent background baked into an opaque texture. Cutout alpha is kept and its edge colours are dilated.
5. Rebuild a portable Principled BSDF material from the baked maps, export, re-import. Compare with the source under several light directions and distances: seams, cage misses, inverted normals, compression.
6. Record the settings, source and output paths and anything that could not be baked.

The baked maps reproduce the look within the stated tolerance and survive export, with no projection artifact or missing map.

## Compression

1. Classify each texture: colour, normal, mask, alpha.
2. Choose a format the target supports for each class.
3. Generate mipmaps and compare the decoded result with the source.
4. Measure memory and check sampling in the game.

No objectionable block artifact and no lost alpha, and the format and memory actually used on the target are verified.

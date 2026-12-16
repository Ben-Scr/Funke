# Generating pixel-art candidates

1. Specify the exact logical canvas, the subject's bounds inside it, projection, facing, palette reference, light direction, anchor and background. Attach approved references through the tool's reference input.
2. Ask for deliberate square pixel clusters, hard edges and a limited palette. Exclude anti-aliasing, gradients, blur, sub-pixel marks and CRT effects unless they are part of the style. Ask for isolated assets or a regular sheet, not a finished mock-up.
3. Most generators cannot output native dimensions. Ask for a clean integer enlargement (for example a 32×32 canvas at 32× = 1024×1024) and record the actual output size. Never assume the requested grid was honoured.
4. Generate small batches from shared references. Compare silhouettes and cluster structure at target size. Reject perspective drift, fused objects, text, baked shadows that fight the game's lighting, and inconsistent pixel density.
5. Hand the candidate to grid recovery. If reconstruction destroys features, regenerate or repair by hand with approval. Programmatic placeholder art is not substituted silently.

Keep per candidate: the raw output, the prompt and references, a native-size preview and the approved processed version. If generation is required and unavailable, that is a blocker to report.

Brief template: `game-asset-pipeline` → `references/imagegen-prompts.md` (Pixel art).

# Glyph prewarming

`Graphics/Text/FontPrewarm.hpp` provides opt-in preparation of a known UTF-8 text
for an already loaded `FontHandle`. The handle identifies the baked size as well
as the slot generation. A request never retains a raw font pointer across frames.

```cpp
#include "Graphics/Text/FontPrewarm.hpp"

// Keep this request across loading-screen frames. Use the same font/size as the text.
Funke::FontPrewarm request(fontHandle, localizedText);
// Main/render thread, after the font has loaded:
request.Step(32, 1.0); // At most 32 decoded characters and about 1 ms per frame.
// Stop stepping when request.IsDone(); request.Cancel() abandons remaining work.
```

Each request accepts at most 1 MiB of input and visits at most 4,096 distinct
printable codepoints. Repeated characters and controls count against the per-step
decoding budget but do not cause repeated glyph requests. Invalid UTF-8 uses the
normal replacement character. `WasLimited()` reports the unique-character cap;
oversized input throws `std::length_error`. Zero/nonfinite/nonpositive budgets do
no work. A callback exception leaves the character pending.

Each character goes through `Font::PrewarmGlyph`: the glyph shaped text draws,
looked up by glyph index in the font that covers the character (a configured
fallback font included). Characters no font covers go through `GetGlyph`, as
shaping does. Glyphs, fallbacks, atlas pages and the per-font Unicode cache
limits are shared with rendering. The request enforces the FontManager atlas
budget after each step. An unloaded, evicted or replaced handle ends the request
with `WasInvalidated() == true`. Create a new request after changing the font,
baked size or language; cancellation retains already cached glyphs. A finished
request means its bounded input was processed, not that the font supports every
requested character or that cache pressure cannot evict it.

Use the baked size the renderer uses. UI text (a Text Renderer with a Rect
Transform) is baked at `FontSize` times the canvas scale, for example 32 × 0.667
on a 1280×720 window with a 1920×1080 reference size; world text at `FontSize`.
Prewarming another size fills a different font slot and saves nothing.

The time budget is cooperative: a single rasterization, atlas allocation or upload
cannot be interrupted and may exceed it. There are no background GPU calls and
no change to the ordinary lazy-loading default. The work moves to the prewarm
frames; it does not disappear.

Not covered: glyphs that only shaping produces (ligatures, Arabic joining forms,
contextual alternates) are rasterized when the text is first drawn. There is no
C# API yet.

## Console commands and counters

In Development and Debug builds, `text.prewarm [text]` prepares the text (or each
text's own) for every Text Renderer in the loaded scenes, hidden ones included,
at the size it is drawn with. `text.glyphs` prints the lazy glyph work so far over
all loaded fonts. `language <code>` switches the game language without saving it.
All three work in input scripts.

`Font::GetGlyphCacheStats()` and `FontManager::GetGlyphCacheTotals()` expose
cumulative lazy-miss rasterization attempts, uploaded glyphs and bytes, CPU
rasterization milliseconds and CPU upload-submission milliseconds. The latter
includes page allocation, row padding and submission, including unsuccessful
attempts. It is **not GPU execution time**. Initial font baking is excluded; stats
reset with the font/cache lifetime.

Per frame, the profiler modules `Text.GlyphRaster` and `Text.GlyphUpload` (CPU ms),
`Text.GlyphsUploaded` and `Text.AtlasUploadBytes` record the same work, and font
atlas uploads now count toward `GPU.TextureUploadBytes`. A `FUNKE_FRAME_TRACE`
capture lists them per frame ([performance runner notes](../../../scripts/benchmarks/performance/README.md)).

## Measurements

13 December 2026, Windows 11, Ryzen 9 7900X, Radeon RX 7800 XT (driver
32.0.32029.2010), Dawn Direct3D12, Release Runtime with profiler, 1280×720
background window, VSync off, fixed step 60. Harness:
[`scripts/benchmarks/glyph-prewarm`](../../../scripts/benchmarks/glyph-prewarm/README.md).
One UI text, font size 32 (baked at 21 px), IBM Plex Sans Condensed with
Microsoft YaHei and Arial as project fallback fonts. Its `LocalizedText` switches
from English to the measured language at frame 60. Polish needs Latin Extended
glyphs from the primary font; Russian and Japanese come from YaHei, Arabic from
Arial. "On" runs `text.prewarm` with the same text at frame 40.

Five rounds × 16 cases, one process each, order reversed every round. A is the
previous `FontPrewarm` (per-codepoint `GetGlyph`), B the current one; both are
frozen copies built from the same tree with the same console commands. The
machine ran other workloads, so wall times are given as minimum / median of 5
and the glyph counts and bytes (identical in every run) carry the comparison.
Steady frames took 0.28–0.44 ms (median per case).

| Language | Case | First-use frame, ms | Glyphs / bytes uploaded then | Prewarm frame, ms |
|---|---|---|---|---|
| Polish (9 glyphs) | off | 0.54 / 0.57 | 9 / 30,976 | – |
| | on, A | 0.67 / 0.70 | 9 / 30,976 again | 0.41 / 0.47 |
| | on, B | 0.45 / 0.60 | 0 / 0 | 0.42 / 0.49 |
| Russian (35) | off | 1.57 / 1.82 | 35 / 358,912 | – |
| | on, A | 0.79 / 0.86 | 35 / 96,768 again | 1.29 / 1.48 |
| | on, B | 0.58 / 0.68 | 0 / 0 | 1.25 / 1.39 |
| Japanese (67) | off | 1.99 / 2.24 | 67 / 512,768 | – |
| | on, A | 1.13 / 1.14 | 67 / 250,624 again | 1.82 / 1.90 |
| | on, B | 0.50 / 0.63 | 0 / 0 | 1.62 / 1.82 |
| Arabic (37) | off | 1.67 / 1.70 | 37 / 370,176 | – |
| | on, A | 0.92 / 0.98 | 37 / 108,032 again | 1.25 / 1.58 |
| | on, B | 0.78 / 0.96 | 23 / 63,744 | 1.31 / 1.45 |

"Off" rows are binary B; A's off runs matched (for example Japanese 1.84 / 2.09 ms,
67 glyphs). In the first fallback glyph's frame, a new 512×512 R8 atlas page
(262,144 bytes) is created and uploaded. Glyph upload submission took 0.86–1.07 ms
and rasterization 0.12–0.34 ms of the Russian, Japanese and Arabic spikes (medians).

- **A was ineffective.** Prewarming filled `GetGlyph`'s per-codepoint cache, but
  shaped text reads glyphs by index, so the first draw rasterized and uploaded
  every glyph a second time. Its smaller spike only came from the atlas page the
  prewarm had already created; atlas use doubled.
- **B removes the first-use work** for Polish, Russian and Japanese: no
  rasterization or upload in that frame, which stays within the steady range
  plus layout of the new text. The cost appears in the prewarm frame instead
  (`text.prewarm` itself: 0.11–0.12 ms Polish, 0.98–1.11 ms Russian, 1.32–1.53 ms
  Japanese, 0.97–1.19 ms Arabic).
- **Arabic** keeps 23 of its 37 first-use glyphs: joining forms that exist only
  after shaping. Prewarming the characters only covers their isolated forms (30 glyphs).
- **Cache:** switching back to English and to the language again (frame 130)
  uploaded 0 glyphs in all 80 runs, prewarmed or not.
- **GPU:** the text pass took 1.7–2.2 µs in the first-use frame and 1.6–1.8 µs in
  steady frames (median of per-frame GPU timestamps, resolution well below 1 µs).
  Atlas copies run through `Queue::WriteTexture`, outside any render pass, so
  pass timestamps cannot time them; the uploaded bytes above are the GPU-side
  measure.

Not measured: atlas-budget eviction and the 16 MiB per-font Unicode cap under
pressure, Vulkan/Metal, and other platforms.

The opt-in GPU test `GPU glyph prewarm fills the cache shaped text draws from`
(`FUNKE_TEST_RENDER_GPU=1`) prewarms Latin Extended, Cyrillic and kanji with a
CJK fallback font and checks that shaping the text afterwards rasterizes and
uploads nothing. It fails with the previous `GetGlyph` callback (17 glyphs
redone).

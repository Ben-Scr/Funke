# Glyph prewarm first-use benchmark

Measures the frame in which localized text first needs glyphs outside the initial atlas, with and without
`text.prewarm` beforehand. Results and method: [Glyph prewarming](../../../Github-Docs/Documentation/Engine-Core/Glyph-Prewarming.md#measurements).

```powershell
scripts\dev\Build.ps1 Engine,Runtime
# Freeze each binary under test under its own name (own log, unaffected by later builds).
python scripts\benchmarks\glyph-prewarm\GlyphPrewarm.py setup --runtime bin\Release-windows-x86_64\Funke-Runtime --name B
python scripts\benchmarks\glyph-prewarm\GlyphPrewarm.py matrix --binaries B --rounds 5   # A,B alternates two frozen copies
python scripts\benchmarks\glyph-prewarm\GlyphPrewarm.py analyze
```

The default output folder is `bin-int/_agent/GlyphPrewarm`. `setup` writes a throwaway project there: one UI
text with a `LocalizedText` key in five languages, and the Windows fonts Microsoft YaHei (CJK, Cyrillic) and Arial
(Arabic) copied in as project fallback fonts. Those copies are for local measurement only; never ship them.

Each run is one background, muted Runtime process with `--fixed-step=60`, `--prefs-profile=glyphprewarm` and a
`FUNKE_FRAME_TRACE` CSV. Its input script switches the language at frame 60, back to English at 100, and to the
language again at 130 (a cache hit); with prewarming on, `text.prewarm <text>` runs at frame 40. Order alternates
between rounds. Needs a Release build with the profiler (the trace and the `Text.*` / `GPU.*` modules).

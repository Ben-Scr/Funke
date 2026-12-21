# Font fallback families

In **Project Settings → Graphics → Font Fallbacks**, add font assets in lookup
order. The primary font on each Text Renderer remains unchanged. For a missing
Unicode codepoint, the engine tries the configured fallback fonts in order and
uses the first font containing that glyph. Then it tries the platform's own
fonts (see [System fonts](#system-fonts)). If all fonts lack it, the primary
font's existing replacement-character/`?` behavior applies.

The ordered `fontFallbackAssets` project setting stores stable font GUID strings.
Zero and duplicate GUIDs are ignored; at most 16 entries are retained. The list
is flat, so font-to-font recursion and cycles cannot be configured. Project
settings apply it through `FontManager::SetFallbackFonts`. Runtime changes made
directly through that native API do not themselves save the project file.
The existing project-GUID dependency scan includes these fonts in asset pruning.

## System fonts

The default font (IBM Plex Sans Condensed) has no Hebrew, Arabic or Indic
letters. With **System fonts** on (the default; `"fontSystemFallback": false`
in `project.json` turns it off, `FontManager::SetSystemFallbackEnabled` at run
time), characters no project font has come from fonts of the operating system,
read where the game runs. Funke never ships them.

| Platform | Fonts tried, in order |
|---|---|
| Windows | Segoe UI, Tahoma, Arial (Latin Extended, Greek, Cyrillic, Hebrew, Arabic), Nirmala UI (Indic), Leelawadee UI (Thai, Lao, Khmer), Ebrima (N'Ko, Ethiopic), Sylfaen (Georgian, Armenian) |
| Android | `/system/fonts`: Roboto, Noto Sans Hebrew, Noto Naskh Arabic (UI), Noto Sans Arabic, Noto Sans Devanagari, Noto Sans Thai, Noto Sans Georgian, Noto Sans Ethiopic |
| macOS, iOS | Arial, Arial Unicode and Tahoma where those files are readable (not verified yet) |
| Linux | DejaVu Sans, Noto Sans Hebrew, Noto Naskh/Sans Arabic and GNU FreeSans from the usual `/usr/share/fonts` folders (no fontconfig) |
| Web | A page cannot read font files: the browser draws these characters with its own fonts, one character at a time, so Hebrew reads but Arabic letters come out unjoined. For joined Arabic on the Web, add a font with the script to the project fallbacks (for example Rubik from `FunkeAssets/Fonts`, SIL OFL, copied into `Assets`). |

A system font is only opened for characters of these scripts. CJK and symbols
are not looked up there; emoji and pictographs (U+2000 and above) use the
platform's color emoji font as before. Each system font file is read once (a
small CPU copy answers which characters it has) and baked at the quantized size
of the text that needs it, like any fallback. It does not change the family's
line height. Fonts differ between devices, so a game that must look identical
everywhere lists its own fallback fonts or turns **System fonts** off. Text
shaped without a GPU atlas (tools, tests) uses the same system fonts for
shaping and measuring.

## Metrics, atlases and lifetime

Each glyph retains its selected font's atlas and UVs. Its advance, dimensions and
offsets are scaled to the primary font's pixel size. Kerning applies only when
both glyphs use the same font. Family ascent/descent/leading encompass the
configured fonts, so a fallback with larger metrics can increase line height
even for a line containing only primary-font glyphs. Measurement, text layout
and caret calculations use these same font APIs.

Fallback fonts are cached at the normal quantized bake sizes and retained by
ordinary font-manager usage. Loading/reloading/unloading fonts or changing the
family advances a revision, invalidating cached renderer layouts. The bounded
per-primary fallback-metric cache holds up to 65,536 glyph entries; ordinary glyph
atlas limits still apply. Exhausted caches use replacement glyphs.

Fallback loading and first-use glyph rasterization/upload can perform synchronous
work. Prepare representative text before an interactive scene when needed; see
[glyph prewarming](../Engine-Core/Glyph-Prewarming.md). Missing/unreadable font
assets are skipped. Ship font files under licenses that permit distribution.

This feature provides coverage selection. With the `Funke.TextShaping` module on,
characters taken from a fallback font are [shaped](Text-Shaping.md) with that font, so its ligatures, joining forms and
mark positioning apply. Bidirectional ordering runs over the whole text, across
fonts. Marks and joiners stay with their base letter's font when it has them, and
input fields edit [whole visible characters](Text-Shaping.md#characters-caret-and-deleting).
Color emoji and the system emoji fallback are described in [Text shaping](Text-Shaping.md#color-emoji).

## Verification boundary

The source-built Dawn Null resource test uses IBM Plex Sans Condensed and a CJK
system font to check Latin, Greek, Cyrillic and Chinese codepoints, a genuinely
missing codepoint, separate atlases, scaled advances, family metrics, mixed-font
kerning, plain/rich layout agreement, invalidation after unload and consistent replacement/kerning when the fallback-metric cache is exhausted. The fixture
can use `FUNKE_LOADING_CJK_FONT` instead of the Windows system font.

On Windows, the rebuilt editor displayed Latin, Greek, Cyrillic and Chinese text across three lines on a Radeon RX 7800 XT with both D3D12 and Vulkan. U+10FFFF displayed the replacement glyph. A Windows Development export from the local Launcher SDK preserved both font assets and rendered the same text. The older beta SDK at 67e570bf packaged the files but displayed replacement glyphs for the fallback characters. In a single-viewport test build, Project Settings found the fallback section by name, added a font through the picker and persisted the reordered GUIDs. The input field placed an inserted character between a Chinese and Cyrillic glyph after keyboard navigation. Replacing the CJK font with Plex while the editor was running switched the text to replacement characters. Restoring the font restored the glyphs. An unknown GUID ahead of the CJK font was skipped. Other target platforms still need verification.

### Linux, Android and Web checks on 2 December 2026

The Linux x64 editor and Development player from the SDK at `90ae06e3` rendered Latin, Greek, Cyrillic and Chinese text over three lines, followed by the replacement for U+10FFFF. The first fallback GUID was deliberately absent. The editor accepted an X between 中 and Ж after Home and two Right presses. Replacing the CJK font with Plex in the running editor changed the displayed glyphs. Restoring the original file reproduced the original text region pixel for pixel. The Project Settings picker added Plex after Cjk. Moving Plex up persisted GUIDs 999999999, 10582 and 10581 in that order. The test ran under Ubuntu 26.04 on WSL2, X11 and Mesa llvmpipe Vulkan. [Linux SDK build](https://github.com/Ben-Scr/Funke/actions/runs/45887528025/job/140143119487)

A Development APK displayed the same mixed-script text, wrap and replacement on a physical Pixel 9a running Android 17 with Mali-G715 Vulkan. The local screenshots are in `artifacts/backlog-20261202/font-linux/` and `artifacts/backlog-20261202/font-android.png`.

A native-only Web export built with Emscripten 5.0.6 rendered the same mixed text, wrapping and replacement in Edge 158 using WebGPU on the Radeon RX 7800 XT.

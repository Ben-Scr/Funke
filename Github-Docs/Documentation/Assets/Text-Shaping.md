# Text shaping

Text Renderers, UI text and input fields shape their text with [HarfBuzz](https://github.com/harfbuzz/harfbuzz) before laying it out. Shaping turns a string of characters into the glyphs a font actually wants to show, using the font's OpenType tables:

- **Ligatures:** `fi`, `fl`, `ffi` become one glyph in fonts that have them (the bundled IBM Plex Sans Condensed does).
- **Kerning:** pairs such as `AV` move closer, from the font's kerning data.
- **Contextual forms:** Arabic letters join and take their initial, medial, final or isolated form; other scripts that need contextual forms get them too.
- **Mark positioning:** combining accents (`e` + U+0301), Hebrew points and Arabic vowel marks sit on the letter they belong to.

Shaping is the engine module `Funke.TextShaping`. Projects created before December 13, 2026 (project format 3 and older) keep it on; **new projects start with it off**. Turn it on in **Package Manager › Engine Modules** or with `funke package add Funke.TextShaping` when the game shows Arabic, Hebrew, Indic, Thai or other scripts that need shaping, right-to-left text, or relies on ligatures. With it on, every Text Renderer shapes its text, plain and rich text alike, with whatever features its font provides. A font without OpenType tables still lays out character by character.

## Without Funke.TextShaping

Text is laid out one glyph per character, left to right, in the order it is written:

- Kerning and [font fallbacks](Font-Fallbacks.md) still work, and so do grapheme-aware wrapping and caret movement.
- There are no ligatures, no Arabic joining forms, no reordering for Indic scripts and no mark positioning.
- The bidirectional algorithm does not run; **Direction › Right to Left** has no effect.
- The first text that needs shaping logs a warning naming the module.

With shaping disabled, desktop exports request a `-notextshaping` runtime variant. Android, iOS and Web builders also exclude HarfBuzz and SheenBidi from the player and keep separate build caches for the two settings. Older platform requests without `textShaping` keep both libraries. The editor follows the project's setting, so the Game View shows what the game will show.

## What uses the shaped text

Drawing, measuring, Auto Size, word and character wrapping, the input field's caret and selection, and click-to-place-caret all read the same shaped result. A measured width is therefore exactly what is drawn.

- **Clusters:** shaping groups characters that belong together into a cluster, for example a ligature or a letter with its marks. Wrapping never splits a cluster, and Letter Spacing goes between clusters, so a ligature counts as one character.
- **Caret inside a ligature:** the caret can stop between the characters of a ligature. The ligature's width is shared evenly among its characters.
- **Fallback fonts and marks:** a combining mark, ZWJ or variation selector is shaped with the font of the letter it belongs to whenever that font has it, so the font's own mark positioning places it.
- **Rich text:** shaped as one plain string with the tags removed, so a ligature or an Arabic word stays joined across a `<color>` tag. A cluster takes the style (size, color, bold, italic) of its first character.
- **Fallback fonts:** characters the Text Renderer's font lacks are shaped with the [fallback font](Font-Fallbacks.md) that has them. Text is split into runs of one font and one script, and each run is shaped on its own.

## Characters, caret and deleting

Input fields edit whole visible characters. A visible character is an extended grapheme cluster as defined by the Unicode text segmentation rules ([UAX #29](https://www.unicode.org/reports/tr29/), Unicode 17.0.0):

| Text | Characters for the caret |
|---|---|
| `é` typed as one character, or `e` + combining acute (U+0301) | 1 |
| A letter with several combining marks, such as `a` + acute + dot below | 1 |
| An emoji outside the Basic Multilingual Plane, such as U+1F600 | 1 |
| An emoji ZWJ sequence (man, ZWJ, woman, ZWJ, girl), also when it is drawn as separate glyphs | 1 |
| A flag made of two regional indicators | 1 (two flags in a row are 2) |
| A Hangul syllable written as conjoining jamo, a Devanagari conjunct such as क्षि | 1 |
| `\r\n` | 1 |

- Left and Right, Backspace and Delete move over or remove a whole character. Clicks, dragging and Up/Down never place the caret inside one.
- Character wrapping never breaks a line inside one.
- A ligature such as `fi` is two characters, so the caret can still stop inside it.
- The stored text is never normalized: what is typed or pasted is kept byte for byte, decomposed accents included.
- Secret input fields show one `*` per character.
- **Character Limit** still counts Unicode code points, so a combining accent or each part of a ZWJ sequence counts towards it.

The break rules come from a table generated from the Unicode Character Database with `scripts/unicode/generate_grapheme_break.py` and are checked against all of Unicode's `GraphemeBreakTest.txt` cases in the engine tests. To move to a newer Unicode version, download that version's files from unicode.org and rerun the script (usage in its header).

## Bidirectional text

Text that mixes right-to-left scripts (Arabic, Hebrew) with left-to-right text (Latin, numbers) is ordered with the Unicode Bidirectional Algorithm ([SheenBidi](https://github.com/Tehreer/SheenBidi)):

- Numbers inside Arabic or Hebrew text stay left to right: `بب 12` shows `12` at the left end, read before the Arabic word.
- Punctuation and spaces take the direction of the text around them. At the end of a paragraph they go to the paragraph's end, which is the left edge in a right-to-left paragraph.
- Each line break (`\n`) starts a new paragraph with its own direction. Word and character wrapping keep the direction of the paragraph they wrap.
- Unicode direction marks and embeddings (U+200E, U+200F, U+202A to U+202E, U+2066 to U+2069) are honored.

The Text Renderer's **Direction** sets the base direction of each paragraph:

| Direction | Base direction |
|---|---|
| Auto (default) | From the paragraph's first strong letter. Arabic or Hebrew first means right to left, Latin first or no letters means left to right. |
| Left To Right | Always left to right. |
| Right To Left | Always right to left, also for Latin-only text. `ab!` shows as `!ab`. |

**Alignment** does not follow the direction. Set the Text Renderer's Alignment to Right for right-to-left paragraphs.

In input fields the caret, the selection and click-to-place-caret follow the drawn order: the caret before an Arabic letter sits at its right edge, and a selection across a direction change can show as several highlighted pieces. Up and Down keep the caret's on-screen column. Left and Right move through the text in string order (backward and forward), not by screen side.

## Fonts

- **IBM Plex Sans Condensed** (the engine default): Latin with ligatures, kerning and combining marks.
- **Rubik** (bundled): Latin, Cyrillic, Hebrew and Arabic with joining forms, ligatures and mark positioning.
- For other scripts, assign a font that covers them or add one as a [fallback font](Font-Fallbacks.md). Shaping can only use the forms and features the font contains.

## Performance

- Shaped results are cached per font, size and direction (512 strings each); repeating text costs a lookup.
- Text that is only ASCII skips the bidi algorithm unless its Direction is Right To Left.
- Glyphs that only shaping produces (ligatures, contextual forms) are rasterized on first use, like other glyphs outside Latin-1. [Glyph prewarming](../Engine-Core/Glyph-Prewarming.md) prepares characters, not these extra forms. To have them ready, show the text once beforehand, for example on a loading screen.

## Limits

- Left and Right arrow keys move in string order (one visible character at a time), not visually, in right-to-left text.
- Backspace always removes the whole character. There is no platform-style option to remove only the last accent of a decomposed character.
- The C# `TextRenderer` has no `Direction` property yet. Set it in the Inspector or the scene file.
- OpenType features can't be switched per text yet. Ligatures and other default features are always on when the font has them.
- Color emoji are drawn in color from color-outline (COLR) fonts, see [Color emoji](#color-emoji). Bitmap emoji fonts (CBDT, sbix, such as Apple Color Emoji) are not supported.
- Line breaking happens at spaces (Word wrap) or anywhere between clusters (Character wrap). There are no Unicode line-break rules, so Chinese and Japanese text needs Character wrap.

## Color emoji

With `Funke.TextShaping` on, glyphs from fonts with color tables (COLR v0 layers or COLR v1 paint graphs with gradients) are painted in their own colors on RGBA atlas pages. Emoji sequences shape as usual: skin tones, ZWJ families and the emoji variation selector (U+FE0F) give one glyph.

Characters that neither the text's font nor the project's [font fallbacks](Font-Fallbacks.md) contain come from the system emoji font as a last resort: Segoe UI Emoji on Windows and Noto Color Emoji on Android. It is read from the device and not shipped with the game, and it does not change line height. On the Web the browser draws these characters with the visitor's own system fonts (color emoji included), one whole grapheme at a time, so ZWJ sequences and flags stay one picture; nothing extra is downloaded, and how they look depends on the visitor's system. Other platforms have no system fallback; add a COLR emoji font, such as Noto Color Emoji (SIL Open Font License), to the font fallbacks there or to make emoji look the same everywhere.

Segoe UI Emoji has no country flags, so Windows shows a flag's two letters (`DE`); add a font with flags to the fallbacks if you need them.

Emoji are rasterized per font and pixel size and stay sharp at every size. They need four bytes per pixel instead of one. Each font and size may use 16 MB for glyphs added at run time; after that further new characters are treated as missing and a warning is logged. Large emoji fill it fastest, so prefer a few sizes when a text shows many different ones.

Text tint does not recolor emoji. Outlines and shadows of a text are drawn around an emoji's shape in the effect color.

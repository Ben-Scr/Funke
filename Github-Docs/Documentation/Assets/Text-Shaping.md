# Text shaping

Text Renderers, UI text and input fields shape their text with [HarfBuzz](https://github.com/harfbuzz/harfbuzz) before laying it out. Shaping turns a string of characters into the glyphs a font actually wants to show, using the font's OpenType tables:

- **Ligatures:** `fi`, `fl`, `ffi` become one glyph in fonts that have them (the bundled IBM Plex Sans Condensed does).
- **Kerning:** pairs such as `AV` move closer, from the font's kerning data.
- **Contextual forms:** Arabic letters join and take their initial, medial, final or isolated form; other scripts that need contextual forms get them too.
- **Mark positioning:** combining accents (`e` + U+0301), Hebrew points and Arabic vowel marks sit on the letter they belong to.

Shaping is the engine module `Funke.TextShaping`. Projects created before December 13, 2026 (project format 3 and older) keep it on; **new projects start with it off**. Turn it on in **Package Manager › Engine Modules** or with `funke package add Funke.TextShaping` when the game shows Arabic, Hebrew, Indic, Thai or other scripts that need shaping, right-to-left text, or relies on ligatures. With it on, every Text Renderer shapes its text, plain and rich text alike, with whatever features its font provides. A font without OpenType tables still lays out character by character.

## Without Funke.TextShaping

Text is laid out one glyph per character, left to right, in the order it is written:

- Kerning and [font fallbacks](Font-Fallbacks.md) still work.
- There are no ligatures, no Arabic joining forms, no reordering for Indic scripts and no mark positioning.
- The bidirectional algorithm does not run; **Direction › Right to Left** has no effect.
- The first text that needs shaping logs a warning naming the module.

Exports leave HarfBuzz and SheenBidi out of desktop builds (`-notextshaping` runtime variants), about 1.2 MB less engine code. Android, iOS and Web builds keep the code compiled but do not use it. The editor follows the project's setting, so the Game View shows what the game will show.

## What uses the shaped text

Drawing, measuring, Auto Size, word and character wrapping, the input field's caret and selection, and click-to-place-caret all read the same shaped result. A measured width is therefore exactly what is drawn.

- **Clusters:** shaping groups characters that belong together into a cluster, for example a ligature or a letter with its marks. Wrapping never splits a cluster, and Letter Spacing goes between clusters, so a ligature counts as one character.
- **Caret inside a ligature:** the caret can stop between the characters of a ligature. The ligature's width is shared evenly among its characters.
- **Rich text:** shaped as one plain string with the tags removed, so a ligature or an Arabic word stays joined across a `<color>` tag. A cluster takes the style (size, color, bold, italic) of its first character.
- **Fallback fonts:** characters the Text Renderer's font lacks are shaped with the [fallback font](Font-Fallbacks.md) that has them. Text is split into runs of one font and one script, and each run is shaped on its own.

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

- No grapheme-aware caret movement. A combining mark is still its own caret stop. Left and Right arrow keys move in string order, not visually, in right-to-left text.
- The C# `TextRenderer` has no `Direction` property yet. Set it in the Inspector or the scene file.
- OpenType features can't be switched per text yet. Ligatures and other default features are always on when the font has them.
- Color emoji are not drawn in color.
- Line breaking happens at spaces (Word wrap) or anywhere between clusters (Character wrap). There are no Unicode line-break rules, so Chinese and Japanese text needs Character wrap.

# Bundled Font Licenses

Funke ships IBM Plex Sans Condensed Regular as its default font.

## SIL Open Font License 1.1

The font's embedded metadata identifies the SIL Open Font License,
Version 1.1. The full license text is in [OFL-1.1.txt](OFL-1.1.txt).

| Font file | Copyright | Source |
|---|---|---|
| `IBMPlexSansCondensed-Regular.ttf` | Copyright 2019 IBM Corp. All rights reserved. IBM Plex(R) is a trademark of IBM Corp. | [IBM Plex](https://github.com/IBM/plex) |

## Rubik

Rubik is bundled as upright and italic variable fonts (weight 300–900).
The original copyright notice and license are in [OFL-Rubik.txt](OFL-Rubik.txt).

| Font file | Copyright | Source |
|---|---|---|
| `Rubik-Variable.ttf` | Copyright 2015 The Rubik Project Authors | [Google Fonts — Rubik](https://github.com/google/fonts/tree/main/ofl/rubik), upstream `Rubik[wght].ttf` |
| `Rubik-Italic-Variable.ttf` | Copyright 2015 The Rubik Project Authors | [Google Fonts — Rubik](https://github.com/google/fonts/tree/main/ofl/rubik), upstream `Rubik-Italic[wght].ttf` |

## Noto Sans CJK

Noto Sans CJK is not bundled. When a CJK language is first used, the editor downloads `NotoSansCJK-Regular.ttc` (Version 2.004, SHA-256 `b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a`) from the `fonts-v1` release of the Funke Asset Library. A game export includes it only if the file is present in `FunkeAssets/Fonts/NotoSansCJK/`. The license text is in [OFL-NotoSansCJK.txt](OFL-NotoSansCJK.txt).

| Font file | Copyright | Source |
|---|---|---|
| `NotoSansCJK-Regular.ttc` | © 2014-2021 Adobe (http://www.adobe.com/). Noto is a trademark of Google Inc. | [notofonts/noto-cjk](https://github.com/notofonts/noto-cjk), `Sans/LICENSE` |

The license files named above are next to the fonts in `FunkeAssets/Fonts/` and are also copied to `Licenses/Fonts/` in the SDK, both runtimes and exported games.

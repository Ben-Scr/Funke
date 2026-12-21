---
name: funke-component-localization
description: "Translate a Funke game: Assets/Localization/<code>.json string tables, the LocalizedText and LocalizedUI components in scene and prefab JSON, switching languages at runtime, number and placeholder formatting with Localization.Format, and fonts that cover every language's glyphs. Use when adding languages, making labels, buttons, dropdowns or placeholders translatable, building a language picker, or when text shows raw keys, stays in one language or renders boxes."
---

# Localization

Every player-visible string lives in a string table under a key; scenes and scripts refer to the key. Two components display keys without code, and `Localization` in C# covers everything procedural. Exact component keys: `funke schema scene`. Full reference: `Github-Docs/Documentation/Engine-Core/Localization.md`.

## String tables

One file per language in `Assets/Localization/` (only `*.json` directly in that folder):

```json
{
  "meta": { "code": "de", "displayName": "Deutsch" },
  "strings": {
    "menu.title": "Wähle ein Level",
    "menu.play": "Spielen",
    "hud.score": "Punkte: {0:N0}",
    "opt.easy": "Leicht"
  }
}
```

- `meta.code` names the language (else the file name); `displayName` is what a picker shows. `en.json` is the fallback when it exists, otherwise the first language by code.
- Lookup: current language → fallback → the key itself (logged once, tag `Localization`). A raw key on screen means it is missing from both.
- Keys are dotted, grouped by screen or feature (`menu.*`, `hud.*`, `shop.item.sword.name`), never the English sentence itself. Keep the same key set in every file; `en.json` is the canonical list.
- Placeholders are .NET composite format: `{0}`, `{0:N0}`, `{1:0.0}`, `{{` for a literal brace. Word order is the translator's: `"{0} von {1}"` vs `"{0} of {1}"`. Do not build sentences by concatenating translated fragments.
- Files load with the project in editor, game and `funke.exe`, always ship in builds, and reload in the editor when saved (also during Play).
- Edit them in the **String Tables** editor window (`Github-Docs/Documentation/Editor/String-Tables.md`) or by hand.

## Which language the game starts in

1. The player's earlier choice via `Localization.SetLanguage` (PlayerPrefs key `Funke.Language`).
2. Otherwise the OS language when the game has it (`de` for `de-AT`, regional variants too).
3. Otherwise the fallback.

Test runs (`Run.ps1 -App Runtime`) use the `agent` prefs profile, so a test that switches language changes the next test's start language, not the player's. On a German Windows a fresh profile starts in `de` (verified).

## LocalizedText: static labels

On the entity that has the `TextRenderer` (not added by itself on load):

```json
{ "uuid": "6000000000000000004", "name": "Title", "parentUuid": "<TopBar uuid>",
  "RectTransform2D": { "fillParent": true },
  "TextRenderer": { "text": "Choose a level", "fontSize": 60, "alignment": 1, "valign": 1 },
  "LocalizedText": { "key": "menu.title" } }
```

- During Play and in builds the text becomes the translation and follows every language switch. Outside Play the authored `text` stays (keep it as the English placeholder so the scene reads well in the editor); the Game View's **Language Preview** shows translations without saving them.
- A script may set the text; it stays until the key or the language changes. A label a script fills every time (score, names) should not carry `LocalizedText`; the script uses `Localization.Format`.
- Change the key from C#: `GetComponent<LocalizedText>()!.Key = "menu.continue";`.

## LocalizedUI: widget labels, dropdown options, placeholders

| Key | Meaning |
|---|---|
| `labelEntity` | uuid string of the TextRenderer to drive (a button's `Label` child); `"0"`/unset = the widget entity itself |
| `labelKey` | key for that label |
| `optionKeys` | array, index-aligned with `Dropdown.options`; an empty or missing entry keeps that option literal |
| `placeholderKey` | key for an `InputField`'s placeholder (shown while empty and unfocused) |

The authored label, `options` and `placeholder` stay the source values; LocalizedUI only overrides the display, never `selectedIndex` and never text the player typed. It has no C# class: use it from scene data, or call `Localization.Get` in a script. If one TextRenderer has both, LocalizedUI wins; use one owner per text.

Put LocalizedUI in the **button prefab** and set only the key per instance (verified). In `Button.prefab`, on the root entity whose label child has template uuid `1002`:

```json
"LocalizedUI": { "labelEntity": "1002", "labelKey": "" }
```

Each scene instance:

```json
{ "Origin": "Prefab", "PrefabGUID": "<Button.prefab GUID>", "uuid": "6000000000000000041", "name": "PlayButton",
  "parentUuid": "<BottomBar uuid>",
  "Overrides": { "LocalizedUI.labelKey": "menu.play",
                 "Button.onClick": [ { "entity": "<MainMenu uuid>", "class": "MainMenu", "method": "Play",
                                       "enabled": true, "argKind": 0, "argValue": "" } ] } }
```

Dropdown: `"Dropdown": { "options": ["Easy", "Hard"] }, "LocalizedUI": { "optionKeys": ["opt.easy", "opt.hard"] }`.

## C# (`using Funke;`)

```csharp
// Display only: re-renders when the language changes.
public class ScoreLabel : EntityScript
{
    public int Score;
    private TextRenderer? m_Text;

    public override void OnEnable()
    {
        m_Text = GetComponent<TextRenderer>();
        Localization.LanguageChanged += Refresh;
        Refresh();
    }

    public override void OnDisable() => Localization.LanguageChanged -= Refresh;

    private void Refresh()
    {
        if (m_Text != null) m_Text.Text = Localization.Format("hud.score", Score);
    }
}
```

| Member | |
|---|---|
| `Get(key)`, `Has(key)` | translation; `Has` checks current + fallback |
| `Format(key, args…)` | `Get` + composite formatting with `Culture`: `{0:N0}` of 12345 gave `Punkte: 12.345` in `de` and `Score: 12,345` in `en` (verified) |
| `SetLanguage(code)` | switches at once, saves the choice; `false` for a language the game lacks |
| `CurrentLanguage`, `FallbackLanguage`, `SystemLanguage`, `AvailableLanguages` (`LanguageInfo.Code`, `.DisplayName`), `Culture` | |
| `LanguageChanged` | after a switch or a reload of the files; unsubscribe in `OnDisable` |

`Culture` is invariant where .NET does not know the code (and on players without culture data); format dates by hand there and check number output on the device.

A language picker: one button prefab per `AvailableLanguages` entry instantiated into a layout group, or fixed buttons whose `onClick` calls a public `SetLanguage(string)` with `"argKind": 5, "argValue": "de"`. Show each language in its own name (`DisplayName`), not translated.

## Fonts and glyphs

- Text renders from its `TextRenderer` `fontAsset` (GUID string; omitted = the project's default font, `defaultFontAsset` in `project.json`). Glyphs load on demand.
- The bundled IBM Plex font covers Latin Extended (ä ö ü ß é ł … verified). Greek, Cyrillic, CJK, Arabic and others need a font that contains them.
- Add such fonts as **font fallbacks**: Project Settings → Graphics → Font Fallbacks, stored as `"fontFallbackAssets": ["<font GUID>", …]` in `project.json` (up to 16, in lookup order). A character missing in the label's font comes from the first fallback that has it, then from the platform's own fonts (Segoe UI/Tahoma on Windows, Noto on Android: Hebrew, Arabic, Greek, Cyrillic, Indic, Thai; not CJK, not on the Web, where Arabic comes out unjoined); with none it renders as the replacement glyph or `?`. List your own fallback fonts for the same look everywhere; `"fontSystemFallback": false` turns the system fonts off. See `Github-Docs/Documentation/Assets/Font-Fallbacks.md`.
- Right-to-left text: the `Funke.TextShaping` module shapes and orders it; set `"alignment": 2` (Right) yourself, `direction` 0 Auto / 1 LTR / 2 RTL on the `TextRenderer`.
- Large CJK fonts rasterize glyphs on first use; a long first screen of new characters can hitch (native prewarming: `Github-Docs/Documentation/Engine-Core/Glyph-Prewarming.md`).
- Ship only fonts whose licence allows redistribution.

## Layout for translations

German and French run 20–40 % longer than English. Give labels room: wrapped text (`wrapMode` 1) with a `WidthConstraint`, buttons sized for the longest language, `autoSize` chips in a layout group (`funke-component-ui-layout`). Never bake text into images. Check every screen in the longest language and in the one with the tallest glyphs.

## Common mistakes

| Wrong | Right |
|---|---|
| `LocalizedText` without a `TextRenderer` on the same entity | both on the label entity (`funke validate` reports it) |
| `"LocalizedText": { "textKey": … }` / `"localizationKey"` | `"key"` |
| `"LocalizedUI": { "options": […] }`, `"placeholderText"` | `optionKeys`, `placeholderKey` |
| English sentence as key, or keys only in `de.json` | dotted keys, complete `en.json` |
| Label text set once in `OnStart` from `Get` | `LocalizedText`, or refresh on `LanguageChanged` |
| String concatenation of translated parts | one key with `{0}` placeholders |
| A language without a covering font | add a fallback font, look at the result |
| `new CultureInfo("de-DE")` in game code | `Localization.Culture` / `Localization.Format` |

## Verify

1. `funke validate`: invalid language files, keys missing from the fallback (errors), untranslated or orphan keys (warnings).
2. Look at each language: in the editor with Language Preview, or in the game by binding a language button and driving it from an input script (`Run.ps1 -App Runtime -Project <dir> -InputScript <json>`, a `mouse` click on the button, then a `screenshot` step).
3. Read the log for `Localization` warnings (missing keys).

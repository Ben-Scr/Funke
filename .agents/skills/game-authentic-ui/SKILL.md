---
name: game-authentic-ui
description: "Decide what a game's HUD, menus and overlays show and make them belong to the game: remove prototype clutter, permanent control legends, debug values and generic dashboard styling while keeping usability and accessibility. Use before designing, redesigning or polishing any player-facing UI, and when a UI looks like a debug panel or a website."
---

# Authentic game UI

The interface belongs to the game. It is not a debug overlay, a tutorial poster, a web dashboard or a showcase mock-up. Gameplay, hierarchy and one visual identity come before filling empty space. Minimal is not always right: strategy and simulation games need dense information.

Inputs: genre, core loop, camera, art direction, target devices, existing UI, input modes, accessibility needs and real gameplay to look at. Study comparable games for how they rank information, not to copy their art or layouts.

## Information contract (before any layout)

For every element write: the screen, the player decision it supports, where the data comes from, how urgent it is, when it appears, when it hides, placement, priority, input mode and the accessible alternative. Then classify it:

- **Persistent:** needed repeatedly or urgently during normal play, such as health or ammunition where relevant. Hide a full bar only when that does not cost awareness.
- **Contextual:** an interaction prompt at an eligible target, a warning, a pickup notice, action feedback. Gone when the context ends; repeats are merged.
- **On demand:** detailed stats, recipes, the controls reference, map, quest log, inventory.
- **Onboarding only:** one relevant action at a time, dismissed by doing it, remembered, replayable from help. Movement, look, jump, sprint and reload instructions are never permanent by default; players who want persistent hints can turn them on.
- **Developer only:** frame rate, coordinates, seed, entity counts, collision bounds, test controls and logs sit behind an explicit debug setting and are off in the shipped UI. A performance overlay the player asks for is fine.

An element with no concrete player purpose is removed. Do not invent metrics, objectives, resources, labels or features to fill a layout.

Touch controls are inputs, not instructions, and stay on touch devices. Prompts and glyphs follow the active device. Controller navigation, remapping and assistive cues stay.

## Visual direction

- One clear focus per screen, supporting information around it, and deliberate empty space. Aiming, traversal, attack telegraphs and important world objects stay uncovered.
- Type scale, spacing, icon language, colour meaning and materials come from the art bible. Icons are recognizable and get a label where ambiguous.
- Artwork is modular and scalable (`game-ui-assets`). Live text, numbers and state are never baked into images.

Avoid unless the game's identity calls for it: SaaS-dashboard layouts, rows of identical rounded cards, decorative badges, gratuitous gradients and glass, redundant section headings, oversized labels, fake telemetry, marketing copy, the same panel style for everything. Do not swap a meaningful label for a cryptic icon to save space.

## By screen

- **Main menu:** the game's identity and the real primary actions (continue, new game, play), settings, and exit where the platform has one. No feature cards, fake statistics or promotional filler. Unavailable actions are omitted or disabled with a reason.
- **HUD:** keep the view of the game. Group related resources. No control legend, duplicated value or redundant heading. Urgent states show reliably, also during transitions.
- **Inventory and crafting:** the grid, the selection, quantities and what can be done with the item. Comparisons and recipes on demand.
- **Pause and settings:** clear navigation, real settings with current values, apply and cancel where needed. The controls reference lives here or in help.
- **Death and results:** the outcome and the next meaningful action, with only relevant statistics.
- **Strategy and simulation:** density is valid when each element supports a decision. Group, disclose progressively and prioritize.

## Workflow

1. Capture the current screens. List every visible element and classify it.
2. Remove or relocate what is redundant. Keep approved features and accessibility. Define HUD visibility rules and a screen map before making art.
3. Build one representative screen over the real game camera with real data and input. Judge it at gameplay scale, not in a mock-up.
4. Implement reusable components with their own assets, state and hit areas. Check safe areas, localization, text scaling, focus, contrast and switching input device.
5. Capture normal play, the first session, a contextual interaction, an urgent state, pause, inventory and a returning player. Compare before and after for clutter, occlusion and readability.
6. Confirm that hidden information can still be found and that nothing a decision depends on was removed.

## Done when

- Every visible element has a written purpose and visibility rule. No placeholder and no invented data.
- No permanent basic-control overlay in normal play, apart from explicit accessibility or user requests and functional touch inputs.
- No debug information in the default release UI.
- Contextual prompts disappear when no longer relevant; onboarding can be dismissed and replayed.
- The look matches the art direction.
- Critical information stays readable and accessible; nothing essential was removed for looks.
- Runtime screenshots and interaction tests cover the applicable states and input modes, with no clipping and no covered gameplay.

Report what was removed or moved and why, which exceptions were kept, and the screenshots. An attractive mock-up proves nothing about the UI in play.

## In Funke

`funke-game-ui` applies the same principles to Funke projects ("Make the UI belong to the game", "Keep unnecessary information out of the UI") and has the widget reference. Record the HUD mappings in `Design/DesignLanguage.md`. Engine statistics and log overlays are absent from Release builds; keep the game's own debug text behind a `[DevCommand]` toggle.

## Related skills

`game-ui-ux`, `game-ui-assets`, `game-ui-animation`, `game-onboarding`, `game-accessibility`, `game-art-direction`, `game-visual-critique`.

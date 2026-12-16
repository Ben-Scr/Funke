---
name: game-narrative
description: "Design interactive narrative: story structure tied to gameplay, quests and objectives with robust state, and branching dialogue. Use when writing a game's story, adding quests or missions, building a dialogue system, or fixing quests that break, soft-lock or contradict each other."
---

# Narrative, quests and dialogue

## Story

1. Define the premise, the themes and how much the player decides.
2. Map story beats to gameplay and world state: what the player does, what changes.
3. Track what each character knows, so no one refers to something they have not seen.
4. Test alternate paths and pacing.

No two reachable story states contradict each other, and story never blocks required progression.

## Quests

1. Per quest: prerequisites, objectives, rewards, fail states.
2. Model branching and cancellation as an explicit state graph.
3. Test doing things out of order and reloading a save at every stage.
4. Provide recovery when a needed NPC or item is gone.

Every required objective is reachable, no reward is granted twice, and the journal shows the actual state.

## Dialogue

1. Define each speaker's voice and the conditions under which lines appear.
2. Keep text separate from logic, with every line addressable for localization.
3. Handle skipping, interruption and returning to a conversation already had.
4. Validate the graph: no dead end without an exit, and a fallback line where conditions can all fail.

Subtitles and choices stay readable at the smallest supported text size.

## In Funke

- Quest and dialogue content: Data Assets (`funke-make-a-game` → `references/data-driven.md`). Player-facing text goes through `Localization.Get/Format` with keys in `Assets/Localization/<lang>.json`.
- Quest state is part of the save object (`SaveData.Save<T>`); see `game-persistence` for versioning.
- A `[DevCommand]` per quest stage (`quest.set <id> <stage>`) makes every branch reachable in a test.

## Related skills

`game-design`, `game-world-design`, `game-environment-art` (storytelling through space), `game-accessibility` (localization), `game-persistence`.

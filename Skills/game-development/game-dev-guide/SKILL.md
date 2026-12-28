---
name: game-dev-guide
description: "Entry point for broad or cross-discipline game work: creating a game, a large feature, a review or a polish pass that touches several of design, art, code, audio and testing. Picks the specialist game-* skills to load and sets the shared working rules."
---

# Game development

Start here when a task spans more than one discipline. For a narrow task, load the matching specialist directly.

## Workflow

1. Read the request, the project and its conventions. Write down scope, target platforms, risks and what "done" means before editing.
2. Pick the specialists from the table. Load only what the task needs; a one-line fix needs none of them.
3. Take a baseline: build, run, screenshot. For a new game, fix the core loop and the art direction before adding content. For an existing game, keep approved design and unrelated work as they are.
4. Build one small vertical slice, verify it in the running game, then widen. Ask before a change that alters scope or approved design.
5. Verify with `game-testing`. Use `game-performance` when the change touches frame time, memory or loading, and `game-polish` for release or broad quality passes.
6. Report what changed, what was checked and how, what failed and what could not be checked.

## Working rules (apply to every game-* skill)

- **Evidence over intent.** A successful build proves that the code compiles. It does not prove gameplay, visual quality or fun. Judge those from the running game.
- **Three states.** Each acceptance check ends as PASS, FAIL or NOT VERIFIED. A check that could not run is NOT VERIFIED, with the reason and its impact.
- **Never invent.** No made-up measurements, screenshots, player feedback, licences, tool access or engine APIs.
- **Keep sources.** Raw references and generated originals stay untouched; derived files go next to them. Do not overwrite or revert work that is not yours.
- **Small before many.** One representative asset, level or mechanic is approved before a batch is produced.
- **Bounded retries.** After three failed attempts at the same step, stop, report the defect and offer alternatives.
- **Placeholders are labelled.** Greybox art and stub content are named as such and never reported as final.

## Skill map

| Area | Skill | Covers |
|---|---|---|
| Planning | `game-production` | scope, milestones, vertical slice, iteration cycles, acceptance gates, defect log |
| | `game-creative-direction` | pillars, anti-goals, content that earns its place |
| Design | `game-design` | core loop, mechanics, progression, inventory and crafting, world simulation |
| | `game-genres` | survival, FPS, roguelike, platformer, RPG, strategy, sandbox, simulation |
| | `game-balancing` | difficulty, economy, tuning |
| | `game-fun-evaluation` | "is it fun?", human playtests |
| | `game-narrative` | story, quests, dialogue |
| | `game-onboarding` | first session, tutorials |
| Play | `game-feel` | controls, input, feedback, impact, haptics |
| | `game-camera` | follow, framing, shake |
| | `game-combat` | attack phases, hit rules, counterplay |
| | `game-ai` | NPC behaviour, pathfinding |
| | `game-physics` | fixed step, collision, destruction |
| World | `game-world-design` | levels, biomes, exploration |
| | `game-procedural-generation` | seeds, chunks, placement, dungeons, terrain, streaming |
| | `game-environment-art` | environments, atmosphere, storytelling through space |
| Visuals | `game-visual-quality` | reference fidelity, composition, the screenshot loop |
| | `game-art-direction` | art bible, consistency, scale |
| | `game-character-design` | readable characters and enemies |
| | `game-asset-pipeline` | generated 2D assets: generate, process, validate, integrate |
| | `game-pixel-art` | native-grid pixel art, grid repair |
| | `game-rendering` | lighting, shaders, post-processing, render defects |
| | `game-vfx` | particles, explosions, trails, decals, fluids |
| Animation | `game-animation` | motion bible, transitions, polish |
| | `game-animation-2d`, `game-animation-3d` | sprite and skeletal specifics |
| UI | `game-ui-ux` | screens, navigation, typography |
| | `game-authentic-ui` | HUD content that belongs to the game |
| | `game-ui-animation` | UI motion |
| | `game-ui-assets` | sliceable, state-aware UI artwork |
| Audio | `game-audio` | SFX, music, mix, spatial audio, voice |
| 3D assets | `game-blender-pipeline` | brief to engine, export, LOD, collision |
| | `game-blender-modeling` | meshes, topology, UVs, z-fighting |
| | `game-blender-materials` | PBR textures, baking, alpha and transparency |
| | `game-blender-rigging` | skeletons, weights, faces |
| Code | `game-architecture` | system boundaries, data, asset identity |
| | `game-scene-architecture` | menu and gameplay scenes, map loading |
| | `game-async-loading` | background work, loading screens |
| | `game-persistence` | saves, migrations, crash safety |
| | `game-networking` | multiplayer, trust boundaries |
| | `game-performance` | profiling, budgets, stress tests |
| Shipping | `game-platforms` | target devices, mobile |
| | `game-accessibility` | accessibility, localization |
| | `game-release` | builds, release checks, patches, licences, telemetry |
| | `game-itch-publishing` | itch.io page, tagline, description, devlogs, upload |
| Verification | `game-testing` | automated and scripted runtime tests |
| | `game-visual-critique` | screenshot review, visual regression |
| | `game-polish` | final cross-discipline pass |
| Engine | `game-funke-integration` | how each topic maps to Funke's tools and skills |

## Choosing skills

- Skills reference each other by name. Follow a reference when its topic becomes relevant, and load each skill once.
- When two skills disagree, the order is: the user's requirements, correctness, accessibility, measured platform budgets, taste.
- Player-facing mechanic or milestone: apply `game-fun-evaluation` once for the task.
- Any HUD or menu: `game-authentic-ui` before layout or art.
- Anything that loads, generates or streams for longer than a frame: `game-async-loading`.

## In Funke

`funke-make-a-game` is the hands-on entry point for building a Funke game (project scaffolding, scene and prefab JSON, Data Assets, templates). The `game-*` skills add the craft knowledge on top. `game-funke-integration` lists which Funke skill, command or document answers each engine question.

## Completion report

Changed files and systems; each acceptance check with PASS, FAIL or NOT VERIFIED and its evidence (commands, screenshot paths, logs); before and after where measured; remaining defects, assumptions and trade-offs.

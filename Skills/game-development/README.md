# Game development skills

51 skills on the craft of making games: design, art, animation, UI, audio, code structure, testing and shipping. They are engine-neutral in substance and each ends with an **In Funke** section that names the Funke command, package, document or `funke-*` skill to use.

Start with `game-dev-guide`. It holds the shared working rules and the map of all other skills. `game-funke-integration` maps topics to the engine.

## Layout

```
game-<topic>/
  SKILL.md        frontmatter (name, description) and the instructions
  references/     longer material, loaded only when needed
  scripts/        small Python helpers (Pillow, NumPy)
```

Skills refer to each other by name. To use them with an agent, copy or link the folders into its skill directory (for this repository `.claude/skills/` and `.agents/skills/`, kept identical with `scripts\dev\SyncSkills.ps1`).

## Scripts

| Script | Use | Needs |
|---|---|---|
| `game-asset-pipeline/scripts/assets.py` | key out a colour, nearest resize, palette map, cut cells, tile preview, animation preview, simple atlas, manifest check | Pillow, NumPy |
| `game-pixel-art/scripts/pixel_audit.py` | cell agreement, palette and alpha audit of native or integer-enlarged pixel art | Pillow, NumPy |
| `game-pixel-art/scripts/pixel_repair.py` | grid detection, coverage-aware reconstruction, hole and gap audit, explicit pixel patches | Pillow, NumPy |
| `game-ui-assets/scripts/ui_assets.py` | UI manifest check, stretch-mode slice preview | Pillow |
| `game-visual-critique/scripts/compare.py` | changed-pixel mask and difference numbers for two screenshots | Pillow, NumPy |
| `game-blender-materials/scripts/material_audit.py` | checks a declared material manifest and its texture files | Pillow |
| `game-blender-modeling/scripts/export_triangles.py`, `mesh_audit.py` | export evaluated triangles from Blender, find degenerate and coplanar overlapping triangles | Blender, NumPy |

The scripts never overwrite their input. They are diagnostics: a clean result is not artistic approval and not a runtime check.

## Origin

Adapted from the "Game Development Skills v17" pack (173 skills). What changed:

- **Merged 173 into 49.** About 110 of the originals held three to five lines of content inside identical boilerplate. Their content now forms sections of the skill for their topic; the table below shows where each went.
- **Removed** the per-file routing changelogs ("V4 … V17 routing"), the repeated operating-rules and completion-report paragraphs (now stated once in `game-dev-guide`), and the "avoid recursive delegation" bookkeeping.
- **Descriptions** now say when to use the skill. "Use when this specialist task is in scope" told an agent nothing.
- **Funke:** the original `game-funke-integration` told the agent to discover the engine from scratch. It is now a map to the actual skills, commands and documents, and every skill has concrete Funke notes, including what Funke does not have (decal projector, physically based transmission, cloth and IK solvers).
- **Numeric visual score dropped.** `game-visual-quality` asked for a weighted score with an 85/100 pass mark while `game-visual-critique` forbade unsupported scores. The categories are kept as a qualitative checklist.
- **Scripts:** `production_audit.py` (it checked self-declared PASS entries) was dropped. `mesh_audit.py` no longer uses the 2D `np.cross` that NumPy 2 deprecates and returns exit code 1 on findings; `export_triangles.py` copies the instance matrix before the mesh is released.

| Skill | Absorbs from v17 |
|---|---|
| `game-dev-guide` | game-development, game-skill-routing |
| `game-production` | game-production-planning, game-vertical-slice, game-autonomous-iteration, game-quality-gates, game-defect-tracking |
| `game-creative-direction` | game-creative-direction, game-content-quality |
| `game-design` | game-design, game-progression, game-inventory-crafting, game-world-simulation |
| `game-genres` | game-genre-survival, game-genre-fps, game-genre-roguelike, game-genre-platformer, game-genre-rpg, game-genre-strategy, game-genre-sandbox, game-genre-simulation |
| `game-fun-evaluation` | game-fun-evaluation, game-playtesting |
| `game-balancing` | game-balancing |
| `game-feel` | game-feel, game-input, game-feedback-polish, game-impact-polish, game-haptics |
| `game-camera` | game-camera, game-camera-polish |
| `game-combat` | game-combat |
| `game-narrative` | game-narrative-design, game-quest-design, game-dialogue-design |
| `game-onboarding` | game-onboarding |
| `game-ai` | game-ai, game-navigation |
| `game-world-design` | game-world-design, game-level-design, game-biome-design |
| `game-procedural-generation` | game-procedural-generation, game-procedural-placement, game-dungeon-generation, game-terrain-generation, game-world-streaming |
| `game-physics` | game-physics, game-destructible-environments |
| `game-architecture` | game-architecture, game-asset-management |
| `game-scene-architecture` | game-scene-architecture |
| `game-async-loading` | game-async-loading |
| `game-persistence` | game-persistence, game-crash-recovery |
| `game-networking` | game-networking, game-security |
| `game-platforms` | game-platform-compatibility, game-mobile-quality |
| `game-accessibility` | game-accessibility, game-localization |
| `game-release` | game-build-release, game-release-readiness, game-post-launch-maintenance, game-privacy-telemetry, game-asset-provenance |
| `game-itch-publishing` | new: itch.io pages, store texts, devlogs |
| `game-performance` | game-performance, game-stress-testing |
| `game-funke-integration` | game-funke-integration |
| `game-testing` | game-testing, game-automated-playtesting, game-runtime-inspection |
| `game-test-budget` | new: how much to test, short deterministic checks |
| `game-visual-critique` | game-visual-critique, game-visual-regression, game-visual-benchmarking |
| `game-polish` | game-polish |
| `game-visual-quality` | game-visual-quality, game-visual-composition, game-concept-to-production |
| `game-art-direction` | game-art-direction, game-asset-consistency, game-asset-variation, game-reference-consistency, game-visual-scale-consistency |
| `game-character-design` | game-character-design |
| `game-asset-pipeline` | game-asset-pipeline, game-imagegen, game-asset-processing, game-asset-validation, game-asset-integration, game-asset-decomposition, game-asset-regression, game-asset-ci, game-sprite-generation, game-tileset-generation, game-spritesheet-generation, game-texture-compression |
| `game-pixel-art` | game-pixel-art, game-pixel-art-generation, game-pixel-art-grid, game-pixel-art-repair, game-pixel-art-sprites, game-pixel-art-tilesets, game-pixel-art-ui, game-pixel-art-validation |
| `game-environment-art` | game-environment-art, game-environment-storytelling, game-environmental-polish, game-atmosphere |
| `game-rendering` | game-rendering, game-rendering-diagnostics, game-lighting, game-lighting-polish, game-shaders, game-post-processing |
| `game-vfx` | game-vfx, game-particle-polish, game-explosion-polish, game-projectile-trail-polish, game-effect-lifecycle-polish, game-fluid-effects, game-decal-generation, game-vfx-asset-generation |
| `game-animation` | game-animation, game-animation-consistency, game-animation-transitions, game-animation-polish |
| `game-animation-2d` | game-animation-2d |
| `game-animation-3d` | game-animation-3d, game-animation-retargeting, game-procedural-animation, game-cloth-hair-simulation |
| `game-ui-ux` | game-ui-ux, game-font-typography, game-ui-polish |
| `game-authentic-ui` | game-authentic-ui |
| `game-ui-animation` | game-ui-animation |
| `game-ui-assets` | game-ui-asset-generation, game-ui-slicing-validation |
| `game-audio` | game-audio, game-audio-production, game-audio-polish, game-music-design, game-spatial-audio, game-voice-production |
| `game-blender-pipeline` | game-blender-pipeline, game-blender-export, game-blender-export-validation, game-blender-optimization, game-blender-collision, game-blender-modular-assets, game-blender-validation |
| `game-blender-modeling` | game-blender-modeling, game-blender-topology, game-blender-uv, game-blender-z-fighting, game-blender-mesh-diagnostics, game-blender-hard-surface, game-blender-organic-modeling, game-blender-vegetation, game-3d-reference-reconstruction |
| `game-blender-materials` | game-blender-materials, game-blender-textures, game-blender-texture-baking, game-blender-opaque-materials, game-blender-transparent-materials, game-blender-mixed-materials, game-blender-material-validation, game-blender-shader-audit, game-material-generation, game-texture-generation, game-transparency-testing |
| `game-blender-rigging` | game-blender-rigging, game-blender-facial-rigging |

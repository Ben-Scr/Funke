# Funke skills

Skills for an AI agent that works with the Funke engine. Each one states what the engine can do, what it cannot do, and the exact names to use. They are written against the engine source and documentation in this repository; the C# examples are compiled against `Funke-ScriptCore`.

```
funke/
  scripting/   C# game scripts: what the API can and cannot do
  components/  each built-in component: purpose, settings, tested recipes, mistakes
  native/      native C++ game scripts, for performance-critical code
  shaders/     WGSL shaders and materials
  cli/         the funke command-line tool
  packages/    optional packages: tween, tile maps, audio mixer, navigation, networking
  bolt/        the Bolt script language
  game/        making a game or phone app: briefs, scenes, prefabs, Data Assets, UI, art
  project/     project files, assets, building and shipping, file formats, troubleshooting
  engine/      working on the engine itself (C++ core, editor, bindings)
```

Each skill is a folder with a `SKILL.md`. Skills refer to each other by name. The general craft of making games (design, art, testing) is in `../game-development/`.

## scripting

Start with `funke-scripting-guide`.

| Skill | Covers |
|---|---|
| `funke-scripting-guide` | which language and script type, Unity-to-Funke table, what does not exist, map of the others |
| `funke-script-lifecycle` | `EntityScript`, `SceneSystem`, `GlobalSystem`, callback order, static state, hot reload |
| `funke-script-fields` | Inspector fields: supported and unsupported types, attributes, references |
| `funke-script-entities` | entities, components, 2D and 3D transforms, rotation units, spawning, own components |
| `funke-script-queries-and-jobs` | `Query`, `QueryRef`, `EntityCommandBuffer`, jobs, batch physics, native collections |
| `funke-script-input` | keyboard, mouse, touch, gamepad, pointer to world |
| `funke-script-physics` | bodies, colliders, callbacks, layers, casts, character controller, joints |
| `funke-script-async` | `Time`, coroutines, async engine calls, thread rules |
| `funke-script-scenes` | `SceneManager`, additive and async loading, what survives a scene change |
| `funke-script-assets-and-saves` | asset fields, `AssetManager`, Data Assets, runtime textures, `PlayerPrefs`, `SaveData`, `Localization` |
| `funke-script-visuals` | sprites, text, cameras, particles, materials, post-processing, animation, audio |
| `funke-script-ui` | widget events, labels, lists from prefabs, UI over world objects |
| `funke-script-platform` | `Application`, `Window`, phone services, build defines, C# limits per platform |
| `funke-script-debugging` | compiling, logging, `[DevCommand]`, gizmos, usual causes of null and silent failures |

## components

Start with `funke-components-guide`: it maps every component to its skill.

| Skill | Covers |
|---|---|
| `funke-components-guide` | component index, pick by need, composition rules shared by all |
| `funke-component-particles` | `ParticleSystem2D/3D` |
| `funke-component-renderers` | sprite, mesh, 2D mesh, skinned mesh, 2D terrain and world text renderers |
| `funke-component-cameras` | `Camera2D/3D`, `CameraFollowRig` |
| `funke-component-lights` | 3D lights and shadows, Funke.Lighting2D |
| `funke-component-postprocessing` | `PostProcessing2D`, 3D post-processing, anti-aliasing |
| `funke-component-physics` | rigidbodies, colliders, character controller, layers |
| `funke-component-joints` | 2D and 3D joints |
| `funke-component-ui-widgets` | image, text, button, toggle, slider, dropdown, input field, scroll views, masks |
| `funke-component-ui-layout` | `RectTransform2D`, layout groups, content size fitter |
| `funke-component-localization` | `LocalizedText`, `LocalizedUI` |
| `funke-component-audio` | `AudioSource` |
| `funke-component-animation` | `Animator`, flip-books, controllers |

## native

| Skill | Covers |
|---|---|
| `funke-native-scripting` | `NativeScript`, registration macros, callbacks, components, `ComponentRef`, coroutines, build and reload |
| `funke-native-fields` | Inspector fields in C++, descriptors, pickers, lists and dictionaries |
| `funke-native-performance` | when code belongs in C++, native scene systems, `ForEach` and `ParallelForEach`, working with the C# side |

Rule: performance-critical code is written in C++ from the start, and C# keeps the gameplay glue.

## shaders

| Skill | Covers |
|---|---|
| `funke-shader-authoring` | `fn surface` and `fn vertex`, header directives, properties, built-ins, conventions, errors |
| `funke-shader-targets` | inputs and outputs of Mesh3D, Sprite2D, UI, PostProcess and Skybox, and what no target offers |
| `funke-shader-materials` | `.material` files, script access, shared-material behaviour, batching, prewarming, builds |

## cli

| Skill | Covers |
|---|---|
| `funke-cli` | projects, validate, convert, assets, sprites, prefabs, packages and modules, build |
| `funke-cli-editor-bridge` | `funke editor`: play, input, screenshots, recompile, logs, scene inspection and transactional edits |
| `funke-cli-testing` | `funke run` flags, input scripts, `funke test` suites |

## packages and bolt

| Skill | Covers |
|---|---|
| `funke-packages-guide` | modules and packages, installing, release state of every package, what does not exist |
| `funke-package-tween` | `Funke.Tween`: tweens, easing, sequences, shakes |
| `funke-package-tilemap` | `Funke.Tilemap2D`: tiles, cell and world conversion |
| `funke-package-audiomixer` | `Funke.AudioMixer`: volume groups, fades, saved volumes |
| `funke-package-input` | `Funke.Input`: actions, bindings, rebinding, player slots |
| `funke-package-navigation` | `Funke.Pathfinding`, `Funke.Pathfinding3D`, `Funke.Navigation3D` |
| `funke-package-networking` | `Funke.Networking`: hosts, clients, messages, networked objects |
| `funke-package-fast-physics` | `Funke.Physics`: lightweight 2D bodies for large counts |
| `funke-package-ads` | `Funke.Ads`: AdMob on Android |
| `funke-bolt-scripting` | the Bolt script language, its API reference and the platforms where it runs |

## game

| Skill | Covers |
|---|---|
| `funke-make-a-game` | the hands-on path from brief to playable game, with references for scene JSON, data-driven content, architecture, testing, 2D and 3D recipes, plus templates and a generator kit |
| `funke-game-structure` | games that stay modular: entity composition, effects as components, prefabs vs copies, maintainable generators, the extension test, `funke_game_tool.py structure` |
| `funke-game-ui` | UI layout, widgets and wiring, and making a HUD belong to the game |
| `funke-game-art` | palette-driven art production, pixel art, UI art, `pixelkit.py` |
| `funke-make-a-mobile-app` | phone apps that are not games |

## project

| Skill | Covers |
|---|---|
| `funke-authoring-files` | index of every file an agent writes and the rules that make it load |
| `funke-troubleshooting` | symptom-to-cause catalogue with log messages and exit codes |
| `funke-project-structure` | folder tree, `project.json`, the C# project |
| `funke-assets-and-content` | GUIDs, `.meta`, asset classes, Data Assets |
| `funke-build-and-ship` | build profiles, desktop, Android, iOS and Web exports |

## engine

`funke-optimize` is for every speedup, in the engine, the tools and games: measure, fix only real bottlenecks, prove it, report before and after.

Skills for changing the engine itself: `funke-build-engine`, `funke-code-style`, `funke-comment-style`, `funke-debug`, `ai-debug-logs`, `funke-add-component`, `funke-add-system`, `funke-serialize-field`, `funke-scene-workflow`, `funke-engine-scripting`, `funke-inspector-ruleset`, `funke-rendering`, `funke-add-editor-panel`, `funke-add-profiler`, `funke-author-package`. Game work does not need them.

## Installing

Agents find skills only one level deep, so this tree is installed flat: `scripts\dev\SyncSkills.ps1` copies every folder with a `SKILL.md` into `.claude/skills/` and `.agents/skills/` and removes installed skills that no longer exist here. Edit skills here, never the installed copies. Relative links inside skills are written for the installed layout.

`scripts\dev\Test.ps1 -Suite Skills` (`scripts/dev/CheckSkills.py`) keeps the skills true to the engine: names and descriptions, component keys in JSON examples against `funke schema scene`, every complete C# example compiled against the built `Funke-ScriptCore` with the FNK analyzer (package examples together with the package sources from the registry clone next to this checkout or `packages/`), complete WGSL shaders through `funke validate`, Bolt examples through `bolt check` (when the Bolt SDK is installed) and native game scripts through the project's CMake build. Engine-internal C++ fragments are not compiled. Put `<!-- skill-check: skip -->` above a deliberately wrong example.

## Keeping them true

The engine changes. When an API here is in doubt, the source wins:

- C# API: `funke api search` / `funke api show`, generated from `Funke-ScriptCore/Source/Funke/`
- Native API: `Funke-Engine/src/Funke/Scripting.hpp`, `Funke-Engine/src/Scripting/`
- Documentation: `Github-Docs/Documentation/`

To recheck the C# examples, extract the fenced `csharp` blocks that begin with `using` and compile them against the current `Funke-ScriptCore` sources. The C++ and WGSL examples follow the documentation and were not compiled as part of writing these skills.

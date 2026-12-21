---
name: game-funke-integration
description: "Map game-development topics onto the Funke engine: which Funke skill, CLI command, package or document answers each engine question, and how to verify a capability before relying on it. Use when a game-* skill says 'check the engine' and the engine is Funke, or when unsure whether Funke supports a feature."
---

# Funke integration

The `game-*` skills describe craft that holds for any engine. This skill says where Funke's answer is. Do not carry API names over from Unity, Godot or Unreal: look them up.

## Where the truth is

| Question | Source |
|---|---|
| C# API signatures | `Funke-ScriptCore/Source/Funke/` |
| How a feature behaves | `Github-Docs/Documentation/` (index in its `README.md`) |
| What is missing or limited | `Github-Docs/Documentation/Known-Limitations.md` |
| Scene and prefab JSON keys | `funke-make-a-game` → `references/scene-json.md` (file layout, scripts, prefabs) and `references/scene-json-components.md` (component keys) |
| Actual ids, components and field types in a project | `funke editor scenes | entities | inspect | schema` |
| Does this file load | `funke validate --project <root>` |

When a capability is not documented and not in ScriptCore, treat it as unsupported, say so, and propose a fallback inside the game. Engine changes are a separate decision for the user.

## Topic map

| Topic | Funke skill | Engine pieces and documents |
|---|---|---|
| Starting and extending a game | `funke-make-a-game` | `funke create`, templates, generators, `Design/` documents |
| Keeping a game modular and extendable | `funke-game-structure` | entity composition, prefabs and variants, effects as components, `funke_game_tool.py structure` |
| What a built-in component does and how to set it up | `funke-components-guide` and the `funke-component-*` skills | `funke schema scene` for the exact keys |
| Project files | `funke-project-structure` | `project.json`, `.csproj`, `buildScenes`, `globalSystems` |
| Gameplay code (C#) | `funke-scripting-guide` and the `funke-script-*` skills | `EntityScript`, `SceneSystem`, `GlobalSystem`, coroutines; `Scripting/Scripting.md` |
| Performance-critical code (C++) | `funke-native-performance`, `funke-native-scripting` | `NativeScript`, `REGISTER_SCRIPT`; hot paths are written in C++ |
| File formats | `funke-authoring-files` | scenes, prefabs, metas, Data Assets, materials, test files |
| Something is broken | `funke-troubleshooting` | symptom to cause, logs, exit codes |
| Data and assets | `funke-assets-and-content` | `.meta` GUIDs, Data Assets, `Texture`, `Audio`, `Font`; `Assets/Assets.md`, `Assets/Data-Assets.md` |
| Art, pixel art, UI art | `funke-game-art` | `pixelkit.py`, `Design/palette.json`, `funke sprite slice` |
| UI | `funke-game-ui` | `RectTransform`, `Image` 9-slice, widgets, focus; `Assets/Resizable-UI-Images.md`, `Engine-Core/World-Space-UI.md` |
| Scenes and loading | `game-scene-architecture` | `SceneManager`, `LoadSceneMode.Additive`, `SceneLoadProgress`; `Engine-Core/Scenes.md`, `Cooperative-Loading.md` |
| Physics | `game-physics` | modules `Funke.Physics2D` / `Funke.Physics3D` (Jolt); `Engine-Core/Physics-2D.md`, `Physics-3D.md` |
| 2D animation | `game-animation-2d` | `Animator`, `.anim`, `.animctrl`; `Engine-Core/Animation.md` |
| 3D models and animation | `game-blender-pipeline` | glTF 2.0 (`.gltf`, `.glb`) and `.obj`, `MeshRenderer`, `SkinnedMeshRenderer`; `Engine-Core/3D.md` |
| Lighting, post | `game-rendering` | `Engine-Core/3D.md`, `Lighting-2D.md`, `Graphics-Settings.md` |
| Custom shaders and materials | `funke-shader-authoring`, `funke-shader-targets`, `funke-shader-materials` | WGSL `fn surface` / `fn vertex`; `Engine-Core/Custom-Shaders.md` |
| Particles | `game-vfx` | `ParticleSystem2D/3D` |
| Audio | `game-audio` | `AudioSource`, package `Funke.AudioMixer`; `Engine-Core/Spatial-Audio.md` |
| Tween and shake | `game-ui-animation`, `game-feel` | package `Funke.Tween` |
| Tile maps | `game-world-design` | package `Funke.Tilemap2D` |
| Navigation | `game-ai` | packages `Funke.Navigation3D`, `Funke.Pathfinding`; `Engine-Core/Navigation-and-Worlds.md` |
| Saves | `game-persistence` | `PlayerPrefs`, `SaveData` |
| Localization | `game-accessibility` | `Localization`, `LocalizedText`; `Engine-Core/Localization.md` |
| Jobs and threading | `game-async-loading` | `IJobParallelFor`; `Engine-Core/Job-System.md` |
| Command line | `funke-cli`, `funke-cli-editor-bridge` | `funke create`, `validate`, `package`, `build`, `funke editor …`; `Editor/Command-Line.md` |
| Testing | `game-testing`, `funke-cli-testing` | `funke test`, `funke run`, `[DevCommand]`; `Editor/Testing.md`, `Editor/Editor-Bridge.md` |
| Building and platforms | `funke-build-and-ship` | `funke build`, `.build` profiles, platform packages |
| Phone apps | `funke-make-a-mobile-app` | |
| Inspector fields | `funke-inspector-ruleset` | `[ShowInEditor]`, `[ClampValue]`, `[Header]` |
| Using packages | `funke-packages-guide` | `funke package add|remove`; tween, tile maps, audio mixer, navigation, networking |
| Writing packages | `funke-author-package` | `Packages/Package-System.md` |
| Bolt scripts | `funke-bolt-scripting` | `Scripting/Bolt.md` |

Engine internals (C++ components, systems, renderer, editor panels) are the other `funke-*` skills and are out of scope for game work.

## Things that differ from other engines

- Modules are opt-in. A new project is 2D without physics: `funke package add Funke.Physics2D`, or `Funke.3D` and `Funke.Physics3D` for 3D. Change modules with `funke package`, never by editing the list.
- Scenes, prefabs and data are JSON that tools and generators write directly. Each asset has a `.meta` with a GUID, and the `.meta` is written before the asset.
- World entities have `Transform2D` or `Transform3D`, UI entities `RectTransform2D`, never both. In scene JSON, 2D rotation is in radians and 3D rotation in degrees; the C# `Transform2D.Rotation` property is in degrees.
- A script's dependencies are public fields filled from the Inspector or `ScriptFields`, not looked up by name at runtime.
- Automated runs are muted, use an isolated save profile and must not take window focus.

## Verifying a capability

1. Find it in the documentation or ScriptCore and note the path.
2. Try it in the smallest project that shows it (`funke create <Name> --path bin-int\_agent\<Name> --no-register` inside the engine repo).
3. Run it and look at the screenshot or the asserted state.
4. Record supported, unsupported or unknown with the evidence. Build results and runtime results are reported separately.

## Related skills

`game-dev-guide`, `game-testing`, `game-architecture`, `game-platforms`.

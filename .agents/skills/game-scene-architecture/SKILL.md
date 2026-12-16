---
name: game-scene-architecture
description: "Structure a game's scenes: a separate menu scene, a reusable gameplay scene that loads maps as data, the transition coordinator, map switching and what survives a scene change. Use when creating a game with a menu and levels, adding maps or modes, or fixing duplicated objects, leaks or broken state after scene changes."
---

# Scene architecture

Split scenes by responsibility and lifecycle, not by screen, map or content variation. The default is one menu scene and one reusable gameplay scene. Both a single giant scene and a scene per widget are mistakes.

## Structure

- **Menu scene:** menu cameras, UI, input and background. No gameplay AI, physics or world simulation runs here, and maps are not loaded. A light preview is fine.
- **Gameplay host:** one scene for all maps and modes that share simulation, rendering and lifecycle. Maps are loaded into it by stable content id as prefabs, additive scenes or streamed chunks.
- **Shared services** (settings, save access, asset cache, session) live in one explicitly owned application scope. Gameplay entities do not persist across transitions and services are never created twice.
- **Pause menu, inventory, HUD** belong to the gameplay scene. A loading screen is an overlay or a small transition scene.
- Keep the project's approved structure. Do not migrate scenes as a side effect of another task.

## When to add another gameplay scene

Only for a concrete reason: a different physics world, an incompatible rendering setup, a very different mode, independent level authoring, multiplayer isolation, a streaming boundary, a memory limit, or a measured bottleneck. Compare the options by complexity, ownership, peak memory, load time and frame spikes, and write the reason down. A single host is a default, not a performance guarantee.

## Workflow

1. Draw the scene graph and the transitions. List the persistent services, the session state, what each map owns and who owns each piece of UI. Gameplay code uses content ids, not hard-coded scene names.
2. Define map metadata: id, asset references, spawn points, bounds, environment, compatible modes, navigation and collision data, streaming settings. Validate it before activation.
3. Implement one transition coordinator with states such as Idle, Loading, Activating, Active, Unloading, Failed. It rejects a second request while one runs, ignores results from a cancelled load, and recovers from failure to a valid state (`game-async-loading`).
4. Entering gameplay: resolve the session configuration, load content, initialize in dependency order, then enable simulation and input. Leaving: stop input and simulation, cancel jobs, detach event handlers, release what the map owned, destroy its entities.
5. For map switching choose unload-first, staged replacement or additive streaming by memory and load-time budget. Do not load every map up front; bound caches.

## Done when

- Menu and gameplay have separate lifecycles. Nothing from gameplay runs in the menu.
- Start, pause and resume, return to menu, restart and map switch all work.
- Where the game has several compatible maps, at least two run in the same host. Any extra host has a written reason.
- Ten transition cycles leave no duplicated service, camera, audio listener, event subscription, entity or input handler, and memory settles. A bounded cache is not a leak.
- A failed or cancelled load, rapid repeated requests and an invalid map id all recover.
- Save state and per-map state survive or reset by an explicit rule.
- Load time, peak memory and frame spikes are measured.

## In Funke

- API: `SceneManager.LoadScene` / `LoadSceneAsync(name, LoadSceneMode.Single | Additive, …)` with a cancellation token and `SceneLoadProgress` (phase and fraction), `PreloadSceneAsync` (returns a `PreloadedScene` to activate once or dispose), `UnloadSceneAsync`, `SetActiveScene`, and the `SceneLoaded` / `BeforeSceneUnloaded` events. Guide: `Github-Docs/Documentation/Engine-Core/Scenes.md`.
- Application scope: a `GlobalSystem` in `project.json` `globalSystems`. Per-scene logic: `SceneSystem`s in the scene's `"systems"` array.
- Register every shipped scene in `buildScenes` and set `startupScene`. Scene names are unique across the project.
- The `SceneFlow.cs` template (fade out, load, fade in, restart) and `LevelCatalog` / `LevelData` Data Assets in `funke-make-a-game` are a working starting point for the coordinator and the map metadata.
- Static events on scripts outlive a scene: unsubscribe in `OnDisable` / `OnDestroy` (`funke-scripting-guide` → `references/lifecycle-and-scenes.md`).
- Cycle test: a `[DevCommand]` `level.load <id>` driven ten times by an input script, with entity counts logged after each load.

## Related skills

`game-async-loading`, `game-architecture`, `game-persistence`, `game-procedural-generation` (streaming), `game-performance`, `game-testing`.

---
name: funke-game-structure
description: "Build Funke games that stay modular and extendable, not just working: one entity per concern, effects as components on their own child entities (never baked into meshes or textures), prefabs for everything repeated, data in Data Assets, generators that place prefab instances, and the extension test before hand-off. Use when creating or extending any Funke game, writing a level generator, or reviewing a project for maintainability."
---

# Building Funke games that stay changeable

A game that works is not done. It is done when the next person, or the next agent, can add an enemy, retune a jump, swap the player's art or delete an effect without reading your code or regenerating the world.

The failure this skill prevents is real: an agent modelled a torch's sparks as extra triangles of the decorative mesh. It looked fine in a screenshot. Nobody could change the sparks' colour, turn them off at night, reuse them on another torch or replace the torch model without losing them.

Script architecture (small scripts, events, singletons): `funke-make-a-game` → `references/architecture.md`. Content as data: `references/data-driven.md`. This skill is about how a game's objects, scenes, assets and generators are put together.

## The extension test

Before you report a feature or a game as done, answer these questions in your hand-off. If an answer starts with "edit the generator and…" or "change the code in…", restructure first.

| Change someone will ask for | Must need only |
|---|---|
| A new enemy, item, tower or level | a new Data Asset and a prefab or prefab variant; no code change |
| Retune speed, damage, spawn rate, colours | Inspector values on a prefab or Data Asset |
| Swap the player's or a prop's art | replacing the renderer on the `Visual` child; logic, colliders and effects untouched |
| Open a door, turn a turret, swap a weapon, add a wall section | the part is already its own entity or kit module; no remodeling |
| Change or remove an effect (sparks, glow, smoke, sound) | editing or deleting one child entity of the prefab |
| Place ten more of something | ten prefab instances, each with only its position overridden |
| A designer moves a level object in the Editor | the move survives the next build: the generator does not overwrite it |

## Compose objects from entities

One entity has one role. A game object is a small hierarchy:

```
Torch                 root: Transform3D, scripts (TorchFlicker), collider if it blocks
├── Visual            MeshRenderer (the torch model)
├── Flame             ParticleSystem3D (local space, additive)
├── Glow              PointLight (warm, range 6)
└── Crackle           AudioSource (loop, spatial)

Enemy (2D)            root: Transform2D, Rigidbody2D, CircleCollider2D, EnemyChase, EnemyHealth
├── Visual            SpriteRenderer + Animator
├── HitSparks         ParticleSystem2D (playOnAwake false; EnemyHealth calls Emit(12))
├── HealthBar         SpriteRenderer (fill)
└── Muzzle            empty Transform2D: where projectiles spawn
```

- **Root:** identity, gameplay scripts, Rigidbody and the colliders that belong to the body. Scripts find their parts through fields (`public ParticleSystem2D? HitSparks;`), not through child order or names.
- **Visual children:** renderers only. Art can be swapped, scaled or rotated without moving the physics body.
- **Effect children:** each particle system, light and audio source is its own entity, named after its role, so it can be offset, tuned, toggled and deleted on its own.
- **Sockets:** empty child entities mark spawn points, muzzles, hands and camera targets. Don't put offsets as numbers in code.
- An entity that is only data or logic (a spawner, the score keeper) needs no transform or renderer (`architecture.md`).

## Use the component that does the job

| Need | Use | Never fake it with |
|---|---|---|
| Sparks, glow motes, smoke, dust, fire, rain | `ParticleSystem2D` / `ParticleSystem3D` on a child (`funke-component-particles`) | mesh geometry, many small entities moved by a script, frames baked into a texture |
| Light and glow | `PointLight` / `SpotLight` / `DirectionalLight`, Light2D (Funke.Lighting2D), bloom (`funke-component-lights`, `funke-component-postprocessing`) | glow painted into textures in a game with dynamic light |
| Spinning, bobbing, opening, blinking props | an `Animator` clip (`funke-component-animation`), or one small reusable script with Inspector fields (`Spin.DegreesPerSecond`) | a per-object script with hard-coded numbers |
| UI motion | `Funke.Tween` | hand-written lerps in every panel |
| Hinges, ropes, wheels, chains | joints (`funke-component-joints`) | scripts that set positions every frame |
| Changing text | `TextRenderer` | text baked into a sprite |
| Rows, grids, lists | layout groups and a row prefab (`funke-component-ui-layout`) | positions computed in code |
| Sound | `AudioSource` on the object (`funke-component-audio`) | one global script that plays everything |

The full component index is in `funke-components-guide`.

## Prefabs for everything that repeats

- Anything that appears twice, or is spawned, is a prefab. Scenes hold prefab instances whose `Overrides` contain only what differs, usually the position. `funke_game_tool.py structure` flags groups of three or more identical non-instance entities.
- Variants (`PrefabRef` + `Overrides`) for "the same thing, a bit different": `Slime.prefab` → `SlimeFire.prefab`.
- **Prefabs nest.** A shared piece (a flame effect, a wheel, a button) is its own prefab, and other prefabs contain instances of it. Write the instance into the outer prefab's `Entities` exactly like a scene instance: `{ "uuid": "2002", "parentUuid": "2001", "name": "Flame", "Origin": "Prefab", "PrefabGUID": "<Spark GUID>", "Overrides": { "Transform2D.posY": 0.5 }, "EntityOverrides": { "<child uuid inside Spark>": { … } } }`. Only instance keys belong on that entry; put components into the nested prefab or into `Overrides`. Editing the inner prefab updates every outer prefab and its instances. A prefab must not contain itself, directly or through another prefab: that instance loads empty and the log names the cycle.
- Spawned things come from prefab fields (`public Entity? BulletPrefab;`), never from `Entity.Create` plus `AddComponent` chains.

## Meshes, textures and other art

- **One asset per reusable piece.** A torch, a crate, a tree: each its own model, placed through prefabs. Model in Blender and export glTF or OBJ; keep the `.blend` source (`game-blender-pipeline`).
- **Plan the parts before modeling** (`game-blender-pipeline` → *Plan the parts*). For buildings, level pieces, vehicles, machines and characters with gear, ask the user whether they want a modular kit or reusable parts when the brief doesn't say, with a recommendation. Then list which parts are reused, which move (separate objects with their pivot at the hinge), which are swapped in play, and where sockets go for effects and held items. Kits use one grid; each module is one prefab, and levels and buildings are assembled from module instances. Don't split a simple prop that never moves or changes.
- **Geometry by nature may be generated:** terrain height fields, roads along a path, track pieces, procedural levels. Everything *on* that geometry (props, pickups, lamps, effects, triggers) stays separate prefab instances.
- **Merge meshes only for a reason you can name:** one static collision surface (a rolling course must be welded, `3d-games.md`) or a measured draw-call problem. Keep the pieces and the prefabs; merge in the generator, not by hand, and never merge effects, lights or interactive objects into the mesh.
- **Textures carry surface colour, not state.** No light, glow, shadows of moving things or changing text painted in when a component does it.

## Data, behaviour, presentation

- Content and tuning live in Data Assets and Inspector fields. Variation comes from data (a new `EnemyData`), not from a `switch` over an enum.
- Scripts have one job each; display scripts only display. Scripts talk through events and fields (`architecture.md`).
- No magic numbers for tuning: `const float JumpForce = 12f` becomes `public float JumpForce = 12f;`. The analyzer and `funke_game_tool.py structure` report many constants.

## Generators that stay maintainable

Generators (`Tools/*.py`) are welcome for levels, UI screens and data. They must produce what a careful human would author in the Editor:

- Place **prefab instances** with position overrides. Don't write 188 expanded copies of `Pine`.
- Give entities names by role and keep the hierarchy readable (`Level → Props → Pine (12)`).
- **Own placement, not tuning.** Data Assets and prefabs that a person tunes are created once (`create_if_missing`). The generator never rewrites them.
- Say at the top of the generator and in `Design/GameBrief.md` which files it owns. Hand-edited scenes are not regenerated.
- Prefer one generator plus a data file (a level layout as JSON or a Data Asset) over coordinates hard-coded in Python.

## Anti-patterns and their fix

| Seen in agent-made games | Fix |
|---|---|
| Sparks or glow built as triangles of a deco mesh | `ParticleSystem` / light on a child entity of the prefab |
| 188 identical `Pine` entities, 64 copied chess pieces, 21 copied shop rows | one prefab, instances with position overrides, or a row prefab spawned into a layout group |
| The whole level as one OBJ per material, props included | prefabs per piece; merge only the static collision surface |
| Logic, renderer, particles and audio on one entity | root plus role-named children |
| `GetChildAt(2)` to find the flame | a serialized field `public ParticleSystem3D? Flame;` |
| `if (type == EnemyType.Bat) speed = 4` | an `EnemyData` asset per type |
| Generator rewrites every scene and Data Asset on each run | generator owns placement only; tuned files are created once |
| Effects spawned as new entities per particle by a script | one particle system, `Emit(n)` |
| The same flame or wheel entities copied into several prefabs | one prefab for the piece, nested as an instance in each prefab that uses it |

## Review before hand-off

```powershell
funke validate --project <root>
```
```powershell
python <funke-make-a-game>/scripts/funke_game_tool.py structure <root>
```
- `funke validate`: errors, ignored component keys, missing references.
- `structure`: copied entities that should be prefabs, effects sharing an entity with a renderer, scripts over 400 lines, tuning constants, levels built in code.
- Script build: zero `FNK` analyzer warnings (`funke-script-debugging`).
- Write the extension-test answers into the hand-off message.

When reviewing an existing game, report the findings with the cheapest fix first, and change structure only with the user's agreement: a restructure touches scenes the user may be editing.

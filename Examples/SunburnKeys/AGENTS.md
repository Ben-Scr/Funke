# SunburnKeys - agent guide

This is a [Funke](https://github.com/Ben-Scr/Funke) game project. Funke is not Unity: do not guess API
names, file formats or commands. Look them up with the `funke` command-line tool, which needs no open
editor.

## Look up before you write

| Question | Command |
|---|---|
| Does this C# type or member exist, and what is its signature? | `funke api search <text>`, `funke api show <Type>` or `<Type.Member>` |
| What may a test suite, input script, editor batch or `.material` contain? | `funke schema list`, `funke schema <kind>` |
| Which components and properties does an entity or script have? | `funke editor schema --component <type>`, `funke editor inspect ...` (editor open) |
| Which packages and engine modules are on? | `funke package list` |
| What does a command take? | `funke help <command>` |

`funke api` exits with 1 when nothing matches: that name does not exist, so do not call it. Packages
(`Funke.Tween`, ...) are not in that index; read their sources under `Packages/`.

## Layout

- `project.json`: settings, scenes in the build, packages and modules. `BuildProfiles/`: export settings.
- `Assets/`: everything the game loads. Scenes (`.scene`), prefabs, C# scripts, shaders (`.wgsl`),
  materials. Every asset has a `.meta` file with its GUID; references between files are GUIDs.
  Create missing ones with `funke assets refresh` and never copy a `.meta` to another asset.
- `Packages/`, `bin/`, `obj/`, `.funke/`: generated. Do not edit.

## Check your work

1. `funke validate` after editing project files by hand: reports what the engine would reject or repair.
   Script builds also print `FNK` analyzer warnings (Unity names, per-frame lookups, fields the Inspector
   cannot save, ...): each one is a bug in a Funke game, fix them. `dotnet build` in this folder shows them.
2. `funke run --seconds 5` compiles the scripts and plays the game; read the warnings and errors it prints.
3. `funke test <suite.json>` runs a scripted gameplay test with assertions in its own muted editor.
4. With an editor open on this project: `funke editor play`, `tap`, `key`, `screenshot <file.png>`,
   `logs --level warning`, `stop`. Screenshots render offscreen; no window is moved or focused.

## Traps

- `Transform2D.Position` is world space, `Transform3D.Position` is parent-local. Use `WorldPosition` or
  `LocalPosition` when the space matters.
- C# rotations are degrees (`Transform2D.Rotation`, `Instantiate`). Scene and prefab JSON store 2D
  rotation in radians, and `Entity.Create(name, position, rotation)` takes radians.
- `OnCollisionEnter2D`/`Stay2D`/`Exit2D` only run when one of the two colliders has Contact Events on
  (`"registerContacts": true` in scene JSON). Sensors and `OnTrigger*2D` do not need it.
- Physics is an engine module: without `Funke.Physics2D` / `Funke.Physics3D` bodies do not move
  (`funke package add Funke.Physics2D`).

## Build it to be changed

- One entity per concern: the root holds scripts, Rigidbody and colliders; renderers sit on a `Visual` child;
  each particle system, light and sound is its own child entity. Never build particles or glow into a mesh
  or a texture.
- Everything that appears twice or is spawned is a prefab; scenes hold prefab instances with overrides.
  Prefabs nest: a shared piece (an effect, a wheel) is its own prefab, placed as an instance inside the
  prefabs that use it (`Origin: "Prefab"`, `PrefabGUID`, `parentUuid`, `Overrides`), not copied into each.
- Tuning lives in Inspector fields and Data Assets, not in code constants. Generators place prefab
  instances and do not overwrite what people tune.

## Skills

If Funke agent skills are installed, start with `funke-scripting-guide` (game code), `funke-game-structure`
(objects, prefabs, effects, generators), `funke-components-guide` (what each component does),
`funke-authoring-files` (scenes, prefabs, metas and other project files), `funke-cli`,
`funke-cli-testing`, `funke-cli-editor-bridge` and `funke-troubleshooting`.

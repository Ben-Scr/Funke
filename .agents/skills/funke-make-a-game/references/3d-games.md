# Building 3D games with Funke

Lessons from building a complete 3D game (MarbleSky: menu + level select + four rolling-marble levels with crates, coins, moving platforms, checkpoints, PC and mobile portrait) end to end as an agent. Read this before the first 3D scene; the house rules in `SKILL.md` still apply unchanged.

Component keys: `scene-json-components.md` → "3D" and "Physics 3D". Engine side of the physics: `Github-Docs/Documentation/Engine-Core/Physics-3D.md`.

## 1. Project setup

- `project.json` → `"modules"` holds `"Funke.3D"` and `"Funke.Physics3D"` next to the script languages (`"Funke.Scripting.CSharp"`, `"Funke.Scripting.Bolt"`; keep those, without them scripts never run). 3D projects open the Editor View in 3D. `funke create` makes a 2D project without physics: `funke package add Funke.3D`, `funke package add Funke.Physics3D`, `funke package remove Funke.2D`. Without `Funke.Physics3D` every `Rigidbody3D`/collider is inert (`funke validate` warns).
- Scenes need a `Camera3D` (`"background": 0` for the procedural sky) and a `DirectionalLight` with `castShadows: true`. A scene without a light gets a default one, which looks flat.
- Graphics for a good-looking 3D game, in `project.json` → `graphics`: `"shadowQuality": "High"`, `"shadowDistance": 60–80`, `"maxLights": 16`, `"toneMapping": "ACES"`, `"exposure": ~1.05`. Large open levels that need shadows beyond ~100 units: raise `shadowDistance` and set `"shadowCascades": 3` or `4` (default 1 = one map), or nearby shadows blur away. `"ambientOcclusion": "High"` (desktop) or `"Low"` grounds objects and darkens pits and corners in sky-lit scenes; it costs about 3 ms GPU per frame on a mid-range phone, so make it an option there. `"indirectDiffuse": "Low"` or `"High"` adds light bounced from lit surfaces on screen (warm sand in shaded pits, coloured walls tinting the ground); use it together with ambient occlusion and make it an option on phones.

## 2. Build levels with a generator that places prefabs

A 3D course has hundreds of entities (road segments, rails, coins, crates, lamps, clouds). Write one Python generator in the project (`Tools/generate_scenes.py`) for the layout and re-run it after every change; regenerating is cheaper than patching JSON. What it writes must stay editable (`funke-game-structure`):

- Every repeated object (crate, coin, lamp, tree, checkpoint) is a **prefab instance** with its position in `Overrides`, not an expanded copy of the entities. Lamps keep their light, particles and sound as child entities of the prefab.
- Generated geometry is for things that are geometry by nature: the road surface, terrain, the welded collision strip. Props and effects are never merged into it.
- The generator owns placement. Prefabs, materials and Data Assets that someone tunes are created once (`create_if_missing`) and not overwritten.

- **Write atomically and only on change**, with `json.dumps(..., ensure_ascii=False)` and UTF-8. **Never round-trip a file with umlauts through PowerShell `Get-Content`/`Set-Content`** (Windows PowerShell 5.1 reads UTF-8 without BOM as ANSI): the result is double-encoded mojibake (`Ã¼`) that the game shows verbatim. Edit generator sources with the Edit tool or Python.
- Keep stable GUIDs for materials/prefabs/textures (fixed strings in the generator; only write a `.meta` if none exists).
- Give every entity a deterministic uuid (counter per scene).

### Rotation and direction conventions (verified)

- `Transform3D.rotX/rotY/rotZ` are Euler degrees and compose as **R = Rz · Ry · Rx** (X first, then Y, then Z; with `rotZ` 0 that is pitch, then yaw; a tilted plank's roll comes last). Local −Z is "forward".
- A segment from `a` to `c` (x, z, y-top): `yaw = atan2(-dx, -dz)`, `pitch = atan2(dy, horizontal)`. **`rotX > 0` lifts the −Z (forward) end.**
- Its up-normal is `(sin(yaw)·sin(pitch), cos(pitch), cos(yaw)·sin(pitch))`, its right vector `(cos(yaw), 0, −sin(yaw))`. Box centre = top-centre − normal · thickness/2.
- An upright spinning coin is a cylinder with `rotX: 90` and the spin in `rotY`.

### Road / path building block

Describe a course as paths of points `(x, z, topY)` with a width; generate one box per segment. This produces long, readable courses quickly (straights, slopes, S-bends, kickers). Put bends only where both neighbouring segments are flat.

### No overlapping geometry (house rule 10) — how to get it right

- **Bends:** neighbouring segments overlap on the inside of a bend. Fill the outside with a round pad (cylinder, `MeshCollider3D` convex) placed **~3 cm below** the road top, and give alternating segments a ~1 cm height offset. Coplanar overlaps otherwise z-fight (flicker).
- **Rails/walls at bends must be mitred:** change the length at each end by `offset · tan(turn/2)` (`offset` = signed lateral distance, `turn` = signed yaw change) and shift the centre by half the difference. Without that, rails cross each other and poke into the road.
- **Props sit on a surface:** lamps inside the road edge (not beside it in the air), crates `0.5 + layer` above the top, coins ~0.9 above the road, spaced with a little gap (crate spacing 1.04, not 1.0).
- Take a screenshot of every bend, ledge and prop group (see §7) before calling a level done.

### Clean courses: generate meshes, not boxes

Boxes per road segment overlap at bends (crossing textures, corner pads, rails with gaps) — it reads as "unfinished". Generate the course as meshes instead (MarbleSky `Tools/meshkit.py` + `road_mesh`/`rail_mesh` in `generate_scenes.py`):
- One mitred cross-section per path point (the same frames feed the welded collision strip), extruded into top (road material), chamfer + sides + bottom (darker edge material) and end caps. World-space UVs (1 repeat = 4 m) so planks/tiles run on through bends and slopes; give those materials `tiling 1`.
- Railings: posts every ~2.4 m + round bars whose rings lie in the mitre plane; keep invisible box colliders for the rails. Put them on the deck, inset ~0.2 m from the edge (frames of `width − 2·inset`) — rails placed beside the road float in the air. Give every road and platform rails by default (gaps where paths join), and keep obstacles placed across the road clear of them.
- Terrain levels (forest, meadow): a height field (function of x, z) sampled every ~2 m → grass triangles + the same quads in the welded collision mesh; draw the dirt path as its own ribbon along the path curve ~5 cm above the grass. Colouring grid cells by "is on the path" gives stair-stepped edges.
- Decor (trees, rocks) must test against the course footprint before placing, or a tree ends up inside a platform.
- Edit an imported mesh through `Mesh.CreateCopy(asset)` + `GetVertices/GetIndices/GetNormals/GetUVs` + `SetData` (the asset stays untouched). Many moving 3D entities: `IJobQuery` over `NativeTransform3D` (see funke-scripting-guide entities-and-queries).
- In-game track editors work with runtime meshes: `Mesh.Create()` + `SetData(positions, indices, normals, uvs)` for the visuals and a `MeshCollider3D` whose `CustomMesh` is a second runtime mesh with the welded road tops (physics rebuilds when the mesh changes). Spawn authored prefabs and configure their scripts directly after `Entity.Instantiate`: enabled prefab scripts already have instances and have run `OnAwake`/`OnEnable`; `OnStart` runs later. Put setup that depends on spawner-supplied fields in `OnStart`. `Entity.Create` gives a Transform2D in projects with the 2D module: swap it for Transform3D.
- Walking player: a `CharacterController3D` (no `Rigidbody3D`), `controller.Move(velocity)` every frame (it persists; zero stops), `controller.Jump(speed)` when `IsGrounded`; it handles gravity, slopes (`MaxSlope`), steps (`StepHeight`) and kinematic platforms. Example: `Examples/CSharpScripting/CharacterController3DExample.cs`. Ground probes, line of sight and area checks: `Physics3D.SphereCast/CapsuleCast/BoxCast`, `RaycastAll`, `OverlapSphere/Box/Capsule` with a reusable buffer and `new QueryFilter3D(layers, ignore: Entity)` to skip yourself (`Github-Docs/Documentation/Engine-Core/Physics-3D.md`).
- Tap/click picking in 3D: `Physics3D.RaycastFromScreen(Input.MousePosition, out hit)` (or `Camera3D.Main.ScreenPointToRay`); `Camera3D.WorldToScreenPoint` for markers over objects. Treat a press that moved less than ~14 px as a tap, the rest as a camera drag, and ignore presses that start on UI (`UIPointer.HoveredEntity != null`).
- Endless tracks: generate chunks with the same layout code as the editor, each starting with a landing + checkpoint and ending in a jump, so chunk seams (separate mesh colliders) are never rolled over; keep 3 ahead, destroy the ones behind, and move the cloud floor and kill height with the marble.
- Ghost runs: record position + scale every 0.05 s of level time and keep the run in `SaveData` (a `float[]`) when it beats the stored one; replay it on a see-through marble without collider.
- Many levels: once a few hand-made levels play well, turn their proven pieces into a cursor-based builder (MarbleSky `Track`: straight, bend, kicker, pad_up, shuttle, planks, beam, island, switch_bridge, slit, heavy, goal — each with the exact gap/jump sizes of the level it came from) and write new courses as short lists of pieces. Ravines in a height field: drop the grid rows inside (edges on grid lines) and add rock walls on the cut edges. Compute the respawn height from the lowest course point, not the start.
- Static platforms/steps: a bevelled platform prefab (mesh + collider) placed as instances. Merge platforms into one mesh per material only after a measured draw-call problem, and keep the prefabs as the source the generator merges from.

### Mechanics that make a marble level fun (all small scripts + static events)

- **Floor switch → channel → SwitchMover:** a trigger plate fires `Activated(channel)`; kinematic gates sink / bridges rise by `Travel` over `Duration`. Put plates where the player must aim or jump (on a step, at the edge, between bumpers).
- **Size portals:** ring trigger sets small/normal/big — `Transform3D.Scale` eased over a few fixed steps (the physics body is rebuilt with velocity kept; lift the marble while growing), mass per size, jump as `VelocityChange` so height doesn't depend on mass. Small fits slits in walls; big (mass ~12) shoves 25 kg blocks and presses heavy plates (`MinMass`). Remember the size at each checkpoint for respawns; pull the camera back for big.
- **Tilting planks** (kinematic, rotZ sine) for balancing; **hurdles** (0.95 m) and **step blocks** for jumping; coins on top as optional rewards.
- **Satisfying feedback:** coin combo climbing a scale (8 pitched clips), coin magnet, landing dust + thud + small camera shake (shake the rotation — position is smoothed), FOV kick on boost, a HUD toast ("Checkpoint!", "Mini-Murmel!", "Zu leicht – werde größer!").
- Verify with dev commands: `player.tp x,y,z`, `marble.size big`, then push forward in an input script and log position/size/switch events; check the normal marble is blocked where it should be (`testing.md`).

### Texture stretching

Primitive UVs are per face and stretch with scale. A 2×1×10 plank stretches its texture 5× along its length. Keep a material's `tiling` matched to typical piece sizes, use separate materials (and `tiling`) for long pieces, or accept a little stretch on wood-like textures where it reads as grain.

## 3. 3D physics recipes (Jolt)

- **Static level geometry:** collider only (`BoxCollider3D: {}`), no `Rigidbody3D`. Moving a static collider's Transform3D teleports it.
- **Player ball:** `Rigidbody3D {type 2, mass 1, linearDrag .25, angularDrag .3, continuous: true}` + `SphereCollider3D {friction .8}`. `interpolate` defaults to `true`; keep it on for anything the camera follows.
- **Pushable props (crates):** a prefab with `Rigidbody3D {type 2, mass .35}` + `BoxCollider3D`, placed as prefab instances with `Overrides: {"Transform3D.posX": …, "Transform3D.rotY": …}`.
- **Pickups / goals / checkpoints:** a collider with `"isTrigger": true`. The script on that entity gets `OnTriggerEnter3D(Collision3D other)`. Identify the player by **singleton** (`other.Other != MarbleMovement.Instance?.Entity`), never by name. Kinematic platforms and crates also enter triggers.
- **Moving platforms:** `Rigidbody3D {type 1}` (kinematic) + a small script that sets `Transform3D.Position` in **`OnFixedUpdate`**. The physics system turns that into a smooth kinematic move that carries the player.
- **Mesh colliders:** `MeshCollider3D {useMeshRenderer: true}`; set `convex: true` for anything dynamic or for bend pads (a concave mesh only collides as static/kinematic).
- **Rolling surfaces = one welded mesh.** A ball hops at every seam between separate box colliders (and between children of one compound), even when the tops are exactly flush. For courses, keep the road boxes visual only and let the generator also write one OBJ of the walkable tops as a shared-vertex triangle strip (mitred at bends) → `MeshCollider3D {useMeshRenderer: false, customMesh: <obj guid>, convex: false}` on a "Course Collision" entity. Rails/walls/props can stay boxes.
- **Grounded check:** use contact normals: in `OnCollisionEnter3D`/`OnCollisionStay3D` set a 2-step counter when `collision.Normal.Y > 0.6`, decrement it in `OnFixedUpdate`. A downward raycast from below the ball misses thin mesh surfaces (it starts beneath them) and a ray from inside hits the ball itself.
- **Grip:** marble `SphereCollider3D {friction 1, bounciness 0}`, road surface friction ~0.9, `gravityScale` ~1.3 so it stays on slopes and doesn't float after crests.
- **Cursor on desktop:** hide it while playing in built desktop games and show it when a pause/result screen is open: a HUD script under `#if FUNKE_BUILD && !FUNKE_ANDROID && !FUNKE_IOS` that sets `Cursor.Visible = panelOpen` and restores `true` in `OnDestroy`. Never in the editor (it would steal the user's cursor).
- **Colliders on child entities** join the nearest `Rigidbody3D` ancestor's body (compound). A body is a trigger only if all its colliders are.
- `OnCollision*3D`/`OnTrigger*3D` go to the scripts of the **body's** entity (the Rigidbody3D entity, or the static collider's own entity).

## 4. Movement feel

- **Steer by velocity, not raw force.** Compute a target horizontal velocity (`input · MaxSpeed`) and apply `AddForce((target − v_horizontal) · Responsiveness, ForceMode3D.Acceleration)`, clamped to a max acceleration. Use a lower gain with no input (gentle braking) and in the air (air control). Raw `AddForce(dir · force)` with an "only push if below max speed" check feels floaty, and slopes make the ball ever faster. Good marble values: MaxSpeed 10, Responsiveness 3.5, MaxAcceleration 22, IdleBraking 0.25, AirControl 0.35, JumpImpulse 6.5.
- **Camera-relative input:** up = away from the camera. With a follow camera that turns with the direction of travel (yaw eased toward `atan2(−vx, −vz)` when horizontal speed > 3), curves stay readable and controls stay intuitive.
- **Follow camera:** position eased with `1 − exp(−k·dt)` (frame-rate independent), using `Time.UnscaledDeltaTime`; set the rotation directly from `(pitch, yaw, 0)`.
- **Portrait screens:** if `Application.AspectRatio < 1`, pull the camera back/up (~1.35×) and widen `Camera3D.FieldOfView` (~78°).

## 5. Smooth motion — measure, don't guess

When the user reports judder or "motion blur", measure with a temporary probe instead of guessing:

1. Add a `probe.motion on|off` dev command that makes the follow camera's `OnUpdate` log one line per frame: `dt`, player position, camera position (format with `CultureInfo.InvariantCulture`). An input script holds the move key for a few seconds.
2. Run it with `Run.ps1 … -InputScript probe.json -Exec "probe.motion on"` from an own exe copy (own log, `testing.md`), and compute with a small Python script: dt mean/σ, player speed and its frame-to-frame σ, σ of the per-frame change of (player − camera).
3. Fix, measure again, and delete the probe.

Root causes found this way, both now fixed in the engine:
- Physics runs at `project.json` `physicsTickRate` (50 Hz by default, configurable from 1–240), so without interpolation the body moves in steps → `Rigidbody3D.Interpolate` (default on, runs before scripts so the camera follows the smoothed pose).
- With VSync the measured frame delta jittered ±25 % while the display advances evenly → the engine snaps the delta to the refresh interval.

Targets after the fix: dt σ < 0.3 ms, camera↔player offset change σ < 0.5 mm per frame.

## 6. Looks

- **Materials** (`.material` JSON, PBR): stone/wood with procedural textures (write PNGs with a tiny pure-Python encoder: `zlib` + `struct`), gold `metallic 1, roughness .22`, glassy player `metallic .25, roughness .06` with a little emissive, goal/coins/lamps with `emissiveColor` + `emissiveIntensity` (2–5) so they glow.
- **Lights:** one shadow-casting sun (`rotX ≈ −40`), small warm `PointLight`s (`intensity 6, range 6`) in lanterns, a coloured point light at the goal.
- **Sky:** set `skyTop`/`skyHorizon`/`skyGround` on the `Camera3D`. For "high in the sky" games make `skyGround` blue too, otherwise the lower half reads as brown ground, and put a layer of cloud meshes ~30 m below the course so there is something underneath.
- **Fog:** `Camera3D` `fog: true`, `fogColor` ≈ the horizon color, `fogStart`/`fogEnd` (e.g. 35/110) so the goal is not visible from the start and the course fades into the sky. Sky dome materials get `"fog": false`. For visible light shafts and glowing lamps use `volumetricFog: true` with `volumetricDensity` 0.02–0.05 instead of a custom shader.
- **Clouds:** clusters of 3–4 flattened spheres (`scale (s, .55s, .8s)`) with a white, slightly emissive material, below and beside the course.

- **Painted skyboxes:** `Camera3D` `"skyboxMaterial": "<material GUID>"` draws a `.material` whose shader targets `Skybox` instead of the gradient: Project panel → Create → Skybox Shader writes a **Panoramic Sky** (equirectangular 2:1 image with tint, rotation, exposure, optional sun), **6-Sided Sky** or **Gradient Sky** shader; `ambientFromSkybox: true` derives the sky ambient from it. For sunset/night/storm themes generate the equirectangular PNG (numpy noise sampled on the unit-sphere direction → seamless), paint the sun/moon at `-forward` of the `DirectionalLight` (`(cos p·sin y, −sin p, cos p·cos y)` for rotation `(p, y)`), and match sun colour/intensity and cloud material to the theme. (MarbleSky's older SkyDome sphere predates skybox materials.) For metal, glass, wet or water surfaces set `"environmentLighting": true` on the Camera3D: they then reflect the actual sky (or an `environmentMap` HDR panorama), blurred by roughness, instead of the three gradient colours.
- **Animated characters:** a rigged `.glb` (skin + clips) on a `SkinnedMeshRenderer`; one small script calls `Play("Idle"/"Run"/"Jump", 0.15f)` from the movement state every frame (re-playing the running clip is a no-op). Attach held items with `TryGetBone`. With many animated characters set `"animationDistanceRate": true` in `project.json` `graphics` (far ones skin every 2nd / 4th frame) and `cullingMode: 1` (Cull Pose) on crowds that may leave the view; keep the player on the defaults.
- **Own 3D models:** model them in Blender (Python in background mode is fine), keep the `.blend` and export glTF or OBJ (`game-blender-pipeline`); one model per reusable piece. Plan the parts first: ask whether buildings and level pieces should be a modular kit on a grid, and keep moving, swappable and reused parts as separate objects with sockets for effects (`game-blender-pipeline` → *Plan the parts*, *Modular kits*). A multi-part `.glb` becomes a prefab with one child per part through **Import Scene as Prefab**. Code-written OBJ files (`v`/`vt`/`vn`, counter-clockwise front faces, the loader flips `vt.y`) are only for geometry that follows level data, such as roads and terrain. `MeshRenderer {"mesh": 0, "customMesh": "<guid>", "material": …}`.

## 6b. Effects with Particle System 3D

`ParticleSystem3D` gives fire, smoke, sparks, dust, pickups and explosions without custom code. Full settings, more recipes checked in screenshots and the 2D counterpart: `funke-component-particles` (its torch fire is tuned lower than the row below: speed 1.6, lifetime 0.9). Put each effect on its **own child entity** with a `Transform3D` (one particle system per entity; it conflicts with `ParticleSystem2D`), so you can offset it and toggle it independently. Verified-looking presets (from a test scene, screenshot-checked):

| Effect | Key values |
|---|---|
| Fire / torch | `shape 2` (cone, opens along local **+Y**, no rotation needed), `radius .25`, `coneAngle 12`, `speed 2.5`, `speedVariation .3`, `lifetime 1.2`, `lifetimeVariation .3`, `size .45`, `emitOverTime 120`, `color` orange, **`blendMode 1`** (additive), scale curve 1 → 0.1, color gradient yellow-white → red, alpha 1 → 0 |
| Smoke | `shape 1` (hemisphere), `speed .8`, `lifetime 3`, `size .6`, `emitOverTime 20`, grey `color` with `a .6`, `blendMode 0`, `randomRotation`, `angularVelocity 30`, scale 0.5 → 2, alpha keys 0 → 1 (at 0.2) → 0 |
| Spark burst / explosion | `shape 0`, `emitFromSurface`, `radius .1`, `speed 5`, `speedVariation .4`, `size .08`, `emitOverTime 0`, `useGravity`, additive, alpha 1 → 0, `bursts [{count 80, interval 1}]` — or `emitOverTime 0`, no bursts, `playOnAwake false` and call `Emit(80)` from a script |
| Pickup sparkle | sphere, `radius .4`, `speed .3`, `size .1`, `emitOverTime 15`, additive, gold color, alpha fade; child of the coin |
| Dust trail behind the player | child of the player, `simulationSpace 1` (World: particles stay behind), hemisphere, `speed .3`, `size .3`, Alpha, light brown, set `EmitOverTime` from script by speed (0 when airborne) |

Rules that matter:
- **Additive** for anything that glows (fire, sparks, magic, coins) — it never needs sorting and brightens what is behind it. **Alpha** for smoke and dust; Alpha particles sort within their system, but two overlapping Alpha systems can sort wrongly — keep big smoke columns apart.
- **Always fade out** with `colorOverLifetimeAlphaKeys` ending at `a 0`, otherwise particles pop out of existence.
- **World vs Local:** World (default) for trails and smoke from moving things; Local for effects that must stay attached (a shield aura, a jet flame on a moving ship).
- No texture = soft round dots, which already look good for fire/sparks/dust. A texture (`"texture": "<GUID>"`) is drawn as-is on the billboard; use a soft-edged PNG with transparent background, not a hard square.
- Size is in world units: 0.05–0.15 for sparks, 0.3–0.6 for flames, 0.5–2 for smoke (grow it with the scale curve).
- One-shot effects from scripts: `GetComponent<ParticleSystem3D>()!.Emit(n)` works even while stopped; `Stop()` lets live particles finish, `Clear()` removes them.
- **Shared burst emitters:** one `EffectsPlayer` entity per effect kind that a script moves to the event position and calls `Emit(n)` on (bursts at destroyed things, such as a collected coin, must come from such a shared emitter). `Emit` uses the emitter's current world pose (fixed 2026-10-15; older engines emitted at the previous position).
- Particles are unlit by default and drawn after all meshes; very bright additive effects next to emissive materials read as "glowing" without bloom. Set `lit` true for smoke/dust that should darken at night or pick up a torch's color, and `softFadeDistance` (0.2–1) for smoke or fog lying on the ground or touching walls, so it doesn't cut hard lines into them.
- **Seeing them:** in the Editor View particles only move while a selected system is previewed (Play overlay bottom right) or in play mode. For screenshots run the Runtime (`Run.ps1 -App Runtime … -ScreenshotAt 0.3s,2.5s`): the first shot catches the first burst, the second the steady state.

## 7. UI for PC and mobile (landscape + portrait)

- `project.json`: `"uiReferenceWidth": 1200, "uiReferenceHeight": 1200, "uiScaleMode": "Fit"`, `"mobileOrientation": "Portrait"` for a vertical phone game.
- Every UI root and full-screen panel: `RectTransform2D` with `"fillParent": true` (it spans the safe area). Anchor HUD items to corners/edges; keep centred panels ≤ ~900 wide so they fit portrait.
- **Text above panels:** a `TextRenderer` inside a panel needs a higher `sortOrder` than the panel's `Image` (e.g. panel 15–16, text 17, button 20, button label 21), or it draws behind it.
- **Touch controls only on mobile:** wrap the decision in `#if FUNKE_ANDROID || FUNKE_IOS` (the build defines them per platform) and add a `ShowOnDesktop` bool field for testing in the editor. Disabling the controls' own entity in `OnAwake` hides them on PC.
- **Two thumbs = read touches.** UI Buttons/Toggles react to every finger (two can be held at once), but sliders, scroll views and `Input.MousePosition` only see the first finger. For a joystick plus a jump button, loop `Input.GetTouch(i)`: a finger whose `Began` lands on the jump button (hit-test `RectTransform.Position`/`Size`) jumps, the first other finger drives the stick until its `Ended`. Keep a mouse path for desktop testing.
- Menus: house rule 9 (title + Play/Quit, separate level select with cards, unlock progression via the saved results).
- **Sprites, not flat rectangles:** generate each button/panel/card sprite (white, rounded, vertical gradient, darker outline and bottom lip; 4× supersampled) and draw it with `Image` 9-slice (`"imageType": 1`, `border`, `borderScale`) so one sprite serves every size; tint white sprites with the `Button`/`Image` colour and bake material buttons per colour (`funke-game-art` → `references/ui-art.md`). Icons are white on transparent; coins, stars and the logo are coloured. Put a screen's content in a centred 1200×1200 child so title, grid and back button stay together in portrait.
- **Shop/skins:** coins banked into a `Wallet` (PlayerPrefs) at the goal; skins are `SkinData` Data Assets (name, price, `Material`, preview `Texture`) listed in a `SkinCatalog` asset; the marble applies `skin.Material` to its `MeshRenderer`. `Material`/`Mesh` script and Data Asset fields are wireable, so no `Material.FromAssetUUID` and no "library" entities of disabled children (MarbleSky's older workaround).
- **Polish:** a `ScreenFader` (full-screen overlay child, switched off when transparent) that `SceneFlow.Load` fades out through; a `PopIn` (scale 0.86 → 1 with overshoot) on every panel; three stars per level (finished / all coins / no falls) on the result panel and the level cards.
- **Shipping:** build with the Release profile (`funke build --release`); the statistics and log windows are then off unless `project.json` sets `showRuntimeStats` / `showRuntimeLogs` to `true` (on phones they cover the pause button).

## 8. Verify like this

- **Scripts:** the Runtime loads `<Project>/bin/<its config>/`. `Run.ps1 -App Runtime` refreshes `Packages/Funke-ScriptCore` and compiles the game in its config (Release by default) before every run; compiling by hand, run `funke package refresh` first and name the csproj (`dotnet build <Name>.csproj -c Release`; new projects also hold a non-MSBuild `bolt.proj`). A Debug-only build makes the Runtime silently run the old DLL (no script markers in the log is the tell).
- `funke validate --project <root>` (engine load test) + `funke_game_tool.py validate <root>`: both must report 0 errors / 0 warnings.
- `scripts\dev\Run.ps1 -App Runtime -Project <root> -ExtraArgs "--scene=Level3" -ScreenshotAt 1s,4s`: game-time shots start after the splash and the scene load, so no guessing of wall-clock seconds.
- **Screenshot a specific spot:** an input script with `command` steps (`player.tp …`, `camera.look …`, `ui.open results`) followed by a `screenshot` step, instead of editing the generated scene.
- **Win flow:** an input script that runs `game.win` (or teleports into the goal) proves goal → result panel → saved best time; run it with an own `--prefs-profile` so no fake results reach the real saves, and delete that profile folder afterwards.
- None of this proves the game is fun or beatable; say so and give the user a short play-test checklist.

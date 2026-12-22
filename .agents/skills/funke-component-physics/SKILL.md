---
name: funke-component-physics
description: "Funke physics components in scenes and prefabs: Rigidbody2D, BoxCollider2D, CircleCollider2D, PolygonCollider2D, Rigidbody3D, BoxCollider3D, SphereCollider3D, CapsuleCollider3D, MeshCollider3D, CharacterController3D and PhysicsLayer. Body types, mass, damping, gravity scale, interpolation, freeze axes, bullet/continuous collision, compound bodies, sensors and triggers, contact events, friction and bounciness, layers, masks and the collision matrix, the Funke.Physics2D/3D modules. Use when giving entities physics, choosing a collider, building a physics prefab, or when bodies fall through, never collide, do not fire callbacks or ignore their layer."
---

# Physics components

Scripting the bodies (velocity, forces, callbacks, queries) is `funke-script-physics`; joints are `funke-component-joints`. This skill is about which components an entity gets and how they are set up.

## Turn the module on first

`funke create` enables neither physics module. Without it the components load and do nothing (bodies never fall, `GetComponent<Rigidbody2D>()` is null), and `funke validate` warns: "physics component(s) ... need engine module Funke.Physics2D".

```powershell
funke package add Funke.Physics2D   # Box2D 3; also enables Funke.2D
funke package add Funke.Physics3D   # Jolt; also enables Funke.3D
```

2D and 3D never interact: an entity has a Transform2D or a Transform3D. Thousands of simple 2D bodies: package Funke.Physics (`funke-package-fast-physics`).

## Which component for what

| Need | 2D | 3D |
|---|---|---|
| Moves under gravity and forces (crate, ball, debris, ragdoll part) | `Rigidbody2D` Dynamic + collider | `Rigidbody3D` Dynamic + collider |
| Moved by script/animation, pushes others (platform, door slab, elevator) | `Rigidbody2D` Kinematic | `Rigidbody3D` Kinematic |
| Never moves (floor, wall, level) | collider only, no Rigidbody | collider only, no Rigidbody |
| Walking player or NPC | Dynamic `Rigidbody2D`, `freezeRotation` | `CharacterController3D` (not a Rigidbody) |
| Box-shaped thing | `BoxCollider2D` | `BoxCollider3D` |
| Ball, round enemy, wheel, pickup | `CircleCollider2D` | `SphereCollider3D` |
| Humanoid, pill-shaped actor, limb | `CapsuleCollider3D` (2D: circle or box) | `CapsuleCollider3D` |
| Rock, hull, ramp, terrain chunk | `PolygonCollider2D` (concave outline OK) | several primitives, or `MeshCollider3D` `convex` |
| Ground line, slope, one-way surface of any length | `PolygonCollider2D` `edge: true` | static `MeshCollider3D` |
| Level geometry from a mesh | `PolygonCollider2D` paths | static `MeshCollider3D` (`convex: false`) |
| Zone that only reports overlap (pickup, checkpoint, kill zone) | collider `sensor: true` | collider `isTrigger: true` |
| Collision group / filter | `PhysicsLayer` + matrix; 2D also `collisionMask`, `groupIndex` | `PhysicsLayer` on the body owner + matrix |

Character controller vs Rigidbody3D: the controller walks, climbs steps and slopes, rides kinematic platforms and is steered with `Move`/`Jump`, and by default is invisible to raycasts, triggers and other controllers and cannot push dynamic bodies. `hasBody: true` gives it a solid capsule for all of those (its own raycasts must then ignore its entity), `pushStrength` (newtons, 200 moves a 10 kg crate) lets it push. Anything that should roll, tumble or be knocked over is a Rigidbody3D.

## Composition

- **Physics root, visual children.** The root entity holds the Rigidbody, its colliders and the gameplay scripts. The sprite or mesh is a child named `Visual`; particles, lights and sounds are further children named after their role. Art can then be swapped or rescaled without touching physics, and the collider keeps the gameplay size.
- **Size the collider, not the root.** Keep the root's scale at 1 and set the collider size (`localSizeX/Y`, `radius`, `size`); scale the `Visual` child to match. Every collider multiplies its size by the entity's world scale, so a scaled root silently rescales physics too.
- **Colliders are gameplay shapes, not the render mesh.** A crate is one box; a car is a box body plus wheel circles; a character is a capsule. Dynamic objects use primitives. `MeshCollider3D` is for static (or kinematic) level geometry; a rolling course may use one welded static surface mesh (`funke-make-a-game` → `references/3d-games.md` §3).
- **Compound shapes:** extra colliders on child entities, never extra Rigidbodies (see below). In 2D an entity holds at most one collider, so compounds always use children.
- **Reusable physics objects are prefabs** (crate, barrel, enemy, projectile). Instances override only what differs: `"Overrides": {"Rigidbody3D.mass": 40}`. Mass, friction, bounce, speeds live in the Inspector or a Data Asset (`funke-script-assets-and-saves`), never as constants in a script that writes them at `OnStart`.
- **Constraints are joints**, not scripts that copy positions between bodies (`funke-component-joints`).
- Triggers that belong to an object (a pickup radius, a hitbox) are child entities with their own sensor/trigger collider, so the solid shape stays separate.

## Rigidbody2D (`Rigidbody2D`)

| Inspector | Key | Default | Notes |
|---|---|---|---|
| Body Type | `bodyType` | 2 | 0 Static, 1 Kinematic, 2 Dynamic |
| Gravity Scale | `gravityScale` | 1 | 0 = floats (verified) |
| Mass | `mass` + `massOverridden: true` | from colliders | Without `massOverridden` the key is ignored and mass = Σ density × area |
| Linear / Angular Damping | `linearDamping`, `angularDamping` | 0.1 / 0 | Dynamic only; a Kinematic body keeps its velocity |
| Freeze Position X/Y, Rotation | `freezePositionX/Y`, `freezeRotation` | false | `freezeRotation` keeps the authored angle: a box spawned at 30° rests on its corner (verified) |
| Continuous (Bullet) | `bullet` | false | Fast small bodies (projectiles) against other moving bodies |
| Interpolate | `interpolate` | true | Smooth drawing between 50 Hz steps; written only when off |
| Compound Children | `compoundChildren` | false | Child colliders become shapes of this body |

## 2D colliders

Shared keys on `BoxCollider2D`, `CircleCollider2D`, `PolygonCollider2D`:

| Inspector | Key | Default | Notes |
|---|---|---|---|
| Offset | `centerX/Y` | 0 | meters, not scaled |
| Sensor | `sensor` | false | Overlap only; `OnTrigger*2D` fires without Contact Events |
| Contact Events | `registerContacts` | false | `OnCollision*2D` runs only when at least one of the two colliders has it (verified: the box without it got no callback) |
| Friction / Bounciness / Density | `friction`, `bounciness`, `density` | 0.3 / 0 / 1 | Density in kg/m²; a sensor still adds density × area, use 0 for weightless triggers |
| Layer | `layer` | 1 (Default) | Membership bits; replaced by a `PhysicsLayer` component on the entity |
| Collides With | `collisionMask` | all bits | Both sides must accept each other |
| Group Index | `groupIndex` | 0 | Same negative = never touch (ragdoll, vehicle parts); same positive = always |

- Box: `localSizeX/Y` (default 1, multiplied by the world scale). The legacy `scaleX/Y` keys are absolute sizes; write `localSize`.
- Circle: `radius` (default 0.5) × the larger scale axis.
- Polygon: first path `"points": [{"x":..,"y":..}, ...]`, more paths in `"paths": [[x0,y0,x1,y1,...]]`, `sizeX/Y` scale them. Up to 8 convex points, or an ordered concave outline (split automatically, verified with a 5-point concave rock). `"edge": true` makes open lines that collide on the left of their direction (a line drawn left to right is solid on top; a ball rolled down a 2-point edge slope).

## Rigidbody3D and 3D colliders

| Rigidbody3D | Key | Default | Notes |
|---|---|---|---|
| Body Type | `type` | 2 | 0 Static, 1 Kinematic, 2 Dynamic (note: not `bodyType`) |
| Mass | `mass` | 1 | kg |
| Linear / Angular Drag | `linearDrag`, `angularDrag` | 0.05 / 0.05 | |
| Gravity Scale | `gravityScale` | 1 | |
| Continuous Collision | `continuous` | false | Fast bodies against thin colliders |
| Interpolate | `interpolate` | true | Keep on for anything a camera follows |
| Freeze | `freezePosX/Y/Z`, `freezeRotX/Y/Z` | false | All three rot freezes keep a 30° tilt resting on an edge (verified) |

All 3D colliders: `center` {x,y,z}, `isTrigger`, `friction` (0.5), `bounciness` (0, up to 1). Sizes are local and the world scale applies.

| Collider | Keys | Defaults |
|---|---|---|
| BoxCollider3D | `size` {x,y,z} | 1,1,1 |
| SphereCollider3D | `radius` | 0.5 (× largest scale axis) |
| CapsuleCollider3D | `radius`, `height` (end to end), `direction` 0 X / 1 Y / 2 Z | 0.5, 2, 1 |
| MeshCollider3D | `useMeshRenderer`, `mesh` (primitive), `customMesh` (mesh GUID), `convex` | true, 0 Cube, 0, false |

A non-convex mesh on a dynamic body falls back to its convex hull with a warning. Trigger colliders beside solid ones report overlaps separately and follow the body; with only triggers the whole body is one. Friction is averaged over the body's colliders, bounciness takes the highest. 3D has no contact-events flag: `OnCollision*3D` and `OnTrigger*3D` always fire on the body entity's scripts (verified).

`CharacterController3D`: `radius` 0.4, `height` 1.8, `center` (0, 0.9, 0) (origin at the feet), `maxSlope` 45°, `stepHeight` 0.3, `skinWidth` 0.02, `gravityScale` 1, `interpolate` true, `hasBody` false, `pushStrength` 0. Sizes ignore the entity's scale. It cannot share an entity with a Rigidbody3D or a collider; put the model under a `Visual` child. Hit zones and sensors are further children, each a trigger collider with a kinematic Rigidbody3D (Physics-3D.md, "A figure with body, hit zones and sensors").

## Compound bodies

- **3D:** colliders on children without their own Rigidbody3D always join the nearest Rigidbody3D ancestor's body.
- **2D:** only with `compoundChildren: true` on the parent's Rigidbody2D; otherwise each child collider is a separate static body that does not move with the parent. Verified: an L-shaped body (root box + child leg) fell and tipped as one.
- Callbacks reach the owner's scripts (2D also the touching child's); `Collision2D.Collider` / `RaycastHit2D.Collider` name the part that was hit.
- A child that should move on its own (a wheel, a door leaf) gets its own Rigidbody and a joint.

## Layers and the collision matrix

Project Settings > Physics: up to 64 named layers (`Default` 0, `UI` 1, `Player` 2, `Enemy` 3, `World` 4, `Pickup` 5 in new projects) and a symmetric collision matrix (`project.json` `physicsLayers.collisionMasks`, one 64-bit row per layer). It applies to 2D and 3D contacts and triggers, not to queries.

- **Membership comes from the `PhysicsLayer` component**: `"PhysicsLayer": {"mask": 16}` (a bit mask: World = 1 << 4 = 16). C# `Entity.Layer = PhysicsLayer.FromName("World")` writes the same component.
- **2D:** without the component, the collider's own `layer` key is used. With it, the component wins (verified: collider `layer: 1` + `PhysicsLayer` Pickup fell through a World floor when the matrix disabled Pickup × World). `collisionMask` filters further (verified: a mask without bit 4 fell through the World floor).
- **3D colliders have no `layer` key**; `funke validate` reports it as "keys the engine never reads". Put `PhysicsLayer` on the **body owner**: the Rigidbody3D entity of a compound, or the static collider's own entity. A `PhysicsLayer` on a compound child is ignored (verified: a Default-layer body with a Pickup child still landed; a Pickup owner with a Default child fell through). No component = Default.
- The entity-level `"layer"` key that `funke schema scene` lists is not read by the loader; use `PhysicsLayer`.
- Query masks (`Physics2D/3D` raycasts and overlaps) select memberships directly and ignore the matrix.

## Recipes

```jsonc
// 2D crate prefab root (Visual child carries the SpriteRenderer, scale 1.2 x 1.2)
{ "uuid": "1", "name": "Crate", "Transform2D": {"posX": 0, "posY": 0},
  "Rigidbody2D": {"bodyType": 2, "mass": 4, "massOverridden": true},
  "BoxCollider2D": {"localSizeX": 1.2, "localSizeY": 1.2, "friction": 0.6, "registerContacts": true},
  "PhysicsLayer": {"mask": 16} }

// 3D pickup: static trigger on the Pickup layer, the mesh and sparkle particles are children
{ "uuid": "2", "name": "Coin", "Transform3D": {"posY": 1},
  "SphereCollider3D": {"radius": 0.5, "isTrigger": true}, "PhysicsLayer": {"mask": 32},
  "Scripts": [{"className": "Coin", "type": "Managed"}] }
```

- **Moving platform:** Kinematic body moved in `OnFixedUpdate` (velocity, or `Transform3D.Position` for 3D, which becomes a smooth kinematic move). A dynamic box placed on a kinematic 2D platform rested on it (verified).
- **Projectile:** Dynamic, `gravityScale` 0 for straight shots, `bullet`/`continuous` on, a small circle/sphere, prefab spawned from a pool.
- **Bouncy ball:** circle/sphere with `bounciness` 0.8; floors keep 0.
- **One-way or sloped 2D ground:** `PolygonCollider2D` `edge: true` on a static entity.

## C# API

`Rigidbody2D`, `Collider2D` (`IsSensor`, `ContactEvents`, `Layer`, `CollisionMask`, `Friction`, `Bounciness`, `Density`, `GroupIndex`), `BoxCollider2D`, `CircleCollider2D`, `PolygonCollider2D` (`SetPoints`, `SetPaths`), `Rigidbody3D`, `Collider3D` (`Center`, `IsTrigger`, `Friction`, `Bounciness`), `MeshCollider3D` (`Convex`, `CustomMesh`), `CharacterController3D`, `Entity.Layer`, `PhysicsLayer`. Callbacks, forces and queries: `funke-script-physics`. Check a member with `funke api show <Type>` (exit 1 = it does not exist).

## Common mistakes

- Physics module not enabled: everything is inert. Read `funke validate`.
- Sprite or mesh on the physics root, scaled to fit the art: the collider scales with it, and swapping the art breaks gameplay.
- `MeshCollider3D` of the render mesh on a dynamic prop (slow, falls back to a hull); a collider shaped like the art instead of the gameplay.
- A Rigidbody on every child of one object; or 2D child colliders without `compoundChildren`, which stay behind as static bodies.
- `OnCollisionEnter2D` that never fires: no `registerContacts` on either collider.
- `"layer"` on a 3D collider or on the entity: ignored. Use `PhysicsLayer` on the body owner.
- `"mass"` in 2D without `"massOverridden": true`: ignored.
- `"bodyType"` on Rigidbody3D (the key is `type`) or `"type"` on Rigidbody2D.
- 2D scene rotations are radians (`"rotation": 0.5236` = 30°), 3D `rotX/Y/Z` are degrees.
- Setting positions of dynamic bodies every frame instead of velocity/forces; a Rigidbody3D for the player instead of `CharacterController3D`.
- Physics values hard-coded in scripts instead of Inspector or Data Asset values.

Exact keys: `funke schema scene`. Docs: `Github-Docs/Documentation/Engine-Core/Physics-2D.md`, `Physics-3D.md`, `Physics-Layers.md`. Related: `funke-script-physics`, `funke-component-joints`, `funke-components-guide`, `game-physics`.

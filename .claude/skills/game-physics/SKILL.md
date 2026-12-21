---
name: game-physics
description: "Implement stable gameplay physics and destruction: fixed-step simulation, units, collision layers, fast-moving objects, transform ownership, breakable objects and debris. Use when physics behaves differently at different frame rates, objects tunnel, jitter or stack badly, or when adding destructible environments."
---

# Gameplay physics

## Simulation

- Simulate at a fixed step with consistent units. Rendering interpolates between steps.
- Define collision layers and which layers interact.
- Use continuous collision detection for fast objects, or cast along the movement path.
- One owner per transform: either the physics body moves an object or a script does, never both in the same frame.
- Test: high speed, varying frame rates, slopes, stacking, and every place the game assumes determinism.

## Destruction

1. Define the breakable states and how collision changes in each.
2. Pre-fracture, or bound the runtime fracture.
3. Visual debris is cosmetic. The structural state is authoritative and is what gets saved.
4. Pool debris and cap its count.

Test repeated hits, collision updates, save and load. Measure the debris budget. Destruction never blocks required progression.

## Done when

- Behaviour is the same at low and high frame rates.
- No tunnelling at the fastest speed the game allows.
- Destroyed state survives save and load, and debris counts return to baseline.

## In Funke

- Physics is an optional module: `funke package add Funke.Physics2D` or `Funke.Physics3D`. Without it bodies and colliders do nothing and `GetComponent<Rigidbody2D>()` returns null; `funke validate` warns.
- 2D: `Rigidbody2D` with colliders, `Physics2D.Raycast/Overlap*`, triggers, `PhysicsLayers.Mask`. Collider `layer` must be non-zero, and `OnCollisionEnter2D` needs `registerContacts: true`. 3D: `Rigidbody3D` with Jolt colliders, `Physics3D.Raycast`.
- Physics code goes in `OnFixedUpdate`. `Rigidbody2D` interpolation is on by default.
- The F8 overlay draws physics shapes. Reference: `Github-Docs/Documentation/Engine-Core/Physics-2D.md`, `Physics-3D.md`, `Physics-Layers.md`; scene keys in `funke-make-a-game` → `references/scene-json-components.md`.
- Reproducible runs for frame-rate tests: `funke run --fixed-step=30` against `--fixed-step=120`.

## Related skills

`game-feel`, `game-combat`, `game-blender-pipeline` (collision meshes), `game-vfx`, `game-persistence`, `game-performance`.

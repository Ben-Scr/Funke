---
name: game-combat
description: "Design and implement combat: attack phases and telegraphs, hit volumes, damage rules, invulnerability, cooldowns and counterplay. Use when adding weapons, attacks, enemies that fight or damage systems, or when combat feels unfair, unreadable or weightless."
---

# Combat

## Rules

- Every attack has phases: anticipation (the telegraph), active, recovery. The player can read the telegraph in time to respond.
- Define hit volumes, damage rules, invulnerability windows and cooldowns as data. Hit volumes are authored shapes, not the sprite's opaque pixels, unless that is a deliberate choice.
- Each threat has counterplay: dodge, block, range, interrupt or positioning.
- The game state decides hits and damage. Animation, effects and sound follow the confirmed event.

## Roles

- Weapons and enemies differ by role (range, tempo, area, risk), not only by numbers.
- Difficulty comes from behaviour and combinations, not from inflated health or perfect aim (`game-ai`).

## Done when

- Hit timing matches the visible contact frame.
- Simultaneous attacks, trades, hits during invulnerability and hits on a dying target resolve by a defined rule.
- Each hit plays its feedback exactly once (`game-feel` → Impact).
- Fairness was checked in play: telegraphs are readable and encounters can be won without taking unavoidable damage.

## In Funke

- 2D: `Rigidbody2D` with trigger colliders for hit volumes, `Physics2D.Overlap*` and `Raycast` for instant checks, `PhysicsLayers.Mask` to separate teams. `OnCollisionEnter2D` needs `registerContacts: true` and a non-zero collider `layer`. 3D: Jolt colliders and `Physics3D.Raycast`. The physics module must be installed (`funke package add Funke.Physics2D` or `Funke.Physics3D`).
- Attack timing: `Animator` animation events on `.anim` clips, so the damage frame and the visible frame are the same key.
- Weapon and enemy stats: Data Assets.
- Test attacks in isolation with a `[DevCommand]` that spawns the attacker and forces the attack.

## Related skills

`game-feel`, `game-ai`, `game-balancing`, `game-animation`, `game-vfx`, `game-physics`.

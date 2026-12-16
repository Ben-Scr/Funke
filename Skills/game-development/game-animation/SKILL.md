---
name: game-animation
description: "Plan and review game animation as a whole: the motion bible, state and transition inventory, event timing, interruption rules, and polish such as secondary motion and easing. Use for any animation creation or review before going into 2D or 3D specifics, and when animations snap, slide, fire events twice or feel inconsistent between clips."
---

# Animation

Load `game-animation-2d` for sprites and cut-out rigs, `game-animation-3d` for skeletal and 3D object motion, `game-ui-animation` for interface motion. This skill holds what they share.

## Motion bible

Before producing clips, write and version: character identity and proportions, coordinate conventions, scale, facing, pivots, locomotion speed and cadence, timing in seconds, easing, how far exaggeration goes, contact poses, event markers and interruption rules. List the approved reference clips. UI has its own motion tokens. Unrelated actions do not share one duration.

## Workflow

1. Inventory every state and transition: direction changes, repeated actions, damage, death, equipment changes, interrupted actions. Define entry and exit poses and priorities.
2. Give each action anticipation, contact and recovery. Visual contact, sound and effects line up with the game event that decides the outcome. An event fires once, also across a loop, a blend or a re-entry.
3. Implement one representative clip and one transition before the rest.
4. Compare new clips with the approved references side by side at normal speed and slowed down: identity, silhouette, scale, contact points, cadence, pose continuity. Intended squash and stretch is different from drift.
5. Test transition pairs, rapid input, loop seams, low and high frame rates, pause and resume, time scaling. What the eye samples never changes gameplay.

## Transitions

- Define the state graph, priorities, blend durations and interruption rules.
- Synchronize locomotion phases, so a walk blends into a run on the same foot.
- An interrupted action continues from the current pose, not from the start of the next clip.
- Test rapid reversals, death during another action and repeated input. Events fire once and no pose jumps.

## Polish

1. Check anticipation, contact, follow-through and recovery. Timing serves gameplay; no added input delay.
2. Secondary motion, pose offsets and easing fit the weight of the thing. Feet and hands stay planted where they touch.
3. 2D keeps the pixel grid and anchors. 3D keeps rig layers and attachments. No interpolation that breaks the style.
4. Loops do not snap at the boundary.

## Do not

- Generate frames independently without a shared reference.
- Hide inconsistent poses behind blur, crossfades or particles.
- Replace required skeletal animation with rigid primitive motion without approval.
- Claim animation quality from a successful build.

## Done when

- The motion bible and the state inventory exist; each clip has a reference or a written rationale.
- Contact and event timing are inside the stated tolerance, with no doubled or missed event.
- The transition and interruption matrix passes at target frame rates. Untested states are listed.

## In Funke

- `Animator` with `.anim` clips and `.animctrl` controllers: states, transitions, blend trees, keyframes on component and script fields, and animation events. Guide: `Github-Docs/Documentation/Engine-Core/Animation.md`.
- Put gameplay events (damage frame, footstep, spawn projectile) on the clip as animation events so the visible frame and the game event are the same key.
- Frame-by-frame review: `funke run --fixed-step=60 --screenshot-at=…` with frame-based times (`300f, 301f, 302f`) gives consecutive frames of a transition.

## Related skills

`game-animation-2d`, `game-animation-3d`, `game-ui-animation`, `game-feel`, `game-combat`, `game-audio`, `game-character-design`.

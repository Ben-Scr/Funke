---
name: funke-component-joints
description: "Funke joint components in scenes and prefabs: DistanceJoint2D, RevoluteJoint2D, PrismaticJoint2D, WeldJoint2D, WheelJoint2D, DistanceJoint3D, HingeJoint3D and FixedJoint3D. Connected body, anchors, limits, motors, springs, which side holds the joint, breaking from a script, and tested recipes for door hinges, ropes and chains, car wheels with suspension, swinging lamps, drawbridges, elevators and ragdoll-like chains. Use when connecting two bodies, building anything that swings, hangs, slides, rotates around a pivot or is driven by a motor, or when a joint does nothing, turns the wrong way or flies apart."
---

# Joints

Bodies and colliders are `funke-component-physics`; reading and driving joints from C# is summarised below and in `funke-script-physics`. The physics module must be on (`funke package add Funke.Physics2D` / `Funke.Physics3D`).

## Which joint

| Need | 2D | 3D |
|---|---|---|
| Door, lever, flap, drawbridge, pendulum arm, wheel on an axle | `RevoluteJoint2D` | `HingeJoint3D` |
| Car or cart wheel with suspension and drive | `WheelJoint2D` | (none: hinge + script, or a kinematic rig) |
| Elevator, piston, sliding door, suspension strut | `PrismaticJoint2D` | (none) |
| Rigid rod, pendulum bob on a stick | `DistanceJoint2D` (no spring) | `DistanceJoint3D` `minDistance` = `maxDistance` |
| Slack rope (only pulls when taut) | `DistanceJoint2D` spring 0 Hz + limit | `DistanceJoint3D` `minDistance` 0 |
| Spring, bungee | `DistanceJoint2D` spring (Hz, damping) | `DistanceJoint3D` `springFrequency` |
| Glue two bodies (breakable parts, attachments) | `WeldJoint2D` (0 Hz rigid, >0 springy) | `FixedJoint3D` |
| Chain, ragdoll-ish limb chain | `RevoluteJoint2D` per link, limits | `HingeJoint3D` per link, limits |

Not available (Physics-2D.md, Physics-3D.md): break force/torque, 3D slider, cone, six-DOF and ragdoll joints, hinge springs, mouse/motor/pulley/gear joints. Breaking is done from a script (below). A part that should follow another rigidly but never be torn off is simply a compound child, not a joint.

## Composition

- **Use joints instead of scripts that move bodies** to fake a constraint (copying positions each frame, forcing a pendulum angle). The solver handles collisions, mass and limits; scripts only set motor speeds or targets.
- Every jointed part is its own physics root (Rigidbody + primitive colliders) with art in a `Visual` child, as in `funke-component-physics`. Lights, particles and sounds of a lamp or a door are children of the moving part.
- **Put the joint on the fixed side**, the moving part as Connected Body. Angles, translations and motor speeds are those of body B (Connected Body) relative to body A (the joint's entity). Verified in 2D and 3D: with the joint on a drawbridge and the world as Connected Body, motor +0.8 rad/s with limit 0..1.4 swung the bridge **down** 80°; with the same joint on a static anchor entity and the bridge as Connected Body it swung **up** 80°. The anchor entity can be a Rigidbody with Body Type Static and no collider (verified in 2D and 3D).
- A whole mechanism (car, door in its frame, lamp on its hook, rope) is **one prefab**. Connected Body references inside a prefab stay inside it. Limits, motor strengths, spring rates are Inspector values or Data Asset values, not constants in code.
- An entity holds at most one joint of each type. A chassis with two wheel joints puts each on a child of the chassis that has a small collider (the child becomes part of the chassis with `compoundChildren`), see the car recipe.

## Shared settings

| Inspector | 2D keys | 3D keys | Default | Notes |
|---|---|---|---|---|
| Connected Body | `connectedBody` | `connectedBody` | empty = world | the other entity's `uuid` as a string |
| Anchor | `anchorX/Y` | `anchor` {x,y,z} | 0 | joint point in body A's frame, meters, not scaled |
| Auto Connected Anchor | `autoConfigureConnectedAnchor` | same | true (false on distance joints) | pins B's anchor where Anchor is at build time |
| Connected Anchor | `connectedAnchorX/Y` | `connectedAnchor` | 0 | B's frame, or **world** space without a Connected Body; used only when auto is off |
| Collide Connected | `collideConnected` | same | false | jointed bodies pass through each other |

- The joint is built in play on the first physics step where both bodies exist (spawned prefabs: next step). **Angles and translations count from that pose**: author the bodies in their rest pose (door closed, bridge down, wheels touching the anchor point).
- A joint on an entity without a body (no Rigidbody, no collider) does nothing. 3D logs one `Physics3D` warning; 2D stays silent.
- On a 2D compound child (a child collider of a body with `compoundChildren`) the joint attaches to the owner and the anchor is in the **owner's** frame (verified).
- Changing Connected Body, anchors, axis, auto length/distance or Collide Connected rebuilds the joint from the current pose; limits, motor and spring values change the live joint, so scripts may set `MotorSpeed` every frame.
- Units: meters, newtons, N·m. Inspector angles are degrees; **scene keys and C# are radians** (rad/s for angular motor speeds). Linear motor speeds are m/s.

## Per joint

| Joint | Keys (defaults) |
|---|---|
| RevoluteJoint2D | `enableLimit`, `lowerAngle`/`upperAngle` (0, 0), `enableMotor`, `motorSpeed` (rad/s, + = B counter-clockwise), `maxMotorTorque` (0 = no strength), `enableSpring`, `springHertz`, `springDampingRatio` |
| PrismaticJoint2D | `axisX/Y` (1, 0, in A's frame), `enableLimit`, `lowerTranslation`/`upperTranslation`, `enableMotor`, `motorSpeed` (m/s), `maxMotorForce`, spring keys |
| WheelJoint2D | `axisX/Y` (0, 1 = suspension direction), `enableSpring` (**true**, `springHertz` 2, `springDampingRatio` 0.7), limit keys, `enableMotor`, `motorSpeed` (rad/s, negative rolls right), `maxMotorTorque` |
| WeldJoint2D | `linearHertz`, `angularHertz` (0 = rigid), `linearDampingRatio`, `angularDampingRatio` (1) |
| DistanceJoint2D | `autoConfigureLength` (true; measures at build), `length` (1), `enableSpring` (off = rigid rod, ignores limit and motor), `springHertz` (0 = slack), `enableLimit`, `minLength`/`maxLength`, `enableMotor`, `motorSpeed` (m/s, + lengthens), `maxMotorForce` |
| HingeJoint3D | `axis` (0,1,0 in this entity's frame), `enableLimit`, `lowerAngle` (−π/2, clamped −π..0), `upperAngle` (π/2, clamped 0..π), `enableMotor`, `motorSpeed` (rad/s), `maxMotorTorque` (0 = no strength) |
| DistanceJoint3D | `autoConfigureDistance` (true: measures **max** at build), `minDistance` (0), `maxDistance` (1), `springFrequency` (0 = hard), `springDamping` |
| FixedJoint3D | shared keys only |

## Recipes (all ran in the Release Runtime)

**Door (3D).** Static `DoorPost` (box collider). `Door` root: Rigidbody3D mass 10, BoxCollider3D size (1, 2, 0.1), `HingeJoint3D` {`connectedBody`: post, `anchor` (−0.5, 0, 0), `axis` (0, 1, 0), limit ±π/2}. Motor 1 rad/s, torque 50 opened it to `JointAngle` 1.571 (the upper limit) in 2 s. Here the joint sits on the door, so the door turns the negative way around +Y (`rotY` −90); flip the sign or move the joint to the post if the direction matters. Handle, sound and light are children of `Door`.

**Drawbridge (2D and 3D).** Static anchor entity at the hinge (Rigidbody Static, no collider) holding the revolute/hinge joint, the bridge (dynamic, box collider) as Connected Body, limit 0..1.3–1.4 rad, motor +0.8 rad/s, torque 500 (2D) / 2000 N·m for a 20 kg 3D bridge. Pivot at the bridge's left end: positive speed raises the far end. Lower it with a negative speed from a lever script.

```jsonc
// 2D drawbridge: hinge on a static anchor, bridge as Connected Body (scene rotation keys are radians too)
{ "uuid": "501", "name": "Bridge", "Transform2D": {"posX": -1, "posY": 1},
  "Rigidbody2D": {}, "BoxCollider2D": {"localSizeX": 4, "localSizeY": 0.3} },
{ "uuid": "502", "name": "Visual", "parentUuid": "501", "Transform2D": {"scaleX": 4, "scaleY": 0.3},
  "SpriteRenderer": {"r": 0.6, "g": 0.4, "b": 0.2, "a": 1} },
{ "uuid": "503", "name": "BridgeHinge", "Transform2D": {"posX": -3, "posY": 1},
  "Rigidbody2D": {"bodyType": 0},
  "RevoluteJoint2D": {"connectedBody": "501", "enableLimit": true, "lowerAngle": 0, "upperAngle": 1.4,
                      "enableMotor": true, "motorSpeed": 0.8, "maxMotorTorque": 500} }
```

**Elevator (2D).** Static anchor `Shaft` with `PrismaticJoint2D` {`connectedBody`: platform, `axisX` 0, `axisY` 1, limit 0..4, motor 1.5 m/s, force 1000}: the platform rose 4 m and stopped at the limit. Reverse by setting `MotorSpeed` negative.

**Pendulum / swinging lamp.** 2D: `DistanceJoint2D` on the bob with no Connected Body, `connectedAnchorX/Y` = hook in world space, no spring: a rod (length held at 4.243). 3D lamp: `DistanceJoint3D` {`connectedAnchor` hook, `autoConfigureDistance` false, `minDistance` = `maxDistance` = 2.83} on a sphere-collider `Lamp` (length held at 2.828); its `PointLight` is a child entity. For a hook that moves, use the hook's body as Connected Body instead.

**Rope.** Slack: `DistanceJoint2D` {`enableSpring` true, `springHertz` 0, `enableLimit` true, `maxLength` 4}: a weight 2 m below the hook fell and hung at exactly 4 m. Visible rope with sag: a chain of thin box links, each `RevoluteJoint2D` with `anchorX` at its own near end and the previous link as Connected Body, link 0 without Connected Body (pinned to the world); all links `groupIndex` −1 so neighbours do not collide.

**Ragdoll-ish chain (3D).** Capsule links (`direction` 0, height 0.8) with `HingeJoint3D` {`anchor` (−0.4, 0, 0), `axis` (0, 0, 1), limit ±0.8 rad} to the previous link; link 0 pinned to the world. Links stayed 0.8 m apart while swinging. For a 2D ragdoll use revolute joints with limits and one negative `groupIndex`.

**Car with suspension (2D).** `Car` root: Rigidbody2D `compoundChildren` true, BoxCollider2D 3 × 0.6, art in `Visual`. Wheels: separate roots with Rigidbody2D + CircleCollider2D r 0.5, friction 0.9. Two children of `Car`, `RearMount` and `FrontMount`, each with a tiny `CircleCollider2D` {radius 0.05, sensor, density 0} and a `WheelJoint2D` {`connectedBody`: wheel, `anchorX` ∓1, `anchorY` −0.8 in the car's frame, motor −6 rad/s, torque 20}. Result: the car drove right at about 3 m/s, suspension settled 0.12–0.2 m. Throttle script: `MotorSpeed = -throttle * MaxSpin` on both joints, where `MaxSpin` is an Inspector field.

**Glued parts.** `WeldJoint2D` / `FixedJoint3D` on part B with part A as Connected Body: both fell, tumbled and landed with the same offset and angle.

## Breaking a joint

There is no break force setting. Read the joint's reaction force in `OnFixedUpdate` and remove the component (verified: a pendulum broke at 8.1 N and the bob fell free):

```csharp
public class BreakableJoint : EntityScript
{
    public float BreakForce = 8f;   // newtons, tuned in the Inspector
    private DistanceJoint2D? m_Joint;

    public override void OnStart() => m_Joint = GetComponent<DistanceJoint2D>();

    public override void OnFixedUpdate()
    {
        if (m_Joint == null || !m_Joint.IsCreated) return;
        if (m_Joint.ReactionForce.Length() <= BreakForce) return;
        Entity.RemoveComponent<DistanceJoint2D>();
        m_Joint = null;
    }
}
```

2D `ReactionForce` is the force on body B; 3D `Joint3D.ReactionForce` is the world-space force on body A (`FixedJoint3D` adds `ReactionTorque`).

## C# API

`Joint2D` / `Joint3D`: `ConnectedBody` (`Entity?`), `Anchor`, `ConnectedAnchor`, `AutoConfigureConnectedAnchor`, `CollideConnected`, `IsCreated`, `ReactionForce`. Per type: `JointAngle`, `JointSpeed`, `MotorTorque` (revolute, hinge), `JointTranslation` (prismatic, wheel suspension travel), `JointAngularSpeed` (wheel), `CurrentLength`, `RestLength` (2D distance), `CurrentDistance` (3D distance). Verify with `funke api show HingeJoint3D` (exit 1 = no such member).

## Common mistakes

- A script that sets a door's rotation or a pendulum's position each frame instead of a joint.
- Joint on the moving part with the world or frame as Connected Body, then motor and limits work backwards. Put it on the fixed side.
- Degrees in scene keys (`"upperAngle": 90` is 90 radians); radians are expected, the Inspector shows degrees.
- Bodies authored in a non-rest pose: limits are measured from the pose at build time.
- Two joints of the same type on one entity: an entity can hold only one. Use mount children or put the joint on the other body.
- `maxMotorTorque`/`maxMotorForce` left at 0: the motor has no strength.
- Distance joint expected to be a rope without a spring: without `enableSpring` it is a rigid rod.
- 3D `DistanceJoint3D` with `autoConfigureDistance` true and `minDistance` 0 is a rope, not a rod; set min = max for a rod.
- Joint on an entity with no collider and no Rigidbody: nothing happens (2D gives no warning).
- Rope links colliding with each other: shared negative `groupIndex` (2D) or keep `collideConnected` off.

Exact keys: `funke schema scene`. Docs: `Github-Docs/Documentation/Engine-Core/Physics-2D.md` (Joints), `Physics-3D.md` (Joints). Related: `funke-component-physics`, `funke-script-physics`, `game-physics`.

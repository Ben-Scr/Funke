# Physics 3D

See [Physics layers and project defaults](Physics-Layers.md) for named layers, the collision matrix, default gravity, and C# `PhysicsLayer` examples.

Enable `Funke.Physics3D` to use this simulation. It also enables `Funke.3D`; selecting only `Funke.3D` provides rendering without Jolt. See [Engine Modules](Engine-Modules.md) for migration and export behavior.

3D entities are simulated by [Jolt Physics](https://github.com/jrouwe/JoltPhysics), the engine behind *Horizon Forbidden West* and the default 3D physics of Godot. It runs multi-threaded and is statically linked into `Funke-Engine.dll`. 2D physics (Box2D, plus the optional Funke.Physics package) is separate and unchanged; the two stacks never interact, because an entity has either a Transform 2D or a Transform 3D.

## Components

All of them need a **Transform 3D** and are listed under **Physics 3D** in the Add Component menu.

| Component | What it does |
|---|---|
| **Rigidbody 3D** | Makes the entity a physics body. **Body Type**: *Dynamic* (gravity and forces move it), *Kinematic* (moves only where its Transform 3D is set, pushes dynamic bodies) or *Static*. Also Mass, Linear/Angular Drag, Gravity Scale, Continuous Collision, **Interpolate** (on by default, see below) and per-axis Freeze Position/Rotation. |
| **Box Collider 3D** | Box with **Size** (local; the entity's scale applies on top). |
| **Sphere Collider 3D** | Sphere with **Radius**. A non-uniform scale uses the largest axis. |
| **Capsule Collider 3D** | Capsule with **Radius**, **Height** (end to end) and **Direction** (X/Y/Z). |
| **Character Controller 3D** | An upright capsule for a walking player or NPC, moved by scripts with `Move`/`Jump` instead of forces: gravity, slopes, steps and moving platforms are handled in the fixed step. See [Character Controller 3D](#character-controller-3d). |
| **Mesh Collider 3D** | Collides with a mesh: the entity's Mesh Renderer mesh, including its custom `.obj` mesh (**Use Mesh Renderer**), or its own **Custom Mesh** or primitive. **Convex** uses the convex hull. |
| **Fixed Joint 3D** / **Hinge Joint 3D** / **Distance Joint 3D** | Connect this entity's body to another body or to the world. See [Joints](#joints). |

Every collider also has **Center** (local offset), **Is Trigger**, **Friction** and **Bounciness**.

In the 3D Editor View the selected entity's colliders are outlined (green, triggers light blue) with the size and scale physics uses, also through meshes. Mesh colliders show their triangle edges; a convex custom mesh shows its bounds, since its hull is built when play starts.

### How bodies are formed

- An entity with a **Rigidbody 3D** is one body. Its own colliders **and the colliders on child entities without their own Rigidbody 3D** are combined into that body's shape, so complex objects can be built from several primitives on child entities.
- A collider with no Rigidbody 3D on itself or any ancestor is a **static** body. Moving its Transform 3D (script or inspector) teleports it.
- A non-convex Mesh Collider only works on static and kinematic bodies. On a dynamic Rigidbody 3D it falls back to its convex hull and logs a warning.
- Trigger colliders beside solid ones form a separate sensor that follows the body: the solid colliders collide, the triggers only report overlaps, and both kinds of events arrive at the Rigidbody 3D entity. They add no mass. With only trigger colliders the whole body is a trigger. (Before December 2026 a trigger beside a solid collider acted solid.)
- Friction is averaged over a body's colliders; Bounciness uses the highest value.

### Edit mode vs. play mode

Bodies only exist in play mode (and always in the Runtime). The scene's physics world is created on the first fixed step that finds a 3D physics component and is discarded when play stops, so nothing from a play session leaks into the next one. Editing a collider or Rigidbody 3D field during play rebuilds the body and keeps its velocity.

Disabling an entity or its parent immediately makes its live body unavailable to scripts.
Velocity reads return zero, and batches skip the disabled body. Velocity assignments,
forces, impulses and sleep or wake requests are discarded. Enable the entity before
issuing those commands. Development builds warn once per affected entity on a write
while the world is available. See the [disabled-body measurements](Loading-and-Tools-Measurements-2026-12.md#disabled-3d-bodies).

Dynamic bodies write their position and rotation back into the Transform 3D after every fixed step. Setting a Transform 3D's position from a script teleports a dynamic body; for a kinematic body it becomes a smooth move over the next step, so it still pushes dynamic bodies correctly. Any change larger than a few float steps at that coordinate counts, so a 1 cm edit is seen 10 km from the origin too (float spacing there is about 1 mm); only rounding from the transform hierarchy is ignored. The same rule applies to character controllers. `PhysicsWorld3D::GetLastSyncStats().ExternalPoseChanges` counts the bodies and controllers moved from outside in the last step.

**Interpolate:** physics steps at the fixed tick rate (50 Hz by default), usually slower than the screen refreshes. With Interpolate on, a dynamic body's Transform 3D is blended between its last two physics steps every frame, before scripts run, so the body and a camera that follows it in `OnUpdate` move smoothly. The cost is one physics step of visual delay. Scripts read the blended pose; setting the position still teleports the body.

Physics steps at the project's fixed tick rate (see `FunkeProject::PhysicsTickRate`). Steps longer than 1/60 s are split into several collision sub-steps.

## Joints

A joint connects **body A**, the body that holds the joint's entity (its Rigidbody 3D or collider, or a Rigidbody 3D ancestor), to **body B**, the body of **Connected Body**. An empty Connected Body attaches the joint to the world. Units: meters, radians in code (degrees in the inspector), newtons and newton-meters.

| Component | What it does |
|---|---|
| **Fixed Joint 3D** | Glues body B to body A in the relative pose they have when the joint is built. |
| **Hinge Joint 3D** | Body B turns around **Axis** (this entity's local frame) through the anchor, like a door. **Use Limits** with **Lower Angle** (-180..0°) and **Upper Angle** (0..180°), counted from the pose when the joint was built. **Use Motor** turns body B at **Motor Speed** (°/s in the inspector, rad/s in code) with at most **Max Motor Torque** (N·m; 0 leaves the motor without strength). |
| **Distance Joint 3D** | Keeps the two anchors between **Min Distance** and **Max Distance** meters apart: a rope with Min 0, a rod with Min = Max. **Auto Max Distance** (on by default) measures Max Distance from the anchors when the joint is built. **Spring Frequency** (Hz, 0 = hard limits) and **Spring Damping** (ratio, 1 = critical) soften the limits. |

Shared fields:

- **Anchor**: the joint point in this entity's local frame, in meters. It is rotated with the entity but not scaled.
- **Auto Connected Anchor**: pins body B's anchor where Anchor is when the joint is built. When it is off, **Connected Anchor** is given in Connected Body's local frame (meters, not scaled), or in world space without a Connected Body. Distance Joint 3D starts with it off, so with Connected Anchor (0, 0, 0) the rope ends at body B's origin (or the world origin).
- **Collide Connected**: off by default, so the two jointed bodies pass through each other.

Joints exist in play mode only. The physics world builds the Jolt constraint on the first fixed step where both bodies exist. Changing Connected Body, the anchors, Collide Connected, the hinge Axis or Auto Max Distance rebuilds it on the next step, from the bodies' poses at that moment. Limits, motor, distances and spring settings change the live joint without a rebuild. When a body is recreated (a collider or Rigidbody 3D field changed, the entity was disabled and enabled again), the joint is rebuilt on the new body. A joint whose entity has no physics body, whose Connected Body was destroyed, is disabled, has no physics body or belongs to the same body stays inactive and logs one `Physics3D` warning; it is built again once the partner is valid. Stopping play or changing scenes discards the world and all joints with it.

In the 3D Editor View, the selected entity's joints are drawn in pink: a cross at each anchor, a line between them and the hinge axis. The runtime physics overlay draws every joint, grey while it is not built.

```csharp
var hinge = door.GetComponent<HingeJoint3D>()!;
hinge.ConnectedBody = frame;
hinge.Anchor = new Vector3(-0.5f, 0, 0);
hinge.EnableLimit = true;
hinge.UpperAngle = MathF.PI / 2;
if (hinge.IsCreated) Log.Info($"Door at {hinge.JointAngle} rad, {hinge.JointSpeed} rad/s");
```

C#: `Joint3D` (`ConnectedBody`, `Anchor`, `ConnectedAnchor`, `AutoConfigureConnectedAnchor`, `CollideConnected`, read-only `IsCreated` and `ReactionForce`, the world-space force in N the joint applied to this entity's body in the last step), `FixedJoint3D` (+ `ReactionTorque`), `HingeJoint3D` (`Axis`, `EnableLimit`, `LowerAngle`, `UpperAngle`, `EnableMotor`, `MotorSpeed`, `MaxMotorTorque`, read-only `JointAngle`, `JointSpeed`, `MotorTorque`) and `DistanceJoint3D` (`AutoConfigureDistance`, `MinDistance`, `MaxDistance`, `SpringFrequency`, `SpringDamping`, read-only `CurrentDistance`).

Not available: breakable joints (break force/torque), hinge springs or friction, position motors, slider, cone, six-DOF or ragdoll joints.

## Scripting

```csharp
using Funke;
using Funke.Physics;

public class Ball : EntityScript
{
    public override void OnStart()
    {
        var body = GetComponent<Rigidbody3D>()!;
        body.AddForce(new Vector3(0, 5, 0), ForceMode3D.Impulse);
        body.Constraints = RigidbodyConstraints3D.FreezeRotationX | RigidbodyConstraints3D.FreezeRotationZ;
    }

    public override void OnFixedUpdate()
    {
        if (Physics3D.Raycast(GetComponent<Transform3D>()!.Position, new Vector3(0, -1, 0), out RaycastHit3D hit, 2.0f))
            Log.Info($"Ground {hit.Entity} at {hit.Distance}");
    }

    public override void OnCollisionEnter3D(Collision3D collision)
    {
        if (collision.Normal.Y > 0.7f) Log.Info($"Landed on {collision.Other}");
    }

    public override void OnTriggerEnter3D(Collision3D other) => Log.Info($"Entered {other.Other}");
}
```

- **Rigidbody3D**: `BodyType`, `Mass`, `LinearDrag`, `AngularDrag`, `GravityScale`, `ContinuousCollision`, `Constraints`, `LinearVelocity`, `AngularVelocity` (radians/s), `AddForce`, `AddForceAtPosition`, `AddTorque` (with `ForceMode3D.Force / Impulse / Acceleration / VelocityChange`), `IsSleeping`, `WakeUp()`, `Sleep()`.
- **BoxCollider3D / SphereCollider3D / CapsuleCollider3D / MeshCollider3D**: every inspector field.
- **Physics3D**: `Raycast(origin, direction, out RaycastHit3D hit, maxDistance)` or `Raycast(Ray ray, out hit, maxDistance)` hits the closest non-trigger collider. `RaycastHit3D.Entity` is the entity owning the collider, which can be a child of the Rigidbody 3D. `RaycastFromScreen(screenPoint, out hit)` picks what is under a screen point through `Camera3D.Main`. `Physics3D.Gravity` defaults to (0, -9.81, 0) and resets when play restarts.

### Picking with the mouse or a finger

`Camera3D.ScreenPointToRay(screenPoint)` turns a screen position into a `Ray` (`Origin` on the near plane, normalized `Direction`, `GetPoint(distance)`). Screen positions are viewport pixels with the origin at the top left, the same as `Input.MousePosition` and `Touch.Position`, also inside the editor's Game View. Orthographic cameras give parallel rays. `Camera3D.WorldToScreenPoint(worldPoint, out Vector3 screen)` goes the other way (for labels or markers over 3D objects): `screen.Z` is the distance in front of the camera, and the call returns false for points behind it.

```csharp
if (Input.GetMouseButtonDown(MouseButton.Left) && Physics3D.RaycastFromScreen(Input.MousePosition, out RaycastHit3D hit))
    Log.Info($"Clicked {hit.Entity.Name} at {hit.Point}");
```
- **Callbacks** (on scripts of the body's entity, i.e. the Rigidbody 3D entity or the static collider's entity): `OnCollisionEnter3D/Stay3D/Exit3D(Collision3D)` and `OnTriggerEnter3D/Stay3D/Exit3D(Collision3D)`. Contacts are reported once per body pair. `Collision3D.Normal` points from `Other` toward `Self`. A body falling asleep doesn't end a contact, and while it sleeps it gets no Stay events. Destroying or disabling a body sends Exit to the other side. Both entities get the callback, also a body that was asleep. The callbacks run after the step, so `LinearVelocity` is already the speed **after** the impact: a light body hit by a heavy one moves about as fast as it, and comparing the two finds no crash. `Collision3D.RelativeVelocity` has the velocity from **before** it: the linear velocity of `Other` minus that of `Self` when the contact began. Its `Length()` is the speed between the two, and `Vector3.Dot(collision.RelativeVelocity, collision.Normal)` is the part straight into the surface, so a car scraping along a wall gives a small value and a head-on hit a large one. Spin is not included. Stay and Exit repeat the value of Enter. A `CharacterController3D` counts with its own movement.

Velocity, forces and raycasts do nothing in edit mode. Scripts run their `OnFixedUpdate` before the physics step, so forces added there apply in the same step.

## Engine side

| Path | Contents |
|---|---|
| `Funke-Engine/src/Components/Physics3D/` | `Rigidbody3DComponent`, `Collider3DComponents`, `Joint3DComponents` (plain data, no Jolt types) |
| `Funke-Engine/src/Physics3D/PhysicsWorld3D.*` | One Jolt `PhysicsSystem` per scene: body sync, joint constraints, stepping, contact pairing, raycasts (Jolt is hidden behind a pimpl) |
| `Funke-Engine/src/Physics3D/PhysicsSystem3D.*` | The scene system that owns the world in play mode (one of the standard scene systems) |
| `Funke-Engine/src/Scene/BuiltInComponentRegistrationPhysics3D.cpp` | Inspector properties and JSON serialization |
| `Funke-Engine/src/Scripting/ScriptBindingsPhysics3D.cpp` | C# bindings |
| `premake/dependencies/jolt.lua`, `External/JoltPhysics` | The Jolt build (submodule, pinned to v5.6.0) |

Jolt is compiled without any `JPH_*` feature defines (no debug renderer, profiler, ObjectStream or GPU compute), so engine code that includes Jolt headers needs none either. If you ever add one, add it to the Jolt project **and** every consumer, because a mismatch changes object layouts.

## Limitations

- Non-convex mesh shapes are limited to static and kinematic bodies; dynamic bodies use a convex hull. Custom OBJ/glTF meshes and runtime meshes are supported as described in [3D](3D.md#custom-meshes).
- Only Fixed, Hinge and Distance joints exist, without break forces; see [Joints](#joints). The [Character Controller 3D](#character-controller-3d) covers one basic walking player; its limits are listed there. Collision membership and the project layer matrix are supported, as are the masked ray/shape casts and overlaps described under [Shape casts and overlaps](#shape-casts-and-overlaps). Collider outlines are available in the 3D Editor View.

## Collision membership and query masks

The project physics layer names and collision matrix apply to 3D contacts. Body
membership comes from the body owner (the Rigidbody entity for a compound), not
from each child collider. Matrix/membership changes invalidate the affected contact
cache during synchronization. A query mask is a direct membership filter; it does
not select a matrix row.

C++ `PhysicsWorld3D::Raycast(origin, direction, distance, hit, layerMask,
includeTriggers = false)` filters candidates before closest-hit selection. A nearer
excluded body cannot hide a farther included body. The original overload includes
all memberships and skips triggers. Zero masks return no hit. Call scene sync after
membership edits; queries use the synchronized physics state. Hits still identify
the child collider while filtering uses its body owner's membership.

C# exposes the same body-owner filtering through `PhysicsLayer`:

```csharp
var enemies = PhysicsLayer.FromName("Enemy");
bool blocked = Physics3D.Raycast(origin, direction, out var hit, enemies, 100f);
bool overlaps = Physics3D.CheckSphere(center, 1f, enemies, includeTriggers: true);
```

`Raycast(Ray, out hit, layers, maxDistance, includeTriggers)` is also available.
`CheckSphere(center, radius)` defaults to all memberships and excludes triggers.
C++ uses `CheckSphere(center, radius, uint64_t mask, bool includeTriggers)`.
Invalid/nonpositive radii, nonfinite coordinates and zero masks yield no overlap.
An overlap is a boolean test; it does not allocate or return a collider collection.

Freshly compiled native query regressions cover nearer excluded bodies, zero
masks, live membership changes, triggers and compound owner/child membership.
For a compound, a ray returns the child collider while both query types filter
using the owner's mask. Managed tests additionally cover bit 63 and hit decoding.
See [binding contracts](../Scripting/Binding-Contracts.md) for the coordinated
layout change and required engine/ScriptCore rebuild.

## Shape casts and overlaps

`Physics3D` also sweeps spheres, capsules and boxes, returns every hit along a ray or sweep, and lists overlapping colliders. All of them query the synchronized physics state of [all loaded scenes](Scenes.md#what-loaded-scenes-share) (bodies exist from the first fixed step of play mode; edit mode and a disabled `Funke.Physics3D` module return no hits, and the module stub logs one error, as for `Raycast`).

```csharp
using Funke;
using Funke.Physics;

public class Probe : EntityScript
{
    readonly RaycastHit3D[] m_Hits = new RaycastHit3D[16];      // reused, no allocation per query
    readonly OverlapHit3D[] m_Near = new OverlapHit3D[32];

    public override void OnFixedUpdate()
    {
        var self = new QueryFilter3D(PhysicsLayer.All, includeTriggers: false, ignore: Entity);
        Vector3 feet = GetComponent<Transform3D>()!.Position;

        if (Physics3D.SphereCast(feet + new Vector3(0, 0.5f, 0), 0.4f, new Vector3(0, -1, 0), out RaycastHit3D ground, 0.3f, self))
            Log.Info($"Standing on {ground.Entity.Name}, slope normal {ground.Normal}");

        QueryResult3D hits = Physics3D.RaycastAll(feet, new Vector3(0, 0, -1), m_Hits, 50f, self);
        for (int i = 0; i < hits.Count; ++i) Log.Info($"{m_Hits[i].Entity.Name} at {m_Hits[i].Distance}");
        if (hits.Overflowed) Log.Warn($"{hits.TotalHits} hits, only the nearest {hits.Count} fit");

        QueryResult3D near = Physics3D.OverlapSphere(feet, 3f, m_Near, PhysicsLayer.FromName("Enemy"));
    }
}
```

| Method | Shape |
|---|---|
| `SphereCast` / `SphereCastAll` | sphere at `origin` with `radius` |
| `CapsuleCast` / `CapsuleCastAll` | capsule whose end spheres are centred on `point1` and `point2` |
| `BoxCast` / `BoxCastAll` | box at `center` with `halfExtents` along the axes of `orientation` |
| `RaycastAll` | ray (also `RaycastAll(Ray, ...)`); `Raycast(origin, direction, out hit, maxDistance, QueryFilter3D)` is the single-hit form with a filter |
| `OverlapSphere` / `OverlapCapsule` / `OverlapBox` | colliders touching the volume; `CheckCapsule` / `CheckBox` only test for any |

The contract, for every cast and overlap:

- **Filter.** `QueryFilter3D` holds the layer mask, trigger inclusion and an ignored entity. `default` (or `QueryFilter3D.Default`) means every layer, no triggers, nothing ignored; a `PhysicsLayer` converts to a filter implicitly. Layers match the **body owner's** membership (the Rigidbody 3D entity of a compound), like contacts and `Raycast`. A `PhysicsLayer.None` filter matches nothing.
- **Triggers** are skipped unless `includeTriggers` is set (`filter.WithTriggers()`).
- **Self/body exclusion.** `ignore` (or `filter.Ignoring(entity)`) skips every collider of the body that holds that entity: pass your own entity, a Rigidbody 3D or any of its child collider entities. An entity from another scene is ignored as a filter value.
- **Hit entity.** `RaycastHit3D.Entity` / `OverlapHit3D.Entity` is the entity owning the collider (a compound child reports itself). `EntityID` reads the id without creating an `Entity` wrapper.
- **Cast hits.** `Distance` is how far the shape's centre travelled before touching, `Point` lies on the hit collider and `Normal` points from that surface toward the cast shape (on a slope it is the slope normal, not `-direction`).
- **Start overlap.** A collider the shape already overlaps at its start is a hit with `Distance` 0, whatever the direction (moving out of a wall still reports it). Its `Normal` is the direction that pushes the shape out (deepest penetration). Single-hit casts therefore return the deepest starting overlap first; pass `ignore` or start the cast outside the collider when you want the first surface *ahead*. A ray that starts inside a solid convex collider also hits it at 0; triangle meshes are hit from both sides.
- **Ordering.** Multi-hit results hold at most one hit per collider (its nearest), sorted by ascending `Distance`; starting overlaps come first, deepest first; equal distances fall back to entity order. Overlap results are one entry per collider in a stable entity order with no spatial meaning.
- **Buffers and overflow.** Multi-hit methods write into the caller's `Span<RaycastHit3D>` / `Span<OverlapHit3D>` and allocate nothing per call. They return `QueryResult3D`: `Count` results were written, `TotalHits` were found, and `Overflowed` is true when the span was too small, in which case the **nearest** hits are kept. `QueryResult3D` converts to `int` (`Count`). An empty span just counts.
- **Invalid input** (zero or non-finite direction, non-positive or non-finite radius/extents/distance, non-finite positions) returns no hit. `maxDistance` is clamped to 1 000 000.

C++ uses the same implementation on `PhysicsWorld3D`: `ShapeCast` / `ShapeCastAll` with `QueryShape3D::Sphere`, `::Capsule(point1, point2, radius)` or `::Box(center, halfExtents, rotation)`, `RaycastAll`, `Raycast(..., const PhysicsQueryFilter3D&)` and `Overlap`. The multi-hit forms take a `std::span` and return the total, so `total > span.size()` means overflow.

Limits: queries see bodies as of the last physics sync (a Transform 3D moved in this fixed update is not visible until the next step). A shape cast against a box collider uses its rounded convex radius (≤ 0.05 m) at edges and corners, so a box swept corner-first stops up to about 2 cm later than a perfectly sharp box would. Casts and overlaps are available from C# and C++ only; Bolt scripts do not have them yet.

Tests: `Tests/Funke-Engine-Tests/src/Physics3DQueryTests.cpp` (thin walls, long casts, slopes, start overlaps, ordering, overflow, compound children and owner filtering, triggers, double-sided mesh colliders, invalid input) and `Tests/Funke-ScriptCore-Tests/PhysicsShapeQueryTests.cs` (hit record layout, filter defaults, argument packing, overflow reporting).

Live check (2026-12-11, Release Runtime, 60 FPS): a scene with a 0.2 m thin wall, a 30° ramp, a two-collider compound body (Rigidbody 3D with a box and a sphere child) and a trigger zone passed all ten C# probe checks: sphere and box casts stop at the wall at the expected distances, the slope normal is (-0.5, 0.866, 0), a capsule cast and `RaycastAll` report the compound's child colliders nearest first, ignoring the body skips both, a trigger is only found with `WithTriggers()`, a five-hit `OverlapBox` into a two-entry buffer reports `Overflowed` with `TotalHits` 5, and a sphere cast that starts inside the ground returns it at distance 0. With the `Funke.Physics3D` module disabled the same calls return no hits and log the one module error.

## Character Controller 3D

A **Character Controller 3D** moves an upright capsule through the level with Jolt's `CharacterVirtual`: it collides, slides along walls, walks up slopes and steps, snaps down onto descending ground and rides kinematic platforms. It is meant for one basic player (or NPC) that scripts steer; it is not a rigid body.

| Field | Default | Meaning |
|---|---|---|
| Radius / Height | 0.4 / 1.8 | Capsule size in world units, Height end to end (at least 2 × Radius). The entity's scale does **not** apply. |
| Center | (0, 0.9, 0) | Capsule centre relative to the entity origin; the default puts the origin at the feet. |
| Max Slope | 45° | Steepest walkable ground. Steeper ground counts as a wall for walking and is slid down. |
| Step Height | 0.3 | Highest step walked up without jumping, and how far the controller snaps down to stay on descending ground. 0 turns both off. |
| Skin Width | 0.02 | Gap kept to geometry. |
| Gravity Scale | 1 | Multiplies `Physics3D.Gravity`. |
| Interpolate | on | Renders between the last two fixed steps, like Rigidbody 3D Interpolate. |

It cannot share an entity with a Rigidbody 3D or a collider (Add Component refuses the combination); put visuals and extra colliders on children. Solid colliders on child entities never block their own controller.

```csharp
public class Player : EntityScript
{
    public override void OnUpdate()
    {
        var controller = GetComponent<CharacterController3D>()!;
        float x = (Input.GetKey(KeyCode.D) ? 1 : 0) - (Input.GetKey(KeyCode.A) ? 1 : 0);
        float z = (Input.GetKey(KeyCode.S) ? 1 : 0) - (Input.GetKey(KeyCode.W) ? 1 : 0);
        controller.Move(new Vector3(x, 0, z) * 4f);          // m/s, persists until changed
        if (Input.GetKeyDown(KeyCode.Space)) controller.Jump(5f);
    }
}
```

A complete walker with turning and running is in [Examples/CSharpScripting/CharacterController3DExample.cs](../../../Examples/CSharpScripting/CharacterController3DExample.cs).

**Contract**

- **Fixed step.** All movement happens in the physics fixed step, after bodies are synchronized and before the Jolt step, at the project tick rate. `Move`, `Jump` and the read-back properties can be used from `OnUpdate` or `OnFixedUpdate`; the result depends only on the inputs per fixed step, not on the render frame rate (covered by a doctest that runs the same course at 24, 50, 60, 144 and 240 FPS on a 50 Hz step and gets identical positions).
- **`Move(velocity)`** sets the walking velocity in world space (m/s). It stays until changed, so a zero vector stops the character. Its vertical part is ignored.
- **Gravity.** While not grounded the controller accelerates by `Physics3D.Gravity × GravityScale`. While grounded it takes the ground's velocity (zero on static ground) and does not accelerate. Up is world +Y.
- **`Jump(speed)`** returns true and leaves the ground with `speed` m/s upward in the next fixed step when `IsGrounded` was true after the last step; otherwise it returns false and does nothing. Hitting a ceiling ends the rise at once.
- **Grounded state** after each step: `IsGrounded` (on walkable ground), `IsOnSteepGround` (touching ground steeper than Max Slope), `GroundNormal` (zero in the air) and `Velocity` (the velocity it actually moved with, m/s).
- **Moving platforms.** Standing on a kinematic Rigidbody 3D that moves through its Transform 3D carries the character with the platform's velocity, including up and down.
- **Spawning in overlap.** A capsule that starts inside geometry is pushed out to the nearest free side during the next steps.
- **Transform.** Only the entity's position is driven; rotate it yourself (the capsule stays upright). Setting the Transform 3D position from a script teleports the character there without a sweep (no collision on the way) and keeps its velocity. With Interpolate on, scripts read the blended pose, in `OnFixedUpdate` too, as for Rigidbody 3D; turn Interpolate off when a script needs the exact position of the last physics step.
- **Layers.** It collides with bodies whose membership is in the collision-matrix row of the controller entity's own layer, and never with triggers or colliders of its own entity and children.
- **Body.** Off by default, **Has Body** (`hasBody`) puts the capsule into the physics world as a solid kinematic body on the entity's own layer:
  - Ray and shape casts and overlaps return the controller's entity. Pass the entity as the ignored one in its own queries (`new QueryFilter3D(layers, false, Entity)`), or they hit the capsule they start in.
  - Triggers report it with `OnTriggerEnter3D/Stay3D/Exit3D` on both entities. Dynamic bodies land on it and bounce off, with collision events.
  - Two controllers with a body block each other. Neither pushes the other. A controller without one walks through, and is walked through.
  - The controller's own steps against walls, floors and crates raise no collision events; read `IsGrounded`, `GroundNormal` and `Velocity`.
- **Pushing.** **Push Strength** (`pushStrength`, newtons, default 0) is the largest force with which the controller pushes dynamic bodies. At 0 they block it like walls. As a guide, sliding a crate needs more than friction × mass × 9.81, so 200 N moves a 10 kg crate easily.
- **Lifecycle.** A controller exists only in play mode (and in the Runtime); disabling the entity or removing the component removes it, entities created at runtime and prefab instances get one on the next fixed step, and stopping play discards it with the rest of the physics world.

**Not solved (documented limits)**

- **Teleports** skip collision. A sweep-checked teleport would use `CapsuleCast` before moving.
- **Rotating platforms** move the character with the point velocity under its feet, but do not turn it.
- **Up direction** is fixed to +Y, also when gravity points elsewhere.
- **Network replication** has no hooks yet. The state a replication layer would need is the entity position plus `Velocity`, `IsGrounded` and the last `Move` input (`MoveVelocity`); server-authoritative correction would set the position (a teleport) and re-apply inputs per fixed step.
- Steep-slope sliding speed is whatever gravity yields along the surface; there is no friction or slide-speed setting.
- Walking up stairs costs a little horizontal distance: in the live course below, five 0.2 m steps at 3 m/s cost about 0.34 m in total compared with flat ground.
- The 3D Editor View draws no outline for the controller capsule yet.
- Bolt scripts have no `CharacterController3D` API yet (C# and C++ only).

**A figure with body, hit zones and sensors**

Give each job its own entity. The controller is the solid shape, hit zones and sensors are trigger colliders on children:

| Entity | Components | Job |
|---|---|---|
| `Guard` | Character Controller 3D (Has Body), Physics Layer `Enemy`, scripts | Walks, blocks others, can be hit by any ray |
| `Guard/Visual` | Skinned Mesh Renderer, Animator | What the player sees |
| `Guard/Head` | Sphere Collider 3D (Is Trigger), Rigidbody 3D (Kinematic), Physics Layer `HitZone` | Tells a head shot from a body shot |
| `Guard/Sight` | Sphere Collider 3D (Is Trigger, radius 8), Rigidbody 3D (Kinematic), script | Reports who comes near |

```csharp
// On the weapon: hit zones first, they lie inside or on the capsule. Zones are triggers, so include them.
var zones = new QueryFilter3D(PhysicsLayer.FromName("HitZone"), includeTriggers: true, ignore: Entity);
var solid = new QueryFilter3D(PhysicsLayer.All, includeTriggers: false, ignore: Entity);
bool blocked = Physics3D.Raycast(muzzle, direction, out RaycastHit3D wall, 100f, solid);
float reach = blocked ? wall.Distance + 0.4f : 100f;   // a zone may sit up to one capsule radius behind its surface
if (Physics3D.Raycast(muzzle, direction, out RaycastHit3D zone, reach, zones))
    Log.Info($"Hit {zone.Entity.Name}");
```

The kinematic Rigidbody 3D makes each child its own body, so its events arrive at that child's scripts. A figure never triggers its own zones through its controller. Under a dynamic Rigidbody 3D a trigger collider needs no body of its own; its events then arrive at the Rigidbody 3D entity.

Tests: `Tests/Funke-Engine-Tests/src/CharacterController3DTests.cpp` (body in queries and triggers, controllers blocking each other, pushing, solid and trigger colliders under one body, falling and walking, jump height and flight time, 0.2 m stairs and a blocking 0.5 m ledge, tile seams and a drop, 20° versus 60° slopes, low ceilings, a kinematic platform, spawning inside the floor and a wall, render-rate independence, lifecycle/teleport/child colliders, 1 cm and 0.5 m teleports at 0, 1 km and 10 km, serialization and cloning) and `Tests/Funke-ScriptCore-Tests/CharacterController3DTests.cs` (C# wrapper).

Live check (2026-12-11, Release Runtime, 50 Hz physics): six controllers walked a course at 3 m/s, driven per fixed step. They climbed five 0.2 m stairs and dropped off a 1 m edge, walked up a 20° ramp onto a plateau and off its 2 m edge, and crossed twelve separate floor tiles. A controller walking diagonally into a wall slid along it and continued past its end. Others were blocked by a 60° ramp, did not climb it and walked back, and were blocked by a 0.5 m step until a jump got them on top. Rendering at 30, 60 and 144 FPS (`--fixed-step`, 288 to 1385 frames) gave identical logs for every lane and checkpoint. With Interpolate on at 144 FPS the final positions were the same. No lane got stuck: apart from the deliberately blocked phases (against the 60° ramp, and against the 0.5 m step until the jump cleared it), no fixed step moved less than half the commanded distance.

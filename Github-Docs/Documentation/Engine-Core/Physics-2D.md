# Physics 2D

See [Physics layers and project defaults](Physics-Layers.md) for named layers, the collision matrix, default gravity, and C# `PhysicsLayer` examples.

Enable `Funke.Physics2D` to use this simulation. It also enables `Funke.2D`; selecting only `Funke.2D` provides rendering without Box2D. See [Engine Modules](Engine-Modules.md) for migration and export behavior.

2D entities are simulated by [Box2D](https://box2d.org) (version 3). Every entity with a **Rigidbody 2D** or a collider is one Box2D body: a Rigidbody 2D makes it dynamic, kinematic or static, and a collider without a Rigidbody 2D is a static body. Colliders on child entities are separate bodies, unless the parent's Rigidbody 2D has **Compound Children** on (see [Compound bodies](#compound-bodies)); join separate bodies with the joints below.

## Components

| Component | What it does |
|---|---|
| **Rigidbody 2D** | Body Type, Mass (pinned) or automatic mass from the colliders' density, Gravity Scale, Freeze Position X/Y, Freeze Rotation, Linear Damping (default 0.1), Angular Damping (both slow Dynamic bodies only; a Kinematic body keeps the velocity a script gives it), Continuous (Bullet) for fast bodies, **Interpolate** (on by default, see below), **Compound Children** (off by default, see below). C#: `AngularVelocity` (radians per second, positive counter-clockwise; `Transform2D.Rotation` is in degrees, convert with `Mathf.ToRadians`/`Mathf.ToDegrees`), `Interpolate`, `CompoundChildren`, `Inertia`, `LocalCenterOfMass`, `WorldCenterOfMass`, `ApplyForceAtPoint`, `ApplyImpulseAtPoint`, `ApplyTorque`, `ApplyAngularImpulse`. |
| **Box Collider 2D** | Box with **Offset** and **Size**. |
| **Circle Collider 2D** | Circle with **Offset** and **Radius**. |
| **Polygon Collider 2D** | One or more outlines (paths), see below. |
| **Revolute Joint 2D** | Hinge between two bodies, with limits, motor and spring. |
| **Prismatic Joint 2D** | Slider along an axis, with limits, motor and spring (suspensions, pistons, elevators). |
| **Weld Joint 2D** | Glues two bodies together, rigid or springy. |
| **Distance Joint 2D** | Keeps two points at a distance: rods, pendulums, ropes, springs. |
| **Wheel Joint 2D** | Wheel on a spring suspension with a drive motor (cars, carts). |

An entity has at most one collider. Every collider has **Sensor**, **Contact Events**, **Friction**, **Bounciness**, **Density** (mass per area, default 1), **Layer**, **Collides With** and **Group Index** (Box2D groups: colliders with the same negative group never touch, for example the parts of one ragdoll or vehicle; the same positive group always touches; 0 leaves it to the layers). A Rigidbody 2D whose mass was never set weighs the sum of its colliders' density × area; setting **Mass** pins it.

**Contact Events** is off by default. `OnCollisionEnter2D`, `OnCollisionStay2D` and `OnCollisionExit2D` run only for contacts where at least one of the two colliders has it on (scene and prefab key `"registerContacts": true` on the collider, `ContactEvents` on the collider in C#); sensors and `OnTrigger*2D` do not need it. Setting it from code applies to contacts that begin afterwards, so turn it on right after adding the collider:

```csharp
Entity ball = Create2D("Ball", new Vector2(0f, 2f));
ball.AddComponent<Rigidbody2D>();
ball.AddComponent<BoxCollider2D>()!.ContactEvents = true;
```

 When a C# script that overrides one of these callbacks starts on an entity with a collider while no collider in its scene has Contact Events on, the engine logs one `[Physics2D]` warning per script class and Play session, because the callbacks would otherwise stay silent.

### Interpolate

Physics steps at the fixed tick rate (50 Hz by default), usually slower than the screen refreshes, so a body would move in visible steps and a camera following it would stutter. With **Interpolate** on, a dynamic or kinematic body's Transform 2D is blended between its last two physics steps every frame, before transforms propagate and scripts run: the body, its children and a camera that follows it in `OnUpdate` move smoothly. The cost is one physics step of visual delay.

- In `OnFixedUpdate` (and in collision callbacks) the Transform 2D holds the exact physics pose; in `OnUpdate` it holds the drawn pose.
- Setting the position or rotation from a script still teleports the body. That frame shows the new pose as it is, and the next step does not sweep in from the old place.
- Move bodies with velocities or forces. A script that adds to `Transform2D.Position` of a dynamic body every `OnUpdate` builds on the drawn pose and loses part of each physics step; do that in `OnFixedUpdate`, or turn Interpolate off for that body.
- Scene key `"interpolate": false` (written only when off); C# `Rigidbody2D.Interpolate`. Bodies of the Funke.Physics package are not interpolated.

## Compound bodies

One body made of several shapes: an L-shaped crate, a car chassis with a bumper, a character with a separate head and feet hitbox. Turn on **Compound Children** on the parent's Rigidbody 2D, then give child entities colliders:

- **Owner.** A collider entity without its own Rigidbody 2D belongs to the nearest ancestor that has one. If that Rigidbody 2D has Compound Children on, the collider becomes a shape of its body; otherwise it stays a separate static body, as before. A child with its own Rigidbody 2D is always a separate body. It can collect its own children with Compound Children.
- **Pose.** Each shape sits where its entity is relative to the owner: position, rotation and scale of every entity in between, and the owner's scale. Size and Offset work as on a root collider (Offset is in meters, rotated with the entity, not scaled).
- **Per shape.** Sensor, Friction, Bounciness, Density, Layer, Collides With, Group Index and Contact Events stay per collider. The body's automatic mass, centre of mass and inertia sum every shape. A pinned Mass stays pinned. Box2D sensors also add their density × area, so give a weightless trigger **Density** 0.
- **Changes.** Moving, rotating or scaling a child or anything between it and the owner, reparenting it, adding or removing a Rigidbody 2D, switching Compound Children, disabling the child and removing its collider all update the body at the next physics step, in the editor and in play. A disabled child keeps a disabled body of its own. **Collider Enabled** on a compound child is ignored, because it would switch off the owner's body. Disable the child entity instead.
- **Contacts.** `OnCollision*2D` and `OnTrigger*2D` reach scripts on the owner, as for any body, and scripts on the child collider entity that touched. `Collision2D.Self`/`Other` are the bodies; `Collision2D.Collider`/`OtherCollider` are the entities whose colliders touched (the same entities as Self/Other on simple bodies). In C++ `Collision2D::colliderA/colliderB` and `ScriptHostContact::SelfCollider/OtherCollider` carry the same.
- **Queries.** `RaycastHit2D.Entity` is the body that was hit and `RaycastHit2D.Collider` the collider entity (C++: `RaycastHit2D::entity`/`collider`). Overlap queries return the body (`PhysicsBodyRef2D::collider` names the matching collider in C++).
- **Joints** on a compound child attach to the owner's body; put joints on the owner.

Scene key `"compoundChildren": true` on `Rigidbody2D` (written only when on). Scenes and prefabs saved without it load with the flag off, so their child colliders keep their separate bodies until you turn it on.

```csharp
var body = GetComponent<Rigidbody2D>();
body.CompoundChildren = true;                       // applies at the next physics step

public override void OnCollisionEnter2D(Collision2D c)
{
    if (c.Collider.Name == "Feet") m_Grounded = true;   // which part of this body touched
}

RaycastHit2D hit = Physics2D.Raycast(origin, Vector2.Down, 5f);
if (hit.Hit && hit.Collider?.Name == "Head") Log.Info($"headshot on {hit.Entity?.Name}");
```

## Polygon Collider 2D

A polygon collider is made of paths in the entity's frame (scaled by the transform and **Size**, moved by **Offset**):

- A path of up to 8 points that is convex, or whose points are not in outline order, becomes its convex hull. This is the classic behavior (**Sides** builds a regular polygon).
- Any other path is an outline in order and may be concave and have up to 16384 points. Funke splits it into convex pieces of at most 8 vertices (Box2D's limit), all on the same body. Use this for car bodies, rocks and terrain chunks.
- Several paths add up: each one collides, for example the two halves of a vehicle body.

**Edge (Open Line)** turns every path into an open line instead of a filled shape: ground, slopes, walls and one-way surfaces of any length. An edge has no area (no mass, never a sensor) and is smooth across its points, so wheels and balls roll over the joints without bumps. It collides on the left of the direction its points run, i.e. on top of a line drawn from left to right; a path needs at least 2 points. Scene key `"edge": true`.

The Editor View and the physics overlay (F8) draw every piece. In scene files the first path is `"points"` (`[{ "x": 0, "y": 0 }, …]`) and further paths are `"paths"`: an array of flat `[x0, y0, x1, y1, …]` arrays.

```csharp
var body = GetComponent<PolygonCollider2D>();
body.SetPoints(outline);                       // path 0, concave is fine
body.SetPaths(frontHalf, backHalf);            // replaces every path
Vector2[] first = body.GetPath(0);
body.Density = 2.5f;
```

## Joints

A joint component on an entity connects **body A** (the entity's own Rigidbody 2D or collider body) with **body B**, the **Connected Body**. Without a Connected Body the joint holds body A to the world.

- **Anchor** is the joint point in body A's frame, in meters (the transform's scale does not apply).
- **Auto Connected Anchor** (on by default, off for Distance Joint 2D) pins the joint where the anchor is when the joint is built. Turn it off to give **Connected Anchor** in body B's frame (world space without a Connected Body).
- **Collide Connected** lets the two bodies collide with each other (off by default).
- The joint is built when play starts, or as soon as both bodies exist (for spawned prefabs, on the next physics step). Angles and translations count from the pose the bodies have at that moment, so author the bodies in their rest pose. It is rebuilt when a body is recreated or Connected Body, an anchor, the axis, Auto Length or Collide Connected changes; motor, limit and spring settings change the live joint without a rebuild, so scripts can set the motor speed every frame.
- Destroying either entity, or removing the component or a body, removes the joint; it is built again once both bodies exist (a recreated Rigidbody 2D or collider).

| Joint | Settings |
|---|---|
| Revolute | **Use Limits** (Lower/Upper Angle, degrees in the Inspector), **Use Motor** (Motor Speed in degrees per second, Max Motor Torque), **Use Spring** (Frequency, Damping). |
| Prismatic | **Axis** (slide direction in body A's frame), **Use Limits** (Lower/Upper Translation in meters), **Use Motor** (Motor Speed in m/s, Max Motor Force), **Use Spring**. |
| Weld | **Linear/Angular Frequency** (0 = rigid) and **Damping**. |
| Distance | **Auto Length** (on: measures the distance between the anchors when the joint is built) or **Length** in meters. Without **Use Spring** it is a rigid rod and ignores limits and motor. **Use Spring** (Frequency in Hz, Damping; 0 Hz = no pull, a slack rope), **Use Limits** (Min/Max Length in meters), **Use Motor** (Motor Speed in m/s, positive lengthens; Max Motor Force in N). |
| Wheel | **Suspension Axis** (in body A's frame, default up), **Use Spring** (on by default: 2 Hz, Damping 0.7), **Use Limits** (Lower/Upper Translation in meters along the axis), **Use Motor** (Motor Speed in degrees per second in the Inspector, Max Motor Torque in N·m). Put it on the chassis, set the wheel as Connected Body and Anchor to the wheel centre. |

A **Distance Joint 2D** uses its Connected Anchor as given (Auto Connected Anchor starts off): with the default (0, 0) it holds body B's origin, or the world origin without a Connected Body. A pendulum is a Distance Joint 2D on the bob with Connected Anchor set to the pivot in world space; a rope additionally turns on Use Spring at 0 Hz and Use Limits with Max Length.

An entity has at most one joint of each type. When a body needs several joints of the same type (a chassis welded to several parts), put the joints on the other bodies and set the chassis as their Connected Body.

```csharp
// A wheel: revolute joint from the wheel to its axle, driven by a motor.
var hinge = wheel.GetComponent<RevoluteJoint2D>();
hinge.EnableMotor = true;
hinge.MaxMotorTorque = 40f;
hinge.MotorSpeed = throttle * 30f;      // rad/s of body B relative to body A, counter-clockwise positive

// A suspension: the axle slides up and down in the chassis, a motor pushes it to its limit.
var spring = axle.GetComponent<PrismaticJoint2D>();
float compression = spring.JointTranslation;
Log.Info($"{spring.ReactionForce} {spring.IsCreated}");

// A car wheel: the wheel joint sits on the chassis, the wheel is its Connected Body.
var wheelJoint = chassis.GetComponent<WheelJoint2D>();
wheelJoint.EnableMotor = true;
wheelJoint.MaxMotorTorque = 50f;
wheelJoint.MotorSpeed = -throttle * 20f;   // rad/s; negative rolls a wheel to the right
float travel = wheelJoint.JointTranslation; // suspension travel in meters

// A rope of at most 4 m from a world hook.
var rope = weight.AddComponent<DistanceJoint2D>();
rope.ConnectedAnchor = new Vector2(0f, 10f);
rope.EnableSpring = true;                  // 0 Hz: no pull, only the limit holds it
rope.EnableLimit = true;
rope.MaxLength = 4f;
```

In C# joint angles and angular speeds are in radians (radians per second), unlike `Transform2D` rotations, which are degrees; lengths are meters. `ConnectedBody` is an `Entity?`; `IsCreated`, `ReactionForce`, `ReactionTorque`, and per type `JointAngle`/`JointTranslation`, `JointSpeed`, `MotorTorque`/`MotorForce` read the live joint. `DistanceJoint2D` adds `CurrentLength`, `RestLength` (the measured length with `AutoConfigureLength`) and `MotorForce`; `WheelJoint2D` adds `JointTranslation` (suspension travel), `JointAngularSpeed` and `MotorTorque`.

Scene keys: `RevoluteJoint2D`, `PrismaticJoint2D`, `WeldJoint2D`, `DistanceJoint2D`, `WheelJoint2D` with `connectedBody` (entity id string), `anchorX/Y`, `connectedAnchorX/Y`, `autoConfigureConnectedAnchor`, `collideConnected`, and per type `enableLimit`, `lowerAngle`/`upperAngle` (radians) or `lowerTranslation`/`upperTranslation`, `enableMotor`, `motorSpeed`, `maxMotorTorque`/`maxMotorForce`, `enableSpring`, `springHertz`, `springDampingRatio`, `axisX/Y` (prismatic), `linearHertz`, `angularHertz`, `linearDampingRatio`, `angularDampingRatio` (weld), `autoConfigureLength`, `length`, `minLength`, `maxLength`, `maxMotorForce` (distance; `motorSpeed` in m/s), `axisX/Y` and `maxMotorTorque` (wheel; `motorSpeed` in rad/s). A missing key takes the default, so files from older versions load unchanged.

### Joint types not yet available

Funke bundles Box2D 3.1. These joints are not offered as components yet:

- **Motor joint** (`b2MotorJointDef`): drives body B toward a target offset and angle relative to body A with force/torque caps (top-down friction, moving platforms with a soft hold). Workaround: a kinematic Rigidbody 2D moved from script, or forces.
- **Filter joint** (`b2FilterJointDef`): only switches off collision between two bodies. Workaround: Layer / Collides With masks or a shared negative Group Index.
- **Mouse/target joint**: the bundled Box2D 3.1 has no mouse joint type; dragging bodies needs a script that applies forces or moves a kinematic body.
- **Rope, pulley, gear and friction joints** from Box2D 2.x do not exist in Box2D 3.x. Use a Distance Joint 2D as a rope; pulleys and gears need scripted constraints.
- Spring force range (`lowerSpringForce`/`upperSpringForce`) of the distance joint, breaking thresholds (`b2Joint_SetForceThreshold`) and joint constraint tuning are not exposed.

## Gravity

`Physics2D.Gravity` reads and sets the world gravity (default `(0, -9.8)` m/s²). It is shared by every loaded scene and keeps its value until changed, so set it when your game starts.

## Queries

See [Scripting › Physics 2D](../Scripting/Scripting.md) for raycasts, overlap checks and layers.

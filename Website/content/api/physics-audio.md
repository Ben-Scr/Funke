# Funke.Audio
> A sound clip asset that scripts play as fire-and-forget one-shots.

Declare a `public Audio?` field and assign a `.wav`, `.ogg`, `.mp3` or `.flac` file in the Inspector. Use [[Audio.PlayOneShot]] for short effects, where overlapping copies are fine. For music, loops and sounds that belong to an object use an [[AudioSource]]. Volumes are multiplied with [[Audio.MasterVolume]]. There is no listener component: the main 3D camera hears, or the main 2D camera when there is no 3D camera. Automated runs are muted.

```csharp Play a hit sound with a small random volume
using Funke;

public class Hittable : EntityScript
{
    public Audio? HitSound;
    private readonly Random m_Random = new Random();

    public override void OnCollisionEnter2D(Collision2D collision)
    {
        HitSound?.PlayOneShot(m_Random.NextFloat(0.6f, 1f));
    }
}
```

```csharp A positional explosion that outlives its object
using Funke;

public class Bomb : EntityScript
{
    public Audio? Boom;

    public void Explode()
    {
        if (Transform3D != null)
            Audio.PlayOneShotAt(Boom, Transform3D.WorldPosition, volume: 1f, maxDistance: 80f);
        Destroy(Entity);
    }
}
```

## Members
- `UUID`: Asset GUID of the clip.
- `IsValid`: Whether the clip can be loaded; checking it loads the clip.
- `Name`: Asset display name, or a placeholder for a missing asset.
- `Path`: Path of the asset file.
- `PlayOneShot`: Plays the clip once at `volume` (1 is unchanged). Returns nothing to control it; use [[Audio.StartOneShot]] for that.
- `PlayOneShotAt`: Plays once from a world position; the static form does nothing when `clip` is null.
- `FromAssetUUID`: Returns the clip with this asset GUID, or null.

# Funke.AudioBus
>+ A group of sounds with a shared volume and low-pass filter.

Use a bus to change many sounds at once, for example to turn all effects down or muffle them under water. Create one, route sounds with [[AudioSource.Bus]], [[AudioStream.Bus]] or [[Audio.StartOneShot]], then call [[AudioBus.Configure]].

```csharp Muffle the effects while paused
using Funke;

public class Muffler : EntityScript
{
    private AudioBus m_Sfx;

    public override void OnStart()
    {
        m_Sfx = AudioBus.Create(volume: 1f);
        if (TryGetComponent<AudioSource>(out var source)) source.Bus = m_Sfx;
    }

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Escape))
            m_Sfx.Configure(AudioBus.Output, 0.5f, lowPassHz: 800f);
    }

    public override void OnDestroy() => m_Sfx.Destroy();
}
```

## Members

# Funke.AudioOneShot
>+ A single sound that was started with [[Audio.StartOneShot]] and can still be stopped or changed.

Get one from [[Audio.StartOneShot]] when you may have to stop or fade the sound.

```csharp Stop a charging sound when the button is released
using Funke;

public class Charger : EntityScript
{
    public Audio? ChargeSound;
    private AudioOneShot m_Sound;

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Space) && ChargeSound != null)
            m_Sound = ChargeSound.StartOneShot(0.8f);
        if (Input.GetKeyUp(KeyCode.Space))
            m_Sound.Stop();
    }
}
```

## Members
- `Stop`: Ends the sound now. Returns false when it already finished.

# Funke.AudioRolloff
>+ How a spatial sound gets quieter with distance.

## Members

# Funke.AudioSource
> A component that plays one clip on an entity, with volume, pitch, looping and optional 3D positioning.

Add it to the object that makes the sound, such as an engine or a torch. It plays one clip at a time; two loops on one object need two child entities. "Play On Awake" is a scene setting, not a C# property. Disabling the entity stops the source. [[AudioSource.Spatial]] makes it quieter with distance from the listener and pans it; otherwise the camera has no effect.

```csharp Start and stop an engine loop with its speed
using Funke;

public class Engine : EntityScript
{
    private AudioSource? m_Source;

    public override void OnStart() => m_Source = GetComponent<AudioSource>();

    public override void OnUpdate()
    {
        if (m_Source == null) return;
        float throttle = Input.GetKey(KeyCode.W) ? 1f : 0f;
        if (throttle > 0f && !m_Source.IsPlaying) m_Source.Play();
        if (throttle == 0f && m_Source.IsPlaying) m_Source.Stop();
        m_Source.Pitch = 1f + throttle * 0.5f;
    }
}
```

```csharp Make a looping sound positional
using Funke;

public class Campfire : EntityScript
{
    public Audio? Crackle;

    public override void OnStart()
    {
        AudioSource? source = AddComponent<AudioSource>();
        if (source == null || Crackle == null) return;
        source.Audio = Crackle;
        source.Loop = true;
        source.Spatial = true;
        source.MaxDistance = 12f;
        source.Rolloff = AudioRolloff.Linear;
        source.Play();
    }
}
```

## Members
- `Audio`: The clip the source plays.
- `Volume`: Linear gain from 0 to 1 (clamped); default 1. Multiplied with [[Audio.MasterVolume]].
- `Pitch`: Playback rate from 0.1 to 3 (clamped); default 1.
- `Loop`: Whether the clip starts over when it ends.
- `IsPlaying`: Whether the sound is currently audible, not paused or stopped.
- `IsPaused`: Whether it was paused and can be resumed.
- `Rolloff`: How volume falls with distance when spatial; default `Logarithmic`.
- `Play`: Starts the clip from the beginning, replacing what this source plays.
- `Pause`: Pauses and keeps the position.
- `Stop`: Stops and discards the position.
- `Resume`: Continues a paused sound. Does nothing after `Stop`.

# Funke.AudioStream
>+ Plays a long sound file from disk without loading all of it.

Use it for long or user-provided files, not project assets. Open it with a file path, call [[AudioStream.Play]], and dispose it when done.

```csharp Play a music file from disk
using Funke;

public class MusicPlayer : EntityScript
{
    public string File = "music.mp3";
    private AudioStream? m_Stream;

    public override void OnStart()
    {
        m_Stream = AudioStream.Open(File);
        if (m_Stream == null) { Log.Warn($"Cannot open {File}"); return; }
        m_Stream.Loop = true;
        m_Stream.Volume = 0.5f;
        m_Stream.Play();
    }

    public override void OnDestroy() => m_Stream?.Dispose();
}
```

## Members
- `FilePath`: The path passed to [[AudioStream.Open]].
- `IsValid`: Whether the stream is open; false after `Dispose`.
- `IsPlaying`: Whether it is currently playing.
- `Loop`: Whether it starts over at the end.

# Funke.BodyType
> How a physics body is moved: not at all, by script, or by the simulation.

## Members
- `Static`: Never moves.
- `Kinematic`: Moved by your script (velocity or transform); gravity and collisions do not push it.
- `Dynamic`: Moved by gravity, forces and collisions.

# Funke.BoxCollider2D
> A rectangle collision shape.

Sizes come from the Inspector (size times the entity's scale). See [[Collider2D]] for sensors, layers and materials. It needs the Funke.Physics2D module, and an entity holds at most one 2D collider.

```csharp Turn a box into a pickup zone
using Funke;

public class Zone : EntityScript
{
    public override void OnAwake()
    {
        BoxCollider2D? box = AddComponent<BoxCollider2D>();
        if (box == null) return;
        box.IsSensor = true;
        box.Density = 0f;
    }

    public override void OnTriggerEnter2D(Collision2D other) => Print(other.Other.Name);
}
```

## Members
- `Scale`: Current width and height in world units; (0, 0) before the physics shape exists.
- `Center`: Offset of the box from the entity, in world units.
- `Enabled`: Write-only. Turns the collider's whole physics body on or off. Ignored before the body exists and on compound child colliders.

# Funke.BoxCollider3D
> A box collision shape for 3D physics.

It needs the Funke.Physics3D module. Without a [[Rigidbody3D]] it is static level geometry. See [[Collider3D]] for triggers and friction.

```csharp Build a static wall
using Funke;

public class Wall : EntityScript
{
    public override void OnStart()
    {
        BoxCollider3D? box = AddComponent<BoxCollider3D>();
        if (box == null) return;
        box.Size = new Vector3(4f, 2f, 0.5f);
        box.Center = new Vector3(0f, 1f, 0f);
    }
}
```

## Members
- `Size`: Edge lengths in local units (default 1, 1, 1); the entity's scale applies on top.

# Funke.CapsuleCollider3D
> A capsule (cylinder with rounded ends), usually for characters and limbs.

```csharp Give an entity a horizontal capsule
using Funke;

public class Log : EntityScript
{
    public override void OnStart()
    {
        CapsuleCollider3D? capsule = AddComponent<CapsuleCollider3D>();
        if (capsule == null) return;
        capsule.Direction = CapsuleDirection.X;
        capsule.Radius = 0.3f;
        capsule.Height = 3f;
    }
}
```

## Members
- `Radius`: Radius in local units; default 0.5.
- `Direction`: Local axis the capsule stands along; default Y.

# Funke.CapsuleDirection
> The local axis a capsule collider runs along.

## Members

# Funke.CharacterController3D
>+ Moves a walking player or NPC in 3D: it climbs steps and slopes and stops at walls.

The usual way to build a walking player or NPC in 3D. It is not a rigid body: you steer it with [[CharacterController3D.Move]] and [[CharacterController3D.Jump]]. Do not put a [[Rigidbody3D]] or collider on the same entity. It exists only in Play mode and needs the Funke.Physics3D module. Up is world +Y.

```csharp Walk and jump with WASD
using Funke;

public class Walker : EntityScript
{
    public float Speed = 5f;
    public float JumpSpeed = 6f;
    private CharacterController3D? m_Controller;

    public override void OnStart() => m_Controller = GetComponent<CharacterController3D>();

    public override void OnUpdate()
    {
        if (m_Controller == null || Transform3D == null) return;
        Vector2 input = Input.GetAxis();
        Vector3 wish = Transform3D.Right * input.X + Transform3D.Forward * input.Y;
        m_Controller.Move(wish * Speed);
        if (Input.GetKeyDown(KeyCode.Space) && m_Controller.IsGrounded)
            m_Controller.Jump(JumpSpeed);
    }
}
```

## Members
- `Radius`: Capsule radius in world units; default 0.4.
- `SkinWidth`: Small gap kept to geometry to avoid snagging, in world units; default 0.02.
- `GravityScale`: Multiplier of [[Physics3D.Gravity]]; default 1.

# Funke.CircleCollider2D
> A circle collision shape, for balls, wheels and round pickups.

```csharp A bouncy ball
using Funke;

public class Ball : EntityScript
{
    public override void OnAwake()
    {
        AddComponent<Rigidbody2D>();
        CircleCollider2D? circle = AddComponent<CircleCollider2D>();
        if (circle == null) return;
        circle.Radius = 0.25f;
        circle.Bounciness = 0.8f;
    }
}
```

## Members
- `Radius`: Local radius; default 0.5. The world radius is multiplied by the larger scale axis.
- `Center`: Offset from the entity, in world units.
- `Enabled`: Write-only. Turns the collider's whole physics body on or off. Ignored before the body exists and on compound child colliders.

# Funke.Collider2D
>+ Base class of the 2D colliders.

A collider without a [[Rigidbody2D]] is static geometry. Collision callbacks need [[Collider2D.ContactEvents]] on at least one of the two colliders; sensor overlaps do not.

```csharp Make any collider report collisions
using Funke;

public class Reporter : EntityScript
{
    public override void OnStart()
    {
        if (TryGetComponent<CircleCollider2D>(out var collider))
        {
            Collider2D shared = collider;
            shared.ContactEvents = true;
            shared.Friction = 0.1f;
        }
    }

    public override void OnCollisionEnter2D(Collision2D collision) => Print(collision.Other.Name);
}
```

## Members
- `Friction`: Sliding resistance; default 0.3.
- `Bounciness`: Restitution from 0 (no bounce); default 0.

# Funke.Collider3D
>+ Base class of the 3D colliders.

Without a [[Rigidbody3D]] a collider is static. Child colliders without their own body join the nearest parent body. Membership in layers comes from [[Entity.Layer]] of the body owner.

```csharp Turn a collider into a trigger and watch it
using Funke;

public class Gate : EntityScript
{
    public override void OnStart()
    {
        if (TryGetComponent<BoxCollider3D>(out var box)) box.IsTrigger = true;
    }

    public override void OnTriggerEnter3D(Collision3D other) => Print($"{other.Other.Name} entered");
}
```

## Members
- `Friction`: Sliding resistance; default 0.5. A body averages the friction of its colliders.

# Funke.Collision2D
> What a 2D collision or trigger callback tells you about the contact.

`Self` is your script's side, `Other` the thing that touched it.

```csharp Destroy coins the player touches
using Funke;

public class Collector : EntityScript
{
    public override void OnTriggerEnter2D(Collision2D other)
    {
        if (other.Other.Name == "Coin") other.Other.Destroy();
    }
}
```

## Members
- `Self`: The entity of this side of the contact (the body that owns the script).
- `Other`: The entity on the other side.
- `EntityA`: First entity of the contact pair, in engine order. Prefer `Self` and `Other`.
- `EntityB`: Second entity of the contact pair.
- `ContactPoint`: World position of the contact; zero for triggers.

# Funke.Collision3D
> What a 3D collision or trigger callback tells you about the contact.

Use `Normal` and `RelativeVelocity` to judge how hard and from where something hit. The body's current velocity is already the velocity after the impact.

```csharp Take damage from hard hits only
using Funke;

public class Fragile : EntityScript
{
    public float Threshold = 5f;

    public override void OnCollisionEnter3D(Collision3D collision)
    {
        float impact = Vector3.Dot(collision.RelativeVelocity, collision.Normal);
        if (impact > Threshold) Print($"Broken by {collision.Other.Name}");
    }
}
```

## Members
- `Other`: The entity on the other side of the contact.
- `IsTrigger`: Whether this came from a trigger overlap.

# Funke.DistanceJoint2D
>+ Keeps two 2D bodies a set distance apart, as a rod, a spring or a rope.

Use it for rods, pendulums, ropes and springs. See [[Joint2D]] for the shared settings.

```csharp Swing from a hook as a pendulum
using Funke;

public class Pendulum : EntityScript
{
    public override void OnStart()
    {
        DistanceJoint2D? rope = AddComponent<DistanceJoint2D>();
        if (rope == null) return;
        rope.ConnectedAnchor = new Vector2(0f, 5f);
        rope.EnableSpring = true;
        rope.SpringHertz = 0f;
        rope.EnableLimit = true;
        rope.MaxLength = 4f;
    }
}
```

## Members
- `SpringHertz`: Spring frequency in Hz; 0 gives no pull, a slack rope.
- `SpringDampingRatio`: Spring damping; 1 is critical damping.
- `EnableLimit`: Whether the length stays between `MinLength` and `MaxLength`; needs the spring on.
- `MinLength`: Shortest length in meters.
- `MaxLength`: Longest length in meters.
- `EnableMotor`: Whether the motor changes the length; needs the spring on.
- `MotorForce`: Force the motor applied in the last step, in newtons.

# Funke.DistanceJoint3D
>+ A rod, rope or spring between two 3D bodies.

See [[Joint3D]].

```csharp Hang a lamp on a rope
using Funke;

public class HangingLamp : EntityScript
{
    public override void OnStart()
    {
        DistanceJoint3D? rope = AddComponent<DistanceJoint3D>();
        if (rope == null) return;
        rope.ConnectedAnchor = new Vector3(0f, 5f, 0f);
        rope.AutoConfigureDistance = false;
        rope.MinDistance = 0f;
        rope.MaxDistance = 2f;
    }
}
```

## Members
- `MinDistance`: Smallest allowed distance in meters; 0 allows a slack rope.
- `MaxDistance`: Largest allowed distance in meters; default 1.

# Funke.FixedJoint3D
>+ Glues two bodies together so they move as one, for breakable parts and attachments.

For parts that never come apart use a compound child instead. There is no break force; remove the joint from a script.

```csharp Break the glue under load
using Funke;

public class Breakable : EntityScript
{
    public float BreakForce = 500f;
    private FixedJoint3D? m_Joint;

    public override void OnStart() => m_Joint = GetComponent<FixedJoint3D>();

    public override void OnFixedUpdate()
    {
        if (m_Joint == null || m_Joint.ReactionForce.Length() <= BreakForce) return;
        Entity.RemoveComponent<FixedJoint3D>();
        m_Joint = null;
    }
}
```

## Members

# Funke.ForceMode3D
>+ Whether a vector passed to [[Rigidbody3D.AddForce]] is a force, an impulse, an acceleration or a change of velocity.

## Members

# Funke.HingeJoint3D
>+ Lets one body turn around an axis of another, for doors, levers and drawbridges.

Doors, levers and drawbridges. Put the joint on the fixed side and set [[Joint3D.ConnectedBody]] to the moving part, so that motor speeds and limits turn the way you expect.

```csharp Open a door with a motor
using Funke;

public class DoorMotor : EntityScript
{
    private HingeJoint3D? m_Hinge;

    public override void OnStart() => m_Hinge = GetComponent<HingeJoint3D>();

    public override void OnUpdate()
    {
        if (m_Hinge == null || !Input.GetKeyDown(KeyCode.E)) return;
        m_Hinge.EnableMotor = true;
        m_Hinge.MaxMotorTorque = 50f;
        m_Hinge.MotorSpeed = m_Hinge.JointAngle > 0.1f ? -1f : 1f;
    }
}
```

## Members
- `EnableLimit`: Whether the angle stays between `LowerAngle` and `UpperAngle`.
- `EnableMotor`: Whether the motor drives the hinge toward `MotorSpeed`.

# Funke.Joint2D
>+ Base class of the 2D joints.

The physics body of this entity is body A. A joint needs a body on the entity, and an entity holds at most one joint of each type. Limits, motor and spring values can be changed while it runs; changing bodies or anchors rebuilds it from the current pose.

## Members
- `CollideConnected`: Whether the two joined bodies collide with each other; default false.

# Funke.Joint3D
>+ Base class of the 3D joints.

## Members

# Funke.MediaCommand
>+ A button the user pressed on the phone's lock screen, in the notification or on a headset.

## Members

# Funke.MediaSession
>+ Shows the current track in the phone's notification and on its lock screen, with working buttons.

Only does something on Android; on desktop it is ignored. Set [[Audio.PlayInBackground]] as well.

```csharp Handle notification buttons
using Funke;

public class Player : EntityScript
{
    private AudioStream? m_Stream;

    public override void OnStart()
    {
        Audio.PlayInBackground = true;
        m_Stream = AudioStream.Open("song.mp3");
        m_Stream?.Play();
        MediaSession.SetNowPlaying("Song", "Artist", durationSeconds: m_Stream?.Length ?? 0f);
    }

    public override void OnUpdate()
    {
        if (m_Stream == null || !MediaSession.TryGetCommand(out var command, out float seek)) return;
        if (command == MediaCommand.Pause) m_Stream.Pause();
        else if (command == MediaCommand.Play) m_Stream.Play();
        else if (command == MediaCommand.Seek) m_Stream.Time = seek;
        MediaSession.SetPlaybackState(m_Stream.IsPlaying, m_Stream.Time);
    }

    public override void OnDestroy() => m_Stream?.Dispose();
}
```

## Members

# Funke.MeshCollider3D
> Collides with the triangles or convex hull of a mesh.

Use it for static level geometry. A dynamic body should use simple shapes; a concave mesh on one falls back to its convex hull with a warning.

```csharp Collide with the visible mesh
using Funke;

public class Rock : EntityScript
{
    public override void OnStart()
    {
        MeshCollider3D? collider = AddComponent<MeshCollider3D>();
        if (collider == null) return;
        collider.UseMeshRenderer = true;
        collider.Convex = true;
    }
}
```

## Members
- `Mesh`: Built-in primitive used when `UseMeshRenderer` is off and no `CustomMesh` is set.

# Funke.Physics.OverlapHit3D
>+ One collider found by an overlap query.

## Members
- `EntityID`: ID of the overlapping entity; reading it creates no `Entity` wrapper.

# Funke.Physics.Physics2D
> Raycasts, overlap tests, gravity and batch operations for 2D physics.

Import `Funke.Physics`. Queries search the colliders of the whole 2D world and need the Funke.Physics2D module. Pass a [[PhysicsLayer]] or `ulong` mask to search only some layers; the collision matrix does not affect queries. Methods ending in `All` allocate an array; methods ending in `Check` return `bool`. A polygon is given as flat x,y pairs relative to `origin`, 3 to 8 points. Box rotation is in degrees.

```csharp Jump only when standing on ground
using Funke;
using Funke.Physics;

public class Jumper : EntityScript
{
    public PhysicsLayer Ground;
    public float JumpImpulse = 7f;

    public override void OnUpdate()
    {
        if (Transform2D == null || !TryGetComponent<Rigidbody2D>(out var body)) return;
        bool grounded = Physics2D.RaycastCheck(Transform2D.WorldPosition, Vector2.Down, Ground, 0.6f);
        if (grounded && Input.GetKeyDown(KeyCode.Space))
            body.ApplyImpulse(Vector2.Up * JumpImpulse);
    }
}
```

```csharp Damage everything inside an explosion radius
using Funke;
using Funke.Physics;

public class Explosion : EntityScript
{
    public float Radius = 3f;
    public float Push = 6f;

    public override void OnStart()
    {
        if (Transform2D == null) return;
        Vector2 center = Transform2D.WorldPosition;
        foreach (Entity hit in Physics2D.OverlapCircleAll(center, Radius))
        {
            if (hit.Transform2D is not { } t || !hit.TryGetComponent<Rigidbody2D>(out var body)) continue;
            body.ApplyImpulse((t.WorldPosition - center).Normalized() * Push);
        }
    }
}
```

## Members
- `MaxPolygonVertices`: Largest number of points a polygon query accepts (8).
- `RaycastCheck`: Whether the ray hits anything within `maxDistance`.
- `Raycast`: Returns the nearest hit; check [[RaycastHit2D.Hit]]. `direction` is normalized internally, so distances are in world units.
- `OverlapCircle`: Returns a body overlapping the circle, or null.
- `OverlapBox`: Returns a body overlapping the rotated box, or null. `size` is the full width and height.
- `OverlapCircleAll`: Returns every body overlapping the circle.
- `OverlapBoxAll`: Returns every body overlapping the box.
- `ContainsPoint`: Returns a body whose shape contains the point, or null.
- `ContainsPointAll`: Returns every body containing the point.
- `ContainsPointCheck`: Whether any shape contains the point.
- `OverlapCircleCheck`: Whether anything overlaps the circle.
- `OverlapBoxCheck`: Whether anything overlaps the box.
- `OverlapPolygon`: Returns a body overlapping the polygon, or null.
- `OverlapPolygonAll`: Returns every body overlapping the polygon.
- `OverlapPolygonCheck`: Whether anything overlaps the polygon.

# Funke.Physics.Physics3D
>+ Raycasts, shape casts, overlap tests and gravity for 3D physics.

Import `Funke.Physics`. Queries see all loaded scenes and return hits only in Play mode with the Funke.Physics3D module. By default they skip triggers. The non-allocating `All` and overlap methods write into a span you provide and return a [[QueryResult3D]].

```csharp Shoot along the view and ignore yourself
using Funke;
using Funke.Physics;

public class Blaster : EntityScript
{
    public float Range = 40f;

    public override void OnUpdate()
    {
        if (!Input.GetMouseButtonDown(MouseButton.Left) || Transform3D == null) return;
        var filter = new QueryFilter3D(PhysicsLayer.All, ignore: Entity);
        Vector3 origin = Transform3D.WorldPosition + Vector3.Up;
        if (Physics3D.Raycast(origin, Transform3D.Forward, out RaycastHit3D hit, Range, filter))
            Print($"Hit {hit.Entity.Name} at {hit.Distance:F1} m");
    }
}
```

```csharp Find everything in a radius without allocating
using System;
using Funke;
using Funke.Physics;

public class Aura : EntityScript
{
    private readonly OverlapHit3D[] m_Hits = new OverlapHit3D[32];

    public override void OnFixedUpdate()
    {
        if (Transform3D == null) return;
        QueryResult3D found = Physics3D.OverlapSphere(Transform3D.WorldPosition, 5f, m_Hits.AsSpan(),
            new QueryFilter3D(PhysicsLayer.All, ignore: Entity));
        for (int i = 0; i < found.Count; i++)
            if (m_Hits[i].Entity.TryGetComponent<Rigidbody3D>(out var body))
                body.AddForce(Vector3.Up * 2f, ForceMode3D.Acceleration);
    }
}
```

## Members
- `Gravity`: World gravity in m/s²; default (0, -9.81, 0), reset when play restarts.
- `Raycast`: Returns true and the closest collider along the ray; overloads without `out` only test. `direction` sets the line, `maxDistance` is in world units.
- `CheckSphere`: Whether any collider overlaps the sphere.
- `RaycastAll`: Writes every hit along the ray, nearest first, into `results`.
- `SphereCastAll`: Like `SphereCast`, but writes every collider touched along the sweep.
- `CapsuleCastAll`: Like `CapsuleCast`, but writes every collider touched along the sweep.
- `BoxCastAll`: Like `BoxCast`, but writes every collider touched along the sweep.
- `OverlapCapsule`: Writes the colliders overlapping the capsule into `results`.
- `OverlapBox`: Writes the colliders overlapping the oriented box into `results`.

# Funke.Physics.QueryFilter3D
>+ A small value that narrows 3D queries.

A [[PhysicsLayer]] converts to it implicitly.

```csharp Look for enemies including their triggers
using Funke;
using Funke.Physics;

public class Sensor : EntityScript
{
    public PhysicsLayer Enemies;

    public override void OnUpdate()
    {
        if (Transform3D == null) return;
        QueryFilter3D filter = new QueryFilter3D(Enemies).WithTriggers().Ignoring(Entity);
        if (Physics3D.CheckCapsule(Transform3D.WorldPosition, Transform3D.WorldPosition + Vector3.Up * 2f, 1f, filter))
            Print("Enemy nearby");
    }
}
```

## Members
- `Layers`: Layers a collider's body owner must belong to.
- `IncludeTriggers`: Whether trigger colliders count.
- `WithTriggers`: Returns a copy that includes triggers (or not).
- `Ignoring`: Returns a copy that skips the body holding `entity`.

# Funke.Physics.QueryResult3D
>+ How many results a query found, and whether all of them fit into the array.

## Members
- `Count`: Number of results written into your buffer.
- `TotalHits`: Number of matches found, which can exceed the buffer length.
- `Overflowed`: Whether the buffer was too small for all matches.

# Funke.Physics.RaycastHit2D
> The result of a 2D raycast.

Always check `Hit` before reading the other fields.

```csharp Draw a ray from the player and report what it hits
using Funke;
using Funke.Physics;

public class Scanner : EntityScript
{
    public override void OnUpdate()
    {
        if (Transform2D == null) return;
        RaycastHit2D hit = Physics2D.Raycast(Transform2D.WorldPosition, Transform2D.Right, 10f);
        if (hit.Hit) Print($"{hit.Entity?.Name} at {hit.Distance:F2}");
    }
}
```

## Members
- `Point`: World position where the ray entered the collider.
- `Normal`: Surface direction at the hit, pointing away from the collider.
- `Distance`: Distance from the ray origin in world units.
- `Hit`: Whether anything was hit.

# Funke.Physics.RaycastHit3D
>+ What a 3D ray or shape cast hit, and where.

## Members
- `Point`: World position of the hit on the collider.
- `Normal`: Surface direction at the hit; for a sweep, pointing toward the cast shape.
- `Distance`: Distance travelled along the ray or sweep in world units.

# Funke.PhysicsLayer
>+ A set of named physics layers, for what collides and what a raycast sees.

Create layers in Project Settings > Physics. A new project has `Default`, `UI`, `Player`, `Enemy`, `World` and `Pickup`. The layer matrix controls which layers collide; queries use their own mask. Declare a `public PhysicsLayer` field to pick layers in the Inspector.

```csharp Put a new entity on a layer
using Funke;

public class Spawner : EntityScript
{
    public override void OnStart()
    {
        Entity enemy = Create2D("Enemy");
        enemy.Layer = PhysicsLayer.FromName("Enemy");
        PhysicsLayer solid = PhysicsLayer.FromNames("World", "Enemy");
        Print($"Is solid: {solid.Contains(enemy.Layer)}");
    }
}
```

## Members
- `Count`: Number of layers (64).
- `Mask`: The layers as bits, bit 0 being layer 0.
- `None`: No layers.
- `All`: All 64 layers.
- `Default`: Layer 0.
- `IsEmpty`: Whether no layer is set.
- `IsSingleLayer`: Whether exactly one layer is set.
- `FromIndex`: Returns the layer with this index; throws above 63.
- `FromName`: Returns the project layer with this name; throws when unknown.
- `GetName`: Returns the project name of the layer index.
- `GetIndex`: Returns the index of a layer name; throws when unknown.
- `TryGetIndex`: Like `GetIndex` but returns false instead of throwing.
- `TryFromName`: Like `FromName` but returns false instead of throwing.
- `FromNames`: Combines the named layers; throws if one is unknown.
- `FromIndices`: Combines layers by index.
- `Contains`: Whether all given layers are included.
- `Intersects`: Whether at least one of the layers is shared.
- `With`: Returns the union with `layers`.
- `Without`: Returns a copy with `layers` removed.
- `GetNames`: Returns the names of all included layers.

# Funke.PhysicsLayers
>+ Helper functions for layer masks stored as numbers.

Helpers that work with raw `ulong` masks, which [[Collider2D.Layer]] and [[Collider2D.CollisionMask]] use. Prefer [[PhysicsLayer]] in new code.

```csharp Choose what a collider collides with
using Funke;

public class Ghost : EntityScript
{
    public override void OnStart()
    {
        if (TryGetComponent<BoxCollider2D>(out var box))
            box.CollisionMask = PhysicsLayers.Mask(0, 4);
    }
}
```

## Members
- `All`: Mask with every bit set.
- `None`: Mask with no bits.
- `TryGetIndex`: Looks up a layer index by name; returns false when unknown.
- `FromName`: Same as [[PhysicsLayer.FromName]].
- `Contains`: Whether the mask includes layer index `layer`.

# Funke.PolygonCollider2D
> A collision shape from your own points: convex, concave or an open line.

A path of up to 8 convex or unordered points becomes their hull. A longer or concave outline, given in order, is split into convex pieces. An entity holds at most one 2D collider.

```csharp Make a triangle ramp
using System;
using Funke;

public class Ramp : EntityScript
{
    public override void OnStart()
    {
        PolygonCollider2D? shape = AddComponent<PolygonCollider2D>();
        if (shape == null) return;
        ReadOnlySpan<Vector2> points = new[] { new Vector2(0f, 0f), new Vector2(4f, 0f), new Vector2(4f, 2f) };
        shape.SetPoints(points);
    }
}
```

## Members
- `MaxVertices`: Largest point count of one convex piece (8).
- `MinVertices`: Smallest point count of a shape (3).
- `VertexCount`: Number of authored points in path 0.
- `Center`: Offset from the entity, in world units.
- `Size`: Multiplier applied to the authored points.
- `Enabled`: Write-only. Turns the collider's whole physics body on or off. Ignored before the body exists and on compound child colliders.
- `SetSides`: Replaces the shape with a regular polygon of 3 to 8 sides; other values are clamped.
- `GetWorldPoints`: Writes up to 8 vertices of the first piece relative to the body, not in world space, and returns the count.

# Funke.PrismaticJoint2D
>+ Lets one body slide along a line, for lifts, pistons and sliding doors.

Elevators, pistons and sliding doors. See [[Joint2D]].

```csharp Move a lift up and down
using Funke;

public class Lift : EntityScript
{
    private PrismaticJoint2D? m_Slider;

    public override void OnStart() => m_Slider = GetComponent<PrismaticJoint2D>();

    public override void OnFixedUpdate()
    {
        if (m_Slider == null) return;
        m_Slider.EnableMotor = true;
        m_Slider.MaxMotorForce = 1000f;
        if (m_Slider.JointTranslation > 3.9f) m_Slider.MotorSpeed = -1.5f;
        if (m_Slider.JointTranslation < 0.1f) m_Slider.MotorSpeed = 1.5f;
    }
}
```

## Members
- `Axis`: Slide direction in body A's frame; default (1, 0).
- `EnableLimit`: Whether translation stays between the two limits.
- `LowerTranslation`: Lowest translation in meters.
- `UpperTranslation`: Highest translation in meters.
- `EnableMotor`: Whether the motor drives toward `MotorSpeed`.
- `MaxMotorForce`: Motor strength in newtons; 0 leaves it without force.
- `EnableSpring`: Whether a spring pulls toward the built pose.
- `SpringHertz`: Spring frequency in Hz.
- `SpringDampingRatio`: Spring damping; 1 is critical damping.
- `JointTranslation`: Current translation in meters from the built pose.
- `JointSpeed`: Current sliding speed in m/s.
- `MotorForce`: Force the motor applied in the last step, in newtons.

# Funke.RevoluteJoint2D
>+ Lets two bodies turn around a shared point, for hinges, pendulums and wheels.

Hinges, pendulum arms and wheels on axles. Put the joint on the fixed side and connect the moving body, so that angles and motor direction are as expected.

```csharp Spin a windmill blade
using Funke;

public class Windmill : EntityScript
{
    public override void OnStart()
    {
        RevoluteJoint2D? hinge = AddComponent<RevoluteJoint2D>();
        if (hinge == null) return;
        hinge.EnableMotor = true;
        hinge.MotorSpeed = 1.5f;
        hinge.MaxMotorTorque = 200f;
    }
}
```

## Members
- `EnableLimit`: Whether the angle stays between the two limits.
- `LowerAngle`: Lowest angle in radians from the built pose.
- `UpperAngle`: Highest angle in radians from the built pose.
- `EnableMotor`: Whether the motor drives toward `MotorSpeed`.
- `MaxMotorTorque`: Motor strength in newton-meters; 0 leaves it without force.
- `EnableSpring`: Whether a spring pulls toward the built pose.
- `SpringHertz`: Spring frequency in Hz.
- `SpringDampingRatio`: Spring damping; 1 is critical damping.
- `JointAngle`: Current angle in radians from the built pose.
- `JointSpeed`: Current angular speed in radians per second.
- `MotorTorque`: Torque the motor applied in the last step, in newton-meters.

# Funke.Rigidbody2D
> Makes an entity a 2D physics body that gravity, forces and collisions move.

Add a collider to give it a shape. The module Funke.Physics2D must be enabled, or the component does nothing. Change velocities and apply forces in [[EntityScript.OnFixedUpdate]]. Writing the transform of a dynamic body teleports it and fights the solver. A force acts for one physics step; an impulse changes velocity at once.

```csharp Move a player with velocity and jump with an impulse
using Funke;

public class Runner : EntityScript
{
    public float Speed = 6f;
    public float JumpImpulse = 7f;
    private Rigidbody2D? m_Body;

    public override void OnStart()
    {
        m_Body = GetComponent<Rigidbody2D>();
        if (m_Body != null) m_Body.FreezeRotation = true;
    }

    public override void OnUpdate()
    {
        if (m_Body == null) return;
        Vector2 velocity = m_Body.LinearVelocity;
        velocity.X = Input.GetAxis().X * Speed;
        m_Body.LinearVelocity = velocity;
        if (Input.GetKeyDown(KeyCode.Space)) m_Body.ApplyImpulse(Vector2.Up * JumpImpulse);
    }
}
```

## Members
- `LinearVelocity`: Velocity in world units per second.
- `BodyType`: `Static`, `Kinematic` or `Dynamic` (default).
- `GravityScale`: Multiplier for gravity; default 1, 0 floats.
- `Mass`: Mass in kilograms. Setting it pins the value; otherwise it comes from collider density and area.
- `FreezePositionX`: Whether the body cannot move along X.
- `FreezePositionY`: Whether the body cannot move along Y.
- `FreezeRotation`: Whether the body cannot rotate.
- `Constraints`: All three locks as flags; setting it replaces all of them.
- `LocalCenterOfMass`: Center of mass relative to the body, in meters.
- `WorldCenterOfMass`: Center of mass in world coordinates.
- `ApplyForce`: Adds a force in newtons at the center of mass for one step. `wake` wakes a sleeping body.
- `ApplyImpulse`: Changes momentum at once, at the center of mass (N·s).
- `ApplyImpulseAtPoint`: Impulse at a world point; also spins the body when off center.
- `ApplyTorque`: Adds a turning force in N·m for one step, positive counter-clockwise.
- `ApplyAngularImpulse`: Changes spin at once.

# Funke.Rigidbody3D
>+ Makes an entity a 3D physics body that gravity, forces and collisions move.

Needs the Funke.Physics3D module. Velocities and forces only take effect in Play mode. For walking characters use [[CharacterController3D]]. Moving a kinematic body's transform pushes dynamic bodies; setting a dynamic body's position teleports it.

```csharp Launch a ball upward and keep it from tipping
using Funke;

public class Launcher : EntityScript
{
    public float Impulse = 8f;

    public override void OnStart()
    {
        if (!TryGetComponent<Rigidbody3D>(out var body)) return;
        body.Constraints = RigidbodyConstraints3D.FreezeRotation;
        body.AddForce(Vector3.Up * Impulse, ForceMode3D.Impulse);
    }
}
```

```csharp Push toward the input direction
using Funke;

public class Roller : EntityScript
{
    public float Force = 20f;
    private Rigidbody3D? m_Body;

    public override void OnStart() => m_Body = GetComponent<Rigidbody3D>();

    public override void OnFixedUpdate()
    {
        if (m_Body == null) return;
        Vector2 input = Input.GetAxis();
        m_Body.AddForce(new Vector3(input.X, 0f, -input.Y) * Force);
        m_Body.WakeUp();
    }
}
```

## Members
- `BodyType`: `Static`, `Kinematic` or `Dynamic` (default).
- `Mass`: Mass in kilograms; default 1.
- `LinearDrag`: Slows linear movement; default 0.05.
- `AngularDrag`: Slows rotation; default 0.05.
- `GravityScale`: Multiplier of [[Physics3D.Gravity]]; default 1.
- `Constraints`: Per-axis locks of position and rotation.
- `LinearVelocity`: Velocity in meters per second.
- `IsSleeping`: Whether the body is at rest and skipped by the solver.
- `AddForce`: Applies a force, impulse or velocity change at the center of mass; see [[ForceMode3D]].
- `AddForceAtPosition`: Like `AddForce` at a world point, which can also spin the body.
- `AddTorque`: Applies a rotational force or impulse.
- `WakeUp`: Wakes a sleeping body.
- `Sleep`: Puts the body to sleep until something touches it.

# Funke.RigidbodyConstraints2D
> Which movements of a 2D body are locked. Combine with `|`.

## Members

# Funke.SphereCollider3D
> A sphere collision shape.

```csharp Add a pickup radius
using Funke;

public class Pickup : EntityScript
{
    public override void OnStart()
    {
        SphereCollider3D? sphere = AddComponent<SphereCollider3D>();
        if (sphere == null) return;
        sphere.Radius = 1.5f;
        sphere.IsTrigger = true;
    }

    public override void OnTriggerEnter3D(Collision3D other) => Destroy(Entity);
}
```

## Members
- `Radius`: Local radius; default 0.5, scaled by the largest scale axis.

# Funke.VideoPlayer
>+ Plays a video file into a texture, for the UI or a sprite.

```csharp Show a video in a UI image
using Funke;
using Funke.UI;

public class Intro : EntityScript
{
    private VideoPlayer? m_Video;

    public override void OnStart()
    {
        m_Video = VideoPlayer.Open("intro.mp4");
        if (m_Video == null) return;
        if (TryGetComponent<Image>(out var image)) image.Texture = m_Video.Texture;
        m_Video.Play();
    }

    public override void OnUpdate()
    {
        if (m_Video != null && m_Video.IsAtEnd) m_Video.Stop();
    }

    public override void OnDestroy() => m_Video?.Dispose();
}
```

## Members
- `FilePath`: The path passed to `Open`.
- `IsValid`: Whether the player is open; false after `Dispose`.
- `Height`: Picture height in pixels; 0 for audio-only files.
- `HasVideo`: Whether the file has a picture track.
- `IsPlaying`: Whether playback is running.

# Funke.WeldJoint2D
>+ Glues two 2D bodies together.

Glues two bodies. A frequency of 0 Hz is rigid; above 0 it gives like a spring.

```csharp Weld a part to another body
using Funke;

public class Glue : EntityScript
{
    public Entity? Target;

    public override void OnStart()
    {
        WeldJoint2D? weld = AddComponent<WeldJoint2D>();
        if (weld == null) return;
        weld.ConnectedBody = Target;
        weld.AngularHertz = 4f;
        weld.AngularDampingRatio = 0.7f;
    }
}
```

## Members
- `LinearHertz`: Spring frequency holding the position, in Hz; 0 is rigid.
- `AngularHertz`: Spring frequency holding the angle, in Hz; 0 is rigid.
- `LinearDampingRatio`: Damping of the position spring; 1 is critical.
- `AngularDampingRatio`: Damping of the angle spring; 1 is critical.

# Funke.WheelJoint2D
>+ A wheel with suspension and an optional motor.

```csharp Drive a car wheel
using Funke;

public class Drive : EntityScript
{
    public float MaxSpin = 12f;
    private WheelJoint2D? m_Wheel;

    public override void OnStart() => m_Wheel = GetComponent<WheelJoint2D>();

    public override void OnFixedUpdate()
    {
        if (m_Wheel == null) return;
        m_Wheel.EnableMotor = true;
        m_Wheel.MaxMotorTorque = 20f;
        m_Wheel.MotorSpeed = -Input.GetAxis().X * MaxSpin;
    }
}
```

## Members
- `Axis`: Suspension direction in body A's frame; default (0, 1).
- `EnableLimit`: Whether suspension travel stays between the limits.
- `LowerTranslation`: Lowest travel in meters.
- `UpperTranslation`: Highest travel in meters.
- `EnableMotor`: Whether the motor spins the wheel.
- `EnableSpring`: Whether the suspension springs; on by default.
- `SpringHertz`: Suspension frequency in Hz; default 2.
- `SpringDampingRatio`: Suspension damping; default 0.7.
- `MotorTorque`: Torque the motor applied in the last step, in newton-meters.


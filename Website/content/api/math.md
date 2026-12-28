# Funke.AABB
> Axis-aligned rectangle in 2D world space, stored as its two corners.

An `AABB` is a value type for quick overlap tests without physics: screen areas, spawn zones, pickup boxes. It cannot be rotated. All borders are inclusive, so two boxes that only touch count as intersecting.

The constructor does not check or reorder the corners. `Min` must not exceed `Max` on either axis, or the tests give wrong results. For a 3D box use [[Bounds3D]].

```csharp Keep a player inside an arena
using Funke;

public class ArenaLimit : EntityScript
{
    private readonly AABB arena = AABB.FromCenterSize(Vector2.Zero, new Vector2(20f, 12f));

    public override void OnUpdate()
    {
        if (Transform2D is not { } player) return;

        Vector2 position = player.Position;
        if (arena.Contains(position)) return;

        position.Clamp(arena.Min, arena.Max);
        player.Position = position;
    }
}
```

## Members
- `Min`: Lower-left corner, the smallest X and Y.
- `Max`: Upper-right corner, the largest X and Y.
- `Center`: Point halfway between `Min` and `Max`.
- `Size`: Width and height as a vector, `Max - Min`.
- `Extents`: Half of `Size`.
- `Width`: Horizontal size, `Max.X - Min.X`.
- `Height`: Vertical size, `Max.Y - Min.Y`.
- `FromCenterSize`: Creates a box of the full `size` around `center`.
- `Contains`: Whether the point is inside the box or on its border.
- `Intersects`: Whether the two boxes overlap or touch.

# Funke.Aiming3D
> Helpers for 3D enemy and turret aiming: view cones, projectile lead, ballistic arcs and line of sight.

All inputs are world-space values. Angles are in degrees, times in seconds. The class holds no state.

`HasClearLine` casts a ray through the physics scene and needs the Funke.Physics3D module. The other methods are pure math.

```csharp A turret that leads a moving target
using Funke;

public class Turret : EntityScript
{
    public Vector3 TargetVelocity = new(4f, 0f, 0f);
    public float ProjectileSpeed = 30f;

    private Entity? player;

    public override void OnStart() => player = Entity.FindByName("Player");

    public override void OnUpdate()
    {
        if (Transform3D is not { } turret || player?.Transform3D is not { } target) return;

        Vector3 origin = turret.WorldPosition;
        if (!Aiming3D.InViewCone(origin, turret.Forward, target.WorldPosition, 60f, 40f)) return;

        if (Aiming3D.TryIntercept(origin, ProjectileSpeed, target.WorldPosition, TargetVelocity,
                out float time, out Vector3 point))
        {
            turret.FaceTowards3D(point, 120f, Time.DeltaTime);
        }
    }
}
```

## Members
- `InViewCone`: Whether `point` is within `range` and `halfAngleDegrees` (0 to 180) of `forward`, limits included. Zero `forward` gives false.

# Funke.Bounds3D
>+ An immutable axis-aligned box for containment, overlap and ray tests without physics.

Borders are inclusive. The constructor throws an `ArgumentException` if a value is not finite or `min` exceeds `max` on any axis.

Every change returns a new box: keep the result of `Encapsulate` and `Expand`. A `default` value is a zero-sized box at the origin.

```csharp Pick a box under the mouse without a collider
using Funke;

public class CrateHover : EntityScript
{
    public override void OnUpdate()
    {
        Camera3D? camera = Camera3D.Main;
        if (camera == null || Transform3D is not { } crate) return;
        if (!camera.TryScreenPointToRay(Input.MousePosition, out Ray ray)) return;

        Vector3 half = crate.Scale * 0.5f;
        var bounds = new Bounds3D(crate.WorldPosition - half, crate.WorldPosition + half);

        if (bounds.TryRaycast(ray, out float distance) && Input.GetMouseButtonDown(MouseButton.Left))
            Print($"Hit at {ray.GetPoint(distance)}");
    }
}
```

## Members
- `Min`: Corner with the smallest X, Y and Z.
- `Max`: Corner with the largest X, Y and Z.
- `Contains`: Whether the point is inside the box or on its surface.
- `Intersects`: Whether the two boxes overlap or touch.
- `ClosestPoint`: Returns the nearest point of the solid box. A point already inside is returned unchanged.
- `Encapsulate`: Returns a new box grown just enough to include the point.
- `TryRaycast`: Distance to the first hit along the ray, 0 if it starts inside. False on a miss.

# Funke.CameraFollow2D
>+ Smooths a 2D camera (or any position) toward a moving target.

Call [[CameraFollow2D.Step]] once per frame after the target moved, then write the result to the camera's transform. The first call snaps to the target.

`Damping` defaults to 8. Higher values follow more tightly and 0 snaps every frame. The smoothing does not depend on frame rate. Call `Reset` after a teleport or a target switch.

```csharp Attach to the camera to follow the player
using Funke;

public class Follow : EntityScript
{
    private readonly CameraFollow2D follow = new() { Offset = new Vector2(0f, 1.5f), Damping = 6f };

    private Entity? player;

    public override void OnStart() => player = Entity.FindByName("Player");

    public override void OnUpdate()
    {
        if (Transform2D is not { } camera || player?.Transform2D is not { } target) return;

        camera.Position = follow.Step(target.Position, Time.DeltaTime);
    }
}
```

## Members
- `Offset`: World-space offset added to the target position. Default (0, 0).
- `Damping`: Convergence rate per second, default 8. 0 snaps. Negative values make `Step` throw.
- `Position`: Result of the last `Step`.
- `IsInitialized`: Whether a `Step` has run since construction or the last `Reset`.
- `Reset`: Forgets the previous position, so the next `Step` snaps.
- `Step`: Moves toward `targetPosition + Offset` and returns the new position. A `deltaTime` of 0 holds still.

# Funke.CameraFollow3D
>+ Smooths a 3D camera that follows a target, with an offset and a look-at point.

Holds the state of a following camera. You feed it the target position each frame and apply the returned position to the camera transform yourself. It does not move anything on its own. For a component that does this without code, see [[CameraFollowRig]].

The first `Step` snaps. The default `Offset` (0, 2, 5) places the camera 2 units above and 5 units toward +Z, behind a target that looks along -Z. Non-finite input and negative `deltaTime` throw.

```csharp Third-person orbit camera on the right stick
using Funke;

public class OrbitCamera : EntityScript
{
    private readonly CameraFollow3D follow = new() { Damping = 10f };
    private float yaw;
    private float pitch = -20f;

    private Entity? player;

    public override void OnStart() => player = Entity.FindByName("Player");

    public override void OnUpdate()
    {
        if (Transform3D is not { } camera || player?.Transform3D is not { } target) return;

        Vector2 stick = Input.GetRightStick();
        yaw -= stick.X * 120f * Time.DeltaTime;
        pitch = Mathf.Clamp(pitch + stick.Y * 90f * Time.DeltaTime, -60f, 10f);

        Vector3 focus = target.WorldPosition + Vector3.Up;
        camera.Position = follow.StepOrbit(focus, yaw, pitch, 6f, Time.DeltaTime);
        camera.LocalRotation = follow.LookAt(focus);
    }
}
```

## Members
- `Offset`: World-space offset from the target, default (0, 2, 5). `StepOrbit` overwrites it.
- `Position`: Camera position computed by the last step.
- `IsInitialized`: Whether a step has run since construction or the last `Reset`.
- `Step`: Moves toward `targetPosition + Offset` and returns the new position. A `deltaTime` of 0 holds still.
- `LookAt`: Returns the rotation that points from `Position` at the target; identity if they coincide.

# Funke.CameraUtility
> Converts between screen, viewport and world coordinates, and picks what is under the mouse.

Screen points are pixels with the origin at the top left, like [[Input.MousePosition]]. Viewport points run from 0 to 1, also from the top left.

The `GetWorldMousePosition` and `GetMouseRay3D` methods throw when there is no camera or no hit. Use the `Try` methods where a miss is normal. The collider picking methods need the Funke.Physics3D module; plane and ray methods do not.

```csharp Move to the clicked spot on the ground plane
using Funke;

public class ClickToMove : EntityScript
{
    private Vector3 goal;

    public override void OnUpdate()
    {
        if (Transform3D is not { } unit) return;

        var ground = new Plane(Vector3.Up, Vector3.Zero);
        if (Input.GetMouseButtonDown(MouseButton.Left) &&
            CameraUtility.TryGetMouseWorldPosition3D(ground, out Vector3 point))
        {
            goal = point;
        }

        unit.Position = Vector3.MoveTowards(unit.Position, goal, 4f * Time.DeltaTime);
    }
}
```

```csharp Aim a 2D character at the mouse
using Funke;

public class AimAtMouse : EntityScript
{
    public override void OnUpdate()
    {
        if (Transform2D is not { } player || Camera2D.Main is not { } camera) return;

        Vector2 mouse = CameraUtility.GetWorldMousePosition2D(camera);
        TransformUtility.Face2D(player, mouse);
    }
}
```

## Members
- `ScreenToViewportPoint`: Divides a screen point by the screen size. The overload with `screenSize` uses that size instead.
- `ViewportToScreenPoint`: Multiplies a 0 to 1 point by the screen size. The overload with `screenSize` uses that size instead.
- `GetWorldMousePosition2D`: World position under the mouse for the given or pointed-at 2D camera. Throws `NullReferenceException` without one.
- `GetMouseRay3D`: World ray through the mouse position, using the 3D camera at the pointer. Throws `InvalidOperationException` without one.
- `TryGetMouseWorldPosition3D`: Intersects the mouse ray with `plane`. False without a camera or a hit in front.
- `TryScreenPointToWorld3D`: Intersects the ray through a screen point with `plane`. False without a camera or a hit in front.
- `TryPickMouse3D`: Raycasts from the mouse into colliders, up to `maxDistance` units (default 1000). All layers and no triggers by default.

# Funke.CaseConvention
> Target style for [[TextUtils.ToCase]].

# Funke.Color
> RGBA color with float channels, normally in the range 0 to 1.

Used for sprite tints, text, lights, camera clear colors and UI. Channels are not clamped, so arithmetic (`+`, `-`, `*` with a number) can leave the 0 to 1 range. It converts implicitly to and from [[Vector4]].

The constructor with three values sets alpha to 1. Note that `new Color()` without arguments is transparent black (all zeros), not white.

```csharp Flash a sprite red when damaged
using Funke;

public class HitFlash : EntityScript
{
    private readonly Color flash = Color.FromHex("#FF4040");
    private float heat;
    private SpriteRenderer? sprite;

    public override void OnStart() => sprite = Entity.GetComponent<SpriteRenderer>();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Space)) heat = 1f;
        heat = Mathf.MoveTowards(heat, 0f, 3f * Time.DeltaTime);

        if (sprite != null)
            sprite.Color = Color.Lerp(Color.White, flash, heat);
    }
}
```

## Members
- `R`: Red channel, 0 to 1.
- `G`: Green channel, 0 to 1.
- `B`: Blue channel, 0 to 1.
- `A`: Alpha (opacity): 0 is transparent, 1 is opaque.
- `White`: `#FFFFFF`
- `Black`: `#000000`
- `Red`: `#FF0000`
- `Green`: `#00FF00`
- `Blue`: `#0000FF`
- `Yellow`: `#FFFF00`
- `Cyan`: `#00FFFF`
- `Magenta`: `#FF00FF`
- `Gray`: `#808080`
- `Clear`: `#00000000`, fully transparent black.
- `LightGray`: `#BFBFBF`
- `Silver`: `#D4D4D4`
- `Orange`: `#FFA600`
- `Gold`: `#FFD600`
- `Pink`: `#FFBFCC`
- `SkyBlue`: `#87CFEB`
- `LightGreen`: `#8FED8F`
- `Lavender`: `#E6E6FA`
- `Peach`: `#FFCC99`
- `Cream`: `#FFFCD1`
- `DarkGray`: `#404040`
- `DarkRed`: `#800000`
- `DarkGreen`: `#006300`
- `DarkBlue`: `#000080`
- `Navy`: `#000047`
- `Brown`: `#664221`
- `Maroon`: `#800040`
- `Purple`: `#800080`
- `Indigo`: `#4A0082`
- `Teal`: `#008080`
- `Olive`: `#6B6B1F`
- `X`: Same value as `R`.
- `Y`: Same value as `G`.
- `Z`: Same value as `B`.
- `W`: Same value as `A`.
- `SetR`: Returns a copy with another red value. The original does not change.
- `SetG`: Returns a copy with another green value. The original does not change.
- `SetB`: Returns a copy with another blue value. The original does not change.
- `SetA`: Returns a copy with another alpha value, for fades. The original does not change.
- `Lerp`: Blends from `a` to `b`, all four channels. `t` is clamped to 0..1.
- `TryFromHex`: [[Color.FromHex]] that returns false instead of throwing; `color` is then white.

# Funke.CurveKey
>+ A key of a [[Graph]].

`Position.X` is the input and `Position.Y` the value at that input. The tangents are offsets from `Position` that shape the Bezier curve toward the neighboring keys.

## Members
- `Position`: Input (X) and value (Y) of the key.
- `InTangent`: Handle offset toward the previous key; X should be zero or negative.
- `OutTangent`: Handle offset toward the next key; X should be zero or positive.

# Funke.FilterOption
> Character set choice for [[TextUtils.GetFilterCharset]].

# Funke.Graph
>+ A curve you draw in the Inspector and read in a script.

Use a `Graph` when a designer should shape a value by hand: damage falloff, difficulty over time, a jump arc. Keys must be ordered by `Position.X`. Outside the first and last key the curve stays flat. A graph with no keys evaluates to 1.

```csharp Spawn faster as the round goes on
using Funke;

public class Spawner : EntityScript
{
    public Graph Difficulty = new();
    public float RoundSeconds = 120f;
    private float elapsed;
    private float cooldown;

    public override void OnUpdate()
    {
        elapsed += Time.DeltaTime;
        cooldown -= Time.DeltaTime;
        if (cooldown > 0f) return;

        float difficulty = Difficulty.Evaluate(elapsed / RoundSeconds);
        cooldown = Mathf.Lerp(2f, 0.3f, difficulty);
        Print("Spawn");
    }
}
```

## Members
- `Keys`: Keyframes in increasing X order. A new graph starts with a ramp from (0, 0) to (1, 1).

# Funke.Mathf
> Float math functions and constants for gameplay code.

Trigonometry uses radians; [[Mathf.MoveTowardsAngle]] and [[Mathf.SmoothDampAngle]] use degrees. Transform rotations in Funke are in degrees, so convert with `Deg2Rad` or `Rad2Deg`.

`Lerp` clamps its factor; [[Mathf.LerpUnclamped]] does not. For smooth following that behaves the same at any frame rate, use `Damp` or `SmoothDamp` instead of `Lerp(a, b, speed * Time.DeltaTime)`.

```csharp A floating, slowly spinning pickup
using Funke;

public class Pickup : EntityScript
{
    private Vector2 home;
    private float time;

    public override void OnStart()
    {
        if (Transform2D is { } t) home = t.Position;
    }

    public override void OnUpdate()
    {
        if (Transform2D is not { } t) return;

        time += Time.DeltaTime;
        float bob = Mathf.Sin(time * Mathf.TwoPI) * 0.2f;
        t.Position = home + new Vector2(0f, bob);
        t.Rotation = Mathf.Repeat(time * 90f, 360f);
    }
}
```

## Members
- `PI`: Half a turn in radians, about 3.14159.
- `TwoPI`: A full turn in radians.
- `HalfPI`: A quarter turn in radians.
- `Deg2Rad`: Multiply degrees by this to get radians.
- `Rad2Deg`: Multiply radians by this to get degrees.
- `Epsilon`: 0.000001, the tolerance used by `Approximately` and vector normalization. Not the smallest float.
- `Infinity`: Positive infinity.
- `Sin`: Sine of an angle in radians.
- `Cos`: Cosine of an angle in radians.
- `Tan`: Tangent of an angle in radians.
- `Asin`: Arc sine in radians. Inputs outside -1..1 give NaN.
- `Acos`: Arc cosine in radians. Inputs outside -1..1 give NaN.
- `Atan`: Arc tangent in radians.
- `Atan2`: Angle of the point (x, y) in radians, from -PI to PI. Note that `y` comes first.
- `Sqrt`: Square root. Negative input gives NaN.
- `Abs`: Value without its sign.
- `Pow`: `x` raised to the power `y`.
- `Log`: Natural logarithm (base e).
- `Log10`: Logarithm to base 10.
- `Exp`: e raised to the power `x`.
- `Floor`: Rounds down, toward negative infinity.
- `Ceil`: Rounds up, toward positive infinity.
- `Round`: Rounds to the nearest whole number; halves go to the even neighbor (2.5 becomes 2).
- `Sign`: Returns -1, 0 or 1. Zero gives 0.
- `Min`: Smallest of the given values.
- `Max`: Largest of the given values.
- `Clamp`: Limits `value` to `min`..`max`, both inclusive.
- `Clamp01`: Limits a value to 0..1.
- `Lerp`: Interpolates from `a` to `b`. `t` is clamped to 0..1.
- `LerpUnclamped`: Interpolates from `a` to `b` and extrapolates for `t` outside 0..1.
- `InverseLerp`: Where `value` lies between `a` and `b`, clamped to 0..1. Returns 0 if `a == b`.
- `MoveTowards`: Moves `current` toward `target` by at most `maxDelta` without overshooting. A negative `maxDelta` moves away.
- `SmoothStep`: Interpolates from `a` to `b` with soft start and end. `t` is clamped to 0..1.
- `Approximately`: Whether the values differ by less than `Epsilon`. The tolerance is absolute, so it is strict for large numbers.
- `Repeat`: Wraps `value` into 0 (inclusive) to `length` (exclusive), also for negative values. `length` must be positive.
- `PingPong`: Bounces between 0 and `length`, both inclusive. Negative values mirror positive ones. `length` must be positive.
- `MoveTowardsAngle`: Turns an angle in degrees toward another the short way. The result is in 0..360, 360 excluded.
- `SmoothDamp`: Eases toward `target` in about `smoothTime` seconds without overshooting. Keep `velocity` in a field between calls.
- `SmoothDampAngle`: [[Mathf.SmoothDamp]] for angles in degrees, turning the short way. The result is in 0..360.
- `Damp`: Exponential approach independent of frame rate. `rate` per second; 0 does not move, higher is faster.

# Funke.ParallelRandom
>+ Random numbers that are safe inside jobs and on background threads.

Each thread has its own generator, so it is safe inside jobs and background threads. Ranges and overloads work like [[Random]]: integer and float upper bounds are exclusive.

`SetSeed` affects only the thread that calls it, and you cannot choose which thread runs a job. For reproducible results keep a [[Random]] with your own seed.

```csharp Random starting data computed off the main thread
using System.Threading.Tasks;
using Funke;

public class Scatter : EntityScript
{
    private readonly Vector2[] offsets = new Vector2[10000];

    public override void OnStart()
    {
        Parallel.For(0, offsets.Length, i =>
        {
            offsets[i] = new Vector2(
                ParallelRandom.NextFloat(-50f, 50f),
                ParallelRandom.NextFloat(-50f, 50f));
        });
        Print($"First offset: {offsets[0]}");
    }
}
```

## Members
- `SetSeed`: Seeds the calling thread's generator only.
- `RemoveSeed`: Reseeds the calling thread's generator from the clock.
- `NextBool`: Returns true or false with equal chance.
- `NextByte`: Random byte: 0 to 255, or below `max`, or from `min` up to but excluding `max`.
- `NextInt`: Without arguments 0 to `int.MaxValue`. Otherwise from `min` (default 0) up to but excluding `max`.
- `NextFloat`: From `min` (default 0) up to but excluding `max` (default 1).
- `NextDouble`: From `min` (default 0) up to but excluding `max` (default 1).
- `NextString`: Random characters from `charset`, by default the letters a to z in both cases.
- `Next`: Generic form of the methods above. See [[Random.Next]] for supported types.

# Funke.PerlinNoise2D
>+ Smooth, repeatable noise for terrain, wind, flicker and camera shake.

The same seed and coordinates always give the same value. The constructor without a seed picks a random one.

At whole-number coordinates the noise is always 0, so scale your coordinates (for example by 0.1) before sampling. The pattern repeats every 256 units.

```csharp Fill a height map
using Funke;

public class Terrain : EntityScript
{
    public override void OnStart()
    {
        var noise = new PerlinNoise2D(1234);
        var heights = new float[64, 64];

        for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
        {
            float value = noise.SampleFractal01(x * 0.05f, y * 0.05f, 4, 0.5f, 2f);
            heights[x, y] = value * 10f;
        }

        Print($"Height at the middle: {heights[32, 32]}");
    }
}
```

## Members
- `SetSeed`: Rebuilds the noise pattern for this seed.
- `GetSeed`: Returns the seed of the current pattern.

# Funke.Plane
>+ An infinite flat surface given by a normal and any point on it.

Mostly used to turn a mouse ray into a world position, such as a spot on the ground.

The constructor normalizes the normal and throws for a zero-length or non-finite one. `default(Plane)` has no normal and never reports a hit. Rays hit from both sides.

```csharp Drag an object along the ground
using Funke;

public class Drag : EntityScript
{
    public override void OnUpdate()
    {
        if (!Input.GetMouseButton(MouseButton.Left)) return;
        if (Camera3D.Main is not { } camera || Transform3D is not { } item) return;

        var floor = new Plane(Vector3.Up, new Vector3(0f, item.Position.Y, 0f));
        if (camera.TryScreenPointToRay(Input.MousePosition, out Ray ray) &&
            floor.TryRaycast(ray, out float distance))
        {
            item.Position = ray.GetPoint(distance);
        }
    }
}
```

## Members
- `Normal`: Unit vector perpendicular to the plane.
- `Distance`: The constant in `Dot(Normal, point) + Distance = 0`; the signed distance of the world origin from the plane.

# Funke.Quaternion
>+ A rotation in 3D, without the problems of angles.

A rotation in 3D. Use it to combine and interpolate rotations without the problems of Euler angles. Angles passed in and returned are in degrees, and "forward" is local -Z. It matches [[Transform3D.LocalRotation]] and [[Transform3D.WorldRotation]].

Do not edit `X`, `Y`, `Z`, `W` by hand; build rotations with `Euler`, `AngleAxis` or `LookRotation`. `default(Quaternion)` is all zeros; rotation methods treat it as `Identity`. `==` compares components exactly, so two equal orientations can compare unequal; use `Angle` with a tolerance.

```csharp A door that swings open smoothly
using Funke;

public class Door : EntityScript
{
    private Quaternion closed;
    private bool open;

    public override void OnStart()
    {
        if (Transform3D is { } door) closed = door.LocalRotation;
    }

    public override void OnUpdate()
    {
        if (Transform3D is not { } door) return;
        if (Input.GetKeyDown(KeyCode.E)) open = !open;

        Quaternion goal = open ? closed * Quaternion.Euler(0f, 90f, 0f) : closed;
        door.LocalRotation = Quaternion.RotateTowards(door.LocalRotation, goal, 120f * Time.DeltaTime);
    }
}
```

## Members
- `X`: First component of the vector part.
- `Y`: Second component of the vector part.
- `Z`: Third component of the vector part.
- `W`: Scalar part.
- `Identity`: No rotation.
- `Normalized`: Returns a unit-length copy; zero or non-finite gives `Identity`.
- `Normalize`: Scales a quaternion to unit length. The instance method changes it, the static one returns a copy.
- `Euler`: Rotation from degrees: X pitch, Y yaw, Z roll, applied in that order.
- `LookRotation`: Points local -Z along `forward`; `up` defaults to [[Vector3.Up]]. Zero `forward` gives `Identity`.
- `Inverse`: The opposite rotation, which undoes this one.
- `RotateVector`: Returns the vector rotated by this quaternion. Same as `rotation * vector`; length is kept.
- `TryLookRotation`: [[Quaternion.LookRotation]] that returns false for a zero or non-finite `forward` or a non-finite `up`.
- `FromToRotation`: Shortest rotation that turns direction `from` onto `to`. Zero input gives `Identity`.
- `Angle`: Smallest angle between two rotations in degrees, 0 to 180.
- `RotateTowards`: Turns from `from` toward `to` by at most `maxDegreesDelta` degrees without overshooting.
- `Damp`: Frame-rate independent smoothing toward `target`. `rate` per second; higher is faster, 0 does not move.

# Funke.Random
>+ A random number generator of your own, with a seed you can repeat.

Use an instance when a system needs its own repeatable sequence, such as a level generator with a seed. For everyday randomness use [[RandomHandler]]. An instance is not thread-safe.

Upper bounds are exclusive: `NextInt(1, 7)` gives 1 to 6. The same seed gives the same sequence. The constructor without a seed seeds from the clock. In a file with `using System;` write `Funke.Random` to avoid a name clash.

```csharp Seeded loot with weighted rarity
using Funke;

public class LootChest : EntityScript
{
    public int Seed = 42;

    public override void OnStart()
    {
        var random = new Random((ulong)Seed);
        string[] rarities = { "Common", "Rare", "Legendary" };
        float[] weights = { 80f, 18f, 2f };

        for (int i = 0; i < 3; i++)
        {
            int gold = random.NextInt(10, 51);
            string rarity = rarities[random.WeightedIndex(weights)];
            Print($"{rarity} item and {gold} gold");
        }
    }
}
```

```csharp Scatter pieces around a point and shuffle a deck
using Funke;

public class Burst : EntityScript
{
    private readonly Random random = new();

    public override void OnStart()
    {
        for (int i = 0; i < 10; i++)
        {
            Vector2 offset = random.InsideUnitCircle() * 3f;
            Print($"Piece at {offset}");
        }

        int[] deck = { 1, 2, 3, 4, 5 };
        random.Shuffle<int>(deck);
        Print($"Top card: {deck[0]}");
    }
}
```

## Members
- `SetSeed`: Restarts the sequence from this seed. A seed of 0 is replaced by a fixed non-zero value.
- `RemoveSeed`: Reseeds from the clock, so the sequence is no longer repeatable.
- `GetSeed`: Returns the seed the sequence started from. Pass it to `SetSeed` to repeat the sequence from its beginning.
- `InsideUnitCircle`: Uniform random point inside a circle of radius 1.
- `OnUnitSphere`: Uniform random direction of length 1.
- `InsideUnitSphere`: Uniform random point inside a sphere of radius 1.
- `UniformRotation`: Random 3D rotation, uniform over all orientations.
- `WeightedIndex`: Random index, chosen in proportion to its weight. Throws for negative weights or when none is positive.
- `Shuffle`: Reorders the span in place; every order is equally likely.
- `NextBool`: Returns true or false with equal chance.
- `NextByte`: Random byte: 0 to 255, or below `max`, or from `min` up to but excluding `max`.
- `NextInt`: Without arguments 0 to `int.MaxValue`. Otherwise from `min` (default 0) up to but excluding `max`.
- `NextDouble`: From `min` (default 0) up to but excluding `max` (default 1). Throws if `max` is not above `min`.
- `NextFloat`: From `min` (default 0) up to but excluding `max` (default 1). Throws if `max` is not above `min`.
- `NextColor`: Opaque color with random red, green and blue.
- `NextString`: `length` (default 10) random characters from `charset`, by default a to z in both cases.
- `Next`: Generic draw for int, float, double and byte; without arguments also bool, string and [[Color]]. Other types throw.

# Funke.RandomHandler
>+ The shared random number generator for ordinary gameplay code.

One shared, clock-seeded generator for gameplay on the main thread. Ranges work like [[Random]]: upper bounds are exclusive. Unlike `Random`, `NextInt`, `NextFloat` and `NextDouble` here always need at least a `max`.

It is not thread-safe; use [[ParallelRandom]] in jobs. Calling `SetSeed` changes the sequence for every script that uses it.

```csharp Spawn at a random place with a random delay
using Funke;

public class MeteorSpawner : EntityScript
{
    private float cooldown;

    public override void OnUpdate()
    {
        cooldown -= Time.DeltaTime;
        if (cooldown > 0f) return;

        cooldown = RandomHandler.NextFloat(0.5f, 2f);
        var position = new Vector2(RandomHandler.NextFloat(-8f, 8f), 6f);
        int size = RandomHandler.NextInt(1, 4);
        Print($"Meteor of size {size} at {position}");
    }
}
```

## Members
- `SetSeed`: Restarts the shared sequence from this seed.
- `RemoveSeed`: Reseeds from the clock.
- `NextBool`: Returns true or false with equal chance.
- `NextByte`: Random byte: 0 to 255, or below `max`, or from `min` up to but excluding `max`.
- `NextInt`: From `min` (default 0) up to but excluding `max`.
- `NextFloat`: From `min` (default 0) up to but excluding `max`.
- `NextDouble`: From `min` (default 0) up to but excluding `max`.
- `NextString`: `length` (default 10) random characters from `charset`, by default a to z in both cases.
- `Next`: Generic draw for int, float, double and byte; without arguments also bool, string and [[Color]]. Other types throw.

# Funke.Ray
>+ A start point and a direction, used for mouse picking and geometric tests.

The direction is normalized on construction; a zero direction becomes (0, 0, -1). To test against colliders, pass the ray to [[Physics3D]].

```csharp Click a spherical target without a collider
using Funke;

public class Target : EntityScript
{
    public float Radius = 0.5f;

    public override void OnUpdate()
    {
        if (!Input.GetMouseButtonDown(MouseButton.Left)) return;
        if (Camera3D.Main is not { } camera || Transform3D is not { } target) return;

        if (camera.TryScreenPointToRay(Input.MousePosition, out Ray ray) &&
            ray.TryIntersectSphere(target.WorldPosition, Radius, out float distance))
        {
            Print($"Hit at {ray.GetPoint(distance)}");
        }
    }
}
```

## Members
- `Origin`: Start point of the ray.
- `Direction`: Unit-length direction.
- `TryIntersectSphere`: Distance to the sphere along the ray, 0 if it starts inside. Negative `radius` throws.

# Funke.RectTransformUtility
>+ Converts screen and world positions into positions for UI.

Use it to place UI over things: health bars above enemies, markers for objectives, or elements that follow the mouse. Needs `using Funke.UI;` for [[RectTransform]].

```csharp Keep a name tag above a 3D character
using Funke;
using Funke.UI;

public class NameTag : EntityScript
{
    private Entity? hero;
    private RectTransform? rect;

    public override void OnStart()
    {
        hero = Entity.FindByName("Hero");
        rect = Entity.GetComponent<RectTransform>();
    }

    public override void OnUpdate()
    {
        if (rect == null || Camera3D.Main is not { } camera || hero?.Transform3D is not { } target) return;

        Vector3 head = target.WorldPosition + Vector3.Up * 2f;
        if (RectTransformUtility.TryWorldToAnchoredPosition(camera, head, rect,
                out Vector2 position, out ScreenPointStatus status))
        {
            rect.AnchoredPosition = position;
        }
    }
}
```

## Members
- `GetMouseLocalPoint`: Mouse position in the rect's local space, origin at its pivot. Throws `InvalidOperationException` if it cannot be mapped.

# Funke.Space
> Coordinate space in which a movement or rotation is applied.

## Members
- `Local`: Along the object's own axes.
- `World`: Along the world axes.

# Funke.TextUtils
> String helpers for filtering, casing and formatting text.

Casing methods use the current culture. The character constants are handy as a `charset` for [[Random.NextString]].

```csharp Clean up a player name
using Funke;

public class NameEntry : EntityScript
{
    public override void OnStart()
    {
        char[] allowed = TextUtils.GetFilterCharset(FilterOption.Alphanumeric);
        string cleaned = TextUtils.KeepOnly("  max_the GREAT!! ", allowed);
        string display = TextUtils.ToCase(cleaned, CaseConvention.PascalCase);
        string tagged = TextUtils.ToColoredString(TextUtils.WrapWith(display, '[', ']'), "FFCC00");
        Print(tagged);
    }
}
```

## Members
- `Digits`: The characters 0 to 9.
- `LettersUppercase`: The letters A to Z.
- `LettersLowercase`: The letters a to z.
- `Letters`: Lowercase then uppercase letters.
- `Space`: The space character.
- `RemoveChars`: Returns the string without any of the listed characters.
- `KeepOnly`: Returns only the listed characters of the string. An empty list gives an empty string.
- `GetFilterCharset`: Returns digits, letters or both as an array, with a space unless `useSpace` is false.
- `ToHex`: Uppercase hex after `#`, at least two digits. Several `int` values share one `#`; several `long` values each get one.
- `WordsCount`: Number of spaces plus one. Repeated spaces and an empty string still count.
- `ToString`: Formats a sequence as `[a, b, c]`. Null items throw.
- `ToCase`: Splits at spaces and rejoins in the chosen style. Other separators stay as they are.
- `WrapWith`: Puts a mark before and after the string; one mark is used for both sides.
- `ToColoredString`: Wraps text in a rich text color tag. Pass `hexColor` as `RRGGBB` or `RRGGBBAA`, with or without `#`, so `Color.ToHex()` works directly.
- `DifferentCharsCount`: Number of distinct characters, case-sensitive.
- `Capitalize`: Uppercases the first character and lowercases all the others.

# Funke.TransformUtility
> World-space operations for [[Transform3D]] and aiming helpers for [[Transform2D]].

The 3D methods are mostly extension methods, so you call them on a transform: `Transform3D.Rotate(...)`. They compute from the current local values of the object and its parents and must run on the main thread. Angles are in degrees unless the name says `Radians`. Zero rotation axes and non-finite values throw.

None of these move a physics body with collision. In 2D, rotation 0 means the sprite's up axis points along +Y, which is what `Face2D` and `LookAt2D` assume.

```csharp A satellite orbiting and facing its planet
using Funke;

public class Satellite : EntityScript
{
    public float DegreesPerSecond = 45f;

    private Entity? planet;

    public override void OnStart() => planet = Entity.FindByName("Planet");

    public override void OnUpdate()
    {
        if (Transform3D is not { } self || planet?.Transform3D is not { } center) return;

        Vector3 pivot = center.GetWorldPosition();
        self.RotateAround(pivot, Vector3.Up, DegreesPerSecond * Time.DeltaTime);
        TransformUtility.Face3D(self, pivot);
    }
}
```

```csharp Turn a 2D enemy toward the player
using Funke;

public class Chaser : EntityScript
{
    private Entity? player;

    public override void OnStart() => player = Entity.FindByName("Player");

    public override void OnUpdate()
    {
        if (Transform2D is not { } self || player?.Transform2D is not { } target) return;

        TransformUtility.Face2D(self, target.Position, 8f * Time.DeltaTime);
        Vector2 direction = TransformUtility.DirectionTo2D(self.Position, target.Position);
        self.Position += direction * 2f * Time.DeltaTime;
    }
}
```

## Members
- `GetWorldPose`: Returns the current world position and rotation together.
- `TrySetWorldPose`: Sets world position and rotation. False if the parent transform cannot represent them or a value is invalid.
- `SetWorldPosition`: Sets the world position. Throws `InvalidOperationException` if the parent matrix cannot be inverted.
- `InverseTransformVector`: World vector to local space, undoing rotation and scale. Throws if the world matrix is singular.
- `InverseTransformDirection`: World direction to local space using rotation only; length is kept.
- `Rotate`: Turns by `degrees` around `axis`. `Local` uses the object's own axes; a zero axis throws.
- `Face3D`: Points the object's -Z at the world `target`; `up` defaults to [[Vector3.Up]].
- `TryLookAt3D`: Rotation from one world point toward another. False if they coincide.
- `DirectionTo3D`: Unit vector from `origin` to `target`, or zero if they coincide.
- `RotatePoint3D`: Returns the point rotated around `pivot` about `axis` by `degrees`.
- `FaceTowards3D`: Turns toward `target` by at most `maxDegreesPerSecond * deltaTime`. Call it every frame.
- `FaceOnPlane3D`: Turns toward `target` while staying upright on the plane `normal`. False if there is no direction.
- `TransformNormal`: Local surface normal to a unit world normal, correct under non-uniform scale.
- `LookAt2D`: Returns the angle in degrees at which the up axis faces `target`. `lerp` (0..1) blends from the current angle.
- `LookAt2DRadians`: [[TransformUtility.LookAt2D]] in radians. `lerp` is clamped to 0..1, default 1.

# Funke.Vector2
> 2D float vector for positions, directions and sizes, with Y pointing up in world space.

A value type: changing a copy does not change the original, so write it back to the transform. Operators `+ - * /` work per component or with a number. It converts implicitly to [[Vector3]] (Z = 0).

`Normalized` returns zero for vectors of length 0.000001 or less, so a resting stick does not produce NaN. Note that screen points have Y pointing down.

```csharp Move with WASD at the same speed diagonally
using Funke;

public class Mover : EntityScript
{
    public float Speed = 5f;

    public override void OnUpdate()
    {
        if (Transform2D is not { } t) return;

        Vector2 direction = Vector2.Zero;
        if (Input.GetKey(KeyCode.W)) direction += Vector2.Up;
        if (Input.GetKey(KeyCode.S)) direction += Vector2.Down;
        if (Input.GetKey(KeyCode.A)) direction += Vector2.Left;
        if (Input.GetKey(KeyCode.D)) direction += Vector2.Right;

        t.Position += direction.Normalized() * Speed * Time.DeltaTime;
    }
}
```

## Members
- `X`: Horizontal component.
- `Y`: Vertical component, positive is up in world space.
- `Zero`: (0, 0)
- `One`: (1, 1)
- `Right`: (1, 0)
- `Left`: (-1, 0)
- `Up`: (0, 1)
- `Down`: (0, -1)
- `Length`: Distance from the origin.
- `LengthSquared`: Length squared; cheaper, for comparing distances.
- `Normalized`: Returns a copy of length 1, or zero for a near-zero vector.
- `Normalize`: Scales this vector to length 1. A near-zero vector stays unchanged.
- `Dot`: Dot product; positive when the vectors point the same way, 0 when perpendicular.
- `Distance`: Distance between two points.
- `SmoothDamp`: Eases toward `target` in about `smoothTime` seconds without overshooting. Keep `velocity` in a field between calls.
- `Lerp`: Interpolates from `a` to `b`. `t` is clamped to 0..1.
- `MoveTowards`: Moves toward `target` by at most `maxDelta` units without overshooting. A negative value moves away.
- `Reflect`: Mirrors `direction` at a surface. `normal` must already have length 1.
- `Perpendicular`: Returns `v` rotated 90 degrees counter-clockwise.
- `Angle`: Unsigned angle between two directions in degrees, 0 to 180. Zero vectors give 0.
- `Clamp`: Limits each component of this vector to the range, modifying it.
- `ToString`: Text like `Vector2(1, 2)`, with an optional number format such as `"F2"`.
- `TryFormat`: Writes the text into `destination` without allocating. False if it is too small.

# Funke.Vector2Int
> 2D integer vector for grid cells, tile coordinates and pixel sizes.

Converts implicitly to [[Vector2]]. Converting from float types is explicit and truncates toward zero, so -0.5 becomes 0. Use `Mathf.Floor` first for grid cells at negative positions. Integer division also truncates.

```csharp Snap the mouse to a tile grid
using Funke;

public class TileCursor : EntityScript
{
    public override void OnUpdate()
    {
        if (Transform2D is not { } cursor || Camera2D.Main is not { } camera) return;

        Vector2 mouse = camera.ScreenToWorld(Input.MousePosition);
        var cell = new Vector2Int((int)Mathf.Floor(mouse.X), (int)Mathf.Floor(mouse.Y));
        cell.Clamp(Vector2Int.Zero, new Vector2Int(15, 15));

        cursor.Position = (Vector2)cell + new Vector2(0.5f, 0.5f);
    }
}
```

## Members
- `X`: Horizontal component.
- `Y`: Vertical component.
- `Zero`: (0, 0)
- `One`: (1, 1)
- `Right`: (1, 0)
- `Left`: (-1, 0)
- `Up`: (0, 1)
- `Down`: (0, -1)
- `Length`: Distance from the origin, as a float.
- `LengthSquared`: Integer length squared. Overflows for very large components.
- `Clamp`: Limits this vector to the inclusive range, modifying it. Throws if `min` exceeds `max`.
- `Dot`: Integer dot product.
- `Distance`: Straight-line distance between two cells.
- `Min`: Smaller value of each component.
- `Max`: Larger value of each component.

# Funke.Vector3
>+ Three floats: a position, direction or scale in 3D. +Y is up and forward is -Z.

A value type in a right-handed system: +X right, +Y up, and forward is -Z. Operators `+ - * /` work per component or with a number (there is no vector divided by vector).

`Normalized` returns zero for near-zero vectors. Several methods, such as `MoveTowards`, `SmoothDamp` and `Project`, throw `ArgumentOutOfRangeException` for NaN or infinite input.

```csharp Fly relative to where the object faces
using Funke;

public class Drone : EntityScript
{
    private Vector3 velocity;

    public override void OnUpdate()
    {
        if (Transform3D is not { } t) return;

        Vector3 wanted = Vector3.Zero;
        if (Input.GetKey(KeyCode.W)) wanted += t.Forward;
        if (Input.GetKey(KeyCode.S)) wanted -= t.Forward;
        if (Input.GetKey(KeyCode.D)) wanted += t.Right;
        if (Input.GetKey(KeyCode.A)) wanted -= t.Right;
        if (Input.GetKey(KeyCode.Space)) wanted += Vector3.Up;

        velocity = Vector3.Damp(velocity, wanted.Normalized() * 8f, 5f, Time.DeltaTime);
        t.Position += velocity * Time.DeltaTime;
    }
}
```

## Members
- `X`: Component toward the right.
- `Y`: Component upward.
- `Z`: Component toward the viewer; negative is forward.
- `Zero`: (0, 0, 0)
- `One`: (1, 1, 1)
- `Right`: (1, 0, 0)
- `Left`: (-1, 0, 0)
- `Up`: (0, 1, 0)
- `Down`: (0, -1, 0)
- `Forward`: (0, 0, -1)
- `Back`: (0, 0, 1)
- `XY`: The X and Y components as a [[Vector2]].
- `Length`: Distance from the origin.
- `LengthSquared`: Length squared; cheaper, for comparing distances.
- `Normalized`: Returns a copy of length 1, or zero for a near-zero vector.
- `Normalize`: Scales this vector to length 1. A near-zero vector stays unchanged.
- `Dot`: Dot product; positive when the vectors point the same way, 0 when perpendicular.
- `Cross`: Vector perpendicular to both, by the right-hand rule. Parallel inputs give zero.
- `Distance`: Distance between two points.
- `DistanceSquared`: Squared distance, for cheap range checks.
- `ClosestPointOnSegment`: Nearest point to `point` on the line segment from `start` to `end`.
- `LerpUnclamped`: Interpolates from `a` to `b` and extrapolates for `t` outside 0..1.
- `TryNormalize`: Gives a unit vector. False and zero for a zero or non-finite input.
- `Project`: The part of `vector` that runs along `normal`. A zero `normal` gives zero.
- `ProjectOnPlane`: `vector` with its part along `normal` removed, for sliding on surfaces.
- `Reflect`: Mirrors `vector` at the surface with `normal`, which is normalized for you. A zero normal changes nothing.
- `Angle`: Unsigned angle between two directions in degrees, 0 to 180. Zero vectors give 0.
- `SignedAngle`: Angle in degrees, -180 to 180, positive when counter-clockwise viewed from the tip of `axis`. Zero input gives 0.
- `Damp`: Frame-rate independent smoothing toward `target`. `rate` per second; 0 does not move.
- `Lerp`: Interpolates from `a` to `b`. `t` is clamped to 0..1.
- `ToString`: Text like `Vector3(1, 2, 3)`, with an optional number format such as `"F2"`.
- `TryFormat`: Writes the text into `destination` without allocating. False if it is too small.

# Funke.Vector3Int
> 3D integer vector for voxel and grid coordinates.

Converts implicitly to [[Vector3]]. Converting from float vectors is explicit and truncates toward zero, so use `Mathf.Floor` first for negative positions.

```csharp Walk the six neighbors of a voxel
using Funke;

public class Neighbors : EntityScript
{
    public override void OnStart()
    {
        var cell = new Vector3Int(4, 0, 7);
        Vector3Int[] directions =
        {
            Vector3Int.Right, Vector3Int.Left, Vector3Int.Up,
            Vector3Int.Down, Vector3Int.Forward, Vector3Int.Back,
        };

        foreach (Vector3Int direction in directions)
            Print(cell + direction);
    }
}
```

## Members
- `X`: Component toward the right.
- `Y`: Component upward.
- `Z`: Component along the depth axis; negative is forward.
- `Zero`: (0, 0, 0)
- `One`: (1, 1, 1)
- `Right`: (1, 0, 0)
- `Left`: (-1, 0, 0)
- `Up`: (0, 1, 0)
- `Down`: (0, -1, 0)
- `Forward`: (0, 0, -1)
- `Back`: (0, 0, 1)
- `XY`: The X and Y components.
- `Length`: Distance from the origin, as a float.
- `LengthSquared`: Integer length squared. Overflows for very large components.
- `Clamp`: Limits this vector to the inclusive range, modifying it. Throws if `min` exceeds `max`.
- `Dot`: Integer dot product.
- `Cross`: Vector perpendicular to both, by the right-hand rule.
- `Distance`: Straight-line distance between two cells.
- `Min`: Smaller value of each component.
- `Max`: Larger value of each component.

# Funke.Vector4
>+ A group of four floats, mostly for shader values and colors.

It converts implicitly to and from [[Color]], with X, Y, Z, W as red, green, blue, alpha. It has no normalize method.

```csharp Pulse a sprite tint using vector math
using Funke;

public class Pulse : EntityScript
{
    private float time;
    private SpriteRenderer? sprite;

    public override void OnStart() => sprite = Entity.GetComponent<SpriteRenderer>();

    public override void OnUpdate()
    {
        time += Time.DeltaTime;
        var dim = new Vector4(0.3f, 0.3f, 0.3f, 1f);
        Vector4 value = Vector4.Lerp(dim, Vector4.One, Mathf.PingPong(time, 1f));

        if (sprite != null)
            sprite.Color = value;
    }
}
```

## Members
- `X`: First component (red for colors).
- `Y`: Second component (green).
- `Z`: Third component (blue).
- `W`: Fourth component (alpha).
- `Zero`: All components 0.
- `One`: All components 1.
- `XY`: The first two components.
- `XYZ`: The first three components.
- `Length`: Euclidean length over all four components.
- `Dot`: Sum of the component products.
- `Lerp`: Interpolates from `a` to `b`. `t` is clamped to 0..1.
- `ToString`: Text like `Vector4(1, 2, 3, 4)`, with an optional number format.
- `TryFormat`: Writes the text into `destination` without allocating. False if it is too small.

# Funke.Vector4Int
> Four integers, for packed data such as indices or cell ranges.

Converting from float vectors is explicit and truncates toward zero. It converts implicitly to [[Vector4]].

```csharp Store a tile rectangle as x, y, width, height
using Funke;

public class Room : EntityScript
{
    public override void OnStart()
    {
        var room = new Vector4Int(2, 3, 8, 5);
        Vector2Int origin = room.XY;
        var size = new Vector2Int(room.Z, room.W);

        Print($"Room from {origin} to {origin + size}");
    }
}
```

## Members
- `X`: First component.
- `Y`: Second component.
- `Z`: Third component.
- `W`: Fourth component.
- `Zero`: All components 0.
- `One`: All components 1.
- `XY`: The first two components.
- `XYZ`: The first three components.
- `Length`: Euclidean length, as a float.
- `LengthSquared`: Integer length squared. Overflows for very large components.
- `Clamp`: Limits this vector to the inclusive range, modifying it. Throws if `min` exceeds `max`.
- `Dot`: Sum of the component products.
- `Min`: Smaller value of each component.
- `Max`: Larger value of each component.

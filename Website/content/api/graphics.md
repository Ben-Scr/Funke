# Funke.Transform2D
> Position, rotation and scale of a 2D entity, in world space and relative to its parent.

Every 2D entity that is drawn or simulated has a `Transform2D`. Units are world units, angles are degrees, counter-clockwise. `Position`, `Rotation` and `Scale` are in world space. The `Local...` members are relative to the parent. [[Transform3D]] differs: its `Position` is relative to the parent.

```csharp Spin and drift to the right
using Funke;

public class Drifter : EntityScript
{
    public float Speed = 2f;
    public float SpinDegrees = 90f;

    public override void OnUpdate()
    {
        var transform = Transform2D;
        if (transform == null) return;

        transform.Position += Vector2.Right * Speed * Time.DeltaTime;
        transform.Rotation += SpinDegrees * Time.DeltaTime;

        if (transform.Position.X > 10f)
            transform.Position = new Vector2(-10f, transform.Position.Y);
    }
}
```

## Members
- `Entity`: The entity this transform belongs to, or null if it cannot be resolved.
- `Up`: Unit vector of the local +Y axis in world space, following the rotation.
- `Down`: The negated `Up` vector.
- `Left`: The negated `Right` vector.
- `Right`: Unit vector of the local +X axis in world space, following the rotation.

# Funke.Transform3D
>+ Position, rotation and scale of a 3D entity, relative to its parent.

Rotation is stored as Euler angles in degrees. A camera, light or model looks along its local -Z axis, which is `Forward`.

`Position` is local. Use `WorldPosition` to read the world position, and `WorldRotation` for the composed rotation. There is no setter for `WorldPosition`. For an entity without a parent, local and world are the same.

```csharp Turn towards a target and walk forward
using Funke;

public class Seeker : EntityScript
{
    public Entity? Target;
    public float Speed = 3f;

    public override void OnUpdate()
    {
        var own = Transform3D;
        var other = Target?.Transform3D;
        if (own == null || other == null) return;

        Vector3 to = other.WorldPosition - own.WorldPosition;
        to.Y = 0f;
        if (to.Length() < 0.5f) return;

        float yaw = Mathf.Atan2(-to.X, -to.Z) * Mathf.Rad2Deg;
        own.Rotation = new Vector3(0f, yaw, 0f);
        own.Position += own.Forward * Speed * Time.DeltaTime;
    }
}
```

## Members
- `Right`: World-space direction of the local +X axis.
- `Up`: World-space direction of the local +Y axis.

# Funke.SpriteRenderer
> Draws a textured quad for a 2D entity.

The sprite follows the entity's [[Transform2D]]. With `PixelsPerUnit` at 0, the quad is as large as the transform scale. Above 0 it keeps the native size of the texture or slice. Draw order is `SortingLayer` first, then `SortingOrder`. There is no automatic sorting by Y.

`Color` multiplies the texture. It accepts a [[Color]] directly. For a flat shape without an image, use a built-in texture such as `Texture.Circle`.

```csharp Flash red when hit
using Funke;

public class HitFlash : EntityScript
{
    public float FlashSeconds = 0.1f;

    private SpriteRenderer? m_Sprite;
    private float m_Timer;

    public override void OnStart() => m_Sprite = GetComponent<SpriteRenderer>();

    public void Hit()
    {
        m_Timer = FlashSeconds;
        if (m_Sprite != null) m_Sprite.Color = Color.Red;
    }

    public override void OnUpdate()
    {
        if (m_Sprite == null) return;
        if (Input.GetKeyDown(KeyCode.Space)) Hit();

        if (m_Timer <= 0f) return;
        m_Timer -= Time.DeltaTime;
        if (m_Timer <= 0f) m_Sprite.Color = Color.White;
    }
}
```

## Members
- `Color`: Tint multiplied into the texture, RGBA from 0 to 1. Alpha makes the sprite transparent.
- `Texture`: The image to draw.
- `SortingOrder`: Order within a sorting layer; higher draws on top. Default 0.
- `SortingLayer`: Layer from 0 to 255, compared before `SortingOrder`. Default 0.
- `FilterMode`: Sampling filter; `Default` uses the texture's import setting. Another value applies to the shared texture.

# Funke.TextRenderer
> Draws a string in the 2D world.

A `TextRenderer` on an entity with a [[Transform2D]] is world text for labels, signs and damage numbers. 100 pixels of `FontSize` are one world unit at scale 1. World text draws over all sprites; `SortingLayer` and `SortingOrder` only order texts among themselves. Under a `RectTransform2D` the same component is UI text.

With `RichText` on, the string may contain `<b>`, `<i>`, `<color=#RRGGBB>` and `<size=48>`. Write a literal `<` as `&lt;`.

```csharp A damage number that floats up and fades
using Funke;

public class DamageNumber : EntityScript
{
    public float Lifetime = 1f;
    private float m_Age;
    private TextRenderer? m_Text;

    public override void OnStart()
    {
        m_Text = GetComponent<TextRenderer>();
        if (m_Text == null) return;
        m_Text.FontSize = 48f;
        m_Text.Alignment = TextAlignment.Center;
        m_Text.OutlineWidth = 2f;
        m_Text.Text = "-25";
    }

    public override void OnUpdate()
    {
        m_Age += Time.DeltaTime;
        if (Transform2D is { } transform)
            transform.Position += Vector2.Up * Time.DeltaTime;
        if (m_Text != null)
            m_Text.Color = new Vector4(1f, 0.4f, 0.3f, 1f - m_Age / Lifetime);
        if (m_Age >= Lifetime) Entity.Destroy();
    }
}
```

## Members
- `Bold`: Whether the whole text is drawn bold.
- `Italic`: Whether the whole text is drawn italic.
- `RichText`: Whether inline tags such as `<color>` are interpreted. Off by default.
- `Text`: The string to draw. Null is stored as an empty string.
- `Font`: The font asset; new components use the engine's default font. Null when the reference is missing.
- `FontSize`: Size in pixels, 32 by default. 100 pixels are one world unit at scale 1.
- `Color`: Text color as RGBA from 0 to 1.
- `LetterSpacing`: Extra space between letters in font pixels; negative values tighten.
- `LineSpacing`: Extra space between lines in font pixels, added to the font's line height.
- `Alignment`: Horizontal alignment around the entity's position, or within the rectangle for UI text.
- `VerticalAlignment`: Vertical placement of the text block; `Middle` by default.
- `WrapMode`: How UI text wraps at the rectangle width. World text never wraps.
- `SortingOrder`: Order among texts in the same layer; higher draws on top.
- `SortingLayer`: Sorting layer from 0 to 255, compared before `SortingOrder`.
- `OutlineColor`: Color of the outline drawn when `OutlineWidth` is above 0. Black by default.
- `ShadowColor`: Color of the drop shadow. Half transparent black by default.

# Funke.TextAlignment
> Horizontal alignment of text.

## Members
- `Left`: Text starts at the anchor.
- `Center`: Text is centred on the anchor.
- `Right`: Text ends at the anchor.

# Funke.TextVerticalAlignment
> Vertical placement of a text block.

## Members
- `Top`: Aligns the top of the block.
- `Middle`: Centres the block.
- `Bottom`: Aligns the bottom of the block.

# Funke.TextWrapMode
> Where UI text breaks into new lines.

## Members
- `None`: Only explicit line breaks.
- `Word`: Breaks at the last space that fits.
- `Character`: Breaks at the first letter that no longer fits.

# Funke.Font
> A font asset that a [[TextRenderer]] can use.

Fonts come from the project's assets. Load one by its path relative to `Assets/` with `AssetManager.Load<Font>`, or set it on the component in the Inspector. A script field of type `Font` is not shown in the Inspector.

```csharp Swap the font of a label
using Funke;

public class TitleStyle : EntityScript
{
    public string FontPath = "Fonts/Title.ttf";

    public override void OnStart()
    {
        var label = GetComponent<TextRenderer>();
        Font? font = AssetManager.Load<Font>(FontPath);
        if (label == null || font == null) return;

        label.Font = font;
        label.FontSize = 64f;
        Log.Info("Using font " + font.Name);
    }
}
```

## Members
- `UUID`: Asset id of the font file.
- `IsValid`: Whether the id resolves to a font that can be loaded.
- `Name`: Display name of the asset, or a placeholder text when there is none.
- `Path`: Path of the font asset; empty without an id.
- `FromAssetUUID`: Returns the font for an asset id, or null when it cannot be loaded.

# Funke.Camera2D
> The camera that views a 2D scene.

Put it on an entity with a [[Transform2D]]; position and rotation come from there. The first enabled `Camera2D` is `Camera2D.Main`. `OrthographicSize` is half the visible height in world units, and the width follows the screen's aspect ratio. `Zoom` multiplies that half height: 2 shows twice as much, 0.5 zooms in.

Screen positions are pixels with the origin at the top-left, the same as `Input.MousePosition`. For a follow camera, keep the camera as its own root entity and move it from a script.

```csharp Follow a target and report clicks in world space
using Funke;

public class FollowCamera2D : EntityScript
{
    public Entity? Target;
    public float Smoothing = 8f;

    private Camera2D? m_Camera;

    public override void OnStart()
    {
        m_Camera = GetComponent<Camera2D>();
        if (m_Camera != null) m_Camera.OrthographicSize = 6f;
    }

    public override void OnUpdate()
    {
        var own = Transform2D;
        var target = Target?.Transform2D;
        if (own == null || target == null || m_Camera == null) return;

        float blend = 1f - Mathf.Exp(-Smoothing * Time.DeltaTime);
        own.Position += (target.Position - own.Position) * blend;

        if (Input.GetMouseButtonDown(MouseButton.Left)
            && m_Camera.TryScreenToWorldPoint(Input.MousePosition, out Vector2 world))
            Log.Info($"Clicked at {world.X}, {world.Y}");
    }
}
```

## Members
- `Output`: Where the camera draws: screen rectangle or texture, draw order and clearing. See [[CameraOutput]].
- `PixelRect`: The rectangle the camera covers, in pixels.
- `OrthographicSize`: Half the visible height in world units, 5 by default. Values of 0 or less become 0.001.
- `Zoom`: Factor on the visible area, 1 by default. Larger values zoom out.
- `Main`: The first enabled 2D camera, or null.
- `ClearColor`: Background color as RGBA. Dark grey by default.
- `ViewportHeight`: Height in pixels of the screen area the camera draws to.
- `ViewportSize`: `ViewportWidth` and `ViewportHeight` as one vector.
- `Frustum`: World-space axis-aligned box of what the camera currently sees.
- `FrustumSize`: Width and height of `Frustum` in world units.
- `ScreenToWorld`: Converts a screen pixel position to a world position.

# Funke.Camera3D
> The camera that views a 3D scene.

Put it on an entity with a [[Transform3D]]; it looks along the local -Z axis. The first enabled `Camera3D` is `Camera3D.Main` and also carries the audio listener. Besides the lens settings, it owns the sky, the distance fog, the volumetric fog and the image-based lighting of the view.

Screen positions are pixels with the origin at the top-left. Set `NearClip` as large and `FarClip` as small as the game allows; a very large ratio between them makes distant surfaces flicker.

```csharp Pick an object under the mouse
using Funke;
using Funke.Physics;

public class Picker : EntityScript
{
    public override void OnUpdate()
    {
        var camera = Camera3D.Main;
        if (camera == null || !Input.GetMouseButtonDown(MouseButton.Left)) return;

        Ray ray = camera.ScreenPointToRay(Input.MousePosition);
        if (Physics3D.Raycast(ray, out var hit))
            Log.Info($"Hit at {hit.Point.X}, {hit.Point.Y}, {hit.Point.Z}");
    }
}
```

```csharp Evening sky with fog
using Funke;

public class EveningMood : EntityScript
{
    public override void OnStart()
    {
        var camera = GetComponent<Camera3D>();
        if (camera == null) return;

        camera.FieldOfView = 55f;
        camera.FarClip = 400f;
        camera.Background = CameraBackground.Skybox;
        camera.SkyTopColor = new Color(0.12f, 0.16f, 0.35f, 1f);
        camera.SkyHorizonColor = new Color(0.9f, 0.5f, 0.3f, 1f);
        camera.FogEnabled = true;
        camera.FogColor = camera.SkyHorizonColor;
        camera.FogStart = 40f;
        camera.FogEnd = 250f;
    }
}
```

## Members
- `Output`: Where the camera draws: screen rectangle or texture, draw order and clearing. See [[CameraOutput]].
- `PixelRect`: The rectangle the camera covers, in pixels.
- `Main`: The first enabled 3D camera, or null.
- `Projection`: Perspective (default) or orthographic.
- `OrthographicSize`: Half the visible height in world units, for orthographic projection only. Default 5.
- `NearClip`: Distance of the near plane in world units, 0.1 by default.
- `FarClip`: Distance of the far plane in world units, 1000 by default.
- `Background`: Whether the sky or `ClearColor` fills the background.
- `SkyTopColor`: Color of the gradient sky at the zenith.
- `SkyHorizonColor`: Color of the gradient sky at the horizon.
- `SkyGroundColor`: Color of the gradient sky below the horizon.

# Funke.CameraProjection
> How a 3D camera projects the scene.

## Members
- `Perspective`: Distant objects appear smaller.
- `Orthographic`: Size does not change with distance; set by `OrthographicSize`.

# Funke.CameraBackground
> What a 3D camera draws behind the scene.

## Members
- `Skybox`: The gradient sky, or the camera's skybox material.
- `SolidColor`: One color, `ClearColor`.

# Funke.CameraFollowRig
> Moves a 3D camera after a target without a script.

Put it on the [[Camera3D]] entity and set `Target`. It runs in Play mode after all scripts, so it never lags behind the target. It snaps on the first frame and when the target changes. It overwrites the camera's position each frame, and its rotation when `LookAtTarget` is on, so screen shake written to that transform is lost. It does not avoid walls.

In the default mode the camera sits at `Offset` from the target in world axes; the offset does not turn with the target. With `Orbit` on, `Yaw`, `Pitch` and `Distance` place it instead.

```csharp Orbit the player with the mouse
using Funke;

public class OrbitControls : EntityScript
{
    public Entity? Player;
    public float Sensitivity = 0.2f;

    private CameraFollowRig? m_Rig;
    private Vector2 m_LastMouse;

    public override void OnStart()
    {
        m_Rig = GetComponent<CameraFollowRig>();
        if (m_Rig == null) return;
        m_Rig.Target = Player;
        m_Rig.Orbit = true;
        m_Rig.Distance = 8f;
        m_Rig.Damping = 12f;
        m_Rig.LookAtTarget = true;
        m_LastMouse = Input.MousePosition;
    }

    public override void OnUpdate()
    {
        Vector2 mouse = Input.MousePosition;
        if (m_Rig != null && Input.GetMouseButton(MouseButton.Right))
        {
            m_Rig.Yaw -= (mouse.X - m_LastMouse.X) * Sensitivity;
            m_Rig.Pitch = Mathf.Clamp(m_Rig.Pitch - (mouse.Y - m_LastMouse.Y) * Sensitivity, -80f, 10f);
        }
        m_LastMouse = mouse;
    }
}
```

## Members
- `Target`: The entity to follow, or null. Throws `ArgumentException` for a prefab asset or an entity of another scene.
- `Offset`: World-space offset from the target, (0, 2, 5) by default. Ignored while `Orbit` is on.
- `Damping`: How fast the camera catches up, per second. Default 8; 0 snaps.
- `Orbit`: Whether `Yaw`, `Pitch` and `Distance` replace `Offset`. Off by default.
- `Yaw`: Orbit angle about the up axis in degrees. 0 places the camera on the target's +Z side.
- `Distance`: Orbit radius in world units, above 0. Default 5.
- `LookAtTarget`: Whether the camera is turned towards the target's pivot. On by default.
- `Reset`: Makes the camera snap on the next update; call it after teleporting the target.

# Funke.CameraOutput
>+ Describes where a camera draws.

Assign it to `Output` of a [[Camera2D]] or [[Camera3D]]. The rectangle is in fractions of the screen from 0 to 1, measured from the top-left. It is a value, so build a new one and assign it.

With the default `Automatic` target only the main camera draws. As soon as one enabled camera asks for `Screen` or `Texture`, only cameras with an explicit output draw, at most eight, and uncovered screen stays black.

```csharp Split the screen between two cameras
using Funke;

public class SplitScreen : EntityScript
{
    public Entity? LeftCamera;
    public Entity? RightCamera;

    public override void OnStart()
    {
        var left = LeftCamera?.GetComponent<Camera3D>();
        var right = RightCamera?.GetComponent<Camera3D>();
        if (left == null || right == null) return;

        left.Output = new CameraOutput(CameraTarget.Screen, X: 0f, Width: 0.5f);
        right.Output = new CameraOutput(CameraTarget.Screen, X: 0.5f, Width: 0.5f, Order: 1);
    }
}
```

## Members
- `Target`: Screen, texture, or `Automatic` for the normal main-camera behaviour.
- `X`: Left edge as a fraction of the screen width.
- `Y`: Top edge as a fraction of the screen height.
- `Width`: Width as a fraction of the screen width, 1 by default.
- `Height`: Height as a fraction of the screen height, 1 by default.
- `Order`: Draw order; lower values draw first.
- `Clear`: Whether the view starts with its own background or shows earlier views through.

# Funke.CameraPixelRect
>+ A rectangle in pixels, as returned by `PixelRect` of a camera.

The origin is the top-left corner. Use it to test whether the mouse is over a split-screen view.

## Members
- `Origin`: Top-left corner in pixels.
- `Size`: Width and height in pixels.
- `Contains`: Whether a point lies inside. The left and top edges count, the right and bottom edges do not.

# Funke.CameraTarget
> Where a camera's picture goes.

## Members
- `Automatic`: Only the main camera draws, over the whole screen.
- `Screen`: Draws into its rectangle on the screen.
- `Texture`: Draws offscreen instead of the screen.

# Funke.CameraClear
> What a camera view starts with.

## Members
- `Background`: The camera's clear color or sky.
- `Transparent`: Nothing; earlier views show through, for example a HUD camera over a 3D view.

# Funke.CameraTexture
>+ The picture of a camera as a texture, for minimaps, mirrors and security screens.

Use it for a minimap, a mirror, a preview of an item or a security screen. Get one from [[Camera2D.RenderToTexture]] or [[Camera3D.RenderToTexture]]. Use a second camera for this, because a camera that renders into a texture no longer draws the screen.

Every frame rendered this way costs a full view of the scene. Choose [[CameraTextureUpdate]] `OnDemand` for pictures that change rarely.

```csharp Minimap on a sprite
using Funke;

public class Minimap : EntityScript
{
    public Entity? MapCamera;
    private CameraTexture? m_Picture;

    public override void OnStart()
    {
        var camera = MapCamera?.GetComponent<Camera3D>();
        var sprite = GetComponent<SpriteRenderer>();
        if (camera == null || sprite == null) return;

        m_Picture = camera.RenderToTexture(256, 256, CameraTextureUpdate.OnDemand);
        if (m_Picture.Texture is { } texture) sprite.Texture = texture;
        m_Picture.Render();
    }

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.M)) m_Picture?.Render();
    }

    public override void OnDestroy() => m_Picture?.Dispose();
}
```

## Members
- `Texture`: The picture as a [[Texture]], or null once released.
- `IsValid`: Whether the texture still exists.
- `Width`: Current width in pixels; 0 once released.
- `Height`: Current height in pixels; 0 once released.
- `Update`: Whether it renders every frame or only when `Render` is called.

# Funke.CameraTextureUpdate
> When a camera texture is redrawn.

## Members
- `EveryFrame`: Redrawn each frame.
- `OnDemand`: Redrawn once after each call to [[CameraTexture.Render]].

# Funke.MeshRenderer
> Draws a static 3D model or primitive at an entity's [[Transform3D]].

It draws `CustomMesh` when one is set, otherwise the built-in primitive in `Mesh`. Without a material it shows `Color` with default lighting. A [[Material]] is shared by all renderers that use it, so tint single objects with `Color`, or use `InstanceValues` for custom shader properties. Imported glTF models keep their materials, one per slot.

```csharp Build a row of colored crates from a template
using Funke;

public class CrateRow : EntityScript
{
    public Entity? Template;
    public int Count = 5;

    public override void OnStart()
    {
        if (Template == null) return;

        for (int i = 0; i < Count; i++)
        {
            Entity crate = Entity.Instantiate(Template, new Vector3(i * 1.5f, 0f, 0f));
            var renderer = crate.GetComponent<MeshRenderer>();
            if (renderer == null) continue;

            renderer.Mesh = PrimitiveMesh.Cube;
            renderer.Color = new Color(1f, i / (float)Count, 0.2f, 1f);
            renderer.CastShadows = i % 2 == 0;
        }
    }
}
```

## Members
- `CastShadows`: Whether the mesh casts shadows from shadow-casting lights. On by default.
- `GetMaterialSlotName`: Returns the name of an imported material slot. Throws `ArgumentOutOfRangeException` for a slot that does not exist.

# Funke.PrimitiveMesh
> The built-in shapes of a [[MeshRenderer]], each one unit in size.

## Members
- `Cube`: A box with 1 unit edges.
- `Sphere`: A ball with a diameter of 1.
- `Plane`: A flat square in the XZ plane facing up.
- `Cylinder`: A cylinder 1 unit in size.

# Funke.SkinnedMeshRenderer
>+ Draws rigged or node-animated glTF models.

`Play` switches clips with a crossfade. For state machines and blend trees add an [[Animator]] and a controller; the renderer's own playback then pauses. Put the model on a child of the entity that holds the movement script and physics, so art can be swapped without touching them.

Root motion (see [[RootMotionMode]]) lets the animation drive the movement instead of code.

```csharp Idle, run and hold a sword
using Funke;

public class HeroModel : EntityScript
{
    public Entity? Sword;
    private SkinnedMeshRenderer? m_Model;

    public override void OnStart()
    {
        m_Model = GetComponent<SkinnedMeshRenderer>();
        if (m_Model == null) return;
        foreach (string clip in m_Model.ClipNames)
            Log.Info($"{clip}: {m_Model.GetClipLength(clip)} s");
    }

    public override void OnUpdate()
    {
        if (m_Model == null) return;

        bool moving = Input.GetAxis().Length() > 0.1f;
        m_Model.Play(moving ? "Run" : "Idle", crossFade: 0.15f);

        if (Sword?.Transform3D != null
            && m_Model.TryGetBone("Hand.R", out Vector3 hand, out _, out _))
            Sword.Transform3D.Position = hand;   // the sword has no parent
    }
}
```

## Members
- `Loop`: Whether the clip starts over at its end. On by default.
- `PlayOnAwake`: Whether the clip starts by itself when the scene starts. On by default.
- `CastShadows`: Whether the model casts shadows. On by default.
- `GetMaterialSlotName`: Returns the name of an imported material slot. Throws `ArgumentOutOfRangeException` for a slot that does not exist.
- `Resume`: Continues after `Pause`.

# Funke.MeshRenderer2D
>+ Draws a flat shape that a script builds: ribbons, blobs, destructible outlines, gradients.

The 2D counterpart of a mesh renderer for shapes a script builds: ribbons, blobs, destructible outlines or gradient backgrounds. Every visible mesh is transformed and uploaded each frame and is one draw call. Scenes save the texture, color and sorting, never the mesh.

```csharp Draw a pulsing triangle
using Funke;

public class PulsingTriangle : EntityScript
{
    private Mesh2D? m_Mesh;

    public override void OnStart()
    {
        var renderer = GetComponent<MeshRenderer2D>();
        if (renderer == null) return;

        m_Mesh = Mesh2D.Create();
        renderer.Mesh = m_Mesh;
        renderer.Color = new Color(1f, 0.8f, 0.2f, 1f);
        renderer.SortingOrder = 5;
    }

    public override void OnUpdate()
    {
        float size = 1f + 0.25f * Mathf.Sin(Time.ElapsedTime * 3f);
        m_Mesh?.SetData(
            new Vector2[] { new(-size, -size), new(size, -size), new(0f, size) },
            new[] { 0, 1, 2 });
    }

    public override void OnDestroy() => m_Mesh?.Destroy();
}
```

## Members
- `SortingOrder`: Order within a sorting layer; higher draws on top. Clamped to -32768..32767.
- `SortingLayer`: Sorting layer, clamped to 0..255 and compared before `SortingOrder`.

# Funke.TerrainRenderer2D
>+ Draws hills and roads along a line of points.

Use it for hills in driving games, roads and cliffs that are not made of tiles. It only draws; build a `PolygonCollider2D` from the same points for collision. Each segment between two points is one quad sheared vertically, and segments that go right to left are skipped. Only segments in view are drawn.

```csharp Generate rolling hills
using Funke;

public class Hills : EntityScript
{
    public int PointCount = 40;
    public float Spacing = 1f;

    public override void OnStart()
    {
        var ground = GetComponent<TerrainRenderer2D>();
        if (ground == null) return;

        var points = new Vector2[PointCount];
        for (int i = 0; i < PointCount; i++)
            points[i] = new Vector2(i * Spacing, Mathf.Sin(i * 0.35f) * 1.5f);

        ground.SetPoints(points);
        ground.FillColor = new Color(0.45f, 0.3f, 0.2f, 1f);
        ground.FillDepth = 8f;
        ground.FillMapping = TerrainFillMapping.World;
        ground.EdgeColor = new Color(0.3f, 0.7f, 0.3f, 1f);
        ground.EdgeThickness = 0.4f;
    }
}
```

## Members
- `FillTexture`: Texture below the surface; give it wrap mode Repeat so it tiles.
- `EdgeTexture`: Strip drawn along the surface, such as grass or a curb; also needs wrap mode Repeat.
- `FillColor`: Tint of the fill.
- `FillMapping`: Whether the fill texture stays level or follows the surface.
- `EdgeColor`: Tint of the edge strip.
- `EdgeThickness`: Height of the edge strip in world units, 0.5 by default.
- `SortingLayer`: Sorting layer, shared by fill and edge.
- `SortingOrder`: Order of the fill within the layer, 0 by default.
- `EdgeSortingOrder`: Order of the edge within the layer, 1 by default so it lies over the fill.
- `PointCount`: Number of surface points.
- `GetPoints`: Returns a copy of the surface points.

# Funke.Mesh
>+ The triangles of a 3D model, from a file or built in code.

Meshes are shared: every renderer and mesh collider that refers to one uses the same geometry. A mesh from a file is read only; make a runtime copy with `Mesh.CreateCopy`, or start empty with `Mesh.Create`, to change geometry from code. Triangles wind counter-clockwise seen from the front, and back faces are culled.

```csharp A waving grid built from code
using Funke;

public class WaveSheet : EntityScript
{
    private const int Size = 20;
    private Mesh? m_Mesh;
    private readonly Vector3[] m_Points = new Vector3[(Size + 1) * (Size + 1)];
    private readonly int[] m_Indices = new int[Size * Size * 6];

    public override void OnStart()
    {
        int t = 0;
        for (int z = 0; z < Size; z++)
        for (int x = 0; x < Size; x++)
        {
            int a = z * (Size + 1) + x, b = a + Size + 1;
            foreach (int i in new[] { a, b, a + 1, a + 1, b, b + 1 }) m_Indices[t++] = i;
        }
        m_Mesh = Mesh.Create();
        var renderer = GetComponent<MeshRenderer>();
        if (renderer != null) renderer.CustomMesh = m_Mesh;
    }

    public override void OnUpdate()
    {
        for (int i = 0; i < m_Points.Length; i++)
        {
            float x = i % (Size + 1), z = i / (Size + 1);
            float y = Mathf.Sin(x * 0.5f + Time.ElapsedTime * 2f) * 0.5f;
            m_Points[i] = new Vector3(x * 0.5f, y, z * 0.5f);
        }
        m_Mesh?.SetData(m_Points, m_Indices);
    }

    public override void OnDestroy() => m_Mesh?.Destroy();
}
```

## Members
- `UUID`: Asset id of the mesh; runtime meshes have their own.
- `VertexCount`: Number of vertices.
- `TriangleCount`: Number of triangles.
- `BoundsMax`: Largest corner of the object-space bounding box.
- `FromAssetUUID`: Returns a handle for an asset id, or null for 0. It does not check that the file exists; see `IsValid`.
- `GetNormals`: Returns a new array with one normal per vertex.
- `GetUVs`: Returns a new array with one texture coordinate per vertex.

# Funke.Mesh2D
>+ Triangles built in code for a [[MeshRenderer2D]].

Create one, fill it with [[Mesh2D.SetData]] and assign it to [[MeshRenderer2D.Mesh]]. Positions are in the entity's frame. Both triangle windings are drawn. See [[MeshRenderer2D]] for a moving example.

```csharp A colored disc from a triangle fan
using System;
using Funke;

public class Disc : EntityScript
{
    public float Radius = 2f;
    private const int Segments = 32;

    public override void OnStart()
    {
        var points = new Vector2[Segments + 1];
        var colors = new Color[Segments + 1];
        var indices = new int[Segments * 3];
        colors[0] = Color.White;

        for (int i = 0; i < Segments; i++)
        {
            float angle = i * MathF.Tau / Segments;
            points[i + 1] = new Vector2(MathF.Cos(angle), MathF.Sin(angle)) * Radius;
            colors[i + 1] = new Color(0.2f, 0.6f, 1f, 1f);
            indices[i * 3] = 0;
            indices[i * 3 + 1] = i + 1;
            indices[i * 3 + 2] = (i + 1) % Segments + 1;
        }

        Mesh2D mesh = Mesh2D.Create();
        mesh.SetData(points, indices, colors);
        var renderer = GetComponent<MeshRenderer2D>();
        if (renderer != null) renderer.Mesh = mesh;
    }
}
```

## Members
- `VertexCount`: Number of vertices.
- `TriangleCount`: Number of triangles.
- `BoundsMax`: Largest corner of the bounding box in the entity's frame.
- `GetColors`: Returns a new array with one color per vertex.
- `GetUVs`: Returns a new array with one texture coordinate per vertex.

# Funke.Material
>+ The look of a surface: colors, textures and the values of its shader.

Get a material from a renderer, such as `MeshRenderer.Material`, or from a `Material` field. The surface properties below apply to the standard shader. Custom shader properties are set by name. A value of the wrong type or an unknown texture or buffer name logs a warning.

Changes are shared and are not saved to the file, but in the editor they remain after Play mode stops. Give independent objects their own `.material`, restore values in `OnDestroy`, or use [[MaterialInstanceValues]].

```csharp Pulse a glowing material
using Funke;

public class Glow : EntityScript
{
    public Material? Lamp;
    private float m_Original;

    public override void OnStart()
    {
        if (Lamp == null) return;
        m_Original = Lamp.EmissiveIntensity;
        Lamp.EmissiveColor = new Color(1f, 0.7f, 0.3f, 1f);
    }

    public override void OnUpdate()
    {
        if (Lamp != null)
            Lamp.EmissiveIntensity = 2f + Mathf.Sin(Time.ElapsedTime * 4f);
    }

    public override void OnDestroy()
    {
        if (Lamp != null) Lamp.EmissiveIntensity = m_Original;
    }
}
```

## Members
- `UUID`: Asset id of the `.material` file.
- `BaseColor`: Surface color as RGBA; alpha matters for transparent and cutout surfaces.
- `EmissiveTexture`: Texture for self-lit areas; null for none.
- `NormalScale`: Strength of the normal map, 1 by default.
- `OcclusionStrength`: Strength of the occlusion texture, 1 by default.
- `AlphaCutoff`: Alpha below which a `Cutout` surface is discarded, 0.5 by default.
- `DoubleSided`: Whether back faces are drawn too.
- `EmissiveColor`: Color the surface gives off itself. It does not light other objects.
- `EmissiveIntensity`: Multiplier on `EmissiveColor`, 1 by default.
- `Tiling`: How often the textures repeat across the UVs, (1, 1) by default.
- `Offset`: Shift of the texture coordinates.
- `Surface`: Opaque, transparent or cutout.
- `FromAssetUUID`: Returns a handle for an asset id, or null for 0.
- `SetFloat`: Sets a `float` shader property by name.
- `SetVector`: Sets a `vec2`, `vec3` or `vec4` shader property; the size must match the declaration.
- `SetColor`: Sets a `color` shader property.
- `GetVector`: Returns the value the shader sees; unused components and unknown names are 0.
- `GetColor`: Returns a color property; unknown names give all zeros.
- `GetTexture`: Returns the texture of a property, or null.

# Funke.MaterialInstanceValues
>+ Gives one renderer its own values for shader properties declared as `// @property instance`, for example the fill of a health bar or a hit flash.

Read it from `InstanceValues` on a [[MeshRenderer]] or [[SkinnedMeshRenderer]]. The instance properties of a shader share 4 floats in total.

```csharp Flash one enemy without touching the material
using Funke;

public class HurtFlash : EntityScript
{
    private float m_Flash;

    private MeshRenderer? m_Renderer;

    public override void OnStart() => m_Renderer = GetComponent<MeshRenderer>();

    public void Hit() => m_Flash = 1f;

    public override void OnUpdate()
    {
        if (m_Renderer == null) return;
        if (Input.GetKeyDown(KeyCode.Space)) Hit();

        m_Flash = Mathf.Max(0f, m_Flash - Time.DeltaTime * 4f);
        m_Renderer.InstanceValues.SetFloat("flash", m_Flash);
    }
}
```

## Members
- `SetFloat`: Sets this renderer's value of a `float` property. Non-finite values throw.
- `SetVector`: Sets this renderer's value of a `vec2`, `vec3` or `vec4` property.
- `SetColor`: Sets this renderer's value of a `color` property.
- `TryGetColor`: Reads this renderer's own color; false when it uses the material's value.

# Funke.MaterialSurface
> How a material's surface treats alpha.

## Members
- `Opaque`: Alpha is ignored.

# Funke.MaterialTransparency
> How transparent surfaces are combined with each other.

# Funke.TransparentShadowMode
> What shadow a transparent surface casts.

## Members
- `None`: No shadow.

# Funke.Texture
> A 2D image: an imported asset or pixels built from code.

A texture is either an imported image asset or a runtime texture made with [[Texture.Create]]. Assign it to renderers, materials and UI. Only runtime textures have pixels you can read and write; changes reach the GPU when you call [[Texture.Apply]]. Pixel (0, 0) is the top-left.

Call `Dispose` when a runtime texture is no longer needed. The static properties such as `Texture.Square` return built-in shapes for placeholders.

```csharp Paint a checkerboard at runtime
using Funke;

public class Checkerboard : EntityScript
{
    private Texture? m_Texture;

    public override void OnStart()
    {
        m_Texture = Texture.Create(8, 8, TextureFilter.Point);
        var sprite = GetComponent<SpriteRenderer>();
        if (m_Texture == null || sprite == null) return;

        for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
            m_Texture.SetPixel(new Vector2Int(x, y),
                (x + y) % 2 == 0 ? Color.White : Color.Black);

        m_Texture.Apply();
        sprite.Texture = m_Texture;
    }

    public override void OnDestroy() => m_Texture?.Dispose();
}
```

## Members
- `UUID`: Asset id of the texture; 0 after `Dispose` of a runtime texture.
- `IsValid`: Whether the texture can be used.
- `Name`: Asset name, `<runtime>` for a runtime texture, or a placeholder when missing.
- `Path`: Asset path; empty for runtime textures.
- `Width`: Width in pixels.
- `Height`: Height in pixels.
- `Square`: Built-in white square.
- `Pixel`: Built-in single-pixel texture.
- `Circle`: Built-in filled circle.
- `Capsule`: Built-in capsule shape.
- `IsometricDiamond`: Built-in diamond for isometric tiles.
- `HexagonFlatTop`: Built-in hexagon with a flat top.
- `HexagonPointedTop`: Built-in hexagon with a corner on top.
- `NineSliced`: Built-in texture with a nine-slice border.
- `Invisible`: Built-in fully transparent texture.
- `Create`: Makes a runtime texture, blank or from RGBA8 bytes. Returns null for a size below 1 or too few bytes.
- `FromAssetUUID`: Returns the texture for an asset id, or null when it cannot be loaded.
- `GetDefault`: Returns one of the built-in textures.

# Funke.TextureFilter
> How a texture is sampled when it is scaled.

## Members
- `Point`: Nearest pixel; keeps pixel art sharp.
- `Bilinear`: Smooth blend of neighbouring pixels.
- `Trilinear`: Bilinear, also blended between mip levels.
- `Anisotropic`: Stays sharp on surfaces seen at a flat angle.
- `Default`: Use the texture's own import setting.

# Funke.DefaultTexture
> Names of the built-in textures, for [[Texture.GetDefault]].

# Funke.RuntimeTextureLifetime
> When a runtime texture is freed automatically.

## Members
- `Automatic`: Follows the script scope that created it.
- `ScriptGeneration`: Lives until the scripts are reloaded.
- `Manual`: Lives until you call `Dispose`.

# Funke.DirectionalLight
>+ Sunlight: parallel rays that reach the whole scene from one direction.

Put one on an entity with a [[Transform3D]] and rotate the entity to aim it; its position does not matter. Only the main light, the first enabled one, casts shadows and supplies the ambient color. It also places the sun disc in the sky. Shadow range and resolution are set in [[RenderSettings]].

```csharp A sun that moves through the day
using Funke;

public class DayCycle : EntityScript
{
    public float DaySeconds = 120f;
    private DirectionalLight? m_Sun;
    private float m_Time;

    public override void OnStart()
    {
        m_Sun = GetComponent<DirectionalLight>();
        if (m_Sun == null) return;
        m_Sun.CastShadows = true;
        m_Sun.Ambient = new Color(0.2f, 0.22f, 0.3f, 1f);
    }

    public override void OnUpdate()
    {
        if (m_Sun == null || Transform3D == null) return;
        m_Time = (m_Time + Time.DeltaTime / DaySeconds) % 1f;

        float pitch = -m_Time * 180f;                    // sunrise to sunset
        Transform3D.Rotation = new Vector3(pitch, 30f, 0f);
        float height = Mathf.Sin(m_Time * 3.14159f);
        m_Sun.Intensity = height;
        m_Sun.Color = new Color(1f, 0.6f + 0.36f * height, 0.4f + 0.5f * height, 1f);
    }
}
```

## Members
- `Color`: Light color; new lights are a warm white.
- `Intensity`: Brightness multiplier, 1 by default.
- `Ambient`: Flat light added everywhere so unlit sides are not black. Only the main light's value counts.

# Funke.PointLight
>+ A light that shines in all directions from its entity, for lamps, torches and glowing pickups.

Put it on its own child entity. At most `MaxLights` lights are used per frame; the farthest are dropped first. Shadows are off by default and limited.

```csharp A flickering torch
using Funke;

public class Torch : EntityScript
{
    public float BaseIntensity = 4f;
    private PointLight? m_Light;

    public override void OnStart()
    {
        m_Light = GetComponent<PointLight>();
        if (m_Light == null) return;
        m_Light.Color = new Color(1f, 0.6f, 0.25f, 1f);
        m_Light.Range = 8f;
    }

    public override void OnUpdate()
    {
        if (m_Light == null) return;
        float flicker = 0.5f + 0.25f * (Mathf.Sin(Time.ElapsedTime * 17f) + Mathf.Sin(Time.ElapsedTime * 29f));
        m_Light.Intensity = BaseIntensity * (0.7f + 0.6f * flicker);
    }
}
```

## Members
- `Color`: Light color.
- `Intensity`: Brightness, 4 by default.

# Funke.SpotLight
>+ A cone of light along the entity's forward axis, for flashlights, stage lights and street lamps.

Rotate the entity to aim it. Full brightness is inside `InnerAngle`; it fades to zero at `OuterAngle`, both measured from the axis.

```csharp Toggle a flashlight with F
using Funke;

public class Flashlight : EntityScript
{
    private SpotLight? m_Light;
    private bool m_On = true;

    public override void OnStart()
    {
        m_Light = GetComponent<SpotLight>();
        if (m_Light == null) return;
        m_Light.Range = 20f;
        m_Light.InnerAngle = 14f;
        m_Light.OuterAngle = 24f;
        m_Light.CastShadows = true;
    }

    public override void OnUpdate()
    {
        if (m_Light == null || !Input.GetKeyDown(KeyCode.F)) return;
        m_On = !m_On;
        m_Light.Intensity = m_On ? 6f : 0f;
    }
}
```

## Members
- `Color`: Light color.
- `Intensity`: Brightness, 6 by default.

# Funke.ReflectionProbe
>+ Captures the surroundings of a room so that glossy surfaces reflect them instead of the sky.

Place one in each room or area whose glossy surfaces should reflect their real surroundings instead of the sky. Call `Capture` after something visible changes.

```csharp Recapture after opening a door
using Funke;

public class RoomReflections : EntityScript
{
    private ReflectionProbe? m_Probe;

    public override void OnStart()
    {
        m_Probe = GetComponent<ReflectionProbe>();
        if (m_Probe == null) return;
        m_Probe.BoxSize = new Vector3(10f, 4f, 8f);
        m_Probe.BoxProjection = true;
    }

    public void OnDoorOpened() => m_Probe?.Capture();
}
```

# Funke.LightProbeVolume
>+ A box of light probes that gives surfaces inside it sky light and bounced light.

Use it indoors or under overhangs, where surfaces should receive bounced light and only as much sky light as really reaches them. Scale the box to cover the room. Coarser spacing is cheaper.

```csharp Relight a room when its lamp is switched
using Funke;

public class RoomBounce : EntityScript
{
    public Entity? Lamp;
    private LightProbeVolume? m_Volume;
    private bool m_On = true;

    public override void OnStart()
    {
        m_Volume = GetComponent<LightProbeVolume>();
        if (m_Volume == null) return;
        m_Volume.BoxSize = new Vector3(12f, 4f, 12f);
        m_Volume.ProbeSpacing = 1.5f;
    }

    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.L)) return;
        m_On = !m_On;
        var light = Lamp?.GetComponent<PointLight>();
        if (light != null) light.Intensity = m_On ? 4f : 0f;
        m_Volume?.Capture();
    }
}
```

# Funke.PlanarReflection
>+ A sharp mirror image for flat water, mirrors and polished floors.

Use it for flat water, mirrors and polished floors. Put it on an entity at the surface height with its up axis pointing out of the mirror, and give the surface a shader with `// @reflection`.

```csharp Cheaper water reflections on request
using Funke;

public class WaterMirror : EntityScript
{
    public bool HighQuality = true;

    public override void OnStart()
    {
        var mirror = GetComponent<PlanarReflection>();
        if (mirror == null) return;
        mirror.ResolutionScale = HighQuality ? 1f : 0.35f;
        mirror.IncludeParticles = HighQuality;
        mirror.ClipOffset = 0.3f;
    }
}
```

# Funke.Renderer3D
>+ Settings of the 3D renderer that a script can change.

Static controls of the 3D renderer. Use `Prewarm` on a loading or title screen so that the first appearance of a model does not stutter.

```csharp Warm up an enemy template before the match
using Funke;

public class LoadingScreen : EntityScript
{
    public Entity? EnemyTemplate;

    public override void OnStart()
    {
        int queued = Renderer3D.Prewarm(EnemyTemplate);
        Log.Info($"Preparing {queued} renderers");
    }
}
```

# Funke.Animator
>+ Plays keyframe animations on an entity and its children, chosen by a state machine or by a script.

Keyframe animation from `.anim` clips and `.animctrl` controllers, both made in the editor. Scripts set parameters; the controller decides which state plays. A clip can animate component properties and script fields of the entity and its children. A property that a clip animates cannot also be driven by a script, because the Animator runs after the scripts and wins.

An animation event calls a public method with zero or one parameter (`string`, `int`, `float` or `bool`) on the scripts of the entity. An unknown state or parameter name logs a warning and does nothing.

```csharp Drive a character controller
using Funke;

public class HeroAnimation : EntityScript
{
    private Animator? m_Animator;

    public override void OnStart() => m_Animator = GetComponent<Animator>();

    public override void OnUpdate()
    {
        if (m_Animator == null) return;

        m_Animator.SetFloat("Speed", Input.GetAxis().Length());
        if (Input.GetKeyDown(KeyCode.Space)) m_Animator.SetTrigger("Jump");

        bool attacking = m_Animator.CurrentStateName == "Attack";
        if (!attacking && Input.GetKeyDown(KeyCode.F))
            m_Animator.CrossFade("Attack", 0.1f);
    }

    // Animation event "OnFootstep" with an argument.
    public void OnFootstep(string foot) => Log.Info(foot);
}
```

## Members
- `Controller`: The state machine to play, or null to play `Clip`.
- `CurrentStateName`: Name of the current state of the base layer.
- `IsInTransition`: Whether a crossfade is running.
- `SetFloat`: Sets a Float parameter of the controller.
- `GetFloat`: Returns a Float parameter.
- `SetInteger`: Sets an Int parameter.
- `GetInteger`: Returns an Int parameter.
- `SetBool`: Sets a Bool parameter.
- `GetBool`: Returns a Bool parameter.
- `ResetTrigger`: Clears a trigger that has not been used yet.
- `HasParameter`: Whether the controller has a parameter with this name.

# Funke.AnimationClip
>+ A keyframe animation stored in an `.anim` file.

A keyframe clip asset. Declare it as a script field to choose it in the Inspector, or build a handle from an asset id.

```csharp Switch the clip of a door
using Funke;

public class Door : EntityScript
{
    public AnimationClip? Open;

    public void OpenDoor()
    {
        var animator = GetComponent<Animator>();
        if (animator != null) animator.Clip = Open;
    }
}
```

## Members
- `UUID`: Asset id of the clip.
- `FromAssetUUID`: Returns a handle for an asset id, or null for 0.

# Funke.AnimatorController
>+ A state machine asset with states, parameters and transitions.

Assign it to [[Animator.Controller]].

## Members
- `UUID`: Asset id of the controller.
- `FromAssetUUID`: Returns a handle for an asset id, or null for 0.

# Funke.AnimatorUpdateMode
> When an [[Animator]] advances its time.

## Members
- `Normal`: Follows the game time scale.

# Funke.AnimationCullingMode
> What an animation does while its renderer is not visible to the game camera.

## Members
- `AlwaysAnimate`: Animates and poses as if visible.

# Funke.AnimationDistanceRate
> Whether distant animations update less often to save time.

## Members
- `Off`: Updates every frame at any distance.

# Funke.RootMotionMode
> What happens to the movement of the root bone in a clip.

# Funke.RootMotionAxes
> Which parts of the root bone's movement are extracted. Combine values with `|`.

## Members
- `None`: Nothing is extracted.

# Funke.ParticleSystem2D
> Emits flat particles around a 2D entity.

Fire, sparks, dust or pickups in 2D. Give it its own entity, usually a child. All particles of a system have the same speed, lifetime and size; only the spawn point varies. Without a texture they are hard white squares. Blending is alpha only. The component's sorting layer and order place the particles among sprites. Shape and other settings not listed here are edited in the Inspector.

```csharp A coin that bursts when collected
using Funke;

public class CoinBurst : EntityScript
{
    private ParticleSystem2D? m_Particles;

    public override void OnStart()
    {
        m_Particles = GetComponent<ParticleSystem2D>();
        if (m_Particles == null) return;
        m_Particles.PlayOnAwake = false;
        m_Particles.EmitOverTime = 0;
        m_Particles.LifeTime = 0.5f;
        m_Particles.Speed = 4f;
        m_Particles.Scale = new Vector2(0.15f, 0.15f);
        m_Particles.Color = Color.Yellow;
        if (Texture.Circle is { } dot) m_Particles.Texture = dot;
    }

    public void Collect() => m_Particles?.Emit(30);
}
```

## Members
- `PlayOnAwake`: Whether it starts emitting when the scene starts. On by default.
- `IsPlaying`: Whether it is emitting.
- `Texture`: Image of each particle. Without one the particles are white squares.
- `Color`: Tint of the particles as RGBA.
- `LifeTime`: Seconds each particle lives, 1 by default.
- `Speed`: Start speed in world units per second, 5 by default.
- `Scale`: Particle size in world units, (0.1, 0.1) by default.
- `EmitOverTime`: Particles per second, 10 by default, at most 65535.
- `Play`: Starts emitting and simulating.
- `Pause`: Freezes emission and simulation.
- `Stop`: Stops emitting; living particles finish.
- `Emit`: Spawns particles now, also while stopped. A count of 0 or less does nothing.

# Funke.ParticleSystem3D
>+ Smoke, fire, sparks, rain and snow in a 3D scene.

Camera-facing particles for smoke, fire, sparks, rain and snow. Put it on its own entity with a [[Transform3D]]. They are drawn after all meshes without writing depth. Without a texture they are soft round dots. It needs the 3D module. Settings such as per-particle variation, box size, bursts and curves over lifetime are edited in the Inspector only.

`Simulation` set to `Gpu` allows many more particles. Collisions and sub-emitters always run on the CPU.

```csharp An explosion on demand
using Funke;

public class Explosion : EntityScript
{
    private ParticleSystem3D? m_Sparks;

    public override void OnStart()
    {
        m_Sparks = GetComponent<ParticleSystem3D>();
        if (m_Sparks == null) return;
        m_Sparks.PlayOnAwake = false;
        m_Sparks.EmitOverTime = 0f;
        m_Sparks.Shape = ParticleShape3D.Sphere;
        m_Sparks.Speed = 6f;
        m_Sparks.LifeTime = 0.8f;
        m_Sparks.Size = 0.15f;
        m_Sparks.UseGravity = true;
        m_Sparks.Drag = 1f;
        m_Sparks.BlendMode = ParticleBlendMode3D.Additive;
        m_Sparks.Color = new Color(1f, 0.75f, 0.3f, 1f);
    }

    public void Explode()
    {
        m_Sparks?.Clear();
        m_Sparks?.Emit(80);
    }
}
```

## Members
- `IsEmitting`: Whether new particles are being emitted.
- `IsPlaying`: Same as `IsEmitting`.
- `ParticleCount`: Number of live particles; an estimate on the GPU.
- `LifeTime`: Seconds each particle lives, 2 by default.
- `Speed`: Start speed in world units per second, 2 by default.
- `Color`: Start color of the particles.
- `UseGravity`: Whether `Gravity` accelerates the particles. Off by default.
- `Gravity`: Acceleration in world units per second squared, (0, -9.81, 0) by default.
- `MaxParticles`: Upper limit of live particles, 1000 by default. The particle quality setting lowers it.
- `PlayOnAwake`: Whether it starts emitting when the scene starts. On by default.
- `BlendMode`: Normal alpha blending or additive glow.
- `SimulationSpace`: Whether particles stay behind in the world or move with the emitter. World by default.
- `Shape`: Spawn shape; cone by default.
- `Radius`: Radius of the sphere or hemisphere, or of the cone's base.
- `RenderMode`: Billboards, streaks or meshes.
- `StretchSeconds`: Streak length of stretched billboards as velocity times these seconds, 0.1 by default.
- `ParticleMesh`: Mesh drawn per particle in `Mesh` mode.
- `DieOnCollision`: Whether a particle disappears on its first hit.
- `Play`: Starts emitting and simulating.
- `Restart`: Removes all particles and starts again.

# Funke.ParticleShape3D
> Where particles of a [[ParticleSystem3D]] spawn and which way they fly.

## Members
- `Sphere`: All directions from a ball of `Radius`.
- `Hemisphere`: Upwards from a half ball, along local +Y.
- `Cone`: From a base disc, spreading by `ConeAngle` around local +Y.
- `Box`: From a box, moving along local +Y.

# Funke.ParticleSpace3D
> Which space particles move in.

## Members
- `Local`: Particles follow the emitter.
- `World`: Particles stay where they were spawned.

# Funke.ParticleRenderMode3D
> How each particle is drawn.

## Members
- `Billboard`: A square facing the camera.
- `StretchedBillboard`: A streak along the flight direction, for sparks and rain.
- `Mesh`: The mesh in `ParticleMesh`.

# Funke.ParticleSimulation3D
> Where particles are computed.

## Members
- `Cpu`: On the processor.
- `Gpu`: On the graphics card, where the device supports it.

# Funke.ParticleCollision3D
> What particles collide with.

## Members
- `Off`: No collision.
- `Plane`: One infinite plane set by `PlanePoint` and `PlaneNormal`.
- `Physics`: 3D colliders, using a ray per particle. Needs the `Funke.Physics3D` module.

# Funke.ParticleBlendMode3D
> How particles mix with what is behind them.

## Members
- `Alpha`: Normal transparency; for smoke and dust.
- `Additive`: Adds light; for fire, sparks and glow.

# Funke.PostProcessing2D
>+ Screen effects for a 2D or 3D camera: bloom, color grading, vignette, grain, blur and more.

Add this component to a camera entity, 2D or 3D. It takes effect when the camera's `PostProcessingEnabled` and the graphics setting `PostProcessingEnabled` are both on. Each effect property returns a copy of a struct: store it in a variable, change it, and assign it back. `post.Bloom.Intensity = 2f;` does not compile.

Every effect is off until its `Enabled` is true. They run in this order: bloom, color grading, blur, lens distortion, chromatic aberration, vignette, grain, pixelation, then custom effects. In 2D, sprite colors stay at or below 1, so a bloom threshold around 0.6 works better than the default 0.9.

```csharp Red vignette and desaturation when hurt
using Funke;

public class DamageFeedback : EntityScript
{
    private PostProcessing2D? m_Post;
    private float m_Hurt;

    public override void OnStart() => m_Post = GetComponent<PostProcessing2D>();

    public void Hurt() => m_Hurt = 1f;

    public override void OnUpdate()
    {
        if (m_Post == null) return;
        if (Input.GetKeyDown(KeyCode.H)) Hurt();
        m_Hurt = Mathf.Max(0f, m_Hurt - Time.DeltaTime);

        var vignette = m_Post.Vignette;
        vignette.Enabled = m_Hurt > 0f;
        vignette.Color = new Color(0.6f, 0f, 0f, 1f);
        vignette.Intensity = 0.5f * m_Hurt;
        m_Post.Vignette = vignette;

        var grading = m_Post.ColorGrading;
        grading.Enabled = m_Hurt > 0f;
        grading.Saturation = 1f - 0.6f * m_Hurt;
        m_Post.ColorGrading = grading;
    }
}
```

```csharp Soft glow set up once
using Funke;

public class NeonGlow : EntityScript
{
    public override void OnStart()
    {
        var post = GetComponent<PostProcessing2D>();
        if (post == null) return;

        var bloom = PostProcessing2D.BloomSettings.Default;
        bloom.Enabled = true;
        bloom.Threshold = 0.65f;
        bloom.Intensity = 1.2f;
        bloom.Scatter = 0.5f;
        post.Bloom = bloom;
    }
}
```

## Members
- `MaxCustomEffects`: Largest number of custom effects, 16. A longer array throws.
- `ColorGrading`: Exposure, contrast, saturation and color balance.
- `Vignette`: Darkened or tinted screen edges.
- `ChromaticAberration`: Color fringes towards the edges.
- `Grain`: Film noise.
- `Bloom`: Glow around bright pixels.
- `LensDistortion`: Barrel or pincushion warp.
- `Pixelated`: Large screen pixels, optionally with fewer colors.
- `GaussianBlur`: Blur of the whole view.

# Funke.PostProcessing2D.BloomSettings
> Glow around bright pixels.

Settings of the bloom effect. This is a value: assign it back to [[PostProcessing2D.Bloom]] after changing it. `Default` has threshold 0.9 and intensity 5, which is strong; 1 to 2 is a calmer start.

## Members
- `Enabled`: Whether the effect runs.
- `Tint`: Color multiplied into the glow.
- `Default`: The standard values, with `Enabled` false.

# Funke.PostProcessing2D.ChromaticAberrationSettings
> Color fringes towards the screen edges.

Color fringe settings. Assign the value back to [[PostProcessing2D.ChromaticAberration]].

## Members
- `Enabled`: Whether the effect runs.
- `Default`: Intensity 0.25, with `Enabled` false.

# Funke.PostProcessing2D.ColorGradingSettings
> Exposure, contrast, saturation and color balance of the image.

Color adjustment settings. Assign the value back to [[PostProcessing2D.ColorGrading]]. Start from the current value or `Default`: a `new` struct has contrast and saturation 0.

## Members
- `Enabled`: Whether the effect runs.
- `ColorFilter`: Color multiplied over the image; white changes nothing.
- `Default`: Neutral values, with `Enabled` false.

# Funke.PostProcessing2D.GaussianBlurSettings
> A blur of the whole view.

Blur settings, for example behind a pause menu. Assign the value back to [[PostProcessing2D.GaussianBlur]].

## Members
- `Enabled`: Whether the effect runs.
- `Default`: Radius 0 and 50 taps, with `Enabled` false. Raise `Radius` to see a blur.

# Funke.PostProcessing2D.GrainSettings
> Animated film noise.

Film grain settings. Assign the value back to [[PostProcessing2D.Grain]].

## Members
- `Enabled`: Whether the effect runs.
- `Colored`: Whether the noise has color instead of being grey.
- `Default`: Intensity 0.2 and size 1, with `Enabled` false.

# Funke.PostProcessing2D.LensDistortionSettings
> Barrel or pincushion warp of the image.

Lens warp settings. Assign the value back to [[PostProcessing2D.LensDistortion]].

## Members
- `Enabled`: Whether the effect runs.
- `Default`: No distortion, scale 1, centred, with `Enabled` false.

# Funke.PostProcessing2D.PixelatedSettings
> Draws the view in large blocks, optionally with fewer colors.

Pixelation settings. Assign the value back to [[PostProcessing2D.Pixelated]].

## Members
- `Enabled`: Whether the effect runs.
- `QuantizeColor`: Whether colors are reduced to `PaletteSteps` levels per channel.
- `Default`: Blocks of 8 pixels and no color reduction, with `Enabled` false.

# Funke.PostProcessing2D.VignetteSettings
> Darkened or tinted screen edges.

Screen-edge settings. Assign the value back to [[PostProcessing2D.Vignette]].

## Members
- `Enabled`: Whether the effect runs.
- `Color`: Color of the edges, black by default.
- `Default`: Black, intensity 0.45, smoothness 0.3, round and centred, with `Enabled` false.

# Funke.PostProcessing2D.CustomEffect
> One custom effect pass: a material whose shader targets PostProcess.

Order in [[PostProcessing2D.CustomEffects]] is the order the passes run.

```csharp Switch a custom effect off at run time
using Funke;

public class ToggleEffect : EntityScript
{
    private PostProcessing2D? m_Post;

    public override void OnStart() => m_Post = GetComponent<PostProcessing2D>();

    public override void OnUpdate()
    {
        if (m_Post == null || !Input.GetKeyDown(KeyCode.T)) return;

        PostProcessing2D.CustomEffect[] effects = m_Post.CustomEffects;
        if (effects.Length == 0) return;
        effects[0] = effects[0] with { Enabled = !effects[0].Enabled };
        m_Post.CustomEffects = effects;
    }
}
```

## Members
- `MaterialId`: Asset id of the material, such as `Material.UUID`.
- `Enabled`: Whether the pass runs.

# Funke.RenderSettings
> Reads and changes the graphics quality settings of the running game.

Use it for the graphics page of an options menu. Settings apply to the whole game, take effect from the next frame and are clamped to their valid range. The project's defaults come from Project Settings; phones start with lighter values. Change several values at once with `Get` and `Apply`.

The setters are for the engine's main thread. A property setter ignores the result; use the `Set...` method or `Apply` to see a [[GraphicsApplyStatus]].

```csharp Low and high presets
using Funke;

public class QualityMenu : EntityScript
{
    public void ApplyLow()
    {
        GraphicsSettings settings = RenderSettings.Get();
        settings.RenderScale = 0.75f;
        settings.ShadowQuality = ShadowQualityLevel.Low;
        settings.ParticleQuality = ParticleQualityLevel.Medium;
        settings.AntiAliasing = AntiAliasingMode.FXAA;

        GraphicsApplyStatus status = RenderSettings.Apply(settings);
        Log.Info($"Graphics: {status}");
    }

    public void ApplyHigh() => RenderSettings.ResetToDefaults();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.F1)) ApplyLow();
        if (Input.GetKeyDown(KeyCode.F2)) ApplyHigh();
    }
}
```

## Members
- `ShadowQuality`: Shadow map size of the 3D renderer: Off, 1024, 2048 (default) or 4096.
- `ShadowDistance`: Range of directional shadows in world units, 1 to 1000, default 40.
- `MaxLights`: 3D lights per frame, 1 to 64, default 16.
- `Exposure`: Brightness of the 3D image before tone mapping, 0.01 to 16, default 1.
- `ToneMapping`: How bright 3D colors are compressed to the screen range. ACES by default.
- `RenderScale`: Resolution of the 2D scene as a fraction, 0.25 to 1. Screen UI stays sharp.
- `UpscaleFilter`: How a reduced render scale is stretched to the screen.
- `PostProcessingEnabled`: Whether camera post-processing effects run at all.
- `PostProcessingQuality`: Sample count of blur and bloom.
- `ParticleQuality`: Share of particles that are drawn; `Off` shows none.
- `AnisotropicFiltering`: Sample limit for textures filtered Trilinear or Anisotropic, 16x by default.
- `AntiAliasing`: Edge smoothing of the scene image.
- `AntiAliasingQuality`: Search length and sensitivity of FXAA.
- `AnimationHalfRateDistance`: Camera distance from which project-rate animations update every 2nd frame, default 20.
- `AnimationQuarterRateDistance`: Camera distance from which project-rate animations update every 4th frame, default 40.
- `Get`: Returns a copy of the requested settings.
- `Apply`: Requests all settings at once; values are clamped. Returns whether they were accepted.
- `ResetToDefaults`: Goes back to the project's defaults for this platform.
- `GetRenderScale`: Returns the render scale.
- `SetRenderScale`: Sets the render scale.
- `GetUpscaleFilter`: Returns the upscale filter.
- `SetUpscaleFilter`: Sets the upscale filter.
- `IsPostProcessingEnabled`: Returns whether post-processing is on.
- `SetPostProcessingEnabled`: Turns post-processing on or off.
- `GetPostProcessingQuality`: Returns the post-processing quality.
- `SetPostProcessingQuality`: Sets the post-processing quality.
- `GetParticleQuality`: Returns the particle quality.
- `SetParticleQuality`: Sets the particle quality.
- `GetTextureQuality`: Returns the texture quality.
- `SetTextureQuality`: Sets the texture quality.
- `GetAnisotropicFiltering`: Returns the anisotropic filtering level.
- `SetAnisotropicFiltering`: Sets the anisotropic filtering level.
- `GetAntiAliasing`: Returns the anti-aliasing mode.
- `SetAntiAliasing`: Sets the anti-aliasing mode.
- `GetAntiAliasingQuality`: Returns the anti-aliasing quality.
- `SetAntiAliasingQuality`: Sets the anti-aliasing quality.

# Funke.GraphicsSettings
> All graphics settings as one value, for [[RenderSettings.Get]] and [[RenderSettings.Apply]].

Read the current settings, change fields and apply the copy. `new GraphicsSettings()` holds the engine defaults, not the project's. The `Min...` and `Max...` constants give the valid ranges, for example to set up sliders.

```csharp Clamp a slider value to the valid range
using Funke;

public class ShadowSlider : EntityScript
{
    public void SetShadowRange(float slider01)
    {
        GraphicsSettings settings = RenderSettings.Get();
        settings.ShadowDistance = Mathf.Lerp(
            GraphicsSettings.MinShadowDistance, 200f, slider01);
        settings.ShadowCascades = settings.ShadowDistance > 100f ? 3 : 1;
        RenderSettings.Apply(settings);
    }
}
```

## Members
- `MinRenderScale`: Smallest render scale.
- `MaxRenderScale`: Largest render scale.
- `MinShadowDistance`: Smallest shadow distance in world units.
- `MaxShadowDistance`: Largest shadow distance in world units.
- `MinShadowCascades`: Fewest shadow cascades.
- `MaxShadowCascades`: Most shadow cascades.
- `MinMaxLights`: Smallest light limit.
- `MaxMaxLights`: Largest light limit.
- `MinExposure`: Smallest exposure.
- `MaxExposure`: Largest exposure.
- `MinAmbientOcclusionRadius`: Smallest occlusion radius in world units.
- `MaxAmbientOcclusionRadius`: Largest occlusion radius in world units.
- `MinAmbientOcclusionIntensity`: Smallest occlusion strength.
- `MaxAmbientOcclusionIntensity`: Largest occlusion strength.
- `MinIndirectDiffuseIntensity`: Smallest bounce light strength.
- `MaxIndirectDiffuseIntensity`: Largest bounce light strength.
- `MinIndirectDiffuseRadius`: Smallest ray length for bounce light.
- `MaxIndirectDiffuseRadius`: Largest ray length for bounce light.
- `RenderScale`: Resolution of the 2D scene as a fraction.
- `UpscaleFilter`: Filter used to stretch a reduced render scale.
- `PostProcessingEnabled`: Whether post-processing runs.
- `PostProcessingQuality`: Sample count of blur and bloom.
- `ParticleQuality`: Share of particles drawn.
- `ShadowQuality`: Shadow map size.
- `ToneMapping`: Tone mapping curve of the 3D renderer.
- `TextureQuality`: Texture detail; lower levels skip mip levels.
- `AnisotropicFiltering`: Anisotropy limit.
- `AntiAliasing`: Edge smoothing method.
- `AntiAliasingQuality`: FXAA search quality.

# Funke.GraphicsApplyStatus
> Result of a graphics settings change.

## Members
- `Applied`: Accepted; it takes effect from the next frame.
- `Unchanged`: The settings were already like that.
- `InvalidValue`: Reserved for a rejected value; out-of-range numbers are clamped instead.
- `NotInitialized`: The application is not ready yet.
- `WrongThread`: Called outside the main thread.
- `ShuttingDown`: The application is closing.

# Funke.AntiAliasingMode
> How jagged edges of the scene image are smoothed.

## Members
- `Off`: No smoothing.

# Funke.AntiAliasingQualityLevel
> Quality of anti-aliasing, mainly how far FXAA searches along an edge.

## Members
- `Low`: Fastest.
- `Medium`: Between the two.
- `High`: Best quality, the default.

# Funke.UpscaleFilterMode
> How a reduced render scale is stretched to the screen.

## Members
- `Point`: Hard pixels.
- `Linear`: Smooth, the default.

# Funke.PostProcessingQualityLevel
> Sample count of post-processing blur and bloom.

## Members
- `Low`: Fewest samples.
- `Medium`: More samples.
- `High`: Most samples.

# Funke.ParticleQualityLevel
> Share of particles that are drawn.

## Members
- `Off`: No particles.
- `Low`: Few.
- `Medium`: Reduced.
- `High`: All, within each system's limit.

# Funke.ShadowQualityLevel
> Resolution of 3D shadow maps.

## Members
- `Off`: No shadows.
- `Low`: 1024 pixels.
- `Medium`: 2048 pixels.
- `High`: 4096 pixels.

# Funke.ToneMappingMode
> How bright 3D light is mapped to screen colors.

## Members
- `None`: Values above 1 are clipped.
- `Reinhard`: Soft roll-off.
- `ACES`: Filmic curve, the default.

# Funke.VolumetricFogQualityLevel
> Quality of volumetric fog.

## Members
- `Off`: Hides the fog.
- `Low`: Cheaper.
- `High`: Best, the default.

# Funke.TextureQualityLevel
> How much texture detail is used in the scene.

## Members
- `Full`: All mip levels.
- `Half`: Skips the largest mip level.
- `Quarter`: Skips the two largest mip levels.

# Funke.AnisotropicFilteringLevel
> Sample limit for anisotropic texture filtering.

## Members
- `Off`: Plain trilinear filtering.
- `X2`: Up to 2 samples.
- `X4`: Up to 4 samples.
- `X8`: Up to 8 samples.
- `X16`: Up to 16 samples.

# Funke.Graphics.Gizmo
> Draws debug shapes that last one frame.

A development aid to show ranges, directions and paths, not a way to draw game graphics. Call it every frame, for example from `OnUpdate`. `Color` and `LineWidth` apply to the draws that follow. 3D lines are hidden behind meshes. The namespace is `Funke.Graphics`.

```csharp Show a turret's range and aim
using Funke;
using Funke.Graphics;

public class TurretGizmos : EntityScript
{
    public Entity? Target;
    public float Range = 6f;

    public override void OnUpdate()
    {
        if (Transform2D == null) return;
        Vector2 origin = Transform2D.Position;

        Gizmo.LineWidth = 2f;
        Gizmo.Color = Color.Green;
        Gizmo.DrawWireCircle(origin, Range);

        if (Target?.Transform2D is not { } target) return;
        Gizmo.Color = Color.Red;
        Gizmo.DrawLine(origin, target.Position);
        Gizmo.DrawText(target.Position, "target");
    }
}
```

## Members
- `Color`: Color of the following gizmo draws.
- `LineWidth`: Thickness of the following lines, 1 by default; at least 0.001.
- `DrawLine`: Draws a line between two points, or from a start along a direction for a distance.
- `DrawRay`: Draws a ray for the given distance.
- `DrawAxes`: Draws the three local axes of a rotation as lines of the given length.
- `DrawArrow`: Draws a line with a head at the end. A negative head length throws.

# Funke.Graphics.Renderer2D
> An empty class without members; there is nothing to call.

2D drawing is controlled by the renderer components, such as [[SpriteRenderer]], and by [[RenderSettings]].

# Funke.Graphics.Png
>+ Writes RGBA8 pixel data as PNG, for screenshots of generated images, maps or painted textures.

For a runtime [[Texture]], [[Texture.SaveToPng]] does the same in one call.

```csharp Save a gradient image
using Funke;
using Funke.Graphics;

public class GradientExport : EntityScript
{
    public override void OnStart()
    {
        const int size = 64;
        var pixels = new byte[size * size * 4];
        for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            int i = (y * size + x) * 4;
            pixels[i] = (byte)(x * 4);
            pixels[i + 1] = (byte)(y * 4);
            pixels[i + 2] = 128;
            pixels[i + 3] = 255;
        }

        Png.Save("gradient.png", size, size, pixels);
    }
}
```

# Funke.ComputeShader
>+ Runs a `.wgsl` file with `// @target Compute` on the GPU, for simulations, procedural textures and large particle data.

Set the properties, then `Dispatch`. Workgroup counts are not thread counts: use `DispatchThreads` to cover a size. Each `ComputeShader` object keeps its own values, and each dispatch uses the values at the moment of the call. Results cannot be read back to the CPU.

```csharp Ripples on a water material
using Funke;

public class Ripples : EntityScript
{
    public Material? Water;
    private ComputeShader? m_Waves;
    private RenderTexture? m_Heights;

    public override void OnStart()
    {
        m_Waves = ComputeShader.Load("Shaders/RippleHeights.wgsl");
        m_Heights = new RenderTexture(256, 256, RenderTextureFormat.R32Float);
        m_Waves?.SetTexture("heights", m_Heights);
        Water?.SetTexture("heights", m_Heights);
    }

    public override void OnUpdate()
    {
        m_Waves?.SetFloat("speed", 3f);
        m_Waves?.DispatchThreads(null, 256, 256);
    }

    public override void OnDestroy()
    {
        m_Waves?.Dispose();
        m_Heights?.Dispose();
    }
}
```

## Members
- `FromAssetUUID`: Returns a shader handle for an asset id, or null for 0.
- `SetFloat`: Sets a `float` property.
- `SetInt`: Sets a numeric property from an integer; declare it as `float` in the shader.
- `SetVector`: Sets a `vec2`, `vec3` or `vec4` property.
- `SetColor`: Sets a `color` property.

# Funke.ComputeBuffer
>+ A list of typed elements in GPU memory, read and written by a compute shader and readable by 3D material shaders.

The count and element size are fixed at creation. Sizes must be multiples of 4 bytes.

```csharp Upload start positions for a simulation
using Funke;

public class Swarm : EntityScript
{
    private ComputeBuffer? m_Points;
    private ComputeShader? m_Shader;

    public override void OnStart()
    {
        var data = new Vector4[1024];
        for (int i = 0; i < data.Length; i++)
            data[i] = new Vector4(i % 32, 0f, i / 32, 1f);

        m_Points = new ComputeBuffer(data.Length, 16);
        m_Points.SetData(data);

        m_Shader = ComputeShader.Load("Shaders/Swarm.wgsl");
        m_Shader?.SetBuffer("points", m_Points);
    }

    public override void OnUpdate() => m_Shader?.DispatchThreads(null, 1024);

    public override void OnDestroy()
    {
        m_Shader?.Dispose();
        m_Points?.Destroy();
    }
}
```

## Members
- `Id`: Engine id of the buffer; 0 once destroyed.
- `Count`: Number of elements.
- `Stride`: Size of one element in bytes.
- `SetData`: Uploads elements from an array or span. Throws when they do not fit or the buffer is destroyed.
- `Destroy`: Frees the buffer.

# Funke.RenderTexture
>+ A blank GPU image that a compute shader writes and a 3D material reads.

It cannot be read on the CPU. Assign it with `Material.SetTexture` to a `storageTexture` property of the same format. See [[ComputeShader]] for an example.

```csharp Create a height field
using Funke;

public class HeightField : EntityScript
{
    private RenderTexture? m_Target;

    public override void OnStart()
    {
        m_Target = new RenderTexture(512, 512, RenderTextureFormat.RGBA16Float);
        Log.Info($"{m_Target.Width} x {m_Target.Height} {m_Target.Format}");
    }

    public override void OnDestroy() => m_Target?.Destroy();
}
```

## Members
- `Width`: Width in texels.
- `Height`: Height in texels.
- `Format`: Texel format.

# Funke.RenderTextureFormat
> Pixel format of a [[RenderTexture]].

# Funke.RuntimePoints2D
> Lightweight entities that have only an id and an XY position.

For very large numbers of simple points, such as particles of your own simulation, without the cost of full entities. They belong to the current scene. Call these methods on the main thread; on another thread or without a scene they return 0.

```csharp Move ten thousand points together
using Funke;

public class Stars : EntityScript
{
    private readonly ulong[] m_Ids = new ulong[10000];

    public override void OnStart() => RuntimePoints2D.Create(m_Ids);

    public override void OnUpdate() =>
        RuntimePoints2D.Translate(m_Ids, 0f, -1f * Time.DeltaTime);

    public override void OnDestroy() => RuntimePoints2D.Destroy(m_Ids);
}
```

## Members
- `Create`: Creates one point per array element, writes the ids into it and returns how many.
- `Translate`: Moves the points by the offset and returns how many ids still exist.
- `CountAlive`: Returns how many of the ids still exist.
- `Destroy`: Destroys the points and returns how many were removed.


# Animation

The **Animator** component plays keyframe animations on an entity and its children. A clip can animate any component property the Inspector shows (position, rotation, scale, colors, light intensity, UI rects, sprites ...) and the visible fields of C# scripts. An **Animator Controller** switches between clips with a state machine driven by parameters that scripts set.

For flip-book sprite animation, assign a looping clip directly to the Animator and switch slices with a discrete **Sprite Renderer > Texture** track.

## The pieces

| Asset / component | What it is |
|---|---|
| **Animation Clip** (`.anim`) | Tracks of keyframes over time, plus animation events. |
| **Animator Controller** (`.animctrl`) | States (each plays a clip), parameters and transitions with conditions. |
| **Animator** (component) | Plays a controller, or a single clip when it has no controller. Its entity is the root that track paths start from. |

Create clips and controllers from the Project panel (**Create > Animation > Animation Clip / Animator Controller**), or from the Animation window: select an entity and click **Create Clip...** (or **New Clip...** in the clip selector). A save dialog asks where to put the `.anim`; it opens next to the clip being edited, or in `Assets/`, and only accepts folders inside `Assets/`. The window then adds an Animator if needed and assigns the clip. A second clip on the same Animator creates a controller with one state per clip, saved next to the new clip. **Create Controller...** in the Animator window works the same way for `.animctrl` files.

When you add a clip to an existing controller, the editor first reads the controller from disk. If it cannot read the file, it leaves the controller untouched and stops before writing the clip. If a later write or import fails, the editor reports the error and keeps the previous Animator assignment. Files it already created may remain in the project.

### Animator fields

| Field | Meaning |
|---|---|
| **Controller** | The `.animctrl` to play. Wins over Clip. |
| **Clip** | A `.anim` played on its own (looping per its Loop setting) when there is no controller. |
| **Speed** | Playback speed multiplier. 0 freezes the pose. |
| **Update Mode** | **Normal** follows `Time.TimeScale`; **Unscaled Time** keeps playing while the game is paused; **Fixed** steps in the fixed update, in sync with physics. |
| **Apply In Edit Mode** | Plays the animation in the editor without pressing Play. The scene keeps its authored values: saving never stores an animated value. |
| **Culling Mode** | What happens outside the game camera's view: **Always Animate** (default), **Cull Pose** or **Cull Completely**. See [Culling and distance rate](#culling-and-distance-rate). |
| **Distance Rate** | Fewer updates far from the camera: **Project Setting** (default), **Off** or **Custom** with the component's own **Half Rate From** and **Quarter Rate From**. |

The Animator runs after the scripts each frame, so parameters a script sets in `OnUpdate` take effect in the same frame, and before 3D physics reads kinematic bodies.

## What can be animated

- **Component properties:** every property with a field in the Inspector. Numbers, booleans, vectors and colors use curves, and each vector or color channel is its own track (`Position.x`, `Color.a`). Booleans and integers step from key to key.
- **Assets, text and enums** (a sprite texture, a material, a text) use **discrete keys** that switch the value at each key time.
- **Sprite-sheet slices:** the **Texture** property of a Sprite Renderer or Image holds the texture together with its slice, so a Texture track switches between slices of one sheet. With **Record** on, pick another slice in the Inspector's Texture field (it shows `Sheet > Slice`); each pick becomes a key.
- **Rect Transform 2D:** Anchored Position, Size, Pivot, anchors, Rotation (degrees) and Scale.
- **C# script fields:** the public or `[ShowInEditor]` fields of scripts on the animated entities (`float`, `int`, `bool`, `Vector2/3/4`, `Color`). A track binds once the script has its instance, so scripts on children that are enabled later, prefab instances and scripts recreated by a hot reload are animated too. A script added at runtime is picked up as well.
- **Rotations** use explicit Euler Multi-turn, Shortest Angle or Quaternion interpolation (see below).

Tracks address their entity by a path of child names from the Animator's entity (`"Arm/Hand"`; empty for the Animator's own entity). Renaming, moving or deleting a child breaks the path: the Animator then skips that track and logs one warning, and the Animation window shows the track in the warning color. The editor reports it at the moment of the edit, in the Log panel and in the answer of `funke editor apply`, with the Animator, the clip and the path. Clips are shared assets that other entities may use with the old name, so the editor does not rewrite them: undo the rename, or change the track's path in the clip.

When several siblings share a name, a path through it always means the first one. The Animator, the editor (after the edit that made the path ambiguous) and `funke validate` warn about it; give the siblings different names. `funke validate` also lists paths that lead nowhere. It checks the clips and controllers that scenes and prefabs reference.

## Animation window

**Tools > Animation**, or double-click a `.anim` in the Project panel. It edits the clips of the selected Animator, or of the nearest parent that has one. Choosing a time in the window previews that pose in the Editor View and the Inspector without changing the scene.

**Toolbar:** Record, previous key, preview playback (Space), next key, the current time and frame, the clip selector (with **New Clip...**), **Dopesheet / Curves**, the clip's **Length**, **Samples** (the frame rate of the key grid) and **Loop**.

**Creating keys**

- **Record** (the red dot): while it is on, every change to an entity below the Animator becomes a key at the current time. The change can come from the Inspector or a gizmo drag. A property that is keyed for the first time also gets a key with its old value at time 0. Record changes go into the clip; the scene keeps its values.
- **Add Property...** lists the animatable properties and script fields of the Animator's entities and adds tracks with keys at the start and end.
- Drag the value next to a track to key it at the current time.
- Double-click a track row to add a key there; **K** keys the selected tracks (or all) at the current time.

**Editing keys:** click to select (Ctrl adds), drag to move them (they snap to the sample grid; hold Shift to move freely), drag on empty space for a box selection, **Delete** removes them. Right-click a key for **Smooth**, **Flat**, **Linear** and **Constant** interpolation.

**Curves** shows the curves of the selected tracks, or all of them when no track is selected. Drag keys in time and value. Drag a smooth key's tangent handles to shape it; hold Ctrl to break the two tangents apart. **F** frames everything. The mouse wheel zooms time, Shift+wheel zooms values, and the middle mouse button pans.

**Navigation:** Ctrl+wheel (Cmd+wheel on macOS) zooms the dopesheet, Shift+wheel scrolls in time, a click on the ruler moves the playhead, `,` / `.` step one frame, and Home / End jump to the start / end. Ctrl+Z / Ctrl+Y (Cmd+Z / Cmd+Shift+Z on macOS) undo and redo clip edits while the window has focus. When you finish dragging a key or entering a value, the editor saves your changes to the `.anim` file.

Changing or clearing the selection finishes an open clip or controller edit on the asset where it began. Preview changes, recorded keys, undo and redo stay with that asset.

### Animation events

The row above the tracks holds events. Double-click it (or right-click > **Add Event**) to add one, then drag it in time. Double-click or right-click an event to set its **Function** and **Argument**. During playback the event calls that public method on every script of the Animator's entity:

```csharp
using Funke;

public class Footsteps : EntityScript
{
    public Audio? Step;

    // Event: Function "OnFootstep", Argument "left"
    public void OnFootstep(string foot) => Step?.PlayOneShot();
}
```

The method may take no parameter or one `string`, `int`, `float` or `bool`; the Argument text is converted to it. An event whose method no script has logs one warning. Events fire on every loop, and during a crossfade they fire for both clips.

When a loop crosses the clip boundary, events at the clip length run before events at time zero of the next cycle. An update that ends exactly on that boundary delivers both once. The next update excludes the boundary. This also applies to fractional clip lengths such as 0.1 seconds.

## Animator window

**Tools > Animator**, or double-click a `.animctrl`. It shows the controller of the selected Animator, or the one you opened.

- **States:** right-click the canvas > **Create State**, or drop a `.anim` from the Project panel onto it. Select a state to edit its name, clip, speed and loop mode (**From Clip**, **Loop**, **Once**) on the right. The orange arrow from **Entry** marks the default state; change it with right-click > **Set as Default State**. Double-click a state to edit its clip in the Animation window.
- **Transitions:** right-click a state (or **Any State**) > **Make Transition**, then click the target. Select a transition to edit it:
  - **Has Exit Time / Exit Time:** waits until the source state has played that far, in clip lengths (0.75 = three quarters through; with looping states it fires each time the loop passes that point).
  - **Duration:** crossfade length in seconds. Properties that both clips animate blend; properties only one of them animates blend from or to their current value.
  - **Conditions:** all must hold. Floats and ints compare with Greater / Less (ints also Equals / Not Equal); bools test True / False; triggers fire when set and are reset by the transition that used them.
  - **Can Transition To Self** (Any State only) lets the transition restart the state that is already playing.
  - A transition without conditions fires at its exit time, or immediately when it has none.
- **Any State** transitions are checked before the current state's own, every frame, except while a crossfade is running.
- **Parameters** (left): **+** adds Float, Int, Bool or Trigger; the value next to each is its start value. Renaming a parameter updates the conditions that use it; deleting it removes them.
- In Play mode, select the playing entity: the window marks the active state with its progress, highlights a running transition, and the parameter column shows live values you can change.

Drag nodes to arrange them, drag the empty canvas (or use the middle mouse button) to pan, use the wheel to zoom, and press **F** to frame everything. **Delete** or **Backspace** removes the selection; Ctrl+Z / Ctrl+Y (Cmd+Z / Cmd+Shift+Z on macOS) undo and redo.

### Blend trees

A blend tree state mixes several clips by one parameter instead of playing a single clip: Idle, Walk and Run by `Speed`, a lean by `Turn`, a hit reaction by `Strength`. Right-click the canvas > **Create Blend Tree**, or select a state and switch **Motion** from **Clip** to **Blend Tree**. Blend tree nodes are tinted and have three bars on their right edge.

- **Parameter:** a Float or Int parameter. Add one in the parameter list first.
- **Motions:** each has a **Clip**, a threshold (**at**) and a speed (**x**). **Add Motion** continues the spacing of the last two thresholds.
- Where the parameter lies between two thresholds, those two clips mix linearly: with Idle at 0, Walk at 1 and Run at 3, `Speed = 2` plays Walk and Run half each. Below the lowest threshold the lowest motion plays alone, above the highest the highest. The list order doesn't matter, except at a threshold that two motions share: there the one listed later plays.
- All motions play the same fraction of their clip, so a walk and a run with different lengths keep their steps in sync. One cycle of the tree lasts the weighted mix of the clip lengths, divided by each motion's speed. A motion's speed (default 1) changes its share of that length, e.g. a walk clip reused as a run at x1.5. It must be above 0.
- **Loop: From Clip** follows the first motion's clip.
- Transitions treat the tree like any state: **Exit Time** counts cycles of the tree, and crossfades blend into and out of the current mix.
- **Animation events** fire from the motion with the largest weight only, so a walk/run mix doesn't call `OnFootstep` twice. If that motion changes mid-cycle, an event near the switch can fire twice or not at all.
- Problems are listed with the Animator's other binding problems and logged once: a missing or non-numeric parameter (the tree then reads 0), a tree without motions, a motion without a loadable clip (skipped; its neighbours take over), a speed of 0 or less.
- In Play mode the motions show their live weight as a bar, and the current parameter value appears next to **Add Motion**.

Scripts drive a blend tree through its parameter:

```csharp
// 0 = idle, 1 = walk, 3 = run (the thresholds above)
m_Animator!.SetFloat("Speed", Input.GetAxis().Length() * 3f);
```

Blend trees are one-dimensional. 2D blend trees (direction × speed) and nested trees are not available yet. Their motions can be `.anim` clips or [model clips](#animating-gltf-characters).

### Layers

A layer is a second state machine that plays on top of the base layer, with its own states, transitions and clock. Typical uses: the legs run in the base layer while an **Upper Body** layer waves or aims, or an **Additive** layer adds breathing or a hit flinch to whatever plays below.

- **Layers** (left, below the parameters): **+** adds one. Click a layer to edit its graph, and right-click it to move it up or down or delete it. Layers apply in list order, after the **Base Layer**. Up to 4 layers play; further ones are reported and stay silent.
- With a layer selected and nothing in its graph, the right panel shows its settings:
  - **Weight** (0..1): how strongly the layer applies. At 0 it has no effect, and its animation events don't fire either.
  - **Weight Parameter:** a Float parameter that replaces Weight while playing (clamped to 0..1). Scripts can then fade the layer in and out: `m_Animator.SetFloat("AimWeight", 1f)`.
  - **Blending:** **Override** replaces what the layers below animate, mixed by the weight. **Additive** adds each clip's change from its first frame on top. The first frame is the reference pose, so an additive clip should start in the pose it adds to. Additive layers add numeric values, Euler rotations and skeleton bones. Discrete keys (sprites, enums) are not added, and quaternion properties are overridden instead (with a logged warning).
  - **Mask: Bones** (for [glTF characters](#animating-gltf-characters)): bones of the model this layer may move. Each listed bone includes every bone below it, so `Spine` covers the arms and head. Empty: all bones.
  - **Mask: Entities:** entity paths as in clip tracks (`Arm`, `Arm/Hand`). Each includes its children; an empty path is the Animator's own entity alone. Empty list: all entities.
- All layers share the parameters. The base layer updates first, so a trigger that one of its transitions consumes is already reset when the layers above check it.
- The script calls `Play`, `CrossFade`, `CurrentStateName`, `NormalizedTime` and the like refer to the base layer. Layers change state through their own transitions and parameters.
- In Play mode the layer list shows each layer's current weight, and the graph shows the selected layer's live state.
- Problems are listed with the Animator's other binding problems: a mask path or bone that doesn't exist, a weight parameter that is missing or not a Float, and more than 4 layers.

### Animating glTF characters

An Animator can play the animations of a rigged glTF model (Idle, Walk, Run exported from Blender, for example) instead of `.anim` clips. That way state machines, transitions, crossfades and blend trees work for 3D characters too.

1. Put the model on a **Skinned Mesh Renderer**, either on the Animator's entity or on a child (a typical setup is `Character` with the Animator and a `Model` child with the renderer).
2. Open the controller in the Animator window with that Animator selected. Right-click the canvas > **Add States From Model** creates one state per animation of the model. Alternatively, pick an animation under **Model Clip** of a state or of a blend tree motion.
3. Press Play. While the controller plays model clips, the Animator poses the renderer: transitions crossfade the skeleton, blend trees mix several animations, and **Speed**, **Loop** and **Exit Time** work as for `.anim` clips.

How it works:

- **Which renderer:** the Animator drives the Skinned Mesh Renderer on its own entity, or else the first one among its children. Children with an Animator of their own (and everything below them) are skipped.
- **Model Clip wins over Clip:** a state or motion with a **Model Clip** ignores its **Clip**. The window greys the Clip field out. One controller can mix `.anim` states (e.g. a hit flash on a material color) and model-clip states. In that case the two kinds of state animate independently.
- **Loop: From Clip** follows the Skinned Mesh Renderer's **Loop**, because glTF animations have no loop flag of their own.
- **States without model clips:** an empty state, or one that plays only `.anim` clips, leaves the skeleton in its last pose, like unanimated properties. Crossfades and blend trees mix only the model clips that play; at most 8 at a time, the heaviest ones.
- **The renderer's own settings:** while the Animator drives it, the renderer's own **Clip**, **Speed**, **Play On Awake**, culling and distance rate don't apply, and `SkinnedMeshRenderer.Play`, `Pause` and `Stop` have no visible effect. The Animator's **Culling Mode** and **Distance Rate** apply instead. `TryGetBone` returns the bones of the pose the Animator wrote.
- **Handing back:** if the Animator is removed or disabled, or its controller no longer names model clips, the renderer plays its own clip again (as on Play, with **Play On Awake**). In edit mode the Animator only poses the model while **Apply In Edit Mode** is on.
- **Problems:** a model clip name the model doesn't have is listed together with the names it does have, and so is a controller that names model clips without any Skinned Mesh Renderer to drive. Both are logged once and appear among the Animator's binding problems. `funke validate` can't check these names, because the model is only known in the scene.
- Model clips have no animation events. Their root motion moves the character when the renderer's **Root Motion** is on: see [Root motion](#root-motion).

## Scripting

```csharp
using Funke;

public class Player : EntityScript
{
    private Animator? m_Animator;

    public override void OnStart() => m_Animator = GetComponent<Animator>();

    public override void OnUpdate()
    {
        m_Animator!.SetBool("IsRunning", Input.GetAxis().X != 0f);
        if (Input.GetKeyDown(KeyCode.Space)) m_Animator.SetTrigger("Jump");
    }
}
```

| Member | |
|---|---|
| `SetFloat/GetFloat`, `SetInteger/GetInteger`, `SetBool/GetBool` | Parameters by name. A name that doesn't exist (or has another type) logs one warning. |
| `SetTrigger(name)`, `ResetTrigger(name)` | A trigger stays set until a transition that checks it fires. |
| `HasParameter(name)` | |
| `Play(state, normalizedTime = 0)` | Jumps to a state without blending. |
| `CrossFade(state, duration)` | Blends from the current pose to a state. |
| `CurrentStateName`, `NextStateName` | The playing state, and the target of a running crossfade (empty when none). |
| `NormalizedTime` | Time in the current state in clip lengths (1.5 = halfway through the second loop). |
| `IsInTransition`, `TransitionProgress` | The running crossfade and its 0..1 progress. |
| `Speed`, `Controller`, `Clip` | The component's fields; `Controller` / `Clip` take `AnimatorController` / `AnimationClip` assets. |
| `CullingMode`, `DistanceRate`, `HalfRateDistance`, `QuarterRateDistance` | See [Culling and distance rate](#culling-and-distance-rate) (`AnimationCullingMode`, `AnimationDistanceRate`). |

Script fields of type `AnimationClip` and `AnimatorController` show as asset slots in the Inspector, so a script can swap controllers (e.g. per character skin): `GetComponent<Animator>().Controller = Skins[i];`. `AssetManager.LoadByGUID<AnimationClip>(guid)` and `FindAll<AnimatorController>(...)` work as for other assets.

## Culling and distance rate

Animated characters cost time every frame, also when they are off screen or far away. Two options on the Animator, and the same two on the [Skinned Mesh Renderer](3D.md#skeletal-animation), let them skip that work. Both are off by default, so existing scenes animate exactly as before.

**Culling Mode** decides what happens while the animation is outside the game camera's view:

| Mode | Off screen |
|---|---|
| **Always Animate** (default) | Animates as usual. |
| **Cull Pose** | The clock, transitions and animation events keep running (at most every 4th frame), but no pose is written and no bones are computed. Back in view, the current pose is written at once, as if it had played all along. |
| **Cull Completely** | Pauses. Back in view it continues where it stopped. |

"In view" means that a renderer on the Animator's entity or its children (Mesh Renderer, Skinned Mesh Renderer, Sprite Renderer) is visible to the first Camera 3D of the loaded scenes for 3D entities or the main Camera 2D for 2D entities. With [explicit camera outputs](3D.md#split-screen-and-camera-outputs), visibility in any active view of the matching dimension counts. Distance checks use the nearest camera of that dimension. The test uses the renderers' bounds plus a margin for limbs that swing out between two checks, and it is repeated every few frames. An Animator without such a renderer below it (UI, lights) always counts as visible.

**Distance Rate** updates animations less often the farther they are from the camera:

| Distance from the camera (world units) | Updates |
|---|---|
| below **Half Rate From** | every frame |
| **Half Rate From** (default 20) up to **Quarter Rate From** | every 2nd frame (30 per second at 60 fps) |
| **Quarter Rate From** (default 40) and farther | every 4th frame |

- The time of the skipped frames is added to the next update, so the tempo, transition times and exit times stay the same, and no animation event is lost: an event that falls between two updates fires with the next one.
- The updates are spread over the frames, so far animations don't all update in the same frame.
- **Project Setting** (the default) follows **Project Settings > Graphics > Animation**: the **Distance Rate** switch (off by default) and its two distances (20 and 40 units). **Off** always updates every frame. **Custom** uses the component's own **Half Rate From** and **Quarter Rate From**.
- Animators in **Fixed** update mode ignore the distance rate: fewer, larger steps would change how the bodies they move behave in physics.

Tips:

- Turn the project's **Distance Rate** on for games with many animated characters, or from a quality menu: `RenderSettings.AnimationDistanceRateEnabled = true;`.
- Keep **Always Animate** where an animation matters off screen: a character whose shadow falls into view, a platform a physics body stands on, an Animator that moves the camera.
- In the editor the game camera decides, also while you watch the scene in the Editor View.
- The Profiler's **Animation** rows show the time of the Animators and Skinned Mesh Renderers and how many of them updated their pose in a frame.

Sprite animations played by an Animator (Texture tracks) also use its culling and distance rate.

## Root motion

A walk cycle authored to travel (the hips move forward through the clip) can move the character instead of only the pose. That way the feet don't slide: the character covers exactly the ground the animation covers, also across crossfades and blend trees. Root motion is set on the **Skinned Mesh Renderer** and works for its own clip and for model clips an [Animator plays on it](#animating-gltf-characters).

| Field | |
|---|---|
| **Root Motion** | **Off** (default): the root bone moves in the pose as authored, and a looping walk snaps back at its end. **Apply**: the motion is taken out of the pose and moves the entity in FixedUpdate. **Script**: taken out of the pose and only handed to scripts, which move the entity themselves. **In Place**: taken out of the pose and dropped, so the clip plays on the spot. |
| **Root Bone** | The model node whose motion is extracted. Empty uses the skeleton's top joint (usually the hips or a root bone); **Pick Root Bone** lists the model's nodes. |
| **Horizontal (XZ)** | Extracts movement along the ground (on by default). |
| **Vertical (Y)** | Extracts up/down movement, e.g. a jump or climb authored in the clip. Off by default, so the hips' bob stays in the pose. |
| **Turning (Yaw)** | Extracts turning about the up axis: the entity turns instead of the pose. Off by default, so a hip sway stays in the pose. |

What **Apply** moves, nearest first:

1. A **Character Controller 3D** on the renderer's entity or a parent: the horizontal motion becomes its `MoveVelocity` for that fixed step, so walls and slopes stop or deflect the character like any other move. Its gravity owns the height, so **Vertical (Y)** is ignored. Turning rotates its Transform 3D.
2. A **Rigidbody 3D** on the renderer's entity or a parent: a dynamic body gets the motion as linear velocity (only the extracted axes; gravity keeps the rest) and turning as angular velocity about Y. A kinematic body is moved through its Transform 3D.
3. Otherwise the entity of the Animator that drives the renderer, or else the renderer's own entity, through its Transform 3D.

The motion is in the model's space: an entity rotated by 90 degrees walks sideways, and a scaled model moves by its scaled stride.

How it works:

- **Delivery:** the animation plays in Update; the motion it played is queued on the renderer and handed out in FixedUpdate, before the scripts' `OnFixedUpdate` and the physics step. Each fixed step gets the share of the queue that matches its length, so the speed stays even whatever the frame rate, and every bit of motion is handed out exactly once.
- **Loops:** a looping clip adds whole cycles across its end instead of jumping back to its start, so there is no jump at the loop boundary. Playing backwards (negative **Speed**) walks backwards. A one-shot clip stops moving at its end.
- **Pause and jumps:** a paused clip, **Speed** 0 or Animator **Speed** 0 moves nothing. Jumping the play head (`Play`, `Play(state, normalizedTime)`, setting `Time`) adds no motion; only playback does.
- **Crossfades and blend trees** mix the motion of the clips by the same weights as the pose. States without model clips add no motion.
- **Blocked moves:** when a wall stops a Character Controller 3D, that part of the motion is gone, not owed: the character doesn't shoot forward once the way is free.
- **Teleports:** setting the entity's position from a script is kept; root motion goes on from the new place.
- **No double movement:** the extracted axes are removed from the drawn pose (also for **In Place** and **Script**). With **Apply**, don't also move the entity from a script; use **Script** to combine root motion with your own movement.
- **Layers:** only the base layer's model clips produce root motion; the [layers](#layers) above animate the pose only.

**Culling:** root motion is gameplay, so it does not stop because the camera looks away.

| Setting | With **Apply** or **Script** |
|---|---|
| **Cull Pose** | The clock runs on (an Animator steps every 4th frame off screen), so the motion keeps flowing; only the pose isn't computed. |
| **Cull Completely** | Behaves like **Cull Pose**: pausing would freeze a walking character off screen. With **Off** or **In Place** it still pauses. |
| **Distance Rate** | The motion of the skipped frames is part of the next update and is spread evenly over the fixed steps, so rate-limited characters move as smoothly and as far as full-rate ones. |

From a script, with **Root Motion** set to **Script**:

```csharp
using Funke;

public class Mover : EntityScript
{
    private SkinnedMeshRenderer? m_Model;
    private CharacterController3D? m_Controller;

    public override void OnStart()
    {
        // The model is the first child (Character > Model).
        m_Model = Entity.GetChildren()[0].GetComponent<SkinnedMeshRenderer>();
        m_Controller = GetComponent<CharacterController3D>();
    }

    public override void OnFixedUpdate()
    {
        // This fixed step's share of the root motion, in world space.
        Vector3 move = m_Model!.RootMotionDeltaPosition;
        m_Controller!.MoveVelocity = move / Time.FixedDeltaTime + ExtraPush();
    }

    private Vector3 ExtraPush() => Vector3.Zero;
}
```

| Member | |
|---|---|
| `RootMotion` | `RootMotionMode.Off`, `Apply`, `Script`, `InPlace`. |
| `RootMotionAxes` | `RootMotionAxes.Horizontal`, `Vertical`, `Yaw` (flags). |
| `RootMotionDeltaPosition` | World-space movement handed to the current fixed step (read it in `OnFixedUpdate`); with **Apply** it was already applied. |
| `RootMotionDeltaYaw` | The turn handed to the current fixed step, in degrees about the up axis. |

The **Root Bone** is set in the Inspector (scene key `rootMotionBone`).

## Rotation interpolation

Right-click a rotation track in the Animation window and choose **Rotation Mode**. The choice applies to every channel of that property in the clip, including undo/redo and saving.

| Mode | Key sampling and crossfades | Use |
| --- | --- | --- |
| **Euler Multi-turn** (`eulerMultiTurn`) | Numeric interpolation of each degree channel, including values outside ±360°. | Spinning wheels, full turns, and existing clips. A 0→1080° segment completes three revolutions. |
| **Shortest Angle** (`shortestAngle`) | Each degree channel uses its shortest signed difference modulo 360°. | Independent axes: 350→10° passes through 360°; -179→179° passes through -180°. |
| **Quaternion** (`quaternion`) | Rotation channels form one orientation; normalized, shortest-arc SLERP samples segments and blends poses. | Coupled 3D rotations with mixed axes. Full-turn counts are discarded. |

All rotation channels within one property/clip must select the same mode. During a crossfade, each clip samples its own mode; the **destination clip** chooses how the two sampled orientations blend. If only one clip animates the property, its mode blends against the property's current value. Unanimated Euler channels use their current values. Quaternion interpolation may change all three displayed Euler angles because they represent one orientation.

Quaternion mode requires all channels (Euler xyz, quaternion xyzw, or the single 2D angle) with matching key times and matching Linear or Constant interpolation. **Add Key**, the K shortcut, and a timeline double-click insert all quaternion channels together using the sampled orientation. Bezier keys are rejected with a binding diagnostic; their independent tangents do not define a quaternion curve. Shortest Angle supports Bezier tangents in degrees/second, so deliberately large tangents can still overshoot. Exact 180° ties follow the signed remainder; Shortest Angle values may wrap numerically at a key boundary while retaining the same orientation.

`Transform2D.Rotation`, `RectTransform2D.Rotation` and `Transform3D.Rotation` carry `PropertyMetadata::WithRotation()` (`RotationProperty::EulerDegrees`). Native component authors can use this metadata for Float/Double degrees or a Vec3 of Euler degrees. A Vec4 containing quaternion **x,y,z,w** must use `WithRotation(RotationProperty::Quaternion)`: all four keyed channels are required, normalized and SLERPed, including when old tracks omit a mode. Zero-length or non-finite quaternions fall back to identity. Ordinary Vec4 properties retain numeric interpolation. Non-default rotation modes on properties without rotation metadata are rejected; C# script fields currently have no rotation metadata attribute.

Old `.anim` files omit `rotationMode` and keep **Euler Multi-turn** for Euler properties. Missing or unknown mode values load with that same default; no asset rewrite or format-version change is required. Skeletal animation and imported glTF clips keep their separate quaternion interpolation and crossfade implementation.

## File formats

Each loaded clip and controller tracks its own file version. Reading a file in the inspector or writing it directly leaves the next cache refresh pending. A successful reload replaces the cached value once. A failed parse keeps the last usable value and does not count as a reload. The same failed file is retried at most once per second. A changed file can be retried immediately.

Both are JSON with a GUID in their `.meta`, like other assets, and can be written by hand or by tools. `funke validate` checks them: tracks need a component and a property, controller states must point at `.anim` files, transitions at existing states, and conditions at parameters. It also checks that an Animator's `controllerAsset` / `clipAsset` point at the right kind of file.

```json
{
  "type": "AnimationClip", "version": 1,
  "length": 1.0, "loop": true, "sampleRate": 60,
  "tracks": [
    { "path": "", "component": "Transform3D", "property": "Position.y",
      "keys": [ { "t": 0, "v": 1, "interp": "bezier" }, { "t": 0.5, "v": 1.6, "interp": "bezier", "in": 0, "out": 0 }, { "t": 1, "v": 1 } ] },
    { "path": "Arm", "component": "SpriteRenderer", "property": "Texture",
      "discrete": [ { "t": 0, "v": "7300000000000000001|slice|arm_0" }, { "t": 0.5, "v": "7300000000000000001|slice|arm_1" } ] }
  ],
  "events": [ { "t": 0.5, "function": "OnFootstep", "argument": "left" } ]
}
```

- `component` is the serialized component name (`Transform3D`, `Transform2D`, `RectTransform2D`, `SpriteRenderer`, `MeshRenderer`, `Image`, `PointLight` ...) or a C# script class name: `Pulse`, `Game.Pulse` or `type:Game.Pulse` (the form the editor writes); a bare class name matches the script in any namespace. `property` is the Inspector property name (case-insensitive), with `.x/.y/.z/.w` or `.r/.g/.b/.a` for one channel.
- `interp` is `linear` (default), `step` or `bezier`; `in` / `out` are the bezier tangents (value per second) and default to 0 (flat).
- A numeric rotation track may add `"rotationMode": "shortestAngle"` or `"rotationMode": "quaternion"`. The default `"eulerMultiTurn"` is omitted when saving.
- Discrete values are written as in the Inspector's text form: asset GUIDs as decimal strings, a sprite-sheet slice as `"<texture GUID>|slice|<slice name>"` (a bare GUID shows the whole texture), enum values as numbers, vectors as `"x,y"`. The value field next to a discrete track in the Animation window shows and edits the same text. Sprite Renderer and Image have no separate `SpriteName` property; the slice is part of `Texture`.

```json
{
  "type": "AnimatorController", "version": 1,
  "parameters": [ { "name": "IsRunning", "type": "bool", "default": false }, { "name": "Jump", "type": "trigger" } ],
  "states": [ { "name": "Idle", "clip": "7200000000000000001", "speed": 1, "position": [0, 0] },
              { "name": "Run", "clip": "7200000000000000002", "speed": 1, "loop": "loop", "position": [260, 0] },
              { "name": "Jump", "clip": "7200000000000000003", "speed": 1, "loop": "once", "position": [260, 160] } ],
  "defaultState": "Idle",
  "transitions": [
    { "from": "Idle", "to": "Run", "conditions": [ { "parameter": "IsRunning", "mode": "if" } ], "hasExitTime": false, "duration": 0.2 },
    { "from": "Run", "to": "Idle", "conditions": [ { "parameter": "IsRunning", "mode": "ifNot" } ], "hasExitTime": false, "duration": 0.2 },
    { "fromAny": true, "to": "Jump", "conditions": [ { "parameter": "Jump", "mode": "if" } ], "duration": 0.1 },
    { "from": "Jump", "to": "Idle", "hasExitTime": true, "exitTime": 1, "duration": 0.1 }
  ]
}
```

- Parameter `type`: `float`, `int`, `bool`, `trigger`. Condition `mode`: `greater`, `less`, `equals`, `notEquals` (with `threshold`), `if`, `ifNot`.
- State `loop`: `clip` (default, use the clip's Loop), `loop`, `once`.
- Transitions reference states by name; `"fromAny": true` makes an Any State transition.
- `"modelClip": "Run"` on a state or a blend tree motion plays that animation of the driven Skinned Mesh Renderer's model; its `clip` is then ignored. It is omitted when empty.
- A blend tree state adds `"blendTree": { "type": "1d", "parameter": "Speed", "motions": [ { "clip": "<guid>", "threshold": 0 }, { "clip": "<guid>", "threshold": 1, "speed": 1.5 } ] }`; its `clip` is then ignored. `speed` defaults to 1 and is omitted. A tree switched back to a plain clip keeps its motions with `"enabled": false`. A tree of an unknown `type` loads as a plain state.
- `"layers"` lists the extra layers. Each has a `name`, `weight` (0..1), optional `weightParameter`, `blending` (`override` or `additive`), an optional `"mask": { "bones": [...], "paths": [...] }` and its own `states`, `defaultState`, `transitions` and node positions in the same form as the base layer.
- Controllers with a blend tree, a model clip or layers are written as `"version": 2`. Older engines read them, but play those states as empty states and ignore the layers. Controllers without any of these stay at version 1.

In a scene the component is written as `"Animator": { "controllerAsset": "<guid>", "clipAsset": "<guid>", "speed": 1, "updateMode": 0, "applyInEditMode": false }`. `cullingMode` (0 Always Animate, 1 Cull Pose, 2 Cull Completely), `distanceRate` (0 Project Setting, 1 Off, 2 Custom), `halfRateDistance` and `quarterRateDistance` are only written when they differ from the defaults. Game builds ship the clips and controllers that scenes, controllers and scripts reference.

## Limits

- Up to 4 [layers](#layers) above the base layer; masks are stored in the controller per layer (there is no separate mask asset to share between controllers). Root motion comes from glTF model clips of the base layer only (see [Root motion](#root-motion)). Blend trees are 1D only (see [Blend trees](#blend-trees)). glTF model clips have no events.
- Dynamic C# `IComponent` animation supports writable scalar, vector and color fields; strings, enums and managed-reference fields are not exposed by the byte codec.
- Euler Multi-turn deliberately preserves the numeric rotation path. Choose Shortest Angle or Quaternion explicitly for shortest-arc transitions; quaternion tracks require aligned Linear/Constant keys.

## Binding metadata lifetime

Animation targets retain the component registry generation at resolution. Reading,
writing and type/rotation inspection reject targets from a previous generation
before dereferencing component/property metadata. Retained editor authored values
use the same check. Owners must rebind by entity/component/property identity after
registry changes. The runtime already watches the registry generation.

Dynamic C# `IComponent` registration obtains the managed field schema and publishes
native property descriptors using `Scripting/StructFieldBytes`. Supported fields
are floats/doubles, integer widths, booleans, vectors/integer vectors and colors.
Read-only, unsupported, incorrectly sized and out-of-bounds fields are excluded.
Reads/writes resolve current ECS storage on every access; they never animate a
boxed managed copy. Serialized component identity is `type:<FullName>`; nested
field names are matched exactly before interpreting `.x` as a vector channel.
The editor's existing track picker enumerates these descriptors automatically.

Removing a component/entity makes its retained target unusable. A schema reload
invalidates the registry generation and forces rebinding. Recording also retains
property descriptors: if the generation changes between BeginFrame and EndFrame,
the preview discards that obsolete frame rather than dereferencing/restoring it.
Ordinary EndFrame restores authored ECS bytes. Native regressions exercise track
selection, actual preview poses/restoration, component/entity removal and dynamic
registry unload during recording. A visible editor session was not part of this
headless acceptance; full managed/native reload orchestration is a separate test.

# Coordinate precision and the world origin

`WorldOrigin` keeps large 3D worlds precise: it moves the zero point along with the player. How to use it comes first;
the measurements that led to it follow.

## Moving the world origin

Positions are floats. They get coarser with the distance from zero: 1 mm steps at 10 km, 8 mm at 100 km. `WorldOrigin`
stores where the local zero point lies in the whole world, in doubles. When it moves, all loaded 3D content moves with
it, so nothing changes in the world.

```csharp
using Funke;

public class Traveller : EntityScript
{
    private Vector3 _home;   // a position the script remembers

    public override void OnStart()
    {
        _home = Transform3D.Position;
        WorldOrigin.Shifted += OnShifted;
    }

    public override void OnDestroy() => WorldOrigin.Shifted -= OnShifted;

    // Moves the origin near the player once it is further than 512 units from zero.
    public override void OnUpdate() => WorldOrigin.Follow(Transform3D.Position);

    private void OnShifted(WorldOriginShift shift) => _home = shift.Apply(_home);
}
```

| Member | Meaning |
|---|---|
| `WorldOrigin.Follow(focus, threshold, step)` | Requests a shift when `focus` is further than `threshold` (512) from zero on an axis, in multiples of `step` (256). |
| `WorldOrigin.MoveTo(position)` | Requests one origin. Rounded to whole units, at most two billion per axis. False outside Play mode or for invalid values. |
| `WorldOrigin.ToGlobal(local)`, `ToLocal(global)` | Converts between `Vector3` and `WorldPosition` (three doubles). |
| `WorldOrigin.Current`, `Epoch` | The origin and the number of shifts so far. |
| `WorldOrigin.Shifted` | Raised after everything has moved. |

C++ has the same functions in `Scene/WorldOrigin.hpp` (`Request`, `ToGlobal`, `ToLocal`, `AddListener`).

### Rules

- **Two kinds of coordinates.** `Transform3D`, physics and audio are local. Save, send and compare places in the world as
  `WorldPosition`. A saved `Vector3` is wrong after the next shift.
- **When it happens.** A request waits until the start of the next frame, before the first fixed step. No script, system,
  physics step or draw call sees a half-moved world. The last request of a frame counts.
- **It cannot fail halfway.** An invalid request is refused before anything is touched.
- **Remembered positions are yours.** Shift positions kept in fields, such as targets, paths and spawn points, in
  `WorldOrigin.Shifted`. Directions, velocities and distances stay as they are.
- **Jobs and other results that arrive later.** Note `WorldOrigin.Epoch` when a job starts. If it has changed at the end,
  drop the result or convert it. Results in `WorldPosition` or whole chunk indices need nothing.
- **Shaders.** World positions in WGSL are local too. A pattern drawn from the world position jumps unless its period
  divides the step; use object coordinates or a step that fits.

### What moves along

| Part | On a shift |
|---|---|
| Transforms | Root entities with a `Transform3D` move. Children keep their local values. |
| 3D physics | Bodies, sensors, characters, world anchors of joints and both interpolation poses. Velocity, sleep, contacts and warm starting stay; no contact event is raised. |
| Particles | Live world-space particles and their events, on the CPU and the GPU. |
| Audio | Listener, sources and playing one-shots, without a Doppler shift. |
| Rendering | Reflection probes, light volumes and indirect-light history. |
| Camera Follow Rig | Its smoothed position. |
| Scenes | Files hold global coordinates. A scene loaded additively takes on the current origin before `OnStart`. Loading a scene non-additively and leaving Play mode go back to zero. Reloading a scene keeps the origin. |
| `Funke.Networking` | 3D transforms and spawns carry the sender's origin, so every peer may have its own. |
| `Funke.WorldStreaming` | Chunk scenes adopt the origin like every additive scene. Pass `Update` the global focus. |

### What does not

- 2D content: `Transform2D`, 2D physics and Funke.UI keep their coordinates.
- `Funke.Navigation3D` and `Funke.Pathfinding3D`: meshes, maps and paths stay where they were built. Query them in global
  coordinates while these are precise enough, or rebuild after a shift.
- `NetConnection.Viewpoint` and positions in your own network messages: set or convert them yourself.
- `AxisPrediction` works in whole millimetres of a coordinate you choose. Feed it global values.
- Packages and native plugins that keep world positions, unless they listen to `WorldOrigin.Shifted` or `AddListener`.
- Authored positions far out are floats in the scene file. Beyond 16,000 units they are coarser than 1 mm. Build far
  regions as scenes near zero and place them from code.

### Checked

On Windows, 23 December 2026:

- A character walked 22 m across three streamed chunk scenes while the origin moved 42 times, every seventh fixed step.
  Positions of the character and four falling or resting boxes were the same to the centimetre as without shifts. The
  screenshots at 2 s and 4 s differed as much as two runs without shifts (random particles).
- A position saved before several shifts was loaded again at the same place.
- Unit tests cover velocity, sleep, contacts, joints, characters, interpolation, particles, scene loading and refused
  requests, and slow motion at 1,000 to 10,000,000 units. A networking test gives two peers different origins.

Android, Web, Linux and macOS use the same code but were not run with shifts.

## Investigation

Measured on 9 November 2026, Windows Release/x64, AMD Radeon RX 7800 XT,
Direct3D12. One world unit is treated as one metre in this experiment.
This is the WLD-004 investigation. It describes the engine before `WorldOrigin` existed.

### Coordinate contracts at the time

| Subsystem | Representation and conversion | Consequence |
|---|---|---|
| Authored transforms | `Transform3DComponent.Position` and cached `WorldMatrix` use floats; local child positions remain separate | Small local offsets survive in the hierarchy, but a millimetre added directly to a large float position may already be lost. |
| 3D rendering | `Transform3DHierarchySystem::ComputeWorldMatrixPrecise` composes doubles for camera-relative rendering; `RenderView3D` carries a render origin and double position remainder | Preserves relative detail represented in the inputs. It cannot restore detail previously rounded out of an authored float. |
| Physics | `PhysicsWorld3D` obtains float world poses, passes them to Jolt, and keeps float previous/current interpolation positions | A double-capable physics backend alone would not fix the preceding conversion or stored history. |
| Audio | `AudioUpdateSystem` reads float world matrices/positions, stores the last listener position and derives velocity from displacement | An origin jump without shifting history would create an artificial Doppler velocity. |
| Navigation | No common world-space navigator exists; the voxel examples use integer cells and float entity transforms | Keep graph/cell identity global and integer; translate local query endpoints and cached paths together. See [inventory](Navigation-and-Worlds.md). |
| Persistence | Scene properties store the float transform values; `SaveData` serializes the caller's typed JSON model | JSON does not increase float accuracy. A game can explicitly save global doubles or integer chunks plus local offsets. |
| Networking | `NetworkObjects` writes/reads `Vector3` positions, float rotations and interpolation state | Both peers need an agreed origin epoch or global chunk coordinates; existing packets have no origin-shift protocol. |

### Measurements

`Large-coordinate physics records float resolution contact stability and slow motion`
creates a floor and falling box at each X offset, settles for 180 fixed steps,
observes contact height for 120 steps, then measures 60 steps after assigning
0.1 m/s horizontal velocity. Friction stays enabled: the final displacement is
a residual-motion probe, not a claim that the box should travel 0.1 m.
Set `FUNKE_TEST_PRECISION_REPORT` to a writable CSV path to retain the results.

| X offset (m) | Next representable float step (m) | Stored increment from +0.001 m | Residual box displacement (m) |
|---:|---:|---:|---:|
| 0 | 1.40e-45 (subnormal at zero) | 0.00100000005 | 0.000296616 |
| 1,000 | 0.0000610352 | 0.0009765625 | 0.000305176 |
| 10,000 | 0.0009765625 | 0.0009765625 | 0 |
| 100,000 | 0.0078125 | 0 | 0 |
| 1,000,000 | 0.0625 | 0 | 0 |
| 10,000,000 | 1 | 0 | 0 |

All six cases maintained 60 contact events in the final phase and a stationary
box height near 0.480000 m; the measured stationary height range was zero in
each case. This axis-aligned fixture keeps Y near zero. It does not establish
contact stability for arbitrary rotations, all-axis offsets or thin geometry.

`GPU large-coordinate hierarchy preserves small relative motion` places a
parent at X=1,000, 10,000, 1,000,000 and 10,000,000. A child and camera then move
together by 0, 0.0002 and 0.0004 m using local/double remainder inputs. All twelve
64×64 GPU readbacks matched the same reference rectangles with a two-channel-unit
tolerance. This demonstrates no sampled image jitter under those conditions;
it is not a bound on all camera paths, resolutions, lighting or GPU backends.

Run the native test above and `scripts/ci/gpu_render_test.py --backend Direct3D12
--adapter hardware` with the built test binary. Retained CSV, raw pixels, PNGs,
adapter details and test results are in `artifacts/backlog-round8/precision.csv`
and `artifacts/backlog-round8/gpu-final/precision/`.

### Decision

For a metre-scale game that needs positions finer than a millimetre, keep the active area within about ±1,024 units of
zero. Float spacing there is about 0.000122 units; physics error can be larger. This is a design budget, not a guarantee.
A game with other units or tolerances should repeat the measurement at its own scale. The defaults of
`WorldOrigin.Follow` (512 and 256) stay inside this budget.

Camera-relative rendering alone is not enough, because physics, audio and network packets use the same floats.

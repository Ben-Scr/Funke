# Editing 2D compound colliders

Moving 1,024 boxes relative to their shared body took **0.75 ms** after the change, down from **25.97 ms**. Joining the same children onto one body dropped from **53.44 to 2.54 ms**. Moving 2,048 independent bodies still took about **0.72 ms**. These measurements cover the edit and physics synchronization on Windows. The separate Apple Silicon result in [the M5 Pro profile](Mac-M5-Pro-Measurements.md) remains open.

## Group timings

27 December 2026, Ryzen 9 7900X, Windows x64 Release. Values are medians of five process medians in milliseconds, with median absolute deviation for the original and combined builds. This comparison uses logical CPU 8 for all three builds (`pinned`). The geometry column isolates the first change. The last column compares the combined build with the original.

| Edit | Original | Geometry only | Both changes | Time change |
| --- | ---: | ---: | ---: | ---: |
| Join 1,024 boxes | 53.436 ± 0.090 | 53.662 | 2.542 ± 0.014 | −95.2% |
| Scale the group of 1,024 boxes | 26.019 ± 0.058 | 0.739 | 0.744 ± 0.005 | −97.1% |
| Move the group of 1,024 boxes | 25.969 ± 0.020 | 0.749 | 0.747 ± 0.009 | −97.1% |
| Split 1,024 boxes | 14.765 ± 0.036 | 14.833 | 2.035 ± 0.009 | −86.2% |
| Move 512 boxes | 6.642 ± 0.001 | 0.314 | 0.314 ± 0.002 | −95.3% |
| Move 256 boxes | 1.743 ± 0.003 | 0.138 | 0.139 ± 0.001 | −92.0% |
| Move 256 mixed shapes | 1.696 ± 0.0004 | 0.192 | 0.193 ± 0.001 | −88.6% |
| Move 256 circles | 1.283 ± 0.005 | 0.132 | 0.131 ± 0.001 | −89.8% |
| Move 256 polygons | 2.075 ± 0.001 | 0.289 | 0.289 ± 0.001 | −86.1% |

Both unrestricted series also improved all four large edits in every round. Moving 1,024 boxes took 25.80 → 0.74 ms in `initial` and 27.80 → 1.18 ms in `repeat`. Joining them took 52.51 → 2.46 and 59.63 → 4.10 ms. The second series showed substantial variation even within the same binary. For example, translating the spinning group ranged from 1.72 to 2.78 ms across original processes. Its median rose from 1.81 to 2.65 ms in that series. Fixing affinity reduced the difference to 1.737 → 1.749 ms. Idle, moving the whole owner and moving one child in the 1,024-box group cost 0.147 → 0.149, 0.451 → 0.456 and 0.173 → 0.174 ms with fixed affinity.

## Why the edits were slow

A changed child shape triggered a full scan of all shapes on the owner. Editing every child repeated the same scan for each shape. Attaching or releasing many shapes did the same work during ownership changes.

Within `CompoundColliders2D::Refresh`, changed boxes, circles and filled polygons now share a mass update per affected body. The geometry pass finishes before ownership changes begin. The second pass handles both the old and new owners, including the density restored after creation. Each pass applies pending mass updates before it ends. Direct edits outside a refresh still take effect immediately.

Spinning bodies keep the original sequence because Box2D adjusts linear velocity when the center of mass moves. Ownership changes on bodies with explicit mass also keep their original ordering relative to density restoration. Geometry edits preserve explicit mass. The tests in `Physics2DCompoundTests.cpp` check sleeping bodies, mass, inertia, center of mass, spin, non-default densities, reparenting and direct edits after a refresh.

## How to reproduce the workload

Use the headless configuration from `Physics2DCompoundTests.cpp` with one worker, play mode off and zero gravity. Start with a dynamic body carrying one 1 × 1 box. Under a transform-only child, arrange the test colliders on a 32-column grid at two-unit intervals starting at (2, 2). After hierarchy propagation and a physics update, verify one owner body and one more shape than the number of children.

1. Measure idle updates, then move the owner by one unit on X, move the intermediate group by one unit on X, scale the group uniformly between 1 and 1.25, move just the last child, then alternate Compound Children off and on. Separate the off and on samples.
2. For each mode, warm up twice, then record 14 updates for 64 and 256 children or six for 512 and 1,024. Include the setter, `TransformHierarchySystem::Propagate` and `PhysicsSystem2D::Update`. Time the physics call separately. No rendering, fixed step or contact event delivery is included.
3. At 256 children also run circles, filled polygons, a repeating box/circle/polygon mix, 16 owners with 16 boxes each and mass 7, and one owner with mass 7 spinning at 2.5 rad/s.
4. After each timed update compare shape count, awake owner count and a hash of the float bits for owner mass, inertia, local center, linear and angular velocity and X position. All 29,700 measured updates matched the corresponding baseline state.

The [group measurements](Evidence/compound-physics-2026-12.csv) give per-process medians, extrema and validation counts. `base` is the original build, `geometry` adds geometry batching, and `final` and `clean` include both changes. The latter is a fresh Release build after removing the query experiment. Each series alternated build order across five rounds. The temporary timing probe used the same test executable with each engine DLL.

## Independent bodies and controls

The [control results](Evidence/compound-controls-2026-12.csv) use the built-in `physics-2d-` CPU cases with four workers, 20 warmups and 140 samples per unrestricted process or 280 with fixed affinity. Boxes start asleep. The sync cases set positions, the simulation cases set velocities and the query case casts one vertical ray per box and checks the hit body and scene. The fixed-affinity runs constrain all workers to the same logical CPU.

| 2,048 independent bodies, ms | Initial | Repeat | Logical CPU 8 |
| --- | ---: | ---: | ---: |
| Move all bodies | 0.692 → 0.693 | 0.714 → 0.698 | 0.717 → 0.717 |
| Step with all moving | 0.175 → 0.182 | 0.189 → 0.189 | 0.250 → 0.272 |
| Cast 2,048 rays | 0.406 → 0.435 | 0.410 → 0.428 | 0.403 → 0.434 |

On CPU 8, zero and 1% position changes took 0.0481 → 0.0484 and 0.0537 → 0.0543 ms. The moving step was 9.1% slower there. Its difference varied across scheduling configurations. The ray batch was consistently slower even though it runs outside compound refresh. A seven-round reverse-order check on CPU 4 (`fixed`) measured 0.411 → 0.499 ms. In another five rounds on CPU 4 (`experiment`), removing redundant hit validation and simplifying ray normalization took 0.427 ms against 0.415 ms originally and 0.447 ms with both mass changes. That experiment was discarded. The cause of the control differences remains unconfirmed. Profile these cases separately before attributing the differences to any one change.

The remaining checks are a rendered Editor drag with active contacts and an equivalent Windows and Apple Silicon comparison of independent bodies, including time inside Box2D's `SetTransform`.

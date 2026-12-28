# Changing ownership of 2D compound colliders

The largest remaining cost in the [earlier compound measurements](Compound-Physics-2026-12.md) for bodies with a manually assigned mass was moving many colliders to a new owner. This follow-up covers desktop physics synchronization for PERF-31. [Recorded samples and state checks](Evidence/compound-ownership-2026-12.csv) accompany the results.

## Ownership changes

Windows x64 Release on a Ryzen 9 7900X, 27 December 2026. Each value is the median of five process medians with the process pinned to logical CPU 8. The timed operation includes the edit, hierarchy propagation and physics update. A transfer changes the parent of the group. Joining or splitting switches Compound Children on or off.

| Operation | Parts | Before (ms) | After (ms) | Less time |
| --- | ---: | ---: | ---: | ---: |
| Transfer boxes, explicit mass | 256 | 4.527 | 0.294 | 93.5% |
| Transfer boxes, explicit mass | 512 | 17.212 | 0.667 | 96.1% |
| Transfer boxes, explicit mass | 1,024 | 65.978 | 1.563 | 97.6% |
| Join boxes, explicit mass | 1,024 | 54.856 | 1.537 | 97.2% |
| Split boxes, explicit mass | 1,024 | 14.765 | 1.515 | 89.7% |
| Transfer boxes, automatic mass | 512 | 1.032 | 0.681 | 34.0% |
| Transfer boxes, explicit mass and varying density | 512 | 20.363 | 0.693 | 96.6% |
| Transfer boxes between spinning owners | 512 | 17.089 | 10.245 | 40.0% |
| Join boxes on a spinning owner | 512 | 13.865 | 7.057 | 49.1% |
| Transfer circles between spinning owners | 256 | 3.390 | 2.020 | 40.4% |
| Transfer mixed shapes with sensors | 256 | 5.788 | 0.433 | 92.5% |

All 40 individual transfers of 1,024 boxes with explicit mass exceeded 16.67 ms before the changes and none after. The same holds for 512 boxes on spinning bodies. These are isolated operations in a headless application. A full frame also needs time for simulation, input and rendering.

With unrestricted scheduling the 1,024-box transfer took 67.104 → 1.555 ms, joining took 53.566 → 1.481 ms and splitting took 14.725 → 1.495 ms. Transferring 512 boxes between spinning owners took 17.077 → 10.225 ms. Each of these changes improved all five paired runs.

## What changed

1. **Mass and density order.** On a body with an explicit mass, every attachment and removal could trigger a full sum over its shapes. A refresh now records the last effective operation per non-spinning owner. A changed density can supersede an earlier override, and setting the same density leaves the pending override intact. The sum is applied once per affected owner per pass. The original owner is updated as well. In the five-round `pairs` series, transferring 1,024 boxes fell from 65.994 ms to 2.553 ms with just this change.
2. **Geometry restoration.** The construct hook already builds a compound part in its new body frame. Reattachment now restores material, events and sensor state directly. Standalone boxes and circles set the center and stored dimensions together. This avoids repeating a complete geometry update during restoration and sensor changes. In the same series the 1,024-box transfer fell further to 1.502 ms. For 512 spinning boxes the second change took 17.068 → 10.234 ms. These bodies still receive each distinct center-of-mass adjustment in order because Box2D adjusts linear velocity as the center moves.
3. **Repeated owner lookups.** A first attempt to defer the rigidbody lookup in the collider gave 0.339 → 0.338 ms for moving 512 automatic-mass boxes in seven rounds (`ownercheck`). It was discarded. Reusing the last admitted body within the current mass pass reduced that operation from 0.338 to 0.314 ms in six of seven pairs (`lastcheck`). The one-entry shortcut uses the full Box2D body ID and is cleared before discarding the owner map. The final comparison with the original build took 0.320 → 0.319 ms for that movement. Translating 512 children on a spinning body still costs 6.63 ms.

## Independent bodies

The built-in `physics-2d-` CPU cases use four workers, 20 warmups and 280 samples per process. The final control runs compare the starting build with all three retained changes. The fixed-affinity series uses five rounds on logical CPU 8. The unrestricted series uses nine rounds because the moving step varied substantially.

| 2,048 bodies | CPU 8 (ms) | Unrestricted (ms) |
| --- | ---: | ---: |
| Change all positions and synchronize | 0.721 → 0.717 | 0.710 → 0.713 |
| Step with all moving | 0.286 → 0.273 | 0.235 → 0.212 |
| Cast one ray per body | 0.469 → 0.452 | 0.434 → 0.437 |

The moving step was faster in just four of nine unrestricted pairs. Its process medians ranged from 0.190 to 0.281 ms originally and 0.188 to 0.304 ms after the changes. An intermediate comparison with the geometry build gave 0.242 → 0.289 ms. Neither a stable improvement in that step nor an explanation for the earlier raycast difference follows from this series.

## Reproduction

- Run the headless configuration in `Physics2DCompoundTests.cpp` with one worker, play mode off and two dynamic owners at (0, 0) and (100, 100), each with its own unit box. Place a transform-only group under the first owner with children on a 32-column grid at two-unit intervals starting at (2, 2). Use the same frozen Release test executable with each engine DLL. Alternate build order by round.
- Use default boxes for `auto`, masses 7 and 11 for `explicit`, and densities cycling through 1.5, 2.5 and 3.5 in addition to those masses for `density`. Use angular velocities 2.5 and −1.75 rad/s for `spin` and `spin-circle`. The `spin-density` case combines spin with explicit masses and varying density. The `mixed` case uses the density setup with alternating boxes, circles and polygons and every fourth part a sensor.
- Alternate transfers between the two owners, then alternate splitting and joining on the first, then move the group by one unit and back. Warm up twice and time eight updates per mode. Split and join have four samples each. Check the original two owners' mass, inertia, local center, linear and angular velocity and awake flags after each update using a hash of the float bits. Compare shape and body counts as well. All 12,240 recorded group updates matched their corresponding state across builds and rounds.
- The CSV records each process median and individual timings in sample order. `physics_ms` isolates the physics update. `over_60hz` counts observations above 1/60 s. `base` is the starting build, `mass` adds batching, `geometry` adds shape restoration, `owner` is the discarded experiment and `last` is the final build. Series beginning with `free` allow normal CPU scheduling. `final` and `freefinal` compare the original and final builds.
- Regression tests compare immediate and batched mass application with unchanged and changed density, check ray hits after reattachment and verify the radius, friction, density, mass and velocity of a sensor attached to a spinning owner. Remaining checks include rendered Editor interactions with active contacts, large spinning groups and matching Apple Silicon measurements.

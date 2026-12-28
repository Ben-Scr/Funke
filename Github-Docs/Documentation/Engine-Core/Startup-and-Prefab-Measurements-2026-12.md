# Startup and 3D prefab measurements, 26 December 2026

Windows x64 Release on a Ryzen 9 7900X, with a Radeon RX 7800 XT and Direct3D 12 for graphical runs. These are local builds from the modified tree at `de1be363`. Each comparison used separate frozen binaries and alternated which variant ran first. Times are medians in milliseconds. No OS, driver or antivirus caches were cleared.

## Startup scenes

[Individual Editor and Player runs](Evidence/startup-scenes-2026-12.csv) used the same generated project with 10,000 text files, 500 PNGs at 16 × 16, one scene and their GUID sidecars. The small scene had one camera and one textured sprite. The test launched the background Editor or Player with `--ci-smoke-test` and the project splash disabled. A temporary probe recorded the end of startup scene initialization and the first completed frame with a populated active scene. Times start just before process creation, using the Windows performance counter. Entity counts include the Editor's two additional entities. The probe did not measure display presentation or input latency.

| Test | Pairs | Player before → after | Editor before → after |
|---|---:|---:|---:|
| Small scene without registry snapshot | 5 | 861.49 → 569.27 | 935.42 → 688.09 |
| Small scene with snapshot | 4 | 344.94 → 352.15 | 482.67 → 489.33 |
| 100 distinct missing texture IDs with snapshot | 4 | 413.42 → 418.27 | 558.76 → 549.44 |

The first three comparisons isolate parallel metadata reads. Before each cold run the harness moved the generated registry snapshot aside. Both builds read 10,501 sidecars. Median directory walk and indexing time fell from 515 to 223 ms in the Player and 509 to 234 ms in the Editor. First-frame time fell **33.9%** and **26.4%** respectively. The very first exploratory launch after generating the files spent 25.49 seconds indexing. It was a one-off setup run outside the paired series. These figures describe a missing registry snapshot on a warmed filesystem.

Warm runs show no reliable startup improvement. The Player trusted the manifest and skipped the walk for the intact scene. The Editor checked the directory once. With 100 missing IDs, each application made just one additional recovery walk before the first frame in both builds. A separate regression test exercises recovery from a stale manifest with one moved prefab and one omitted record. On-disk operations beyond registry walks and cold sidecar reads were not traced.

### Texture experiment

For the 500-sprite scene, profiling attributed about 292 ms to texture upload and registration in one Player run. Waiting for prefetched images took under 1 ms. The CSV's `valid` rows compare the parallel metadata build with an experiment that grouped mipmap generation during scene deserialization. Across five pairs Player time went from 746.49 to 771.70 ms and Editor time from 889.61 to 981.86 ms. The experiment was removed. Further testing should separate graphics-resource allocation from upload and mip generation. Splash timing, the first interactive frame, script-heavy games and mobile and browser startup remain open.

## Prefab spawning

[Individual spawn timings](Evidence/prefab-spawn-2026-12.csv) use five process pairs per comparison. Each headless application loaded a single-entity prefab once outside the timed section, then called `SceneSerializer::InstantiatePrefab` 1,000 times into a detached scene. All 1,001 instances had to exist. Every prefab had a 3D transform and one additional component. A point light served as a cacheable control. The mesh had a material slot override. The skinned mesh also had a clip, root bone and morph weight. The test measures CPU creation without drawing or physics.

| 1,000 spawns | Before | After | Reduction |
|---|---:|---:|---:|
| Point light, canonical root | 0.630 | 0.641 | Within noise |
| Mesh renderer, canonical root | 5.258 | 0.813 | 84.5% |
| Skinned renderer, canonical root | 6.103 | 0.988 | 83.8% |
| Point light, alternate root spelling | 77.841 | 0.638 | 99.2% |
| Mesh renderer, alternate root spelling | 80.266 | 0.817 | 99.0% |
| Skinned renderer, alternate root spelling | 79.981 | 1.010 | 98.7% |

The first three rows (`renderer`) isolate the template change with the normal per-frame prefab read cache active. Renderer settings are owned values in the template. The existing managed byte layout stays unchanged. Each spawn copies its own strings, morph weights and material slots. Playback, pose state and animator handles start fresh.

The next three rows (`alias`) isolate the asset-root fix with renderer templates enabled on both sides. The temporary directory path differed from the canonical spelling in Windows. Resolving the same absolute root for every GUID check dominated these runs. The registry now remembers the alias for one frame. A project change, explicit sync or dirty notification forces another check. Relative paths remain uncached. These reductions are separate and cannot be added.

The CSV also includes the initial renderer comparisons with the original temporary directory spelling, both before starting the frame loop (`outside_frame`) and with per-frame reads active (`renderer_alias`). They show why path resolution and prefab caching were measured separately.

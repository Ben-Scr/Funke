# Project panel preview dependencies

On 27 December 2026 the Windows x64 Release editor refreshed five of 32 requested tiles after a linked PNG edit. The original build refreshed 21. Median preview work across 24 updates fell from **35.61 to 10.86 ms**. The next update still started about 7.3 ms after the first.

## Preview work by edit

Each cell gives **render jobs / median milliseconds** across five runs. The builds are cumulative. The [raw measurements](Evidence/project-preview-dependencies-2026-12.csv) include the render order and each update time. The table uses the `stages` series.

| Edit | Original | Prefab visuals | Material tiles | Prefab links | Mesh revisions | Time saved overall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Unused PNG | 20 / 31.50 | 8 / 11.98 | 0 / 0.26 | 0 / 0.26 | 0 / 0.21 | 99.3% |
| Linked PNG | 21 / 35.61 | 13 / 21.24 | 6 / 12.34 | 6 / 12.75 | 5 / 10.86 | 69.5% |
| Material 0 with a prefab user | 20 / 32.59 | 9 / 12.17 | 2 / 4.88 | 2 / 4.59 | 2 / 4.29 | 86.8% |
| Material 6 without a prefab user | 20 / 31.86 | 8 / 11.58 | 1 / 2.31 | 1 / 2.18 | 1 / 2.09 | 93.4% |
| Same filename in another folder | 6 / 11.58 | 6 / 11.87 | 6 / 13.93 | 0 / 2.67 | 0 / 2.55 | 78.0% |
| Base 0 with one variant | 6 / 11.35 | 6 / 10.60 | 6 / 11.51 | 2 / 4.41 | 2 / 3.92 | 65.5% |
| Base 4 with variants and a nested instance | 6 / 11.77 | 6 / 11.86 | 6 / 12.93 | 4 / 9.47 | 4 / 9.07 | 22.9% |
| OBJ 0 | 11 / 18.16 | 11 / 15.63 | 3 / 5.79 | 3 / 6.58 | 2 / 4.75 | 73.8% |
| Mixed batch | 20 / 29.87 | 16 / 23.08 | 10 / 17.56 | 9 / 15.64 | 9 / 16.48 | 44.8% |

All nine edit cases took less preview time in every original-to-final pair in this series. The five further pairs in `repeat` started in the opposite order and reproduced the job counts. The linked PNG took 33.18 → 10.06 ms and OBJ 0 took 15.75 → 4.55 ms. Base 4 improved in four of the five repeat pairs.

## Controls and limits

| Control | Original → final (ms) | Repeat (ms) | Jobs |
| --- | ---: | ---: | ---: |
| Initial population | 95.41 → 98.63 | 86.94 → 97.82 | 32 → 32 |
| WAV after the mixed batch | 1.42 → 2.44 | 1.27 → 2.18 | 0 → 0 |
| Manual refresh | 47.73 → 51.03 | 48.23 → 50.49 | 32 → 32 |

Recording dependencies adds work when all tiles render. Periodic file checks also shift between phases because rendering resets each tile's 60-frame check interval. In the repeat series, the last render frames put 11 original and 22 final tiles due for checks during the WAV phase. Both paths skipped rendering for audio. The cost of this interval depends on prior edits.

For the linked PNG, median reload time rose from 3.57 to 3.82 ms. The median of the slowest preview update in each run changed from 4.03 to 3.81 ms. For the mixed batch it rose from 3.14 to 3.53 ms. The main gain is fewer updates spent rebuilding images. The runs do not establish lower input latency, faster presentation or a consistent reduction in the worst update.

## Invalidation rules

- The Project panel collects indexed IDs across the entire watcher batch. Material reload also reports additional changed IDs. Both editor layouts use the same preview caches.
- Prefab tiles record direct and inherited textures, materials and material textures from the expanded scene. Material tiles reuse the texture and shader references already collected for their file checks.
- Prefab source IDs distinguish files with identical names. Linked prefabs record transitive bases and nested instances. Incomplete chains remain eligible for another attempt.
- Mesh tiles and prefab renderers compare the loaded model revision after the mesh library checks imported images and buffers. Evicted models and previews still waiting for fonts are handled conservatively.
- Unknown IDs, metadata changes, registry changes and recovery of missing textures retain broader refresh paths. Manual refresh still requests all rendered tiles.

## Measurement setup

Windows x64 Release, Ryzen 9 7900X, Radeon RX 7800 XT, WebGPU over Direct3D 12, 1600 × 900 background editor. The five frozen builds were `base`, `sprites`, `materials`, `links` and `final` in table order. Each run launched a new process per build. Process order reversed on alternating runs. A temporary probe requested all 12 prefab, 12 OBJ and eight material tiles on every update, including offscreen tiles. Each phase ran for 24 updates, beginning with initial population. Every phase ended with 32 valid tile handles. The probe checked render identities and handle availability. Pixel differences and OS watcher delivery need separate checks.

Prefab 0 uses the PNG and prefab 2 inherits from 0. Material 0 also uses the PNG. Prefab 8 uses material 0 and OBJ 1, which imports the PNG via an MTL. Prefab 3 uses OBJ 0. Prefabs 7 and 10 inherit from 4 and 7 respectively. Prefab 11 nests 7. Prefab 9 derives from 5 as an unrelated control. The namesake is a separate asset at `other/0.prefab`.

Each ordinary edit advanced the file timestamp by two seconds and called `ReloadAssets` directly. The mixed batch submitted prefab 4, the linked PNG and material 6 together without advancing timestamps. Manual refresh called `RefreshProject`. The probe was removed before the final Release build.

`reload_ms` covers the first update's change dispatch, including timestamp adjustment when applicable. `preview_ms` sums wall time in preview updates and thumbnail requests, including the temporary render markers. `max_preview_ms` is the maximum of those 24 samples. `next_update_ms` and `updates_1_to_23_ms` are start-to-start intervals from the first update to the second and last updates respectively.

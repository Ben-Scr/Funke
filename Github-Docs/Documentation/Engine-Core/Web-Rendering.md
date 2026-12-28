# Rendering in the Web player

Funke exports WebAssembly and renders to a canvas through **WebGPU**. Serve the site over HTTPS or localhost. The Web profile can say `OpenGLES` in the exported settings, but the player requests a WebGPU adapter and device. It has no WebGL fallback. With WebGPU disabled, Chrome showed “No WebGPU adapter” and never submitted a draw.

The player uses the project's [graphics settings](Graphics-Settings.md), including on a phone running a browser. The automatic reductions for native Android and iOS builds do not apply. Check memory use and frame time on the target device before enabling several full-screen effects.

## What ran in a browser

The results below distinguish a rendered scene from a recorded pass. A pass means the browser encoded the work without a reported validation error. Checking a pass alone cannot establish visual parity with desktop.

| Area | Evidence | Scope |
|---|---|---|
| 2D and text | The existing [Web smoke lane](../Editor/Platform-Export-Testing.md#the-web-smoke-lane) checks rendered pixels and a script marker. The [2D lighting](Lighting-2D.md) package's mask showcase also passed on hardware WebGPU in Chrome (GFX-013, 23 December). | The showcase tested layers, emission, translucent glass, draw order and unaffected UI in the package source. Check the installed package version. |
| 3D meshes, shadows, particles, camera textures and UI | Chrome and Edge rendered Hot Parcel's title over the town. Both recorded mesh, shadow, particle draw, bloom, custom post-process and GUI passes. | The camera renders to a texture displayed by a custom UI shader. Particle draws alone do not prove GPU simulation. |
| Custom WGSL and weather | Chrome rendered the ground, outlines, palette, fog, snow, rain, clouds and night lighting while playing and resizing. | The original checkerboard also appeared on Windows. The game applied fog before palette quantization. Its revised shader applies fog afterwards. This effect is separate from the engine's volumetric fog. |
| Built-in volumetric fog | Chrome recorded `renderer3d-fog-trace`, `-blur` and `-composite` and showed haze over the town. | Enable fog on the camera **and** set the quality above Off. The test used High, density 0.032 and distance 150. |
| Anti-aliasing, ambient occlusion and indirect light | Chrome recorded FXAA, a 4× MSAA resolve, AO prepass/trace/blur and indirect trace/blur/capture across settings variants. | The combined AO and indirect test used High, HDR scene color, ACES and MSAA4x. It did not measure HDR accuracy or performance. |
| Screen-space reflections | Chrome recorded `renderer3d-ssr` with a perspective camera and a glossy, lit standard material. With MSAA4x and volumetric fog it also recorded `renderer3d-ssr-depth`. | The same ground in orthographic view produced no SSR pass, as [designed](3D.md#reflections). A custom ground shader alone cannot exercise SSR. |

## Controlled rendering checks

The following checks used a separate C# Web Release export with six local scenes. Chrome ran on the same Windows GPU as the desktop player. Static comparisons cover all 518,400 RGB pixels at 960 × 540. A difference above five means at least one 8-bit channel changed by more than five. Animated scenes used two captures about 850 ms apart, with no frame synchronization between runs.

| Test | Result on hardware WebGPU |
|---|---|
| Compute to material | A single dispatch wrote red to a 1 × 1 RGBA16Float texture and green to a 16-byte buffer. A mesh sampled one on each half. The complete image matched desktop exactly. A guarded 256-thread workgroup gave the same result. |
| Compute limits | Eight storage buffers produced the expected green output. Nine buffers or 257 threads on X gave a file and line diagnostic, returned `false` and issued zero dispatches. See [shader failures](#shader-failures) for browser validation. |
| Surface picking | The first pick on a displaced cube returned `Pending` and then hit the visible surface at world Y 1.99. An empty pixel returned no hit. A rejected pick pipeline returned `Failed`. See [surface picking](#surface-picking) for the C++ test. |
| [Weighted transparency](3D-Transparency-Verification.md) | Two intersecting red and blue panes at alpha 0.6 matched desktop exactly with AA off. The center pixel was RGB (129, 5, 130). Reversing scene order changed channels by at most one with AA off and with MSAA4x. Switching to sorted blending changed 31,752 pixels above five. |
| Morph targets and skinning | Four instances showed a rest pose, a scripted smile, saved weights and animation. Chrome bound `renderer3d-morph-skinning` repeatedly. The engine reported GPU skinning on 423 vertices. Only the animated instance changed in the sampled upper regions. With weights removed and animation stopped, all four regions stayed fixed. |
| GPU and CPU particles | Both fountains rendered. The GPU emitter reported `IsGpuSimulated`, reached 6,005 particles and used simulation, culling, sorting and draw preparation pipelines. With soft fade distance 1.5, mean green over a red wall fell from 81–83 to 48–51 in both fountains. Each sample covered 80 × 100 pixels around a fountain base. |
| Planar reflections | With water shader time fixed, successive frames matched. Removing the reflection plane changed 236,809 pixels above five. The mirrored objects also rendered with MSAA4x. |
| Live and baked probes | Removing the 32-probe volume changed 36,729 pixels above five. A desktop bake matched the settled live image exactly and skipped all probe captures and filtering. A damaged file header restored live capture and the same final image. |
| Sprite2D and Skybox | A custom sprite rendered cyan next to a standard magenta sprite. A custom sky rendered cyan behind the transparent panes. Both checks sampled the expected colors. |
| Video texture | The browser component test `python scripts/ci/web_video_seek_test.py` read red, blue, red, blue, red, red from the GPU after seeking. This checks the Web video bridge with the supplied MP4. Other codecs and autoplay policies need separate checks. |

### Browser and adapter coverage

| Windows test environment | Observed result |
|---|---|
| Chrome 159 and Edge 159, AMD RDNA 3 | Both ran Hot Parcel. Eight 960 × 540 captures matched pixel for pixel between browsers. These covered compute, sprite, sky, glass and water with AA off, glass and water with MSAA4x, and water after recovery from damaged probes. |
| Chrome 159, explicitly selected SwiftShader | The software adapter ran eight-buffer compute, glass, baked water and animated particles with skinning. Compared with AMD, zero pixels differed above five for compute, 24 for glass and 213 for water. Glass and water had individual channel differences up to 188 and 151. These measurements exclude the animated scene. |
| Playwright Firefox 159.0, headless | The browser exposed WebGPU and reported a blocklisted adapter. Hot Parcel displayed “No WebGPU adapter” with zero queue submissions. |
| Playwright WebKit 27.2, headless | The browser lacked `navigator.gpu`. Hot Parcel displayed its unsupported-browser message with zero submissions. This Windows run gives no result for Safari. |

The hardware and software runs still differed at high-contrast boundaries. For all 24 glass pixels above the threshold, the software RGB color matched a hardware pixel within one pixel to within one channel level. For all 213 water pixels, each channel was within one level of the hardware range in a 5 × 5 neighborhood. This describes the two captures. It does not establish a general tolerance for image tests.

### Shader failures

The Web player checks registered [custom shader assets](Custom-Shaders.md) and compute pipelines before loading startup scenes. It returns control to the browser while WebGPU resolves validation scopes. Render pipelines depend on the target format and sample count. The renderer checks each variant on first use and can show a fallback while validation is pending. A rejected pipeline stays out of command buffers. The console identifies the file and shader target or kernel.

| Target | Result after injecting an undefined WGSL function in Chrome |
|---|---|
| Mesh3D | The broken ground material turned magenta. Buildings, traffic and the HUD remained visible. |
| UI, Sprite2D | The fallback multiplied the texture by the vertex color. Hot Parcel's camera texture and the separate sprite marker remained visible. |
| Skybox | The fallback sky appeared behind the glass panes. |
| PostProcess | The renderer skipped the effect and preserved the input image. The town remained playable. |
| Compute | `Dispatch(1)` returned `false` and the browser recorded zero calls to `dispatchWorkgroups`. A valid control issued one dispatch. |

Changing the pipeline entry point after module compilation also failed safely for Sprite2D, PostProcess and Compute. The valid controls rendered with no WebGPU validation errors. The test only changed the served shader or the test page's pipeline descriptor.

Run `python scripts/ci/web_shader_validation_test.py <export-directory> <shader.wgsl>` with Python Playwright, Pillow and Chrome. Choose a shader drawn on the opening screen and leave another object visible. The test checks a valid control, an invalid module and a missing pipeline entry point. It checks continued submissions and rejects flat frames and uncaptured GPU errors. Check the expected colors separately. The compute scene produced the same green output on direct load and after switching from a scene with two transparent panes.

### Surface picking

After calling `Renderer3D::RequestSurfacePick`, render the target scene and poll on subsequent frames. WebGPU validates pick pipelines asynchronously. The renderer waits for every candidate before encoding the pick pass. A pending pipeline used to make the first click miss. A rejected pipeline now returns `Failed`. A successful pick on empty space returns `Ready` with no hits. Cancel the request when leaving the target scene. A new request replaces an earlier one.

The [automated native scene](#automated-native-scene) uses a cube with scale (2, 1, 1) and a camera at (0, 2, 11) with a 50° field of view. The vertex shader moves the cube up two units. At 960 × 540, the test picks NDC (0, 0) twice, then (0.8, 0). It expects hit, hit, miss. It replaces a request on the following frame before polling in both directions, then checks the center again with MSAA4x. A second page substitutes a missing fragment entry point for `renderer3d-custom-pick-pipeline`. Every completed request must then report failure without a hit and the diagnostic must identify `Moved.wgsl`.

### Automated native scene

Run `python scripts/ci/web_scene_test.py --work-dir bin-int/web-scene` with a fresh work directory, the Release CLI, Web build tools, Python Playwright, Pillow and Chrome. The test exports `Tests/WebSmoke/Variants/NativeRendering` through the CLI. To test the same files in Edge, use `--export bin-int/web-scene/exports/native-rendering/WebSmoke --work-dir bin-int/web-edge --channel msedge`. Use `--software` to select and verify SwiftShader. The Web export CI job runs this software check. Its evidence directory contains export hashes, browser and adapter details, logs, screenshots, per-frame pipeline calls and sampled colors.

The fixture runs at 60 simulation steps per second with a fixed seed. The browser holds the next frame while taking each screenshot. The test checks the following results on the valid and rejected picking paths.

| Frames | Checks |
|---|---|
| 32 and 120 | The CPU and GPU emitters report 600 and then 2,360 particles each. The GPU count is an estimate. The test also checks the rising spray, simulation, culling, sorting, draw preparation, direct draws and indirect draws. Synchronous particle readback is unavailable on Web. |
| 32 and 120 | The repository's `face.glb` appears four times. The resting model and saved morph weights stay fixed. The saved blink changes the silhouette. A scripted smile at frame 64 changes the second model relative to its initial pose, and the animated model moves. The test also requires a morph-skinning dispatch. |
| 120 and 122 | The lower part of the picture stays identical after pausing both emitters. GPU simulation stops while culling and drawing continue. |
| 122 and 124, 132 and 136 | A fade distance of 1.5 reduces the mean green channel at the red wall by more than 12 levels for each emitter. The sky region stays within one blue level. The second pair repeats the comparison with MSAA4x in reverse order. |

On Windows, Chrome and Edge on AMD matched exactly across the six valid frames. Mean green at the wall fell from about 82 to 54 for both emitters. Compared with Chrome on AMD, SwiftShader differed by more than five channel levels at 16–42 pixels without MSAA and 126–136 pixels with MSAA4x. With MSAA, five pixels exceeded the local 5 × 5 hardware color range by more than four levels. Two were on the saved morph silhouette and three where particles overlapped the cube edge. The largest excursion was 30 levels. These observations apply to this fixture and do not define a general tolerance.

### Device loss and shutdown

On device loss the player stops the frame loop and displays a reload instruction. Reloading creates a new device and starts the game again. An ordinary quit displays the game-ended message. Both page templates keep a separate parent for the canvas so SDL can restore it when the window closes.

When autoplay is blocked, the output device's first `AudioContext.resume()` can stay pending until `Application.Quit` closes the context. The Web audio backend handles the resulting `InvalidStateError` only after miniaudio releases that closed context. Other resume failures are logged. A click still starts audio. Chrome showed the end message without an unhandled rejection in both the native and C# templates, with and without a click. The browser's `ScriptProcessorNode` deprecation warning is separate.

Run `python scripts/ci/web_device_loss_test.py <export-directory>` with Python Playwright and Chrome against a continuously rendering export. The test destroys the page's device, counts submissions, reloads the game and checks a missing adapter separately. In three runs per template, Chrome recorded zero to four submissions between the destruction request and the browser's loss notification. Neither player submitted work in the 750 ms after notification. A real driver reset remains untested.

## Limits and alternatives

| Area | What to expect |
|---|---|
| Readback | Synchronous framebuffer and swap-chain capture return `false` before flushing or allocating a staging buffer. Swap-chain capture explains the limitation. An instrumented Web run with a valid 8 × 8 framebuffer recorded no extra submissions, buffer allocations, copies or maps. Use browser screenshots for visual tests. GPU sampling of camera textures still works. `GpuParticles::Read` also returns false. |
| Lighting | [Bake light probes on desktop](3D.md). Verify that the exported scene has its matching `.lightprobes` file in the content manifest. The local 23 December Dist CLI omitted it. The 27 December Release CLI included it. Missing or invalid data caused live updates, starting with four probes per frame. |
| Pipeline creation and profiling | Web skips Funke's parallel pipeline batch and disk cache. First use can stall. The browser may cache its own work. Only a development export with [GPU timing enabled](#gpu-timestamps) requests timestamps. |
| Shader budgets | The tested device exposed 8 storage buffers and 16 sampled textures per stage, and an 8192 maximum 2D texture dimension. These are device limits, not free material slots. Include engine bindings when checking [shader budgets](Custom-Shaders.md). |
| Fonts and video | The browser can rasterize fallback glyphs through canvas. Installed fonts affect coverage. Web video uses an HTML video element and copies frames into a GPU texture. Codec availability and autoplay depend on the browser. |

### GPU timestamps

Build with `--development`, append `?funkeGpuTiming=1` to the page URL and inspect `window.funkeGpuTiming` in the browser console. Release builds exclude this instrumentation. Without the URL option, development builds request no timestamps and create no timing report.

| Field | Interpretation |
|---|---|
| `status` | `enabled` means the device granted timestamp queries. `unsupported` means the adapter lacked the feature. After a rejected request the player requests a fresh adapter without timestamps and reports `rejected`. A failed readback stops collection and sets `readback-error`. Device loss sets `device-lost`. |
| `passes` | Each instrumented pass label has `count`, `zeros`, `lastNs` and `totalNs`. Divide `totalNs` by `count` for the mean per completed sample. A missing entry has no completed samples. A zero is a measured duration rounded to the timer resolution. |
| `skipped` | Passes for which the timer could not reserve a slot. The player never waits for a slot. Pending samples can be lost at shutdown. |
| `cpu` | `totalMs` divided by `frames` gives the mean elapsed time in the runtime frame call. It excludes time between browser callbacks. GPU results arrive asynchronously and cover only instrumented passes. |

Run `python scripts/ci/web_timing_test.py <native-rendering-export>` on the development fixture from the [native scene test](#automated-native-scene). Use `--channel msedge` or `--software` to repeat the run. The test hides the feature, rejects the first device request and fails the first readback in separate runs. Each run must reach normal shutdown. The failure test originally kept issuing queries after reporting an error. It now stops after the outstanding work drains. The C# comparison export also returned real render and compute timings and started after a forced rejection.

On the Windows AMD adapter a separate 1024 × 1024 test measured 0 or 65,536 ns for one full-screen draw and 327,680 ns for 24 draws. In the native player, 121 of 131 ordinary particle samples in Chrome rounded to zero. Repeating the GPU particle draw 16 times raised the mean pass duration from about 5 to 38 µs. Edge rose from 9 to 49 µs. SwiftShader also registered the added work. These measurements verify the timer under load. For performance comparisons, repeat the measurement on the target device.

## Automated image comparisons

Run `python scripts/ci/web_compare_test.py --work-dir bin-int/web-compare` with a fresh folder and the dependencies listed for the [native scene](#automated-native-scene). The default targets are Chrome, Edge and Chrome with SwiftShader. Use `--targets chrome msedge` to select a pair. Firefox and WebKit require their Playwright browsers and a working WebGPU adapter. A missing adapter fails the requested run and leaves an adapter report. Both Windows Chromium browsers use the same engine.

The script builds one C# and one native development export and reuses their exact files for every target. To reuse earlier builds, pass `--static-export` and `--native-export` with the directories containing their respective `index.html`. The first target provides the reference. Under `evidence`, the script writes file hashes, adapter and browser details, pass counts, screenshots, `comparison.json` and RGB differences amplified eightfold in `diff`.

The suite captures compute output, a sprite pair, custom sky, weighted glass and reflective water, repeats glass and water with MSAA4x, and checks six frames of the animated scene. The water shader uses fixed time. The export must include `Water.lightprobes` in its manifest. The test removes the manifest entry or damages the header on separate pages. Each recovery must capture and filter the probes, produce the same image as the other recovery and stay within one channel level of the original bake. The valid bake must skip capture and filtering.

At 960 × 540 and pixel ratio 1 the Chrome and Edge comparison on matching adapters requires identical RGB pixels. Across different adapters the mean absolute channel error must stay at or below 0.2. At most 0.05% of pixels may differ by more than five channel levels, or 0.15% with MSAA4x. Up to eight pixels may exceed the reference's local 5 × 5 channel range by more than four levels, with a maximum excursion of 36. These thresholds apply to these scenes only. Independent color and pass checks catch failures shared by both browsers.

On Windows, all 39 checks passed. Chrome and Edge matched on all 15 captures. Suppressing the CPU particle draw at frame 132 removed the three outliers on the cube's edge. Removing both particle draws left the same two pixels on the saved morph silhouette. This is consistent with differences in subpixel coverage and blending. In the MSAA glass and water captures 514 and 584 pixels differed by more than five levels. The local range check found zero and two outliers respectively. SwiftShader's live probe result differed from the desktop bake by at most one channel level.

## Reproducing the checks

On 27 December 2026 the initial test used checkout `ee31000e` and the retest used `0ca57efc`, both with working changes. Hot Parcel 1.0.0 used a C# Release export with `precompileScripts` and `gzipDownloads`. Chrome 159.0.8154.113 and Edge 159.0.4402.78 ran headless on Windows with the same AMD RDNA 3 adapter. Both use Chromium. These local runs do not establish support across browser engines or GPUs.

| Hot Parcel export | ZIP SHA-256 |
|---|---|
| Initial | `6820d58b174bbc4fc65200a86a3f5b5f30ad10d8e0adf9ddc91e55691678cde4` |
| Rendering retest | `87952b22313afa5e62fd033bb0f7027fe219a8ef3f94a126c53b0c613b0a4c1d` |
| Audio and picking retest | `aec0af601ff6141e57c261ebeb0b849d8d307bb7a23a666c0cb57bea79bac141` |

1. Serve the export locally. Before loading the player, record the device returned by `GPUAdapter.requestDevice`, render pass labels from `beginRenderPass`, compute passes, queue submissions, console errors and screenshots. Start at 960 × 540. Check the title and UI in both browsers.
2. In Chrome, start a shift and use F5 to change the weather. Resize to 2557 × 1227, drive, then return to 960 × 540. For the built-in effects above, change only test responses or use a separate fixture. For SSR, use a standard ground material with metallic 0.75 and roughness 0.08, then press V for perspective. Keep the content manifest's byte counts correct.
3. Use a fresh page for each [shader failure](#shader-failures). Confirm that unrelated draws remain visible and interactive and that WebGPU reports no invalid command buffers. For compute, check the script result and the dispatch count.
4. Repeat the [device loss and shutdown](#device-loss-and-shutdown) checks separately. A device destroyed during normal shutdown must never replace the game-ended message with an error.

Run `python scripts/ci/web_rendering_test.py` with the Release CLI, Web build tools, Playwright, Pillow and Chrome. Use `--channel msedge` for Edge or `--software` for SwiftShader. The script exports the C# fixture in `Tests/WebSmoke/Variants/Rendering`. It checks red and green pixels from a texture and buffer, counts two dispatches with eight buffers and 256 threads, then checks that only the pattern dispatch remains with nine buffers or 257 threads. It also checks the output context state at quit, the end message, unhandled rejections and the final submission count. All four cases passed on each of the three configurations.

For the separate local scenes, export with on-demand assets off. Compare the same camera and viewport on desktop and Web. Record `dispatchWorkgroups` separately from compute pipeline bindings. Change one input per run and keep an unmodified control. For water, freeze shader time and compare the same volume with a valid bake, a damaged header and no file. In both Chrome and Edge the damaged file triggered 576 distance passes, 576 color passes and 40 filter dispatches. The valid bake recorded zero of each and matched the final recovered image.

## Still to verify

Repeat the image checks on another browser engine with a working adapter and on mobile hardware. Measure startup, memory and frame times on those devices. Hot Parcel itself issued no compute passes. Desktop reference comparisons, weather, camera textures, UI resizing, screen-space reflections and the broader lighting and post-processing matrix still need automated coverage.

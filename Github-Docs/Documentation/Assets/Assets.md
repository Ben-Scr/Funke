# Assets

This page explains the **whole asset system** of Funke: what an asset is, how Funke keeps track of them, how you reference them from components and scripts, and how they get loaded while your game runs.

Funke indexes project assets by GUID. Move or rename an asset with its `.meta` file to preserve references stored by GUID. Update paths you wrote explicitly in scripts or external files when moving their targets.

---

## What is an asset?

An **asset** is any content file your game uses — a sprite, a sound, a font, a scene, and so on. In Funke you don't "import" assets through a wizard; you simply **drop files into your project's `Assets` folder** and the engine discovers them automatically.

Funke recognizes these asset kinds (from the `AssetKind` list):

| Kind | Typical file types | Used for |
|------|--------------------|----------|
| **Texture** | `.png`, `.jpg`, `.jpeg`, `.bmp`, `.tga` | Sprites and images |
| **Audio** | `.wav`, `.mp3`, `.ogg`, `.flac` | Sound effects and music |
| **Font** | `.ttf`, `.otf` | Text rendering |
| **Scene** | `.scene` | A level / screen of your game |
| **Prefab** | `.prefab` | A reusable, saved entity (with children) |
| **Script** | `.cs`, `.bolt` and C/C++ source and headers | Game logic |
| **Shader** | `.wgsl` | Custom shaders for meshes, sprites, UI, post-processing and skyboxes. The Project panel marks legacy shader source formats as **Source only**. See [Custom shaders](../Engine-Core/Custom-Shaders.md). |
| **Material** | `.material` | Shared surface and shader settings |
| **Mesh** | `.obj`, `.gltf`, `.glb` | Static meshes and glTF skeletal models |
| **Animation Clip** | `.anim` | Keyframe tracks and events |
| **Animator Controller** | `.animctrl` | Animation states, parameters and transitions |
| **Data Asset** | `.dataasset` | Shared game data — items, stats, config (see [Data Assets](Data-Assets.md)) |
| **Other** | anything else | Tracked but not specially handled |

Unrecognized extensions are classified as **Other**. Extensionless files are classified as **Unknown**.

Every selected asset has **Open** and **Open in Explorer** (Windows), **Open in Finder** (macOS), or **Open in File Manager** (other platforms) buttons at the top of the Inspector. **Open** uses the same action as double-clicking in the Project panel: scenes and prefabs open in the editor, models and materials open in Editor View, animation assets open in Animation or Animator, scripts use the configured external editor, and other files use their OS-associated application. Selected folders open in the Project panel. The file-manager button reveals the asset where supported, otherwise opens its containing folder.

Selecting a `.md` or `.markdown` file in the Project panel displays a read-only Markdown preview in the Inspector. It renders headings, emphasis, lists and task lists, quotes, code blocks, links and tables, and refreshes after external edits. Web and email links open on click. The preview accepts UTF-8 files up to 1 MB and shows a message for empty or unreadable files.

Local images work with both `![alt text](path)` and HTML `<img src="path" alt="text">`; relative paths resolve against the Markdown file's folder, including parent paths and URL-encoded spaces. Images load asynchronously and fit the Inspector width while preserving their aspect ratio unless both dimensions are specified. HTML images accept pixel widths/heights and percentage widths, so two images with `width="48%"` share a row when space permits. Hovering an image shows its alt text and source. Missing images display a placeholder; remote URLs and embedded data images are not loaded.

The preview supports HTML paragraph/line breaks (`p`, `div`, `br`) and collapsible `<details><summary>Title</summary>...</details>` sections, including nested sections and the `open` attribute. Other HTML remains literal text; this is not a browser or a full GitHub HTML renderer. Code examples containing HTML remain code.

---

## How assets are identified: GUIDs and `.meta` files

This is the most important idea in the whole system.

A registered asset has a 64-bit **GUID** (also called its asset ID). Components persist asset references such as textures and materials by GUID. APIs that accept a path still require that path to resolve.

For example, a Sprite Renderer still finds `hero.png` after you rename `player.png` and its sidecar together.

### The `.meta` file

To make a GUID *stick* to a file, Funke writes a small companion file next to it with a `.meta` extension:

```
Assets/
  player.png
  player.png.meta     ← created automatically
```

The `.meta` is a small JSON file that stores:

- the asset's **GUID** (so it stays the same forever), and
- **import settings** for that asset (for a texture: filter mode, wrap mode, and any sprite slices you've defined).

A texture's filter mode also decides which [graphics settings](../Engine-Core/Graphics-Settings.md) reach it: **Point** (pixel art) stays crisp at every setting, **Bilinear** follows *Texture Quality*, and **Trilinear** / **Anisotropic** follow *Texture Quality* and *Anisotropic Filtering*.

> **Keep `.meta` files in version control.** When moving or renaming an asset, keep its sidecar with it. If you copy an asset to make a second, independent asset in the same project, give the copy its own ID. If two files claim the same GUID, the registry logs a collision and assigns a new ID to the one indexed later.

Write `AssetGUID` as a decimal string in the range 1 through 18446744073709551615. The registry, CLI and build tools use the legacy `uuid` only when `AssetGUID` is absent. Signs, spaces, trailing characters and overflow invalidate the whole ID. Before repairing malformed metadata, the registry saves the original text to `.meta.corrupt`. If the backup cannot be written or a different backup already exists, preserve both files and resolve the conflict before retrying.

A malformed reference such as `"123bad"` leaves a clip, font or material slot unset. Prefab variants also accept paths. A `PrefabRef` of `"01base.prefab"` resolves by filename even when asset ID `1` exists.

When Funke assigns a new GUID, the registry waits for the sidecar write to succeed before exposing that ID. A failed write during import or collision repair leaves the asset unregistered. Check that the `.meta` path is writable and is not a directory, then rescan or retry the import. An existing sidecar with the correct GUID can still be used when it is read-only. File moves and renames through `Directory` reject occupied destinations, including orphan sidecars. A case-only rename can still refer to the same file. If moving the metadata fails, Funke attempts to restore the original path.

An immediate import after a folder move preserves the GUID in the sidecar, even before the file watcher reports the move. A copy gets a new GUID if the original still owns the old one. When a path is reused, the importer reads the current sidecar. A file with no sidecar gets a new GUID. If you replace an indexed file and then rename or move it, the registry checks the replacement’s sidecar before assigning the destination GUID. The file that previously occupied the path keeps its identity when moved with its own sidecar.

If a texture's metadata cannot be parsed, the editor refuses the edit and leaves the original bytes intact. Rescan the project to let the importer repair the metadata. If you already have a backup at the recovery path, preserve it before retrying.

The editor skips names with orphan `.meta` files when suggesting a new filename. For an explicit name, choose a free path or restore the original asset next to its sidecar. If creating a clip fails while saving or importing its controller, Funke rolls back the clip and any new controller files, including their sidecars.

When deleting a file, `Directory` first moves its sidecar to a temporary name in the same folder. A lock that prevents this step leaves the asset in place. If removing the asset fails, Funke tries to restore the sidecar. A failure during final cleanup can leave a `.delete-*.meta` file. A new asset at the original path cannot inherit its ID.

### Two kinds of GUID

- **Project assets** keep their assigned GUID in the accompanying `.meta` file.
- **Built-in engine assets** (things shipped with Funke, like the default font and the default white texture) get fixed, stable GUIDs so they're identical on every machine. The default font, for example, always has the same ID.

---

## How assets are discovered (the "import" step)

There is no manual import button. Discovery is automatic:

1. The engine **scans** your project's `Assets` folder.
2. Each file is **classified** into an `AssetKind` by its extension.
3. If the file already has a `.meta` with a valid GUID, that GUID is used. If not, the engine **generates a GUID and writes a new `.meta`**.

This is handled by the **Asset Registry**, the engine's central index of all known assets. It keeps two lookups — *GUID → file* and *file → GUID* — so it can answer "where is asset X?" and "what is the ID of this file?" instantly.

In the **editor**, the registry watches the `Assets` folder. When you add, delete, or change a file, the registry marks itself dirty and re-scans, so newly added assets show up without restarting.

---

## Referencing assets from components

Built-in components that use an asset store its **GUID**, plus a transient runtime handle that is *not* saved. For example, a sprite component stores:

- `TextureAssetId` — the GUID, written to the `.scene` file. **This is the real reference.**
- a `TextureHandle` — a lightweight runtime handle to the loaded GPU texture. Rebuilt each run, never saved.

The same pattern is used across the engine: audio sources store an audio GUID, text components store a font GUID, and so on.

**When a scene loads**, the deserializer reads the GUID and asks the right manager to load it — for example, "load the texture with this GUID." It resolves the GUID to a file, applies the import settings from the `.meta`, and hands back a handle. (If a GUID can't be found, the engine falls back to an older saved path if one exists, so projects keep working across changes.)

---

## Referencing assets from C# scripts

Scripts expose assets through public wrapper types backed by GUIDs. Assign supported fields in the Inspector by drag-and-drop:

- Use `Texture`, `Audio`, `Material`, `Mesh`, `AnimationClip`, `AnimatorController`, `Scene` or a `DataAsset` subtype for asset fields. `TextureRef` and `AudioRef` are internal bridge types, not a public scripting API. `Font` can be loaded in code but is not an Inspector field type; assign it on a Text Renderer.
- `Texture`, `Audio`, `Material` and `Mesh` fields get the same asset slot, filtered to that kind; lists of them (`List<Material>`, `Mesh[]`) work too, e.g. a skin catalog:

```csharp
using System.Collections.Generic;
using Funke;

public class SkinPicker : EntityScript
{
    public List<Material> Skins = new();      // drag .material files onto the list
    public Mesh? Trophy;                      // an .obj mesh
    public Entity? CoinPrefab;                // an Entity field also takes a prefab asset
}
```

You can also load assets in code through the script `AssetManager`:

```csharp
// Load by path (resolved to a GUID internally)…
Texture tex = AssetManager.Load<Texture>("Sprites/player.png");

// …or directly by GUID.
Audio sfx = Audio.FromAssetUUID(myAudioGuid);
sfx.PlayOneShot();
```

Under the hood these always end up working with GUIDs — the path form is just a convenience that looks up the GUID for you. See [Scripting](../Scripting/Scripting.md) for the full API and the Inspector attributes that create asset slots.

`AssetManager.Load<T>` and `LoadByGUID<T>` combine path/GUID resolution, kind checking and any required loading into one managed-to-native call for the usual asset reference types. C# then creates the reference wrapper directly; reference-only types retain their lazy loading behavior. Data Assets use the already-loaded shared managed instance, including the expected subtype check; retrieving that instance does not load it again or rerun `OnValidate()`.

### Asynchronous loading

Use `LoadAsync<T>` to prepare an asset while gameplay continues. Start the call on the engine's main thread; normal `await` continuations return through the engine's synchronization context.

```csharp
Texture? texture = await AssetManager.LoadAsync<Texture>("Sprites/player.png", token);
Audio? audio = await AssetManager.LoadByGUIDAsync<Audio>(audioGuid, token);
Mesh? mesh = await AssetManager.LoadByGUIDAsync<Mesh>(meshGuidString, token);
```

`token` is an optional `CancellationToken`. `LoadByGUIDAsync<T>` accepts either a `ulong` or a GUID string, using the same parsing rules as `LoadByGUID<T>`.

| Type | Prepared in the background |
|------|----------------------------|
| `Texture` | File reading and image decoding |
| `Audio` | File reading and audio decoding |
| `Font` | File reading and rasterizing the 32 px font cache bucket |
| `Mesh` | File reading and mesh parsing |

GUID/path resolution and import metadata access still run on the main thread. Workers prepare owned CPU data; the main thread publishes it into the existing managers and performs GPU uploads. By default, `AssetLoader::Pump()` allows one publication step with a cooperative 2 ms budget per frame. Textures use private row transfers before cache publication; allocation, individual driver calls and mip generation can still exceed that budget. See [cooperative loading](../Engine-Core/Cooperative-Loading.md). Completion means that publication has finished. Fonts at other sizes and additional Unicode glyphs retain their normal on-demand behavior.

Each C# async load starts with one managed-to-native request containing the expected kind and the path or GUID. Pending assets require no per-asset native status polling. When results are ready, the engine delivers them together in one native-to-managed completion callback, creates the managed references and completes their tasks. Cancellation requests are also sent in batches. The public loading APIs and their return values are unchanged.

Missing assets, mismatched kinds, decoding failures and rejected requests return `null`. Unsupported generic types, such as `Material`, `Entity` or a `DataAsset` subclass, throw `NotSupportedException`; a build without the necessary asset module or thread support also reports that exception. Starting a load outside the engine synchronization context throws `InvalidOperationException`.

Cancellation produces a cancelled task, so awaiting it throws `OperationCanceledException`. It affects only that request; another request for the same asset can still complete. Once publication succeeds, a later cancellation does not undo it. Cancellation discards an unused result without interrupting a decoder in the middle of its work. Changes to the requested asset, its import metadata, its mesh dependencies or the current project can also cancel pending requests, as can clearing the relevant asset cache. Unrelated registry changes preserve the request.

The loader shares pending work for the same asset, runs at most **two preparations concurrently**, and accepts at most **256 unreleased requests**. Requests from C# are released automatically as their completion batch is delivered, without a separate release call for each asset. Cache eviction and ordinary asset ownership rules still apply after loading; an async result does not pin an asset permanently.

### Native asynchronous requests

Include `Assets/AssetLoader.hpp` and call `AssetLoader::LoadAsync(assetId)` on the main thread. It returns an operation ID, or `0` when the request is rejected. `Application` initializes the loader and calls `Pump()` once per frame; a custom host must call `Initialize()`, `Pump()` and `Shutdown()` itself on the same thread.

```cpp
uint64_t operation = AssetLoader::LoadAsync(assetId);

// Poll during a later update; do not block the frame waiting for completion.
if (operation != 0) {
    const AssetLoadResult result = AssetLoader::GetResult(operation);
    if (result.Status != AssetLoadStatus::Pending) {
        if (result.Succeeded()) {
            texture = TextureManager::LoadTextureByUUID(result.AssetId);
        }
        AssetLoader::Release(operation);
        operation = 0;
    }
}
```

`GetResult()` supplies the asset ID, status and an error message when available. Call `Release()` for every accepted request, including failed or cancelled ones; releasing pending work cancels that observer. `Cancel()` marks a pending request cancelled without releasing its result. `Shutdown()` cancels pending requests and waits for CPU preparation to finish before asset managers and the renderer are destroyed; workers never publish resources during teardown.

The native operation ID belongs to one observer, even when CPU preparation is
shared. The managed pending-task table owns that observer until completion or
assembly unload. A script unload cancels and releases its pending observers on
the engine thread before discarding the table. Late completions cannot complete
tasks from the new assembly; restarting the native loader does not reuse old IDs.

```mermaid
flowchart TD
    A[Main-thread request] --> B[Unique operation ID and managed pending task]
    B --> C[Shared CPU preparation]
    C --> D[Main-thread publication and completion batch]
    D --> E[Remove pending task and release native observer]
    E --> F[Success: asset reference / Failed: null]
    B --> G[Cancel or assembly unload]
    G --> H[Cancel task and release observer on engine thread]
    H --> I[Other observers may still publish]
    G --> J[Late callback: no matching task, ignore]
    A --> K[Unsupported type/module: NotSupportedException]
```

Cancellation-token callbacks can originate on another thread; they queue the
native cancellation for the engine thread. Reload tests cover a completion from
the old assembly arriving after a new request, and cancellation/release of old
IDs after native shutdown/reinitialization. A native caller still owns and must
release its terminal result; shutdown is not an excuse to omit that ownership step.

---

## Loading, caching, and handles

You don't load the same file twice. Each asset type has a **manager** (Texture Manager, Audio Manager, Font Manager, Shader Manager) that:

1. **Loads** the data the first time it's requested (decode the PNG, upload it to the GPU, etc.).
2. **Caches** it and returns a small **handle** (a cheap value you pass around instead of the heavy data).
3. **Reuses** the cached copy on every later request for the same asset.

Audio clips longer than two seconds are ready as soon as their first half second is decoded; the rest follows on a background thread while the clip can already play. Their length is known from the start. The Web player without threads decodes a clip completely when it loads.

Handles are designed to be safe: if an asset is unloaded and its slot later reused, old handles won't accidentally point at the new asset (each slot carries a generation counter).

The built-in default font is **IBM Plex Sans Condensed Regular**. Its stable asset GUID is unchanged, so existing references to the engine default resolve to IBM Plex. Explicit project, text-component and Editor font selections continue to take precedence.

Fonts are cached per **pixel size** — text at 16px and 48px has separate glyph atlases. ASCII and Latin-1 are baked initially; other Unicode glyphs are rasterized from the same font file and uploaded on first use, then reused from the cache. Additional atlas pages keep existing glyph positions stable and count toward the Font Manager's cache budget. Each size allows up to 16 MiB of additional pages and 65,536 dynamic glyph entries; exceeding those limits uses replacement glyphs.

Assign a font that contains the characters you need, or add the fonts that do as project [fallback fonts](Font-Fallbacks.md); characters no font provides use the assigned font's U+FFFD replacement character or `?`. Glyphs are loaded synchronously on first use, so displaying a new language can incur rasterization and upload work. Text is [shaped](Text-Shaping.md) with the font's OpenType tables (ligatures, kerning, Arabic joining, mark positioning) and ordered with the Unicode bidi algorithm for mixed right-to-left text; [color emoji](Text-Shaping.md#color-emoji) draw in color from COLR fonts, with the system emoji font as the last fallback.

### Hot-reload (editor)

In the editor, changing an asset file on disk updates it live. For example, editing `player.png` in an image editor and saving triggers the Texture Manager to re-decode it and re-upload to the GPU, so the change appears in the editor without a restart. Thumbnails in the Project panel refresh the same way.

Changes can come from an external editor, a model export, a `git pull`, or another tool writing into the project's `Assets/` directory. Keep existing `.meta` files when replacing content so scene references retain the same GUID.

| File | What happens when it changes on disk |
|------|--------------------------------------|
| Textures (`.png`, `.jpg`, `.bmp`, `.tga`) | Re-decoded and re-uploaded. |
| Audio (`.wav`, `.mp3`, `.ogg`, `.flac`) | Re-decoded; Audio Sources keep the clip, and sources that were playing restart. |
| Fonts (`.ttf`, `.otf`) | Every baked size is dropped and re-baked from the new file. |
| Materials (`.material`) | The shared material updates for all referencing objects, including colors, textures and shader properties. Inspector edits update the live material when saved. |
| Models (`.obj`, `.gltf`, `.glb`) | Geometry is re-imported and the renderer uploads the new revision, without replacing scene entities or their transforms. |
| External glTF buffers (`.bin`) | Loaded models referencing the changed buffer are re-imported even if their `.gltf` files are unchanged. |
| Data Assets (`.dataasset`) | Field values are re-read onto the live instance, so script references to it stay valid. |
| Prefabs (`.prefab`) | New instances use the new file. |
| Scenes (`.scene`) | A loaded scene without unsaved edits reloads (selection is kept, undo history is cleared). A scene with unsaved edits asks first: **Reload from Disk** or **Keep Editor Version**; auto-save waits until you choose. During Play the decision waits until Stop. |

The editor recognizes its own scene saves and does not reload them as external changes. To be asked about every changed scene instead of reloading unsaved-free scenes automatically, turn off **Preferences › Behavior › External Changes › Reload scenes changed on disk**.

For materials and meshes, a temporarily missing, locked or incomplete file keeps the last successfully loaded version visible. A later file change retries immediately; a visible asset also retries a failed load at most once per second if no further notification arrives. Material and model changes invalidate prefab thumbnails as well. A failed reload is not reported as a successful refresh.

On Windows, native filesystem notifications are processed on the editor update thread. The changed content becomes visible after decoding/import and GPU upload; large models can still take time and this is not a zero-latency guarantee. Platforms using the polling fallback can detect changes later. Change detection uses file timestamps and sizes, so a replacement preserving both may require a further save with an updated timestamp.

OBJ and glTF imports preserve supported material slots, textures and stable named overrides. See [mesh import and materials](../Engine-Core/3D.md) for supported fields and texture maps. A `.blend` edit becomes visible after exporting over the project's supported model file.

### Unloading and purging

Managers can free assets that nothing is using anymore. Systems that hold references (scenes, components, plugins) can register as "reference providers," and a `PurgeUnreferenced()` pass unloads anything no provider still needs — keeping memory in check during long sessions.

---

## The Project panel (editor)

The **Project** panel is where you work with assets directly. From it you can:

- Browse folders with a breadcrumb trail and a thumbnail grid.
- See 3D materials on a shaded sphere with fixed studio lighting. Standard PBR and custom `Mesh3D` materials use cached 256-pixel previews, refreshed after material, shader or referenced texture changes. Material and model thumbnails share a cache and render at most one requested asset per frame; old previews remain visible during refresh. Animated shaders appear as snapshots. Materials for UI, sprites, skyboxes and post effects keep their file icon, as do projects without a 3D renderer. The cache retains up to 64 entries plus the currently visible tiles.
- See prefabs as preview images: each `.prefab` tile renders the prefab once it has loaded, with its fonts baked. Sprites, world text and UI are framed from the front. Meshes are shown at a three-quarter angle if the project has Funke.3D enabled. Until the preview is ready, and for prefabs that draw nothing or fail to load, the tile keeps the file icon. A preview re-renders when its `.prefab` file changes (also when saved from Prefab edit mode) or when a texture is reloaded.
- See `.obj`, `.gltf` and `.glb` models as rendered previews with their imported materials and textures. A fixed three-quarter camera fits the model bounds, including small, flat and off-centre geometry. Animated models show their rest pose. Model, external-buffer and texture changes inside the project refresh the previews; invalid models and projects without a 3D renderer keep the file icon. Cached images do not retain the source mesh on the GPU indefinitely.

- Double-click a model or `.material` (or use **Open**) to inspect it in **Editor View**. Models load asynchronously and are centred with their imported materials; Standard PBR and custom `Mesh3D` materials appear on a sphere with studio lighting. Material edits and animated shaders remain live in this view. Drag with the left or right mouse button to orbit, middle-drag to pan, and scroll to zoom. **F** or **Frame** fits the preview; **Back** or **Esc** returns to the previous scene or prefab view with its camera and edits preserved. The preview requires the `Funke.3D` module; animated models show their rest pose. Shader targets for UI, sprites, skyboxes and post effects display an explanatory message instead of a sphere.
- **Create** new scenes, prefabs, scripts, and folders.
- **Drag and drop** assets onto components (e.g. drop a texture onto a sprite) or onto the scene.
- Rename, duplicate, delete, copy/paste, and open files in an external editor.
- **Slice sprite sheets** — define multiple sprites inside one texture; the slices are stored in that texture's `.meta`.
- Drop external files into the window to bring them into the project.

Texture thumbnails, Inspector previews and Sprite Editor previews decode on a worker. GPU uploads are spread across frames; a loading placeholder is shown until the preview is ready. File actions in the Project panel have a separate project-session undo history; see [Undo and redo](../Editor/Editor.md#undo-and-redo).

### Native-size sprites and pivots

By default a Sprite Renderer stretches its sprite over the entity's scale: scale (1, 1) is a 1×1 unit quad, whatever the texture size. Set the renderer's **Pixels Per Unit** above 0 to draw the sprite at its native size instead — slice width / Pixels Per Unit units wide (times the scale), like Unity's sprite import setting — placed on the slice's **pivot** from the `.meta` (`"pivot": [x, y]`, 0..1 from the bottom-left corner; a whole texture without a slice uses its centre). A tree with a pivot at its trunk then stands on the entity position, and frames of different sizes keep their anchor while an animation swaps them. **Flip X / Flip Y** mirror the sprite around that pivot. Scene keys: `pixelsPerUnit`, `flipX`, `flipY`; C#: `SpriteRenderer.PixelsPerUnit`, `FlipX`, `FlipY` (also on `NativeSpriteRenderer` for ECB and `QueryRef` code).

See [Editor](../Editor/Editor.md) for how the Project panel fits with the other panels.

---

## Assets at runtime vs. in the editor

| | Editor | Runtime (shipped game) |
|---|--------|------------------------|
| Where assets come from | The project's `Assets` folder | Staged project and engine assets, loose or in `.fbundle` files |
| Discovery | Scanned + watched live | Indexed from the exported content; loaded on demand |
| Hot-reload | Yes — edits apply live | No — files are read once |
| Form on disk | Loose files | Loose files by default; optional bundles with lossless LZ4 or Zstandard compression |

With unused-asset removal enabled, builds prune assets unreachable from the export roots. The exporter converts scenes, prefabs and Data Assets to binary. **Build Profiles › Asset Packaging › Bundle Assets** optionally packs the staged `Assets/` and `FunkeAssets/` into `Assets.fbundle` and `FunkeAssets.fbundle`; **Compress Bundles** enables lossless compression; the **Compression** selector offers LZ4 (default) or Zstandard. Both options default to off. Funke's asset APIs read either form, preserving GUIDs and import metadata. `Assets/StreamingAssets/` stays loose for `System.IO` and libraries that require real filenames. See [Asset bundles](../Editor/Building-and-Shipping.md#asset-bundles) for limits and distribution details.

---

## Summary

- Drop files into `Assets/` — no import wizard.
- Each file gets a permanent **GUID**, stored in a `.meta` file beside it.
- Keep an asset and its `.meta` together so references stored by GUID survive moves and renames.
- The **Asset Registry** indexes everything; per-type **managers** load, cache, and hand out **handles**.
- The editor hot-reloads changed assets; the runtime reads loose or bundled assets on demand.

## Related pages

- [Resizable UI images](Resizable-UI-Images.md) covers texture and atlas borders for UI panels.
- [Scenes](../Engine-Core/Scenes.md) — scenes and prefabs are assets too, and they store the GUIDs of the assets they use.
- [Scripting](../Scripting/Scripting.md) — loading and referencing assets from C#.
- [Editor](../Editor/Editor.md) — the Project panel and the build process.


## Procedural texture ownership

`Texture.Create` owns one native texture and one shared CPU pixel buffer per UUID. Keep the texture alive for its rendering lifetime and call `Dispose()` when that ownership ends. Disposing any wrapper for that UUID invalidates every existing wrapper; repeated disposal is safe. A wrapper's garbage collection does not destroy the shared resource.

```csharp
using Funke;

public class PaintedIcon : EntityScript
{
    private Texture? icon;

    public override void OnStart()
    {
        icon = Texture.Create(16, 16);
        if (icon == null) return;
        icon.SetPixel(new Vector2Int(8, 8), new Color(1, 0, 0, 1));
        icon.Apply();
        GetComponent<SpriteRenderer>()!.Texture = icon;
    }

    public override void OnDestroy()
    {
        icon?.Dispose();
        icon = null;
    }
}
```

For a texture rebuilt every frame (a simulation field, a procedural image), write bytes directly instead of
`SetPixels`: `GetPixelData()` is a writable `Span<byte>` over the CPU pixels (RGBA8, row-major, (0,0) top-left,
4 bytes per pixel). Rewrite what changed, then call `Apply()`.

```csharp
var data = field.GetPixelData();
for (int k = 0; k < cells.Length; k++)
{
    data[k * 4 + 0] = (byte)(cells[k] * 255f);   // R
    data[k * 4 + 3] = 255;                       // A
}
field.Apply();
```

Creation and disposal run on the engine thread. Automatic lifetime follows the caller: Play resources are reclaimed after Play teardown, editor/global script resources at assembly-generation unload. Jobs are drained before their owners are torn down. `RuntimeTextureLifetime.ScriptGeneration` explicitly survives Play stop; `Manual` also survives assembly reload and requires explicit disposal. `SetLifetime(...)` transfers the shared resource, including every UUID wrapper, to that lifetime. Native engine previews are outside this script-owned registry. Cleanup clears CPU buffers and uses the normal native/deferred GPU destruction path; driver memory need not fall immediately.

## Font source cache

Font atlases and CPU source files have separate budgets. The source cache defaults to **16 MiB**, enough for several typical UI fonts while bounding unused files. `FontManager::SetSourceMemoryBudgetBytes` changes it; zero retains no unused source data. Least-recently-used entries are evicted only when no font or asynchronous bake still owns the bytes. A live working set may exceed the budget. `GetSourceCacheBytes()` and `GetUnusedSourceCacheBytes()` distinguish held source bytes and the evictable subset; neither measures GPU atlases or externally retained data removed from the cache.

`UnloadFont` releases that baked font and immediately enforces the source budget. `PollAsync`/`EnforceMemoryBudget` also trim completed work. `UnloadAll` additionally clears the source cache. `ClearSourceCache` drops cache ownership without invalidating live fonts or running bakes. A UUID/path change replaces the cache entry; existing readers keep their original shared bytes safely.

## Allocator shutdown diagnostics

The allocator's shutdown report is a snapshot of live allocations, including owners whose static destructors have not run yet. It is not proof that every listed allocation is lost. Tracking maps are cleared under their mutex after closing the allocation gate. `AllocatorData` is constructed once in aligned static storage and intentionally remains alive until process exit so a thread that already fetched its address can safely acquire the mutex. The control block and the empty maps' sentinels stay reachable from that static storage, so LeakSanitizer does not report them. They total 232 bytes on Windows (MSVC) and 136 bytes on Linux (libstdc++); `Memory::GetAllocatorRetention()` reports them as `RetainedBookkeepingBytes()`, separately from live blocks. Late frees still release user memory; repeated initialization after shutdown does not create more trackers.

Global allocation interception is enabled only for Windows Debug builds with `FNK_TRACK_MEMORY`. It does not account for all GPU, managed, driver, or third-party allocations. Use the resource-specific tests and counters alongside sanitizer runs.

## Font coverage

Project [font fallback families](Font-Fallbacks.md) select missing glyphs without changing the primary Text Renderer font.

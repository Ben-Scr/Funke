# Funke UI Editor (`Funke-UIEditor`)

`Funke-UIEditor.exe` is the Funke editor shell rebuilt as a separate C++ application. It draws its whole interface with the [Funke.UI](../Packages/Funke-UI.md) package. The UI is native C++. Projects with C# enabled use the .NET scripting host to compile scripts and load their field definitions. It opens a project and one scene, shows it through camera textures, and the panels read and edit the live scene.

The shell supports scene editing, saving, undo, transform gizmos and Play mode. See [Limits](#limits) for differences from the original editor.

The shell uses the controls of the Funke.UI [C++ control kit](../Packages/Funke-UI.md#c-control-kit) with their own shapes and fonts, in the Funke editor's colors, at a desktop editor's density: compact rows, slim bars and 14 to 15-unit text.

## Themes and size

**Edit > Preferences... > Theme** (or the Editor theme in [Editor Preferences](#editor-preferences)) switches between the themes, each the Funke editor's own colors; **System** follows the OS's light or dark appearance (checked every two seconds) as the editor's does:

| Theme | Palette | Look |
|---|---|---|
| **Light** | `Kit::Palette::FunkeEditorLight()` | Light grey chrome, white popups, blue accent |
| **Dark** | `Kit::Palette::FunkeEditorDark()` | Dark grey chrome and panels, blue accent (the default) |
| **Liquid** | `Kit::Palette::FunkeEditorLiquid()` | Funke.UI's own [liquid glass](../Packages/Funke-UI.md#glass), as on the showcase's Liquid glass screen: clear frosted panels, menus and floating windows over a deep violet-to-navy backdrop with soft light, and every control made of glass (buttons, fields, dropdowns, toggles, sliders, checkboxes, tab, selection and menu pills) with white text, the renderer's light rim and no outlines; knobs and pills turn to lenses while held |

At 100% the editor uses the operating system's display scale directly. Narrow Inspector panels place vector labels above their fields. In a narrow Log panel the **...** menu provides the filters and toggles that no longer fit.

**Edit > Preferences... > Text Scale** (75 to 200 %, the editor's Text scale) makes the whole interface smaller or larger on top of the display scale. Both are editor preferences shared with the Funke editor (see [Editor Preferences](#editor-preferences)); `<project>/.funke/ui-editor-settings.txt` is no longer read. The `uied theme` and `uied scale` test hooks change only the running session.

Liquid draws each panel group, docking target, floating window, open menu and bar floating over a view as frosted glass. Hovering a docking target increases its refraction and tints it blue. `Kit::Liquefy` then turns every control of the built tree into clear liquid glass: the panels under them are already frosted, so the controls only bend what is behind and skip the second blur. The menu, tool and status bars are clear, so their titles and buttons float on the backdrop. On the test machine (1600 × 900 window with one floating window, frame cap lifted with `uied vsync off`, alternating samples) a frame took about 1.7 ms in Dark and 2.35 ms in Liquid.

## Icons

The shell shows the Funke editor's own icons, the PNGs in `FunkeAssets/Textures/Editor/<group>/<name>/<name>_<size>.png`, and uses the same icon for the same thing as the editor:

| Where | Icons |
|---|---|
| Panel tabs | Entities `ui_entities`, Editor View `entity`, Game View `gamepad`, Inspector `ui_inspector`, Project `ui_folder`, Animation `ui_animation`, Animator `ui_animator`, Log `terminal`, Profiler `ui_profiler`, String Tables `translate` |
| Menus | About `info`, Quit `ui_quit`, Open Project Folder `open_folder`, Open Assets Folder `ui_folder`, Reload Scene `reset`, Save Scene `save`, Undo `undo`, Redo `redo`, Create Empty Entity `plus`, Rename `pen`, Duplicate `copy`, Delete `delete`, Frame Selected `zoom_in`, Panels `ui_layout`, Reset Layout `reset`, Theme `theme_dark` / `theme_light`, UI Scale `zoom_in`; the Funke logo (`icon_128.png`, as the editor's `funke_brand`) at the left of the menu bar |
| Toolbar | `play` (`stop` while playing), `pause`, `step_forward`, `launch_standalone` |
| Entities rows and the **+** button | Scene headers use `file_scene`. Only prefab instances, cameras, lights and audio sources have row icons. Missing prefabs use a red puzzle outline. **+** uses `plus`. |
| Inspector and Add Component | Both use the [component outlines](Interface-Icons.md) for all component types. The Inspector header shows the selected entity’s dominant component or prefab status. |
| Project | Folders `open_folder`; files by extension: `file_scene`, `file_cs`, `file_cpp`, `file_header`, `file_bolt`, `file_prefab`, `file_model`, `file_dataasset`, `file_anim`, `file_shader` (also `.wgsl`), `file_material`, `file_json`, `file_xml`, `file_bin`, `folder_zip`, `file_markdown`, `file_txt`, `file_audio`, `file_video` (including `.mp4`, `.mov` and `.webm`), `file_font`, else `file_fallback`; images `image`; refresh `reset`, Show in Explorer `ui_folder` |
| Log | Levels `info`, `warning`, `error` (rows and toggles) |
| Editor View toolbar | Move `translate`, Rotate `rotation`, Scale `scale`, Grid `grid`, Frame `zoom_in`, reset view `reset` |
| Entities eye | `eye_open` (dim) and `eye_closed` at the end of each row |
| Status bar | `ui_scene_file`; messages `info`, `warning`, `error` |

Both editors tint the component outlines by category. Cameras and renderers use cyan, lights use yellow, physics uses green, audio uses orange, scripts use purple and UI controls use teal. Files, log levels and folders retain their original colors. The editor uses an exact-size PNG when available or downsamples a higher-resolution source to the nearest physical pixel size. The UI kit aligns these icons to whole screen pixels after display scaling. The Entities panel refreshes its icons when the display scale or row size changes. A missing PNG is reported once in the log and falls back to the kit's vector icon. The code is in `Funke-UIEditor/src/EditorIcons.*` (loading) and `PanelUtil.cpp` (which icon for which entity, component and file).

## Panels

The window has a menu bar, a toolbar with Play, Pause, Step and **Launch Standalone**, the dockable panels and a status bar. Hover over a toolbar button for 0.6 seconds to see its action and any shortcut. Play and Pause change their hints to Stop and Continue during playback and pause respectively. The fourth button starts an independent game process. Hover over an assigned asset field in the Inspector to read its path.

Drag a tab along its strip to reorder it in a docked or floating group. Neighboring tabs slide aside to preview the order. Release to keep it or press **Escape** to cancel. Pull a tab out of the strip to detach it. Drop it on the left or right half of another tab to insert it before or after that tab, or on the free end of the strip to append it. Docking icons preview other destinations. The center joins a group, the sides split it and the outer icons dock along the window edge. Releasing over the panel body away from the icons leaves the panel floating. The arrangement is kept in `<project>/.funke/ui-editor-layout.txt`. **Edit › Layout › Default** restores the default layout. The same menu focuses **Entities**, **Project**, **Inspector**, **Editor View** and **Game View**. These five panels can move and float, and stay open in every layout. Loading an older preset restores any missing essential panels.

| Panel | What works |
|---|---|
| **Entities** | The scene name and its colored Project file icon stay fixed above the scrolling entity list. Entities appear in scene order with their real parents and children, the editor's icon for each entity (see [Icons](#icons)), dimmed when disabled, in compact 24-unit rows. Curved lines connect each expanded parent to its visible children and stop at the last match during search. **Search entities...**; **+** and a right click on empty space open the editor's create menu: Create (Empty) (Shift+C), Create (Entity), **2D Entity** › Sprite (Square, Circle, 9Sliced, Pixel, Icon), Physics (Dynamic, Kinematic, Static Body), Particle System (with the Funke.2D module), **3D Entity** › the engine's 3D presets (Empty 3D, Cube, Sphere, Plane, Cylinder, Camera 3D, lights, Particle System 3D) and package presets, **UI** › Panel, Image, Text, Button, Slider, Progress Bar, Circular Slider, Scrollbar, Scroll View, Input Field, Dropdown, Toggle, Horizontal/Vertical/Grid Layout, then Camera and Audio Source. Click, Ctrl and Shift selection is shared with the other panels. Click empty space below the rows to deselect all entities, even when a search hides the selected rows. Rename with F2; drag onto another row to reparent (entities stay under the scene row); Delete; Duplicate (Ctrl+D, through the serializer's clipboard form, as the editor duplicates); Cut, Copy and Paste (Ctrl+X, Ctrl+C, Ctrl+V); a double click frames the entity in the Editor View. A row's right-click menu is the editor's: the create entries (as children of the row), then Delete, Cut, Duplicate, Rename; the shell adds Copy, Paste, Frame in Editor View, Save as Prefab (`Assets/Prefabs/<name>.prefab`) and Hide/Show in Editor View (the editor's `EditorHiddenTag`, not saved; a hidden entity shows a closed eye that shows it again). The editor's own camera is hidden |
| **Inspector** | The editor's entity header: type icon, enabled tick, the name across and the options button (Static; Component View Normal or Detailed). Then one section per component, built from the engine's property descriptors (the same ones the ImGui inspector draws), each header with its chevron, icon, regular title, a grip (⠿) and **...**. Floats, ints, bools, strings, vectors, colors (open the swatch and choose **Pick** to sample RGB anywhere in the same window, keeping alpha, or press Escape to cancel), enums, sliders for compact ranges, full-width number fields for large ranges, asset and entity references (the picker lists matching assets or scene entities) and read-only rows. Use **Edit** for lists, nested lists, dictionaries and curves. **Flags** changes one bit across the selection while preserving the other declared bits. Edits go through the descriptor's `Set` and show in the views at once; each edit gesture (a scrub, a typed value, a checkbox) is one undo step. With several entities selected it shows the components all of them have, marks differing values with "—", and an edit applies to all of them (a vector edit only on the axis that changed). **Reorder**: drag a header's grip onto another component's header, or use Move Up / Move Down in its menu; transforms stay on top. The order is the editor's `ComponentOrderComponent` (`"ComponentOrder"` in the scene file), so it saves with the scene and the ImGui editor shows the same order; each move is one undo step ("Reorder Components"). The component menu (**...** or a right click on the header) is the editor's: Move Up, Move Down, Copy Component, Paste Component, Restore Defaults, Remove Component. Double-click the filename on the **Script** row of a C#, C++ or Bolt script or project component to open its source in the configured external editor. Scene systems also show filename buttons. A single click leaves the file closed. **Unavailable** means the editor could not locate a unique source file. **Add Component**, centered under the last component, opens a movable window. Drag the rounded grip at the top to reposition it, just as in the color picker. **Search components...** filters a tree of categories (General, Rendering, Physics, Audio, then UI, 3D, Animation and the others the registry has, Components (C#), Scripts) that open with their chevrons; typing lists the matches of every category, Enter adds the first one. Components already on the entity or in conflict with one are disabled. The Scripts category lists project scripts and components. The Inspector also checks C# source files for new classes awaiting compilation. Adding a script or component creates its own section and can be undone. Click an asset field to open its searchable picker, even when a value is already assigned. Textures, prefabs, materials and meshes show a thumbnail beside the filename and project-relative path. A file icon appears while the preview loads or if none is available. Right-click an editable asset or entity field and choose **Clear** to remove the reference from the selected entities. Undo restores those references. Clearing leaves the file in Project. Animator clip fields also offer **Clear**. The editor font field in Preferences offers **Restore Default Font**. Search by name or path, toggle built-in assets with the eye, and choose **None** to clear the field. The circle selects the assigned file in Project and scrolls it into view. It never opens a picker. Asset and entity reference rows take a file dragged from the Project panel when it is an asset of the row's kind (prefabs on entity rows) |
| **Editor View** | The scene through the editor camera, sized to the panel, with a ground grid. Drag the rounded handle above either toolbar and release near the top or bottom of the picture. The editor remembers the edge and horizontal position for both 2D and 3D. Use **Reset Editor View Toolbar** in command search to restore the default positions. The top left toolbar contains **Select** (pointer, Q: no gizmo), **Move**, **Rotate**, **Scale** (W, E, R) and **Rect** (T); at the top right **3D** / **2D** (see [2D and 3D view](#2d-and-3d-view)), one draw mode dropdown with icons for **Default** (shaded), **Triangle** (wireframe) and **Mixed** (shaded with edges). Draw mode also appears in command search and affects only the editor camera. The remaining controls are the rendering settings (Grid and Axes, Local Axes, Camera Speed, Frame Selected, Reset View to Game Camera, Switch to 2D / 3D View; the 3D view also offers Lighting, Shadows, Fog and Skybox), **Gizmos**, post-processing, [grid snapping and its settings](#snap-settings). Transform gizmo on the selection, drawn with Funke.UI `Path` widgets: **Move** (axis arrows and plane squares), **Rotate** (axis rings) and **Scale** (axis handles and a uniform center). A drag moves every selected entity and is one undo step ("Move Crate"). Right drag orbits, middle drag pans, the wheel zooms, W A S D Q E fly while the right button is held (Shift is faster, Camera Speed scales it), a click selects the entity under the pointer (the engine's 3D picker), F frames the selection. Drop Project assets into the view to [place entities](#placing-assets) at the pointer |
| **Game View** | The scene's main camera. From the left: aspect (Free, 16:9, 16:10, 4:3, 1:1, 9:16, letterboxed), a VSync switch, **Stats** and **Logs**. The overlays stack at the top right of the camera picture. Statistics shows FPS, main and render thread times, triangles and vertices for this camera, shadow triangles when present, picture size, resident and private memory, active sounds and scene entities. Logs keeps the latest 256 game and console messages from the first time you open it. Scroll up to pause following new messages. Clearing the Log panel also clears the overlay. Use the Game View tab to move or float this panel. |
| **Project** | The Assets folder as a folder tree and a tile grid laid out as the editor's: **Search assets...** across the top, then a back button and the breadcrumbs (Assets › Scripts) with zoom out, the size slider, zoom in, the tile size ("80 px") and refresh on the right; 80-unit tiles with file icons by type, one-line names and thumbnails for pictures (`.png`, `.jpg`, `.jpeg`, `.tga`, `.bmp`), prefabs, materials and meshes. Visible tiles show the contents of a `.prefab`, a lit sphere for a 3D `.material`, or the model for `.obj`, `.gltf` and `.glb`. Tiles keep their file icons while loading or when there is nothing to render. Changes to a visible asset file update its preview. Use **Refresh** to request fresh previews after changing a dependency. Dragging in empty space draws a selection box and selects every tile it touches (Ctrl or Shift adds); a click on empty space clears the selection. Drag one or more selected tiles onto a folder tile, folder tree row, parent breadcrumb or the back arrow to move them. A preview follows the pointer with the thumbnail, name and selection count. Moves keep the associated .meta files and asset IDs. A name conflict cancels the entire move. Drop files or folders from the file manager into the Project panel to copy them into the open folder. Drop directly on a folder tile or a folder in the tree to import there. Existing files are kept, with numbered names for new copies. The shown folder is rescanned when it changes on disk, and with refresh. Double-click a `.prefab` or choose **Open** to edit it in [Prefab Mode](#prefab-mode). A double-clicked `.scene` opens in the editor (asking first about unsaved changes); scripts and supported text files open in the selected script editor. Other files open in their default app. A right click on empty space opens the editor's folder menu: Paste Asset (after Copy), Entity Prefab, Create (texture presets, C# and C++ scripting, Bolt scripts, Data Assets grouped by menu path, materials, animation clips and controllers, skybox shaders, and empty, text, binary or JSON files), Show in Explorer, New Scene, New Folder (Shift+F). The available choices depend on the enabled project modules. Enter the class name before creating a script. Right-click a .glb or .gltf model to **Import Scene as Prefab** or a .prefab to **Create Variant**. Other tile actions include Copy, Copy Path, Open, Show in Explorer, Delete (to the Recycle Bin after a confirmation), Rename (its `.meta` moves along, so the GUID stays), Duplicate (a copy with a GUID of its own). On a folder row: Open, Copy Path, Show in Explorer, New Folder. Drag tiles onto Inspector reference rows, or into Entities or the Editor View to [place entities](#placing-assets) |
| **Animation** | The editor's Animation window (see [Animation](#animation)): the `.anim` clips of the selected entity's Animator as a dopesheet or as curves, with record mode and a scrubbing preview in the views |
| **Animator** | The editor's Animator window (see [Animator](#animator)): the `.animctrl` state machine of the selected entity's Animator as a node graph, with its parameters and layers on the left and the chosen state, transition or layer on the right |
| **String Tables** | Edit and search translations in the project's `Assets/Localization` directory. See [String Tables](#string-tables). |
| **Profiler** | View live play-mode samples and capture loading costs. See [Profiler](#profiler). |
| **Log** | The engine log, fed with only the new lines, laid out as the editor's: **Filter messages...**, level counts that show and hide each level, Collapse, Auto-scroll, a trash button (which also empties the buffer) and **...** (levels, Collapse, Auto-scroll, Copy All Messages, Clear); rows with a large level icon, the message on up to two lines and the source (a line's `[Tag]`) and time of day at the right; "N messages" below. Double-click a row or right-click and choose **Open Source File** to jump to the line in the configured code editor. Compiler diagnostics and stack traces can point to the error site. Otherwise the editor uses the logging call. The action is disabled when no local source file can be found. The menu also copies the source location, message, or message with source and time, and can clear the log. The Build window supports the same source navigation. |

Menus, as the editor's (`ImGuiEditorLayerCommands.cpp`), with its icons: **Application** (Save Scene, Quit, Reload App; see [Reload App](#reload-app)), **Project** (Build, Build Profiles…, Project Settings, Package Manager), **Edit** (Undo, Redo, **View** › the Editor View's Grid and Axes, Gizmos, Grid Snap, Local Axes and the Game View's VSync, Stats, Logs; **Layout** › Default, the panels, the saved presets and Manage layouts...; **Preferences...** › All Preferences..., Theme and Text Scale), **Tools** (Search Commands..., Profiler, String Tables, Animation, Animator). Profiler and String Tables open as dockable tabs from Tools or command search. Package Manager, Project Settings, Build and Build Profiles are enabled when a project is open and the platform has OS windows. The play controls sit centered in the same bar, with **Search commands** at its right.

Press **Ctrl+K**, click **Search commands** or choose **Tools › Search Commands...** to open the command palette. Type part of a name or shortcut to narrow the results. Use **↑** and **↓** to move between available commands, then press **Enter** or click a row to run it. Dimmed commands are unavailable. **Escape** or a click outside closes the palette. **Toggle Game View Toolbar** hides or shows the toolbar for this session. **Reset Game View Toolbar** restores it when hidden.

New Scene, Save Scene As and Reload Scene stay on their shortcuts (Ctrl+N, Ctrl+Shift+S, Ctrl+R) and New Scene in the Project panel's menu. Use **×** to close an optional tab and **Edit > Layout** to reopen it. The tab context menu offers **Close Other Tabs** when the group has other optional panels. It leaves essential panels open. All tabs support Float or Dock and Reset Layout.

| Shortcut | Does |
|---|---|
| Ctrl+S, Ctrl+Shift+S | Save the visible string table if edited, otherwise Save Scene. Ctrl+Shift+S opens Save Scene As. |
| Ctrl+F6 | Toggle Profiler |
| Ctrl+N | New Scene |
| Ctrl+Z; Ctrl+Y or Ctrl+Shift+Z | Undo; Redo (in a text field they edit the text) |
| Ctrl+P | Play or Stop |
| Ctrl+C, Ctrl+V, Ctrl+D, Delete, F2 | Copy, Paste, Duplicate, Delete, Rename assets in Project or entities in the scene (Delete removes the chosen keys while the Animation panel has the focus, the chosen states or transition while the Animator panel has it) |
| Ctrl+Shift+N, Shift+C | Create Empty Entity |
| Ctrl+X | Cut entities |
| Shift+F | New Folder in the shown Project folder |
| Q | Select tool (Editor View) |
| W, E, R, T | Move, Rotate, Scale and Rect gizmos (Editor View) |
| F | Frame the selection |
| Ctrl+R | Reload the scene from its file |
| Ctrl+Q | Quit |

The status bar shows project › scene › selection, the latest message, "• Unsaved changes", the mode (Edit mode, Playing, Paused) and the frame rate.

### Saving

**Save Scene** writes the edited scene to its file with the engine's `SceneSerializer`, the same writer the editor uses. The editor's own camera is a runtime entity, which the serializer never writes, and the game camera keeps the output it had in the file (the shell renders it into a texture). Unsaved changes show as "•" in the window title, on the Editor View tab and in the status bar. Reloading, opening another scene, New Scene and quitting (Ctrl+Q or the window's close button) ask first: Save, Don't Save or Cancel. **Save Scene As** writes a copy with a new name and scene ID and opens it. A name alone saves in the same folder. Enter a project path such as **Assets/Levels/Start** to choose a different folder. Scene basenames must be unique across Assets. **New Scene** writes a scene with a camera, a sun and a ground plane and opens it.

### Prefab instance overrides

Select a single prefab instance or one of its children in **Entities**. **Select Prefab** in the Inspector reveals the source file in **Project** and keeps the instance open for editing.

- **Apply All** writes changes from the whole instance to the prefab and refreshes its loaded instances. The root name, position and rotation stay local. Other instances keep their own overrides.
- **Revert All** restores the whole instance from the prefab, including the root placement. Use **Undo** to bring back the local edits.
- A star marks a component with local overrides. Use its **…** menu to **Revert Field**, **Revert Component** or **Apply Component**. Applying the root transform explicitly includes its placement. Other components stay local.

Apply writes to the prefab file outside the scene undo history. Apply and Revert are unavailable while playing or when the source cannot be resolved.

### Prefab Mode

Double-click a prefab in **Project** or choose **Open** from the asset menu or Inspector. The editor selects the root and shows the prefab in isolation against a blue background in **Editor View**. The editor frames 2D sprites and 3D meshes using separate cameras. Grid snapping starts enabled in Prefab Mode and keeps its own setting when you return to the scene. Use **Entities** to edit children and **Inspector** to change components. New entities belong to the prefab root unless you choose another parent. The root itself cannot be removed.

**Ctrl+S** and **Application → Save Prefab** write the prefab and refresh its instances in the loaded scene. **Preferences → Behavior → Auto-save prefabs** saves finished edits automatically. If the file changed on disk, the editor blocks the save to avoid overwriting it. Reopen the prefab to load that version. Variants follow the original editor's restrictions on changes to inherited entities.

Use the back arrow above the Entities search field or **Application → Back to Scene** to return. Unsaved prefab edits prompt you to save, discard or cancel. Closing Prefab Mode ends its separate undo history and restores the scene camera and undo history. Play returns to the scene first.

### Inspecting Project assets

Single-click a file or folder in **Project** to show its name, type, path and file size in **Inspector**. **Open** uses the Project browser's double-click action. The button next to it reveals the file in the system file manager. Selecting several items shows their count. Click empty space in the grid to clear the asset selection, or choose an entity or scene in **Entities** to inspect it.

| Asset | Inspector |
|---|---|
| Texture | Image preview, pixel dimensions, filter, U and V wrapping, four 9-slice borders in pixels and **Open Sprite Editor** |
| Material | Standard surface properties, colors, texture references, UV controls and properties declared by the selected shader |
| Markdown | Formatted text, local images and web links |
| Data asset | Managed type and its supported fields when the script assembly is available |
| Prefab | Root component properties loaded into a separate scene. The editor saves a completed edit through the shared prefab authoring code and refreshes loaded instances. |
| Animation clip or controller | Clip duration, loop state, tracks and events, or controller state, transition and parameter counts |

Double-click a model or material in **Project** to preview it in **Editor View**. Drag with the left or right mouse button to orbit, middle-drag to pan and scroll to zoom. Press **F** to frame the asset or **Escape** to return to the scene. The preview uses the Funke.3D module and a separate scene. Material previews use a sphere and require a Standard or Mesh3D material.

Double-click a clip to open **Animation** or a controller to open **Animator**. Select an entity using the controller to preview its motion.

Asset edits use the Project file history. **Ctrl+Z** and **Ctrl+Y** undo and redo them. Dragging a tile straight onto a reference field keeps the Inspector on its original target. The circular button on a reference field selects its file in Project without replacing that target.

### Sprite Editor

Select a texture in **Project** and click **Open Sprite Editor** at the bottom of **Inspector**. **Tools > Sprite Editor** and command search also open the window. It stays open while you work in the main editor.

Choose **Slice** to set a mode. **Manual** lets you drag on empty image pixels to draw a new rectangle. **Grid By Cell Size** takes cell dimensions, spacing and starting offsets. **Grid By Cell Count** takes columns, rows and spacing. **Auto (Transparent Gutters)** finds connected regions using an alpha threshold and minimum size. Enable **Keep existing slices** to append the results.

- Pan with the middle mouse button, zoom around the pointer with the wheel, or use **-**, **+** and **Fit**.
- Select a slice on the canvas, drag its body to move it, or drag an edge or corner handle to resize it. Escape cancels the drag. Click the strip around a slice's fields in the list to frame it.
- Edit the name, pixel rectangle (X, Y, width, height), normalized pivot (X, Y) and 9-slice border (left, bottom, right, top) in the list. Drag a numeric field horizontally or type a value. Green lines mark the borders.
- Ctrl-click toggles individual slices. **All** selects the list. With the pointer over the canvas, **Ctrl+A** selects all and **Ctrl+D** duplicates the selection. **Delete Selected** or **Delete** removes it. On macOS use Command and Command+Backspace.
- The asterisk beside the slice count marks pending edits. **Apply** writes the slices to the texture's metadata and refreshes sprite UVs. **Revert** reloads the saved slices. Switching textures or closing with pending changes offers **Save**, **Discard** and **Cancel**.

### Playing a video

In either editor, select an entity and choose **Add Component → Rendering → Video Player**. Drag a video from **Project** onto **Video**, or use the picker. MP4 with H.264 video and AAC audio is the most portable choice. The platform decoder determines which files play.

- **Play On Awake** starts playback when the player becomes active in Play mode. Turn it off to display the first frame until native code starts playback.
- **Loop** restarts at the end. **Volume** runs from 0 to 1. **Playback Speed** runs from 0.25× to 4×. On native platforms the audio pitch changes with speed.
- **Render Target** defaults to **Auto**, which uses an existing **Image** first, then a **Sprite Renderer**. Choose either explicitly to restrict the output. **Target Entity** defaults to the player’s own entity. Assign another scene entity to display the video there.
- **Texture Only** exposes the runtime texture to native code without drawing it. To show a video on screen, add an Image or Sprite Renderer to the target and size it to the video’s aspect ratio.

The player temporarily covers the target’s texture with the full video frame. Stopping Play mode, removing the component, disabling its entity or changing targets reveals the original texture.

### Attaching scripts in the Inspector

Select an entity in **Entities**, then drag a C#, C++ or Bolt script from **Project** onto the **Inspector** to attach it. With several entities selected, each receives the scripts it does not already have. C# classes derived from `Component` can be added this way too.

Select the scene name at the top of **Entities** to inspect **Scene Systems**. Drop a C# or Bolt `SceneSystem` or a C++ source file containing `REGISTER_SCENE_SYSTEM` onto the Inspector. Each row lets you enable, disable or remove the system. Clicking empty space clears the selection.

The Inspector skips duplicates, global systems and declarations that do not match the selection. One undo reverses a whole drop. Save the scene to keep the registrations. The UI editor edits registrations with script execution disabled.

### Compiling and inspecting scripts

Choose **Tools > Recompile Scripts** or search for **Recompile Scripts** in the command palette. Under **Preferences > Scripting**, choose whether to recompile on file changes or before Play, exit Play when compilation begins, and reset registered state on Play.

On Windows the progress dialog shows elapsed time. The bar cycles while scripts compile because the compiler does not report a percentage. Game builds use the same dialog with the build stage and reported progress. Check **Log** for compiler diagnostics if compilation fails.

The Inspector refreshes after compilation. Expand a script or C# component to edit its exposed fields below the source filename. The default **Normal** view hides read-only and computed fields. Choose **Detailed** in the entity options to include them. Saving the scene stores edits per entity. A class with no exposed fields has no editable rows.

### Dragging from Entities

Hover over the pinned scene heading to see the scene name and total entity count, including children hidden by folding or search.

Drag a row by its name or icon. The accent line shows the insertion point and its indentation shows the destination depth. Drop on the middle of a highlighted parent to append a child. Drop on its lower edge while it is expanded to insert its first child. Drop on the upper edge of a row to insert a sibling before it.

To assign a reference, select the receiving entity first, then drag a different row onto the Inspector field. An entity field stores the scene reference. A typed component field accepts an entity that has that component. A mismatched drop leaves the old value intact.

In Edit Mode, drop a row in **Project** to create a prefab of the entity and its children. The grid uses the current folder. Dropping on a folder tile, folder tree row or breadcrumb targets that folder. Existing names get a numerical suffix. The scene hierarchy becomes a linked instance. Undo and redo in Project change the prefab file and its scene links together.

### Placing assets

Drag one or more files from **Project**. Drop on empty space in **Entities** or on the scene row to create scene roots. Drop on an entity row to create children of that entity. New entities start at the local origin and prefabs keep their authored placement. The editor selects the created entities together. One undo reverses the entire drop.

Drop in **Editor View** to place the roots at the pointer. The 2D view uses world XY after pan and zoom. In 3D, the editor uses the nearest visible mesh bounds under the pointer, then the ground plane. If neither is in front of the camera it uses a point ten units along the ray. Sprites and other 2D transforms use the XY plane.

| File | Result |
| --- | --- |
| Prefab | A linked instance with its children |
| Mesh | A 3D entity with a Mesh Renderer referencing the file |
| Image | A 2D sprite with the image's aspect ratio |
| Audio | An Audio Source with the clip assigned |
| C#, C++ or Bolt script | A Script component with the file's attachable scripts or managed components |
| Animation clip or controller | An Animator referencing the clip or controller |
| Font | A 2D Text Renderer using the font |
| Material | A Mesh Renderer or Sprite Renderer using the material |

The matching engine module must be enabled. Folders, scene and global systems, and files without an entity representation are skipped.

### 2D and 3D view

The button at the left of the Editor View's option pill shows the view's mode, **3D** or **2D**, and a click switches it, as the Funke editor's 2D/3D toggle does.

- **3D** is the free editor camera described above (orbit, fly, pan, zoom, the 3D picker, the ground grid and the Transform3D gizmo). Sprites and screen UI appear over the meshes on the XY plane at Z = 0. Click a sprite or an Image with a RectTransform to select it, press **F** to frame it, and drag the X or Y arrow or the XY square to move it. Rotation and scale use the same planar handles as in 2D. An image inside a world-space canvas moves in its canvas plane. Each drag is one undo step.
- **2D** looks straight at the XY plane through a `Camera2D` of the editor's own (a runtime entity like the 3D editor camera, hidden from the panels and never saved), with the background color of the scene's 2D camera. It draws the scene's 2D content (sprites, 2D meshes, text); 3D meshes show only in the 3D view. Right or middle drag pans, the wheel zooms around the pointer, F frames the selection (its Transform2D quads and its children's), a click selects the topmost entity under the pointer with the engine's 2D picker (`EntityPicker`, sprite alpha, UI first). The grid has 1, 2 or 5 times a power of ten units between its lines, at least 24 units apart on screen. The gizmo works on Transform2D entities: **Move** has the X and Y arrows and the XY square, **Rotate** the ring around Z, **Scale** the X and Y handles on the entity's own axes and the uniform center. Drags write the local position, rotation and scale through the parent's transform, so children follow; the [snap settings](#snap-settings) control movement, rotation and scale. A drag is one undo step with the Funke editor's own `TransformEditCommand` ("Move Red Box"). A prefab dropped from the Project panel lands at the pointer on the XY plane.

The mode is the Funke editor's: switching saves it to `project.json` (`editorView3D`), so both editors open the project in the same mode. A project that never switched follows its modules (only Funke.3D: 3D; only Funke.2D: 2D), and with both modules the scene decides: 3D when a Camera3D films it and it has no Camera2D, else 2D. With only one world module the button is disabled. Each mode keeps its own camera pose for each scene while the editor runs, also across Reload Scene and Reload App, so switching back returns to the same view. The grid switch (Grid and Axes) is kept per mode in the shared preferences, as `ShowGrid` of the Funke editor's `View2D` and `View3D` view settings.

#### Rect and rendering controls

Choose **Rect** or press **T** on a 2D transform. Drag a corner to resize both axes or the center of an edge to resize one. The opposite edge stays fixed. A Rect Transform changes its size and anchored position, respecting fill axes. An ordinary Transform 2D changes its scale and local position. Each drag is one undo step. With gizmos enabled, selected box, circle and polygon colliders show their outlines.

The rendering menu controls the editor camera independently of the Game View. Use it to toggle lighting, shadows, fog and skybox in 3D, scene effects, custom shaders, particles and UI. **Screen UI in Play Mode** controls the screen canvas in the 3D Editor View.

#### Snap settings

Open the arrow beside the grid in **Editor View**. Click the grid icon or the **Snap to grid** switch to toggle movement snapping. **Grid Size** sets the spacing in world units. Unlink X and Y to set different distances in 2D. Linking them copies X to Y. The 3D gizmo uses X for all three axes.

**Snap rotation** uses degrees. **Snap scale** uses a factor increment. Each has its own checkbox. Hold Ctrl to snap the current tool temporarily. Type a value and press Enter or drag its label horizontally to adjust it.

**UI alignment guides** match the edges and centers of a single screen UI rectangle to nearby rectangles in 2D. The threshold is in screen pixels and is shared with Preferences. Grid, rotation and scale settings are saved with the editor preferences.

#### Selection outlines

The Editor View traces selected meshes in orange using the same depth-tested silhouette pass as the original editor. Selecting a model root includes the visible meshes in its hierarchy. Hidden and disabled objects are skipped. The Game View receives no selection pass.

With **Gizmos** enabled, the 2D view traces sprite alpha, including interior holes. Point-filtered textures use pixel edges and filtered textures use interpolated contours. The outline follows rotation, scale, atlas slices, flips and the native-size pivot. The core and halo use the sprite outline colors from Preferences and keep their screen width while zooming. Unreadable or fully transparent textures use the sprite quad. Very complex contours are resampled to fit the gizmo budget.

Clicking a transparent area of an image lets you select an entity underneath. Framing and box selection use the displayed sprite size and pivot.

### Opening and reloading scenes

Double-click a scene in **Project** to open it. Opening the current scene again or pressing **Ctrl+R** reloads it from disk. The browser keeps its folder, selection, search, scroll position and tile size. Docked panels, tool settings, project windows and string table drafts stay open. Each scene keeps its own Editor View camera pose for the session.

The editor asks about unsaved scene changes first. Loading a scene clears entity selection and scene undo history. Asset undo history stays with the project.

### Reload App

**Application › Reload App** restarts the app in place, as the Funke editor's Reload App does (`Application::Reload`): unsaved scene changes are asked about first (Save, Don't Save, Cancel), then the engine shuts down and starts again on fresh layers. Packages load again, `project.json` is read again (into the same project object), the scene opens again from its file and a new shell is built. The window stays open, and the shell keeps the open scene, the selection (by persistent ID), the Editor View's mode and camera poses, the dock layout and theme (from their files) and the Project Settings, Editor Preferences, Build and Build Profiles windows that were open. The undo history starts empty. Reload App waits while a game build runs. In a scripted run, `--screenshot` and `--exit-after` keep counting from the first start.

### Undo

The Edit menu, command search and keyboard shortcuts use the same history. **Ctrl+Z** undoes a step. **Ctrl+Y** or **Ctrl+Shift+Z** redoes it. While typing, these shortcuts edit the text. Press Enter in the Inspector to commit the field and return the shortcuts to the scene. Saving or entering Play also finishes pending Inspector edits.

Each slider drag, axis scrub, color adjustment or eyedropper pick is one step. Editing several selected entities together creates a single step that restores each entity's own values. The scene uses the original editor's `UndoStack`, `InspectorEditCommand`, transform commands and `StructureEditCommand` for operations such as create, delete, duplicate, reparent, reorder, rename and component changes. Moving a top-level row is one step, even when its parent stays the same. Canvas edits also use scene history. Returning a field to its starting value within one gesture leaves redo available. The editor resolves surviving selections by persistent ID after rebuilding entities. Play suspends scene history until Stop restores the scene. If restoration fails, the editor blocks saving and starting Play again until you recover or reload the scene. Opening another scene clears scene history.

**Project** has a separate file history for creating, importing, copying, renaming, moving and deleting assets. It includes their `.meta` files. Select an entity or return to the Inspector or Editor View to use scene history again. An empty history never falls back to the other one. If a file changed externally, the editor reports the conflict and leaves the step available for retry.

Each successful undo or redo shows the action in a temporary snackbar above the view. In Liquid, the snackbar slides in as a glass pill.

### Play mode

**Play** snapshots the scene (a `StructureEditRecorder` over every root) and turns on simulation: physics (2D and, with the `Funke.Physics3D` module, 3D), animators, particles, audio and play-on-awake components run. Play runs the project's enabled script systems. Play waits for any pending compilation. If the last compilation failed, Play shows a reminder to fix all errors. See **Log** for details, then recompile successfully and press **Play** again. **Pause** and **Step** (one frame) work as in the editor. While playing, edits are allowed but are thrown away: **Stop** rebuilds every root as it was at Play, with the same persistent IDs, restores the selection and the undo history, and removes entities spawned meanwhile. Play switches to the Game View. Click the camera picture to give the game input focus. The editor maps mouse coordinates to the picture inside the letterbox and suspends game input while a menu, dialog or text field has focus. Click another panel to return control to the editor. Ctrl+P, Ctrl+K and Ctrl+F6 remain available while playing. A game request to quit stops Play and restores the edited scene.

New scenes and cameras follow the Editor View's 2D or 3D mode. The **Post Processing** switch previews the game camera's post-processing component on the editor camera.

### Launch Standalone

Click the arrow beside **Step** to start a separate instance of the game with the project’s startup scene and window settings. In edit mode, the editor saves pending scene edits first. During Play, the game uses the saved project and leaves the running editor simulation alone. The button is disabled during a game build.

The editor looks for `Funke-Runtime` in the sibling runtime directory and then beside the editor executable. If the player is missing, build the Runtime target in the same configuration as the editor.

### String Tables

Open **Tools › String Tables**. Choose a language file or use **+ Language** to enter a lowercase code such as `en` or `pt-br` and a display name. **Create** starts a draft. **Save** writes the JSON and reloads localization. The language selector stays locked while you have unsaved edits. **Reload** asks before discarding them. If a file changes externally, the editor protects your local changes and blocks overwriting the file.

Search keys and translations, or check **Missing only** to show keys that exist in another language but have no entry in this one. An empty value counts as present. Select a row to edit its multiline translation or add a new key with Enter. Rename and Delete affect the current language. The panel's Undo and Redo buttons step through saved table changes during the session.

### Profiler

Open **Tools › Profiler** or press **Ctrl+F6**. Start Play to collect samples. Pausing or stopping retains the graphs for inspection. Select a module group to view its history and current, average, minimum and maximum values. Disabling a module clears its samples. **Track in background** keeps sampling during Play when the tab is hidden. The editor saves this setting, the enabled modules, the sampling rate (1–1,000 Hz) and tracking span (8–16,384 samples) in the project.

**Loading capture** measures CPU wall time independently of Play. Start and stop capture with the checkbox, inspect phase counts, percentiles and budget overruns, and use **Copy CSV** to export the statistics. **Clear** resets the captured data.

### Animation

Double-click a clip in Project to open it directly. Right-click the **Events** row to add an event at the playhead or double-click the lane at a time. Drag markers to retime them. Right-click a marker to change its function, argument or time, or to delete it. Right-click a track to set a key value at the playhead. **Add Property** includes animatable fields of live C# script instances.

The **Animation** panel edits the `.anim` clips of the Animator on the selected entity (or its nearest ancestor with one), as the editor's Animation window (`Funke-Editor/src/Gui/AnimationWindow.cpp`) does. Without a selection it shows "Nothing selected"; on an entity without an Animator or without a clip, **Create Clip...** asks for a name, writes an empty clip next to the current clip (else to `Assets/Animations`), imports it and assigns it to the entity's Animator (adding one; a second clip turns the Animator's clip into an `.animctrl` controller with a state for each clip). That Animator change is an undo step of the scene.

The toolbar, from the left: **Record** (red circle, filled while recording), previous key, **Play** / Pause preview, next key, the playhead time ("0.00 s", type a time), "Frame N", the clip dropdown (the Animator's clip, or one entry per state of its controller, then **New Clip...**), **Dopesheet** / **Curves**, the clip's **Length**, **Samples** (frames per second of the key grid) and **Loop**.

- **Dopesheet**: **Add Property...** over the track list opens a menu of the Animator's entity and its children (by name path), their components and the properties the Animator can drive (`CollectAnimatableProperties`: numbers, bools, vectors and colors as one curve track per channel, keyed at the start and end with the current value; assets, text and enums as one discrete track). Tracks are grouped by entity and component, channels in x, y, z, w order with their axis color, each with its value at the playhead. The time ruler scrubs (frame-snapped; Shift does not snap). Keys are diamonds (discrete keys squares), the group rows show a summary of their tracks' keys. Click a key to choose it (Ctrl adds), drag chosen keys in time, drag over empty lanes to box-select, click empty lanes to move the playhead, double-click a lane to add a key there. A right click on a key: Smooth, Flat, Linear, Constant, Delete Keys; on a track: Add Key (K), Rotation Mode (rotation tracks), Remove Track; on a group: Remove Tracks. Delete removes the chosen keys while the panel has the focus (the last click was in it). Clicking a track's label chooses it (Ctrl adds); K keys the chosen tracks (all without a choice) at the playhead.
- **Curves**: the curves of the chosen numeric tracks (all of them without a choice) on the same time ruler, with a value grid. Click a key to choose it (Ctrl adds) and drag chosen keys in time and value; a single chosen Bezier key shows its tangent handles, dragged to shape the curve (both sides stay aligned unless Ctrl is held).
- **Zoom and pan**: Ctrl+wheel (or the wheel over the ruler or the curves) zooms the time axis, Shift+wheel pans the dopesheet or zooms the curve values, the middle button pans. F frames the clip, Space plays, comma and period step a frame, Home and End jump to the ends.
- **Preview**: while the panel is shown, the scene is posed at the playhead through the editor's `AnimationPreview` (compiled into the shell): `BeginFrame` writes the clip's values before the panels update, the views render the pose, and `EndFrame` puts the authored values back once the camera textures rendered, so saving, Play and structure undo steps (which settle the preview first) never see an animated value and the scene is not dirtied. **Play** loops the preview (or stops at the end); Animators with Apply In Edit Mode also play in edit mode, as in the editor.
- **Record**: while recording, edits of properties below the Animator, in the inspector or with the gizmo, become keys at the playhead (a property animated for the first time also keeps its old value at time 0), and the scene keeps its authored values. A gizmo drag is one undo step.
- **Saving and undo**: every edit is written to the `.anim` file at once (drags update the shared clip live and write it when let go) and is one step of the shell's undo history ("Move Keys in CrateBob"). Clip steps do not mark the scene unsaved, also when they are undone.

### Animator

Right-click a state and choose **Preview State** to preview it on the selected Animator without entering Play. **Stop Preview**, changing selection or leaving the panel stops the preview. Right-click the graph and choose **Add States From Model** to add the driven model's missing clips once. **Model Clip** is available for individual states and blend tree motions.

The **Animator** panel (Tools › Animator) edits the `.animctrl` controller of the Animator on the selected entity (or its nearest ancestor with one), as the editor's Animator window (`Funke-Editor/src/Gui/AnimatorWindow.cpp`) does, built from the kit's `NodeGraph`, `PropertyGrid`, `NavigationList` and `Splitter` in the shell's colors. Without a selection or an open controller it shows "No Animator Controller". On an Animator that plays a single clip (or an entity without an Animator), **Create Controller...** asks for a name and writes an `.animctrl` next to the Animator's clip (else to `Assets/Animations`) with a state for that clip, imports it and assigns it to the Animator (adding one); that Animator change is an undo step of the scene. A controller that does not parse shows "Controller could not be read".

Three resizable columns:

- **Parameters and layers** (left). The parameters as rows of a property grid: a Float or Int field (drag the name to scrub), a Bool checkbox or "Trigger", each the value when the Animator starts. **+ Add Parameter** (or the header's **...**) adds a Float, Int, Bool or Trigger; a right click on a row renames or deletes it. A rename follows into every condition, blend tree and layer weight that uses the parameter; a delete removes its conditions. Without parameters the list says how scripts set them. **Layers** below: Base Layer and the extra layers (at most four), **+** adds one, a click shows its state machine, a right click moves or deletes it.
- **Graph** (middle). A breadcrumb (entity / layer, the controller file at the right) over the layer's state machine on a grid: **Entry** (green), **Any State** (violet) and the states, each with its name and its motion below (clip, model clip, "Blend Tree · Speed · 3 motions" or "No motion"). The default state has a green bar on its left edge and a green arrow from Entry; transitions are curved arrows (both directions between two states bend apart, Any State's are violet). Click a state or an arrow to choose it (Ctrl adds states), drag states to move them (Entry and Any State too; positions are saved), drag empty space to box-select. The chosen or hovered node shows a round handle on its right edge: drag it onto a state to make a transition (from Entry: make that state the default). A right click on a state: **Make Transition** (then click the target; Escape cancels), **Set as Default State**, **Edit Clip**, **Delete State**; on Entry **Set Default State...**; on Any State **Make Transition**; on an arrow **Delete Transition**; on empty space **Create State**, **Create State From Clip** › the project's `.anim` clips, **Create Blend Tree** and **Frame All**. An `.anim` dragged from the Project panel onto the graph becomes a state there. A double click on a state opens its clip in the Animation panel (base layer clips of the selected Animator). The wheel zooms around the pointer, the middle button pans, F (or the Fit button) frames the layer; − / % / + at the bottom right zoom.
- **Details** (right), for what is chosen. A state: **Name**, **Motion** (Clip or Blend Tree), **Clip** (the kit's asset field: click the field to choose a clip or the circle to show it in Project, an `.anim` can be dropped on it; **Model Clip** chooses a clip from the driven rig), **Speed**, **Loop** (From Clip, Loop, Once), **Set as Default**, **Edit Clip**, its outgoing **Transitions** (click one to choose it; "None. Right-click the state > Make Transition, or drag its handle onto another state.") and **Delete State**. A blend tree: its **Parameter** (Float or Int) and one section per motion (**Clip**, **Threshold**, **Speed**, **...** › Remove Motion) with **+ Add Motion**. A transition ("Walk → Run"): **Has Exit Time**, **Exit Time** (in clip lengths), **Duration** (seconds), **To Self** for Any State's, then one section per condition titled with its test ("Speed > 0.50", "Jump is set") with **Parameter**, **Is** (Greater, Less, Equals, Not Equal for Int; Is True / Is False for Bool; Is Set for Trigger) and **Value**, **...** › Remove Condition; **+ Add Condition** and **Delete Transition**. A layer (with nothing chosen in its graph): **Name**, **Weight** (a slider), **Weight Param** (a Float parameter that sets it while playing), **Blending** (Override, Additive), its entity and bone masks (**...** › Add Entity Path..., Choose Bone, Add Bone..., Remove), **Move Up**, **Move Down**, **Delete Layer**. Entry and Any State explain themselves.
- **Saving and undo**: every edit is written to the `.animctrl` at once (drags and scrubs update the shared controller live and write it when let go) and is one step of the shell's undo history ("Make Transition in Crate"). Controller steps do not mark the scene unsaved.
- **Play mode**: while the scene plays and the Animator uses this controller, the breadcrumb shows "● Live", the current (and the next) state is outlined with its progress along the bottom edge, a running transition is drawn in the accent, layers show their live weight, a blend tree's motions their weights, and the parameter rows show the running Animator's values: changes there go to it only (Trigger rows set or reset the trigger).

### Project Settings and Preferences

**Project › Project Settings** opens the project's settings in an OS window of its own, as the editor does (a Funke.UI [OS window](../Packages/Funke-UI.md#os-windows)): a dark title bar with the Funke logo, the title and a close button (the window has no OS frame; the bar drags it, the edges resize it), **Search settings...**, the categories on the left with the editor's icons (Display, Graphics, Branding, Build, Editor, Systems, Physics, Multithreading) and on the right the chosen category's title, description and collapsible sections of rows: number fields, checkboxes, dropdowns, text, vectors and a color. The categories, sections and search keywords are the editor's; search keeps the categories and sections that match (by category, section, keyword or row name). An edit changes the loaded project at once, graphics rows also the running renderer (`RenderSettings::Apply`), and is saved to `project.json` a moment after the edit settles and when the window closes. The window follows the shell's theme (Dark, Light, Liquid glass) and UI scale. Manage build scenes and custom defines in **Project › Build**.

Under **Display > Window > Aspect Ratio**, choose **Free Aspect** to fill the game window or select a fixed ratio. The shipped game adds black bars when needed. The editor's Game View has a separate aspect selector.

Under **Branding**, use **Browse...** beside **App Icon > Icon Path** or **Splash Screen > Background Image** to search for a texture. You can also edit either path directly. Choose **None (Texture)** to restore the default app icon or use the splash background color. The app icon applies to the shipped game.

**Branding** also offers texture pickers for the splash logo, default cursor and interactive cursor. Set the cursor hotspots in pixels.

Under **Graphics › Fonts**, select the game's default font and up to 16 fallbacks. Selecting an existing fallback in another slot swaps the two. Choose **None (Font)** to remove a fallback or restore the default font. The editor's own font lives in Preferences.

Under **Physics › Physics Layers**, add or name layers. **Layer Collisions** shows one row of the collision matrix at a time. Choose the source layer and toggle the other layers it can collide with. Each change applies in both directions.

### Package Manager

**Project › Package Manager** opens the package catalog. Use **Git URL** and **Install** to add a remote package via HTTPS or SSH. Search by name, install or remove a direct project package, check dependency issues or install a package from a folder containing `funke-package.lua`. The editor updates the package lock after a package change. In **Platforms**, use **Remove** and confirm to uninstall a package from the user installation directory. Use **Refresh** after editing manifests on disk.

**Engine Modules** checks dependencies when enabling and disabling modules. Reload the editor for module changes to take effect. **Platforms** lists installed build support and accepts platform packages from a local folder. Check the target's toolchain requirements in **Build Profiles** before exporting.

### Editor Preferences

**Edit › Preferences... › All Preferences...** opens **Editor Preferences** the same way, with **Search preferences...** on top and the Funke editor's tabs as categories in the left list (Appearance, Gizmos, Scripting, Layouts, Behavior, Editor Camera), each with its sections, rows, descriptions and search keywords (`EditorPreferencesPanel.cpp`). Search shows the categories and sections that match.

The values are the Funke editor's own: they are read from and written to its `%LOCALAPPDATA%\Funke\Editor\EditorPreferences.json` with the same keys, so both editors share them. A save reads the file again and replaces only these keys; the rest (custom colors, view settings, toolbars, log lines) stays. While the Funke editor runs, its next save writes its own values back. `FUNKE_UIEDITOR_PREFERENCES=<file>` points this editor at another file for test runs. What only this editor has sits beside it: the Liquid theme choice and Editor View toolbar positions in `UIEditorPreferences.json` (the Funke editor keeps its last theme), layout presets in `%LOCALAPPDATA%\Funke\UIEditor\Layouts\<name>.layout`.

| Category | What this editor does with it |
|---|---|
| Appearance | **Editor theme** (Light, Dark, System, Liquid; each with its icon, a check on the chosen one; Custom shows while the Funke editor has a custom palette, drawn as Dark here) and **Text scale** apply at once. **Font** lists the default font and the project's font assets; the Funke editor uses it after a restart, this editor keeps the engine font. **Row size** scales the Entities rows, text and icons. |
| Gizmos | The seven 2D gizmo colors, including the collider, camera and sprite outline colors used by the Editor View. |
| Scripting | **Open scripts with** selects the installed editor for Project files and log source locations. **Re-detect** refreshes the list and keeps the selected executable if it is still available. Both editors share this choice. Both editors share the [script compilation settings](#compiling-and-inspecting-scripts). |
| Layouts | Each saved preset shows a miniature of its docked panels with the active Editor View and Game View panes in blue. Save the current dock layout under a name, Load or Delete (a second click confirms) a preset, Reset to default layout. Presets also show under **Edit › Layout**, whose **Manage layouts...** opens this category. The Funke editor's ImGui presets are a different format and stay apart. |
| Behavior | **Confirm before deleting entity / asset** ask before the Delete key or menu deletes (the `entity.delete` hook never asks). **Auto-save scenes** saves the edited scene every **Interval** seconds while it has unsaved changes, outside Play. UI alignment guides, file extensions, prefab auto-save and external scene reloads are stored for the Funke editor. |
| Editor Camera | All of it: Orbit, Fly or Auto (orbit with a selection, fly without) for right-mouse looking, move speed with distance scaling and Shift boost, Q / E along world or camera up, pan, look (with inversion) and zoom sensitivity, field of view. |

### Build and Build Profiles

**Project › Build** and **Project › Build Profiles…** open the editor's two build windows, each an OS window of its own like Project Settings. Both follow the shell's theme and UI scale. On projects without a BuildProfiles directory, opening either window or starting a command-line build creates Windows, Linux and macOS profiles. An existing empty directory stays empty.

**Build** has the Funke editor's Build panel layout:

- **Scenes in build**, on the left, lists every scene of the project. Each row has a drag grip, the build index, a checkbox that includes or excludes the scene, its name and a **Startup** badge on the first included scene. The list follows the scene files on disk: new scenes are added and deleted ones removed, as in the editor. Drag a row to move it. The other rows slide aside while the row follows the pointer. A right click on a row offers Include in build or Exclude from build, Set as startup scene, Move up and Move down. **Add Open Scene** adds the scene open in the shell, or includes it again if it is excluded. Each edit is saved to `project.json` (`buildScenes`, `startupScene`) at once.
- **Target**: **Active profile** shows a single checkmark beside the current choice. Selecting a profile closes the menu and updates the active badge in Build Profiles. Choosing `<none>` disables Build. When the Build window opens with no active profile, it selects the first available profile for the host desktop. **Manage...** opens Build Profiles. The active profile's **Platform** and **Rendering API** are shown, with a warning when the platform's package is not installed.
- **Settings**: **Configuration** (Debug, Development, Release; locked while the active profile sets one), the **Output directory** (type a path or choose **Browse...**), the project's custom **Defines** (type one, press **Add** or Enter, remove it with the x on its chip; the active profile's own defines are listed below) and **Open Project Settings**.
- **Build log**: the build's log lines while it runs and after it ends, warnings and errors in their colors.
- Footer: the status (Ready to build, the reason Build is disabled, the last result, or the stage with a progress bar while building) and **Build and Play** and **Build**.

The default output folder follows the profile's platform under `Builds/<Platform>`. A custom folder keeps its name when you switch profiles.

**Build** saves unsaved scene edits, then runs the editor's own build pipeline (`GameBuilder`, the same code as the Funke editor and `funke build`) on a worker thread. The shell and its windows keep working while it runs. A successful **Build** opens the output folder, and **Open Folder** in the footer opens it again. **Build and Play** starts the built game, or the Web preview for Web builds. Runs started by tests or agents (`--background`, an input script and the like) open neither Explorer nor a browser. A game they start gets `--background` and `--quit-at=6s`. Closing the Build window does not stop a build. Quitting the shell or opening another scene waits for the build to finish.

**Build Profiles** has the Funke editor's Build Profiles window layout. On the left is the list of profiles, each with its platform icon and an **Active** badge on the active one. The header has **+** (new, asks for a name), duplicate, rename (asks for the new name) and delete (asks first; the active profile cannot be deleted). A right click on a profile offers Set Active, Duplicate, Rename... and Delete..., and a second click on the same row sets it active. On the right are the profile's name and platform with **Set Active**, then collapsible sections:

| Section | Rows |
|---|---|
| Target Platform | A card for each platform (Android, iOS, Linux, macOS, visionOS, Web, Windows Desktop) with its icon and a **Not installed** badge when its platform package is missing, and the install hint for the chosen one |
| Platform Package | For package platforms: the package, its folder and the builder's requirement check (**Check Again**) |
| Platform Options | The builder's options (keystore, SDK paths, ...), saved as `platformOptions` |
| Rendering | Rendering API, limited to what the platform supports |
| Asset Packaging | Bundle Assets, Compress Bundles, Compression (LZ4, Zstandard) |
| Configuration & Testing | Include .NET Runtime and Trim .NET Runtime (desktop platforms), Configuration (Project Default, Debug, Development, Release), Defines, Stats Overlay, Log Overlay, Dev Console (Project Default, On, Off), Isolated Player Data |

Each change is written to the profile's `BuildProfiles/<name>.build` file at once. A file that was changed by another program since it was read is reloaded instead of overwritten, as in the editor. Changes made outside the window show within a second. The footer shows the last action's result, or the number of profiles and the active one.

## Build and run

```powershell
scripts\dev\Build.ps1 UIEditor
bin\Release-windows-x86_64\Funke-UIEditor\Funke-UIEditor.exe --project C:\path\to\MyGame --scene SampleScene
```

The build includes the Funke.UI native package (`Pkg.Funke.UI.Native`) and copies its DLL next to the exe. Windows only for now.

## Command line

For a single export, run the following from the editor's binary folder.

```powershell
.\Funke-UIEditor.exe --project="C:\Games\Example" --build --build-profile=Windows --build-output="C:\Games\Example\Builds\Windows"
```

The editor opens the startup scene, builds through the same game builder as the Build window, and exits with code 0 on success or 1 on build failure. It does not launch the game or open the output folder. The profile and output overrides apply only to this run.

| Flag | Meaning |
|---|---|
| `--project <dir>` | Project folder (with `project.json`). Without it, the working directory must contain a `project.json` |
| `--build` | Export once and exit |
| `--build-profile=<name>` | Choose an existing profile. Defaults to the active profile, then a host desktop profile |
| `--build-output=<path>` | Set the export directory for this run |
| `--scene <name>` | Scene to open. Default: the project's last opened scene, then its startup scene |
| `--background` | Open behind other windows and never take focus, as for the other apps |
| `--screenshot <path>` | Save a PNG of the window. Relative paths are relative to the working directory |
| `--screenshot-after <seconds>` | When to take it, counted from when the UI is up (default 2) |
| `--exit-after <seconds>` | Quit after this many seconds. With `--screenshot` and no `--exit-after`, the app quits half a second after the PNG is written |
| `--select <name>` | Test hook: select the entity with this name once the UI is up |

Both `--name value` and `--name=value` work. The engine's [scripted-run options](Testing.md#automated-test-runs) also apply: `--input-script`, `--screenshot-at`, `--screenshot-dir`, `--quit-at`, `--fixed-step` and `--mute`. An input script clicks the UI like a user does, for example `{ "at": "1.5s", "mouse": [0.05, 0.20], "button": "left" }` on an entity row. Its clock starts once the scenes have loaded.

Example of an automated check:

```powershell
Funke-UIEditor.exe --project <copy> --background --select Crate --screenshot shot.png --screenshot-after 3
```

## Architecture

- **Application.** `UIEditorApplication` is a `Funke::Application`, like the runtime player. It calls `SetIsPlaying(false)` before the scenes load and loads the project's scripts for inspection. Audio and 2D physics are started for Play mode. In edit mode the edited scene is not updated; Play sets `SetIsPlaying(true)` and the engine updates the scenes.
- **Two scenes.** The project scene loads first and is the active scene. A second, empty scene, `Funke UI Editor`, loads additively after it and holds the editor's Funke.UI document, created with `UI::Mount`. That scene draws after the edited scene, so the editor UI covers the window. The editor UI never becomes part of the edited scene.
- **Camera textures.** The Game View prefers an enabled main 3D camera, then a main 2D camera. `CameraTextures::AcquirePreview` renders the camera and its scene's screen UI without changing the camera's authored output. The Editor View uses a separate free camera. Each view displays its texture in an `Image` widget. Both textures are resized to the pixels their widget covers, and their IDs stay the same when the size changes. The editor camera is a runtime entity in the edited scene. It copies the main camera's sky and settings, is never marked as a scene edit, and is hidden from the panels.
- **Input.** `UIEditorLayer` sends main-window input to the editor document once per frame in edit mode, Play and Pause. It disables `UIFocusSystem` on the editor UI scene so the game viewport cannot block toolbar input. The game scene keeps its own input system.
- **Package loading.** The exe links `Pkg.Funke.UI.Native.lib` and registers the package as a linked package (`StaticPackages::Register`) before the engine starts. `PackageHost` runs `FunkePackage_OnLoad` once and skips Funke.UI's DLL candidates (the engine build folder and the project's package build). That way only one copy of the package is loaded, the one the shell is linked to.
- **Scaling.** The document uses `ScaleMode::Display`, so layout units are logical pixels and the shell keeps its size on high-DPI monitors.

### Code

| File | Role |
|---|---|
| `Funke-UIEditor/src/UIEditorApplication.cpp` | Command line, project load, package registration, scene setup |
| `Funke-UIEditor/src/UIEditorLayer.*` | Startup once both scenes loaded, input to the document, event dispatch, `--screenshot`/`--exit-after`/`--select` |
| `Funke-UIEditor/src/EditorContext.*` | What panels share (below) |
| `Funke-UIEditor/src/EditorShell.hpp` | Interface the editor UI implements: `Initialize`, `OnSceneLoaded`, `Update`, `OnEvent`, `AfterEvents`, `Shutdown` |
| `Funke-UIEditor/src/Shell.cpp` | Menus, toolbar, dock, status bar, shortcuts, layout file, theme, test hooks |
| `Funke-UIEditor/src/BuildWindow.*` | Build and Build Profiles windows: the scene list with live drag reordering, the target and settings, the build job (`GameBuilder` on a worker thread, its log and progress), the profiles and their `.build` files; the window frame, dialogs and context menu both share |
| `Funke-Editor/src/Build/*`, `Funke-Editor/src/Editor/BuildAssetPruning.cpp`, `PlatformBuilder.cpp`, `FunkePackageInstaller.cpp`, `PackageUpdateTransaction.cpp` | The editor's UI-free build pipeline, compiled into the shell as Funke-CLI does (the shell links Funke-Tooling for it) |
| `Funke-UIEditor/src/SettingsWindow.*` | Project Settings and Editor Preferences windows: the settings as categories, sections and rows (read, write and keywords per row) over the kit's `NavigationList`, `SearchField` and `PropertyGrid`; the Layouts presets list |
| `Funke-UIEditor/src/Preferences.*` | The editor preferences shared with the Funke editor (`EditorPreferences.json`), this editor's own ones and its layout presets |
| `Funke-UIEditor/src/Panels.hpp`, `PanelUtil.cpp` | The panel interface, key ranges and shared helpers (entity keys, icons) |
| `Funke-UIEditor/src/EditorIcons.*` | The editor's PNG icons as kit image icons, sized to the UI scale; picture thumbnails |
| `Funke-UIEditor/src/Gizmo.*` | Gizmo math: projection, handle shapes as path data, picking, drag math, the ground grid (tested in `Tests/Funke-Editor-Tests/src/UIEditorTests.cpp`) |
| `Funke-UIEditor/src/EditorCommands.hpp` | Undo steps of several commands under one label |
| `Funke-Editor/src/Undo/*` | The editor's undo commands, compiled into the shell |
| `Funke-UIEditor/src/HierarchyPanel.cpp`, `InspectorPanel.cpp`, `ViewportPanel.cpp`, `ProjectPanel.cpp`, `LogPanel.cpp`, `AnimationPanel.cpp`, `AnimatorPanel.cpp`, `ProfilerPanel.cpp`, `StringTablesPanel.cpp` | One file per panel |
| `Funke-Editor/src/Editor/AnimationPreview.cpp`, `Gui/AnimationKeySelection.hpp` | The editor's clip preview, record-mode change detection and key selection, compiled into the shell |

`EditorContext` gives the panels:

- `GetEditedScene()`, `GetUIScene()` and `GetDocument()`,
- `GetPaths()`: the project root, its Assets folder, `project.json`, and the scene's name and file,
- `GetGameView()` and `GetEditorView()`: a `ViewTexture` with the camera, the texture ID and its size,
- `ResizeGameView(w, h)`, `ResizeEditorView(w, h)` and `FitViewToWidget(gameView, key)`,
- `IsEditorOnly(entity)`: true for the editor's own entities (its 3D and 2D cameras), which panels hide,
- `IsEditorView2D()`, `SetEditorView2D(on)`, `CanSwitchEditorView()` and `GetViewPose()`: the Editor View's mode and the open scene's camera poses (see [2D and 3D view](#2d-and-3d-view)),
- `GetSelection()` (the primary entity), `GetSelectedEntities()`, `Select(entity)`, `SetSelection(entities, primary)` and `GetSelectionRevision()`,
- `GetSceneRevision()`, `MarkSceneChanged()` (also marks the scene unsaved) and `NotifySceneChanged()` (refresh only),
- `IsDirty()`, `SaveScene()` and `SaveSceneAs(path)`,
- `Record(command)`, `RecordStructure(label, roots, edit)`, `Undo()`, `Redo()`, `UndoLabel()`, `RedoLabel()`,
- `IsPlaying()`, `IsPaused()`, `StartPlay()`, `StopPlay()`, `SetPaused(paused)` and `Step()`,
- `GetDraggedAsset()` returns the file under the pointer and `GetDraggedAssets()` returns all dragged Project files as absolute paths,
- `RequestSceneLoad(name)`: the host replaces the edited scene and rebinds the panels while keeping the shell and UI document mounted,
- `RequestAppReload()`: the host keeps what survives in `UIEditor::GetReloadState()` and calls `Application::Reload` (see [Reload App](#reload-app)),
- `GetLogs()`: a thread-safe buffer of the engine's log lines (`Snapshot`, `GetCounts`, `GetRevision`, `Clear`), filled from `Log::OnLog` from startup on,
- `GetFps()`, `GetFrameMs()` and `GetUIScale()`: window pixels per layout unit,
- `GetAnimationPreview()` and `SettlePreview()`: the editor's `AnimationPreview` (see [Animation](#animation)); `Record(command, false)` records a step that changes only an asset file, such as a clip edit, so the scene stays saved (also when it is undone).

## Test hooks

Input scripts can click, drag, scroll and type into the shell. For what they cannot reach, the shell registers the console command `uied`, which a script's `command` step runs:

| Command | Does |
|---|---|
| `uied parts` | Logs named parts (menu titles, tabs, rows, inspector fields, tiles) with their centers as window fractions, for writing input scripts |
| `uied select <name>` | Selects an entity |
| `uied panel <key>` | Shows a panel: `Entities`, `EditorView`, `GameView`, `Inspector`, `Project`, `Animation`, `Animator`, `Log`, `Profiler`, `StringTables` |
| `uied window.profiler`, `uied window.strings` | Toggle Profiler or show String Tables |
| `uied layout` | Logs the dock layout text |
| `uied theme dark\|light\|liquid` | Switches the theme (and saves it, as the menu does) |
| `uied scale <percent>` | Sets the UI scale |
| `uied vsync on\|off` | Turns VSync and the 144 FPS cap on or off, for frame-time measurements |
| `uied fps` | Logs the frame rate, frame time and theme |
| `uied menu <index>` | Opens a menu of the menu bar |
| `uied inspector.set <Component>.<Field> <value>` | Sets a property of the selection through its descriptor, as one undo step (vectors as `1,2,3`) |
| `uied inspector.add <Component>`, `uied inspector.addmenu`, `uied inspector.search <text>` | Adds a component to the selection; opens the Add Component popup; filters it |
| `uied prefab.open <path>`, `uied prefab.close` | Open a prefab by file path or return to the scene. `uied scene.save` saves the active editing target. |
| `uied scene.save`, `uied scene.saveas <name>`, `uied scene.new <name>`, `uied scene.open <name>` | Scene files |
| `uied undo`, `uied redo` | Undo and redo |
| `uied scripts.compile` | Recompiles and reloads the project scripts |
| `uied play`, `uied stop`, `uied pause`, `uied step` | Play mode |
| `uied dialog <button>`, `uied dialog.text <text>` | Presses a button of the open dialog (0 is the first), sets its text field |
| `uied entity.create <item>`, `entity.copy`, `entity.paste`, `entity.duplicate`, `entity.prefab`, `entity.hide <name>` | Create menu item (such as `Point Light`), clipboard, duplicate, save as prefab, the eye |
| `uied view.tool move\|rotate\|scale\|rect`, `uied view.handles` | Picks the gizmo; logs where its handles are, as window fractions, for scripted drags |
| `uied project.newfolder`, `project.select <name>`, `project.rename`, `project.delete` | Project panel file actions |
| `uied view.orbit <yaw> <pitch>`, `uied view.zoom <factor>`, `uied view.frame` | Moves the Editor View camera (in 2D `view.zoom` scales the visible height and `view.orbit` does nothing) |
| `uied view.mode 2d\|3d\|toggle`, `uied view.pan <x> <y>`, `uied view.pose` | Switches the Editor View's mode (saved to `project.json` as the button does); pans the 2D view by world units; logs both modes' camera poses |
| `uied app.reload` | Application › Reload App (asks about unsaved changes first; answer with `uied dialog <button>`) |
| `uied log.filter <text>`, `uied project.open <Assets/path>`, `uied project.refresh` | Filters the log, shows a folder, rescans |
| `uied widget <key>` | Logs a widget's kind, colors and options |
| `uied window.sprite`, `uied sprite.shot <path>` | Opens the Sprite Editor for the selected texture and captures its window, respectively |
| `uied window.projectsettings`, `uied window.preferences`, `uied window.packages` | Opens Project Settings, Preferences or Package Manager |
| `uied window.build`, `uied window.buildprofiles` | Opens Build or Build Profiles |
| `uied build.<command> [profiles] ...` | Drives the Build window (or Build Profiles with `profiles` first). Both windows: `open`, `close`, `parts` (named parts as window fractions: `button:<text>`, `menu:<text>` for open menu entries, `row:<label>`, `scene:<index or name>`, `check:<index>`, `profile:<name>`, `tile:<platform>`, `section:<title>`), `click <part>`, `rclick <part>` (a right click, for the context menus), `type <text>`, `shot <path>`, `menu.items`, `menu.choose <index>`, `dialog <button>`, `dialog.text <text>`. Build: `run`, `play` (Build, Build and Play), `status`, `scenes`, `scene.enable <name> 0\|1`, `scene.startup <name>`, `scene.addopen`, `scene.menu <index>`, `drag <from> <to>` (a pointer drag of a row onto another row's place), `drag.hold <from> <to>` and `release`, `define.add <name>`, `define.remove <name>`, `set Configuration\|Output directory\|Active profile=<value>`. Profiles: `list`, `select <name>`, `new <name>`, `duplicate`, `rename <name>`, `delete` (opens the confirmation), `active`, `platform <name>`, `menu`, `set <label>=<value>`, `get <label>`. `uied build.job` logs the build job: running, succeeded or failed, its stage and the executable |
| `uied settings.<command> [preferences\|packages] ...` | Drives Project Settings, Editor Preferences or Package Manager: `layout save\|load\|delete <name>` and `layout reset` (the Layouts buttons; delete twice as the button), `parts` (named parts as window fractions), `click category:<Name>\|row:<Label>\|search\|close` (a move, press and release queued as SDL events of that window, a frame apart), `type <text>` (an SDL text event for its focused field), `field`, `search <text>`, `category <Name>`, `set <Label>=<value>`, `get <Label>`, `hittest <x> <y>` (what the title bar hit test answers), `shot <path>` (a PNG of that window), `close` |
| `uied hit <x> <y> [menu]` | Logs the widgets under a point (window fractions), front first; `menu` right-clicks there |
| `uied entity.menu`, `uied project.menu`, `uied project.itemmenu`, `uied log.rowmenu`, `uied log.more`, `uied view.rendering`, `uied view.snapmenu`, `uied inspector.menu <Component>` | Opens that context menu |
| `uied inspector.move <Component> <Target>` | Moves a component to the target's place, as a grip drag does |
| `uied inspector.addexpand <Category>`, `uied inspector.addfirst` | Opens a category of the Add Component popup; adds its first match |
| `uied view.draw default\|triangle\|mixed` | Selects the editor camera draw mode, shared between 2D and 3D views |
| `uied view.toolbar.reset` | Restore both Editor View toolbars to their original corners |
| `uied view.tool select`, `uied view.grid\|gizmos\|snap\|local`, `uied game.stats\|logs\|vsync` | Editor View tool and toggles, Game View toggles |
| `uied anim.time <s>`, `anim.play`, `anim.pause`, `anim.record on\|off`, `anim.mode dopesheet\|curves`, `anim.frame` | Animation panel: playhead, preview, record mode, view |
| `uied window.state`, `uied project.sprites <file>`, `uied inspector.edit <field>` | Reports whether the main window is maximized, toggles sprite expansion or opens a composite field editor |
| `uied anim.event`, `uied animator.preview <index>`, `uied animator.stoppreview` | Adds an event at the playhead or starts and stops an Animator state preview |
| `uied anim.addmenu`, `anim.addprop <Component>.<Property> [path]`, `anim.newclip <name>`, `anim.clip <index>` | Add Property menu, a property's tracks by serialized names (`Transform3D.Position`), a new clip, a clip of the dropdown |
| `uied anim.key`, `anim.selectall`, `anim.selectkey <track> <key>`, `anim.selecttrack <track>`, `anim.move <s>`, `anim.deletekeys`, `anim.interp smooth\|flat\|linear\|constant`, `anim.length <s>`, `anim.samples <n>`, `anim.loop on\|off` | Keys and clip settings, each one undo step |
| `uied anim.keys` | Logs where every key (and in Curves the chosen key's handles) is drawn, as window fractions, for scripted clicks and drags |
| `uied anim.openclip <guid>`, `uied animator.open <guid>` | Opens an animation clip or controller from its asset ID |
| `uied view.preview <path>`, `uied view.back` | Opens a model or material preview or returns to the scene |
| `uied animator.create [name]`, `animator.addparam float\|int\|bool\|trigger [name]`, `animator.renameparam <index> <name>`, `animator.deleteparam <index>`, `animator.addlayer`, `animator.layer <index>` | Animator panel: a controller for the selection (without a name: the dialog), parameters, layers |
| `uied animator.addstate <name> [clip stem]`, `animator.connect <from>\|<to>`, `animator.makefrom <state>`, `animator.default <state>`, `animator.move <state>\|<x> <y>`, `animator.select <state>` (`Entry`, `Any State`; another name clears), `animator.selecttransition <index>`, `animator.addcondition`, `animator.addmotion`, `animator.deleteselection`, `animator.frame` | States and transitions, each edit one undo step |
| `uied animator.set <Label>=<value>`, `animator.param <Name>=<value>` | Sets a row of the details (`Section/Label` picks a section by the start of its title; choices by their text) or a parameter row, as one edit |
| `uied animator.nodes` | Logs where every node, its connect handle and every arrow's middle are drawn, as window fractions, for scripted clicks and drags |

Drags in input scripts need small steps (a mouse move every frame or two) for the dock to see them as drags.

The `--screenshot` flag and input-script `screenshot` steps capture the main window only; `uied settings.shot <path>` captures a settings window and `uied build.shot [profiles] <path>` a build window.

## Asset and property editing

- Expand a sliced texture in Project to see its individual sprite thumbnails. Drag a sprite into a compatible texture field or onto the scene. The texture picker also lists the slices when the field can store a sprite name.
- Select a Markdown file for a formatted preview with local images and web links. A material offers a shader reference, declared custom properties and **Reset Properties**. Storage resources are assigned by scripts.
- Choose **Edit** on a collection for entry actions. Dictionary keys must be unique. For a curve, drag a point or its tangent handles and use the controls below the graph to add, delete, copy, paste or reset keys.
- Under **Physics Layers**, choose a non-default layer before moving or deleting it. Open scenes follow the new indices. Closed scenes and prefab files retain their stored indices.

## Limits

- The ground grid is an overlay without depth.
- Reload App grows the process's working set by a few MiB per reload at first (about 131 to 180 MiB over eight reloads in the test project, flattening out); the cause was not found.
- Rename and delete in the Project panel do not update references in scenes or prefabs; a deleted asset shows as missing.
- A package that supplies only a custom ImGui inspector needs native property descriptors for UIEditor.
- Input scripts cannot type text (`uied dialog.text`, `uied inspector.search` stand in), and their `quit` asks about unsaved changes like a real quit (answer with `uied dialog 1`), while `--exit-after` quits without asking.
- The runtime has no sub-state machines. Parallel transitions are separated visually but have no labels.
- The engine's `ScreenInput` has no secondary mouse button, so documents fed through it never report `ContextMenu`. The shell turns a right click into that event for the control under the pointer itself.

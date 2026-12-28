# Funke Editor (`Funke-Editor`)

`Funke-Editor` is the editor that the Launcher and `funke open` open on Windows, macOS and Linux. Its source is in `Funke-UIEditor/`. It replaces the earlier ImGui editor of the same name, which was removed in December 2026.

It is a C++ application that draws its whole interface with the [Funke.UI](../Packages/Funke-UI.md) package. The UI is native C++. Projects with C# enabled use the .NET scripting host to compile scripts and load their field definitions. It opens a project and one scene, shows it through camera textures, and the panels read and edit the live scene.

The shell supports scene editing, saving, undo, transform gizmos and Play mode. See [Limits](#limits) for what it does not do. The [Editor](Editor.md) page is a shorter tour of the main workflows.

The shell uses the controls of the Funke.UI [C++ control kit](../Packages/Funke-UI.md#c-control-kit) with their own shapes and fonts, in the Funke editor's colors, at a desktop editor's density: compact rows, slim bars and 14 to 15-unit text.

## Themes and size

**Edit > Preferences... > Theme** (or the Editor theme in [Editor Preferences](#editor-preferences)) switches between the themes, each the Funke editor's own colors; **System** follows the OS's light or dark appearance (checked every two seconds):

| Theme | Palette | Look |
|---|---|---|
| **Light** | `Kit::Palette::FunkeEditorLight()` | Light grey panels on a slightly darker frame, white fields and popups, blue accent |
| **Dark** | `Kit::Palette::FunkeEditorDark()` | Cool dark grey panels on a darker frame, recessed fields, blue accent (the default) |
| **Liquid** | `Kit::Palette::FunkeEditorLiquid()` | Funke.UI's own [liquid glass](../Packages/Funke-UI.md#glass), as on the showcase's Liquid glass screen: clear frosted panels, menus and floating windows over a deep violet-to-navy backdrop with soft light, and every control made of glass (buttons, fields, dropdowns, toggles, sliders, checkboxes, tab, selection and menu pills) with white text, the renderer's light rim and no outlines; knobs and pills turn to lenses while held |

At 100% the editor uses the operating system's display scale directly. Very narrow Inspector panels place vector labels above their fields. In a narrow Log panel the **...** menu provides the filters and toggles that no longer fit.

**Edit > Preferences... > Text Scale** (75 to 200 %) makes the whole interface smaller or larger on top of the display scale. Both are [editor preferences](#editor-preferences); `<project>/.funke/ui-editor-settings.txt` is no longer read. The `uied theme` and `uied scale` test hooks change only the running session.

Liquid draws each panel group, docking target, floating window, open menu and bar floating over a view as frosted glass. Hovering a docking target increases its refraction and tints it blue. `Kit::Liquefy` then turns every control of the built tree into clear liquid glass: the panels under them are already frosted, so the controls only bend what is behind and skip the second blur. The menu, tool and status bars are clear, so their titles and buttons float on the backdrop. On the test machine (1600 × 900 window, the Factorio example's scene, frame cap lifted with `uied vsync off`, alternating samples) a frame took about 1.1 ms in Dark and 1.4 ms in Liquid.

## Icons

The shell shows the Funke editor's own icons, the PNGs in `FunkeAssets/Textures/Editor/<group>/<name>/<name>_<size>.png`:

| Where | Icons |
|---|---|
| Panel tabs | Entities `ui_entities`, Editor View `entity`, Game View `gamepad`, Inspector `ui_inspector`, Project `ui_folder`, Animation `ui_animation`, Animator `ui_animator`, Log `terminal`, Profiler `ui_profiler`, String Tables `translate` |
| Menus | About `info`, Quit `ui_quit`, Open Project Folder `open_folder`, Open Assets Folder `ui_folder`, Reload Scene `reset`, Save Scene `save`, Undo `undo`, Redo `redo`, Create Empty Entity `plus`, Rename `pen`, Duplicate `copy`, Delete `delete`, Frame Selected `zoom_in`, Panels `ui_layout`, Reset Layout `reset`, Theme `theme_dark` / `theme_light`, UI Scale `zoom_in`; the Funke logo (`icon_128.png`) at the left of the menu bar |
| Toolbar | `play` (`stop` while playing), `pause`, `step_forward`, `launch_standalone` |
| Entities rows and the **+** button | Scene headers use `file_scene`. Prefab instances, cameras, lights and audio sources keep their own icons. Other entities use the outlined cube (`entity`). Missing prefabs use a red puzzle outline. **+** uses `plus`. |
| Inspector and Add Component | Both use the [component outlines](Interface-Icons.md) for all component types. The Inspector header shows the selected entity’s dominant component or prefab status. |
| Project | Folders `open_folder`; files by extension: `file_scene`, `file_cs`, `file_cpp`, `file_header`, `file_bolt`, `file_prefab`, `file_model`, `file_dataasset`, `file_anim`, `file_shader` (also `.wgsl`), `file_material`, `file_json`, `file_xml`, `file_bin`, `folder_zip`, `file_markdown`, `file_txt`, `file_audio`, `file_video` (including `.mp4`, `.mov` and `.webm`), `file_font`, else `file_fallback`; images `image`; refresh `reset`, Show in Explorer `ui_folder` |
| Log | Levels `info`, `warning`, `error` (rows and toggles) |
| Editor View toolbar | Move `translate`, Rotate `rotation`, Scale `scale`, Grid `grid`, Frame `zoom_in`, reset view `reset` |
| Entities eye | `eye_open` and `eye_closed` at the right edge of a row |
| Status bar | `ui_scene_file`; messages `info`, `warning`, `error` |

Both editors tint the component outlines by category. Cameras and renderers use cyan, lights use yellow, physics uses green, audio uses orange, scripts use purple and UI controls use teal. Files, log levels and folders retain their original colors. The editor uses an exact-size PNG when available or downsamples a higher-resolution source to the nearest physical pixel size. The UI kit aligns these icons to whole screen pixels after display scaling. The Entities panel refreshes its icons when the display scale or row size changes. A missing PNG is reported once in the log and falls back to the kit's vector icon. The code is in `Funke-UIEditor/src/EditorIcons.*` (loading) and `PanelUtil.cpp` (which icon for which entity, component and file).

## Panels

The window has a menu bar, a toolbar with Play, Pause and Step as one group and **Launch Standalone** beside it, the dockable panels and a status bar. The Play triangle is green; while the game runs the button is filled and becomes Stop. Hover over a toolbar button for 0.6 seconds to see its action and any shortcut. Play and Pause change their hints to Stop and Continue during playback and pause respectively. The fourth button starts an independent game process. Hover over an assigned asset field in the Inspector to read its path.

Drag a tab along its strip to reorder it in a docked or floating group. Neighboring tabs slide aside to preview the order. Release to keep it or press **Escape** to cancel. Pull a tab out of the strip to detach it. Drop it on the left or right half of another tab to insert it before or after that tab, or on the free end of the strip to append it. Docking icons preview other destinations. The center joins a group, the sides split it and the outer icons dock along the window edge. Releasing over the panel body away from the icons leaves the panel floating. The arrangement is kept in `<project>/.funke/ui-editor-layout.txt`. Test and agent runs (`--background` and the other automation flags) use a copy, so they never change it. **Edit › Layout › Default** restores the default layout. The same menu focuses **Entities**, **Project**, **Inspector**, **Editor View** and **Game View**. These five panels can move and float, and stay open in every layout. Loading an older preset restores any missing essential panels.

When a panel is too narrow for its tabs, the unselected tabs lose their close buttons and shorten their titles, then show only their icons. Hover over a tab for its full name. Tabs that still do not fit move behind the button at the end of the strip. It shows how many are hidden, such as **+2**, and lists every tab of the group.

Right-click a tab and choose **Open in New Window** to move its panel to another monitor. You can also drag a tab outside the main window. **Float** keeps it inside the editor. Choose **Dock back** or close the native window to return the panel. The editor remembers window positions in `<project>/.funke/ui-editor-windows.txt`. Game View docks back when Play starts so the main window can capture game input.

| Panel | What works |
|---|---|
| **Entities** | The scene name and its colored Project file icon stay fixed above the scrolling entity list. Entities appear in scene order with their real parents and children, the editor's icon for each entity (see [Icons](#icons)), dimmed when disabled, in compact 24-unit rows. A thin vertical line per level shows how deep a row sits. **Search entities...**; **+** and a right click on empty space open the editor's create menu: Create (Empty) (Shift+C), Create (Entity), **2D Entity** › Sprite (Square, Circle, 9Sliced, Pixel, Icon), Physics (Dynamic, Kinematic, Static Body), Particle System (with the Funke.2D module), **3D Entity** › the engine's 3D presets (Empty 3D, Cube, Sphere, Plane, Cylinder, Camera 3D, lights, Particle System 3D) and package presets, **UI** › Panel, Image, Text, Button, Slider, Progress Bar, Circular Slider, Scrollbar, Scroll View, Input Field, Dropdown, Toggle, Horizontal/Vertical/Grid Layout, then Camera, **Light** and Audio Source. **Light** groups Directional Light, Point Light and Spot Light from Funke.3D with Light 2D, Ambient Light 2D and Shadow Occluder 2D from Funke.Lighting2D. In projects with Funke.2D active and no 2D lighting presets, **Get 2D Lights...** opens Package Manager. Click, Ctrl and Shift selection is shared with the other panels. Click empty space below the rows to deselect all entities, even when a search hides the selected rows. Drag a 2D or 3D entity onto another row or back to the scene root to keep its world position, rotation and scale. The Inspector shows the new local values. Undo and redo restore the parent and local transform together. If the move requires 3D shear or division by zero, the editor warns you and leaves the entity in place. Use F2 to rename, Delete to remove, Ctrl+D to duplicate, or Ctrl+X, Ctrl+C and Ctrl+V to cut, copy and paste. Double-click to frame the entity in the Editor View. A row's right-click menu is the editor's: the create entries (as children of the row), then Delete, Cut, Duplicate, Rename; the shell adds Copy, Paste, Frame in Editor View, Save as Prefab (`Assets/Prefabs/<name>.prefab`) and Hide/Show in Editor View (the editor's `EditorHiddenTag`, not saved; a hidden entity shows a closed eye that shows it again). The editor's own camera is hidden |
| **Inspector** | The editor's entity header: type icon, enabled tick, the name across and the options button (Static; Component View Normal or Detailed). Then one section per component, built from the engine's property descriptors, each header with its chevron, icon, bold title, a grip (⠿) and **...**. Floats, ints, bools, strings, vectors, colors (open the swatch and choose **Pick** to sample RGB anywhere in the same window, keeping alpha, or press Escape to cancel), enums, sliders for compact ranges, full-width number fields for large ranges, asset and entity references (the picker lists matching assets or scene entities) and read-only rows. [Lists](#lists-in-the-inspector) show each entry as a row. Use **Edit** for nested lists and dictionaries. [Graph fields](#graph-fields) show their curves inline. **Flags** changes one bit across the selection while preserving the other declared bits. Edits go through the descriptor's `Set` and show in the views at once; each edit gesture (a scrub, a typed value, a checkbox) is one undo step. With several entities selected it shows the components all of them have and names the others above **Add Component** ("Hidden: Sprite Renderer - not on all selected"). It marks differing values with "—", and an edit applies to all of them (a vector edit only on the axis that changed). **Reorder** individual C#, C++ and Bolt scripts, managed components and built-in components by dragging the dotted grip onto another header or choosing **Move Up** or **Move Down** in its menu. Transforms stay on top. Changing the Inspector order leaves script execution order unchanged. The order is the editor's `ComponentOrderComponent` (`"ComponentOrder"` in the scene file), so it saves with the scene; each move is one undo step ("Reorder Components"). The component menu (**...** or a right click on the header) is the editor's: Move Up, Move Down, Copy Component, Paste Component, Restore Defaults, Remove Component. Double-click the filename on the **Script** row of a C#, C++ or Bolt script or project component to open its source in the configured external editor. Scene systems also show filename buttons. A single click leaves the file closed. **Unavailable** means the editor could not locate a unique source file. **Add Component**, centered under the last component, opens a movable window. Drag the rounded grip at the top to reposition it, just as in the color picker. **Search components...** filters a tree of categories (General, Rendering, Physics, Audio, then UI, 3D, Animation and the others the registry has, Native Components for C# and Bolt structs, Components (C#), Scripts and one category per package with scripts) that open with their chevrons; typing lists the matches of every category, Enter adds the first one. Components already on the entity or in conflict with one are disabled. The Scripts category lists project scripts and components. The Inspector also checks C# source files for new classes awaiting compilation. Adding a script or component creates its own section and can be undone. You can also drop a script from **Project** onto a row in **Entities**. In Play, script fields follow the running game, and fields with `[EnabledIf]` turn on and off as their condition changes. 64-bit integers and doubles keep every digit. Click an asset field to open its searchable picker, even when a value is already assigned. Textures, prefabs, materials and meshes show a thumbnail beside the filename and project-relative path. A file icon appears while the preview loads or if none is available. Right-click an editable asset or entity field and choose **Clear** to remove the reference from the selected entities. Undo restores those references. Clearing leaves the file in Project. Animator clip fields also offer **Clear**. The editor font field in Preferences offers **Restore Default Font**. Search by name or path, toggle built-in assets with the eye, and choose **None** to clear the field. The circle selects the assigned file in Project and scrolls it into view. It never opens a picker. Asset and entity reference rows take a file dragged from the Project panel when it is an asset of the row's kind (prefabs on entity rows) |
| **Editor View** | The scene through the editor camera, sized to the panel, with a ground grid. Drag the rounded handle above either toolbar and release near the top or bottom of the picture. The editor remembers the edge and horizontal position for both 2D and 3D. Use **Reset Editor View Toolbar** in command search to restore the default positions. The top left toolbar contains **Select** (pointer, Q: no gizmo), **Move**, **Rotate**, **Scale** (W, E, R) and **Rect** (T); at the top right **3D** / **2D** (see [2D and 3D view](#2d-and-3d-view)), one draw mode dropdown with icons for **Default** (shaded), **Triangle** (wireframe) and **Mixed** (shaded with edges). Draw mode also appears in command search and affects only the editor camera. The remaining controls are the rendering settings (Grid and Axes, Local Axes, Camera Speed, Frame Selected, Reset View to Game Camera, Switch to 2D / 3D View; the 3D view also offers Lighting, Shadows, Fog and Skybox), **Gizmos**, post-processing, [grid snapping and its settings](#snap-settings). Transform gizmo on the selection, drawn with Funke.UI `Path` widgets: **Move** (axis arrows and plane squares), **Rotate** (axis rings) and **Scale** (axis handles and a uniform center). A drag moves every selected entity and is one undo step ("Move Crate"). Right drag orbits, middle drag pans, the wheel zooms, W A S D Q E fly while the right button is held (Shift is faster, Camera Speed scales it), a click selects the entity under the pointer (the engine's 3D picker), F frames the selection. Drop Project assets into the view to [place entities](#placing-assets) at the pointer |
| **Game View** | The scene's main camera. From the left: aspect (Project, Free Aspect, a built-in ratio such as 16:9 (Landscape) or 9:16 (Portrait), or one of [your own](#custom-aspect-ratios)), a VSync switch, **Stats**, **Logs** and **Edit UI**. The overlays stack at the top right of the camera picture. Statistics shows FPS, main and render thread times, triangles and vertices for this camera, shadow triangles when present, picture size, resident and private memory, active sounds and scene entities. Logs keeps the latest 256 game and console messages from the first time you open it. Scroll up to pause following new messages. Clearing the Log panel also clears the overlay. Use the Game View tab to move or float this panel. |
| **Project** | The Assets folder as a folder tree and a tile grid laid out as the editor's: **Search assets...** across the top, which finds files and folders by name anywhere in Assets (opening a folder or creating an asset ends the search), with **Refresh** beside it. The footer below the tiles holds a back button, the folder path (Assets › Scripts) and the tile size slider; hover over the slider for the size in pixels. Click a folder name to open it. Click a › arrow to list the folders directly inside the folder to its left. The menu marks the current branch. The grid uses 80-unit tiles with file icons by type, one-line names and thumbnails for pictures (`.png`, `.jpg`, `.jpeg`, `.tga`, `.bmp`), videos, prefabs, materials and meshes. Visible videos show a still from the clip inside a filmstrip frame. The browser decodes previews in the background and keeps the file icon if the platform cannot decode the clip. Visible tiles show the contents of a `.prefab`, a lit sphere for a 3D `.material`, or the model for `.obj`, `.gltf` and `.glb`. Tiles keep their file icons while loading or when there is nothing to render. Changes to a visible asset file update its preview. Use **Refresh** to request fresh previews after changing a dependency. Dragging in empty space draws a selection box and selects every tile it touches (Ctrl or Shift adds); a click on empty space clears the selection. Drag one or more selected tiles onto a folder tile, folder tree row, parent breadcrumb or the back arrow to move them. A preview follows the pointer with the thumbnail, name and selection count. Moves keep the associated .meta files and asset IDs. A name conflict cancels the entire move. Drop files or folders from the file manager into the Project panel to copy them into the open folder. Drop directly on a folder tile or a folder in the tree to import there. Existing files are kept, with numbered names for new copies. The shown folder is rescanned when it changes on disk, and with refresh. Double-click a `.prefab` or choose **Open** to edit it in [Prefab Mode](#prefab-mode). A double-clicked `.scene` opens in the editor (asking first about unsaved changes); scripts and supported text files open in the selected script editor. Other files open in their default app. A right click on empty space opens the editor's folder menu: Paste Asset (after Copy), Entity Prefab, Create (texture presets, C# and C++ scripting, Bolt scripts, Data Assets grouped by menu path, materials, animation clips and controllers, skybox shaders, and empty, text, binary or JSON files), Show in Explorer, New Scene, New Folder (Shift+F). The available choices depend on the enabled project modules. Enter the class name before creating a script. Right-click a .glb or .gltf model to **Import Scene as Prefab** or a .prefab to **Create Variant**. Other tile actions include Copy, Copy Path, Open, Show in Explorer, Delete (to the Recycle Bin after a confirmation), Rename (its `.meta` moves along, so the GUID stays), Duplicate (a copy with a GUID of its own). On a folder row: Open, Copy Path, Show in Explorer, New Folder. Drag tiles onto Inspector reference rows, or into Entities or the Editor View to [place entities](#placing-assets) |
| **Animation** | The editor's Animation window (see [Animation](#animation)): the `.anim` clips of the selected entity's Animator as a dopesheet or as curves, with record mode and a scrubbing preview in the views |
| **Animator** | The editor's Animator window (see [Animator](#animator)): the `.animctrl` state machine of the selected entity's Animator as a node graph, with its parameters and layers on the left and the chosen state, transition or layer on the right |
| **String Tables** | Edit and search translations in the project's `Assets/Localization` directory. See [String Tables](#string-tables). |
| **Profiler** | View live play-mode samples and capture loading costs. See [Profiler](#profiler). |
| **Log** | Filter by message or source and toggle levels using their counts. **Collapse** groups consecutive matching entries. **Copy All Visible** includes each matching occurrence with its timestamp, level and source. **Lines per message** in the **...** menu saves a preview height of 1 to 10 lines. Scroll up or select an older row to pause auto-scroll. Right-click a message to open details, copy it, go to its source or open or reveal the log file. Double-click opens the local source file when available, otherwise it opens details. Drag the divider to resize the pane, click the level icon to collapse it, or select and copy text from the full message. Clearing the log also clears the Game View overlay. |

Menus: **Application** (Save Scene, Quit, Reload App; see [Reload App](#reload-app)), **Project** (Build, Build Profiles…, Project Settings, Package Manager), **Edit** (Undo, Redo, **View** › the Editor View's Grid and Axes, Gizmos, Grid Snap, Local Axes and the Game View's VSync, Stats, Logs; **Layout** › Default, the panels, the saved presets and Manage layouts...; **Preferences...** › All Preferences..., Theme and Text Scale), **Tools** (Search Commands..., Profiler, String Tables, Animation, Animator). Profiler and String Tables open as dockable tabs from Tools or command search. Package Manager, Project Settings, Build and Build Profiles are enabled when a project is open and the platform has OS windows. The play controls sit centered in the same bar, with **Search commands** at its right.

The editor renders the game camera to `<project>/.funke/thumbnail.png` shortly after a project opens and after every save. The Launcher shows this picture on the project's card.

Press **Ctrl+K**, click **Search commands** or choose **Tools › Search Commands...** to open the command palette. It lists up to 14 commands at a time and scrolls through the rest. Type part of a name or shortcut to narrow the results. Use **↑** and **↓** to move between available commands, then press **Enter** or click a row to run it. Dimmed commands are unavailable. **Escape** or a click outside closes the palette. **Toggle Game View Toolbar** hides or shows the toolbar for this session. **Reset Game View Toolbar** restores it when hidden.

New Scene, Save Scene As and Reload Scene stay on their shortcuts (Ctrl+N, Ctrl+Shift+S, Ctrl+R) and New Scene in the Project panel's menu. Use **×** to close an optional tab and **Edit > Layout** to reopen it. The tab context menu offers **Close Other Tabs** when the group has other optional panels. It leaves essential panels open. All tabs support Float or Dock and Reset Layout.

| Shortcut | Does |
|---|---|
| Ctrl+S, Ctrl+Shift+S | Save the visible string table if edited, otherwise save the open prefab or all changed scenes. Ctrl+Shift+S opens Save Scene As. |
| Ctrl+F6 | Toggle Profiler |
| Ctrl+N | New Scene |
| Ctrl+Z; Ctrl+Y or Ctrl+Shift+Z | Undo; Redo (in a text field they edit the text) |
| Ctrl+P | Play or Stop |
| Ctrl+C, Ctrl+V, Ctrl+D, Delete, F2 | Copy, Paste, Duplicate, Delete, Rename assets in Project or entities in the scene (Delete removes the chosen keys while the Animation panel has the focus, the chosen states or transition while the Animator panel has it) |
| Ctrl+Shift+N, Shift+C | Create Empty Entity |
| Ctrl+X | Cut entities, or the selected assets when the Project panel was used last. They stay in place, dimmed, until you paste them. Cut and paste is one undo step. Escape or a new Copy cancels the cut |
| Shift+F | New Folder in the shown Project folder |
| Q | Select tool (Editor View) |
| W, E, R, T | Move, Rotate, Scale and Rect gizmos (Editor View) |
| F | Frame the selection. The 2D view glides there. Press F again to frame the entity without its children, and once more to include them |
| Backspace (macOS: Command+Up) | Go to the parent folder, after a click in the **Project** panel |
| Ctrl+R | Reload the scene from its file |
| Ctrl+Q | Quit |

The status bar shows project › scene › selection, the latest message, "• Unsaved changes", the mode (Edit mode, Playing, Paused) and the frame rate. After 3 seconds without input in Edit mode it reads **Idle**: the editor redraws less often, about 30 times per second with focus and 16 without, until the next key, mouse or window event. Play mode always runs at the full rate, and `uied vsync off` turns the slowdown off.

### Component fields and script diagnostics

Choose **Normal** or **Detailed** under **Component View** in the entity options. Detailed includes read-only script fields. Both editors save the choice in the shared Inspector preference. A UIEditor Inspector section can display up to 32,766 rows, including source links and other controls.

Click a group heading to collapse or expand its fields. A checkbox in a heading enables that group independently of whether it is open. Right-click a post-processing group to restore its default settings. Undo and redo include section resets.

The **Sprite Renderer** preview shows the texture and its pixel dimensions. Drop a texture on the preview to assign it. With different textures selected, use the **Texture** field to apply one selection to all the sprites. The **Text Renderer** has separate bold and italic buttons.

The Inspector groups nested script fields by their paths. Unavailable script types keep their saved values. **Open Console** opens the Log panel. Expand **Unsupported Inspector fields** to see which fields the script host could not expose and why. A stopped native script offers **Retry**.

### Values and references

- Number fields accept calculations with `+ - * / % ^` and parentheses, such as `1920/2`. Start with `*` or `/` to continue from the current value: `/2` halves it. This also works in the settings, Animation, Animator, Sprite Editor and snap fields. Division or modulo by zero and non-finite intermediate results leave the value unchanged, even inside a calculation such as `1/(1/0)`.
- Right-click a color for **Copy Color** and **Paste Color**. The clipboard text is `r,g,b,a` and keeps values above 1. Paste also reads hex colors such as `#ff8800`.
- Drag a component's header onto a field that takes that component to reference it. The four-arrow handle still reorders components.
- Right-click an entity field and select **Choose Prefab...** to assign a prefab instead of a scene entity.
- With several entities selected, the name field renames all of them in one undo step. It shows "—" while their names differ. Leaving it empty then keeps the names.

### Lists in the Inspector

Each list has a header with its entry count, and its entries follow as rows. Entries with several fields have a header of their own that folds.

- **+** adds an entry. **-** removes the selected ones.
- Drag the handle at the left of an entry to move it.
- Click a handle to select its entry. Hold **Ctrl** to select more, or **Shift** for a range.
- Right-click a handle to **Duplicate**, **Copy**, **Paste** or **Remove** the entry. Paste works between lists with the same type of entry.

Every change is one undo step. Long lists show 100 entries at a time. When the selected entities hold different lists, use **Edit** instead.

### Post Processing

In **Custom Effects**, select a single camera and click **Add Effect** to add a material slot. Assign a material whose shader targets **PostProcess**. The Inspector warns about incompatible materials. **Up** and **Down** move a slot together with its enabled state. **Remove** deletes that slot. A camera can have up to 16 slots.

### Particle systems

Select one 2D or 3D particle system and use **Add Burst** to create an emission burst. When there are several bursts, choose one in **Burst** to edit its **Count** and **Interval** or remove it. In 2D, drop a texture on the preview to assign it.

- Enable **Scale over Lifetime** to edit the scale curve. Double-click to insert a point without changing the curve. Drag points or tangent handles and hold **Ctrl** to snap in steps of 0.1. Right-click for copy, paste, reset and point commands. The first and last points stay at the start and end of the lifetime.
- Enable **Color over Lifetime** to edit the gradient. Double-click above the strip to add an opacity stop or below it to add a color stop. Drag a stop or enter its location as a percentage. Select it to change its opacity or RGB color. Keep at least one stop of each kind. RGB and opacity interpolate independently between distinct positions, even when the stops are less than one millionth of the lifetime apart. Right-click for stop commands and **Restore Defaults**.

### Mesh and skinned mesh renderers

Select one renderer with an imported model. Each material used by a submesh has a numbered slot. Assign a material to override that slot or clear it to use the imported material. A material in the main **Material** field takes precedence over all slots.

**Extract Editable Materials** creates editable material and texture copies in the project and assigns them to empty slots. It preserves existing files and assigned slots. Undo restores the previous assignments and keeps the extracted assets.

For a skinned model, **Pick Clip** lists the animation names and durations. Choosing a clip restarts its timeline. When root motion is enabled, **Pick Root Bone** lists the skeleton in hierarchy order. Choose **Auto** to use the top joint.

### Rect Transform layout

Use **Anchor Preset** to set both anchors and the pivot together. Choose one of nine positions, or edit the individual values for a custom layout. The anchors on a slider's fill are controlled by the slider. **Left**, **Right**, **Bottom** and **Top** move one edge and pin its opposite, accounting for the pivot and local scale. An edge stops when it reaches the opposite edge. Dimensions controlled by a Content Size Fitter or text layout are read-only.

**Fill Parent Width** and **Fill Parent Height** stretch the corresponding axes to the parent. On a root canvas, both together fill the safe area. **Ignore Safe Area** extends the canvas to the screen edges on devices with insets.

### UI event listeners

Select a Button for **On Click** or a Slider, Toggle, Dropdown or Input Field for **On Value Changed**. Input Fields also have a separate **On Submitted** list. Click **Add**, choose the listener when several are present, set its **Target**, then select a script and a public method. **(Self)** means the entity that owns the control. Disable a listener to keep it without firing it. **Remove listener** removes just the selected entry.

The entity picker searches the scene by name or persistent ID. Type to filter, use the arrow keys to select and press Enter to confirm. Escape cancels. You can also drag a hierarchy entity onto a reference field. Entity arguments can be cleared to **(None)**.

The method determines the argument editor. A matching event type supplies the live value at runtime. Other methods use their saved argument. Changing the script clears the method and argument. Changing the method keeps the argument only when the type is unchanged. Unfinished listeners survive saving and reloading, and dispatch skips them until configured.

With multiple entities selected, edits affect their common list. If the lists differ, **Apply primary** replaces the others with the primary entity's listeners. Undo restores each original list.

### Editing a Widget Canvas

Select one entity with a [Widget Canvas](../Packages/Funke-UI.md#edit-directly-in-game-view) and stop Play. Choose **Add root widget** for a new top-level widget, or choose **Add child widget** to nest one under the selected widget. The **Widget** list shows the kind and ID of each widget. Indentation indicates depth. A parent must come before its children, so **Parent** offers only earlier widgets and **Move earlier** and **Move later** respect that ordering. Removing a widget also removes its children.

Use **Properties** to switch between layout, appearance, text, size and order, interaction, canvas settings and canvas theme. In **Layout**, a size of -1 fits content and 0 fills the available space. Use **Edit** beside a label to enter text, one option per line for choice controls, or SVG path data for a Path.

Choose **Edit in Game View** in the Inspector or **Edit UI** on the Game View toolbar. Click a widget in the camera picture to select it in the Inspector. Drag it to move it, drag the lower-right handle to resize it, or double-click to edit its text. Press Escape during a drag to cancel. A completed gesture is one undo step. Save the scene to keep the changes.

### Editing several scenes

Right-click a scene file in Project and choose **Open Scene Additively**, or drag the file into **Entities**. Each scene has a separate header and visibility controls. Select an entity to edit its scene. Drag a header to reorder the scenes, or use **Move Scene Up**, **Move Scene Down** and **Remove Scene** on the header menu.

Drag an entity or a selection to another scene header, between sibling rows, or onto a new parent. **Move to Scene** on the entity menu moves the selected subtrees to the destination root. The move keeps their persistent IDs and links the two undo histories. Keep both scenes open to undo or redo the transfer. Copy and paste creates new entities under the selected parent. Additive loading refuses duplicate persistent IDs, including those in a **Save Scene As** copy of an open scene.

Use **Ctrl+S** or **Application > Save All Scenes** to save both sides of a transfer. **Save Scene** on a header saves that scene alone. Play mode snapshots all open scenes. The Game View can use a camera from another open scene if the active scene has none.

### Saving

**Save Scene** writes the edited scene to its file with the engine's `SceneSerializer`, the same writer the editor uses. The editor's own camera is a runtime entity, which the serializer never writes, and the game camera keeps the output it had in the file (the shell renders it into a texture). Unsaved changes show as "•" in the window title, on the Editor View tab and in the status bar. Reloading, opening another scene, New Scene and quitting (Ctrl+Q or the window's close button) ask first: Save, Don't Save or Cancel. **Save Scene As** writes a copy with a new name and scene ID and opens it. A name alone saves in the same folder. Enter a project path such as **Assets/Levels/Start** to choose a different folder. Scene basenames must be unique across Assets. **New Scene** writes a scene with a camera, a sun and a ground plane and opens it.

### Prefab instance overrides

Select a prefab instance or one of its children and choose **Unpack Prefab** from the context menu in **Entities** or press **Shift+U**. The entire instance becomes ordinary scene entities. References keep their IDs and nested instances of other prefabs keep their links. Multiple selected instances unpack in one undo step.

Select a single prefab instance or one of its children in **Entities**. **Select Prefab** in the Inspector reveals the source file in **Project** and keeps the instance open for editing.

- **Apply All** writes changes from the whole instance to the prefab and refreshes its loaded instances. The root name, position and rotation stay local. Other instances keep their own overrides.
- **Revert All** restores the whole instance from the prefab, including the root placement. Use **Undo** to bring back the local edits.
- A star marks a component with local overrides. Use its **…** menu to **Revert Field**, **Revert Component** or **Apply Component**. Applying the root transform explicitly includes its placement. Other components stay local.

Apply writes to the prefab file outside the scene undo history. Apply and Revert are unavailable while playing or when the source cannot be resolved.

### Prefab Mode

Double-click a prefab in **Project** or choose **Open** from the asset menu or Inspector. The editor selects the root and shows the prefab in isolation against a blue background in **Editor View**. The editor frames 2D sprites and 3D meshes using separate cameras. Grid snapping starts enabled in Prefab Mode and keeps its own setting when you return to the scene. Use **Entities** to edit children and **Inspector** to change components. New entities belong to the prefab root unless you choose another parent. The root itself cannot be removed.

**Ctrl+S** and **Application → Save Prefab** write the prefab and refresh its instances in the loaded scene. **Preferences → Behavior → Auto-save prefabs** saves finished edits automatically. If the file changed on disk, the editor blocks the save to avoid overwriting it. Reopen the prefab to load that version. Variants restrict changes to inherited entities; see [Prefab variants](Prefab-Variants.md).

Use the back arrow above the Entities search field or **Application → Back to Scene** to return. Unsaved prefab edits prompt you to save, discard or cancel. Closing Prefab Mode ends its separate undo history and restores the scene camera and undo history. **Play** and **Launch Standalone** return to the scene first and ask about unsaved prefab edits. The prefab opens again after you stop Play or once the standalone game has started.

### Inspecting Project assets

Single-click a file or folder in **Project** to show its name, type, path and file size in **Inspector**. **Open** uses the Project browser's double-click action. The button next to it reveals the file in the system file manager. Selecting several items shows their count. Click empty space in the grid to clear the asset selection, or choose an entity or scene in **Entities** to inspect it.

| Asset | Inspector |
|---|---|
| Texture | Image preview, pixel dimensions, filter, U and V wrapping, four 9-slice borders in pixels and **Open Sprite Editor** |
| Material | Standard surface properties, colors, texture references, UV controls and properties declared by the selected shader |
| Markdown | Formatted text, tables, local images and web links |
| Data asset | Managed type and its supported fields when the script assembly is available |
| Prefab | Root component properties loaded into a separate scene. The editor saves a completed edit through the shared prefab authoring code and refreshes loaded instances. |
| Animation clip or controller | Clip duration, loop state, tracks and events, or controller state, transition and parameter counts |

Select a prefab in **Project** to edit its root directly. Use **Add Component**, drop an entity script onto the Inspector, or remove a component or script from its section menu. A variant shows its base filename and marks inherited and locally overridden sections. Use **Revert to Base** to discard changes to an inherited component or **Restore** to bring back a removed one. Previews, post-processing effects, particle bursts and curves, event listeners and package controls work here as they do for scene entities. A [Widget Canvas](../Packages/Funke-UI.md#edit-directly-in-game-view) shows its plain fields. Use Prefab Mode to edit the hierarchy.

**Duplicate** and **Delete** act on the selected assets together. Each batch produces one Project undo step including metadata. Importing folders, copying files and deleting assets run in the background with a progress dialog. When a scene name conflicts anywhere in Assets, the editor chooses a unique filename and updates the scene name in the copy. This check also covers scenes inside imported folders.

Double-click a model or material in **Project** to preview it in **Editor View**. Drag with the left or right mouse button to orbit, middle-drag to pan and scroll to zoom. The preview uses the same blue background, grid and floating toolbars as Prefab Mode. Press **F** to frame the asset. Use the back arrow in **Entities**, the back command in **Application** or **Escape** to return to the previous scene or prefab. The preview uses the Funke.3D module and a separate scene. Material previews use a sphere and require a Standard or Mesh3D material.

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

### Scripted windows

C# classes derived from `Funke.Editor.EditorWindow` with an `EditorWindow` attribute appear under their declared **Tools** menu path and in command search. They open as dockable panels. UIEditor runs the visible panel's `OnGUI` in Edit and Play modes and calls the script's close handler when its tab closes. Use **Tools › Recompile Scripts** after adding a window.

Use `FUNKE_EDITOR_OPEN=script:Full.Type.Name` to open a scripted panel at startup. `FUNKE_EDITOR_SELECT` selects and frames an entity by name. For scripted runs, `FUNKE_EDITOR_AUTOPLAY=1` starts Play once the scene has loaded, `FUNKE_EDITOR_AUTOSTOP=<seconds>` stops it again, `FUNKE_EDITOR_AUTORELOAD=<seconds>` reloads the editor once, `FUNKE_EDITOR_FOCUS_VIEW=editor|game` brings that view to the front, `FUNKE_EDITOR_DRAW_MODE=triangle|mixed` sets the draw mode and `FUNKE_EDITOR_THEME=dark|light|liquid` replaces the theme for that run.

The native property grid presents labels, buttons, selectable rows, toggles, numeric and text fields, choices, sliders and progress. `SameLine` puts buttons and text on one line, which wraps in a narrow panel; value fields always take their own row. Vertical sliders use horizontal rows. Custom width, height and grouping from immediate-mode layouts are not reproduced.

### Graph fields

Script and component graphs appear directly in the Inspector. Drag a key there for a quick adjustment or choose **Edit** to open the resizable **Graph Editor**. Drag keys or tangent handles in the larger plot. Each drag is one undo step. **Add** inserts a key without changing the curve shape. **Delete** removes an interior key. Use **Copy**, **Paste** and **Reset** to reuse or restore curves. **Done** closes the window. Changes are already applied to the field.

### Attaching scripts in the Inspector

Select an entity in **Entities**, then drag a C#, C++ or Bolt script from **Project** onto the **Inspector** to attach it. With several entities selected, each receives the scripts it does not already have. C# classes derived from `Component` can be added this way too.

Select the scene name at the top of **Entities** to see its **Systems** in the Inspector. Choose **Add System** and search by name or file path. The picker hides systems already attached to the scene and the button is disabled when no more are available. You can also drop a C# or Bolt `SceneSystem` or a C++ source file containing `REGISTER_SCENE_SYSTEM` onto the Inspector. Expand a system header to edit its exposed fields or double-click the script filename to open its source. Use the header checkbox to enable or disable the system. Drag the four-arrow handle or choose **Move Up** or **Move Down** from the header menu to change the scene system execution order. The same menu offers **Remove System**. Field edits and reordering support undo and redo. Clicking empty space clears the selection.

The Inspector skips duplicates, global systems and declarations that do not match the selection. One undo reverses a whole drop. Save the scene to keep the registrations. The UI editor edits registrations with script execution disabled.

### Compiling and inspecting scripts

Choose **Tools > Recompile Scripts** or search for **Recompile Scripts** in the command palette. Under **Preferences > Scripting**, choose whether to recompile on file changes or before Play, exit Play when compilation begins, and reset registered state on Play.

On Windows the progress dialog shows elapsed time. The bar cycles while scripts compile because the compiler does not report a percentage. Game builds use the same dialog with the build stage and reported progress. Check **Log** for compiler diagnostics if compilation fails.

The Inspector refreshes after compilation. Expand a script or C# component to edit its exposed fields below the source filename. The default **Normal** view hides read-only and computed fields. Choose **Detailed** in the entity options to include them. Saving the scene stores edits per entity. A class with no exposed fields has no editable rows.

### Dragging from Entities

The scene name has a filled, outlined button even when idle. Click the name to inspect scene systems, or click the arrow to fold the scene. Hover over the pinned heading to see the scene name and total entity count, including children hidden by folding or search.

Hover over, focus, or select an entity to reveal the eye on the right. Click it to hide or show that entity and its children in the Editor View. Hidden entities keep their closed eye visible. The pinned scene eye hides all entities when all are visible. If any are hidden, it shows them all, including entities inside collapsed branches or outside the current search. The accent color indicates a mix of visible and hidden entities. Visibility changes leave the selection intact and are never saved to the scene.

Drag a row by its name or icon. The accent line shows the insertion point and its indentation shows the destination depth. Drop on the middle of a highlighted parent to append a child. Drop on its lower edge while it is expanded to insert its first child. Drop on the upper edge of a row to insert a sibling before it.

To assign a reference, select the receiving entity first, then drag a different row onto the Inspector field. An entity field stores the scene reference. A typed component field accepts an entity that has that component. A mismatched drop leaves the old value intact.

In Edit Mode, drop a row in **Project** to create a prefab of the entity and its children. The grid uses the current folder. Dropping on a folder tile, folder tree row or breadcrumb targets that folder. Existing names get a numerical suffix. The scene hierarchy becomes a linked instance. Undo and redo in Project change the prefab file and its scene links together.

### Placing assets

Drag files or folders from **Project** beyond the editor windows to hand them to the operating system. On macOS, Finder and other applications receive a copy of the selected files or folders. On Linux this works with X11: receivers get the file addresses (`text/uri-list`) for copying, and **Escape** cancels. Wayland is not supported; the Log panel tells you when you leave the window there. Start the editor with `SDL_VIDEO_DRIVER=x11` to use XWayland, or use **Show in Explorer**. Sprite slices stay inside the editor. A drop over another editor window stays with its own controls.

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

The button at the left of the Editor View's option pill shows the view's mode, **3D** or **2D**, and a click switches it.

- **3D** is the free editor camera described above (orbit, fly, pan, zoom, the 3D picker, the ground grid and the Transform3D gizmo). Sprites and screen UI appear over the meshes on the XY plane at Z = 0. Click a sprite or an Image with a RectTransform to select it, press **F** to frame it, and drag the X or Y arrow or the XY square to move it. Rotation and scale use the same planar handles as in 2D. An image inside a world-space canvas moves in its canvas plane. Each drag is one undo step.
- **2D** looks straight at the XY plane through a `Camera2D` of the editor's own (a runtime entity like the 3D editor camera, hidden from the panels and never saved), with the background color of the scene's 2D camera. It draws the scene's 2D content (sprites, 2D meshes, text); 3D meshes show only in the 3D view. Right or middle drag pans, the wheel zooms around the pointer, F frames the selection (its Transform2D quads and its children's), a click selects the topmost entity under the pointer with the engine's 2D picker (`EntityPicker`, sprite alpha, UI first). The grid has 1, 2 or 5 times a power of ten units between its lines, at least 24 units apart on screen. The gizmo works on Transform2D entities: **Move** has the X and Y arrows and the XY square, **Rotate** the ring around Z, **Scale** the X and Y handles on the entity's own axes and the uniform center. Drags write the local position, rotation and scale through the parent's transform, so children follow; the [snap settings](#snap-settings) control movement, rotation and scale. A drag is one undo step (`TransformEditCommand`) ("Move Red Box"). A prefab dropped from the Project panel lands at the pointer on the XY plane.

In 3D, **Gizmos** shows cameras, directional lights, point lights, spotlights and particle emitters. Select a light to see its range. Selected objects show their mesh outline or bounds, collider shapes when Physics3D is enabled, particle emission shapes and the undeformed bounds of meshes that use vertex displacement. A selected UI rectangle on a world-space canvas follows its canvas transform.

Switching saves the mode to `project.json` (`editorView3D`), so the project opens in that mode again. A project that never switched follows its modules (only Funke.3D: 3D; only Funke.2D: 2D), and with both modules the scene decides: 3D when a Camera3D films it and it has no Camera2D, else 2D. With only one world module the button is disabled. Each mode keeps its own camera pose for each scene while the editor runs, also across Reload Scene and Reload App, so switching back returns to the same view. The grid switch (Grid and Axes) is kept per mode in the editor preferences (`ShowGrid` under `View2D` and `View3D`).

#### Rect and rendering controls

Choose **Rect** or press **T** on a 2D transform. Drag a corner to resize both axes or the center of an edge to resize one. The opposite edge stays fixed. A Rect Transform changes its size and anchored position, respecting fill axes. An ordinary Transform 2D changes its scale and local position. Each drag is one undo step. With gizmos enabled, selected box, circle and polygon colliders show their outlines.

The rendering menu controls the editor camera independently of the Game View. Use it to toggle lighting, shadows, fog and skybox in 3D, scene effects, custom shaders, particles and UI. **Screen UI in Play Mode** controls the screen canvas in the 3D Editor View. **Individual Shaders** lists custom shaders used by the loaded scenes or the prefab being edited. Exclusions last for the current session. Each view mode saves its own rendering, grid and UI choices. **Restore Defaults** resets the active mode and switches post processing back on.

#### View toolbars and Game View preview

Right-click either viewport toolbar or use **Edit > View > Editor View Settings** or **Game View Settings** to choose which controls appear. The same settings and toolbar reset commands are available through command search even if both toolbars are hidden.

Game View saves the aspect choice and VSync to the project. **Project** follows **Project Settings > Build**. In the Game View settings, **Language Preview** switches between authored text, the project or system language and the loaded languages. The preview clears on Play and does not change the game's saved language.

#### Particle preview and component tools

Select a 2D or 3D particle system in Edit mode. **Play**, **Pause**, **Restart** and **Stop** in Editor View control its preview independently of game time. Changing the selection clears the previous emitter. The 2D view uses the configured gizmo colors for camera frames, emission shapes, sprite outlines, colliders, UI rectangles and text margins. Use the Select tool and drag a square on the inner rectangle of a text element to edit that margin. Each drag is one undo step. Registered component gizmos can draw for selected entities or all visible entities.

When a single selected 2D entity exposes an editor brush, choose **Brush** and select **Paint**, **Erase** or **Rectangle**. Choose a texture, use the component tileset or drop a texture onto the brush field. **Tint** accepts four space-separated RGBA values from zero to one. Each stroke is one undo step.

#### Snap settings

Open the arrow beside the grid in **Editor View**. Click the grid icon or the **Snap to grid** switch to toggle movement snapping. **Grid Size** sets the spacing in world units. Unlink X and Y to set different distances in 2D. Linking them copies X to Y. The 3D gizmo uses X for all three axes.

**Snap rotation** uses degrees. **Snap scale** uses a factor increment. Each has its own checkbox. Hold Ctrl to snap the current tool temporarily. Type a value and press Enter or drag its label horizontally to adjust it.

**UI alignment guides** match the edges and centers of a single screen UI rectangle to nearby rectangles in 2D. The threshold is in screen pixels and is shared with Preferences. Grid, rotation and scale settings are saved with the editor preferences.

#### Selection outlines

The Editor View traces selected meshes in orange using a depth-tested silhouette pass. Selecting a model root includes the visible meshes in its hierarchy. Hidden and disabled objects are skipped. The Game View receives no selection pass.

With **Gizmos** enabled, the 2D view traces sprite alpha, including interior holes. Point-filtered textures use pixel edges and filtered textures use interpolated contours. The outline follows rotation, scale, atlas slices, flips and the native-size pivot. The core and halo use the sprite outline colors from Preferences and keep their screen width while zooming. Unreadable or fully transparent textures use the sprite quad. Very complex contours are resampled to fit the gizmo budget.

Clicking a transparent area of an image lets you select an entity underneath. Framing and box selection use the displayed sprite size and pivot.

### Opening and reloading scenes

Double-click a scene in **Project** to open it. Opening the current scene again or pressing **Ctrl+R** reloads it from disk. The browser keeps its folder, selection, search, scroll position and tile size. Docked panels, tool settings, project windows and string table drafts stay open. Each scene keeps its own Editor View camera pose for the session.

The editor asks about unsaved scene changes first. Loading a scene clears entity selection and scene undo history. Asset undo history stays with the project.

### External changes

**Reload scenes changed on disk** reloads a clean scene and restores its selection by persistent ID. When local edits exist or automatic reload is disabled, **Keep Local** keeps the in-memory version and pauses auto-save until you save manually. **Reload from Disk** discards local changes. If a file disappears the loaded copy stays open.

The Project panel watches the Assets folder for changes to textures and metadata, materials, meshes, animation assets, fonts, audio and data assets. **Show file extensions** changes the visible labels. With extensions hidden, renaming a file preserves its suffix.

### Reload App

**Application › Reload App** restarts the app in place (`Application::Reload`): unsaved scene changes are asked about first (Save, Don't Save, Cancel), then the engine shuts down and starts again on fresh layers. Packages load again, `project.json` is read again (into the same project object), the scene opens again from its file and a new shell is built. The window stays open, and the shell keeps the open scene, the selection (by persistent ID), the Editor View's mode and camera poses, the dock layout and theme (from their files) and the Project Settings, Editor Preferences, Build and Build Profiles windows that were open. The undo history starts empty. Reload App waits while a game build runs. In a scripted run, `--screenshot` and `--exit-after` keep counting from the first start.

### Undo

The Edit menu, command search and keyboard shortcuts use the same history. **Ctrl+Z** undoes a step. **Ctrl+Y** or **Ctrl+Shift+Z** redoes it. While typing, these shortcuts edit the text. Press Enter in the Inspector to commit the field and return the shortcuts to the scene. Saving or entering Play also finishes pending Inspector edits.

Each slider drag, axis scrub, color adjustment or eyedropper pick is one step. Editing several selected entities together creates a single step that restores each entity's own values. The scene uses `UndoStack`, `InspectorEditCommand`, transform commands and `StructureEditCommand` for operations such as create, delete, duplicate, reparent, reorder, rename and component changes. Moving a top-level row is one step, even when its parent stays the same. Canvas edits also use scene history. Returning a field to its starting value within one gesture leaves redo available. The editor resolves surviving selections by persistent ID after rebuilding entities. Play suspends scene history until Stop restores the scene. If restoration fails, the editor blocks saving and starting Play again until you recover or reload the scene. Opening another scene clears scene history.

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

The **Animation** panel edits the `.anim` clips of the Animator on the selected entity (or its nearest ancestor with one). Without a selection it shows "Nothing selected"; on an entity without an Animator or without a clip, **Create Clip...** opens a save dialog that starts next to the current clip (else in `Assets/Animations`, or `Assets` without that folder), writes an empty clip, imports it and assigns it to the entity's Animator (adding one; a second clip turns the Animator's clip into an `.animctrl` controller with a state for each clip). That Animator change is an undo step of the scene.

The toolbar, from the left: **Record** (red circle, filled while recording), previous key, **Play** / Pause preview, next key, the playhead time ("0.00 s", type a time), "Frame N", the clip dropdown (the Animator's clip, or one entry per state of its controller, then **New Clip...**), **Dopesheet** / **Curves**, the clip's **Length**, **Samples** (frames per second of the key grid) and **Loop**. In a narrow panel the clip, the view switch, the length and the samples move to a second row.

- **Dopesheet**: **Add Property...** over the track list opens a menu of the Animator's entity and its children (by name path), their components and the properties the Animator can drive (`CollectAnimatableProperties`: numbers, bools, vectors and colors as one curve track per channel, keyed at the start and end with the current value; assets, text and enums as one discrete track). Tracks are grouped by entity and component, channels in x, y, z, w order with their axis color, each with its value at the playhead. The time ruler scrubs (frame-snapped; Shift does not snap). Keys are diamonds (discrete keys squares), the group rows show a summary of their tracks' keys. Click a key to choose it (Ctrl adds), drag chosen keys in time, drag over empty lanes to box-select, click empty lanes to move the playhead, double-click a lane to add a key there. A right click on a key: Smooth, Flat, Linear, Constant, Delete Keys; on a track: Add Key (K), Rotation Mode (rotation tracks), Remove Track; on a group: Remove Tracks. Delete removes the chosen keys while the panel has the focus (the last click was in it). Clicking a track's label chooses it (Ctrl adds); K keys the chosen tracks (all without a choice) at the playhead.
- **Curves**: the curves of the chosen numeric tracks (all of them without a choice) on the same time ruler, with a value grid. Click a key to choose it (Ctrl adds) and drag chosen keys in time and value; a single chosen Bezier key shows its tangent handles, dragged to shape the curve (both sides stay aligned unless Ctrl is held).
- **Zoom and pan**: Ctrl+wheel (or the wheel over the ruler or the curves) zooms the time axis, Shift+wheel pans the dopesheet or zooms the curve values, the middle button pans. F frames the clip, Space plays, comma and period step a frame, Home and End jump to the ends.
- **Preview**: while the panel is shown, the scene is posed at the playhead through the editor's `AnimationPreview` (compiled into the shell): `BeginFrame` writes the clip's values before the panels update, the views render the pose, and `EndFrame` puts the authored values back once the camera textures rendered, so saving, Play and structure undo steps (which settle the preview first) never see an animated value and the scene is not dirtied. **Play** loops the preview (or stops at the end); Animators with Apply In Edit Mode also play in edit mode, as in the editor.
- **Record**: while recording, edits of properties below the Animator, in the inspector or with the gizmo, become keys at the playhead (a property animated for the first time also keeps its old value at time 0), and the scene keeps its authored values. A gizmo drag is one undo step.
- **Saving and undo**: every edit is written to the `.anim` file at once (drags update the shared clip live and write it when let go) and is one step of the shell's undo history ("Move Keys in CrateBob"). Clip steps do not mark the scene unsaved, also when they are undone.

### Animator

Right-click a state and choose **Preview State** to preview it on the selected Animator without entering Play. **Stop Preview**, changing selection or leaving the panel stops the preview. Right-click the graph and choose **Add States From Model** to add the driven model's missing clips once. **Model Clip** is available for individual states and blend tree motions.

The **Animator** panel (Tools › Animator) edits the `.animctrl` controller of the Animator on the selected entity (or its nearest ancestor with one), built from the kit's `NodeGraph`, `PropertyGrid`, `NavigationList` and `Splitter` in the shell's colors. Without a selection or an open controller it shows "No Animator Controller". On an Animator that plays a single clip (or an entity without an Animator), **Create Controller...** opens a save dialog that starts next to the Animator's clip (else in `Assets/Animations`, or `Assets` without that folder) and writes an `.animctrl` with a state for that clip, imports it and assigns it to the Animator (adding one); that Animator change is an undo step of the scene. A controller that does not parse shows "Controller could not be read".

Three resizable columns:

In a narrow panel the graph shares the space with one column: the details of what is chosen, or the parameters and layers while nothing is. The three areas:

- **Parameters and layers** (left). The parameters as rows of a property grid: a Float or Int field (drag the name to scrub), a Bool checkbox or "Trigger", each the value when the Animator starts. **+ Add Parameter** (or the header's **...**) adds a Float, Int, Bool or Trigger; a right click on a row renames or deletes it. A rename follows into every condition, blend tree and layer weight that uses the parameter; a delete removes its conditions. Without parameters the list says how scripts set them. **Layers** below: Base Layer and the extra layers (at most four), **+** adds one, a click shows its state machine, a right click moves or deletes it.
- **Graph** (middle). A breadcrumb (entity / layer, the controller file at the right) over the layer's state machine on a grid: **Entry** (green), **Any State** (violet) and the states, each with its name and its motion below (clip, model clip, "Blend Tree · Speed · 3 motions" or "No motion"). The default state has a green bar on its left edge and a green arrow from Entry; transitions are curved arrows (both directions between two states bend apart, Any State's are violet). Click a state or an arrow to choose it (Ctrl adds states), drag states to move them (Entry and Any State too; positions are saved), drag empty space to box-select. The chosen or hovered node shows a round handle on its right edge: drag it onto a state to make a transition (from Entry: make that state the default). A right click on a state: **Make Transition** (then click the target; Escape cancels), **Set as Default State**, **Edit Clip**, **Delete State**; on Entry **Set Default State...**; on Any State **Make Transition**; on an arrow **Delete Transition**; on empty space **Create State**, **Create State From Clip** › the project's `.anim` clips, **Create Blend Tree** and **Frame All**. An `.anim` dragged from the Project panel onto the graph becomes a state there. A double click on a state opens its clip in the Animation panel (base layer clips of the selected Animator). The wheel zooms around the pointer, the middle button pans, F (or the Fit button) frames the layer, which stays framed when the panel changes size until you pan or zoom; − / % / + at the bottom right zoom.
- **Details** (right), for what is chosen. A state: **Name**, **Motion** (Clip or Blend Tree), **Clip** (the kit's asset field: click the field to choose a clip or the circle to show it in Project, an `.anim` can be dropped on it; **Model Clip** chooses a clip from the driven rig), **Speed**, **Loop** (From Clip, Loop, Once), **Set as Default**, **Edit Clip**, its outgoing **Transitions** (click one to choose it; "None. Right-click the state > Make Transition, or drag its handle onto another state.") and **Delete State**. A blend tree: its **Parameter** (Float or Int) and one section per motion (**Clip**, **Threshold**, **Speed**, **...** › Remove Motion) with **+ Add Motion**. A transition ("Walk → Run"): **Has Exit Time**, **Exit Time** (in clip lengths), **Duration** (seconds), **To Self** for Any State's, then one section per condition titled with its test ("Speed > 0.50", "Jump is set") with **Parameter**, **Is** (Greater, Less, Equals, Not Equal for Int; Is True / Is False for Bool; Is Set for Trigger) and **Value**, **...** › Remove Condition; **+ Add Condition** and **Delete Transition**. A layer (with nothing chosen in its graph): **Name**, **Weight** (a slider), **Weight Param** (a Float parameter that sets it while playing), **Blending** (Override, Additive), its entity and bone masks (**...** › Add Entity Path..., Choose Bone, Add Bone..., Remove), **Move Up**, **Move Down**, **Delete Layer**. Entry and Any State explain themselves.
- **Saving and undo**: every edit is written to the `.animctrl` at once (drags and scrubs update the shared controller live and write it when let go) and is one step of the shell's undo history ("Make Transition in Crate"). Controller steps do not mark the scene unsaved.
- **Play mode**: while the scene plays and the Animator uses this controller, the breadcrumb shows "● Live", the current (and the next) state is outlined with its progress along the bottom edge, a running transition is drawn in the accent, layers show their live weight, a blend tree's motions their weights, and the parameter rows show the running Animator's values: changes there go to it only (Trigger rows set or reset the trigger).

### Project Settings and Preferences

Under **Graphics > Render Backend**, choose the rendering API for the host. A backend change takes effect on restart. The 3D rendering controls apply live. Enable **Ambient Occlusion** or **Indirect Light** to edit that effect's radius and intensity.

**Project › Project Settings** opens the project's settings in an OS window of its own (a Funke.UI [OS window](../Packages/Funke-UI.md#os-windows)): a dark title bar with the Funke logo, the title and a close button (the window has no OS frame; the bar drags it, the edges resize it), **Search settings...**, the categories on the left with the editor's icons (Display, Graphics, Branding, Build, Editor, Systems, Physics, Multithreading) and on the right the chosen category's title, description and collapsible sections of rows: number fields, checkboxes, dropdowns, text, vectors and a color. The categories, sections and search keywords are the editor's; search keeps the categories and sections that match (by category, section, keyword or row name). An edit changes the loaded project at once, graphics rows also the running renderer (`RenderSettings::Apply`), and is saved to `project.json` a moment after the edit settles and when the window closes. The window follows the shell's theme (Dark, Light, Liquid glass) and UI scale. Manage build scenes and custom defines in **Project › Build**.

Under **Display > Window > Aspect Ratio**, choose **Free Aspect** to fill the game window or select a fixed ratio. The shipped game adds black bars when needed. The editor's Game View has a separate aspect selector.

#### Custom aspect ratios

Choose **Add Custom...** at the end of the Game View's aspect menu and enter a name and a size, such as `Pixel 9a 1080x2400` or `Phone 20:9`. Sizes are whole numbers from 1 to 16384: a ratio or a resolution. For 19.5:9, enter `39:18` or the device's pixels. The Game View switches to the new ratio at once.

**Edit Custom...** opens **Display > Custom Aspect Ratios** in Project Settings, where you can add, rename, resize and delete them. The same ratios are available for the shipped game under **Display > Window > Aspect Ratio**.

They are saved as `customAspects` in `project.json`, so the whole team has them. A selection stores the ratio's id, so renaming keeps it. Deleting a selected ratio switches to Free Aspect and logs a warning.

Under **Branding**, use **Browse...** beside **App Icon > Icon Path** or **Splash Screen > Background Image** to search for a texture. You can also edit either path directly. Choose **None (Texture)** to restore the default app icon or use the splash background color. The app icon applies to the shipped game.

**Splash Screen > Show Preview** plays the splash screen over the main window with the current settings.

**Branding** also offers texture pickers for the splash logo, default cursor and interactive cursor. Set the cursor hotspots in pixels.

Under **Graphics › Fonts**, select the game's default font and up to 16 fallbacks. Selecting an existing fallback in another slot swaps the two. Choose **None (Font)** to remove a fallback or restore the default font. The editor's own font lives in Preferences.

Under **Physics › Physics Layers**, add or name layers. **Layer Collisions** shows one row of the collision matrix at a time. Choose the source layer and toggle the other layers it can collide with. Each change applies in both directions.

### Editor Preferences

Right-click a page in the list and choose **Restore Defaults** to reset that page. On **Scripting** this also selects the first detected script editor. On **Layouts** it restores the default layout and keeps your presets.

### Package Manager

The console commands work with the Package Manager closed. Run `package.registry` to refresh, then poll `package.status [name]` until both `registryLoading` and `busy` are false. Use `package.install <name>`, `package.update <name>` or `package.restore` in Edit mode. Check `error` after completion. A console operation leaves any required reload pending so the CLI can continue polling. Choose **Application › Reload App** when ready.

Open **Project › Package Manager** to browse the Funke registry and local packages. **Available** shows packages you can add. **Installed** shows the project's direct packages, dependencies, NuGet references and available updates. Each row shows an icon, the package name and version, plus a description, supported languages and requirements when available.

Filter by name, description, language or requirement. The filter carries over between **Available** and **Installed**. **Refresh** rescans local manifests and fetches the registry again. **Entities › Light › Get 2D Lights...** opens this window filtered to `Funke.Lighting2D`.

**Install** resolves dependencies, verifies registry downloads, enables required modules and builds the packages. **Updates** lists newer compatible registry releases. **Restore** recovers missing packages from `packages-lock.json` when their pinned sources are available. **Remove** disables a direct package and keeps its folder. Packages still required by others are protected. Each package lists the engine version it needs, and shows in red why it could not be resolved or loaded.

Under **Available › Add package › Create a package**, enter a name such as `Studio.Inventory` and an optional description. Choose the project or engine location and use **Change** to select C#, Native, Standalone, or either native option with C# bindings. **Create** runs `scripts/packages/NewPackage.py` and installs the generated package through the project build workflow. Creation requires Python. An engine package also requires a source checkout.

On **Available**, choose **Add package** to show **Package sources**. Install from a folder containing `funke-package.lua` or enter an HTTPS or SSH Git URL. **Rebuild** regenerates the package workspace and compiles the project's packages. The **NuGet** tab searches NuGet.org and manages references in the game's C# project.

Stop Play and finish active builds before making changes. You can close the window during an install. Progress appears in Package Manager and errors are recorded in **Log**. Use **Reload App** after changes to refresh scripts, modules and native packages. The editor asks about unsaved scene edits first.

**Engine Modules** checks dependencies when enabling and disabling modules. **Platforms** lists installed build support and accepts platform packages from a local folder. In **Platforms**, use **Remove** and confirm to uninstall a package from the user installation directory. Check the target's toolchain requirements in **Build Profiles** before exporting.

### Editor Preferences

**Edit › Preferences... › All Preferences...** opens **Editor Preferences** the same way, with **Search preferences...** on top and the categories in the left list (Appearance, Gizmos, Scripting, Layouts, Behavior, Editor Camera), each with its sections, rows, descriptions and search keywords. Search shows the categories and sections that match.

The values are read from and written to `%LOCALAPPDATA%\Funke\Editor\EditorPreferences.json`, the file earlier editor versions used, so those settings carry over. A save reads the file again and replaces only these keys; the rest (custom colors, view settings, toolbars, log lines) stays. `FUNKE_UIEDITOR_PREFERENCES=<file>` points this editor at another file for test runs. Beside it: the Liquid theme choice and Editor View toolbar positions in `UIEditorPreferences.json`, layout presets in `%LOCALAPPDATA%\Funke\UIEditor\Layouts\<name>.layout`.

| Category | What this editor does with it |
|---|---|
| Appearance | **Editor theme** (Light, Dark, System, Liquid; each with its icon, a check on the chosen one; Custom shows only while a palette from an earlier editor version is selected, and is drawn as Dark) and **Text scale** apply at once. **Font** lists the default font and the project's font assets. Both editors save `EditorFontAssetId` as a decimal string. They also accept a full-width JSON integer and use the default font for invalid IDs. **Row size** scales the Entities rows, text and icons. |
| Gizmos | The seven 2D gizmo colors, including the collider, camera and sprite outline colors used by the Editor View. |
| Scripting | **Open scripts with** selects the installed editor for Project files and log source locations. **Re-detect** refreshes the list and keeps the selected executable if it is still available. See also the [script compilation settings](#compiling-and-inspecting-scripts). |
| Layouts | Each saved preset shows a miniature of its docked panels with the active Editor View and Game View panes in blue. Save the current dock layout under a name, Load or Delete (a second click confirms) a preset, Reset to default layout. Presets also show under **Edit › Layout**, whose **Manage layouts...** opens this category. Presets of the removed ImGui editor use another format and are not listed. |
| Behavior | **Confirm before deleting entity / asset** ask before the Delete key or menu deletes (the `entity.delete` hook never asks). **Auto-save scenes** saves the edited scene every **Interval** seconds while it has unsaved changes, outside Play. UI alignment guides, file extensions, prefab auto-save and external scene reloads are here too. |
| Editor Camera | All of it: Orbit, Fly or Auto (orbit with a selection, fly without) for right-mouse looking, move speed with distance scaling and Shift boost, Q / E along world or camera up, pan, look (with inversion) and zoom sensitivity, field of view. |

### Build and Build Profiles

**Project › Build** and **Project › Build Profiles…** open the editor's two build windows, each an OS window of its own like Project Settings. Both follow the shell's theme and UI scale. On projects without a BuildProfiles directory, opening either window or starting a command-line build creates Windows, Linux and macOS profiles. An existing empty directory stays empty.

**Build** has this layout:

- **Scenes in build**, on the left, lists every scene of the project. Each row has a drag grip, the build index, a checkbox that includes or excludes the scene, its name and a **Startup** badge on the first included scene. The list follows the scene files on disk: new scenes are added and deleted ones removed, as in the editor. Drag a row to move it. The other rows slide aside while the row follows the pointer. A right click on a row offers Include in build or Exclude from build, Set as startup scene, Move up and Move down. **Add Open Scene** adds the scene open in the shell, or includes it again if it is excluded. Dragging `.scene` assets from the **Project** panel onto the list does the same for those scenes. Each edit is saved to `project.json` (`buildScenes`, `startupScene`) at once.
- **Target**: **Active profile** shows a single checkmark beside the current choice. Selecting a profile closes the menu and updates the active badge in Build Profiles. Choosing `<none>` disables Build. When the Build window opens with no active profile, it selects the first available profile for the host desktop. **Manage...** opens Build Profiles. The active profile's **Platform** and **Rendering API** are shown, with a warning when the platform's package is not installed.
- **Settings**: **Configuration** (Debug, Development, Release; locked while the active profile sets one), the **Output directory** (type a path or choose **Browse...**), the project's custom **Defines** (type one, press **Add** or Enter, remove it with the x on its chip; the active profile's own defines are listed below) and **Open Project Settings**.
- **Build log**: the build's log lines while it runs and after it ends, warnings and errors in their colors.
- Footer: the status (Ready to build, the reason Build is disabled, the last result, or the stage with a progress bar while building) and **Build and Play** and **Build**.

The default output folder follows the profile's platform under `Builds/<Platform>`. A custom folder keeps its name when you switch profiles.

**Build** saves unsaved scene edits, then runs the editor's own build pipeline (`GameBuilder`, the same code as `funke build`) on a worker thread. The shell and its windows keep working while it runs. A successful **Build** opens the output folder, and **Open Folder** in the footer opens it again. **Build and Play** starts the built game, or the Web preview for Web builds. Runs started by tests or agents (`--background`, an input script and the like) open neither Explorer nor a browser. A game they start gets `--background` and `--quit-at=6s`. Closing the Build window does not stop a build. Quitting the shell or opening another scene waits for the build to finish.

**Build Profiles**: on the left is the list of profiles, each with its platform icon and an **Active** badge on the active one. The header has **+** (new, asks for a name), duplicate, rename (asks for the new name) and delete (asks first; the active profile cannot be deleted). A right click on a profile offers Set Active, Duplicate, Rename... and Delete..., and a second click on the same row sets it active. On the right are the profile's name and platform with **Set Active**, then collapsible sections:

| Section | Rows |
|---|---|
| Target Platform | A card for each platform (Android, iOS, Linux, macOS, visionOS, Web, Windows Desktop) with its icon and a **Not installed** badge when its platform package is missing, and the install hint for the chosen one |
| Platform Package | For package platforms: the package, its folder and the builder's requirement check (**Check Again**) |
| Platform Options | The builder's options (keystore, SDK paths, ...), saved as `platformOptions` |
| Rendering | Rendering API, limited to what the platform supports |
| Asset Packaging | Bundle Assets, Compress Bundles, Compression (LZ4, Zstandard) |
| Configuration & Testing | Include .NET Runtime and Trim .NET Runtime (desktop platforms), Configuration (Project Default, Debug, Development, Release), Defines, Stats Overlay, Log Overlay, Dev Console (Project Default, On, Off), Isolated Player Data |

Each change is written to the profile's `BuildProfiles/<name>.build` file at once. A file that was changed by another program since it was read is reloaded instead of overwritten, as in the editor. Changes made outside the window show within a second. The footer shows the last action's result, or the number of profiles and the active one.

Renaming checks the source again before replacing it. If another program changed it, review the reloaded profile and reapply your edit. A conflicting destination is left untouched. Renaming the active profile keeps the original file until the new profile and `project.json` have both been saved. If saving fails, the editor restores the previous state. If another file blocks recovery, the error gives the location of the recovery files.

When a project save fails, the Build window restores the previous active profile, configuration, defines or scene list. Check write access to `project.json` and retry the change.

## Build and run

```powershell
scripts\dev\Build.ps1 UIEditor
bin\Release-windows-x86_64\Funke-Editor\Funke-Editor.exe --project C:\path\to\MyGame --scene SampleScene
```

The build copies the native Funke.UI package beside the executable. On macOS, generate the Makefiles with `scripts/Setup.sh` and build the `Funke-Editor` target with `make config=release Funke-Editor`. The macOS target uses Cocoa for native file drags.

## Command line

For a single export, run the following from the editor's binary folder.

```powershell
.\Funke-Editor.exe --project="C:\Games\Example" --build --build-profile=Windows --build-output="C:\Games\Example\Builds\Windows"
```

The editor opens the startup scene, builds through the same game builder as the Build window, and exits with code 0 on success or 1 on build failure. It does not launch the game or open the output folder. The profile and output overrides apply only to this run.

| Flag | Meaning |
|---|---|
| `--project <dir>` | Project folder (with `project.json`). Without it, the working directory must contain a `project.json` |
| `--ci-smoke-test` | Open the project and document, save a temporary scene and project, deserialize the scene and check the project JSON, then quit after startup. |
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
Funke-Editor.exe --project <copy> --background --select Crate --screenshot shot.png --screenshot-after 3
```

## Architecture

- **Application.** `UIEditorApplication` is a `Funke::Application`, like the runtime player. It calls `SetIsPlaying(false)` before the scenes load and loads the project's scripts for inspection. Audio and 2D physics are started for Play mode. In edit mode the edited scene is not updated; Play sets `SetIsPlaying(true)` and the engine updates the scenes.
- **Two scenes.** The project scene loads first and is the active scene. A second, empty scene, `Funke UI Editor`, loads additively after it and holds the editor's Funke.UI document, created with `UI::Mount`. That scene draws after the edited scene, so the editor UI covers the window. The editor UI never becomes part of the edited scene.
- **Camera textures.** The Game View prefers an enabled main 3D camera, then a main 2D camera. `CameraTextures::AcquirePreview` renders the camera and its scene's screen UI without changing the camera's authored output. The Editor View uses a separate free camera. Each view displays its texture in an `Image` widget. Both textures are resized to the pixels their widget covers, and their IDs stay the same when the size changes. A view renders only while it is on screen: behind another tab its texture keeps the last picture. The scene renderers skip the main window (`SetSkipBeginFrameRender`), because the editor UI covers all of it. The editor camera is a runtime entity in the edited scene. It copies the main camera's sky and settings, is never marked as a scene edit, and is hidden from the panels.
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
| `Funke-EditorCore/src/Build/*`, `Funke-EditorCore/src/Editor/BuildAssetPruning.cpp`, `PlatformBuilder.cpp`, `FunkePackageInstaller.cpp`, `PackageUpdateTransaction.cpp` | The editor's UI-free build pipeline, compiled into the shell as Funke-CLI does (the shell links Funke-Tooling for it) |
| `Funke-UIEditor/src/SettingsWindow.*` | Project Settings and Editor Preferences windows: the settings as categories, sections and rows (read, write and keywords per row) over the kit's `NavigationList`, `SearchField` and `PropertyGrid`; the Layouts presets list |
| `Funke-UIEditor/src/Preferences.*` | The editor preferences (`EditorPreferences.json`, `UIEditorPreferences.json`) and its layout presets |
| `Funke-UIEditor/src/Panels.hpp`, `PanelUtil.cpp` | The panel interface, key ranges and shared helpers (entity keys, icons) |
| `Funke-UIEditor/src/EditorIcons.*` | The editor's PNG icons as kit image icons, sized to the UI scale; picture thumbnails |
| `Funke-UIEditor/src/Gizmo.*` | Gizmo math: projection, handle shapes as path data, picking, drag math, the ground grid (tested in `Tests/Funke-Editor-Tests/src/UIEditorTests.cpp`) |
| `Funke-UIEditor/src/EditorCommands.hpp` | Undo steps of several commands under one label |
| `Funke-EditorCore/src/Undo/*` | The editor's undo commands, compiled into the shell |
| `Funke-UIEditor/src/HierarchyPanel.cpp`, `InspectorPanel.cpp`, `ViewportPanel.cpp`, `ProjectPanel.cpp`, `LogPanel.cpp`, `AnimationPanel.cpp`, `AnimatorPanel.cpp`, `ProfilerPanel.cpp`, `StringTablesPanel.cpp` | One file per panel |
| `Funke-EditorCore/src/Editor/AnimationPreview.cpp`, `Gui/AnimationKeySelection.hpp` | The editor's clip preview, record-mode change detection and key selection, compiled into the shell |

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

Use `editor.brush status`, `editor.brush on` and `editor.brush off` to inspect or toggle the viewport brush. The [brush commands](Editor.md#brush-tools-tilemaps) accept mode, texture, tint and world-space stroke coordinates. A stroke on one selected brush-capable entity produces a single history entry if it changes cells. `editor.undo` and `editor.redo` use the same history as the keyboard shortcuts.

Use `uied panel.detach Inspector maximized`, `uied panel.state Inspector` and `uied panel.dock Inspector` to check a native panel window. Use `uied project.extend <filename>` to add another asset to the selection and `uied project.search <text>` to search Assets (without text it clears the search).

The maximized UIEditor bridge test uses `uied inspector.view normal`, `uied inspector.view detailed` and `uied inspector.scroll end` to check a large script section.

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
| `uied entity.create <item>`, `entity.copy`, `entity.cut`, `entity.paste`, `entity.duplicate`, `entity.prefab`, `entity.unpack`, `entity.hide <name>` | Create menu item (such as `Point Light`), clipboard, duplicate, save as prefab, unpack selected instances, the eye |
| `uied view.tool move\|rotate\|scale\|rect`, `uied view.handles` | Picks the gizmo; logs where its handles are, as window fractions, for scripted drags |
| `uied project.newfolder`, `project.up`, `project.select <name>`, `project.rename`, `project.delete` | Project panel file actions |
| `uied view.orbit <yaw> <pitch>`, `uied view.zoom <factor>`, `uied view.frame` | Moves the Editor View camera (in 2D `view.zoom` scales the visible height and `view.orbit` does nothing) |
| `uied view.mode 2d\|3d\|toggle`, `uied view.pan <x> <y>`, `uied view.pose` | Switches the Editor View's mode (saved to `project.json` as the button does); pans the 2D view by world units; logs both modes' camera poses |
| `uied app.reload` | Application › Reload App (asks about unsaved changes first; answer with `uied dialog <button>`) |
| `uied log.filter <text>`, `uied project.open <Assets/path>`, `uied project.refresh` | Filters the log, shows a folder, rescans |
| `uied widget <key>` | Logs a widget's kind, colors and options |
| `uied window.sprite`, `uied sprite.shot <path>` | Opens the Sprite Editor for the selected texture and captures its window, respectively |
| `uied window.projectsettings`, `uied window.preferences`, `uied window.packages` | Opens Project Settings, Preferences or Package Manager |
| `uied window.build`, `uied window.buildprofiles` | Opens Build or Build Profiles |
| `uied build.<command> [profiles] ...` | Drives the Build window (or Build Profiles with `profiles` first). Both windows: `open`, `close`, `parts` (named parts as window fractions: `button:<text>`, `menu:<text>` for open menu entries, `row:<label>`, `scene:<index or name>`, `check:<index>`, `profile:<name>`, `tile:<platform>`, `section:<title>`), `click <part>`, `rclick <part>` (a right click, for the context menus), `type <text>`, `shot <path>`, `menu.items`, `menu.choose <index>`, `dialog <button>`, `dialog.text <text>`. Build: `run`, `play` (Build, Build and Play), `status`, `scenes`, `scene.enable <name> 0\|1`, `scene.startup <name>`, `scene.addopen`, `scene.drop <file>`, `scene.menu <index>`, `drag <from> <to>` (a pointer drag of a row onto another row's place), `drag.hold <from> <to>` and `release`, `define.add <name>`, `define.remove <name>`, `set Configuration\|Output directory\|Active profile=<value>`. Profiles: `list`, `select <name>`, `new <name>`, `duplicate`, `rename <name>`, `delete` (opens the confirmation), `active`, `platform <name>`, `menu`, `set <label>=<value>`, `get <label>`. `uied build.job` logs the build job: running, succeeded or failed, its stage and the executable |
| `uied settings.<command> [preferences\|packages] ...` | Drives Project Settings, Editor Preferences or Package Manager: `layout save\|load\|delete <name>` and `layout reset` (the Layouts buttons; delete twice as the button), `parts` (named parts as window fractions), `click category:<Name>\|row:<Label>\|search\|close` (a move, press and release queued as SDL events of that window, a frame apart), `type <text>` (an SDL text event for its focused field), `field`, `search <text>`, `category <Name>`, `set <Label>=<value>`, `get <Label>`, `hittest <x> <y>` (what the title bar hit test answers), `shot <path>` (a PNG of that window), `close` |
| `uied hit <x> <y> [menu]` | Logs the widgets under a point (window fractions), front first; `menu` right-clicks there |
| `uied entity.menu`, `uied project.menu`, `uied project.itemmenu`, `uied log.rowmenu`, `uied log.more`, `uied view.rendering`, `uied view.snapmenu`, `uied inspector.menu <Component>` | Opens that context menu |
| `uied inspector.graph add`, `uied inspector.graph done` | Adds a key or closes the open Graph Editor |
| `uied inspector.graph down <x> <y>`, `uied inspector.graph move <x> <y>`, `uied inspector.graph up <x> <y>` | Drags in the Graph Editor using normalized coordinates from the top left of the plot |
| `uied inspector.move <Component> <Target>` | Moves a component to the target's place, as a grip drag does |
| `uied inspector.addexpand <Category>`, `uied inspector.addfirst` | Opens a category of the Add Component popup; adds its first match |
| `uied view.draw default\|triangle\|mixed` | Selects the editor camera draw mode, shared between 2D and 3D views |
| `uied settings.open project maximized`, `uied settings.state` | Open maximized and check the window state. Substitute `preferences` or `packages` for `project` in both commands to target another window. |
| `uied view.settings`, `uied game.settings` | Open the Editor View or Game View settings menu |
| `uied view.toolbar.reset`, `uied game.toolbar.reset` | Restore the selected view's toolbar controls and reset the Editor View toolbar positions when resetting Editor View |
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
- Select a Markdown file for a formatted preview with tables, local images and web links. A material offers a shader reference, declared custom properties and **Reset Properties**. Storage resources are assigned by scripts.
- Choose **Edit** on a collection for entry actions. Entity and component references open the entity picker, which lists only entities that have the needed component. An entity entry can also hold a prefab. Enum values in dictionaries and nested lists are chosen by name. Dictionary keys must be unique. For a curve, drag a point or its tangent handles and use the controls below the graph to add, delete, copy, paste or reset keys.
- Under **Physics Layers**, choose a non-default layer before moving or deleting it. Open scenes follow the new indices. Closed scenes and prefab files retain their stored indices.

## Limits

- Reload App grows the process's working set by a few MiB per reload at first (about 131 to 180 MiB over eight reloads in the test project, flattening out); the cause was not found.
- References store an asset's ID, so they survive a rename. After you delete an asset, its references show as missing. Renaming a script file does not rename its class.
- **Search assets...** lists the first 1000 matches.
- Dictionaries and nested lists are edited through **Edit**, one entry at a time. Data Assets cannot reference scene entities, so their entity fields take only prefabs.
- Input scripts cannot type text (`uied dialog.text`, `uied inspector.search` stand in), and their `quit` asks about unsaved changes like a real quit (answer with `uied dialog 1`), while `--exit-after` quits without asking.
- The runtime has no sub-state machines. Parallel transitions are separated visually but have no labels.
- The engine's `ScreenInput` has no secondary mouse button, so documents fed through it never report `ContextMenu`. The shell turns a right click into that event for the control under the pointer itself.

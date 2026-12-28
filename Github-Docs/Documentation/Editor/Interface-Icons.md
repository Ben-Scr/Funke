# Launcher and Editor Icons

Launcher and Editor use transparent, theme-tinted glyphs. General icons live at `Funke-Runtime/FunkeAssets/Textures/Editor/General/<name>/<name>_<size>.png`, in **16, 32, 64, and 128 pixel** sizes. Both icon loaders select from these sizes. Keep every supported size available in staged builds.

The Project Settings and Launcher sidebars share `Funke-EditorRuntime/src/Gui/NavigationIcon.hpp`. Both draw filled icons at 1.2 times the current font size. Selecting a row changes its background, icon and label colors while keeping the icon shape consistent. Build Profiles uses the same row and label colors and retains its platform logos and Active badge.

| Theme | Selected row | Selected icon and label | Inactive icon |
|---|---|---|---|
| Light | `#E8E8E8` | `#202020` | `#838383` |
| Dark | `#313131` | `#FFFFFF` | `#7B7B7B` |

The Launcher uses a folder for Projects, a partitioned layout for Templates, a package for Asset Library and sliders for Settings.

| Glyph | Use |
|---|---|
| `reset` | Open circular arrow, intentionally shared by Refresh and Reset. Used for Launcher project / Asset Library refresh, preferences tab resets, toolbar resets, and inspector defaults. |
| `copy` | Overlapping documents; only the exposed rear contour is drawn, leaving the interior transparent. Used for Copy Path, Duplicate, and Copy Message. |
| `undo`, `redo` | Mirrored bent arrows. Toasts request a texture for their displayed size and DPI and tint it with the current theme's text color and fade alpha. |
| `post_processing` | Four-point spark for the Editor View's effect preview toggle. |
| `render_controls` | Three vertical sliders identify the Rendering toolbar button and submenu. |
| `shader_code` | Code brackets identify Individual Shaders, distinct from the node graph for Custom Material Shaders. |
| `view_shaded`, `view_wireframe`, `view_mixed` | The sphere beside the draw mode selector shows Default, Triangle or Mixed. |
| `sprite_layers`, `terrain`, `image` | Sprite, terrain and image components. |
| `ui_mesh_2d`, `ui_mesh_3d`, `ui_skinned_mesh` | Mesh Renderer 2D uses a flat triangulated face, Mesh Renderer uses a triangulated cube and Skinned Mesh Renderer uses a rig bone. |
| `ui_planar_reflection`, `ui_physics_layer` | Mirrored triangles identify Planar Reflection. Stacked layers identify Physics Layer. |
| `pointer` | Select without a gizmo in Editor View and prompt for selection in the empty Inspector. |
| `ui_camera`, `ui_audio`, `ui_scene_file` | Compact camera, audio source and scene rows. Component registrations keep their original IDs. |
| `gamepad`, `terminal` | Game View and Log tabs and menu entries. |
| `theme_light`, `view_shadows`, `mist`, `view_clouds` | Lighting, Shadows, Fog and Skybox in the 3D rendering preview. |
| `scene_effects`, `shader_graph`, `particle_burst`, `ui_layout` | 2D Scene Effects, Custom Material Shaders, Particles and User Interface use monochrome menu glyphs. |
| `ui_text_renderer`, `ui_localization`, `ui_input_field` | Text Renderer, Localized Text and Input Field use a T, globe and text field respectively. |

The Entities panel shows dedicated icons for scenes, prefab instances, cameras, lights and audio sources. All other entities use the outlined entity cube. Visibility controls remain available. Inspector and Add Component use the full set of component outlines. Both editors share `Gui/ComponentIcons.hpp` for component glyphs and theme colors and `Gui/EntityIcons.hpp` for entity selection rules. Scene and asset illustrations retain their original colors.

The glyphs `mist`, `shader_graph`, `particle_burst`, `scene_effects`, `pointer`, `render_controls`, `view_mixed`, `sprite_layers`, `terrain`, `mesh_2d`, `gamepad` and `terminal` use 24-unit paths in `scripts/assets/generate_editor_icons.py`. Each size is rendered separately.

The other monochrome glyphs include artwork generated with the built-in ImageGen tool. Originals, exact prompts and the asset list live in `scripts/assets/sources/editor-imagegen/`. Export the selected originals with `python scripts/assets/export_editor_imagegen_icons.py --write`. This only standardizes padding, normalizes RGB to white for runtime tinting and resamples the original alpha silhouette; it does not draw icons. The legacy generator preserves every glyph listed in the ImageGen manifest. Existing colored file, component, status and OS/platform icons stay unchanged.

Window titles and menus use `EditorWindowIcons::AssetName` and the texture provider installed by `ImGuiContextLayer`; icon labels, window IDs and saved docking remain stable. Menu icons stay before their labels. Reset actions use the circular-arrow icon alone, with a tooltip describing the scope; text is only a fallback if the icon is unavailable. `EditorUI::IconMenuItem` retains keyboard activation, disabled state, and automatic popup closing. Theme choices use `theme_light`, `theme_dark`, `monitor` and `pen`, all tinted with the current text color.

Review all four sizes on light and dark backgrounds, then inspect the actual controls at normal and increased UI scale. Check visible contours, hover/active/disabled tint where applicable, tooltips, and unchanged click targets. The Templates sidebar keeps a separate active highlight; the post-processing tooltip names its On/Off state. A gallery alone does not verify actions or in-app contrast.

Launcher Settings and Editor Preferences share `Gui/ThemePicker.hpp` for the Light, Dark, System and Custom preview cards. The cards retain the same icons, selection indicator and responsive four/two/one-column layout. Launcher custom colors are saved independently in `launcher_settings.json`, keyed by ImGui color name; switching modes preserves the palette. The Custom Colors panel enables editing only in Custom mode, and changes apply on the next frame.

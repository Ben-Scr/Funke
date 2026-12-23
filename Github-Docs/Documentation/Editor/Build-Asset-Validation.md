# Serialized assets in exports

The shared desktop/Web asset preparation converts `.scene`, `.prefab` and
`.dataasset` files in the export staging directory. The project source files and
`.meta` files are not conversion targets. A failed preparation must not replace a
previous successful export; publication happens only after the build succeeds.

| Asset selection | Invalid or empty serialized content |
|---|---|
| Referenced or explicitly included | Fail with the project-relative asset path and parser/conversion cause. |
| Proven unreachable by a valid pruning plan | Exclude before conversion. No replacement file is generated. |
| Usage cannot be proven, including native sources or unresolved package/dynamic dependencies | Keep conservatively. Fail if invalid and include the pruning-disable reason. |

A missing static reference does not prove that an asset is unused. Empty data
assets are not silently skipped or repaired. Author valid content, remove an
unneeded source asset deliberately, or correct its references/export policy.

`SceneSerializer::ConvertFileFormat(path, format, error)` preserves the original
read/parse error. `GameBuilder::ConvertSerializedAssets` normalizes the display
path to `Assets/...`; directory traversal errors also fail preparation. The shared
`GameBuilder::Result.Stage` contains, for example,
`Asset export failed: Assets/File.dataasset: File is empty`. CLI JSON exposes this
as `stage`, and the CLI failure message and editor progress state use the same
result. A conservative copy appends `asset pruning disabled: <reason>`.

Implementation: `Funke-EditorCore/src/Build/SerializedAssetExport.cpp`,
`Build/GameBuilder.cpp`, `Editor/BuildAssetPruning.cpp`, and
`Funke-Engine/src/Serialization/SceneSerializer.cpp`.

Regression tests cover an empty nested data asset, a non-object root, valid
conversion, unchanged rejected input, reachable/unreachable empty assets and
conservative native-source inclusion. These exercise the real serializer and
pruning implementation.

## Export acceptance on 23 December 2026

Real Development exports on Windows 11, with engine, ScriptCore, CLI and editor from the same working tree (based on `2b7e72d4`, with uncommitted changes). The project has a script that reads a data asset.

| Case | Result |
|---|---|
| Valid assets, desktop | Export succeeds; the game starts and reads the data asset's value. |
| Valid assets, Web | Export succeeds; served over HTTP, the game starts in Chrome (hardware WebGPU) and reads the value. |
| Referenced empty data asset, desktop and Web | Fails with `Asset export failed: Assets/Data/Item.dataasset: File is empty`. |
| Referenced damaged data asset, desktop | Fails with `Assets/Data/Item.dataasset: Unexpected end of JSON input at byte 26`. |
| Unreferenced empty data asset | Left out; the export succeeds. |
| The same asset in a project with a native source file | Fails with the path, the cause and `asset pruning disabled: native source or package dependencies require conservative asset retention`. |

Every failure returned exit code 1 and showed the same message in the CLI text and in the `stage` field of `--json`. The editor's Build window showed the damaged asset's message in its status line and in the build log. After each failure the files under `Assets` were unchanged, and so was the earlier export in the same output folder (checked for the referenced cases).

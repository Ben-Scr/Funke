# Editor state ownership

`EditorContext` (`Funke-UIEditor/src/EditorContext.{hpp,cpp}`) owns the state the editor's panels share. Panels keep only their own view state and go through it for scenes, selection, history and Play mode.

| State | Owner | Boundary |
|---|---|---|
| Loaded scenes, definitions and runtime lifecycle | `SceneManager` | The context calls explicit load, stage and recovery APIs. |
| Edited scene, other open scenes and the open prefab | `EditorContext` | Each other scene keeps its own history, dirty flag and view cameras. |
| Play snapshots, selection and dirty flags to restore | `EditorContext` (`PlaySession`) | Held in memory; scene files are not written. |
| Undo history of the edited scene | `EditorContext` (`UndoStack`) | Put aside when Play starts and bound to the restored scene after Stop. |
| Undo history of asset files | `EditorContext` (`AssetFileHistory`) | Used while Project, or an asset in the Inspector, was used last. |
| Entity selection and its revision | `EditorContext` | Persistent IDs find the entities again after a scene is replaced. |
| Unfinished Inspector or gizmo gesture | The panel | `Panel::FinishEdits` commits it before undo, save and Play. |
| Dock layout, menus and theme | Shell and `Preferences` | Survive Reload App through `UIEditor::GetReloadState()`. |

Ordering is part of the contract:

1. Finish live gestures before taking the Play snapshot, saving or switching scenes, so the edit lands in the history it belongs to.
2. Stop stages every snapshot as a suspended scene and checks names and IDs before it releases the play scenes. If staging fails, Play goes on.
3. Closing, replacing or reloading a scene drops its history. A step that moved entities between two scenes needs both histories.

`UndoTests` and `StructureUndoTests` cover ordering, merging, linked histories, Inspector edits and asset files; `UIEditorTests` covers the editor's own logic. The source files are listed in [Funke UI Editor › Code](UI-Editor.md#code).

## Verification records of the previous editor

The checks below ran in November 2026 in `Funke-Editor`, the ImGui editor removed in December 2026. The asset-history and scene-recovery code they cover is shared and still in use. `EditorHistorySession`, named below, was part of that editor.

### Verification and Windows asset-history fix, 20 November 2026

`EditorHistorySessionTests` now restores real transform edits and redo branches
through three scene replacements. It reverses loaded-scene order, changes live
play-state values, verifies the original scenes can expire, and checks Undo/Redo
against the restored persistent entity IDs. A second test checks that a pending
Inspector edit is committed before suspension while detached-prefab history
remains independent.

An actual failure in the existing folder-deletion history test exposed a Windows
path-length defect: the nested recovery/transaction directories could exceed
MAX_PATH even when the user's asset path was short enough. AssetFileHistory now
uses extended Windows paths at filesystem-call boundaries, including copying,
fingerprinting, exclusive moves, link checks and cleanup. Logical registry paths
and containment comparisons keep their original spelling. The new regression
uses a 215-character project root and checks bytes, metadata, GUID resolution,
empty directories and three Undo/Redo cycles.

A second regression reproduced an Undo failure after the original files were
parked. Rollback restored the user's files but retained a temporary transaction
directory. The transaction now removes its temporary copies when rollback
succeeds and preserves the originals for recovery if rollback itself fails.
The focused Editor suite passed 85 cases and 1,184 assertions. The Release
Editor was rebuilt against the existing Engine and opened the material reference
project through its normal startup path.

A separate live Editor run saved a persistent entity at (17, 23), entered prefab
edit mode, saved the prefab with a different transform and reopened it. Play
changed the entity to (−90, 120). Stop restored the authored transform and
Undo/Redo restored the same persistent ID. A deliberate CS1029 compile failure
preserved the callable revision, scene bytes, prefab and Undo/Redo history.
Opening a missing scene reported an error. Switching to another scene and back
preserved the saved data. Repairing the source activated revision 3. This run
invoked the actual Editor command handlers and checked their resulting state.
See the [acceptance record](Acceptance-2026-11-20.md) for evidence.

The separate named-pipe runner in `scripts/ci/backlog_editor_acceptance.py`
covers the unsaved dirty-state workflow on hosts with Editor bridge access.

### Windows scene switch and inspector history

On 26 November 2026 the Windows Release editor switched from First to Second with a selected entity. Both fixtures intentionally reused its persistent ID. Editing the second entity’s Transform 2D position from 30 to 36.6 created one history step. Undo restored 30, Redo restored 36.6, and Play/Stop preserved the authored value in Second. Transform 2D uses its registered descriptors for position, rotation and scale so Inspector gestures participate in scene history.

---
name: game-persistence
description: "Implement save systems that survive updates and crashes: versioned save schemas, migrations, atomic writes, backups, corrupt-save handling and crash diagnostics. Use when adding or changing save data, when saves break after an update, or when a crash or power loss can destroy progress."
---

# Saves and crash safety

## Saves

- Give the save a schema version and write a migration for every change. Keep a backup before migrating; no migration silently destroys data.
- Write atomically: to a temporary file, then replace. Keep the previous good copy.
- Validate on load. A save that fails validation falls back to the backup or to a clean state with a message, never to a crash.
- Reference content by stable id. For generated worlds save only the player's changes on top of the reproducible base.
- Decide per piece of state whether it is per map, per session or global.

Test: a write interrupted halfway, a corrupt file, each migration from an older version, a save that references content that no longer exists, and that saving then loading returns equal state.

## Crashes

1. Logs carry the build version and enough context to reproduce, without secrets or personal data.
2. Force interruption during save and during load and check what the next start does.
3. Reproduce the crash before fixing it, then verify the fix with the same steps.

## Done when

- Corrupt and old saves are handled safely.
- No progress is lost on an interrupted write.
- Crash reports lead to a reproduction, and their content was reviewed for privacy.

## In Funke

- Small values (settings, unlock flags): `PlayerPrefs`. Whole objects: `SaveData.Save<T>(slot, obj)` and `TryLoad<T>`. Put a `Version` field in the saved class and migrate after `TryLoad`.
- Test runs use an isolated profile: `--prefs-profile=<name>` stores PlayerPrefs and SaveData under `%LOCALAPPDATA%\<Company>\<Name>\Profiles\<name>\`, so the user's real progress is untouched. Delete test profiles afterwards.
- The `LevelProgress.cs` template keeps per-level results in one save slot keyed by level id.
- Logs: `%LOCALAPPDATA%\Funke\Logs\<exe>.log`. Crash dumps: `%LOCALAPPDATA%\Funke\CrashDumps\`. The `ai-debug-logs` and `funke-debug` skills cover finding and reading them.

## Related skills

`game-architecture`, `game-scene-architecture`, `game-async-loading`, `game-release` (patches), `game-testing`.

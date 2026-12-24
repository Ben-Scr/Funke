# Funke — agent guide

Funke is a modular 2D and 3D game engine: C++20 native core (MSVC v143 on Windows, premake) + C# scripting on .NET 10 for desktop, with Mono platform runtimes for Android, iOS and Web.
The user writes German; reason and reply in English anyway (saves tokens). Keep quotations and identifiers as they are; use the requested language for translations and localized deliverables.

## Layout

| Path | What |
|---|---|
| `Funke-Engine/` | Engine DLL (`Funke-Engine.dll`), PCH `src/pch.hpp` |
| `Funke-EditorCore/` | UI-free sources the editor, the CLI and the tests compile in directly (undo, prefabs, scripting, previews, Editor Bridge, game builds). No ImGui, no Funke.UI, and no includes from `Funke-UIEditor` |
| `Funke-EditorRuntime/` | Static lib shared by launcher/runtime; `imgui/` holds the ImGui kit and profiler panel the player compiles in |
| `Funke-Tooling/` | Static lib for editor/launcher/CLI/tests only: project creation + solution/package builds (`ProjectTooling`), package manager + registry clients, Editor Bridge. Never in `Funke-Engine.dll` or shipped games |
| `Funke-Launcher/`, `Funke-Runtime/` | Executables; Runtime is the shipped game player |
| `Funke-UIEditor/` | Source of `Funke-Editor`, the editor on every desktop platform, in C++ on the Funke.UI package (no ImGui, no C#); shares UI-free sources from `Funke-EditorCore/src`; `Build.ps1 Editor` or `UIEditor`, doc `Github-Docs/Documentation/Editor/UI-Editor.md` |
| `Funke-CLI/` | `funke.exe` command-line tool (create/build/validate/convert/prefab/sprite/package); compiles `Funke-EditorCore/src/Build/GameBuilder.cpp` and other UI-free editor sources directly |
| `Funke-ScriptCore/` | C# API (`dotnet`, SDK-style csproj) |
| `Funke-ScriptCompiler/` | Editor-only in-process Roslyn compiler for C# hot reload (Roslyn from the project's SDK, not shipped) |
| `Tests/Funke-Engine-Tests`, `Tests/Funke-Editor-Tests` | doctest suites; `Tests/Funke-ScriptCore-Tests` is xUnit |
| `packages/` | Engine packages (`funke-package.lua`) |
| `premake5.lua`, `*/premake5.lua`, `Dependencies.lua` | Project generation; `.vcxproj` files are generated and git-ignored |
| `Github-Docs/Documentation/` | User docs |
| `changes/<Section>/*.md` | Changelog fragments, merged into `CHANGELOG.md` at release (`scripts/dev/Changelog.py`) |
| `Skills/` | Agent skills, source of truth (installed into `.claude/skills` and `.agents/skills` by `scripts\dev\SyncSkills.ps1`) |

## Inner loop — use these, not raw MSBuild

```powershell
scripts\dev\Build.ps1 Engine                    # incremental; errors as path(line): code msg; log in bin-int\_agent\
scripts\dev\Build.ps1 Editor,ScriptCore         # Tests | Runtime | Launcher | CLI | ScriptCompiler | PackageTool | All also work
scripts\dev\Build.ps1 -File Funke-Engine\src\Scene\Scene.cpp   # compile one TU only (seconds)
scripts\dev\Test.ps1                            # build + run engine/editor doctest, failures only
scripts\dev\Test.ps1 -Filter "*Prefab*"         # doctest test-case filter; -Suite CSharp|All
scripts\dev\Run.ps1                             # launch Editor on a sandbox project, screenshot, close, report log warnings/errors + crash dumps (--background: never focused, behind other windows; -Foreground opts out)
scripts\dev\Run.ps1 -App Runtime -Project <dir> -Seconds 5 -Shots 3
scripts\dev\Run.ps1 -App Runtime -Project <dir> -ScreenshotAt 2s,5s -FixedStep 60   # game-time shots; -InputScript for scripted input
funke editor status --project <dir>             # Editor Bridge: drive an editor that is already open (Funke-CLI\funke.exe)
funke editor play --size 1080x2400; funke editor tap 0.5 0.4; funke editor screenshot shot.png   # offscreen, works minimized
funke editor exec "<console cmd>"; funke editor recompile; funke editor logs --level warning; funke editor stop
```

- `funke editor` (doc: `Github-Docs/Documentation/Editor/Editor-Bridge.md`) never moves/focuses windows or sends OS input; screenshots render offscreen. Only drive editors you launched yourself (`Run.ps1 -KeepOpen`) or the user asked you to; `funke editor list` shows which ones run. Exit codes: 3 busy/timeout, 4 no editor. `scripts\dev\Editor.ps1 <command> ...` runs the repo's freshly built `funke editor`.
- `Build.ps1` builds one at a time per checkout and config: a build from another session waits (`[build] waiting for the build of pid …`) instead of colliding on locked `.obj` files. It regenerates premake automatically when a new `.cpp` or a changed `*.lua` needs it, and after every build it brings `Funke-Engine.dll` and `Funke-ScriptCore.dll` up to date in every consumer output (Editor/Launcher/Runtime/tests/CLI/EngineSDK) — a stale DLL there silently hides fixes, including in game builds staged from the editor. After an engine-only build it rebuilds the prebuilt native packages (`Pkg.*.Native`) for the SDK, or every project would compile them again. It also refreshes the Launcher's own copies of `Funke-Editor.exe`, `Funke-Runtime.exe` and `funke.exe`, which the Launcher starts instead of the ones in their build folders. Outputs another session's running editor/game/test/`funke.exe` holds are renamed to `*.locked-<time>` (the process keeps running on its copy) and replaced; a link that failed on a lock (LNK1104/LNK1201) is retried once that way. Leftovers are deleted by a later build once free. Since Tracy is built with `TRACY_NO_CALLSTACK`, running apps no longer hold PDBs.
- Default config is **Release**: the user runs the Release editor (`bin\Release-windows-x86_64\Funke-Editor\`).
- Warnings are shown only for files changed in git (`-Warnings all|none` to change). C4251/C4275 are permanent noise.
- `Run.ps1` keeps every run apart, so parallel sessions don't mix: screenshots land in `bin-int\_agent\run\shots-<run id>\` (open them with Read), the run's own log in `bin-int\_agent\run\logs\<App>-<run id>.log` (engine variable `FUNKE_LOG_FILE`; `run\<App>.log` is a copy of the latest run). Runtime runs start a private snapshot of the player (`run\players\<run id>`, removed afterwards; `-NoSnapshot` opts out) and build the game against that snapshot's ScriptCore, so another session's build can't cause "C# reload refused". Without `-Project` it uses `bin-int\_agent\SandboxProject`, never the user's projects. Runtime runs use the player-data profile `agent`, so a game's real PlayerPrefs/SaveData stay untouched. Editor runs without `-Seconds` take the screenshot once `funke editor status` reports the editor loaded (+1 s, at most 8 s). Runtime runs skip `dotnet build` while the game DLL is newer than every script input.
- `Test.ps1` runs the engine and editor suites in parallel; a passing suite prints only its totals (`-VerboseOutput` for everything, full log in `bin-int\_agent\test-<Suite>.log`). The allocator's shutdown report is one line; `FUNKE_MEMORY_REPORT=1` lists the live allocations.

Full logs: `%LOCALAPPDATA%\Funke\Logs\<exe>.log` (format `[time] [logger] [level] msg`). Crash dumps: `%LOCALAPPDATA%\Funke\CrashDumps\`.

## Definition of done

1. Documentation-only changes: check references and examples; no native build. For code, use `Build.ps1` for the smallest affected target and consumers of changed public headers.
2. Keep testing small and deterministic (skill `game-test-budget`): only checks the change can break, usually 1 to 10, never a whole folder of scripted runs by default. Select relevant tests with `Test.ps1 -Suite Engine|Editor|CSharp` and a test filter when useful. Add or extend a test for changed behavior when it adds evidence.
3. Anything visible at runtime (rendering, editor UI, scene load, scripting): `Run.ps1` and look at the screenshot + reported warnings.
4. User-visible change → a changelog fragment and `Github-Docs/Documentation`. Never edit `CHANGELOG.md` directly: write `changes/<Section>/<short-name>.md` (Section: `Added`, `Changed`, `Performance`, `Fixed`, `Agent development`, `Documentation`) holding the entry as it will appear in the changelog, starting with `- `. One file per change keeps parallel sessions' commits apart. `python scripts/dev/Changelog.py check` validates, `preview` shows the merged section, `assemble` merges before a release.

## Rules that bite

- Use VS2022 MSBuild (`C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe`); `vswhere -latest` finds VS "18" (the user's IDE). VS 18 builds get their own `bin-int\<cfg>\<project>-vs18.0\` (premake/compat.lua + Directory.Build.props), because a PCH built by one install breaks the other's compiles (C2375); keep agent builds on VS2022 so they reuse `bin-int\<cfg>\<project>\`. Build `.vcxproj` files, not `-t:<proj>` on `Funke.sln` (MSB4057); the sln also can't build the SDK-style C# projects.
- Never include `Core/BuildIdentity.hpp` from a header or PCH (forces full rebuilds); use `Engine::GetVersionLong()`.
- Don't reintroduce `/Zm` or `/Zi`/`/ZI`; parallel builds depend on `/Z7` and `Directory.Build.props` defaults.
- Symbols used across the DLL boundary need `FUNKE_API`.
- Other sessions may edit and build in this tree at the same time. A sporadic `LNK1104 cannot open ...obj` is a concurrent build — rerun. Never revert changes you didn't make.
- Text with backslashes (Windows paths, `\n` in literals): edit with Edit/Write, not sed/heredoc via Bash.
- Style: PascalCase methods, `m_`/`s_`/`k_` prefixes, `FNK_*` logging/assert macros; terse "why" comments only (see skills `funke-code-style`, `funke-comment-style`).

## Git

Commit only when asked. Author and committer are both `Ben-Scr <180831368+Ben-Scr@users.noreply.github.com>`, set per command (`git -c user.name=Ben-Scr -c user.email=180831368+Ben-Scr@users.noreply.github.com commit`), and pushed with the `Ben-Scr` gh account. Never add Co-Authored-By/Claude/AI lines to commits or PRs.

## Skills

**`Skills/` is the source of truth.** Edit skills there, then run `scripts\dev\SyncSkills.ps1`, which installs every folder with a `SKILL.md` flat into `.claude/skills/` and `.agents/skills/` and removes installed skills that no longer exist in `Skills/` (`-Check` only reports). Never edit the installed copies. Skill names are unique across the whole tree. After changing skills, run `scripts\dev\Test.ps1 -Suite Skills` (also part of `-Suite All`): it checks frontmatter, that component keys in JSON examples are keys the engine reads, that complete C# examples (package ones too, against the package sources) compile against the built ScriptCore without FNK analyzer warnings, that complete WGSL shaders pass `funke validate`, Bolt examples `bolt check`, and native game scripts the project CMake build (in `bin-int\_agent\SkillCheckProject`). Mark a deliberately wrong example with `<!-- skill-check: skip -->` on the line above its fence.

| Branch | Covers | Entry point |
|---|---|---|
| `Skills/funke/engine/` | engine work: components, systems, serialization, scene workflow, engine scripting, rendering, editor panels, profiler, debugging, code and comment style, packages, building | `funke-build-engine`, `funke-code-style` |
| `Skills/funke/game/` | making a game or phone app with Funke: briefs, scenes and prefabs, Data Assets, UI, art, keeping games modular | `funke-make-a-game`, `funke-game-structure` |
| `Skills/funke/project/` | project files, assets, building and shipping, file formats, troubleshooting | `funke-authoring-files`, `funke-troubleshooting` |
| `Skills/funke/scripting/` | the C# game API: what exists and what does not | `funke-scripting-guide` |
| `Skills/funke/components/` | each built-in component: purpose, settings, tested recipes, mistakes | `funke-components-guide` |
| `Skills/funke/native/` | native C++ game scripts; performance-critical game code goes here | `funke-native-performance` |
| `Skills/funke/shaders/` | WGSL shaders and materials | `funke-shader-authoring` |
| `Skills/funke/cli/` | the `funke` command line, editor bridge, automated runs and tests | `funke-cli` |
| `Skills/funke/packages/` | optional packages (tween, tile maps, audio mixer, navigation, networking) | `funke-packages-guide` |
| `Skills/funke/bolt/` | the Bolt script language | `funke-bolt-scripting` |
| `Skills/game-development/` | engine-neutral game craft: design, art, animation, UI, audio, testing | `game-dev-guide` |

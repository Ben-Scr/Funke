# Package update rollback verification — December 2026

QAL-028 remainder, checked on 11 December 2026 on Windows x64 Release from `9cad085a` plus the working changes (other changes in the tree were in progress at the same time). It follows the [November download and archive verification](Download-Verification-2026-11.md). All registries are loopback fixtures; no external service was contacted, no package was published.

## Code path under test

The Package Manager's **Update** button calls `PackageManagerPanel::HandleRegistryInstall(name, update = true)`. The console commands `package.update <name>` and `package.install <name>` call the same handler (no parallel implementation), so the Editor Bridge can drive it without clicks: `funke editor exec "package.update Probe.Rollback"`, then poll `package.status Probe.Rollback`. `FUNKE_PACKAGE_REGISTRY_URL` points the editor at the loopback `index.json`; that registry gets its own cache file (`index.override.json`), so the real registry cache is never replaced.

From there the operation runs `StartRegistrySteps` → `RunRegistryInstallSteps` (download and extraction through `Funke-PackageTool registry-download`, then the name and version check) → `PollCloudInstallTask` (lock and package references) → the package build (`FunkeProject::AutomateForProject`) → `PollAutomationTask` (`PackageHost::LoadInstalled` and the load check). A `PackageUpdateTransaction` stays open across all of these steps and is committed only after the build and load succeed.

## Defects found and fixed

- **Update failures after the download left the project on the new release.** The backup was deleted as soon as the archive was verified, then the lock and `FunkePackages.props` were rewritten. A failed package build or native load only rolled back a freshly added package's allow-list entry, never an update. Now package folders, `packages-lock.json`, `FunkePackages.props`, the `.csproj` and the package build outputs (`.funke/build/packages/bin/<cfg>/Pkg.<Name>` and `Pkg.<Name>.Native`) return to their earlier bytes, dependencies added by the operation are removed, and replaced packages are rebuilt.
- **A wrong archive left a foreign folder in `Packages`.** The old rollback found folders by the expected manifest name, so an archive whose single folder held a different package stayed installed beside the restored one. Folders created by each download step are now recorded from a directory listing before and after the step.
- **Build outputs of a rejected native release stayed loadable.** `PackageHost` also loads `Pkg.<Name>.Native` from the project build folder, so a restored managed-only release could pick up the rejected DLL again on the next load. The output folders are captured before the update and restored. After the native load scenario the `Pkg.Probe.Rollback.Native` folder is gone.
- **The editor's C# compiler kept the old package API after a successful update.** The in-process Roslyn session kept metadata references for as long as the project files were unchanged, but a package update rebuilds the DLL at the same path. In an earlier harness run, `OnlyInB()` failed with CS0117 after a successful update. The session now reloads references whose file changed. `ScriptCompilerTests.DependencyRebuiltBehindAnUnchangedProjectIsCompiledAgainst` fails without the fix and passes with it.
- **Package work only advanced while the Package Manager window was open.** Its polling ran in `Render()`. Downloads, builds and rollbacks now advance every frame once the panel has been used. All harness runs drove the panel with its window closed.

A failed fresh install now uses the same transaction. The downloaded folders, lock and references are restored as well as the allow-list entry. Previously the lock kept the entry; this was found by reading the code and was not reproduced on the old build. `project.json` is not restored byte for byte, because the editor rewrites it when it removes the allow-list entry. The harness compares its package list instead.

## Executed evidence

`scripts/ci/package_update_rollback_test.py` creates a sandbox project under `bin-int/_agent/qal028/<run>`, starts a private editor (`--background --mute`, own `FUNKE_USER_DATA_ROOT`) and installs release A of `Probe.Rollback` (C# layer) through `package.install`. It then runs each failure scenario through `package.update` and compares the result with the A snapshot: hashes of every file under `Packages/`, `packages-lock.json`, `project.json`, the `.csproj`, every built `*Probe.Rollback*.dll` under `.funke`, the installed version, the allow-list, the loaded package list and an empty `.funke/package-backup`. After each scenario a game script that calls `OnlyInA()` (only in A) must compile through `funke editor recompile`.

Runs `run6` and `run9` (the final script): 8 of 8 scenarios passed, then the valid update passed. They took 50.9 s and 69.8 s.

| Scenario | Failure point | Result |
|---|---|---|
| 404 for the archive | download | restored, script compiles, error shown |
| SHA-256 mismatch | download (integrity) | restored |
| Corrupt CRC-32 in the archive | extraction | restored |
| Archive holds `Probe.Impostor` | post-extraction check | restored, foreign folder removed |
| Archive says 3.0.0, registry 2.0.0 | version check | restored |
| C# syntax error in release B | package build | restored and rebuilt; A's assembly hash unchanged |
| Native layer whose `DllMain` fails | native load (`OS loader returned null`) | restored and rebuilt; native output removed |
| Read-only `packages-lock.json` | post-install lock write | restored and rebuilt |
| Valid release B | — | 2.0.0 installed, lock has 2.0.0 with the archive SHA-256, no backup left, assembly changed, script using `OnlyInB()` compiles |

`Funke-Editor-Tests` has 8 new `PackageUpdateTransaction` cases. They cover byte-exact restore after a build failure, download and extraction failures, wrong-name and wrong-version archives, a multi-step update with a new dependency, commit, rollback of an abandoned transaction, refusal for engine packages, an earlier interrupted backup that is left alone, build output restore, and the size limit. All 18 package-related editor doctests passed. All 19 `ScriptCompilerTests` passed.

## POSIX

WSL 2 Ubuntu is available (kernel 6.6.87.2, .NET runtime 10.0.15, Python 3.14.4). The download and archive suite ran there with the portable `Funke-PackageTool.dll` on ext4. 35 tests passed and 1 was skipped (the Windows junction case) in 68 s. These include three new POSIX link cases: a symlinked `unzip` destination, a symlinked ancestor, and `registry-download` into a symlinked `Packages` folder. Each is rejected with `Linked extraction destination is not supported`. On Windows the same suite passed 33 tests and skipped 3 (the POSIX-only cases).

**Blocked:** the editor rollback path (`PackageUpdateTransaction`, Package Manager, package build) was not run on Linux or macOS. The only Linux build on this machine is the pre-rename checkout `~/Index` at `29bd8b4` (11 October, `Index-*` binaries). Building the current tree for Linux was not attempted, and no macOS machine is available.

## Network paths

The loopback administrative share `\\localhost\C$` was reachable from the agent session without elevation (`IsInRole(Administrator)` was false). Results:

- Transaction doctests with `TMP`/`TEMP` on the share: 8 of 8 passed. A control run with an unreachable UNC host failed, which shows that the tests use `TMP`.
- Download and archive suite with its fixtures on the share: 32 passed and 4 skipped in 83 s. The skips are the three POSIX-only cases and the junction case, because a junction cannot be created through SMB.
- Editor harness with the project on the share: **blocked**. Installing release A already fails at package workspace generation. `premake5` 5.0.0-beta5 cannot create folders under `//localhost/C$/...` (`unable to write file to .../FunkeProjectPackages.sln`). If that folder is created first, the next generated folder fails in the same way. As a result, no package with a build step can be installed or updated in a project on a UNC path. The install rollback restored the project: no package folder, no lock, an unchanged package list and no build outputs. Mapped network drive letters were not tested.

## Recheck on 13 December 2026

Windows x64 Release, `1761d7f6` plus the working changes. Editor, CLI, PackageTool, ScriptCore and ScriptCompiler were built before concurrent work began moving the package and project sources from `Funke-Engine` to `Funke-Tooling`. That move is not covered by this recheck.

- `python scripts/ci/package_update_rollback_test.py`: passed (`bin-int/_agent/qal028/run-1213-win`, 67.3 s). All 8 failure scenarios restored release A, and game scripts still compiled after each one. The valid update then installed 2.0.0 and changed the assembly, with no backup left behind.
- `scripts\dev\Test.ps1 -Suite Editor` with the build-output, package-installer and `PackageUpdateTransaction` cases: 42 of 42 passed.
- `python -m unittest scripts.ci.package_download_adversarial_test`: 33 passed, 3 skipped (POSIX-only), 73.7 s.
- UNC: `premake5 --file=premake/project-packages.lua --funke-project=<project on \\localhost\C$> vs2022` still fails with `unable to write file to '//localhost/C$/.../FunkeProjectPackages.sln'`. The result is the same for backslash and forward-slash input because premake normalizes both forms. The editor harness on a UNC project stays blocked.
- POSIX editor rollback: **still blocked**. A Linux build of the current tree was attempted in WSL (a copy that reused `~/Index`'s Dawn and SDL artifacts, which have the same pins). It failed because the copy caught the package sources mid-move to `Funke-Tooling`. A second sync was aborted, and the host disk was too full to try again. The editor rollback has not run on Linux or macOS.

## Linux run on 22 December 2026

Linux x86_64 Release in WSL2 (Ubuntu 26.04, kernel 6.6.87.2) under Xvfb with software Vulkan, built from a snapshot of `ab84ade4` plus the working changes. The harness was ported to POSIX: the failing native library refers to an undefined symbol instead of failing in `DllMain`, and `lock-write-failure` makes the project folder read-only, because POSIX replaces a read-only file.

| Run | Platform | Result |
|---|---|---|
| `rb-163023` | Linux, before the fix | 8 of 9 restored. `lock-write-failure` and the valid update failed |
| `rb-163838` | Linux, after the fix | 9 of 9 restored, valid update passed, 70.8 s |
| `run-20261222-win` | Windows x64, same harness and fix | all scenarios and the valid update passed |

**Defect found and fixed.** Once a release with a native layer had been rolled back, every later package build failed with `No rule to make target 'Pkg.Probe.Rollback.Native'`. The generated project of the rejected layer stays on disk, and the package build passed every project it found to `make`. It now builds only projects that the generated solution lists (`FunkeProjectBuild.cpp`). A package that drops its native layer in a normal update hits the same path.

Still open: macOS and a real remote SMB server.

## Recheck on 16 December 2026: failed package initialization

Windows x64 Release, `700a8ac3` plus the working changes. `FunkePackage_OnLoad` returning non-zero used to keep the library loaded and listed in `PackageHost::GetLoaded()`, so `ShouldRollbackAfterLoad` saw the package as loaded and the update committed. Now such a package is unloaded again (`FunkePackage_OnUnload` runs, owner registrations are removed) and recorded in `PackageHost::GetLoadFailures()`, so the existing check rolls the update back; the error names the returned value.

The harness gained a ninth scenario, `native-init-failure`: release B builds a `native_standalone` layer whose `FunkePackage_OnLoad` returns 1.

| Run | Project location | Result |
|---|---|---|
| `run-20261216-145515` | `bin-int/_agent/qal028/` (local) | 9 of 9 restored (loaded package list included), valid update passed, 65.4 s; `loadFailures` empty after the rollback |

Not run: the new scenario against the previous `PackageHost` (the same file carries other uncommitted work); the expected failure there is a committed 2.0.0 instead of a restore. Linux and macOS remain open as below.

## Recheck on 14 December 2026

Windows x64 Release, `bd62b08e` plus the working changes, after editor-only code moved to `Funke-Tooling` (`ProjectTooling::`). `scripts\dev\Build.ps1 Editor,CLI,PackageTool,ScriptCore,ScriptCompiler`, then `Build.ps1 Editor` again after the fixes below. All registries were loopback fixtures.

### Fixed

- **Package workspaces could not be generated on a UNC path.** premake 5.0.0-beta5's `os.mkdir` drops the leading `//` of a UNC path. It creates `\\host\share\dir` as `<current drive>:\host\share\dir` and still returns true, so the next file write fails with `unable to write file`. Earlier runs had left an empty `C:\localhost\C$\...` tree this way; it has been removed. `os.isdir` and file writes handle UNC paths correctly. `premake/compat.lua` now replaces `os.mkdir` on Windows for UNC paths (`\\host\...` or `//host/...`, not `\\?\` or `\\.\`) with `cmd mkdir` and checks the result with `os.isdir`. Paths that contain `%` or `"` are refused. The workspace is still generated in place, so its paths are unchanged.
- **On a mapped drive, every C# recompile fell back to a separate `dotnet build`.** The editor passed `std::filesystem::canonical(<game>.csproj)` to the in-process compiler. On Windows that resolves `Q:` to `\\localhost\C$`, while the output path kept `Q:`. `CompilerHost` refused every compile because the MSBuild output differed from the editor's (25 times in one harness run), and the extra build ran alongside package rollbacks. In that run the `lock-write-failure` scenario rebuilt release A with different bytes. `ScriptBuiltInHosts.cpp` now uses `absolute().lexically_normal()`, which is the form the output path already used.

### Executed evidence

| Run | Project location | Result |
|---|---|---|
| `run-1214-win4` | `bin-int/_agent/qal028/` (local) | 8 of 8 restored, valid update passed, 60.7 s |
| `run-1214-unc2` | `\\localhost\C$\...\qal028\` | 8 of 8 restored, valid update passed, 83.7 s |
| `run-1214-mapped` | `Q:` = `net use Q: \\localhost\C$ /persistent:no` | 7 of 8. `lock-write-failure` restored sources, lock and references, but rebuilt A's DLL with different bytes; 25 compiler fallbacks (before the `ScriptBuiltInHosts` fix) |
| `run-1214-mapped2` | same mapping, after the fix | 8 of 8 restored, valid update passed, 98.6 s, no compiler fallback |
| `run-1214-win5` | local, final harness and build | 8 of 8 restored, valid update passed, no compiler fallback, 95.2 s |

Commands: `python scripts/ci/package_update_rollback_test.py --root <dir>` with `<dir>` local, `\\localhost\C$\Users\...\bin-int\_agent\qal028\run-1214-unc2` or `Q:\Users\...\run-1214-mapped2`. Neither the UNC share nor the drive mapping needed elevation. The mapping was removed afterwards with `net use Q: /delete`. `/persistent:no` also changes the user's sticky `net use` default, so it was set back with `net use /persistent:yes`.

Earlier runs that day (`run-1214-win` to `run-1214-win3`, `run-1214-unc`) failed because concurrent sessions rebuilt `Funke-ScriptCore` during the run. Hot reload was then refused, or the rollback rebuilt A against the new ScriptCore. They show no rollback defect. If `bin/<cfg>/Funke-ScriptCore/Funke-ScriptCore.dll` differs from the copy in `Funke-Editor/`, run `Build.ps1 ScriptCore` before the harness.

Harness changes: `--root` is no longer resolved (`Path.resolve()` turned a mapped or subst drive back into its target). A run now fails with `script-compiler-path-mismatch` if the editor log reports that the in-process compiler refused the project path.

Tests:

- `python -m unittest scripts.ci.test_premake_unc_paths` (new): generates a package workspace through `\\localhost\<drive>$` with backslash and forward-slash paths. It checks for the `.sln` and `.csproj` and that nothing was created under `<drive>:\localhost`. 2 of 2 passed. Both fail with the earlier `compat.lua`. The test is skipped if the share is unreachable.
- `scripts.ci.test_native_abi_metadata` and `scripts.ci.test_macos_premake` (they use `compat.lua`): passed.
- `scripts\dev\Test.ps1 -Suite Editor -Filter "*ackage*,Build output*,Game exports*"`: 33 of 33 passed.

### Still open

- **Linux and macOS editor rollback: not run** (Linux has since passed, see [22 December](#linux-run-on-22-december-2026)). The host had 6.5 GB free. A Linux build of the current tree in WSL needs a full engine build in the WSL disk on the same drive, which an earlier attempt filled. No macOS machine is available.
- The mapped-drive check used a mapping of the local admin share, not a remote SMB server.

## Remaining risks

- Updating a native package that is already loaded was not exercised. Its DLL stays locked while the editor runs, so the package build is expected to fail and roll back, and release B would only apply after a restart.
- Closing the editor during the package build waits for the build and then rolls the update back, even if the build succeeded.
- Build outputs larger than 512 MiB per package are not captured. A failed update rebuilds them instead of restoring their exact bytes.
- An editor crash between moving the old folder aside and the commit leaves it in `.funke/package-backup/update-<time>/`. Nothing restores it automatically.
- Modules enabled by a failed fresh install stay enabled. This behaviour predates these changes.

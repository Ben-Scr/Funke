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

## Remaining risks

- Updating a native package that is already loaded was not exercised. Its DLL stays locked while the editor runs, so the package build is expected to fail and roll back, and release B would only apply after a restart.
- Closing the editor during the package build waits for the build and then rolls the update back, even if the build succeeded.
- Build outputs larger than 512 MiB per package are not captured. A failed update rebuilds them instead of restoring their exact bytes.
- An editor crash between moving the old folder aside and the commit leaves it in `.funke/package-backup/update-<time>/`. Nothing restores it automatically.
- Modules enabled by a failed fresh install stay enabled. This behaviour predates these changes.

# License inventory: 2026.1.0-beta.1 artifacts

Status: 7 December 2026 (QAL-029). This page records what the `v2026.1.0-beta.1` draft artifacts actually contain and which license and notice files they carry, compared with [THIRD_PARTY_LICENSES.md](../../../THIRD_PARTY_LICENSES.md). The same data is available as JSON in [Evidence/license-inventory-beta1-67e570bf.json](Evidence/license-inventory-beta1-67e570bf.json).

**Scope:** commit `67e570bf2940b975185d0f000aba01aafe6ffbd6`, tag CI run [43692056238](https://github.com/Ben-Scr/Funke/actions/runs/43692056238), release status `unsigned-preview-draft`. Later commits are not inventoried. The page is a technical inventory, not legal clearance. Items that need a decision by the rights holder are listed under [Open items](#open-items).

## Artifacts examined

| Artifact | SHA-256 | How it was examined |
|---|---|---|
| `Funke-Editor-2026.1.0-beta.1-Windows-x64.zip` | `995b744bbdf66616cbaa73e387b645f13965130f6f12a2eefc855e92012762e7` | Extracted, 1906 files |
| `Funke-Editor-2026.1.0-beta.1-macOS-arm64.tar.gz` | `9363666c50b8c41afebc53d4a707da974ee52cdbd4538bf5e7b5aeb5fcc87f3b` | Extracted, 1909 files |
| `FunkeSetup-2026.1.0-beta.1-Linux-x64.run` | `b314af8ce937110c227ffb63539ccc6c7edbfd9aaf5028ef373d6e94a71fb19f` | Payload manifest only (1906 files with hashes) |
| `FunkeSetup-2026.1.0-beta.1-macOS-arm64.dmg` | `f8c007465b02131791f0a2714f00c965084dfb781400c40c85548a470d10340c` | Payload manifest only (1914 files with hashes) |
| `FunkeSetup-2026.1.0-beta.1-Windows-x64.exe` | `7e7dbe6d89712744ad0bb3e3147a6bc075c9995dfd482d06fc6b7ba5245654c0` | Not opened: 7-Zip cannot list the Inno Setup payload. Only its `.manifest.json` and `.dependencies.json` were read. |
| `Funke-Editor-2026.1.0-beta.1-Linux-x64.tar.gz` | `ef4d691c628dd23f97192c69cbd0fffeaf8a707f8f5c920b6cec94cc7ae31a10` | Not inspected (1 GB); the Linux installer manifest covers the same payload |

Local hashes of the downloaded files match `SHA256SUMS` and the provenance record.

## License folders in the artifacts

Every inspected payload contains `EngineSDK/Licenses/`, plus a copy at `EngineSDK/Runtime-Development/Licenses/` and `EngineSDK/Runtime-Dist/Licenses/`. All three copies are identical. Exported games copy the runtime's `Licenses/` folder (`GameBuilder.cpp`). The folder holds 20 component folders, the Funke `LICENSE.txt` and `THIRD_PARTY_LICENSES.md`, the .NET license files, and 38 files under `Dawn-Third-Party/`. `scripts/CopyEngineSdk.py` stages them.

The editor root itself has no `Licenses/` folder; its notices are under `EngineSDK/Licenses/`. Windows files use CRLF and POSIX files use LF, so their hashes differ while the text is the same. Each component's license file is present in all four inspected payloads.

## Components

"Engine library" means `Funke-Engine.dll` (Windows), `libFunke-Engine.so` (Linux) or `libFunke-Engine.dylib` (macOS), in the application root and in both runtimes.

| Component | Shipped as | Version / pin | License (shipped file) | Notice shipped | Gap |
|---|---|---|---|---|---|
| Funke | All executables, engine library, ScriptCore, PackageTool, ScriptCompiler | 2026.1.0-beta.1 | MIT (`Funke/LICENSE.txt`) | yes | none |
| Dawn / Tint | Windows: in `Funke-Engine.dll`. Linux/macOS: separate `libwebgpu_dawn.so` / `.dylib` | Dawn `59b2d583` (`scripts/dawn/dawn-revision.txt`) | BSD-3-Clause (`Dawn/LICENSE`) | yes | THIRD_PARTY_LICENSES described static linking only (fixed) |
| Dawn third-party | Linked into Dawn | As fetched for Dawn `59b2d583` | Apache-2.0 / BSD / MIT per file (`Dawn-Third-Party/**`) | yes | See open item 4 |
| SDL3 | `SDL3.dll`, `libSDL3.so.0`, `libSDL3.0.dylib` | 3.4.18 (submodule `829a65d7`, DLL version 3.4.18.0) | zlib (`SDL3/LICENSE.txt`) | yes | Linux/macOS file names were missing (fixed) |
| .NET host (nethost) | `nethost.dll`; `libnethost.dylib`; static `libnethost.a` on Linux | 10.0.10, commit `f7d90799` | Windows: Microsoft .NET Library license terms. Linux/macOS: MIT (`DotNet/LICENSE.txt`) | yes | Text depends on the build machine (open item 1) |
| Tracy client | `Tracy.dll` / `libTracy.so` / `libTracy.dylib` (editor and Development runtime, not Dist) | 0.13.3, submodule `9965aff7` | BSD-3-Clause | yes | Linux/macOS file names were missing (fixed) |
| Box2D | Engine library | 3.2.0, submodule `8c65dcb9` | MIT | yes | none |
| Jolt Physics | Engine library | 5.6.0, submodule `e77f1755` | MIT | yes | none |
| EnTT | Engine library | 4.0.0, submodule `1333fa53` | MIT | yes | none |
| GLM | Engine library | 1.1.0, submodule `6f14f479` | MIT or Happy Bunny | yes | none |
| Dear ImGui (docking) | Engine library, Editor, Launcher | 1.92.8 WIP, submodule `dc5c6b36` | MIT | yes | none |
| ImGuizmo | Editor / engine library | 1.10+3, submodule `be8aa4ae` | MIT | yes | none |
| magic_enum | Engine library | 0.9.8, submodule `1384769c` | MIT | yes | none |
| miniaudio | Engine library | 0.11.25, submodule `9634bedb` | Unlicense or MIT-0 | yes | none |
| KEMAR HRTF data | Engine library | vendored `External/kemar` | Free use; the authors must be cited | yes | none |
| spdlog | Engine library | 1.17.0, submodule `a2976707` | MIT | yes | none |
| stb | Engine library | submodule `31c1ad37` | MIT or public domain | yes | none |
| LZ4 | Engine library | 1.10.0 (`vendor/lz4`) | BSD-2-Clause, copyright 2011-2020 | yes | Copyright years were wrong (fixed) |
| Zstandard | Engine library | 1.5.7 (`vendor/zstd`) | BSD-3-Clause | yes | none |
| concurrentqueue | Engine library | Vendored, version not pinned | Simplified BSD or Boost-1.0 | yes | none |
| MD4C | Editor | 0.5.2 | MIT | yes | none |
| RapidXML | Engine library (csproj parsing) | 1.13 | Boost-1.0 or MIT | yes | none |
| Premake | `EngineSDK/premake5.exe` / `premake5` | 5.0.0-beta5 (`vendor/bin`; Windows SHA-256 `2a2dadb4…`) | BSD-3-Clause (upstream `LICENSE.txt` at tag `v5.0.0-beta5`) | **no** | Not listed before (entry added). Its license text is not shipped (open item 2). |
| IBM Plex Sans Condensed | `FunkeAssets/Fonts/` (application and both runtimes) | Not pinned | OFL-1.1; `OFL-1.1.txt` is next to the font | yes | none |
| Rubik (variable, upright and italic) | `FunkeAssets/Fonts/` | Not pinned | OFL-1.1; `OFL-Rubik.txt` is next to the font | yes | `Licenses/Fonts/LICENSES.md` links to OFL texts that are not in that folder (they are next to the fonts) |

Checked and not shipped: Roslyn (`Funke-ScriptCompiler.deps.json` lists only the project itself), NuGet dependencies (every `deps.json` lists only its own project), Mono and the Android/iOS/Web runtimes, the Bolt runtime, the Visual C++ runtime DLLs, and Noto Sans CJK, which is downloaded on demand.

### Windows setup extras (from its manifests)

| Item | Version / hash | Evidence | License text verified in setup |
|---|---|---|---|
| .NET SDK installer `dotnet-sdk.exe` | 10.0.403, SHA-512 `cca8d827…` | `.dependencies.json` | no (setup not opened) |
| VC++ Redistributable x64 / x86 | 14.51.36247.0 | `.dependencies.json` | no |
| Inno Setup (compiler; supplies the setup and uninstaller code) | 6.7.3 | `.dependencies.json` | no |
| Funke.AudioMixer 1.1.1, Funke.Cryptography 0.1.0, Funke.Serialization 0.1.1, Funke.Tween 1.0.0 | Catalog hashes match the local `Index-PackageRegistry/dist` zips | `.manifest.json` | Catalog says MIT; the archives contain no license text |
| Funke.Networking 1.0.0 | Catalog hash matches the local zip | `.manifest.json` | Contains LiteNetLib 2.1.4 `LICENSE.txt` (MIT, © 2025 Ruslan Pyrch). The package itself has no license text. |

The Linux and macOS payloads contain no `EngineSDK/packages`.

### First-party assets

The editor glyph icons are generated with ImageGen (see [Interface-Icons](Interface-Icons.md)). The templates contain only scenes, `template.json` and `Help.md`, and the localization files are first-party. No attribution file exists for `Textures/Editor/PlatformIcons/` (android, ios, linux, macos, visionos, web, windows), `Textures/Default/` or the Funke icons and wordmark (open item 6).

## Asset Library

Catalog `Ben-Scr/Funke-AssetLibrary` `index.json` at `555cc0fd`. None of the project archives were downloaded for this inventory.

| Entry | Version | Declared license | Evidence | Status |
|---|---|---|---|---|
| NeonStack | 1.0.0 | MIT | Catalog only | Declared, archive not inspected |
| Voxtau | 1.0.0 | MIT | Catalog only | Declared, archive not inspected |
| FunkeBench | 1.0.0 | MIT | Local staging copy has an MIT `LICENSE` | Declared |
| **Aetherwild** | 1.0.1 (archive `89580300…`) | **NOASSERTION** | Set at 1.0.0 (`23d3f59`) and kept in 1.0.1 (`555cc0f`). The release notes say the status "remains NOASSERTION". The repository has no Aetherwild folder and no LICENSE, and no local archive copy exists. The Launcher shows "License: NOASSERTION" and does not block imports. | **Unclear. Excluded from any release claim until the rights holder documents a license.** |

No license was assigned or inferred for Aetherwild. Separately, the `fonts-v1` release (`NotoSansCJK-Regular.ttc`, downloaded on demand by the editor) states OFL-1.1 in its release text but has no license file asset. [Third-Party-Libraries](../Reference/Third-Party-Libraries.md) says Noto Sans CJK attribution is in the repository's notices, but neither notice file mentions it.

## Changes made

- `THIRD_PARTY_LICENSES.md`:
  - Linked this page.
  - Corrected the LZ4 copyright years from the shipped file.
  - Added the Linux/macOS file names for Dawn, SDL3, Tracy and nethost.
  - Added Premake.
  - Replaced the unverified statement that Dawn's third-party notices are not needed in binary distributions with a description of what the artifacts actually ship.

## Follow-up of 11 December 2026

This pass worked on the open items that need no decision by a rights holder. It changed the repository at `9cad085a` with uncommitted changes. It did not change the beta.1 artifacts above. The changes take effect only in newly staged SDKs.

| Item | Result |
|---|---|
| 1. .NET license text | The Windows SDK and runtimes, and every exported game, now ship the same `Licenses/DotNet/` on all build machines. `scripts/CopyEngineSdk.py` copies the pinned MIT `LICENSE.TXT` and `THIRD-PARTY-NOTICES.TXT` of `dotnet/runtime` `v10.0.0` from [vendor/licenses/DotNet](../../../vendor/licenses/DotNet), no longer from the build machine's `dotnet` root. The basis is that `nethost` is the only redistributed .NET file. Its NuGet pack `Microsoft.NETCore.App.Host.<rid>` declares `MIT` (checked for 10.0.14, `win-x64` and `osx-arm64`). Microsoft's [Windows license list](https://github.com/dotnet/core/blob/main/license-information-windows.md) does not name it. That list does name `coreclr.dll` and `Microsoft.DiaSymReader.Native.*.dll` under the ".NET Library" license, and both are in the shared framework. A game export with **bundled .NET runtime** copies that framework from the exporting machine. Its `dotnet/` folder therefore keeps that installation's own `LICENSE.txt` and `ThirdPartyNotices.txt`, which is unchanged; on Windows these are the ".NET Library" terms. Regression test: `test_dotnet_and_premake_notices_come_from_the_repository_not_the_build_machine` in `scripts/ci/test_sdk_staging.py`. |
| 2. Premake | [vendor/licenses/Premake](../../../vendor/licenses/Premake) contains Premake's BSD-3 text from tag `v5.0.0-beta5`, plus the texts for Lua 5.3.5, libcurl 8.11.0-DEV (curl's `COPYING` at `curl-8_11_0`), zlib 1.2.8, libzip and Mbed TLS. Apart from Mbed TLS, the `contrib/` folders in Premake contain no license files. The Lua, zlib and libzip texts are therefore taken from the license blocks in their headers. A string search of the shipped Windows `premake5.exe` (SHA-256 `39e57a37…` before the manifest merge) finds Lua 5.3.5, libcurl with Schannel, zlib's inflate messages and libzip's `TORRENTZIPPED-` marker. It finds no Mbed TLS. This matches Premake's build script: Mbed TLS is used only on Linux. The files are staged as `Licenses/Premake/`, and `Premake/LICENSE.txt` is now a required file in `scripts/sdk_manifest.py`. The Linux and macOS binaries were not inspected. Sources and evidence are in [vendor/licenses/README.md](../../../vendor/licenses/README.md). |
| 3. Windows setup terms | The texts were collected, but nothing was decided. **Inno Setup** 6.7.3: Jordan Russell's license permits any use, including commercial use. Its conditions apply to redistributing Inno Setup itself, and installers built with it need no notice. **VC++ Redistributable**: section 4 ("Distributable Code") of the Visual Studio 2022 Community terms permits distributing files on the [redistribution list](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution). The conditions include adding significant primary functionality, end-user terms at least as protective, and no Microsoft trademarks in product names. The list names the `VC\redist` folder and limits the downloadable Redistributable package to licensed Visual Studio users. It does not name `vc_redist.x64.exe` or `vc_redist.x86.exe` explicitly. **.NET SDK installer** 10.0.403: the installation root's `LICENSE.txt` contains the ".NET Library" terms ("Distributable Code" with similar conditions). A copy is kept in `bin-int/_agent/release/qal-029/`. |
| 4. Dawn third-party set | Not changed. |
| 5. Package license texts | Unchanged. The archives pinned in `installer/windows/packages.lock.json` for AudioMixer, Cryptography, Serialization, Tween and Networking contain no license file of their own. Only `funke-package.lua` and, for Networking, LiteNetLib's `LICENSE.txt` are included. The catalog says `MIT`. The registry clone (`55b80a1`) has `LICENSE.txt` files only for other packages, such as Funke.Physics, with "Copyright (c) 2026 Ben Schneider". Adding a license file requires a new package release, because the hashes are pinned. |
| 6. Asset provenance | **Noto Sans CJK:** [OFL-NotoSansCJK.txt](../../../Funke-Runtime/FunkeAssets/Fonts/OFL-NotoSansCJK.txt) was added, with the text from `notofonts/noto-cjk` `Sans/LICENSE` at `a99a4354`. It records the copyright from the name table of the downloaded font: Version 2.004, © 2014-2021 Adobe, SHA-256 `b76b0433…`, identical to the `fonts-v1` asset. `Fonts/LICENSES.md` describes the font, and all font license texts are now also staged as `Licenses/Fonts/`. Previously only `LICENSES.md` was staged there, and exported games could lose the OFL texts because asset pruning keeps only the IBM Plex TTF. **Platform icons:** unresolved. The seven PNGs were first committed on 24 May 2026 (`89937de4`) with the message "Update" and no source. `android.png` (Android robot head) and `linux.png` (Tux) carry PNG creation dates of 28 November 2025 and 11 January 2026, before the repository existed, so they were obtained elsewhere. The marks belong to third parties. **Default textures:** simple geometric shapes. Nine came in with the first commit of this history (`78d7b163`, 1 May 2026, "Initial commit: rename Bolt -> Axiom"), and `Spike`, `SpikeBorder` and `SquareBorder` on 4 June 2026 (`5e7e8e71`). The history before 1 May 2026 is not in this repository. |
| 7. Aetherwild | Unchanged and still unresolved: `NOASSERTION` in `Funke-AssetLibrary` `index.json` (`d89336d`). Its catalog description says no project-wide reuse license has been declared. Nothing in this repository bundles it. The installer, release assets and package catalog contain no Aetherwild file, and no code assigns it a license. It is mentioned only in this inventory, in its evidence JSON, and as a hash-checked source in `Engine-Core/Navigation-and-Worlds.md`. That page makes no license statement. |

## Open items

These need a decision by the owner or rights holder. Items 1, 2 and 6 were partly resolved by the [follow-up](#follow-up-of-11-december-2026); the questions that remain are listed there and in the release report.

1. **.NET license text on Windows.** `Licenses/DotNet/LICENSE.txt` comes from the build machine's dotnet install root. On Windows it is "Microsoft .NET Library" license terms with distribution conditions; on Linux/macOS it is MIT. `THIRD_PARTY_LICENSES.md` lists nethost as MIT. Decide which terms apply to the shipped `nethost.dll` and which text to ship. Game exports that bundle the private .NET runtime copy the exporting machine's `LICENSE.txt` and `ThirdPartyNotices.txt` in the same way; no exported game was inventoried.
2. **Premake.** Premake's BSD-3-Clause text is not in any artifact. Upstream also bundles curl, libzip, Lua, mbedtls and zlib sources; whether the shipped binary contains them was not checked.
3. **Windows setup.** The Microsoft redistribution terms for the bundled .NET SDK and VC++ installers, and the Inno Setup license, are not verified against the setup contents.
4. **Dawn third-party set.** The set differs between Windows and POSIX and includes build-only and non-license files. Which components are actually linked has not been determined per component.
5. **Package license text.** The five setup packages rely on the catalog's "MIT" entry and ship no license text of their own.
6. **Asset provenance.** The provenance and trademark status of the platform icons, the default textures, and Noto Sans CJK (with its license file) must be documented.
7. **Aetherwild.** It remains NOASSERTION and is publicly listed in the catalog. The rights holder decides on a license or removal; it must not be described as released under any license until then.

### Questions for the owner (11 December 2026)

1. Exported Windows games with a bundled .NET runtime contain `coreclr.dll` and `Microsoft.DiaSymReader.Native.amd64.dll`. Microsoft licenses both under ".NET Library" terms, which require "significant primary functionality" and end-user terms that protect them. Is that acceptable for exported games, or should the bundled runtime come from the MIT-licensed NuGet runtime pack `Microsoft.NETCore.App.Runtime.win-x64` instead?
2. Does bundling the unmodified `dotnet-sdk.exe` and `vc_redist.x64.exe` / `vc_redist.x86.exe` installers in the Windows setup meet the "Distributable Code" conditions? Or should the setup download them from Microsoft instead?
3. May the five setup packages receive a `LICENSE.txt` under MIT, "Copyright (c) 2026 Ben Schneider", like the other registry packages, in new patch releases? The pinned hashes in `installer/windows/packages.lock.json` would then change.
4. Where do the seven platform icons in `Textures/Editor/PlatformIcons/` come from, and under which brand guidelines may they be used? If that is unknown, should they be replaced with self-drawn neutral symbols?
5. Were the default textures in `Textures/Default/` created by the owner, as first-party work, before 1 May 2026?
6. Aetherwild: which license applies, or should it be removed from the catalog?

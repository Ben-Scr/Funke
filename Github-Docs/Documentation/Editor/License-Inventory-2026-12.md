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

## Follow-up of 14 December 2026

This pass checked the items again against local files and pinned upstream archives. It changed only documentation: this page, `THIRD_PARTY_LICENSES.md`, [vendor/licenses/README.md](../../../vendor/licenses/README.md) and the `followUp20261214` key of the [evidence JSON](Evidence/license-inventory-beta1-67e570bf.json), which holds the hashes. No shipped license file, staging step or build code was changed, and no artifact was rebuilt.

| Item | Result |
|---|---|
| 1. .NET | Still open; nothing was changed because the two published license statements conflict (see question 1). Evidence: for .NET 10.0.14 on Windows, `coreclr.dll`, `Microsoft.DiaSymReader.Native.amd64.dll`, `clrjit.dll`, `hostpolicy.dll`, `hostfxr.dll` and `System.Private.CoreLib.dll` in `C:\Program Files\dotnet` are byte-identical to the NuGet runtime pack `Microsoft.NETCore.App.Runtime.win-x64` 10.0.14. That pack declares `MIT` and contains an MIT `LICENSE.TXT` and a `THIRD-PARTY-NOTICES.TXT`; both equal the pinned files in `vendor/licenses/DotNet` (line endings aside). The installation root's `LICENSE.txt` has the ".NET Library" terms, and Microsoft's [Windows license list](https://github.com/dotnet/core/blob/main/license-information-windows.md) names `coreclr.dll` and `Microsoft.DiaSymReader.Native.*.dll` under those terms; that list calls itself informative, "not itself a license". Exports with **Trim .NET runtime** (on by default) ship runtime files that `dotnet publish --self-contained` takes from the NuGet runtime pack. They also drop `Microsoft.DiaSymReader.*` unless diagnostics are kept. `dotnet/LICENSE.txt` and `ThirdPartyNotices.txt` are still copied from the exporting machine's installation root (`DotNetRuntimeBundle.cpp`). The root `ThirdPartyNotices.txt` (1451 lines, SDK 10.0.403 install) differs from the runtime pack's (1418 lines). |
| 2. Premake | Resolved for the Windows and Linux binaries. The pinned source archive (SHA-256 `660ba0dd…`) and Linux binary archive (`38b8e445…`), both matching the CI pins, were downloaded and checked. The vendored Premake and Mbed TLS texts are identical to the archive's files. Every line of the Lua, zlib and libzip texts occurs in the archive's headers. The shipped Linux `premake5` contains Lua 5.3.5, libcurl, Mbed TLS 3.6.2, zlib 1.2.8 and libzip, so `mbedtls-LICENSE.txt` is required there and is already staged on all platforms. It contains no OpenSSL or GnuTLS. The macOS binary (built from the same source by `setup_macos_premake.py`) was not inspected then; see [22 December](#macos-premake-check-on-22-december-2026). Details are in `vendor/licenses/README.md`. |
| 3. Windows setup | Texts collected; no decision. The cached prerequisites in `bin-int/installer-cache` match the hashes in `installer/windows/dependencies.lock.json`. Neither Microsoft installer contains a license text file. The VC++ bundles (x64 and x86) show "The license terms for [WixBundleName] are available from https://aka.ms/VCRedistLicense". The .NET SDK bundle links https://aka.ms/dotnet-license-windows, and the installed SDK root `LICENSE.txt` has the ".NET Library" terms. `Funke.iss` runs all three with `/install /passive /norestart`, so the user never sees or accepts these terms; the Funke wizard shows only Funke's `LICENSE.txt` and a notice that Microsoft components are included. Inno Setup 6.7.3: `license.txt` of the pinned compiler in `bin-int/installer-tools/InnoSetup` matches the copy in `bin-int/_agent/release/qal-029/`. Binary redistributions must keep its copyright notices in place; an acknowledgment is "appreciated but is not required". These terms are now summarised in `THIRD_PARTY_LICENSES.md` under "Windows setup". |
| 4. Package license texts | Unchanged; no texts exist to add. `Ben-Scr/Index-PackageRegistry` `main` (`55b80a11`, 26 Nov 2026) has no license file in `packages/Funke.AudioMixer`, `Funke.Cryptography`, `Funke.Serialization`, `Funke.Tween` or `Funke.Networking` (only LiteNetLib's under `Source/ThirdParty/`). The catalog lists all five as `MIT`. Adding a text would need the owner's copyright line and new package releases (question 3). |
| 5. Noto Sans CJK | Proven. The cached `%LOCALAPPDATA%\Funke\Fonts\NotoSansCJK\NotoSansCJK-Regular.ttc` has the SHA-256 `b76b0433…` from `Fonts/LICENSES.md`. It holds 10 faces. The name table of the first (Windows, en-US): family `Noto Sans CJK JP`, version `Version 2.004;hotconv 1.0.118;makeotfexe 2.5.65603`, copyright `© 2014-2021 Adobe (http://www.adobe.com/).`, trademark `Noto is a trademark of Google Inc.`, manufacturer `Adobe`, vendor URL `http://www.google.com/get/noto/`, license description "licensed under the SIL Open Font License, Version 1.1", license URL `http://scripts.sil.org/OFL`. The text of `OFL-NotoSansCJK.txt` from "This Font Software" onwards is identical to `Sans/LICENSE` of `notofonts/noto-cjk` at `a99a4354`, fetched again. |
| 6. Default textures | **New finding.** Seven of the twelve files in `FunkeAssets/Textures/Default/` are byte-identical (SHA-256) to files of Unity's `com.unity.2d.sprite` 1.0.0 (`Editor/ObjectMenuCreation/DefaultAssets/Textures/v2/`). The copy compared was in a local Unity project's `Library/PackageCache/com.unity.2d.sprite@331abd9a1e2f`. The matching files are `Square`, `Circle`, `Capsule`, `IsometricDiamond`, `HexagonFlatTop`, `9Sliced`, and `HexagonPointedTop` (Unity's `HexagonPointTop`). That package's `LICENSE.md` reads "com.unity.2d.sprite copyright © 2019 Unity Technologies" and names the Unity Package Distribution License. The PNGs' XMP data shows Adobe Photoshop 21/22 (Macintosh), created 2020-03-16 to 2021-01-04 (+08:00). `Spike`, `SpikeBorder` and `SquareBorder` (added in `5e7e8e71`) have XMP `CreatorTool` "Canva" with a document ID, and no author or terms. `Pixel` and `Invisible` are 1×1 images. `TextureManager.cpp` loads the seven matched files as the engine's built-in sprites, so they are in the editor, both runtimes and exported games. `AssetBrowserCreation.cpp` also copies `Textures/Default` into user projects. Whether Unity's license permits this was not assessed (question 5). **Resolved the same day by replacement:** all ten files (the seven Unity matches and the three Canva files) were redrawn for Funke. [scripts/assets/generate_default_textures.py](../../../scripts/assets/generate_default_textures.py) computes each shape from its geometry (16×16 supersampling per pixel, white RGB, no PNG metadata). It wrote `Funke-Runtime/FunkeAssets/Textures/Default/` and the copy in `Examples/Factorio/FunkeAssets/Textures/Default/`. `--check` regenerates the images and compares their decoded pixels with the files. File names, sizes (256×256, `Capsule` 256×512, `IsometricDiamond` 256×128) and alpha use are unchanged. `9Sliced` is a rounded rectangle inset 2 px with a 60 px corner radius, so nine-slice borders of 62 px or more, including the usual 64, still keep the corners intact. The files have no `.meta` of their own: `TextureManager.cpp` loads them by path, and projects get copies with new GUIDs. Copies already made into existing projects by **Create › Texture** are unchanged. `Pixel` and `Invisible` (1×1, one white or transparent pixel) were kept. |
| 7. Platform icons | Still unproven. Correction to the 11 December row: `android`, `ios`, `linux`, `macos` and `windows.png` were added in `89937de4` (24 May 2026), but `web.png` and `visionos.png` were added in `e5481cc5` (14 Oct 2026, "3D foundation, Physics 3D, SDL3 platform layer, platform packages and engine modules"). PNG metadata: `android.png` 960×539 created 2025-11-28, `linux.png` 3840×3840 created 2026-01-11, `macos.png` carries XMP without author data, the others carry no metadata. |
| 8. Aetherwild | Unchanged: `license: "NOASSERTION"` for version 1.0.1 in `Ben-Scr/Funke-AssetLibrary` `index.json` at `main` `d89336de` (9 Dec 2026). No source file in this repository assigns it a license. It stays excluded from any release claim. |

### SDK notice verification on 14 December 2026

`CopyEngineSdk.py` now stages the Unicode Character Database notice at `Licenses/Unicode/UNICODE-LICENSE.txt`. A local Windows native ZIP, its opt-in installer payload and both runtime trees each held the same bytes as `scripts/unicode/UNICODE-LICENSE.txt` (SHA-256 `e7a93b009565cfce55919a381437ac4db883e9da2126fa28b91d12732bc53d96`). The [reduced test game](../Engine-Core/Physics-Modules-Verification.md#additional-sdk-and-module-checks-on-14-december-2026) also contained the identical notice. These were local test artifacts. See `bin-int/_agent/urgent14/payload.log`.

The distribution validator requires the complete fixed list of notices copied by the SDK staging script, including the font texts, Premake dependencies, MD4C and LZ4. A parity test compares the lists. Dawn's separately discovered third-party files still have platform-specific checks.

### macOS Premake check on 22 December 2026

The macOS editor artifact of CI run 49819175446 (commit `83f282d3`, 16 December) was unpacked and its `EngineSDK/premake5` (arm64, SHA-256 `69839af28ef3bef2bc4f644216d9c36d63bcce796acb71db793b83d8a9423827`) searched for strings. It contains Lua 5.3.5, zlib 1.2.8, libzip's `TORRENTZIPPED-` marker and curl with Secure Transport. It contains no Mbed TLS, OpenSSL or GnuTLS string. The staged notices cover every one of these components. The six Premake and two .NET texts in the artifact are byte-identical to `vendor/licenses`.

### Owner decisions of 23 December 2026

| Item | Decision and result |
|---|---|
| .NET runtime in exported games | Ship both texts. A trimmed export (the default) now also contains `LICENSE.TXT` (MIT) and `THIRD-PARTY-NOTICES.TXT` of the NuGet runtime pack its files come from, in `dotnet/shared/Microsoft.NETCore.App/<version>/`. The installation's `dotnet/LICENSE.txt` and `ThirdPartyNotices.txt` stay. If the pack has no license files, trimming fails and the full runtime ships. Checked on a Windows export with .NET 10.0.16: both files are byte-identical to the pack's, also when the trimmed runtime comes from the cache, and the game starts. Linux and macOS exports were not checked. An untrimmed export ships the installation's texts plus the pinned MIT text in `Licenses/DotNet/`, as before. |
| Setup packages | `LICENSE.txt` (MIT, Copyright (c) 2026 Ben Schneider) was added to AudioMixer, Cryptography, Serialization, Tween and Networking in the local registry clone. Nothing was published, so the archives pinned in `installer/windows/packages.lock.json` still lack it. |
| Platform icons | Replaced with neutral devices drawn for Funke. [generate_platform_icons.py](../../../scripts/assets/generate_platform_icons.py) computes them from their geometry, and `--check` confirms the shipped files. |

## Open items

These need a decision by the owner or rights holder. Items 1, 2 and 6 were partly resolved by the [follow-up of 11 December](#follow-up-of-11-december-2026). Item 2 was resolved for the Windows and Linux binaries by the [follow-up of 14 December](#follow-up-of-14-december-2026) and for macOS by the [check of 22 December](#macos-premake-check-on-22-december-2026). The 14 December follow-up also found the default-texture origin under item 6. The questions that remain are listed below.

1. **.NET license text on Windows.** SDK staging uses pinned texts. Exported games ship both runtime texts since 23 December 2026. The Windows installation terms (item 3) are still open.
2. **Premake.** The Windows, Linux and macOS binaries are checked. Repeat the comparison on the next release artifacts.
3. **Windows setup.** The Microsoft redistribution terms for the bundled .NET SDK and VC++ installers, and the Inno Setup license, are not verified against the setup contents.
4. **Dawn third-party set.** The set differs between Windows and POSIX and includes build-only and non-license files. Which components are actually linked has not been determined per component.
5. **Package license text.** The five setup packages rely on the catalog's "MIT" entry and ship no license text of their own. The text exists locally since 23 December 2026; new package releases are needed.
6. **Asset provenance.** Settled: the platform icons were replaced with self-made ones on 23 December 2026. The default textures were replaced with generated shapes on 14 December 2026, and Noto Sans CJK was proven the same day (see the follow-up).
7. **Aetherwild.** It remains NOASSERTION and is publicly listed in the catalog. The rights holder decides on a license or removal; it must not be described as released under any license until then.

### Questions for the owner (11 December 2026)

1. Exported Windows games with a bundled .NET runtime contain `coreclr.dll` and `Microsoft.DiaSymReader.Native.amd64.dll`. Microsoft licenses both under ".NET Library" terms, which require "significant primary functionality" and end-user terms that protect them. Is that acceptable for exported games, or should the bundled runtime come from the MIT-licensed NuGet runtime pack `Microsoft.NETCore.App.Runtime.win-x64` instead?
2. Does bundling the unmodified `dotnet-sdk.exe` and `vc_redist.x64.exe` / `vc_redist.x86.exe` installers in the Windows setup meet the "Distributable Code" conditions? Or should the setup download them from Microsoft instead?
3. May the five setup packages receive a `LICENSE.txt` under MIT, "Copyright (c) 2026 Ben Schneider", like the other registry packages, in new patch releases? The pinned hashes in `installer/windows/packages.lock.json` would then change.
4. Where do the seven platform icons in `Textures/Editor/PlatformIcons/` come from, and under which brand guidelines may they be used? If that is unknown, should they be replaced with self-drawn neutral symbols?
5. Seven default textures are byte-identical to Unity's `com.unity.2d.sprite` files (Unity Package Distribution License). Should they be replaced with self-made shapes, or does a documented permission exist? The same question applies to `Spike`, `SpikeBorder` and `SquareBorder`: who made them in Canva, and under which Canva terms? *Settled 14 December 2026: all ten were replaced with self-made shapes (follow-up item 6).*
6. Aetherwild: which license applies, or should it be removed from the catalog?

### Recommendations (14 December 2026)

These are suggestions for the owner, not decisions.

- **.NET runtime in exported games.** Make the shipped text deterministic and matched to the source of the bits, instead of the exporting machine's installation root. For trimmed exports (the default), copy `LICENSE.TXT` and `THIRD-PARTY-NOTICES.TXT` from the runtime pack that `dotnet publish` used (`<NuGet packages>/microsoft.netcore.app.runtime.<rid>/<version>/`). For untrimmed exports, keep the installation's files. The change would sit in `DotNetRuntimeBundle::TrimFramework`, next to replacing the framework folder. Because Microsoft's Windows list still names `coreclr.dll` under the ".NET Library" terms, the more cautious variant is to ship both texts on Windows: the runtime pack's MIT files, plus the installation's `LICENSE.txt` under a name such as `LICENSE-dotnet-library.txt`. Which variant applies is the owner's decision.
- **Windows setup prerequisites.** Downloading the Microsoft installers at setup time from Microsoft's URLs, with their hashes checked, avoids redistributing them. If they stay bundled, show their terms: run them without `/passive`, or link both aka.ms URLs on the prerequisite page.
- **Default textures.** Replace the seven Unity-identical files (and the three Canva files, unless their terms are documented) with shapes drawn for Funke under the same names and sizes. `TextureManager.cpp` refers to them by path, so existing references keep working. *Done 14 December 2026.*
- **Platform icons.** Replace them with neutral self-made symbols unless each brand's usage terms are documented.

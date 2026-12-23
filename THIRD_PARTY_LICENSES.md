# Third-Party Licenses

Funke ships and/or statically links the following third-party software.
Each component's full license text is preserved in the corresponding
`External/<name>/LICENSE*` file in this repository; this document is the
aggregated attribution required by those licenses when Funke is
redistributed in binary form.

The font bundle has its own attribution file:
[Funke-Runtime/FunkeAssets/Fonts/LICENSES.md](Funke-Runtime/FunkeAssets/Fonts/LICENSES.md).

Inventory of the 2026.1.0-beta.1 artifacts and open license items: [License-Inventory-2026-12.md](Github-Docs/Documentation/Editor/License-Inventory-2026-12.md).

## C++ libraries (statically linked into `Funke-Engine.dll`)

| Component | License | Copyright | Source |
|---|---|---|---|
| Box2D | MIT | Copyright (c) 2022 Erin Catto | [External/box2d/LICENSE](External/box2d/LICENSE) |
| EnTT | MIT | Copyright (c) 2017-2026 Michele Caini | [External/entt/LICENSE](External/entt/LICENSE) |
| Jolt Physics | MIT | Copyright (c) 2021 Jorrit Rouwe | [External/JoltPhysics/LICENSE](External/JoltPhysics/LICENSE) |
| GLM | MIT / "Happy Bunny" | Copyright (c) 2005 G-Truc Creation | [External/glm/copying.txt](External/glm/copying.txt) |
| HarfBuzz 15.2.0 | "Old MIT" | Copyright © 2010-2022 Google, Inc. and the other contributors listed in COPYING | [External/harfbuzz/COPYING](External/harfbuzz/COPYING) |
| SheenBidi 3.1.0 | Apache-2.0 | Copyright (C) 2014-2026 Muhammad Tayyab Akram (see NOTICE) | [External/SheenBidi/LICENSE](External/SheenBidi/LICENSE), [NOTICE](External/SheenBidi/NOTICE) |
| Unicode Character Database 17.0.0 (grapheme break table) | Unicode-3.0 | Copyright © 1991-2026 Unicode, Inc. | [scripts/unicode/UNICODE-LICENSE.txt](scripts/unicode/UNICODE-LICENSE.txt); data generated into `Funke-Engine/src/Graphics/Text/GraphemeBreakTable.inl` |
| Dear ImGui | MIT | Copyright (c) 2014-2026 Omar Cornut | [External/imgui/LICENSE.txt](External/imgui/LICENSE.txt) |
| ImGuizmo | MIT | Copyright (c) 2016 Cedric Guillemet | [External/ImGuizmo/LICENSE](External/ImGuizmo/LICENSE) |
| magic_enum | MIT | Copyright (c) 2019-2024 Daniil Goncharov | [External/magic_enum/LICENSE](External/magic_enum/LICENSE) |
| miniaudio | Public Domain / MIT-0 (choose) | David Reid | [External/miniaudio/LICENSE](External/miniaudio/LICENSE) |
| KEMAR HRTF measurements | Free use with attribution | Copyright 1994 MIT Media Laboratory; Bill Gardner and Keith Martin | [External/kemar/LICENSE](External/kemar/LICENSE) |
| spdlog | MIT | Copyright (c) 2016-present Gabi Melman and spdlog contributors | [External/spdlog/LICENSE](External/spdlog/LICENSE) |
| stb | Public Domain / MIT (choose) | Copyright (c) 2017 Sean Barrett | [External/stb/LICENSE](External/stb/LICENSE) |
| [ufbx 0.25.0](https://github.com/ufbx/ufbx/tree/29903ab594e6c569e41ec1bf683aff23a5356116) | MIT | Copyright (c) 2020 Samuli Raivio | [External/ufbx/LICENSE](External/ufbx/LICENSE) |
| LZ4 1.10.0 | 2-clause BSD | Copyright (c) 2011-2020 Yann Collet | [vendor/lz4/LICENSE](vendor/lz4/LICENSE) |
| Zstandard 1.5.7 | 3-clause BSD | Copyright (c) Meta Platforms, Inc. and affiliates | [vendor/zstd/LICENSE](vendor/zstd/LICENSE) |
| Tracy (client) | 3-clause BSD | Copyright (c) 2017-2026 Bartosz Taudul | [External/tracy/LICENSE](External/tracy/LICENSE) |
| Dawn (WebGPU) | BSD 3-clause | Copyright 2017-2023 The Dawn & Tint Authors | [External/dawn/LICENSE](External/dawn/LICENSE) |
| concurrentqueue | BSD 2-clause / Boost Software License | Copyright (c) 2013-2016 Cameron Desrochers | [External/concurrentqueue/LICENSE.md](External/concurrentqueue/LICENSE.md) |

### Dawn transitive dependencies

Dawn statically links several third-party components which are also
compiled into `Funke-Engine.dll` on Windows and into the separate
`libwebgpu_dawn.so` / `libwebgpu_dawn.dylib` on Linux and macOS. Their
licenses (Apache 2.0, BSD, MIT) ship with the Dawn source tree under
`External/dawn/third_party/<name>/LICENSE`. The most material ones are:

- **DirectX Shader Compiler / LLVM** — Apache 2.0 with LLVM exception.
- **Abseil** — Apache 2.0.
- **Protobuf** — BSD 3-clause.
- **glslang / SPIRV-Tools / SPIRV-Headers / SPIRV-Cross** — Apache 2.0 / MIT.
- **DirectX Headers** — MIT.

Binary bundles ship these license files under
`EngineSDK/Licenses/Dawn-Third-Party/` and in each runtime's
`Licenses/Dawn-Third-Party/` (staged by `scripts/CopyEngineSdk.py`);
exported games copy the runtime's `Licenses/` folder.

## Editor-only libraries

| Component | License | Copyright | Source |
|---|---|---|---|
| MD4C 0.5.2 | MIT | Copyright (c) 2016-2024 Martin Mitáš | [External/md4c/LICENSE.md](External/md4c/LICENSE.md) |

## Shared libraries shipped alongside the executable

| Component | License | Source |
|---|---|---|
| SDL3 (`SDL3.dll`, `libSDL3.so.0`, `libSDL3.0.dylib`) | zlib | [External/SDL/LICENSE.txt](External/SDL/LICENSE.txt) — Copyright (C) 1997-2026 Sam Lantinga |
| .NET host (`nethost.dll`, `libnethost.dylib`; static `libnethost.a` on Linux) | MIT | Copyright (c) .NET Foundation and Contributors. https://github.com/dotnet/runtime. The license and third-party notices are pinned in [vendor/licenses/DotNet](vendor/licenses/DotNet) and shipped as `Licenses/DotNet/`. A game export that bundles the .NET runtime also ships that runtime's own `LICENSE.txt` and `ThirdPartyNotices.txt` in its `dotnet/` folder. A trimmed runtime additionally carries the MIT `LICENSE.TXT` and the `THIRD-PARTY-NOTICES.TXT` of the NuGet runtime pack it was built from, next to its files. On Windows these are the Microsoft ".NET Library" terms, which Microsoft applies to `coreclr.dll` and `Microsoft.DiaSymReader.Native.*.dll`. See [vendor/licenses/README.md](vendor/licenses/README.md). |
| Tracy (`Tracy.dll`, `libTracy.so`, `libTracy.dylib`) | 3-clause BSD | See Tracy entry above. Stripped from Dist builds when `--no-profiler` is passed. |
| Dawn (`libwebgpu_dawn.so`, `libwebgpu_dawn.dylib`; Linux and macOS only) | BSD 3-clause | See Dawn entry above. |

## Tools shipped in the EngineSDK

| Component | License | Copyright | Source |
|---|---|---|---|
| Premake 5.0.0-beta5 (`EngineSDK/premake5.exe`, `EngineSDK/premake5`) | BSD 3-clause | Copyright (c) 2003-2022 Jess Perkins and individual contributors | [vendor/licenses/Premake/LICENSE.txt](vendor/licenses/Premake/LICENSE.txt) (from tag v5.0.0-beta5); binary in `vendor/bin/`. Staged as `Licenses/Premake/`. |
| Libraries linked into Premake: Lua 5.3.5, libcurl 8.11.0-DEV, zlib 1.2.8, libzip; Mbed TLS 3.6.2 (Linux build only) | MIT; curl; zlib; BSD 3-clause; Apache-2.0 or GPL-2.0-or-later | Lua.org, PUC-Rio; Daniel Stenberg and contributors; Jean-loup Gailly and Mark Adler; Dieter Baron and Thomas Klausner; The Mbed TLS Contributors | [vendor/licenses/Premake/](vendor/licenses/Premake/), with the sources and evidence in [README.md](vendor/licenses/README.md) |

## Other code in this repository

| Path | License | Notes |
|---|---|---|
| `External/rapidxml/` | Boost-1.0 / MIT (dual) | Single vendored header (RapidXML 1.13, by Marcin Kalicinski). Used only by `CsprojParser.cpp` for .csproj/.props XML parsing. |
| `External/doctest/` | MIT | Test-only dependency. Not in shipped binaries. |
| `External/tracy/profiler/` | Various (3-clause BSD / MIT / Zlib / Apache 2.0 for transitive deps) | Tracy's standalone *viewer*. Not shipped with the engine; built separately by developers. |

## Fonts

See [Funke-Runtime/FunkeAssets/Fonts/LICENSES.md](Funke-Runtime/FunkeAssets/Fonts/LICENSES.md)
for the full per-font attribution.
The CJK fallback font Noto Sans CJK (OFL-1.1, © 2014-2021 Adobe) is not bundled. The editor downloads it on demand. Its license text is
[OFL-NotoSansCJK.txt](Funke-Runtime/FunkeAssets/Fonts/OFL-NotoSansCJK.txt). All font license texts are also staged as `Licenses/Fonts/`.

<a id="built-in-images-with-unresolved-provenance"></a>

## Built-in images

The platform icons in `FunkeAssets/Textures/Editor/PlatformIcons/` were vendor logos without a recorded source until 23 December 2026. They were replaced with neutral devices drawn for Funke: [scripts/assets/generate_platform_icons.py](scripts/assets/generate_platform_icons.py) computes them from their geometry. They are part of Funke under its MIT License.

The default sprite textures in `FunkeAssets/Textures/Default/` have a recorded source too. Until 14 December 2026, seven of them were byte-identical to files of Unity's `com.unity.2d.sprite` 1.0.0 and three were made in Canva. All ten were replaced with shapes drawn for Funke: [scripts/assets/generate_default_textures.py](scripts/assets/generate_default_textures.py) computes them from their geometry, and `--check` confirms that the shipped files match it pixel for pixel. They are part of Funke under its MIT License, like the 1×1 `Pixel` and `Invisible` images.

## Windows setup

The Windows setup is built with Inno Setup 6.7.3 (Inno Setup License, Copyright (C) 1997-2026 Jordan Russell, portions Copyright (C) 2000-2026 Martijn Laan; binary redistributions must keep the copyright notices already in place, and an acknowledgment in product documentation is "appreciated but is not required"). It contains the unmodified Microsoft installers `dotnet-sdk.exe` (10.0.403) and `vc_redist.x64.exe` / `vc_redist.x86.exe` (14.51.36247.0). Those installers remain under Microsoft's own terms: the bundles reference https://aka.ms/dotnet-license-windows and https://aka.ms/VCRedistLicense. The setup runs them with `/passive`, so they do not display those terms. Whether the setup meets Microsoft's redistribution conditions is an open item of the license inventory.

## Engine

Funke itself is licensed under the MIT License; see [`LICENSE.txt`](LICENSE.txt).

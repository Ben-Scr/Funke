# Pinned redistribution notices

`scripts/CopyEngineSdk.py` stages these files into `EngineSDK/Licenses/` and each runtime's `Licenses/`. The texts are pinned here so that a staged SDK does not depend on the machine that builds it. Exported games copy the runtime's `Licenses/` folder.

## DotNet

| File | Source |
|---|---|
| `LICENSE.txt` | `LICENSE.TXT` of `dotnet/runtime` at tag `v10.0.0` (MIT) |
| `ThirdPartyNotices.txt` | `THIRD-PARTY-NOTICES.TXT` of `dotnet/runtime` at tag `v10.0.0` |

The only .NET binary that Funke's SDK and runtimes redistribute is the native hosting library: `nethost.dll` on Windows, `libnethost.dylib` on macOS and the static `libnethost.a` linked on Linux. It comes from the `Microsoft.NETCore.App.Host.<rid>` pack. Its NuGet package declares the license expression `MIT` (checked for `win-x64` and `osx-arm64`, version 10.0.14). Microsoft's [Windows license information](https://github.com/dotnet/core/blob/main/license-information-windows.md) lists the Windows files that are under the ".NET Library" license instead. `nethost` is not on that list.

Previously the staging script copied `LICENSE.txt` from the build machine's .NET installation root. On Windows that file contains the ".NET Library" terms of the SDK installer. On Linux and macOS it contains MIT. The pinned files remove that difference.

A game export that bundles the .NET runtime (`dotnet/` next to the game) is separate. It copies the shared framework and `hostfxr` from the exporting machine, together with that installation's `LICENSE.txt` and `ThirdPartyNotices.txt`. On Windows, that framework contains `coreclr.dll` and `Microsoft.DiaSymReader.Native.amd64.dll`. Microsoft lists both under the ".NET Library" license. The installation's own license file therefore stays with those binaries. Trimmed exports take their files from the NuGet runtime pack and additionally ship that pack's `LICENSE.TXT` and `THIRD-PARTY-NOTICES.TXT` next to them (owner decision of 23 December 2026).

The same binaries are also published under MIT. Checked locally on 14 December 2026 for .NET 10.0.14 on Windows: the NuGet runtime pack `Microsoft.NETCore.App.Runtime.win-x64` 10.0.14 declares `<license type="expression">MIT</license>`. Its `LICENSE.TXT` and `THIRD-PARTY-NOTICES.TXT` match the two files in `DotNet/` here except for line endings. Its `coreclr.dll`, `Microsoft.DiaSymReader.Native.amd64.dll`, `clrjit.dll`, `hostpolicy.dll`, `hostfxr.dll` and `System.Private.CoreLib.dll` are byte-identical to the installed shared framework, whose root `LICENSE.txt` has the ".NET Library" terms. A trimmed export (`TrimDotNetRuntime`, on by default) replaces the copied framework with the output of `dotnet publish --self-contained`, so its runtime files come from that NuGet runtime pack. The `dotnet/LICENSE.txt` next to them still comes from the exporting machine's installation. Which of the two published license statements applies is not decided here. The question is in the license inventory.

## Premake

`EngineSDK/premake5.exe` (Windows, the official 5.0.0-beta5 binary in `vendor/bin/`) and `EngineSDK/premake5` (Linux/macOS) are Premake 5.0.0-beta5. Premake statically links the libraries in its `contrib/` folder. Except for Mbed TLS, these folders contain no license files, so the notices below are the upstream texts named in the sources:

| File | Component | Source at `premake-core` tag `v5.0.0-beta5` | Linked into |
|---|---|---|---|
| `LICENSE.txt` | Premake (BSD-3-Clause) | `LICENSE.txt` | all |
| `Lua-LICENSE.txt` | Lua 5.3.5 (MIT) | license block of `contrib/lua/src/lua.h` | all (the Windows binary contains `Lua 5.3.5  Copyright (C) 1994-2018 Lua.org, PUC-Rio`) |
| `curl-COPYING.txt` | libcurl 8.11.0-DEV (curl license) | `contrib/curl/include/curl/curl.h` refers to curl's `COPYING`; text from `curl/curl` tag `curl-8_11_0` | all (the Windows binary contains libcurl and Schannel strings) |
| `zlib-LICENSE.txt` | zlib 1.2.8 (zlib license) | license block of `contrib/zlib/zlib.h` | all (the Windows binary contains zlib inflate messages) |
| `libzip-LICENSE.txt` | libzip (BSD-3-Clause) | license block of `contrib/libzip/zip.h` | all (the Windows binary contains libzip's `TORRENTZIPPED-` marker) |
| `mbedtls-LICENSE.txt` | Mbed TLS (Apache-2.0 OR GPL-2.0-or-later) | `contrib/mbedtls/LICENSE` | Linux only. Premake builds curl with Schannel on Windows and with Secure Transport on macOS. No Mbed TLS string occurs in the Windows binary. |

The table follows Premake's `premake5.lua` and `contrib/curl/premake5.lua` at that tag, with the default `contrib` library sources. The Windows binary was checked by searching it for strings.

On 14 December 2026 the texts were checked again against the official source archive `premake-5.0.0-beta5-src.zip` (SHA-256 `660ba0dd…`, the pin in `scripts/ci/setup_macos_premake.py`). `LICENSE.txt` and `mbedtls-LICENSE.txt` match the archive's files. Every line of the Lua, zlib and libzip texts occurs in `lua.h`, `zlib.h` and `zip.h`. The archive's `contrib/` has no license file apart from Mbed TLS (3.6.2, `build_info.h`). curl is 8.11.0-DEV (`curlver.h`). The Linux binary that CI ships comes from `premake-5.0.0-beta5-linux.tar.gz` (SHA-256 `38b8e445…`, the pin in `.github/workflows/ci.yml`). It contains the strings `Lua 5.3`, `Copyright (C) 1994-2018 Lua.org, PUC-Rio`, `libcurl`, `Mbed TLS` followed by `3.6.2` and `mbedtls_*` symbols, `inflate 1.2.8 Copyright 1995-2013 Mark Adler`, `deflate 1.2.8 …` and `TORRENTZIPPED-`, and no OpenSSL or GnuTLS. It links the system C library dynamically. The macOS binary is built from that source archive by `setup_macos_premake.py`. The one from CI run 49819175446 (SHA-256 `69839af2…`) was checked on 22 December 2026: it contains Lua 5.3.5, zlib 1.2.8, libzip and curl with Secure Transport, and no Mbed TLS, OpenSSL or GnuTLS.

# macOS installer

`scripts/BuildMacInstaller.py` turns the existing macOS Launcher bundle into
`Funke.app` inside `FunkeSetup-<version>-macOS-<arm64|x64>.dmg`. Users drag the
application to Applications. No repository, Python or build tools are needed
for ordinary C# projects. The .NET 10 SDK is a separate Microsoft prerequisite;
the supported baseline is macOS 15 or newer, on arm64 or x64.
The disk image includes an official download link and installation instructions.
It does not download or execute an unauthenticated bootstrap script.

For an Apple Silicon source build, bootstrap native Premake **before** running
`scripts/Setup.sh` or staging the Launcher. The official Premake beta5 macOS
binary download is Intel-only. The helper compiles the official source release
with Xcode command-line tools and verifies its pinned SHA-256 before extraction:

```sh
python3 scripts/ci/setup_macos_premake.py
bash scripts/Setup.sh
```

It explicitly builds `PLATFORM=ARM64`, requires an arm64 host process, checks
native architecture and system-only library dependencies, and tests the embedded
`gmake` generator outside the source tree. The resulting
`vendor/bin/premake5` needs no Rosetta installation. A previously downloaded
official source ZIP can be supplied with `--archive`; the same checksum remains
mandatory. The source pin and upstream bootstrap documentation are recorded in
the helper.

The app stores the Launcher, Editor, Runtime and CLI in `Contents/MacOS`, shared libraries in `Contents/Frameworks`, and assets, managed assemblies, `ScriptCompiler` and the complete `EngineSDK` export templates in `Contents/Resources`. The managed PackageTool apphost stays beside its assemblies and runtime configuration in Resources. Only native program/library lookup aliases point from Resources to their matching code files. SDK runtimes remain self-contained when copied out for export.

Embedded Mach-O files are signed from the inside out. The main Launcher is signed with the enclosing app; JSON and managed resources are sealed as data. macOS uses `libnethost.dylib` to isolate the host library's private C++ type information. Run `python3 -m unittest scripts.ci.test_macos_native -v` after Setup for small native signing and exception checks. This supplements the full installer smoke test below.

Run on macOS after staging the Release Launcher and Dist Runtime:

```sh
python3 scripts/BuildMacInstaller.py \
  --bundle bin/Release-macosx-arm64/Funke-Launcher \
  --output-dir dist-installers
```

This produces a local test DMG, a SHA-256 file and a payload manifest. A native
Intel build uses its `Release-macosx-x86_64` bundle; the builder verifies the
Mach-O architecture rather than relabeling binaries. It refuses existing output
files. `--include-native-sdk` retains a previously staged native SDK; default
installers omit engine sources, headers and link libraries.

SDL resolves the bundled application's content base to `Contents/Resources`;
`Path::ResolveFunkeAssets` searches `FunkeAssets` beneath that base. Resolving a
native executable alias leads to `Contents/MacOS`, so tools inspecting the binary
path must locate the sibling `Contents/Resources` instead of looking for assets
beside the executable. The smoke preflight handles this bundle layout explicitly
and does not accept resources from the working directory or outside the bundle.
All bundled Mach-O dependencies are relocated to app-local
`@loader_path` references; unresolved dependencies, external runtime references
and wrong architectures fail the build. System libraries remain system-linked.

For public release, import the Developer ID Application certificate into the
build keychain and configure an Apple notarytool keychain profile out of band:

```sh
python3 scripts/BuildMacInstaller.py \
  --bundle bin/Release-macosx-arm64/Funke-Launcher \
  --output-dir dist-installers \
  --signing-identity 'Developer ID Application: Your Name (TEAMID)' \
  --notary-keychain-profile funke-notary \
  --require-signing
```

Tag builds require this mode automatically, except for the explicitly approved
`v2026.1.0-beta.1` early preview in `scripts/release_policy.py`. That preview keeps
clean commit identity and checksum requirements, uses ad-hoc signing in CI,
and discloses that Gatekeeper may block launch.
All subsequent tags require Developer ID signing and notarization.
Public mode requires clean commit
metadata, signs native components before the app, enables hardened runtime,
notarizes and staples both the app and DMG, verifies signatures and runs the
Gatekeeper assessment. Missing credentials or a rejected notarization abort
instead of silently producing a public release. Passwords/API keys are never
command-line arguments of this script. The two app entitlements permit .NET JIT
compilation and loading .NET/user-native libraries with different signing teams;
there is no debugger or general sandbox-bypass entitlement.

CI uses the protected `macos-release-signing` environment for signed release
tags. It runs `python3 installer/macos/signing.py prepare --require` before
building the installer and invokes `cleanup` even if signing fails. Store
the following secrets in that environment: `MACOS_CERTIFICATE_P12_BASE64`,
`MACOS_CERTIFICATE_PASSWORD`, `MACOS_SIGNING_IDENTITY`, `APPLE_API_KEY_P8_BASE64`,
`APPLE_API_KEY_ID`, and `APPLE_API_ISSUER_ID`. The helper creates a temporary
keychain, imports the certificate and stores a notary API-key profile, then
removes the decoded credential files. It exports `FUNKE_MAC_SIGNING_IDENTITY`,
`FUNKE_MAC_SIGNING_KEYCHAIN`, and `FUNKE_MAC_NOTARY_KEYCHAIN_PROFILE` through
`GITHUB_ENV`. Pass them to the builder's `--signing-identity`,
`--signing-keychain`, and `--notary-keychain-profile` arguments. Cleanup restores
the original keychain search list and removes the temporary keychain.
Without `--require`, completely absent secrets allow an unsigned test build;
partially configured credentials always fail.

Verify the final disk image on its native runner:

```sh
python3 installer/macos/smoke_test.py \
  --installer dist-installers/FunkeSetup-2026.1.0-beta.1-macOS-arm64.dmg \
  --require-scripting
```

This mounts read-only, copies the app to a path containing spaces and Unicode,
unmounts, verifies its inventory and signatures, then executes the installed Launcher,
Editor, CLI, Premake and Runtime, creates a C# project, exports it and runs the exported game.
Launcher and Editor run with a foreign working directory. Their smoke logs report
both the expected asset location and the path returned by the live native resolver;
a missing payload, missing native confirmation, or mismatched path fails the check.
Its test harness is copied outside the checkout so its working-directory fallback
cannot find repository files. The test uses the system .NET SDK like the installed
product; the exported game must use its private .NET runtime.

Before publication, install the exact DMG on a clean Mac of the target
architecture; check the missing-SDK path, project creation, compile/reload,
Play/Stop, export, relocation, update and uninstall. The unit tests validate
packaging boundaries on all hosts, but do not substitute for Apple tooling or
that device-level test. Native CI should also mount the finished DMG and launch
its installed app from a relocated path.

References: [Apple notarization](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution),
[Microsoft macOS publishing](https://learn.microsoft.com/en-us/dotnet/core/deploying/macos),
[.NET 10 supported systems](https://github.com/dotnet/core/blob/main/release-notes/10.0/supported-os.md).

# Desktop installers

Check [Releases](https://github.com/Ben-Scr/Funke/releases) for packages published for your platform. The filenames below describe the outputs of the packaging scripts. You can also [build from source](../README.md#build-from-source) or obtain a temporary test artifact from a successful [CI run](https://github.com/Ben-Scr/Funke/actions/workflows/ci.yml) when available.

The installers contain the Launcher, Editor, CLI, game runtimes, templates and binary EngineSDK. Ordinary C# projects do not require this repository or a native compiler. The .NET 10 SDK is required for project creation and scripting; Windows setup bundles it, while Linux and macOS document and check the prerequisite separately.

| Platform | Artifact | Build instructions |
| --- | --- | --- |
| Windows 10/11 x64 | `FunkeSetup-<version>-Windows-x64.exe` | Below |
| Linux x64 | `FunkeSetup-<version>-Linux-x64.run` | [Linux installer](linux/README.md) |
| macOS 15+ Apple Silicon | `FunkeSetup-<version>-macOS-arm64.dmg` | [macOS installer](macos/README.md) |

Each installer is built from its platform's staged bundle and records its build identity and SHA-256 inventory. CI tests installation from the finished artifact. Public Windows releases require code signing; public macOS releases require Developer ID signing and notarization. Unsigned branch artifacts are for testing.

## Windows installer

`scripts/BuildInstaller.ps1` packages an existing Windows x64 release bundle with Inno Setup 6.7.3. It does not compile the engine. The setup targets Windows 10/11 x64, installs Funke for the current Windows user and can install the official Microsoft .NET 10 SDK and Visual C++ runtimes when needed. Both runtime architectures are required: x64 for the engine applications and x86 for the bundled Premake package generator. Windows on Arm is not currently an installer target.

The default installer contains binaries, assets, templates, package tools and `EngineSDK/FunkeSDK.json`; it excludes engine sources, native headers and link libraries. `-IncludeNativeSdk` adds the staged native headers and libraries for C++ scripts and packages, without engine implementation sources. The input bundle must have been staged with native development support. For direct payload preparation the equivalent option is `--include-native-sdk`. Upgrading to the binary installer removes obsolete engine-source/native-SDK directories inside the application SDK; project directories are separate.

`scripts/BuildWindows.ps1 -PublishBundle` and `scripts/PackagePosix.py` also produce binary distributions by default. Their opt-in native SDK switches are `-IncludeNativeSdk` and `--include-native-sdk`. Developer launcher staging retains native support by default; `scripts/CopyEngineSdk.py ... --binary-only` stages a managed-only SDK. The manifest advertises only runtime folders actually staged, and the release verifier requires complete Development and Release payloads.

User instructions: [Install Funke on Windows](../Github-Docs/Documentation/Editor/Installer.md).

## Build

From the repository root, first produce a complete Release + Dist bundle:

```powershell
scripts/BuildWindows.ps1 -PublishBundle
scripts/BuildInstaller.ps1 -DownloadCompiler
```

The first command builds the engine and stages its publish bundle. The second explicitly allows downloading the pinned Inno compiler into `bin-int`, then prepares the installer payload and compiles setup. Subsequent installer builds can reuse the staged bundle and compiler. Native engine changes require a fresh bundle first.

The packaging machine also needs Windows SDK `mt.exe` (found automatically, or supplied with `-ManifestToolPath`). Both installer packaging and `BuildWindows.ps1 -PublishBundle` use `scripts/PrepareBundledPremake.ps1` to merge the UTF-8 process manifest into staged Premake before publishing, so installation and project paths containing non-ASCII characters work. The vendor executable remains unchanged; the installer payload inventory records both hashes. Users of the finished installer or ZIP do not need the Windows SDK.

To use an existing compiler and bundle:

```powershell
scripts/BuildInstaller.ps1 `
    -BundleDirectory 'C:\Builds\FunkeBundle' `
    -CompilerPath 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe' `
    -OutputDirectory 'C:\Builds\Installers'
```

Defaults are `bin/Release-windows-x86_64/Funke-Launcher` for the input and `bin/installer` for output. Release identity comes from the bundle metadata. The outputs are:

- `FunkeSetup-<version>-Windows-x64.exe`
- The executable's `.sha256` checksum
- The executable's `.manifest.json` payload inventory and `.dependencies.json` dependency record

The finished setup contains its payload and prerequisite installers; it does not download them during installation. Preparing that payload requires network access unless its locked inputs are already available locally. `-PrerequisiteDirectory` supplies the Microsoft installers from an existing directory; `-CatalogPath` selects an alternate package catalog. These inputs are validated against their expected metadata and hashes.

## Optional packages

The package catalog in `windows/packages.lock.json` pins the package versions, download locations and checksums. The initial selection contains five packages implemented in C#:

| Package | Version |
|---|---|
| Funke.AudioMixer | 1.1.1 |
| Funke.Cryptography | 0.1.0 |
| Funke.Serialization | 0.1.1 |
| Funke.Tween | 1.0.0 |
| Funke.Networking | 1.0.0 |

Selected sources are installed under `EngineSDK/packages`. They appear in the editor's Package Manager, where the user enables them separately for each project. Installation does not modify existing projects or enable all packages in new projects. Source files must remain in the payload: the project package workspace compiles them with the .NET SDK when enabled.

The initial catalog excludes native packages and platform exporters. Native packages need matching engine ABI artifacts and possibly C++ build tools. Android, Web and iOS exporters also need platform toolchains and a complete native engine SDK; copying their manifests into this desktop bundle is insufficient.

## Installation modes

The recommended installation includes the core application and templates. Full installation also includes the CLI and all five catalog packages; custom installation permits individual choices. Setup selects English or German from the system language. The default location is `%LOCALAPPDATA%\Programs\Funke`.

Inno's standard `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG` and `/COMPONENTS` options are supported. Silent mode does not bypass Windows administrator approval for missing Microsoft prerequisites. For an unattended deployment, preinstall those prerequisites or provide an appropriately elevated deployment context. Exit code 3010 from a prerequisite requests a restart, and setup defers launching Funke until the restart is resolved.

Rerunning setup preserves the previous location and selections. Deselecting an optional component during an upgrade does not delete its existing files. Uninstall uses tracked application files; it does not remove project folders, preferences or shared Microsoft runtimes.

## Signing and CI

Public release builds must sign the engine bundle before packaging and sign both setup and its uninstaller. Use the same identity for both stages:

```powershell
scripts/BuildWindows.ps1 -PublishBundle -RequireSigning `
    -SigningCertificatePath 'C:\Signing\funke.pfx' `
    -SigningTimestampUrl 'https://your-rfc3161-timestamp-service.example'
scripts/BuildInstaller.ps1 -DownloadCompiler -RequireSigning `
    -SigningCertificatePath 'C:\Signing\funke.pfx' `
    -SigningTimestampUrl 'https://your-rfc3161-timestamp-service.example'
```

Set the PFX password through `FUNKE_SIGNING_CERTIFICATE_PASSWORD`, or pass the name of another secret environment variable using `-SigningPasswordEnvironmentVariable`. Do not put the password in the command line. Alternatively, use `-SigningCertificateThumbprint` for a certificate with an accessible private key in `CurrentUser\My` or `LocalMachine\My`.

`BuildInstaller.ps1` passes the signing configuration to `SignInstaller.ps1` through process environment variables. Inno calls that helper for setup and the uninstaller. It locates Windows SDK `signtool.exe`, signs using SHA-256, verifies the signature and expected signer, and checks the timestamp when configured. The helper suppresses native diagnostics that could expose signing arguments.

`-RequireSigning`, or a release tag whose policy requires signing, without a certificate path or thumbprint stops both scripts immediately with `Release signing is blocked`, before anything is built. Both scripts default to the timestamp service `http://timestamp.digicert.com`.

To check a finished setup:

```powershell
scripts/VerifyRelease.ps1 -ArchivePath <setup.exe> -ChecksumPath <setup.exe>.sha256 -RequireSignature `
    -ExpectedPublisher '<certificate CN>' [-ExpectedSignerThumbprint <thumbprint>]
```

For `.exe` files, the verifier also checks Authenticode. A file that was modified after signing always fails. With `-RequireSignature`, it requires a chain trusted by Windows and a timestamp, so self-signed test certificates are rejected. `-RequireSignature` also needs `-ExpectedPublisher` or `-ExpectedSignerThumbprint`; without a pinned signer it stops with `Release signing is blocked`, so a test artifact signed by some other locally trusted certificate cannot pass. Without that switch, unsigned or test-signed setups pass as test artifacts, and the result line says so. The gates checked on 11 and 14 December 2026 are listed in [release operations](../Github-Docs/Documentation/Editor/Release-Operations.md#verified-signing-gates).

The Windows CI job builds the installer after the publish bundle. Branches, pull requests and the approved `v2026.1.0-beta.1` preview produce unsigned installers. Other release tags must be protected and require the credentials in the `windows-release-signing` environment. CI uploads setup, checksum, payload inventory and dependency record. The tag release job adds them to the existing draft release. See [release operations](../Github-Docs/Documentation/Editor/Release-Operations.md#signing-setup) for the environment and tag rules.

## Release checks

Run the installer integration smoke test on a test account with the prerequisites installed and no existing Funke installation:

```powershell
scripts/ci/installer_smoke_test.ps1 `
    -InstallerPath 'bin/installer/FunkeSetup-<version>-Windows-x64.exe'
```

The test uses an isolated path containing spaces and a non-ASCII character. It checks selective package installation, adding components, removing obsolete installer-owned package sources, enabling Tween in a new project, compiling its Dist assembly during a Release game export, and uninstalling while preserving separate projects. These checks passed locally. Windows CI runs the same test; it retains its logs and the separate test projects for inspection.

Exercise setup on clean Windows x64 with a standard user account, including a machine without .NET or the Visual C++ runtimes. Also test with only the x64 Visual C++ runtime installed: setup must install the x86 runtime and the installed `EngineSDK/premake5.exe --version` must succeed. Check prerequisite cancellation and restart handling, a path containing spaces and non-ASCII characters, upgrading an existing install, and uninstalling while retaining projects. Create a project, enable one selected package, run it, and export a Windows Release build. Verify a signed installer and its installed uninstaller. CI packaging alone does not establish those clean-machine results.

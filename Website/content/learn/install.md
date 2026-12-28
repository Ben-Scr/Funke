---
title: Install Funke
group: Start here
order: 1
summary: Get the Launcher running, from a release or from source, on Windows, Linux or macOS.
---
Funke comes as a Launcher, an editor and a command line tool. You need the .NET 10 SDK to compile C# scripts, and nothing else to make a C# game.

> [!NOTE]
> Funke is in beta and has no regular release yet. Until one is listed under [Releases](https://github.com/Ben-Scr/Funke/releases), build it from source as described below. Successful [CI runs](https://github.com/Ben-Scr/Funke/actions/workflows/ci.yml) can also provide temporary test installers.

## What you need

| | To run the editor | To build from source |
|---|---|---|
| Windows x64 | Windows 10 or 11, a GPU with D3D12 or Vulkan | Visual Studio 2022 Build Tools with MSVC v143 and the Windows SDK, Python 3.10+, Git, CMake |
| Linux x64 | A Vulkan driver. Releases target Ubuntu 24.04 | A C++20 compiler, Clang, GNU Make, CMake, Python 3.10+, Git, the X11 and Wayland packages SDL3 uses |
| macOS | macOS 15 or newer | Xcode Command Line Tools, CMake, Python 3.10+, Git |
| Everywhere | [.NET 10 SDK](https://dotnet.microsoft.com/download/dotnet/10.0) | [.NET 10 SDK](https://dotnet.microsoft.com/download/dotnet/10.0) |

The Launcher checks for these when it starts and shows a **Download** button next to anything that is missing.

## Get the source

Clone the repository with its submodules:

```bash
git clone --recurse-submodules https://github.com/Ben-Scr/Funke.git
cd Funke
```

Then follow the steps for your system. The first build compiles Dawn, the graphics library, and takes a while. Later builds reuse it.

## Windows

```powershell
.\scripts\dawn\SetupDawn.bat
.\scripts\Setup.bat
.\scripts\BuildWindows.ps1 -PublishBundle -IncludeNativeSdk
.\bin\Release-windows-x86_64\Funke-Launcher\Funke-Launcher.exe
```

Setup checks the prerequisites and can offer to install missing tools. To open a game's C# project in Visual Studio you need Visual Studio 2026 (18.0 or newer), because it targets `net10.0`. Any editor that understands .NET 10 works too.

## Linux

```bash
chmod +x scripts/Setup.sh
./scripts/Setup.sh
./scripts/dawn/SetupDawn.sh
make config=dist -j"$(nproc)" Funke-Runtime
make config=release -j"$(nproc)" Funke-Launcher
./bin/Release-linux-x86_64/Funke-Launcher/Funke-Launcher
```

## macOS

```bash
chmod +x scripts/Setup.sh
./scripts/Setup.sh
./scripts/dawn/SetupDawn.sh
make config=dist -j"$(sysctl -n hw.ncpu)" Funke-Runtime
make config=release -j"$(sysctl -n hw.ncpu)" Funke-Launcher
./bin/Release-macosx-arm64/Funke-Launcher/Funke-Launcher
```

On an Intel Mac the last path contains `Release-macosx-x86_64`. If the system's `make` fails with a permissions error, install GNU Make with `brew install make` and use `gmake`.

## Did it work?

The Launcher window opens and shows **Projects** and an **Asset Library**. Continue with [your first game](first-game.md).

If something fails, look at the log first. On Windows it is in `%LOCALAPPDATA%\Funke\Logs`. The [bug report template](https://github.com/Ben-Scr/Funke/issues) asks for it too.

<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="Github-Docs/Logos/icon_256.png">
  <img src="Github-Docs/Logos/icon_256_dark.png" width="96" alt="Funke logo: a fox head">
</picture>

# Funke

**An open source engine for 2D and 3D games.**<br>
Script it in C#, C++ or Bolt. Export to desktop, mobile and the web.

[**Get started**](#getting-started) · [Documentation](Github-Docs/Documentation/README.md) · [Example games](#take-a-game-apart) · [Build from source](#build-from-source)

[![CI](https://github.com/Ben-Scr/Funke/actions/workflows/ci.yml/badge.svg)](https://github.com/Ben-Scr/Funke/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-f28c28)](LICENSE.txt)
![Status: beta](https://img.shields.io/badge/status-beta-3b82f6)

<img src="Github-Docs/Preview/Demo/demo.gif" width="720" alt="The Funke demo: sun shafts in a misty forest, light falling through ruin windows, a hazy courtyard, and a flamethrower setting a curtain on fire">

<sub>The Funke demo, captured in the engine: volumetric light, soft shadows and simulated fire.</sub>

</div>

*Funke* is German for "spark". It's a full game engine with its own editor: build a scene, attach a script, press **Play**, and change numbers until it feels right.

> [!NOTE]
> **Funke is in beta.** The editor runs on Windows, Linux and macOS, with Windows tested the most. Check the [current status](#current-status) before you bet a project on it.

## Look around the editor

Here's the demo's forest running in the editor, with its camera selected. The Inspector shows the live position and the post-processing settings while the game plays.

![The forest scene playing in the Funke Editor, with the camera selected in the Inspector](Github-Docs/Preview/Editor/editor2.png)

Stop the game and the scene is back the way you left it. Fly down into the courtyard, select a mirror cube and move it around, or change its mass and drag.

![The Editor View with a mirror cube selected in the courtyard, showing its transform gizmo and rigidbody settings](Github-Docs/Preview/Editor/editor.png)

The editor is drawn by Funke too. Its panels are built with [Funke.UI](Github-Docs/Documentation/Packages/Funke-UI.md), the same UI package your games can use, and it comes in several themes, including dark and light.

<details>
<summary><strong>See the Launcher</strong></summary>

<br>

<img src="Github-Docs/Preview/Launcher/launcher.png" width="49%" alt="Funke Launcher: 2D and 3D project templates"> <img src="Github-Docs/Preview/Launcher/launcher2.png" width="49%" alt="Funke Launcher: Asset Library with NeonStack, Voxtau, FunkeBench, Aetherwild and Flat UI Kit">

</details>

## What it can look like

More from the same demo. Light, weather and fire are all computed while it runs.

<img src="Github-Docs/Preview/Demo/gallery.jpg" width="49%" alt="Sunlight falling through the arches of a hazy stone gallery"> <img src="Github-Docs/Preview/Demo/forest.jpg" width="49%" alt="Sun shafts between the trunks of a misty forest">
<img src="Github-Docs/Preview/Demo/storm.jpg" width="49%" alt="Lightning striking a stone house on a pyramid in the jungle during a storm"> <img src="Github-Docs/Preview/Demo/snow.jpg" width="49%" alt="Snow covering the open floor of the courtyard">

## Take a game apart

The quickest way to learn an engine is to break someone else's game. These projects are one click away in the Launcher's **Asset Library**:

| Project | What's inside |
| --- | --- |
| **[NeonStack](https://github.com/Ben-Scr/Funke-AssetLibrary/releases/tag/neon-stack-1.0.0)** | A synthwave falling-block puzzle, played in 3D |
| **[Voxtau](https://github.com/Ben-Scr/Funke-AssetLibrary/releases/tag/voxtau-1.0.0)** | A fantasy voxel sandbox with villages, kingdoms and caves |
| **[Aetherwild](https://github.com/Ben-Scr/Funke-AssetLibrary/releases/tag/aetherwild-1.0.1)** | Voxel survival with exploration and building |
| **[FunkeBench](https://github.com/Ben-Scr/Funke-AssetLibrary/releases/tag/funkebench-1.0.0)** | Benchmarks for pushing entities and rendering to the limit |
| **[Flat UI Kit](https://github.com/Ben-Scr/Funke-AssetLibrary/releases/tag/flat-ui-kit-1.0.0)** | 116 UI sprites for your own menus |

Made something worth sharing? The [Asset Library](https://github.com/Ben-Scr/Funke-AssetLibrary) takes community projects.

## Getting started

**1. Get Funke.** Download a desktop package from [Releases](https://github.com/Ben-Scr/Funke/releases) when one is available, or [build it from source](#build-from-source). Successful [CI runs](https://github.com/Ben-Scr/Funke/actions/workflows/ci.yml) can also provide temporary test bundles and installers; the [installer guide](installer/README.md) lists their names and prerequisites.

**2. Create a project.** Open the Launcher, choose **New Project** and pick **2D** or **3D**. You get a scene with a camera (and a sun in 3D), physics switched on, and nothing else in your way.

**3. Make a game.** [Your First Game](Github-Docs/Documentation/Getting-Started.md) takes you from an empty 2D scene to a moving player, a coin to collect and a desktop build you can send to a friend. Going 3D? Continue with the [3D guide](Github-Docs/Documentation/Engine-Core/3D.md).

<a id="write-the-behavior-in-c-or-c"></a>

## Pick your language

All three can live in the same project. Each has its own API and lifecycle; the [scripting guide](Github-Docs/Documentation/Scripting/Scripting.md) explains how they work and what happens to script state on reload.

### C#: the easy default

Create a **Dynamic Body**, attach this script, set **Gravity Scale** to `0` and turn on **Freeze Rotation**. Press Play and steer with WASD, the arrow keys or a gamepad.

```csharp
using Funke;

public class PlayerController : EntityScript
{
    [ShowInEditor("Speed")]
    public float Speed = 5.0f;

    private Rigidbody2D? body;

    public override void OnStart() => body = GetComponent<Rigidbody2D>();

    public override void OnFixedUpdate()
    {
        if (body != null)
            body.LinearVelocity = Input.GetAxis() * Speed;
    }
}
```

Too slow? Change **Speed** in the Inspector and play again. Edit the script and it recompiles without restarting the editor.

<details>
<summary><strong>C++: for the parts that have to be fast</strong></summary>

<br>

Create a **C++ Script** in the **Project** panel, save it and attach it like any other script. Public fields show up in the Inspector. Saving can trigger an incremental native build and reload.

```cpp
#include <Funke/Scripting.hpp>

using namespace Funke;

class Glider : public NativeScript {
public:
    float Speed = 4.0f;

    void Update() override {
        auto& transform = GetComponent<Transform2DComponent>();
        transform.SetPosition(transform.LocalPosition + Input::GetAxis() * (Speed * Time::GetDeltaTime()));
    }
};

REGISTER_SCRIPT(Glider)
```

Read more about [native scripts](Github-Docs/Documentation/Scripting/Scripting.md#native-c-scripts), or skip the editor and build your own application on the [C++ SDK](Funke-Engine/README.md).

</details>

<details>
<summary><strong>Bolt: compiled, with a C#-like syntax</strong></summary>

<br>

Create a **Bolt Script**, attach it and press Play. You need a compatible desktop compiler; the [Bolt guide](Github-Docs/Documentation/Scripting/Bolt.md) covers setup and exports.

```bolt
import Funke

public class Mover : EntityScript
{
    [ShowInEditor("Movement speed")]
    private float speed = 4.0f;

    public override void OnUpdate()
    {
        if (HasComponent<Transform2D>())
            Transform2D.Position = Transform2D.Position + Vector2.Right * (speed * Time.DeltaTime);
    }
}
```

</details>

## What's in the box

| | |
| --- | --- |
| **Worlds** | [Scenes](Github-Docs/Documentation/Engine-Core/Scenes.md), reusable prefabs and [variants](Github-Docs/Documentation/Editor/Prefab-Variants.md), background loading |
| **Physics** | [Box2D](Github-Docs/Documentation/Engine-Core/Physics-2D.md) for 2D and [Jolt](Github-Docs/Documentation/Engine-Core/Physics-3D.md) for 3D |
| **Light and looks** | [Materials, shadows, reflections, ambient occlusion and indirect light](Github-Docs/Documentation/Engine-Core/3D.md), plus bloom, color grading and other screen effects |
| **Effects** | 2D and 3D particles, including [particles simulated on the GPU](Github-Docs/Documentation/Engine-Core/3D.md#gpu-particles) |
| **Your own shaders** | [WGSL](Github-Docs/Documentation/Engine-Core/Custom-Shaders.md) for meshes, sprites, UI, skies, screen effects and [compute](Github-Docs/Documentation/Engine-Core/Custom-Shaders.md#compute-shaders) |
| **Animation** | [Clips, state machines, layers and blend trees](Github-Docs/Documentation/Engine-Core/Animation.md) |
| **UI and sound** | Canvases on screen or [in the world](Github-Docs/Documentation/Engine-Core/World-Space-UI.md), [translations](Github-Docs/Documentation/Engine-Core/Localization.md) and [spatial audio](Github-Docs/Documentation/Engine-Core/Spatial-Audio.md) |

Missing something? The **Package Manager** adds [tilemaps](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Tilemap2D), [2D lighting](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Lighting2D), [multiplayer](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Networking), [tweens](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Tween), [input rebinding](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Input) and more from the [package registry](https://github.com/Ben-Scr/Funke-PackageRegistry). You can also [write your own](Github-Docs/Documentation/Packages/Writing-Packages.md). Each package lists its own requirements and limits.

## Let a script play your game

The `funke` command line can drive an open editor. It starts the game, holds down keys and takes screenshots without touching your mouse or moving a window. This walks forward for two seconds and takes a picture, all from a terminal:

```powershell
funke editor play
funke editor key W --hold 2
funke editor screenshot walk.png
funke editor stop
```

It's handy for tests. It also works for AI agents: `funke mcp` offers the same controls as an MCP server, so an agent can play your game, look at it and fix what it finds. See the [Editor Bridge](Github-Docs/Documentation/Editor/Editor-Bridge.md), the [MCP server](Github-Docs/Documentation/Editor/MCP-Server.md) and the full [command line](Github-Docs/Documentation/Editor/Command-Line.md).

## Current status

The honest version, before you plan a project:

| Target | State |
| --- | --- |
| **Windows x64** | The most tested platform, for both the editor and exported games |
| **Linux x64** | Editor and games run, with far less testing than Windows |
| **macOS** | [Checked on Apple Silicon](Github-Docs/Documentation/Editor/macOS-Verification-2026-12.md). Intel Macs are untested |
| **Android, iOS, Web** | New. They need an optional [platform package](Github-Docs/Documentation/Editor/Platform-Packages.md) and extra SDKs. iOS hasn't been verified on a device yet |

- Desktop games are built on the system they run on: Windows builds Windows games, and so on. There is no cross-export between desktop platforms.
- Native C++ scripts export to Android, iOS and the web too, but only from a source checkout and with the target's compiler. See [Building and Shipping](Github-Docs/Documentation/Editor/Building-and-Shipping.md).

[Known Limitations](Github-Docs/Documentation/Known-Limitations.md) has the full list, including animation, model import, materials and text.

## Build from source

Clone the repository with its submodules:

```bash
git clone --recurse-submodules https://github.com/Ben-Scr/Funke.git
cd Funke
```

Then pick your platform. At the end you have a running Launcher and can continue with [Getting started](#getting-started).

<details>
<summary><strong>Windows x64</strong></summary>

**Prerequisites:** Visual Studio 2022 Build Tools with MSVC v143 and the Windows SDK, .NET 10 SDK, Python 3.10+, Git and CMake. Running the editor requires a D3D12- or Vulkan-capable GPU.

Build Dawn once, generate the project files, and create a local engine bundle with native C++ development support:

```powershell
.\scripts\dawn\SetupDawn.bat
.\scripts\Setup.bat
.\scripts\BuildWindows.ps1 -PublishBundle -IncludeNativeSdk
.\bin\Release-windows-x86_64\Funke-Launcher\Funke-Launcher.exe
```

Setup checks prerequisites and can offer to install missing tools. Opening `net10.0` C# projects in Visual Studio requires **Visual Studio 2026 (18.0+)**; the engine's native build uses the VS2022/v143 toolchain.

For installer packaging and signing, see [Desktop installers](installer/README.md).

</details>

<details>
<summary><strong>Linux x64</strong></summary>

**Prerequisites:** a C++20 compiler, Clang for the Dawn source build, GNU Make, CMake, .NET 10 SDK, Python 3.10+, Git and the X11/Wayland development packages used by SDL3. Running the editor requires a Vulkan driver.

```bash
chmod +x scripts/Setup.sh
./scripts/Setup.sh
./scripts/dawn/SetupDawn.sh
make config=dist -j"$(nproc)" Funke-Runtime
make config=release -j"$(nproc)" Funke-Launcher
./bin/Release-linux-x86_64/Funke-Launcher/Funke-Launcher
```

Setup offers to install missing prerequisites through the system package manager and builds SDL3. The Launcher target stages the Editor, Runtime, CLI and EngineSDK.

For distribution packaging, see [Linux installers](installer/linux/README.md).

</details>

<details>
<summary><strong>macOS — Apple Silicon or Intel</strong></summary>

**Prerequisites:** macOS 15+, Xcode Command Line Tools, CMake, .NET 10 SDK, Python 3.10+ and Git. Rendering uses Metal through Dawn.

```bash
chmod +x scripts/Setup.sh
./scripts/Setup.sh
./scripts/dawn/SetupDawn.sh
make config=dist -j"$(sysctl -n hw.ncpu)" Funke-Runtime
make config=release -j"$(sysctl -n hw.ncpu)" Funke-Launcher
./bin/Release-macosx-arm64/Funke-Launcher/Funke-Launcher
```

On Intel Macs, use `Release-macosx-x86_64` in the final path. Setup offers to install missing tools through Homebrew. If the system `make` fails with a permissions error, install GNU Make with `brew install make` and use `gmake`.

For distribution packaging, see [macOS installers](installer/macos/README.md).

</details>

The new Launcher starts by default. The previous one is still there as `Funke-Launcher-Legacy` beside it and shares the project list and settings.

For later engine changes, use the incremental commands in [Contributing](CONTRIBUTING.md). Game export settings and player prerequisites are covered in [Building and Shipping](Github-Docs/Documentation/Editor/Building-and-Shipping.md).

## Contributing

Try Funke, and tell us where you got stuck. A bug report with clear steps, a small example game or a better sentence in the docs all help the next person.

See [Contributing](CONTRIBUTING.md) for reporting bugs, building individual targets and submitting focused changes.

## License and foundations

Funke is released under the **[MIT License](LICENSE.txt)**. You can use and modify it for personal or commercial projects, subject to the license terms. Third-party libraries, packages and example assets retain their own licenses.

The engine builds on [Dawn / WebGPU](https://dawn.googlesource.com/dawn), [SDL3](https://github.com/libsdl-org/SDL), [Box2D](https://github.com/erincatto/box2d), [Jolt Physics](https://github.com/jrouwe/JoltPhysics), [EnTT](https://github.com/skypjack/entt), [miniaudio](https://github.com/mackron/miniaudio), [GLM](https://github.com/g-truc/glm), [stb](https://github.com/nothings/stb) and [.NET](https://dotnet.microsoft.com/).

See [Third-Party Libraries](Github-Docs/Documentation/Reference/Third-Party-Libraries.md) for the dependency overview.

---
title: Packages
summary: Optional parts for Funke games: tweens, tilemaps, 2D lights, input actions, networking, pathfinding and more.
---
Packages add what not every game needs. Install one in the editor under **Package Manager**, or from a terminal in your project's folder:

```powershell
funke package add Funke.Tween
```

The command downloads the package, checks it, and installs what it depends on. Then add its namespace to your script, for example `using Funke.Tween;`.

Packages with native code are compiled on your computer against your engine version, so they need a C++ compiler. The table says which ones do.

## In the registry

| Package | Adds | Version | C++ compiler |
|---|---|---|---|
| [Funke.Tween](#funketween) | Movement, fades, shakes and sequences in one line | 1.0.0 | no |
| [Funke.Input](#funkeinput) | Named actions, rebinding, local multiplayer | 0.1.0 | no |
| [Funke.AudioMixer](#funkeaudiomixer) | Volume groups for music and effects | 1.1.1 | no |
| [Funke.Tilemap2D](#funketilemap2d) | Tile maps for 2D levels | 0.2.1 | yes |
| [Funke.Lighting2D](#funkelighting2d) | Lights and shadows for 2D games | 0.1.1 | yes |
| [Funke.Networking](#funkenetworking) | Multiplayer over the network and in browsers | 1.0.0 | no |
| [Funke.Pathfinding](#funkepathfinding) | Paths on grids and waypoint graphs | 0.1.0 | yes |
| [Funke.Pathfinding3D](#funkepathfinding) | Walking and flying paths in 3D scenes | 0.1.0 | yes |
| [Funke.Serialization](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Serialization) | JSON, encrypted JSON and ZIP files | 0.1.1 | no |
| [Funke.Cryptography](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Cryptography) | Encryption, hashes and secure random numbers | 0.1.0 | no |

The source of all of them is in the [package registry](https://github.com/Ben-Scr/Funke-PackageRegistry) on GitHub.

## Funke.Tween

Moves, turns, scales and fades things over time. Every tween can have easing, loops and a callback at the end.

```csharp fragment Pickup.cs
using Funke;
using Funke.Tween;

public class Pickup : EntityScript
{
    public float BobHeight = 0.3f;
    private TweenHandle bob;

    public override void OnStart()
    {
        if (Transform2D == null) return;
        bob = Transform2D.MoveBy(new Vector2(0f, BobHeight), 0.8f)
            .SetEase(Ease.InOutSine)
            .SetLoops(-1, LoopType.Yoyo);
    }

    public void Collect()
    {
        if (Transform2D == null) return;
        bob.Kill();
        Tween.Sequence()
            .Append(Transform2D.ScaleTo(1.4f, 0.12f).SetEase(Ease.OutBack))
            .Append(Transform2D.ScaleTo(0f, 0.18f).SetEase(Ease.InQuad))
            .AppendCallback(() => Entity.Destroy());
    }
}
```

## Funke.Input

The engine reads keys and buttons directly. This package adds actions with names, several bindings for each, and saved changes for a controls menu. The namespace is `Funke.InputActions`.

```csharp fragment PlayerControls.cs
using Funke;
using Funke.InputActions;

public class PlayerControls : EntityScript
{
    private InputActionMap? gameplay;
    private InputAction? move, jump;

    public override void OnStart()
    {
        gameplay = new InputActionMap("Gameplay");
        move = gameplay.AddVector2("Move").BindWASD().BindArrows().BindLeftStick();
        jump = gameplay.AddButton("Jump").Bind(KeyCode.Space).Bind(GamepadButton.A);
        gameplay.LoadBindingOverrides();        // the player's own keys
        gameplay.Enable();
    }
}
```

## Funke.AudioMixer

Groups for music, effects and whatever else you need. Each has its own volume and mute, can fade, and is saved for the next start. `BindSlider` connects a group to a slider in your options menu.

```csharp fragment MusicPlayer.cs
using Funke;
using Funke.AudioMixer;

public class MusicPlayer : EntityScript
{
    public Audio? ClickSound;

    public override void OnStart()
    {
        AudioMixer.DefineSnapshot("Paused", (AudioMixer.Music, 0.3f), (AudioMixer.Sfx, 0f));
        AudioMixer.DefineSnapshot("Playing", (AudioMixer.Music, 1f), (AudioMixer.Sfx, 1f));

        if (GetComponent<AudioSource>() is not { } source) return;
        AudioMixer.Attach(source, AudioMixer.Music);
        source.Play();
    }

    public void SetPaused(bool paused) => AudioMixer.TransitionTo(paused ? "Paused" : "Playing", 0.4f);

    public void Click() => AudioMixer.PlayOneShot(ClickSound, AudioMixer.Sfx);
}
```

## Funke.Tilemap2D

A `Tilemap2D` component that stores its tiles in chunks, so large and mostly empty maps stay small. Paint tiles from a script or in the Inspector.

[Package page](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Tilemap2D)

## Funke.Lighting2D

Three components for 2D scenes: `Light2D` for lamps and torches, `AmbientLight2D` for the basic brightness and `ShadowOccluder2D` for things that cast shadows. [2D lighting](../../../Github-Docs/Documentation/Engine-Core/Lighting-2D.md) in the manual explains how they work together.

## Funke.Networking

A host, a dedicated server and clients over UDP, and over WebSocket for browsers. It has typed messages, objects that appear on every screen, smooth transforms and a search for games in the local network.

```csharp fragment Chat.cs
using Funke;
using Funke.Networking;

public struct Chat : INetMessage
{
    public string Text;
    public void Serialize(NetWriter writer) => writer.Write(Text);
    public void Deserialize(NetReader reader) => Text = reader.ReadString();
}

public class Lobby : EntityScript
{
    public override void OnStart()
    {
        NetworkManager.Settings.GameId = "MyGame";
        NetworkServer.RegisterHandler<Chat>((from, chat) =>
            NetworkServer.SendToAll(new Chat { Text = $"{from.ConnectData}: {chat.Text}" }));
        NetworkClient.RegisterHandler<Chat>(chat => Log.Info(chat.Text));
    }
}
```

## Funke.Pathfinding

Finds the shortest way on a grid with costs, or between waypoints. A long search can be spread over several frames. `Funke.Pathfinding3D` builds on it and samples a 3D scene for ground and air routes.

[Funke.Pathfinding](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Pathfinding) · [Funke.Pathfinding3D](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Pathfinding3D)

## Included with the engine

`Funke.UI` and `Funke.UI.CSharp` come with Funke and only have to be switched on. They are a second way to build interfaces: you describe widgets in code and the screen follows your state. The editor and the Launcher are made with them. [Read the guide](../../../Github-Docs/Documentation/Packages/Funke-UI.md).

## Not released yet

Navigation meshes, behavior tree assets, world streaming, ads for Android and a fast 2D physics for very many simple bodies are being worked on. They are not in the registry, so `funke package add` does not find them.

## Make your own

A package is a folder with a manifest called `funke-package.lua` and C# code, C++ code or both. [Writing packages](../../../Github-Docs/Documentation/Packages/Writing-Packages.md) shows how, from the first file to the registry.

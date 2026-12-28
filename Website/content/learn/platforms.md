---
title: Platforms
group: Going further
order: 31
summary: Desktop, phones and the web. What works where, how to ask, and which services phones offer.
---
The same C# runs on every platform, but not everything is available everywhere. Check what is there instead of guessing from the platform's name.

| | Windows, Linux, macOS | Android | iOS | Web |
|---|---|---|---|---|
| Runs C# with | .NET 10 | Mono | Mono, interpreted | Mono, interpreted |
| Speed of C# | full | slower | much slower | much slower |
| Jobs on several cores | yes | yes | yes | no |
| Native C++ scripts | yes | yes | yes | yes |

Android, iOS and Web need a [platform package](../../../Github-Docs/Documentation/Editor/Platform-Packages.md) and their own SDKs. iOS has not been verified on a device yet. Desktop games are built on the system they run on.

## Asking where you are

```csharp Boot.cs
using Funke;

public class Boot : EntityScript
{
    public override void OnStart()
    {
        Application.TargetFrameRate = 60;
        Print($"{Application.Name} {Application.Version} on {Engine.PlatformName}");

        bool phone = Application.Platform is Platform.Android or Platform.iOS;
        if (phone) Print("use the touch layout");
    }

    // A phone can close the game at any time after this.
    public override void OnApplicationPaused() => PlayerPrefs.Save();
}
```

`Application.ScreenWidth`, `ScreenHeight` and `SafeArea` describe the space you can draw in. `Window` controls the window on desktop systems.

To leave code out of the released game, use `#if !FUNKE_BUILD_RELEASE`.

## Services of a phone

Each service says whether it works through `IsSupported`. At present they work on Android.

| Class | Does |
|---|---|
| `Haptics` | short vibrations for taps and confirmations |
| `Notifications` | reminders at a time you set |
| `Share` | the system's share sheet |
| `FilePicker`, `DeviceCamera` | choose files and take photos |
| `GeoLocation` | the current place, after asking for permission |
| `Biometrics` | fingerprint and face |
| `TextToSpeech` | reads text aloud |
| `DeepLinks` | links that open your game |

```csharp Feedback.cs
using Funke;

public class Feedback : EntityScript
{
    public void Collected()
    {
        if (Haptics.IsSupported) Haptics.Play(HapticFeedback.Confirm);
    }
}
```

## Opening and saving files

`FileDialog` shows the system's own dialog and calls you back later. `FileDrop.Dropped` tells you about files dragged onto the window. Write your own files only below `Application.PersistentDataPath`. The assets of a finished game are read-only.

## Good to know

- Phones and browsers have no culture data. `new CultureInfo("de-DE")` fails there. Format numbers and dates yourself or through [localization](../../../Github-Docs/Documentation/Engine-Core/Localization.md).
- iOS and the web cannot generate code at runtime, so `System.Reflection.Emit` and compiled expressions do not work.
- Test on the real device early. The editor can pretend to be another platform, but not its speed.

[Building and shipping](../../../Github-Docs/Documentation/Editor/Building-and-Shipping.md) covers profiles, signing and store packages.

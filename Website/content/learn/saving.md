---
title: Saving
group: Building a game
order: 23
summary: Settings with PlayerPrefs, progress with SaveData, and save files that survive an update of your game.
---
There are two ways to keep something. `PlayerPrefs` holds single values such as a volume or a best score. `SaveData` writes whole objects to a file.

## Settings

```csharp Settings.cs
using Funke;

public static class Settings
{
    public static float MusicVolume
    {
        get => PlayerPrefs.GetFloat("music", 0.8f);
        set => PlayerPrefs.SetFloat("music", value);
    }

    public static bool Vibration
    {
        get => PlayerPrefs.GetBool("vibration", true);
        set => PlayerPrefs.SetBool("vibration", value);
    }
}
```

The second argument is the value for a player who has never changed it. Values reach the disk when the game quits. Call `PlayerPrefs.Save()` after an important change, and in `OnApplicationPaused` on phones, where a game may never be closed properly.

## Progress

Put what you want to keep into a plain class.

```csharp Progress.cs
using System.Collections.Generic;
using Funke;

public class SaveGame
{
    public int Level = 1;
    public int Coins;
    public List<string> Unlocked = new();
}

public static class Progress
{
    private const string Slot = "progress";

    public static SaveGame Current { get; private set; } = new();

    public static void Load()
        => Current = SaveData.TryLoad<SaveGame>(Slot, out var saved) && saved != null ? saved : new SaveGame();

    public static void Save() => SaveData.Save(Slot, Current);
}
```

The files are JSON in `Application.PersistentDataPath`, in a folder called `Saves`. A save is written completely or not at all, so a crash cannot leave half a file.

Save numbers, text, lists and small classes. Entities, components and assets do not belong in a save. Store a name or an id and find the thing again after loading.

## When the game changes

Sooner or later a new version needs different data. Save with a version number and describe how to bring an old file up to date:

```csharp VersionedProgress.cs
using Funke;

public class HeroSave
{
    public int Level = 1;
    public int Coins;
}

public static class HeroProgress
{
    private const int Version = 2;

    public static void Save(HeroSave hero) => SaveData.SaveVersioned("hero", hero, Version);

    public static HeroSave Load()
    {
        bool loaded = SaveData.TryLoadVersioned<HeroSave>("hero", Version, out var hero, out string? error,
            migrate: (from, json) =>
            {
                if (from == 1) json["Coins"] = 0;       // version 1 had no coins
                return json;
            },
            validate: h => h.Level >= 1);

        if (!loaded && error != null) Log.Warn($"Save not loaded: {error}");
        return loaded && hero != null ? hero : new HeroSave();
    }
}
```

`migrate` runs once for every version step. `validate` rejects files with impossible values.

## Several slots

The first argument is the slot's name. `SaveData.GetSlots()` lists the existing ones, and `Exists` and `Delete` do what they say. [Save and load](../examples/save-and-load.md) is a complete example.

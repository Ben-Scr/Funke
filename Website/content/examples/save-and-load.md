---
title: Save and load progress
group: Interface and saving
order: 130
summary: A small progress class that loads on start and saves when the game pauses or closes.
---
Progress is stored as a JSON file in the player's data folder, with a version number so you can change its shape later.

## Set it up

1. Create an empty entity in your first scene and add the script below.
2. From other scripts, change `ProgressKeeper.Instance.Data` and call `Save` after important moments.
3. Press Play. F5 adds a coin and saves, F6 deletes the save.

```csharp ProgressKeeper.cs
using System.Collections.Generic;
using Funke;

public class Progress
{
    public int Level = 1;
    public int Coins;
    public List<string> Unlocked = new();
}

public class ProgressKeeper : EntityScript
{
    private const string Slot = "progress";
    private const int Version = 1;

    public static ProgressKeeper? Instance { get; private set; }
    public Progress Data { get; private set; } = new();

    private bool m_MaySave = true;

    public override void OnAwake()
    {
        Instance = this;
        Load();
    }

    public override void OnDestroy()
    {
        Save();
        if (Instance == this) Instance = null;
    }

    public override void OnApplicationPaused() => Save();   // phones may close the app without warning
    public override void OnApplicationQuit() => Save();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.F5))
        {
            Data.Coins++;
            Save();
            Print($"Coins: {Data.Coins}");
        }
        if (Input.GetKeyDown(KeyCode.F6))
        {
            SaveData.Delete(Slot);
            Data = new Progress();
            m_MaySave = true;
        }
    }

    public void Save()
    {
        if (m_MaySave) SaveData.SaveVersioned(Slot, Data, Version);
    }

    private void Load()
    {
        if (!SaveData.Exists(Slot)) return;                 // first start

        if (SaveData.TryLoadVersioned<Progress>(Slot, Version, out var data, out string? error) && data != null)
        {
            Data = data;
            return;
        }
        // Keep the unreadable file instead of writing an empty game over it.
        m_MaySave = false;
        Log.Error($"Could not load the save: {error}");
    }
}
```

## How it works

- `SaveData` writes all public fields and properties of the object. Use plain data: numbers, strings, lists and your own simple classes, not entities or assets.
- `SaveData.SaveVersioned` stores the version next to the data. When you change the class in a way that needs conversion, raise `Version` and pass a `migrate` function to `TryLoadVersioned`.
- Writes go to a temporary file first, so a crash during a save keeps the previous one.
- `Instance` gives other scripts access without a field. It is cleared in `OnDestroy`.

## Make it yours

- Use `PlayerPrefs` for settings such as volume, and keep `SaveData` for progress.
- Add save slots by building the slot name from a number: `"progress" + index`.

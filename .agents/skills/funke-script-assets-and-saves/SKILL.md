---
name: funke-script-assets-and-saves
description: "Assets and persistent data in Funke C#: typed asset fields, AssetManager, Data Assets for tuning data, runtime textures and meshes, PlayerPrefs, SaveData with versioned migration, and Localization. Use when a script needs a texture, sound, prefab or data table, when saving or loading progress or settings, or when translating text."
---

# Assets, data and saves

## Getting an asset

In order of preference:

1. **A typed field** assigned in the Inspector: `public Texture? Icon; public Audio? Hit; public Entity? Prefab;`. The scene stores the GUID, renames do not break it, and the build keeps the asset.
2. **A Data Asset** that holds the references and values for a kind of thing.
3. **`AssetManager`** by path relative to `Assets/`: `AssetManager.Load<Texture>("Textures/Icon.png")`, `LoadAsync<T>(path, token)`, `LoadByGUID<T>(guid)`, `FindAll<T>("Data/Enemies")`, `GetGUID(path)`. An asset reached only through a path built at runtime may be pruned from a build.

Asset classes: `Texture`, `Audio`, `Font`, `Material`, `Mesh`, `AnimationClip`, `AnimatorController`. They are handles to shared engine assets, valid while `IsValid`.

## Data Assets

A `DataAsset` subclass is the equivalent of a ScriptableObject: one `.dataasset` file per entry, edited in the Inspector, shared by every script that references it.

```csharp
using System.Collections.Generic;
using Funke;

[CreateDataAsset("Game/Enemy")]
public class EnemyData : DataAsset
{
    public string DisplayName = "Slime";
    public int MaxHealth = 10;
    public float Speed = 2f;
    public Texture? Sprite;
    public Entity? Prefab;
    public Graph DamageOverLevel = new();
    public List<LootEntry> Loot = new();

    public override void OnValidate()
    {
        if (MaxHealth < 1) MaxHealth = 1;
    }
}

public class LootEntry
{
    public string Item = "";
    public float Chance = 0.5f;
}

public class EnemySpawner : EntityScript
{
    public EnemyData? Data;

    public override void OnStart()
    {
        if (Data?.Prefab == null) return;
        Entity enemy = Instantiate2D(Data.Prefab);
        float damage = Data.DamageOverLevel.Evaluate(0.5f);
        Print($"{Data.DisplayName} spawned, damage {damage}");
    }
}
```

- Field rules are the same as for scripts (`funke-script-fields`).
- A Data Asset is shared and live: writing to its fields at runtime changes it for every user and, in the editor, the change stays until the file reloads. Treat Data Assets as read-only at runtime and keep mutable state in the script.
- All entries of a type: `AssetManager.FindAll<EnemyData>()`.

File format and catalog patterns: `funke-make-a-game` → `references/data-driven.md`.

## Runtime textures and meshes

```csharp
using Funke;

public class Painter : EntityScript
{
    private Texture? m_Canvas;

    public override void OnStart()
    {
        m_Canvas = Texture.Create(64, 64, TextureFilter.Point);
        if (m_Canvas == null) return;
        m_Canvas.SetPixel(new Vector2Int(10, 10), Color.Red);
        m_Canvas.Apply();                                  // upload the changes
        var sprite = GetComponent<SpriteRenderer>();
        if (sprite != null) sprite.Texture = m_Canvas;
    }

    public override void OnDestroy() => m_Canvas?.Dispose();
}
```

`Mesh.Create()` with `SetData(positions, indices, normals, uvs)` builds a 3D mesh for `MeshRenderer.CustomMesh`; `Mesh2D.Create()` does the same for `MeshRenderer2D`. Runtime textures and meshes are yours to release: `Dispose()` or `Destroy()` in `OnDestroy`. Pixel edits are only visible after `Apply()`. `Png.Save(path, w, h, rgba)` writes an image file.

## PlayerPrefs

Small typed values: settings, flags, a best score.

```csharp
using Funke;

public static class Settings
{
    public static float MusicVolume
    {
        get => PlayerPrefs.GetFloat("music", 0.8f);
        set { PlayerPrefs.SetFloat("music", value); PlayerPrefs.Save(); }
    }
}
```

`SetInt` (int), `SetLong` (64-bit, read with `GetLong`; `GetInt` clamps), `SetFloat`, `SetString`, `SetBool`; `GetInt`, `GetLong`, `GetFloat`, `GetDouble`, `GetString`, `GetBool` with a default; `HasKey`, `DeleteKey`, `DeleteAll`, `Save`. Values are written on quit and when Play stops; call `Save()` after an important change.

## SaveData

Whole objects as JSON files in `Application.PersistentDataPath/Saves`. Public fields and properties are written, and writes are atomic.

```csharp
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
    private const int Version = 2;

    public static void Save(SaveGame game) => SaveData.SaveVersioned(Slot, game, Version);

    public static SaveGame Load()
    {
        bool ok = SaveData.TryLoadVersioned<SaveGame>(Slot, Version, out var game, out string? error,
            migrate: (from, json) =>
            {
                if (from == 1) json["Coins"] = 0;        // version 1 had no coins
                return json;
            },
            validate: g => g.Level >= 1,
            unversionedVersion: 1);
        if (!ok && error != null) Log.Warn($"Save not loaded: {error}");
        return ok && game != null ? game : new SaveGame();
    }
}
```

- Simple form: `SaveData.Save(slot, obj)`, `TryLoad<T>(slot, out value)`, `Load(slot, fallback)`, `Exists`, `Delete`, `GetSlots()`.
- `migrate` is called once per version step with the stored version and the JSON, and returns the upgraded JSON.
- Save plain data: numbers, strings, lists, dictionaries with string keys, nested plain classes. **Do not put `Entity`, components, assets or other engine objects in a save.** Store ids, names or asset GUIDs and resolve them after loading.
- Never write under `Application.DataPath` (the `Assets` folder); it is read-only in a built game. Own files go under `Application.PersistentDataPath`.
- Test runs with `--prefs-profile=<name>` use a separate folder, so tests never touch real saves.

## Localization

Strings live in `Assets/Localization/<code>.json`.

```csharp
using Funke;

public class ScoreLabel : EntityScript
{
    private TextRenderer? m_Text;

    public override void OnStart()
    {
        m_Text = GetComponent<TextRenderer>();
        Localization.LanguageChanged += Refresh;
        Refresh();
    }

    public override void OnDestroy() => Localization.LanguageChanged -= Refresh;

    private void Refresh()
    {
        if (m_Text != null) m_Text.Text = Localization.Format("hud.score", 120);
    }
}
```

`Get(key)`, `Has(key)`, `Format(key, args)`, `SetLanguage(code)` (remembered in PlayerPrefs), `CurrentLanguage`, `AvailableLanguages`, `SystemLanguage`. A static label needs no code: add a `LocalizedText` component with its `Key` next to the `TextRenderer`.

On Android, iOS and Web the runtime has no culture data: `new CultureInfo("de-DE")` throws or behaves as invariant. Format dates and numbers by hand or through `Localization.Format`.

Reference: `Github-Docs/Documentation/Assets/Assets.md`, `Assets/Data-Assets.md`, `Engine-Core/Localization.md`.

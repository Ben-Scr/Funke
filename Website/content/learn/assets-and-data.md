---
title: Assets and game data
group: Building a game
order: 22
summary: Reference textures and sounds, keep enemy stats and prices in Data Assets, and create textures in code.
---
Everything in the `Assets` folder is an asset: pictures, sounds, models, prefabs, scenes and data. Each has an id that stays the same when you rename or move the file, so references do not break.

## Getting an asset into a script

A public field is the best way. Drag the asset onto it in the Inspector.

```csharp Pickup.cs
using Funke;

public class Pickup : EntityScript
{
    public Texture? Icon;
    public Audio? Sound;
    public Entity? EffectPrefab;
}
```

The build then knows that the asset is needed. If you really need a path, `AssetManager.Load<Texture>("Textures/Icon.png")` loads relative to `Assets`. An asset that only a path built at runtime points to can be missing from the finished game.

## Data Assets

Put the numbers of your game into files of their own. One file per enemy, weapon or level can be edited in the Inspector and shared by every script that uses it.

```csharp EnemyData.cs
using Funke;

[CreateDataAsset("Game/Enemy")]
public class EnemyData : DataAsset
{
    public string DisplayName = "Slime";
    public int MaxHealth = 10;
    public float Speed = 2f;
    public Texture? Sprite;
    public Graph DamageOverLevel = new();
}

public class Enemy : EntityScript
{
    public EnemyData? Data;

    private int health;

    public override void OnStart()
    {
        if (Data == null) return;
        health = Data.MaxHealth;
        if (Data.Sprite != null && TryGetComponent<SpriteRenderer>(out var sprite))
            sprite.Texture = Data.Sprite;
    }
}
```

The attribute adds an entry to the Project panel's **Create** menu. Create a file, fill it in, and drag it onto the enemy's `Data` field. To list every enemy there is, call `AssetManager.FindAll<EnemyData>()`.

> [!WARNING]
> A Data Asset is shared. If one enemy changes `Data.MaxHealth` while the game runs, it changes for all of them. Copy what changes into the script, like `health` above.

## Textures and meshes from code

```csharp Checkerboard.cs
using Funke;

public class Checkerboard : EntityScript
{
    private Texture? board;

    public override void OnStart()
    {
        board = Texture.Create(8, 8, TextureFilter.Point);
        if (board == null) return;

        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                board.SetPixel(new Vector2Int(x, y), (x + y) % 2 == 0 ? Color.White : Color.Black);
        board.Apply();      // sends the pixels to the graphics card

        if (TryGetComponent<SpriteRenderer>(out var sprite))
            sprite.Texture = board;
    }

    public override void OnDestroy() => board?.Dispose();
}
```

`Mesh.Create()` and `Mesh2D.Create()` build geometry the same way. What you create in code is yours to release with `Dispose()`.

See also: [Data Assets](../../../Github-Docs/Documentation/Assets/Data-Assets.md) and [importing assets](../../../Github-Docs/Documentation/Assets/Assets.md) in the manual.

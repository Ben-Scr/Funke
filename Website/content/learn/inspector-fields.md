---
title: Fields in the Inspector
group: Scripting
order: 11
summary: Which fields the Inspector shows and saves, and the attributes that arrange them.
---
A public field of a supported type appears in the Inspector and is saved with the scene or prefab. Designers can then change values without touching code.

```csharp Enemy.cs
using System.Collections.Generic;
using Funke;

public class Enemy : EntityScript
{
    [Header("Stats")]
    public float Speed = 3f;
    [ClampValue(0f, 100f)] public float Health = 100f;
    [ToolTip("Seconds between two attacks")] public float Cooldown = 1.5f;

    [Space(8f)]
    public bool UseTint;
    [EnabledIf("UseTint", true)] public Color Tint = Color.White;

    [ShowInEditor("Damage")] private int damage = 5;    // private, but shown and saved
    [HideFromEditor] public int TimesHit;               // public, but hidden

    [Header("References")]
    public Entity? Target;                 // an entity in the scene
    public Entity? ProjectilePrefab;       // a prefab
    public Rigidbody2D? Body;              // a component on any entity
    public Texture? Icon;
    public Audio? HitSound;
    public List<Entity> Waypoints = new();
}
```

## What can be a field

| Kind | Types |
|---|---|
| Numbers and text | `bool`, all integer types, `float`, `double`, `string` |
| Math | `Vector2`, `Vector3`, `Vector4`, their integer versions, `Quaternion`, `Color`, `Graph` (a curve) |
| Choices | any enum. An enum marked `[Flags]` shows checkboxes |
| References | `Entity`, `Scene`, `PhysicsLayer`, components, your own scripts |
| Assets | `Texture`, `Audio`, `Material`, `Mesh`, `AnimationClip`, `AnimatorController`, any `DataAsset` |
| Lists | `List<T>` and `T[]` of the above, and of small classes of your own |
| Groups | a plain class or struct of your own, shown as a foldout |

Not supported are `Font`, `int?` and other nullable numbers, `DateTime`, delegates, interfaces and generic classes. The compiler warns about them as `FNK5001`. Such a field compiles, but keeps its default value.

## Attributes

| Attribute | Effect |
|---|---|
| `[ShowInEditor("Label")]` | shows a private field, or renames a public one |
| `[HideFromEditor]` | hides a public field |
| `[EditorReadOnly]` | visible but not editable |
| `[ClampValue(min, max)]` | keeps a number in a range |
| `[EnabledIf("Field")]` | editable only while another field is on |
| `[Header("Text")]`, `[Space(8f)]`, `[ToolTip("Text")]` | layout and help |

## References instead of searches

A field such as `public TextRenderer? Label;` stores which entity and which component you mean. That is faster and safer than looking up an entity by name, and it survives renaming. A reference can still be empty, so check for null before you use it.

## Lists of your own data

```csharp WaveSpawner.cs
using System.Collections.Generic;
using Funke;

public class WaveSpawner : EntityScript
{
    public List<SpawnGroup> Groups = new();
}

public class SpawnGroup
{
    public Entity? Prefab;
    public int Count = 5;
    public float Delay = 0.5f;
}
```

Each entry shows its fields inline. When the same data is used in several places, make it a [Data Asset](assets-and-data.md) instead.

## Renaming

Saved values belong to the field's name, and a script belongs to its class name. Renaming a field drops its saved values. Renaming a class, or moving it into a namespace, detaches it from the scenes that use it. Moving the `.cs` file is harmless.

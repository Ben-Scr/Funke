---
name: funke-script-fields
description: "Which C# fields Funke shows in the Inspector and saves with a scene: supported and unsupported field types, attributes such as ShowInEditor and ClampValue, references to entities, components, scripts, prefabs and assets, lists and dictionaries. Use when declaring script fields, when a field does not appear in the Inspector, or when a field is null at runtime although it was assigned."
---

# Script fields and the Inspector

A public field of a supported type appears in the Inspector and is saved in the scene or prefab under the script's `ScriptFields`. A public property with a public setter is treated the same way. Saved values are applied before `OnAwake`. An unsupported field compiles, but it is never saved and stays at its default.

```csharp
using System.Collections.Generic;
using Funke;

public class Enemy : EntityScript
{
    [Header("Stats")]
    public float Speed = 3f;
    [ClampValue(0f, 100f)] public float Health = 100f;
    [ToolTip("Seconds between attacks")] public float Cooldown = 1.5f;

    [Space(8f)]
    public bool UseTint;
    [EnabledIf("UseTint", true)] public Color Tint = Color.White;

    [ShowInEditor("Damage")] private int m_Damage = 5;   // private, but shown and saved
    [HideFromEditor] public int Counter;                // public, hidden and not edited

    public Entity? Target;              // an entity in the scene
    public Entity? ProjectilePrefab;    // a prefab asset, for Instantiate
    public Rigidbody2D? Body;           // a built-in component on some entity
    public PlayerMotor? Player;         // another script on some entity
    public Texture? Icon;
    public Audio? HitSound;
    public EnemyStats? Stats;           // a Data Asset
    public PhysicsLayer Ground;
    public List<Entity> Waypoints = new();
}

public class PlayerMotor : EntityScript { }
public class EnemyStats : DataAsset { public int MaxHealth = 10; }
```

## Supported types

| Kind | Types |
|---|---|
| Numbers and text | `bool`, `sbyte`, `byte`, `short`, `ushort`, `int`, `uint`, `long`, `ulong`, `float`, `double`, `string` |
| Math | `Vector2`, `Vector3`, `Vector4`, `Vector2Int`, `Vector3Int`, `Vector4Int`, `Quaternion` (shown as X, Y, Z, W; prefer Euler degrees in a `Vector3` for anything a person edits), `Color`, `Graph` (curve editor; `new Graph()` is a 0 → 1 ramp, `Graph.Constant(1f)` a flat line; JSON encoding in `funke-make-a-game` → `data-driven.md` → Curves) |
| Enums | any enum (dropdown); `[Flags]` enums get one checkbox per bit |
| Engine references | `Entity` (scene entity or prefab), `Scene`, `PhysicsLayer` |
| Assets | `Texture`, `Audio`, `Material`, `Mesh`, `AnimationClip`, `AnimatorController`, `TextureRef`, `AudioRef`, any `DataAsset` subclass |
| Components | built-in components (`Transform2D`, `TextRenderer`, `Rigidbody2D`, …), your own `Component` and `EntityScript` classes when they are not abstract |
| Lists | `List<T>` and `T[]` of any type above; lists of plain data classes or structs, edited inline field by field |
| Nested | `List<List<T>>`, `T[][]` and `Dictionary<string, T>` where `T` is a number, bool, string or enum |
| Groups | a plain class or struct of your own with supported fields: shown as a foldout of its fields. A class needs a public parameterless constructor |

## Not supported

- `Font` fields. Set the font on the `TextRenderer`, or load it with `AssetManager.Load<Font>(path)`.
- `char`, `decimal`, `DateTime`, `Guid` and other `System.*` types, nullable value types such as `int?` or `Vector3?`, `HashSet<T>`.
- Delegates, events, interfaces, abstract base classes, generic classes.
- Dictionaries with a non-string key or with collection or object values; multi-dimensional arrays; lists inside the elements of an object list.
- `Mesh2D` and runtime-only objects such as `AudioStream` or `VideoPlayer`.

The Inspector lists unsupported visible members in a folded warning. Read that warning instead of guessing. The compiler reports the same mistake as warning `FNK5001` (with the fix), and a `[DevCommand]` the console cannot call as `FNK5002`; see `funke-script-debugging`.

## Attributes

| Attribute | Effect |
|---|---|
| `[ShowInEditor("Label", readOnly: false)]` | show a private field, or rename a public one |
| `[HideFromEditor]` | hide a public field |
| `[EditorReadOnly]` | visible, not editable |
| `[ClampValue(min, max)]` | numeric range |
| `[Header("Text")]`, `[Space(px)]`, `[ToolTip("Text")]` | layout and help |
| `[EnabledIf("Field")]`, `[EnabledIf("Field", value)]` | editable only while another field has a value |
| `[EditorIgnore]` on a type | hide all its fields |

## References

- An `Entity` field holds a scene entity or a prefab asset. It can be null: check before use.
- A component or script field (`public TextRenderer? Label;`) stores "entity plus type". Use it instead of `FindEntityByName` plus `GetComponent`.
- Prefer typed asset fields to string paths. The scene stores the asset GUID, so renaming or moving the file does not break the reference, and the build keeps the asset.
- A reference to an entity that no longer exists loads as null. `funke validate` reports such fields.

## Data classes in lists

```csharp
using System.Collections.Generic;
using Funke;

public class WaveSpawner : EntityScript
{
    public List<SpawnGroup> Groups = new();
}

public class SpawnGroup          // plain class: public fields of supported leaf types
{
    public Entity? Prefab;
    public int Count = 5;
    public float Delay = 0.5f;
}
```

## Renaming

Saved values are keyed by field name and the script by its full type name (`type:Namespace.Class`). Renaming a field drops its saved values, and renaming or moving a class into a namespace detaches it from scenes until they are updated. Moving or renaming the `.cs` file alone changes nothing.

Tunable game content (enemy tables, waves, prices) belongs in Data Assets rather than in per-entity fields: `funke-script-assets-and-saves`. Writing `ScriptFields` by hand in scene JSON: `funke-make-a-game` → `references/scene-json.md`. Engine-side field mapping: `funke-inspector-ruleset`.

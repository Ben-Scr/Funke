---
title: Coming from Unity
group: Start here
order: 3
summary: What the things you know are called in Funke, and the few places where it works differently.
---
Funke has scenes, entities with components, prefabs and an Inspector, so most of what you know carries over. The names differ, and a few rules do too.

## Names

| Unity | Funke |
|---|---|
| `GameObject` | `Entity` |
| `MonoBehaviour` | `EntityScript` |
| `Awake`, `Start`, `Update`, `FixedUpdate` | `OnAwake`, `OnStart`, `OnUpdate`, `OnFixedUpdate`, written with `override` |
| `transform` | `Transform2D` or `Transform3D`. An entity has one or the other |
| `transform.parent = x` | `Entity.SetParent(x)` |
| `[SerializeField] private` | `[ShowInEditor] private` |
| `[Range]`, `[Tooltip]`, `[HideInInspector]` | `[ClampValue]`, `[ToolTip]`, `[HideFromEditor]` |
| `Instantiate(prefab, position, rotation)` | `Instantiate2D(prefab, position, degrees)` or `Instantiate3D(prefab, position, eulerDegrees)` |
| `Destroy(gameObject, 2f)` | `Entity.Destroy(2f)` |
| `StartCoroutine` | `RunCoroutine` |
| `Input.GetAxis("Horizontal")` | `Input.GetAxis().X` |
| `Debug.Log` | `Log.Info`, or `Print` inside a script |
| `Debug.DrawLine` | `Gizmo.DrawLine` |
| `ScriptableObject` | `DataAsset` |
| `Resources.Load` | `AssetManager.Load<T>(path)`, or better a public field |
| `FindObjectOfType<T>()` | `Scene.GetSingleton<T>()` or `Scene.Query<T>()` |
| `UnityEngine.Random` | `RandomHandler`, or your own `Random` instance |

## The same script in both

```csharp Turret.cs
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Turret : EntityScript              // MonoBehaviour
{
    [ShowInEditor] private float pause = 0.8f;  // [SerializeField]
    public Entity? BulletPrefab;                // GameObject

    public override void OnStart() => RunCoroutine(Fire);

    private async Task Fire()                   // IEnumerator
    {
        while (true)
        {
            await new WaitForSeconds(pause);    // yield return new WaitForSeconds(pause)
            if (BulletPrefab != null && Transform2D != null)
                Instantiate2D(BulletPrefab, Transform2D.Position, Transform2D.Rotation);
        }
    }
}
```

## Differences that cost time

- **Callbacks are overrides.** A method called `Update` compiles and never runs. The script analyzer warns about it as `FNK1001`.
- **`Transform2D` and `Transform3D` can be null.** They return null when the entity has the other kind, and they never add one.
- **`Position` means world space in 2D and local space in 3D.** Write `WorldPosition` or `LocalPosition` when it matters.
- **Forward is −Z.** `Vector3.Forward` is `(0, 0, -1)`.
- **There is no `LateUpdate`** and no script order setting. If a camera follows a player, let the player raise an event after it moved.
- **2D collision callbacks are off by default.** Turn on **Contact Events** on one of the two colliders. Triggers work without it.
- **There are no tags.** Use a component, a `PhysicsLayer` or the entity's name.
- **A script has no `enabled` switch.** Use `Entity.IsEnabled`.
- **There is no `DontDestroyOnLoad`.** Put what must survive a scene change into a `GlobalSystem`.
- **Physics is a module.** The 2D and 3D templates switch on the matching one. In other projects, run `funke package add Funke.Physics2D` or `Funke.Physics3D`.

## What Funke does not have yet

Cloth, decals and inverse kinematics are missing. Tweening, tilemaps, input actions, navigation and networking come as [packages](/packages/index.html). The [known limitations](../../../Github-Docs/Documentation/Known-Limitations.md) have the full list.

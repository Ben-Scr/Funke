---
title: Shooting projectiles
group: Combat
order: 60
summary: A 2D gun that fires at the mouse, with a fire rate, bullet lifetime and damage on hit.
---
The gun spawns a bullet prefab while the mouse button is held. The bullet damages the first target it touches and disappears. It works for top-down and side-view games.

## Set it up

1. If the project was created without 2D physics, run `funke package add Funke.Physics2D`.
2. Make the bullet: a small Circle sprite with a Rigidbody 2D (Gravity Scale 0), a Circle Collider 2D with Sensor on, and the `Bullet` script. Right-click it in Entities, choose Save as Prefab, then delete it from the scene.
3. Make a target: a sprite with a Box Collider 2D and the `Target` script.
4. Add the `Gun` script to your player and assign the bullet prefab to its Bullet Prefab field.
5. The scene needs a Camera 2D.

```csharp Gun.cs
using Funke;
using Funke.UI;

public class Gun : EntityScript
{
    public Entity? BulletPrefab;
    public float ShotsPerSecond = 6f;
    public float MuzzleDistance = 0.6f;

    private float m_Cooldown;

    public override void OnUpdate()
    {
        m_Cooldown -= Time.DeltaTime;
        if (m_Cooldown > 0f || Time.TimeScale <= 0f) return;
        if (!Input.GetMouseButton(MouseButton.Left) || UIPointer.HoveredEntity != null) return;
        if (BulletPrefab == null || Transform2D == null || Camera2D.Main is not { } camera) return;

        Vector2 origin = Transform2D.WorldPosition;
        Vector2 toMouse = camera.ScreenToWorld(Input.MousePosition) - origin;
        if (toMouse.Length() < 0.01f) return;
        Vector2 direction = toMouse.Normalized();

        float degrees = Mathf.ToDegrees(Mathf.Atan2(direction.Y, direction.X));
        Entity bullet = Instantiate2D(BulletPrefab, origin + direction * MuzzleDistance, degrees);
        bullet.GetComponent<Bullet>()?.Launch(Entity, direction);

        m_Cooldown = 1f / Mathf.Max(ShotsPerSecond, 0.1f);
    }
}

public class Bullet : EntityScript
{
    public float Speed = 15f;
    public float Lifetime = 2f;
    public int Damage = 1;

    private Entity? m_Owner;
    private bool m_Spent;

    public void Launch(Entity owner, Vector2 direction)
    {
        m_Owner = owner;
        Rigidbody2D? body = GetComponent<Rigidbody2D>();
        if (body != null) body.LinearVelocity = direction * Speed;
        Entity.Destroy(Lifetime);
    }

    public override void OnTriggerEnter2D(Collision2D hit)
    {
        if (m_Spent || hit.Other == m_Owner) return;

        Target? target = hit.Other.GetComponent<Target>();
        if (target == null && IsSensor(hit.OtherCollider)) return;   // pickups, zones, other bullets

        m_Spent = true;                     // two contacts can arrive in the same physics step
        target?.TakeHit(Damage);
        Entity.Destroy();
    }

    private static bool IsSensor(Entity entity) =>
        entity.GetComponent<CircleCollider2D>()?.IsSensor == true ||
        entity.GetComponent<BoxCollider2D>()?.IsSensor == true ||
        entity.GetComponent<PolygonCollider2D>()?.IsSensor == true;
}

public class Target : EntityScript
{
    public int HitPoints = 3;

    public void TakeHit(int damage)
    {
        if (HitPoints <= 0) return;
        HitPoints -= damage;
        if (HitPoints <= 0) Entity.Destroy();
    }
}
```

## How it works

- `Camera2D.ScreenToWorld` turns the mouse position in pixels into a point in the world.
- The spawned script exists right away, so `Launch` can be called on the line after `Instantiate2D`.
- A sensor collider reports overlaps through `OnTriggerEnter2D` without pushing anything.
- `Destroy` with a delay removes bullets that miss.
- A sensor checks once per physics step. A very fast, very small bullet can pass through a thin target. Keep `Speed` divided by 50 smaller than the target, or use `Physics2D.Raycast` for instant hits.

## Make it yours

- Add a random angle of a few degrees to `degrees` and `direction` for spread.
- Replace `Target` with the `Health` script from the health and hit flash page.
- Assign an `Audio` field and call `PlayOneShot` when a shot is fired.

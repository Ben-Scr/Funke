---
title: Health and hit flash
group: Combat
order: 70
summary: A health component with events, a short flash when hit, and death.
---
Put `Health` on anything that can be hurt. Other scripts call `TakeDamage`, and anything that cares about the result subscribes to its events. The second script, `Hazard`, is a damage zone you can use to try it.

## Set it up

1. If the project was created without 2D physics, run `funke package add Funke.Physics2D`.
2. Add `Health` to a sprite that has a Rigidbody 2D and a collider, such as your player.
3. Create a sprite with a Box Collider 2D, turn Sensor on, and add `Hazard`.
4. Optional: assign a prefab with particles to Death Effect.

```csharp Health.cs
using System;
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Health : EntityScript
{
    public int Max = 5;
    public float InvulnerableTime = 0.5f;
    public float FlashTime = 0.1f;
    public Color FlashColor = Color.Red;
    public bool DestroyOnDeath = true;
    public Entity? DeathEffect;
    public SpriteRenderer? Sprite;              // empty means the sprite on this entity

    public int Current { get; private set; }
    public bool IsDead => Current <= 0;

    public event Action<Health>? Changed;
    public event Action<Health>? Died;

    private Vector4 m_BaseColor;
    private float m_SafeUntil;
    private int m_Flash;

    public override void OnAwake()
    {
        Current = Max;
        Sprite ??= GetComponent<SpriteRenderer>();
        if (Sprite != null) m_BaseColor = Sprite.Color;
    }

    public bool TakeDamage(int amount)
    {
        if (amount <= 0 || IsDead || Time.TimeSinceStartup < m_SafeUntil) return false;

        Current = Mathf.Max(0, Current - amount);
        m_SafeUntil = Time.TimeSinceStartup + InvulnerableTime;
        Changed?.Invoke(this);

        if (IsDead) Die();
        else RunCoroutine(Flash);
        return true;
    }

    public void Heal(int amount)
    {
        if (amount <= 0 || IsDead) return;
        Current = Mathf.Min(Max, Current + amount);
        Changed?.Invoke(this);
    }

    private async Task Flash()
    {
        if (Sprite == null) return;
        int flash = ++m_Flash;
        Sprite.Color = FlashColor;
        await new WaitForSeconds(FlashTime);
        if (flash == m_Flash) Sprite.Color = m_BaseColor;   // a newer hit owns the color now
    }

    private void Die()
    {
        Died?.Invoke(this);
        if (DeathEffect != null && Transform2D != null)
            Instantiate2D(DeathEffect, Transform2D.WorldPosition).Destroy(2f);

        if (DestroyOnDeath) Entity.Destroy();
        else Entity.IsEnabled = false;
    }
}

public class Hazard : EntityScript
{
    public int Damage = 1;

    public override void OnTriggerEnter2D(Collision2D other)
    {
        other.Other.GetComponent<Health>()?.TakeDamage(Damage);
    }
}
```

## How it works

- `Current` has a private setter, so every change goes through `TakeDamage` or `Heal` and raises `Changed`.
- The coroutine waits without blocking the game. It is cancelled when the entity is destroyed.
- The original color is stored once in `OnAwake`. Reading it during a flash would keep the sprite red.
- `Color` converts to the `Vector4` that `SpriteRenderer.Color` uses.

## Make it yours

- Subscribe to `Changed` in your HUD script and set the text of a `TextRenderer`. Unsubscribe in `OnDisable`.
- Set `DestroyOnDeath` off for the player and reload the scene from a `Died` handler.

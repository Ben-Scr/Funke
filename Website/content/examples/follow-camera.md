---
title: Follow camera with screen shake
group: Camera and aiming
order: 40
summary: A smooth 2D camera with a dead zone, look-ahead and screen shake.
---
The camera stays still while the target moves inside a small box, leans toward the direction of travel, and can shake when something hits. Use it for platformers and top-down games.

## Set it up

1. Select the entity with the Camera 2D. It must not be a child of the player.
2. Add the script below and drag the player into its Target field.
3. Call `Shake` from another script, for example with a public `SmoothCamera2D` field: `Camera.Shake(0.5f)`.

```csharp SmoothCamera2D.cs
using System;
using Funke;

public class SmoothCamera2D : EntityScript
{
    public Entity? Target;
    public Vector2 Offset = new Vector2(0f, 0.5f);
    public Vector2 DeadZone = new Vector2(1f, 0.75f);   // half width and half height
    public float LookAhead = 2f;
    public float LookAheadDamping = 3f;
    public float Damping = 8f;
    public float SnapDistance = 15f;                     // farther than this is a teleport
    public float ShakeStrength = 0.6f;
    public float ShakeRecovery = 1.5f;

    private Vector2 m_Focus;
    private Vector2 m_Smoothed;
    private Vector2 m_LastTarget;
    private float m_LookWanted;
    private float m_Look;
    private float m_Trauma;
    private bool m_Ready;

    /// Adds shake, from 0 (none) to 1 (strongest).
    public void Shake(float amount) => m_Trauma = Mathf.Clamp01(m_Trauma + amount);

    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        if (dt <= 0f || Transform2D == null) return;
        if (Target == null || !Target || Target!.Transform2D is not { } target) return;

        Vector2 position = target.WorldPosition;
        if (!m_Ready || Vector2.Distance(position, m_LastTarget) > SnapDistance)
        {
            m_Focus = position;
            m_LastTarget = position;
            m_Smoothed = position + Offset;
            m_LookWanted = m_Look = 0f;
            m_Ready = true;
        }

        // The focus point is only dragged along when the target pushes against the box.
        m_Focus.X = Mathf.Clamp(m_Focus.X, position.X - DeadZone.X, position.X + DeadZone.X);
        m_Focus.Y = Mathf.Clamp(m_Focus.Y, position.Y - DeadZone.Y, position.Y + DeadZone.Y);

        float speed = (position.X - m_LastTarget.X) / dt;
        if (MathF.Abs(speed) > 0.5f) m_LookWanted = MathF.Sign(speed) * LookAhead;
        m_Look = Mathf.Damp(m_Look, m_LookWanted, LookAheadDamping, dt);
        m_LastTarget = position;

        Vector2 wanted = m_Focus + Offset + new Vector2(m_Look, 0f);
        m_Smoothed = Vector2.Lerp(m_Smoothed, wanted, 1f - MathF.Exp(-Damping * dt));

        Vector2 shake = Vector2.Zero;
        if (m_Trauma > 0f)
        {
            float power = m_Trauma * m_Trauma * ShakeStrength;
            shake = new Vector2(ParallelRandom.NextFloat(-1f, 1f), ParallelRandom.NextFloat(-1f, 1f)) * power;
            m_Trauma = Mathf.Max(0f, m_Trauma - ShakeRecovery * dt);
        }
        // Shake is added last and never fed back into the smoothing, so the camera cannot drift.
        Transform2D.WorldPosition = m_Smoothed + shake;
    }
}
```

## How it works

- `1 - exp(-Damping * dt)` gives the same smoothing at 30 and at 240 frames per second.
- The shake amount is squared, so small hits are subtle and large ones are clearly felt.
- Script update order is not fixed. A physics body with Interpolate on is already at its drawn position. If another script moves the target in `OnUpdate`, the camera may trail by one frame.

## Make it yours

- Set `DeadZone` and `LookAhead` to zero for a camera that is locked to the player.
- Clamp `m_Smoothed` between two corner values to keep the camera inside the level.

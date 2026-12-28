---
title: Enemy waves
group: Combat
order: 80
summary: Spawns waves of enemies on a timer, with more enemies in each wave.
---
A spawner for survival and tower defense games. It places enemies on a circle around itself, pauses between waves, and can wait until the current wave is gone.

## Set it up

1. Make an enemy and save it as a prefab (right-click it in Entities, Save as Prefab). Then delete it from the scene.
2. Create an empty 2D entity where the arena centre is.
3. Add the script below and assign the prefab to Enemy Prefab.
4. Set Wave Count to 0 for endless waves.

```csharp WaveSpawner.cs
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class WaveSpawner : EntityScript
{
    public Entity? EnemyPrefab;
    public int WaveCount = 5;                   // 0 = endless
    public int FirstWaveSize = 3;
    public int AddedPerWave = 2;
    public float SpawnInterval = 0.4f;
    public float PauseBetweenWaves = 4f;
    public float Radius = 8f;
    public bool WaitUntilCleared = true;

    public int Wave { get; private set; }
    public event Action<int>? WaveStarted;
    public event Action? Finished;

    private readonly List<Entity> m_Alive = new();

    public override void OnStart()
    {
        if (EnemyPrefab == null) Log.Warn("WaveSpawner: assign an enemy prefab.");
        else RunCoroutine(Run);
    }

    private async Task Run()
    {
        while (WaveCount <= 0 || Wave < WaveCount)
        {
            await new WaitForSeconds(PauseBetweenWaves);

            int size = FirstWaveSize + AddedPerWave * Wave;
            Wave++;
            WaveStarted?.Invoke(Wave);

            for (int i = 0; i < size; i++)
            {
                Spawn();
                await new WaitForSeconds(SpawnInterval);
            }

            if (WaitUntilCleared) await new WaitUntil(IsCleared);
        }
        Finished?.Invoke();
    }

    private void Spawn()
    {
        if (EnemyPrefab == null || Transform2D == null) return;

        float angle = ParallelRandom.NextFloat(0f, Mathf.TwoPI);
        Vector2 offset = new Vector2(Mathf.Cos(angle), Mathf.Sin(angle)) * Radius;
        m_Alive.Add(Instantiate2D(EnemyPrefab, Transform2D.WorldPosition + offset));
    }

    private bool IsCleared()
    {
        foreach (Entity enemy in m_Alive)
            if (enemy) return false;            // false once an entity is destroyed
        m_Alive.Clear();
        return true;
    }
}
```

## How it works

- The whole schedule reads from top to bottom in one `async` method started with `RunCoroutine`.
- `WaitForSeconds` uses game time, so waves stop while the game is paused.
- When the spawner is destroyed or the scene changes, the coroutine ends by itself.
- `WaitUntilCleared` needs enemies that are destroyed when they die. Disabled enemies still count as alive.

## Make it yours

- Keep a list of prefabs and pick a stronger one every third wave.
- Show the wave number by subscribing to `WaveStarted` from your HUD.
- Multiply `SpawnInterval` by 0.9 after each wave.

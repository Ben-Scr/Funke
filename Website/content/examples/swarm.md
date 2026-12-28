---
title: Swarm of thousands
group: Many objects
order: 160
summary: Thousands of sprites that chase the mouse, moved in parallel by a job.
---
One script spawns the swarm and one job moves all of it on several processor cores. Use this when you have too many objects for one script each: flocks, crowds or bullet storms.

## Set it up

1. Create a small sprite with scale (0.12, 0.12) and no physics. Save it as a prefab and delete it from the scene.
2. Create an empty 2D entity and add the script below.
3. Assign the prefab to Prefab. The scene needs a Camera 2D.

```csharp SwarmController.cs
using Funke;
using Funke.Components;
using Funke.Jobs;
using Funke.Native;

public struct Swarmer : IComponent
{
    public Vector2 Velocity;
    public float Agility;
}

public class SwarmController : EntityScript
{
    public Entity? Prefab;
    public int Count = 5000;
    public float SpawnRadius = 8f;
    public float Acceleration = 14f;
    public float MaxSpeed = 7f;

    private Scene? m_Scene;

    private struct Chase : IJobQuery
    {
        public Vector2 Target;
        public float Acceleration;
        public float MaxSpeed;
        public float Dt;

        public void Execute(ref NativeTransform2D transform, ref Swarmer swarmer)
        {
            Vector2 toTarget = Target - transform.LocalPosition;
            float distance = toTarget.Length();
            if (distance > 0.01f)
                swarmer.Velocity += toTarget * (Acceleration * swarmer.Agility * Dt / distance);

            float speed = swarmer.Velocity.Length();
            if (speed > MaxSpeed) swarmer.Velocity *= MaxSpeed / speed;

            transform.LocalPosition += swarmer.Velocity * Dt;
        }
    }

    public override void OnStart()
    {
        if (Prefab == null)
        {
            Log.Warn("SwarmController: assign a prefab.");
            return;
        }

        for (int i = 0; i < Count; i++)
        {
            float angle = ParallelRandom.NextFloat(0f, Mathf.TwoPI);
            float radius = Mathf.Sqrt(ParallelRandom.NextFloat()) * SpawnRadius;   // even over the disc
            Entity entity = Instantiate2D(Prefab, new Vector2(Mathf.Cos(angle), Mathf.Sin(angle)) * radius);

            entity.AddNativeComponent<Swarmer>();
            ref Swarmer swarmer = ref entity.GetNativeComponent<Swarmer>();
            swarmer.Velocity = new Vector2(ParallelRandom.NextFloat(-2f, 2f), ParallelRandom.NextFloat(-2f, 2f));
            swarmer.Agility = ParallelRandom.NextFloat(0.4f, 1.6f);
        }
        // Only query once swarmers exist.
        if (Count > 0) m_Scene = SceneManager.GetActiveScene();
    }

    public override void OnUpdate()
    {
        if (m_Scene == null || Camera2D.Main is not { } camera) return;

        var job = new Chase
        {
            Target = camera.ScreenToWorld(Input.MousePosition),
            Acceleration = Acceleration,
            MaxSpeed = MaxSpeed,
            Dt = Mathf.Min(Time.DeltaTime, 0.05f),
        };
        m_Scene.ScheduleParallel(job, batchSize: 512).Complete();
    }
}
```

## How it works

- `Swarmer` is a struct component. The engine keeps all of them packed in memory, which is what makes the loop fast.
- The `ref` parameters of `Execute` tell the job which components to visit. Only entities with both are processed.
- `Complete` waits for the workers, so the positions are finished before the frame is drawn.
- Inside the job you work with your own values only. Do not create or destroy entities there.
- The prefab has no parent, so local and world position are the same.
- Web builds have no worker threads for C#. The job then runs on one core.

## Make it yours

- Negate `Acceleration` while the mouse button is held to scatter the swarm.
- For more than a few tens of thousands, or on phones, move the loop to a native C++ system.

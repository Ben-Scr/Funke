using System;
using System.Diagnostics;
using Funke;

namespace BoltScriptBench;

internal readonly record struct LifecycleTimes(long Create, long Move, long Read, long Destroy, long Record = 0, long Playback = 0);

internal static class ManagedLifecycle
{
    // Both clocks report their results in 100 ns ticks.
    private static long ElapsedTicks(long start) =>
        Stopwatch.GetElapsedTime(start, Stopwatch.GetTimestamp()).Ticks;

    public static LifecycleTimes MeasurePoints(int count)
    {
        var ids = new ulong[count];
        var xy = new float[count * 2];
        long start = Stopwatch.GetTimestamp();
        int created = RuntimePoints2D.Create(ids);
        long create = ElapsedTicks(start);
        try
        {
            bool valid = created == count && RuntimePoints2D.CountAlive(ids) == count;
            start = Stopwatch.GetTimestamp();
            int moved = RuntimePoints2D.Translate(ids, 1f, 2f);
            long move = ElapsedTicks(start);

            start = Stopwatch.GetTimestamp();
            int read = RuntimePoints2D.ReadPositions(ids, xy);
            float checksum = 0f;
            int i = 0;
            for (; i + 15 < xy.Length; i += 16)
                checksum += (xy[i] + xy[i + 1]) + (xy[i + 2] + xy[i + 3])
                    + (xy[i + 4] + xy[i + 5]) + (xy[i + 6] + xy[i + 7])
                    + (xy[i + 8] + xy[i + 9]) + (xy[i + 10] + xy[i + 11])
                    + (xy[i + 12] + xy[i + 13]) + (xy[i + 14] + xy[i + 15]);
            for (; i < xy.Length; i += 2) checksum += xy[i] + xy[i + 1];
            long readTicks = ElapsedTicks(start);

            start = Stopwatch.GetTimestamp();
            int destroyed = RuntimePoints2D.Destroy(ids);
            long destroy = ElapsedTicks(start);
            if (!valid || moved != count || read != count || checksum != 3 * count ||
                destroyed != count || RuntimePoints2D.CountAlive(ids) != 0)
                throw new InvalidOperationException("Anzahl, Positionssumme oder Lebenszyklus der Punkt-IDs fehlerhaft.");
            return new LifecycleTimes(create, move, readTicks, destroy);
        }
        finally
        {
            if (RuntimePoints2D.CountAlive(ids) != 0) RuntimePoints2D.Destroy(ids);
        }
    }

    public static LifecycleTimes MeasureNative(int count)
    {
        var scene = SceneManager.GetActiveScene()!;
        var ids = new ulong[count];
        int created = 0;
        try
        {
            long start = Stopwatch.GetTimestamp();
            long recorded, played;
            using (var spawn = new EntityCommandBuffer())
            {
                for (int i = 0; i < count; i++)
                {
                    EntityRef entity = spawn.Create();
                    spawn.AddComponent(entity, new BenchMotion { VelocityX = 1 + i % 2, VelocityY = 2 });
                }
                recorded = Stopwatch.GetTimestamp();
                created = spawn.PlaybackInto(ids);
                played = Stopwatch.GetTimestamp();
            }
            long create = ElapsedTicks(start);
            long record = Stopwatch.GetElapsedTime(start, recorded).Ticks;
            long playback = Stopwatch.GetElapsedTime(recorded, played).Ticks;

            int moved = 0;
            start = Stopwatch.GetTimestamp();
            foreach (ref BenchMotion motion in scene.QueryRef<BenchMotion>())
            {
                motion.X += motion.VelocityX;
                motion.Y += motion.VelocityY;
                moved++;
            }
            long update = ElapsedTicks(start);

            int read = 0;
            float sum = 0;
            start = Stopwatch.GetTimestamp();
            foreach (ref BenchMotion motion in scene.QueryRef<BenchMotion>())
            {
                sum += motion.X + motion.Y;
                read++;
            }
            long queryRead = ElapsedTicks(start);

            start = Stopwatch.GetTimestamp();
            foreach (ulong id in ids) Entity.FromID(id).Destroy();
            long destroy = ElapsedTicks(start);
            if (created != count || moved != count || read != count || sum != 3 * count + count / 2)
                throw new InvalidOperationException("Native Query: Zeilenanzahl oder Positionssumme fehlerhaft.");
            foreach (ulong id in ids)
                if (Entity.FromID(id)) throw new InvalidOperationException("Native Entity wurde nicht gelöscht.");
            created = 0;
            return new LifecycleTimes(create, update, queryRead, destroy, record, playback);
        }
        finally
        {
            for (int i = 0; i < created; i++)
                if (Entity.FromID(ids[i])) Entity.FromID(ids[i]).Destroy();
        }
    }

    public static LifecycleTimes Measure(int count)
    {
        var entities = new Entity[count];
        bool destroyed = false;
        try
        {
            long start = Stopwatch.GetTimestamp();
            for (int i = 0; i < count; i++)
                entities[i] = Entity.Create();
            long create = ElapsedTicks(start);

            foreach (Entity entity in entities)
            {
                if (!entity) throw new InvalidOperationException("Entity konnte nicht erzeugt werden.");
                if (!entity.HasComponent<Transform2D>()) entity.AddComponent<Transform2D>();
            }

            var step = new Vector2(1f, 2f);
            start = Stopwatch.GetTimestamp();
            for (int i = 0; i < count; i++)
                entities[i].Transform2D!.Position = entities[i].Transform2D!.Position + step;
            long move = ElapsedTicks(start);

            float checksum = 0f;
            start = Stopwatch.GetTimestamp();
            for (int i = 0; i < count; i++)
            {
                Vector2 position = entities[i].Transform2D!.Position;
                checksum += position.X + position.Y;
            }
            long read = ElapsedTicks(start);

            start = Stopwatch.GetTimestamp();
            for (int i = 0; i < count; i++)
                entities[i].Destroy();
            long destroy = ElapsedTicks(start);

            foreach (Entity entity in entities)
                if (entity) throw new InvalidOperationException("Entity wurde nicht gelöscht.");
            destroyed = true;
            if (checksum != 3 * count) throw new InvalidOperationException("Positionssumme fehlerhaft.");
            return new LifecycleTimes(create, move, read, destroy);
        }
        finally
        {
            if (!destroyed)
                foreach (Entity entity in entities)
                    if (entity) entity.Destroy();
        }
    }
}

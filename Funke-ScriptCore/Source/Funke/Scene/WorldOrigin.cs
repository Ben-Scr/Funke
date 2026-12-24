using System;
using System.Runtime.InteropServices;

namespace Funke;

/// <summary>A place in the whole world in double precision, independent of the current <see cref="WorldOrigin"/>. Store and send this instead of a <see cref="Vector3"/> in large worlds.</summary>
public record struct WorldPosition(double X, double Y, double Z)
{
    public static WorldPosition operator +(WorldPosition a, WorldPosition b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
    public static WorldPosition operator -(WorldPosition a, WorldPosition b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
}

/// <summary>One move of the <see cref="WorldOrigin"/>.</summary>
public readonly record struct WorldOriginShift(WorldPosition OldOrigin, WorldPosition NewOrigin)
{
    /// <summary>Converts a position remembered from before the shift into the coordinates after it.</summary>
    public Vector3 Apply(Vector3 local) => new(
        (float)(local.X - (NewOrigin.X - OldOrigin.X)),
        (float)(local.Y - (NewOrigin.Y - OldOrigin.Y)),
        (float)(local.Z - (NewOrigin.Z - OldOrigin.Z)));
}

/// <summary>
/// Keeps large 3D worlds precise. Positions are floats, which get coarse a few kilometres from zero. This moves the zero
/// point along: every loaded 3D scene, its physics, particles, sounds and render history shift together, so nothing
/// changes in the world. Positions your scripts remember must be shifted in <see cref="Shifted"/>.
/// </summary>
public static unsafe class WorldOrigin
{
    /// <summary>Raised after everything has moved, before the frame's first fixed step.</summary>
    public static event Action<WorldOriginShift>? Shifted;

    /// <summary>Where the local zero point lies in the whole world. Whole units; zero until the first shift.</summary>
    public static WorldPosition Current
    {
        get
        {
            double x, y, z;
            InternalCalls.WorldOrigin_Get(&x, &y, &z);
            return new WorldPosition(x, y, z);
        }
    }

    /// <summary>Counts the shifts. A job that took positions under another epoch has outdated local coordinates.</summary>
    public static uint Epoch => InternalCalls.WorldOrigin_GetEpoch();

    /// <summary>The place in the whole world of a local position, such as <c>Transform3D.Position</c> of a root entity.</summary>
    public static WorldPosition ToGlobal(Vector3 local)
    {
        WorldPosition origin = Current;
        return new WorldPosition(origin.X + local.X, origin.Y + local.Y, origin.Z + local.Z);
    }

    /// <summary>The local position of a place in the whole world.</summary>
    public static Vector3 ToLocal(WorldPosition global)
    {
        WorldPosition origin = Current;
        return new Vector3((float)(global.X - origin.X), (float)(global.Y - origin.Y), (float)(global.Z - origin.Z));
    }

    /// <summary>
    /// Moves the origin before the next frame's first fixed step; the coordinates are rounded to whole units. False outside
    /// Play mode, without the 3D module, or beyond two billion units.
    /// </summary>
    public static bool MoveTo(WorldPosition origin) => InternalCalls.WorldOrigin_Request(origin.X, origin.Y, origin.Z);

    /// <summary>
    /// Call every frame with the local position of the player or camera: moves the origin near it once it is further than
    /// <paramref name="threshold"/> from zero on any axis, in multiples of <paramref name="step"/>. True when it asked for a shift.
    /// </summary>
    public static bool Follow(Vector3 focus, float threshold = 512f, float step = 256f)
    {
        if (!(threshold > 0f) || !(step >= 1f) || step > threshold)
            throw new ArgumentException("threshold must be positive and step between 1 and threshold.");
        step = MathF.Round(step);
        double x = Snap(focus.X, threshold, step), y = Snap(focus.Y, threshold, step), z = Snap(focus.Z, threshold, step);
        if (x == 0 && y == 0 && z == 0) return false;
        return MoveTo(Current + new WorldPosition(x, y, z));
    }

    private static double Snap(float value, float threshold, float step)
        => Math.Abs(value) > threshold ? Math.Round(value / (double)step) * step : 0;

    [UnmanagedCallersOnly]
    internal static void RaiseShiftedFromNative(double oldX, double oldY, double oldZ, double newX, double newY, double newZ)
    {
        Action<WorldOriginShift>? handlers = Shifted;
        if (handlers == null) return;
        var shift = new WorldOriginShift(new(oldX, oldY, oldZ), new(newX, newY, newZ));
        // One failing handler must not leave the positions of the others behind.
        foreach (Action<WorldOriginShift> handler in handlers.GetInvocationList())
        {
            try { handler(shift); }
            catch (Exception ex) { Interop.ScriptExceptionLog.Report("WorldOrigin.Shifted handler", ex); }
        }
    }
}

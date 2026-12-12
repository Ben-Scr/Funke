using System;
using System.Runtime.InteropServices;
using System.Threading;
using Funke;
using Funke.Components;
using Funke.Jobs;

// Native reads the lifecycle from Transform2D: Position.X counts OnStart, Position.Y counts OnDestroy, Scale.X names the variant.
public sealed class SwapProbe : EntityScript, IHotReloadState
{
#if SWAP_FAULTY
    private const float k_Variant = 2;
#elif SWAP_V3
    private const float k_Variant = 3;
#else
    private const float k_Variant = 1;
#endif

    public int Authored;
    public int Ticks;
    public bool HoldJob;
    public bool Release;
    private bool m_Scheduled;

    public override void OnStart()
    {
        Transform2D t = Transform2D!;
        t.Position = new Vector2(t.Position.X + 1, t.Position.Y);
        t.Scale = new Vector2(k_Variant, 1);
#if SWAP_FAULTY
        throw new InvalidOperationException("SwapProbe OnStart failure");
#endif
    }

    public override void OnUpdate()
    {
        ++Ticks;
        // Holds a script job until the test sets Release, so the reload drain has work it must wait for.
        if (HoldJob && !m_Scheduled)
        {
            m_Scheduled = true;
            _ = Job.Schedule(() => { while (!Volatile.Read(ref Release)) Thread.Sleep(1); });
        }
    }

    public override void OnDestroy()
    {
        Transform2D t = Transform2D!;
        t.Position = new Vector2(t.Position.X, t.Position.Y + 1);
#if SWAP_FAULTY
        throw new InvalidOperationException("SwapProbe OnDestroy failure");
#endif
    }

    public void CaptureReloadState(ReloadState state) => state.Set("Ticks", Ticks);

    public void RestoreReloadState(ReloadState state)
    {
        if (state.TryGet("Ticks", out int ticks)) Ticks = ticks;
    }
}

// EDT-036: V3 swaps the two fields (same size), so the native restore contract version must change.
[StructLayout(LayoutKind.Sequential)]
public struct SwapData : IComponent
{
#if SWAP_V3
    public float Speed;
    public int Count;
#else
    public int Count;
    public float Speed;
#endif
}

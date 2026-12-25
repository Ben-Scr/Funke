using System;
using System.Collections.Generic;
using Funke;

/// <summary>The sirens of the two nearest police cars that are in a hurry. More of them at once would only be noise.</summary>
public class Sirens : EntityScript
{
    public List<AudioSource> Voices = new();
    public float Volume = 0.34f;
    private readonly float[] m_Now = new float[2];
    /// <summary>How loud the nearest siren is, from 0 to 1.</summary>
    public float Now => m_Now[0];
    public static Sirens? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnUpdate()
    {
        Span<float> near = stackalloc float[2]; near.Clear(); foreach (PoliceCar c in Dispatch.Current?.Cars ?? new()) { if (!c.Loud) continue; float v = Sfx.Near(c.Position); if (v > near[0]) { near[1] = near[0]; near[0] = v; } else if (v > near[1]) near[1] = v; }
        for (int i = 0; i < Voices.Count && i < 2; i++)
        {
            AudioSource a = Voices[i]; m_Now[i] = Mathf.MoveTowards(m_Now[i], near[i] * (i == 0 ? 1f : 0.6f), Time.UnscaledDeltaTime * 1.6f); float v = m_Now[i] * Volume * GameSettings.Sound;
            if (v < 0.01f || Time.TimeScale == 0f) { if (a.IsPlaying) a.Stop(); continue; } a.Volume = v; if (!a.IsPlaying) a.Play();
        }
    }
}

using System;
using Funke;

/// <summary>What can frighten people: a loud crash, a theft, somebody hurt, a shot or an explosion.</summary>
public enum Fright { Noise, Theft, Hurt, Shot }

/// <summary>Anything that people near by should notice. Raise it; whoever wants to react listens.</summary>
public static class Alarm
{
    public static event Action<Fright, Vector3, float>? Raised;
    [ResetOnPlay] private static void Forget() => Raised = null;
    public static void Raise(Fright what, Vector3 at, float within) => Raised?.Invoke(what, at, within);
}

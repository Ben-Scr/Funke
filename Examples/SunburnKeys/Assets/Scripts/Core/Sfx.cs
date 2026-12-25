using System;
using System.Collections.Generic;
using Funke;
using Random = Funke.Random;

/// <summary>All short sounds of the game, played by name. Files that end in a number are takes of the same sound.</summary>
public class Sfx : EntityScript
{
    public List<Audio> Clips = new();
    private static readonly Dictionary<string, List<Audio>> s_Names = new();
    private static readonly Dictionary<string, (int Take, float At)> s_Last = new();
    private static readonly Random s_Random = new();
    [ResetOnPlay] private static void Forget() { s_Names.Clear(); s_Last.Clear(); }

    public override void OnAwake()
    {
        s_Names.Clear();
        foreach (Audio clip in Clips)
        {
            string file = clip.Name, name = (file.IndexOf('.') is var dot && dot > 0 ? file[..dot] : file).TrimEnd("0123456789".ToCharArray());
            if (!s_Names.TryGetValue(name, out List<Audio>? takes)) s_Names[name] = takes = new List<Audio>();
            takes.Add(clip);
        }
    }

    /// <summary>1 near the player, 0 far away.</summary>
    public static float Near(Vector3 at) => CameraFollow.Current is { } view ? Mathf.Clamp01(1f - (Vector3.Distance(at, view.At) - 8f) / 47f) is var n ? n * n : 0f : 0f;
    public static void Play(string name, float volume, Vector3 at) { if (Near(at) is > 0.02f and var near) Play(name, volume * near); }
    /// <summary>Never the same take twice in a row, and never the same sound twice in one moment.</summary>
    public static void Play(string name, float volume = 1f)
    {
        if (GameSettings.Sound <= 0f || !s_Names.TryGetValue(name, out List<Audio>? takes)) return;
        float now = Time.RealtimeSinceStartup; int take = s_Random.NextInt(0, takes.Count); if (s_Last.TryGetValue(name, out var last)) { if (now - last.At < 0.03f) return; if (take == last.Take) take = (take + 1) % takes.Count; }
        s_Last[name] = (take, now); takes[take].StartOneShot(volume * GameSettings.Sound, Mix.Town);
    }
}

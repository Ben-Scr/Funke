using System;
using System.Collections.Generic;
using Funke;

/// <summary>Player settings, kept in PlayerPrefs. The engine mutes automated runs by itself.</summary>
public static class GameSettings
{
    public static event Action? Changed;
    private static readonly Dictionary<string, float> s_Read = new();
    [ResetOnPlay] private static void Forget() { Changed = null; s_Read.Clear(); }

    public static float Sound { get => Get("sound", 0.8f); set => Set("sound", Mathf.Clamp01(value)); }
    public static float Shake { get => Get("shake", 1f); set => Set("shake", Mathf.Clamp01(value)); }

    /// <summary>Red drops and stains. Off at first.</summary>
    public static bool Blood { get => Get("blood", 0f) > 0.5f; set => Set("blood", value ? 1f : 0f); }
    public static float Music { get => Get("music", 0.6f); set => Set("music", Mathf.Clamp01(value)); }

    private static float Get(string key, float fallback) { if (!s_Read.TryGetValue(key, out float v)) s_Read[key] = v = PlayerPrefs.GetFloat("keys." + key, fallback); return v; }
    private static void Set(string key, float value) { s_Read[key] = value; PlayerPrefs.SetFloat("keys." + key, value); Changed?.Invoke(); }
}

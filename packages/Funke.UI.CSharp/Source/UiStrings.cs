using System;
using System.Collections.Generic;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// The text the ready-made controls show and read out ("Delete clip", "Next", "Page {0} of {1}"), keyed by stable ids
/// such as <c>timeline.deleteClip</c>. A lookup takes, in order: an <see cref="Override"/> for the current language, one
/// for every language, the game's own translation of <c>funke.ui.&lt;id&gt;</c> from <c>Assets/Localization</c> (when
/// the engine runs and the game has that key), the built-in set for the language (English and German ship), then
/// English, then the id itself. <see cref="Language"/> follows the engine's <see cref="Localization"/> unless set;
/// every change raises <see cref="Changed"/>, and the controls raise their own Changed so views rebuild. Main thread only.
/// </summary>
public static class UiStrings
{
    /// <summary>Prefix of the keys the game's language files can use to translate or reword a built-in string.</summary>
    public const string EngineKeyPrefix = "funke.ui.";

    private static readonly Dictionary<string, Dictionary<string, string>> s_BuiltIn = new(StringComparer.OrdinalIgnoreCase)
    {
        ["en"] = UiStringTables.English(),
        ["de"] = UiStringTables.German(),
    };
    // Language "" holds overrides for every language.
    private static readonly Dictionary<string, Dictionary<string, string>> s_Overrides = new(StringComparer.OrdinalIgnoreCase);
    private static readonly Dictionary<string, string> s_Resolved = new(StringComparer.Ordinal);
    private static readonly List<(WeakReference<object> Owner, Action<object> Refresh)> s_Listeners = [];
    private static string s_Language = "";
    private static string? s_Current;
    private static bool s_UseEngine = true, s_Hooked;
    private static int s_Revision;

    /// <summary>Raised after the language, an override or the engine's language changed.</summary>
    public static event Action? Changed;

    /// <summary>A language code such as "de" or "de-AT" for the built-in strings; empty follows the engine's
    /// <see cref="Localization.CurrentLanguage"/> (English without an engine or language files).</summary>
    public static string Language
    {
        get => s_Language;
        set
        {
            value ??= "";
            if (s_Language == value) return;
            s_Language = value;
            Refresh();
        }
    }

    /// <summary>The language lookups use now.</summary>
    public static string CurrentLanguage => s_Current ??= ResolveLanguage();

    /// <summary>False ignores the game's <c>funke.ui.*</c> translations and the engine's language.</summary>
    public static bool UseEngineLocalization
    {
        get => s_UseEngine;
        set
        {
            if (s_UseEngine == value) return;
            s_UseEngine = value;
            Refresh();
        }
    }

    /// <summary>Grows with every change; lets code that caches text built from these strings see that it is stale.</summary>
    public static int Revision => s_Revision;

    /// <summary>Languages with a built-in set.</summary>
    public static IReadOnlyCollection<string> BuiltInLanguages => s_BuiltIn.Keys;

    /// <summary>The built-in strings of <paramref name="language"/>, or null; a start for adding a language with
    /// <see cref="Override"/>.</summary>
    public static IReadOnlyDictionary<string, string>? BuiltIn(string language) =>
        s_BuiltIn.TryGetValue(language ?? "", out var table) ? table : null;

    /// <summary>The text for <paramref name="key"/>.</summary>
    public static string Get(string key)
    {
        if (string.IsNullOrEmpty(key)) return "";
        if (s_Resolved.TryGetValue(key, out var cached)) return cached;
        string value = Resolve(key);
        s_Resolved[key] = value;
        return value;
    }

    /// <summary><see cref="Get"/> with <c>{0}</c> filled in; a malformed pattern comes back as it is.</summary>
    public static string Format(string key, object? arg0) => FormatPattern(Get(key), [arg0]);
    public static string Format(string key, object? arg0, object? arg1) => FormatPattern(Get(key), [arg0, arg1]);
    public static string Format(string key, object? arg0, object? arg1, object? arg2) => FormatPattern(Get(key), [arg0, arg1, arg2]);
    public static string Format(string key, params object?[] args) => FormatPattern(Get(key), args);

    /// <summary>Replaces the text of <paramref name="key"/> in <paramref name="language"/> (null or empty: every
    /// language); a null <paramref name="value"/> removes the override.</summary>
    public static void Override(string key, string? value, string? language = null)
    {
        ArgumentException.ThrowIfNullOrEmpty(key);
        language ??= "";
        if (value is null)
        {
            if (!s_Overrides.TryGetValue(language, out var table) || !table.Remove(key)) return;
        }
        else
        {
            if (!s_Overrides.TryGetValue(language, out var table)) s_Overrides[language] = table = new(StringComparer.Ordinal);
            if (table.TryGetValue(key, out var old) && old == value) return;
            table[key] = value;
        }
        Refresh();
    }

    /// <summary>Removes every override.</summary>
    public static void ClearOverrides()
    {
        if (s_Overrides.Count == 0) return;
        s_Overrides.Clear();
        Refresh();
    }

    /// <summary>Looks everything up again and tells the controls, such as after the game loaded other language files.</summary>
    public static void Refresh()
    {
        s_Resolved.Clear();
        s_Current = null;
        ++s_Revision;
        Changed?.Invoke();
        for (int i = s_Listeners.Count - 1; i >= 0; --i)
        {
            if (s_Listeners[i].Owner.TryGetTarget(out var owner)) s_Listeners[i].Refresh(owner);
            else s_Listeners.RemoveAt(i);
        }
    }

    // Controls listen weakly, so one that is dropped without being disposed is still collected.
    internal static void Track(object owner, Action<object> refresh)
    {
        if (s_Listeners.Count > 64) s_Listeners.RemoveAll(static l => !l.Owner.TryGetTarget(out _));
        s_Listeners.Add((new WeakReference<object>(owner), refresh));
        HookEngine();
    }

    private static string Resolve(string key)
    {
        string language = CurrentLanguage;
        if (s_Overrides.Count > 0)
        {
            if (s_Overrides.TryGetValue(language, out var exact) && exact.TryGetValue(key, out var a)) return a;
            if (BaseCode(language) is { } code && s_Overrides.TryGetValue(code, out var near) && near.TryGetValue(key, out var b)) return b;
            if (s_Overrides.TryGetValue("", out var all) && all.TryGetValue(key, out var c)) return c;
        }
        if (s_UseEngine && UiEngine.HasLocalization)
        {
            try
            {
                string engineKey = EngineKeyPrefix + key;
                if (Localization.Has(engineKey)) return Localization.Get(engineKey);
            }
            catch (Exception) { UiEngine.HasLocalization = false; }
        }
        if (s_BuiltIn.TryGetValue(language, out var table) && table.TryGetValue(key, out var d)) return d;
        if (BaseCode(language) is { } baseCode && s_BuiltIn.TryGetValue(baseCode, out var baseTable) && baseTable.TryGetValue(key, out var e)) return e;
        return s_BuiltIn["en"].TryGetValue(key, out var english) ? english : key;
    }

    private static string ResolveLanguage()
    {
        HookEngine();
        if (s_Language.Length > 0) return s_Language;
        if (s_UseEngine && UiEngine.HasLocalization)
        {
            try
            {
                string engine = Localization.CurrentLanguage;
                if (!string.IsNullOrEmpty(engine)) return engine;
            }
            catch (Exception) { UiEngine.HasLocalization = false; }
        }
        return "en";
    }

    private static string? BaseCode(string language)
    {
        int dash = language.IndexOfAny(['-', '_']);
        return dash > 0 ? language[..dash] : null;
    }

    private static void HookEngine()
    {
        if (s_Hooked) return;
        s_Hooked = true;
        Localization.LanguageChanged += static () =>
        {
            if (s_UseEngine) Refresh();
        };
    }

    private static string FormatPattern(string pattern, object?[] args)
    {
        try { return string.Format(CultureInfo.InvariantCulture, pattern, args); }
        catch (FormatException) { return pattern; }
    }
}

// Whether the engine's calls can be made: off the engine (tests, other hosts) its function pointers are null and calling
// one crashes, so look first. Where reflection is trimmed away, assume the engine.
internal static class UiEngine
{
    public static bool HasLocalization = Bound("Localization_HasKey");

    private static unsafe bool Bound(string name)
    {
        try
        {
            var type = typeof(global::Funke.Input).Assembly.GetType("Funke.Interop.NativeCallbacks");
            var bindings = type?.GetField("Bindings", System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic)?.GetValue(null);
            var field = bindings?.GetType().GetField(name);
            if (bindings is null || field is null) return true;
            return field.GetValue(bindings) switch
            {
                IntPtr pointer => pointer != IntPtr.Zero,
                System.Reflection.Pointer boxed => System.Reflection.Pointer.Unbox(boxed) != null,
                _ => true
            };
        }
        catch (Exception) { return true; }
    }
}

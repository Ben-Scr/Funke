using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Funke;

/// <summary>
/// Small typed key/value store for settings and simple progress (volume, best score, unlocked level).
/// Stored as <c>prefs.json</c> in <see cref="Application.PersistentDataPath"/>; saved automatically on quit
/// and when editor play mode stops. Use <see cref="SaveData"/> for larger structured save games.
/// </summary>
public static unsafe class PlayerPrefs
{
    internal const string FileName = "prefs.json";
    private const int FormatVersion = 1;

    private enum ValueKind { Int, Float, String }

    private readonly record struct Entry(ValueKind Kind, long Int, double Float, string? Text);

    private static readonly object s_Lock = new();
    private static Dictionary<string, Entry>? s_Values;
    private static bool s_Dirty;
    private static string? s_PathOverride;

    private enum Operation { GetInt, GetFloat, GetString, SetInt, SetFloat, SetString, HasKey, DeleteKey, DeleteAll, Save }
    private static bool UseNative => s_PathOverride == null && Interop.NativeCallbacks.Bindings.PlayerPrefs_Access != null;

    private static int Access(Operation op, string key, ref ulong number, byte[]? buffer = null)
    {
        byte[] path = NativePath(op == Operation.Save);
        byte[] name = System.Text.Encoding.UTF8.GetBytes(key);
        fixed (byte* p = path, k = name, text = buffer)
        fixed (ulong* bits = &number)
        {
            int result = Interop.NativeCallbacks.Bindings.PlayerPrefs_Access(p, (int)op, k, name.Length, bits, text, buffer?.Length ?? 0);
            if (result == -3) throw new InvalidDataException("Unsupported PlayerPrefs format version.");
            if (result < -1) throw new IOException("Could not access player preferences.");
            return result;
        }
    }

    private static int Access(Operation op, string key = "")
    {
        ulong unused = 0;
        return Access(op, key, ref unused);
    }

    /// <summary>Stores an integer; read it back with <see cref="GetInt"/>. Use <see cref="SetLong"/> for values outside the int range.</summary>
    public static void SetInt(string key, int value) => SetLong(key, value);
    /// <summary>Stores a 64-bit integer; read it back with <see cref="GetLong"/>. Shares the slot with <see cref="SetInt(string, int)"/>.</summary>
    public static void SetLong(string key, long value) => Set(key, new Entry(ValueKind.Int, value, 0, null));
    [Obsolete("Use SetInt(string, int) or SetLong(string, long); GetInt clamps values outside the int range.")]
    [System.ComponentModel.EditorBrowsable(System.ComponentModel.EditorBrowsableState.Never)]
    public static void SetInt(string key, long value) => SetLong(key, value);
    public static void SetFloat(string key, double value) => Set(key, new Entry(ValueKind.Float, 0, value, null));
    public static void SetString(string key, string value)
        => Set(key, new Entry(ValueKind.String, 0, 0, value ?? throw new ArgumentNullException(nameof(value))));
    public static void SetBool(string key, bool value) => SetInt(key, value ? 1 : 0);

    /// <summary>Returns <paramref name="defaultValue"/> when the key is missing or holds another type.</summary>
    public static int GetInt(string key, int defaultValue = 0)
        => TryGet(key, ValueKind.Int, out Entry e) ? (int)Math.Clamp(e.Int, int.MinValue, int.MaxValue) : defaultValue;
    public static long GetLong(string key, long defaultValue = 0)
        => TryGet(key, ValueKind.Int, out Entry e) ? e.Int : defaultValue;
    public static float GetFloat(string key, float defaultValue = 0f)
        => TryGet(key, ValueKind.Float, out Entry e) ? (float)e.Float : defaultValue;
    public static double GetDouble(string key, double defaultValue = 0)
        => TryGet(key, ValueKind.Float, out Entry e) ? e.Float : defaultValue;
    public static string GetString(string key, string defaultValue = "")
        => TryGet(key, ValueKind.String, out Entry e) ? e.Text! : defaultValue;
    public static bool GetBool(string key, bool defaultValue = false)
        => TryGet(key, ValueKind.Int, out Entry e) ? e.Int != 0 : defaultValue;

    public static bool HasKey(string key)
    {
        ValidateKey(key);
        if (UseNative) return Access(Operation.HasKey, key) == 1;
        lock (s_Lock) return Load(readOnly: true).ContainsKey(key);
    }

    public static void DeleteKey(string key)
    {
        ValidateKey(key);
        if (UseNative) { Access(Operation.DeleteKey, key); return; }
        lock (s_Lock)
        {
            if (Load().Remove(key)) s_Dirty = true;
        }
    }

    public static void DeleteAll()
    {
        if (UseNative) { Access(Operation.DeleteAll); return; }
        lock (s_Lock)
        {
            Load().Clear();
            s_Dirty = true;
        }
    }

    /// <summary>Writes pending changes to disk now. Safe to call often; does nothing when nothing changed.</summary>
    public static void Save()
    {
        if (UseNative) { Access(Operation.Save); return; }
        lock (s_Lock)
        {
            if (!s_Dirty || s_Values == null) return;

            var values = new JsonObject();
            foreach (var (key, entry) in s_Values)
            {
                values[key] = entry.Kind switch
                {
                    ValueKind.Int => new JsonObject { ["int"] = entry.Int },
                    ValueKind.Float => new JsonObject { ["float"] = entry.Float },
                    _ => new JsonObject { ["string"] = entry.Text },
                };
            }

            var root = new JsonObject { ["version"] = FormatVersion, ["values"] = values };
            AtomicFile.WriteAllText(GetPath(), root.ToJsonString(new JsonSerializerOptions { WriteIndented = true }));
            s_Dirty = false;
        }
    }

    internal static void SaveQuietly()
    {
        try { Save(); }
        catch (Exception ex) { Log.Error($"PlayerPrefs: failed to save: {ex.Message}"); }
    }

    // Tests point the store at a temp file; null restores the default location.
    internal static void ResetForTests(string? path)
    {
        lock (s_Lock)
        {
            s_PathOverride = path;
            s_Values = null;
            s_Dirty = false;
        }
    }

    private static (string? Root, string Company, string Name, string Profile) s_NativePathKey;
    private static byte[]? s_NativePath;

    // PersistentDataPath creates its folder on every call. Reads and writes stay in memory, so the folder only has
    // to exist when the file is written: on Save, and once up front for the save when the game closes.
    private static byte[] NativePath(bool ensureDirectory)
    {
        lock (s_Lock)
        {
            var key = (Environment.GetEnvironmentVariable("FUNKE_USER_DATA_ROOT"), Application.Company, Application.Name, Application.PrefsProfile);
            if (s_NativePath != null && !ensureDirectory && key == s_NativePathKey) return s_NativePath;
            s_NativePath = System.Text.Encoding.UTF8.GetBytes(GetPath() + "\0");
            s_NativePathKey = key;
            return s_NativePath;
        }
    }

    private static string GetPath() => s_PathOverride ?? Path.Combine(Application.PersistentDataPath, FileName);

    private static void Set(string key, Entry entry)
    {
        ValidateKey(key);
        if (UseNative)
        {
            ulong number = entry.Kind == ValueKind.Int ? unchecked((ulong)entry.Int) : BitConverter.DoubleToUInt64Bits(entry.Float);
            byte[]? text = entry.Text == null ? null : System.Text.Encoding.UTF8.GetBytes(entry.Text);
            Access((Operation)((int)Operation.SetInt + (int)entry.Kind), key, ref number, text);
            return;
        }
        lock (s_Lock)
        {
            Load()[key] = entry;
            s_Dirty = true;
        }
    }

    private static bool TryGet(string key, ValueKind kind, out Entry entry)
    {
        ValidateKey(key);
        if (UseNative)
        {
            ulong bits = 0;
            int result = Access((Operation)kind, key, ref bits);
            byte[]? buffer = null;
            while (kind == ValueKind.String && result > (buffer?.Length ?? 0))
            {
                buffer = new byte[result];
                result = Access(Operation.GetString, key, ref bits, buffer);
            }
            entry = result < 0 ? default : new Entry(kind, unchecked((long)bits), BitConverter.UInt64BitsToDouble(bits),
                kind == ValueKind.String ? System.Text.Encoding.UTF8.GetString(buffer ?? Array.Empty<byte>(), 0, result) : null);
            return result >= 0;
        }
        lock (s_Lock)
        {
            return Load(readOnly: true).TryGetValue(key, out entry) && entry.Kind == kind;
        }
    }

    private static void ValidateKey(string key)
    {
        if (string.IsNullOrEmpty(key)) throw new ArgumentException("PlayerPrefs key must not be empty.", nameof(key));
    }

    private static Dictionary<string, Entry> Load(bool readOnly = false)
    {
        if (s_Values != null) return s_Values;

        var loaded = new Dictionary<string, Entry>(StringComparer.Ordinal);
        string path = GetPath();
        string json;
        try
        {
            json = File.ReadAllText(path);
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException)
        {
            return s_Values = loaded;
        }
        catch (Exception ex) when (readOnly && (ex is IOException or UnauthorizedAccessException))
        {
            // Readers can use their defaults. Mutations must retry the read before changing anything.
            Log.Error($"PlayerPrefs: could not read '{path}': {ex.Message}");
            return loaded;
        }

        try
        {
            if (JsonNode.Parse(json) is not JsonObject root) throw new JsonException("expected an object");
            if (root.TryGetPropertyValue("version", out var version) &&
                (version is not JsonValue v || !v.TryGetValue<int>(out int number) || number != FormatVersion))
                throw new InvalidDataException("Unsupported PlayerPrefs format version.");
            if (root["values"] is not JsonObject values)
                throw new JsonException("missing 'values' object");

            foreach (var (key, node) in values)
            {
                if (node is not JsonObject typed) continue;
                if (typed["int"] is JsonValue i && i.TryGetValue(out long l))
                    loaded[key] = new Entry(ValueKind.Int, l, 0, null);
                else if (typed["float"] is JsonValue f && f.TryGetValue(out double d))
                    loaded[key] = new Entry(ValueKind.Float, 0, d, null);
                else if (typed["string"] is JsonValue t && t.TryGetValue(out string? text) && text != null)
                    loaded[key] = new Entry(ValueKind.String, 0, 0, text);
            }
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException)
        {
            string backup = path + ".corrupt-" + Guid.NewGuid().ToString("N");
            File.Move(path, backup);
            loaded.Clear();
            Log.Error($"PlayerPrefs: '{path}' was unreadable ({ex.Message}); starting empty, original kept as '{backup}'.");
        }

        return s_Values = loaded;
    }
}

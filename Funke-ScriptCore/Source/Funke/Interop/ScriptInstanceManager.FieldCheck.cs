using System;
using System.Collections.Generic;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace Funke.Interop;

// Checks serialized field values without creating an instance, for `funke validate`. It runs the parsers the game
// uses, so a value that passes here is a value that loads.
internal static partial class ScriptInstanceManager
{
    [ThreadStatic] private static List<string>? s_ParseFailures;   // set while checking: collect instead of logging
    [ThreadStatic] private static object? s_EditInstance;
    [ThreadStatic] private static string? s_EditField;

    private static void ReportParseFailure(string reason, string logMessage)
    {
        if (s_ParseFailures != null)
        {
            s_ParseFailures.Add(reason);
            return;
        }
        Log.Warn(s_EditInstance == null ? logMessage : $"{DescribeEditTarget()}: {logMessage}");
    }

    private static unsafe string DescribeEditTarget()
    {
        string target = $"{s_EditInstance!.GetType().Name}.{s_EditField}";
        if (s_EditInstance is not DataAsset asset || NativeCallbacks.Bindings.Asset_GetPathBuffer == null) return target;
        string path = InternalCalls.Asset_GetPath(asset.UUID);
        return path.Length == 0 ? target : $"{target} in '{path}'";
    }

    internal readonly record struct FieldIssue(string Kind, string At, string Text);

    internal sealed class FieldCheck
    {
        public bool ClassFound { get; set; }
        public bool FieldFound { get; set; }
        // Kind: "error" (does not load as written), "warning" (loads, but not everything counts), "unsupported" (type the
        // engine never stores), or "asset" (Text is an asset reference only the caller can look up).
        public List<FieldIssue> Issues { get; } = new();
    }

    internal static FieldCheck CheckSerializedField(string className, string path, string value, bool dataAsset)
    {
        ScriptClassInfo? info = GetOrCacheClass(className);
        return info == null || info.IsDataAsset != dataAsset ? new FieldCheck() : CheckSerializedField(info.Type, path, value);
    }

    internal static FieldCheck CheckSerializedField(Type owner, string path, string value)
    {
        const BindingFlags k_Flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
        var check = new FieldCheck { ClassFound = true };
        Type type = owner;
        foreach (string segment in path.Split('.'))
        {
            MemberInfo? member = GetPathMember(type, segment, k_Flags);
            if (member == null || member is PropertyInfo { SetMethod: null }) return check;
            type = PathMemberType(member);
        }
        check.FieldFound = true;
        CheckValue(type, value, "", check.Issues);
        return check;
    }

    private static void CheckValue(Type t, string s, string at, List<FieldIssue> issues)
    {
        void Error(string text) => issues.Add(new FieldIssue("error", at, text));
        void Warn(string text) => issues.Add(new FieldIssue("warning", at, text));
        string shown = s.Length > 60 ? s[..57] + "..." : s;

        string tag = MapFieldType(t);
        if (tag == "unsupported")
        {
            issues.Add(new FieldIssue("unsupported", at, $"{t.Name} is not a type the engine stores"));
            return;
        }
        if (tag == "string") return;

        if (tag == "list")
        {
            Type element = GetListElementType(t)!;
            List<EditorMember>? leaves = MapListItemType(element) == "object" ? GetObjectListFields(element) : null;
            List<string> pieces = DecodeListString(s);
            for (int i = 0; i < pieces.Count; i++)
            {
                if (leaves == null)
                {
                    CheckValue(element, pieces[i], $"{at}[{i}]", issues);
                    continue;
                }
                List<string> values = DecodeListString(pieces[i]);
                for (int leaf = 0; leaf < values.Count && leaf < leaves.Count; leaf++)
                    CheckValue(leaves[leaf].ValueType, values[leaf], $"{at}[{i}].{leaves[leaf].Name}", issues);
                if (values.Count > leaves.Count)
                    issues.Add(new FieldIssue("warning", $"{at}[{i}]", $"has {values.Count} values but {element.Name} stores {leaves.Count}; the rest is ignored"));
            }
            return;
        }

        if (tag == "graph")
        {
            string[] keys = s.Split(';', StringSplitOptions.RemoveEmptyEntries);
            if (string.IsNullOrWhiteSpace(s)) return;
            for (int i = 0; i < keys.Length; i++)
            {
                string[] numbers = keys[i].Split(',');
                bool valid = numbers.Length >= 6;
                for (int n = 0; valid && n < 6; n++)
                    valid = float.TryParse(numbers[n], NumberStyles.Float, CultureInfo.InvariantCulture, out _);
                if (!valid) Error($"curve key {i} '{keys[i]}' is not six numbers; it is dropped");
            }
            if (keys.Length < 2) Error("a curve needs at least two keys; the default curve is used");
            return;
        }

        if (tag == "bool")
        {
            if (s is not ("true" or "false" or "True" or "False" or "1" or "0")) Error($"'{shown}' is not true or false; it loads as false");
            return;
        }

        if (tag == "entity" || tag.StartsWith("component:", StringComparison.Ordinal))
        {
            // The caller checks scene references against the file; only a prefab reference stands on its own.
            if (tag == "entity" && s.StartsWith("prefab:", StringComparison.Ordinal)) issues.Add(new FieldIssue("asset", at, s["prefab:".Length..]));
            return;
        }
        if (tag is "scene" or "texture" or "audio" or "material" or "shader" or "mesh" or "animationclip" or "animatorcontroller"
            || tag.StartsWith("dataasset:", StringComparison.Ordinal))
        {
            // Parsing would load the asset.
            if (!string.IsNullOrWhiteSpace(s) && s != "0") issues.Add(new FieldIssue("asset", at, s));
            return;
        }

        int components = tag switch
        {
            "vector2" or "vector2Int" => 2,
            "vector3" or "vector3Int" => 3,
            "vector4" or "vector4Int" or "color" => 4,
            _ => 0
        };
        if (components > 0)
        {
            int given = s.Split(',').Length;
            if (given < components)
            {
                Error($"'{shown}' has {given} of the {components} comma-separated numbers a {t.Name} needs");
                return;
            }
            if (given > components) Warn($"'{shown}' has {given} numbers but a {t.Name} stores {components}; the rest is ignored");
        }
        else if (tag is "float" or "double" && s.Contains(','))
        {
            // The parser takes the comma for a thousands separator: "1,25" loads as 125.
            Error($"'{shown}' contains a comma; write decimals with a point");
            return;
        }

        List<string>? outer = s_ParseFailures;
        var failures = new List<string>();
        s_ParseFailures = failures;
        object? parsed;
        try { parsed = ParseFieldValue(t, s); }
        finally { s_ParseFailures = outer; }
        if (failures.Count > 0)
        {
            Error(tag is "dictionary" or "nestedList" ? failures[0]
                : t.IsEnum ? $"'{shown}' is not a number; an enum stores its numeric value"
                : $"'{shown}' cannot be read as {t.Name}");
        }
        else if (t.IsEnum && tag == "enum" && parsed != null && !Enum.IsDefined(t, parsed))
        {
            Warn($"{shown} is not a value of {t.Name}");
        }
    }

    private static string ToJson(FieldCheck check)
    {
        using var stream = new System.IO.MemoryStream();
        using (var writer = new Utf8JsonWriter(stream))
        {
            writer.WriteStartObject();
            writer.WriteBoolean("class", check.ClassFound);
            writer.WriteBoolean("field", check.FieldFound);
            writer.WriteStartArray("issues");
            foreach (FieldIssue issue in check.Issues)
            {
                writer.WriteStartObject();
                writer.WriteString("kind", issue.Kind);
                writer.WriteString("at", issue.At);
                writer.WriteString("text", issue.Text);
                writer.WriteEndObject();
            }
            writer.WriteEndArray();
            writer.WriteEndObject();
        }
        return System.Text.Encoding.UTF8.GetString(stream.ToArray());
    }

    // Makes the game's types resolvable and nothing else. A full load registers components, which needs a live scene
    // manager and writes Bolt declarations into the project.
    [UnmanagedCallersOnly]
    internal static unsafe int OpenFieldChecks(byte* assemblyPath, byte* error, int capacity)
    {
        try
        {
            PrepareUserAssemblyPath(PtrToString(assemblyPath));
            if (s_PreparedAssembly == null) throw new NotSupportedException("this .NET runtime cannot preload script assemblies");
            s_UserAssemblyDirectory = System.IO.Path.GetDirectoryName(s_PreparedPath);
            s_UserLoadContext = s_PreparedContext;
            s_UserAssembly = s_PreparedAssembly;
            s_PreparedContext = null;
            s_PreparedAssembly = null;
            s_PreparedPath = null;
            s_ClassCache.Clear();
            return 1;
        }
        catch (Exception ex)
        {
            WriteUtf8(ex.Message, error, capacity);
            return 0;
        }
    }

    // The CLI resolves both entry points by name, so they are no part of the interop layout. The result stays valid
    // until the next field call.
    [UnmanagedCallersOnly]
    internal static unsafe byte* CheckFieldValue(byte* className, byte* path, byte* value, int dataAsset)
    {
        try
        {
            return NullTerminated(ToJson(CheckSerializedField(PtrToString(className), PtrToString(path), PtrToString(value), dataAsset != 0)));
        }
        catch (Exception ex)
        {
            Log.Error($"CheckFieldValue failed: {ex}");
            return null;
        }
    }
}

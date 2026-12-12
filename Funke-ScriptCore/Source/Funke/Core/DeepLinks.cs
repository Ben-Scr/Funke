using System;
using System.Collections.Generic;

namespace Funke;

/// <summary>
/// Links that open the app at a specific place, such as <c>kompass://checkin</c>. The Android build profile's
/// <c>deepLinks</c> option lists the schemes and hosts the app claims; tapping such a link starts the app, or brings it
/// to the front, and <see cref="TryTakeOpened"/> returns the link once.
/// <para>Poll <see cref="TryTakeOpened"/> once at start and then every frame or so: a link can arrive while the app
/// runs. Java also sends each link on the <see cref="AndroidBridge"/> channel <see cref="Channel"/>.
/// <see cref="Simulate"/> queues a link on any platform, for the editor and desktop tests.</para>
/// </summary>
public static class DeepLinks
{
    internal const string JavaClass = "dev.funke.player.FunkeDeepLinks";

    /// <summary>AndroidBridge channel that carries every link while the app runs.</summary>
    public const string Channel = "funke.deeplinks";

    private static readonly object s_Lock = new();
    private static readonly Queue<string> s_Simulated = new();

    /// <summary>True where the OS can open the app through a link (Android builds).</summary>
    public static bool IsSupported => AndroidBridge.IsAvailable;

    /// <summary>The link that opened or resumed the app since the last call; false when there is none.</summary>
    public static bool TryTakeOpened(out string url)
    {
        lock (s_Lock)
        {
            if (s_Simulated.Count > 0)
            {
                url = s_Simulated.Dequeue();
                return true;
            }
        }

        url = "";
        if (!IsSupported || !AndroidBridge.TryCall(JavaClass, "takeOpened", "", out string answer) || string.IsNullOrEmpty(answer))
            return false;
        url = answer;
        return true;
    }

    /// <summary>Queues <paramref name="url"/> as if the OS had opened the app with it; works on every platform.</summary>
    public static void Simulate(string url)
    {
        if (string.IsNullOrWhiteSpace(url)) throw new ArgumentException("A link is required.", nameof(url));
        lock (s_Lock) s_Simulated.Enqueue(url.Trim());
    }

    /// <summary>Splits a link into scheme, host, path, query and fragment; false when it has no scheme.</summary>
    public static bool TryParse(string url, out DeepLink link) => DeepLink.TryParse(url, out link);
}

/// <summary>
/// A parsed link: <c>kompass://checkin/evening?day=3#top</c> has the scheme <c>kompass</c>, host <c>checkin</c>,
/// path <c>/evening</c> (segments <c>evening</c>), the query <c>day=3</c> and the fragment <c>top</c>. Parts are
/// percent-decoded; a <c>+</c> in the query is a space.
/// </summary>
public sealed class DeepLink
{
    private static readonly Dictionary<string, string> s_NoQuery = new(StringComparer.Ordinal);

    /// <summary>The whole link as it arrived.</summary>
    public string Url { get; }
    /// <summary>Lowercase scheme without the colon, e.g. <c>kompass</c> or <c>https</c>.</summary>
    public string Scheme { get; }
    /// <summary>Host after <c>//</c>; empty for links like <c>kompass:checkin</c>.</summary>
    public string Host { get; }
    /// <summary>Path after the host, starting with <c>/</c>, or empty.</summary>
    public string Path { get; }
    /// <summary>Non-empty path segments.</summary>
    public IReadOnlyList<string> Segments { get; }
    /// <summary>Query parameters; the last value wins when a name repeats.</summary>
    public IReadOnlyDictionary<string, string> Query { get; }
    /// <summary>Text after <c>#</c>, or empty.</summary>
    public string Fragment { get; }

    private DeepLink(string url, string scheme, string host, string path, IReadOnlyList<string> segments,
        IReadOnlyDictionary<string, string> query, string fragment)
    {
        Url = url;
        Scheme = scheme;
        Host = host;
        Path = path;
        Segments = segments;
        Query = query;
        Fragment = fragment;
    }

    /// <summary>The query value of <paramref name="name"/>, or <paramref name="fallback"/>.</summary>
    public string GetQuery(string name, string fallback = "") => Query.TryGetValue(name, out string? value) ? value : fallback;

    public override string ToString() => Url;

    internal static bool TryParse(string url, out DeepLink link)
    {
        link = null!;
        if (string.IsNullOrWhiteSpace(url)) return false;
        string text = url.Trim();

        int colon = text.IndexOf(':');
        if (colon <= 0 || !IsSchemeStart(text[0])) return false;
        for (int i = 1; i < colon; i++)
            if (!IsSchemeChar(text[i])) return false;
        string scheme = text.Substring(0, colon).ToLowerInvariant();
        string rest = text.Substring(colon + 1);

        string fragment = "";
        int hash = rest.IndexOf('#');
        if (hash >= 0)
        {
            fragment = Decode(rest.Substring(hash + 1), false);
            rest = rest.Substring(0, hash);
        }

        string queryText = "";
        int question = rest.IndexOf('?');
        if (question >= 0)
        {
            queryText = rest.Substring(question + 1);
            rest = rest.Substring(0, question);
        }

        string host = "";
        if (rest.StartsWith("//", StringComparison.Ordinal))
        {
            rest = rest.Substring(2);
            int slash = rest.IndexOf('/');
            host = Decode(slash >= 0 ? rest.Substring(0, slash) : rest, false);
            rest = slash >= 0 ? rest.Substring(slash) : "";
        }

        var segments = new List<string>();
        foreach (string part in rest.Split('/'))
            if (part.Length > 0) segments.Add(Decode(part, false));
        string path = rest.Length == 0 ? "" : Decode(rest, false);
        if (host.Length == 0 && path.Length > 0 && path[0] != '/') path = "/" + path; // kompass:checkin

        Dictionary<string, string> query = s_NoQuery;
        if (queryText.Length > 0)
        {
            query = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (string pair in queryText.Split('&'))
            {
                if (pair.Length == 0) continue;
                int equals = pair.IndexOf('=');
                string name = Decode(equals >= 0 ? pair.Substring(0, equals) : pair, true);
                query[name] = equals >= 0 ? Decode(pair.Substring(equals + 1), true) : "";
            }
        }

        link = new DeepLink(text, scheme, host, path, segments, query, fragment);
        return true;
    }

    private static bool IsSchemeStart(char c) => (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    private static bool IsSchemeChar(char c) => IsSchemeStart(c) || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.';

    private static string Decode(string value, bool plusIsSpace)
    {
        if (plusIsSpace) value = value.Replace('+', ' ');
        try { return Uri.UnescapeDataString(value); }
        catch (UriFormatException) { return value; }
    }
}

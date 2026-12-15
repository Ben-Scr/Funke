using System;
using System.Collections.Generic;

namespace Funke;

/// <summary>
/// Shows a web page inside the app (privacy policy, help, a sign-up form) with a bar to close it. Android: a
/// full-screen system WebView; needs the INTERNET permission (build option <c>permissions</c>). Links to other apps
/// (mailto:, tel:, store pages) open those apps. Elsewhere the page opens in the browser through
/// <see cref="Application.OpenUrl"/>.
/// </summary>
public static class WebView
{
    internal const string JavaClass = "dev.funke.player.FunkeWebActivity";

    /// <summary>True where pages open inside the app (Android builds); elsewhere <see cref="Open"/> uses the browser.</summary>
    public static bool IsSupported => PlatformRequests.IsAvailable;

    /// <summary>
    /// Opens <paramref name="url"/> (http or https). <paramref name="title"/> fills the bar (the page's own title when
    /// null). <paramref name="onClosed"/> runs on the main thread when the user closes the page; in the browser
    /// fallback it never runs. Returns false when nothing opened.
    /// </summary>
    public static bool Open(string url, string? title = null, Action? onClosed = null)
    {
        if (string.IsNullOrWhiteSpace(url)) throw new ArgumentException("A URL is required.", nameof(url));
        url = url.Trim();
        if (!Uri.TryCreate(url, UriKind.Absolute, out Uri? uri) || (uri.Scheme != Uri.UriSchemeHttps && uri.Scheme != Uri.UriSchemeHttp))
            throw new ArgumentException($"WebView opens http and https pages only: '{url}'.", nameof(url));
        if (!IsSupported) return Application.OpenUrl(url);
        var args = new Dictionary<string, object?> { ["url"] = url, ["title"] = title ?? "" };
        return PlatformRequests.Start("WebView", JavaClass, "open", args, _ => onClosed?.Invoke());
    }
}

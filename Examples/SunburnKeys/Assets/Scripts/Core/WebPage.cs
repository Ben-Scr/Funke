using System;
using System.Runtime.InteropServices.JavaScript;

/// <summary>Texts that the game and the web page around it leave for each other, as globals called sunburn... Outside a browser there is no page and everything is empty.</summary>
public static class WebPage
{
    /// <summary>The page has been told that it runs on a phone or tablet.</summary>
    public static bool Touch => Get("sunburnTouch") != "";
    public static string Get(string name) => OperatingSystem.IsBrowser() ? JSHost.GlobalThis.GetPropertyAsString(name) ?? "" : "";
    public static void Set(string name, string value) { if (OperatingSystem.IsBrowser()) JSHost.GlobalThis.SetProperty(name, value); }
}

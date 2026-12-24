using System;
using Funke;

namespace MonoBenchExtras;

[AttributeUsage(AttributeTargets.Class)]
public sealed class ProbeAttribute(string text) : Attribute
{
    public string Text { get; } = text;
}

// Attached in the scene by name; no C# code refers to it, as with scripts of a real package.
[Probe("kept")]
public class PackageProbe : EntityScript
{
    public int Amount = 1;   // the scene sets 7
    private static string s_State = "not started";

    public override void OnStart() => s_State = "started amount=" + Amount.ToString(System.Globalization.CultureInfo.InvariantCulture);

    private static string State() => s_State;
}

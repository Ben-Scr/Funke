using System;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

public class MathfAngleConversionTests
{
    [Fact]
    public void ToRadiansAndToDegreesMatchTheConstants()
    {
        Assert.Equal(Mathf.PI, Mathf.ToRadians(180f), 5);
        Assert.Equal(90f, Mathf.ToDegrees(Mathf.HalfPI), 4);
        Assert.Equal(37.5f, Mathf.ToDegrees(Mathf.ToRadians(37.5f)), 4);
    }
}

[Collection(NativeCallbacksCollection.Name)]
public sealed class PlayerPrefsIntegerTests : IDisposable
{
    private readonly string m_Dir = Path.Combine(Path.GetTempPath(), "funke-prefs-" + Guid.NewGuid().ToString("N"));

    public PlayerPrefsIntegerTests()
    {
        Directory.CreateDirectory(m_Dir);
        PlayerPrefs.ResetForTests(Path.Combine(m_Dir, "prefs.json"));
    }

    public void Dispose()
    {
        PlayerPrefs.ResetForTests(null);
        try { Directory.Delete(m_Dir, true); } catch (IOException) { }
    }

    [Fact]
    public void SetIntAndSetLongShareOneSlotAndRoundTrip()
    {
        PlayerPrefs.SetInt("best", 42);
        Assert.Equal(42, PlayerPrefs.GetInt("best"));
        Assert.Equal(42L, PlayerPrefs.GetLong("best"));

        PlayerPrefs.SetLong("big", 9_007_199_254_740_993L);
        Assert.Equal(9_007_199_254_740_993L, PlayerPrefs.GetLong("big"));
        Assert.Equal(int.MaxValue, PlayerPrefs.GetInt("big"));

#pragma warning disable CS0618 // the old long overload stays for existing scripts
        PlayerPrefs.SetInt("legacy", 7L);
#pragma warning restore CS0618
        Assert.Equal(7, PlayerPrefs.GetInt("legacy"));

        PlayerPrefs.Save();
        PlayerPrefs.ResetForTests(Path.Combine(m_Dir, "prefs.json"));
        Assert.Equal(9_007_199_254_740_993L, PlayerPrefs.GetLong("big"));
        Assert.Equal(42, PlayerPrefs.GetInt("best"));
    }
}

[Collection(LogStateCollection.Name)]
public unsafe class LogInvariantCultureTests
{
    private static string s_Message = "";

    [UnmanagedCallersOnly]
    private static void Capture(byte* message, byte* file, int line) => s_Message = Marshal.PtrToStringUTF8((IntPtr)message) ?? "";

    private sealed class Script : EntityScript
    {
        public void Emit(float t) => Print($"t={t}");
    }

    [Fact]
    public void InterpolatedLogMessagesUseInvariantNumbersButOtherTextKeepsTheCulture()
    {
        CultureInfo previousCulture = CultureInfo.CurrentCulture;
        var previousInfo = NativeCallbacks.Bindings.Log_Info;
        var previousWarn = NativeCallbacks.Bindings.Log_Warn;
        NativeCallbacks.Bindings.Log_Info = &Capture;
        NativeCallbacks.Bindings.Log_Warn = &Capture;
        try
        {
            CultureInfo.CurrentCulture = new CultureInfo("de-DE");
            float t = 0.2f;

            Log.Info($"t={t} score={1234.5:N1}");
            Assert.Equal("t=0.2 score=1,234.5", s_Message);
            Log.Warn($"speed={t,6:F2}|");
            Assert.Equal("speed=  0.20|", s_Message);
            new Script().Emit(t);
            Assert.Equal("t=0.2", s_Message);

            // Player-facing formatting outside Log is untouched.
            Assert.Equal("0,2", t.ToString());
            Assert.Equal("t=0,2", $"t={t}");
            Log.Info("t=" + t);
            Assert.Equal("t=0,2", s_Message);
        }
        finally
        {
            CultureInfo.CurrentCulture = previousCulture;
            NativeCallbacks.Bindings.Log_Info = previousInfo;
            NativeCallbacks.Bindings.Log_Warn = previousWarn;
        }
    }
}

public class GraphDefaultTests
{
    [Fact]
    public void InteriorKeyIsExactEvenWithAVerticalTangent()
    {
        var graph = new Graph
        {
            Keys =
            [
                new(new(0, 0), default, new(0.5f, 0)),
                new(new(0.5f, 0), new(0, 1), default),
                new(new(1, 0), default, default),
            ],
        };
        Assert.Equal(0f, graph.Evaluate(0.5f));
        Assert.True(graph.Evaluate(MathF.BitDecrement(0.5f)) > 0f);
        Assert.Equal(0f, graph.Evaluate(MathF.BitIncrement(0.5f)));
        graph.Keys[1] = new(new(0.5f, -2.5f), new(0, 1), default);
        Assert.Equal(-2.5f, graph.Evaluate(0.5f));
    }

    [Fact]
    public void NewGraphIsALinearRampFromZeroToOne()
    {
        var g = new Graph();
        foreach (float t in new[] { 0f, 0.25f, 0.5f, 0.8f, 1f })
            Assert.Equal(t, g.Evaluate(t), 3);
        Assert.Equal("0,0,-0.2,-0.2,0.2,0.2;1,1,-0.2,-0.2,0.2,0.2", g.Serialize());
    }

    [Fact]
    public void StoredOldFlatDefaultStillLoadsFlat()
    {
        Graph g = Graph.Deserialize("0,1,-0.2,0,0.2,0;1,1,-0.2,0,0.2,0");
        Assert.Equal(1f, g.Evaluate(0f), 4);
        Assert.Equal(1f, g.Evaluate(0.5f), 4);
        Assert.Equal(g.Serialize(), Graph.Constant(1f).Serialize());
        Assert.Equal(0.5f, Graph.Constant(0.5f).Evaluate(0.3f), 4);
    }
}

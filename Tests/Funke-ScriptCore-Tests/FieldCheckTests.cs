using System.Collections.Generic;
using System.Linq;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

/// <summary>The value checks behind <c>funke validate</c>.</summary>
[Collection(NativeCallbacksCollection.Name)]
public class FieldCheckTests
{
    public enum Element { Fire, Ice }
    [System.Flags] public enum Layers { None = 0, A = 1, B = 2 }
    public struct Size { public float Width; }
    public class Wave { public string Name = ""; public int Count; public float Delay; }

    public class Data : DataAsset
    {
        public float Step;
        public int Count;
        public bool On;
        public string Title = "";
        public Element Kind;
        public Layers Mask;
        public Vector3 Offset;
        public Color Tint;
        public Graph Curve = new();
        public List<float> Numbers = new();
        public List<Vector3> Points = new();
        public List<Wave> Waves = new();
        public Dictionary<string, int> Prices = new();
        public Texture? Icon;
        public Entity? Prefab;
        public Size Box;
        public System.Uri? Link;
        public int ReadOnly => 3;
    }

    private static List<ScriptInstanceManager.FieldIssue> Check(string field, string value)
    {
        var check = ScriptInstanceManager.CheckSerializedField(typeof(Data), field, value);
        Assert.True(check.FieldFound, field);
        return check.Issues;
    }

    [Theory]
    [InlineData("0,0,0,0,0,1e99;1,1,0,0,0,0", 0)]
    [InlineData("1,1,0,0,0,0;0,0,0,0,0,0", 1)]
    [InlineData("0,0,0,0,0,0;0,1,0,0,0,0", 1)]
    [InlineData("0,0,0,0,0,0;1,NaN,0,0,0,0", 1)]
    public void InvalidGraphFallsBackAsAWhole(string text, int key)
    {
        Assert.Contains(Check("Curve", text), issue => issue.Kind == "error" && issue.Text.Contains($"key {key}"));
        Assert.Equal(new Graph().Evaluate(0.5f), Graph.Deserialize(text).Evaluate(0.5f));
        const string good = "0,3,0,0,0,0;1,3,0,0,0,0";
        Assert.Empty(Check("Curve", good));
        Assert.Equal(3f, Graph.Deserialize(good).Evaluate(0.5f));
    }

    [Theory]
    [InlineData("Step", "np.float64(1.999558)")]
    [InlineData("Step", "1,25")]
    [InlineData("Step", "abc")]
    [InlineData("Step", "")]
    [InlineData("Count", "1.5")]
    [InlineData("Count", "99999999999")]
    [InlineData("On", "yes")]
    [InlineData("Kind", "Ice")]
    [InlineData("Offset", "1,2")]
    [InlineData("Offset", "1,x,3")]
    [InlineData("Tint", "#FF0000")]
    [InlineData("Curve", "0,0,0,0,1,1")]
    [InlineData("Curve", "0,0,0,0,1,1;1,1,0,0,1")]
    [InlineData("Prices", "sword=3")]
    [InlineData("Box.Width", "wide")]
    public void UnreadableValuesAreErrors(string field, string value) =>
        Assert.Contains(Check(field, value), issue => issue.Kind == "error");

    [Theory]
    [InlineData("Step", "1.25")]
    [InlineData("Step", "-1E-05")]
    [InlineData("Count", "-4")]
    [InlineData("On", "true")]
    [InlineData("Title", "np.float64(1,5)")]
    [InlineData("Kind", "1")]
    [InlineData("Mask", "3")]
    [InlineData("Offset", "1, 2.5,3")]
    [InlineData("Tint", "1,0.5,0,1")]
    [InlineData("Curve", "")]
    [InlineData("Numbers", "")]
    [InlineData("Numbers", "\n1\n2.5")]
    [InlineData("Points", "\n1,2,3\n4,5,6")]
    [InlineData("Waves", "\n\\nSlime\\n5\\n0.5")]
    [InlineData("Icon", "")]
    [InlineData("Icon", "0")]
    [InlineData("Box.Width", "2.5")]
    public void ReadableValuesPass(string field, string value) => Assert.Empty(Check(field, value));

    [Fact]
    public void ListErrorsNameTheElement()
    {
        Assert.Equal("[1]", Assert.Single(Check("Numbers", "\n1\nnp.float64(2.0)\n3")).At);
        Assert.Equal("[1]", Assert.Single(Check("Points", "\n1,2,3\n4,5")).At);
        Assert.Equal("[0].Count", Assert.Single(Check("Waves", "\n\\nSlime\\nmany\\n0.5")).At);
    }

    [Fact]
    public void ValuesThatOnlyPartlyCountAreWarnings()
    {
        Assert.Equal("warning", Assert.Single(Check("Offset", "1,2,3,4")).Kind);
        Assert.Equal("warning", Assert.Single(Check("Kind", "7")).Kind);
        Assert.Equal("warning", Assert.Single(Check("Waves", "\n\\nSlime\\n5\\n0.5\\n9")).Kind);
    }

    [Fact]
    public void ReferencesAreLeftToTheCaller()
    {
        var icon = Assert.Single(Check("Icon", "1234"));
        Assert.Equal(("asset", "1234"), (icon.Kind, icon.Text));
        var prefab = Assert.Single(Check("Prefab", "prefab:77"));
        Assert.Equal(("asset", "77"), (prefab.Kind, prefab.Text));
        Assert.Equal("unsupported", Assert.Single(Check("Link", "x")).Kind);
    }

    [Fact]
    public void UnknownAndReadOnlyMembersAreNotFound()
    {
        foreach (string field in new[] { "Stepp", "ReadOnly", "Box.Depth" })
            Assert.False(ScriptInstanceManager.CheckSerializedField(typeof(Data), field, "1").FieldFound, field);
    }

    [Fact]
    public void WhatTheEngineWritesPasses()
    {
        var format = typeof(ScriptInstanceManager).GetMethod("FormatFieldValue",
            System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Static)!;
        var data = new Data
        {
            Step = 0.1f, Offset = new Vector3(1e-7f, -2, 3e9f), Tint = new Color(0.1f, 0.2f, 0.3f, 1),
            Numbers = { 1, float.MaxValue }, Waves = { new Wave { Name = "a\nb\\c,d", Count = 2, Delay = 0.25f } },
            Prices = { ["sword"] = 3 }
        };
        foreach (var field in typeof(Data).GetFields().Where(f => f.DeclaringType == typeof(Data) && f.Name is not ("Box" or "Link")))
        {
            string text = (string)format.Invoke(null, new[] { field.FieldType, field.GetValue(data) })!;
            Assert.True(Check(field.Name, text).Count == 0, $"{field.Name}: '{text}'");
        }
    }
}

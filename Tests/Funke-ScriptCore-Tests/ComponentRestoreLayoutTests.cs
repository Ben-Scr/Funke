using System.Runtime.InteropServices;
using Funke.Components;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

// EDT-036: editor transactions restore a C# IComponent's bytes only while StructFieldLayout.Describe is unchanged.
public class ComponentRestoreLayoutTests
{
    [StructLayout(LayoutKind.Sequential)]
    private struct Probe : IComponent { public float Speed; public int Count; private byte m_Hidden; }

    [StructLayout(LayoutKind.Sequential)]
    private struct SameProbe : IComponent { public float Speed; public int Count; private byte m_Hidden; }

    [StructLayout(LayoutKind.Sequential)]
    private struct ReorderedProbe : IComponent { public int Count; public float Speed; private byte m_Hidden; }

    [StructLayout(LayoutKind.Sequential)]
    private struct RetypedProbe : IComponent { public int Speed; public int Count; private byte m_Hidden; }

    [StructLayout(LayoutKind.Sequential)]
    private struct HiddenChangedProbe : IComponent { public float Speed; public int Count; private sbyte m_Hidden; }

    [StructLayout(LayoutKind.Sequential)]
    private struct Inner { public float X; public float Y; }

    [StructLayout(LayoutKind.Sequential)]
    private struct NestedProbe : IComponent { public Inner Velocity; public bool Active; }

    [StructLayout(LayoutKind.Sequential)]
    private struct HandleProbe : IComponent { public float Speed; public nint Handle; }

    private static string Describe<T>() => StructFieldLayout.Describe(typeof(T)) ?? "<null>";

    [Fact]
    public void Description_lists_every_field_with_type_offset_and_size()
    {
        string text = Describe<Probe>();
        Assert.StartsWith("size=12;", text);
        Assert.Contains("Speed:System.Single@0+4;", text);
        Assert.Contains("Count:System.Int32@4+4;", text);
        Assert.Contains("m_Hidden:System.Byte@8+1;", text);
    }

    [Fact]
    public void Identical_layouts_match_and_any_reorder_or_type_change_does_not()
    {
        Assert.Equal(Describe<Probe>(), Describe<SameProbe>());
        Assert.NotEqual(Describe<Probe>(), Describe<ReorderedProbe>());
        Assert.NotEqual(Describe<Probe>(), Describe<RetypedProbe>());
        // A hidden field is part of the bytes as well, even though the Inspector never shows it.
        Assert.NotEqual(Describe<Probe>(), Describe<HiddenChangedProbe>());
    }

    [Fact]
    public void Nested_structs_are_described_by_dotted_paths()
    {
        string text = Describe<NestedProbe>();
        Assert.Contains("Velocity.X:System.Single@0+4;", text);
        Assert.Contains("Velocity.Y:System.Single@4+4;", text);
        Assert.Contains("Active:System.Boolean@8+1;", text);
    }

    [Fact]
    public void Pointer_sized_handles_are_reported_as_unrestorable()
        => Assert.Equal("unrestorable:Handle", Describe<HandleProbe>());
}

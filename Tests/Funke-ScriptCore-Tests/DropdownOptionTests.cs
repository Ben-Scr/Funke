using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using Funke;
using Funke.Interop;
using Funke.UI;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe sealed class DropdownOptionTests : IDisposable
{
    private enum Quality { Low, High }

    private static readonly List<string> s_Options = new();
    private readonly NativeBindingsStruct m_Previous = NativeCallbacks.Bindings;
    private readonly Dropdown m_Dropdown;
    private int m_Raised;

    public DropdownOptionTests()
    {
        s_Options.Clear();
        s_Options.AddRange(["Low", "Medium"]);
        Entity.ClearManagedComponentStore();
        NativeBindingsStruct bindings = m_Previous;
        bindings.Component_GetTypeId = &GetTypeId;
        bindings.Entity_HasComponent = &HasComponent;
        bindings.Entity_HasComponentByTypeId = &HasComponentByTypeId;
        bindings.Dropdown_GetSelectedIndex = &GetSelectedIndex;
        bindings.Dropdown_GetOptionCount = &GetOptionCount;
        bindings.Dropdown_GetOptionBuffer = &GetOption;
        bindings.Dropdown_SetOption = &SetOption;
        bindings.Dropdown_AddOption = &AddOption;
        bindings.Dropdown_ClearOptions = &ClearOptions;
        NativeCallbacks.Bindings = bindings;
        m_Dropdown = new Entity(9_200_000).GetComponent<Dropdown>()!;
        m_Dropdown.SelectedIndexChange += _ => m_Raised++;
    }

    public void Dispose()
    {
        Entity.ClearManagedComponentStore();
        NativeCallbacks.Bindings = m_Previous;
    }

    [Fact]
    public void SetOptionRaisesOnlyWhenAskedAndTheSelectedTextChanges()
    {
        m_Dropdown.SetOption(1, "Middle");
        m_Dropdown.SetOption(0, "Lowest", ignoreEvent: false);
        m_Dropdown.SetOption(1, "Middle", ignoreEvent: false);
        Assert.Equal(0, m_Raised);
        m_Dropdown.SetOption(1, "Normal", ignoreEvent: false);
        Assert.Equal(1, m_Raised);
    }

    [Fact]
    public void SetOptionsFromEnumHonoursIgnoreEvent()
    {
        m_Dropdown.SetOptions<Quality>();
        Assert.Equal(0, m_Raised);
        s_Options[1] = "Medium";
        m_Dropdown.SetOptions<Quality>(ignoreEvent: false);
        Assert.Equal(["Low", "High"], s_Options);
        Assert.Equal(1, m_Raised);
    }

    [UnmanagedCallersOnly] private static uint GetTypeId(byte* name) => 1;
    [UnmanagedCallersOnly] private static int HasComponent(ulong id, byte* name) => 1;
    [UnmanagedCallersOnly] private static int HasComponentByTypeId(ulong id, uint typeId) => 1;
    [UnmanagedCallersOnly] private static int GetSelectedIndex(ulong id) => 1;
    [UnmanagedCallersOnly] private static int GetOptionCount(ulong id) => s_Options.Count;
    [UnmanagedCallersOnly] private static void ClearOptions(ulong id) => s_Options.Clear();
    [UnmanagedCallersOnly] private static void AddOption(ulong id, byte* text) => s_Options.Add(Marshal.PtrToStringUTF8((IntPtr)text)!);
    [UnmanagedCallersOnly] private static void SetOption(ulong id, int index, byte* text) => s_Options[index] = Marshal.PtrToStringUTF8((IntPtr)text)!;

    [UnmanagedCallersOnly]
    private static int GetOption(ulong id, int index, byte* buffer, int capacity)
    {
        byte[] text = Encoding.UTF8.GetBytes(s_Options[index]);
        if (buffer != null) text.AsSpan(0, Math.Min(text.Length, capacity)).CopyTo(new Span<byte>(buffer, capacity));
        return text.Length;
    }
}

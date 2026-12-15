using System;
using System.Runtime.InteropServices;
using System.Text;
using Funke;
using Funke.Editor;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public sealed unsafe class EditorGUIControlsTests : IDisposable
{
    private readonly NativeBindingsStruct m_Previous = NativeCallbacks.Bindings;
    private static string? s_Label;
    private static string? s_Options;
    private static int s_Selected;
    private static int s_LayoutOp;
    private static float s_LayoutValue;
    private static int s_Query;

    public EditorGUIControlsTests() => NativeCallbacks.Bindings = default;
    public void Dispose() => NativeCallbacks.Bindings = m_Previous;

    [Fact]
    public void MissingBackendLeavesSelectionUnchanged()
    {
        Assert.Equal(2, EditorGUI.Popup("Map", 2, new[] { "A", "B", "C" }));
        Assert.False(EditorGUI.Selectable("Map", true));
        EditorGUI.BeginDisabled();
        EditorGUI.EndDisabled();
    }

    [Fact]
    public void PopupMarshalsUnicodeAndEmptyLabelsWithoutLosingEntries()
    {
        NativeCallbacks.Bindings.EditorGUI_Popup = &Popup;
        int selected = EditorGUI.Popup("Steuerung", -1, new[] { "Springen", "", "移動" });
        Assert.Equal(2, selected);
        Assert.Equal("Steuerung", s_Label);
        Assert.Equal(-1, s_Selected);
        Assert.Equal("Springen\0\0移動\0", s_Options);
    }

    [Fact]
    public void PopupRejectsEmbeddedNullCharacters()
    {
        NativeCallbacks.Bindings.EditorGUI_Popup = &Popup;
        Assert.Throws<ArgumentException>(() => EditorGUI.Popup("Map", 0, new[] { "A\0B" }));
        Assert.Equal(3, EditorGUI.Popup("Map", 3, Array.Empty<string>()));
    }

    [Fact]
    public void SelectableReturnsClickAndPassesCurrentSelection()
    {
        NativeCallbacks.Bindings.EditorGUI_Selectable = &Selectable;
        Assert.True(EditorGUI.Selectable("Gameplay", true));
        Assert.Equal("Gameplay", s_Label);
        Assert.Equal(1, s_Selected);
    }

    [Fact]
    public void DisabledScopesPreserveFalseAndEndOperations()
    {
        NativeCallbacks.Bindings.EditorGUI_Layout = &Layout;
        EditorGUI.BeginDisabled();
        Assert.Equal(8, s_LayoutOp);
        Assert.Equal(1f, s_LayoutValue);
        EditorGUI.BeginDisabled(false);
        Assert.Equal(8, s_LayoutOp);
        Assert.Equal(0f, s_LayoutValue);
        EditorGUI.EndDisabled();
        Assert.Equal(9, s_LayoutOp);
    }

    [Fact]
    public void WindowInputEncodesNativeQueryKinds()
    {
        NativeCallbacks.Bindings.EditorGUI_Query = &Query;
        Assert.True(EditorGUI.GetKey(KeyCode.W));
        Assert.Equal(0x10000 | (int)KeyCode.W, s_Query);
        Assert.True(EditorGUI.GetMouseButton(MouseButton.Right));
        Assert.Equal(0x20000 | (int)MouseButton.Right, s_Query);
        Assert.True(EditorGUI.IsGamepadConnected(2));
        Assert.Equal(0x30000 | 2, s_Query);
        Assert.True(EditorGUI.GetGamepadButton(GamepadButton.Start, 3));
        Assert.Equal(0x40000 | 3 << 8 | (int)GamepadButton.Start, s_Query);
        Assert.Equal(1f, EditorGUI.GetGamepadAxis(GamepadAxis.LeftY, 1));
        Assert.Equal(0x50000 | 1 << 8 | (int)GamepadAxis.LeftY, s_Query);
        Assert.True(EditorGUI.IsWindowFocused);
        Assert.Equal(3, s_Query);

        s_Query = -1;
        Assert.False(EditorGUI.IsGamepadConnected(4));
        Assert.False(EditorGUI.GetGamepadButton(GamepadButton.A, -1));
        Assert.Equal(0f, EditorGUI.GetGamepadAxis(GamepadAxis.LeftX, 9));
        Assert.Equal(-1, s_Query);
    }

    [Fact]
    public void WindowInputReadsNothingWithoutBackend()
    {
        Assert.False(EditorGUI.GetKey(KeyCode.Space));
        Assert.False(EditorGUI.IsWindowFocused);
        Assert.Equal(0f, EditorGUI.MouseWheel);
    }

    [UnmanagedCallersOnly]
    private static float Query(int what)
    {
        s_Query = what;
        return 1f;
    }

    [UnmanagedCallersOnly]
    private static int Popup(byte* label, int selected, byte* options, int optionsBytes)
    {
        s_Label = Marshal.PtrToStringUTF8((IntPtr)label);
        s_Selected = selected;
        s_Options = Encoding.UTF8.GetString(new ReadOnlySpan<byte>(options, optionsBytes));
        return 2;
    }

    [UnmanagedCallersOnly]
    private static int Selectable(byte* label, int selected)
    {
        s_Label = Marshal.PtrToStringUTF8((IntPtr)label);
        s_Selected = selected;
        return 1;
    }

    [UnmanagedCallersOnly]
    private static void Layout(int op, float value)
    {
        s_LayoutOp = op;
        s_LayoutValue = value;
    }
}

using System;
using System.Runtime.InteropServices;
using System.Text;

namespace Funke.UI.Widgets;

// A scene can mount any number of screen canvases. Each is a layer: SortOrder decides which paints on top and sees
// input first, and pointer input falls through to the layers below wherever a layer has no widget.
public sealed unsafe partial class WidgetCanvas
{
    [StructLayout(LayoutKind.Sequential)]
    private struct LayerData
    {
        public int Order;
        public byte Visible, Interactive, Modal, Reserved;
    }

    private static class LayerNative
    {
        private const string Lib = "Pkg.Funke.UI.Native";

        [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetLayer")]
        internal static extern int Get(ulong id, out LayerData layer, int size);

        [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetLayer")]
        internal static extern int Set(ulong id, LayerData* layer, int size);

        [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_CreateError")]
        internal static extern int CreateError(byte* dst, int capacity);
    }

    private static string CreateError()
    {
        try
        {
            int length = LayerNative.CreateError(null, 0);
            if (length <= 0) return "";
            var bytes = new byte[length];
            fixed (byte* data = bytes) LayerNative.CreateError(data, length);
            return Encoding.UTF8.GetString(bytes);
        }
        catch (EntryPointNotFoundException) { return ""; }
    }

    private LayerData ReadLayer()
    {
        if (Check(LayerNative.Get(Handle, out var layer, sizeof(LayerData))) == 0)
            throw new InvalidOperationException("Layers apply to canvases mounted in a scene, not to previews.");
        return layer;
    }

    private void WriteLayer(LayerData layer)
    {
        if (Check(LayerNative.Set(Handle, &layer, sizeof(LayerData))) == 0)
            throw new InvalidOperationException("Layers apply to canvases mounted in a scene, not to previews.");
    }

    /// <summary>Screen canvases with a higher order paint above the others and see input first. Equal orders stack
    /// in mount order, the newest on top. Default 0.</summary>
    public int SortOrder
    {
        get => ReadLayer().Order;
        set
        {
            var layer = ReadLayer();
            if (layer.Order == value) return;
            layer.Order = value;
            WriteLayer(layer);
        }
    }

    /// <summary>A hidden canvas neither paints nor takes input, and gives up its keyboard focus. Default true.</summary>
    public bool Visible
    {
        get => ReadLayer().Visible != 0;
        set
        {
            var layer = ReadLayer();
            layer.Visible = (byte)(value ? 1 : 0);
            WriteLayer(layer);
        }
    }

    /// <summary>False keeps the canvas painted but lets all input through to the layers below, like a HUD that only
    /// shows information. Default true.</summary>
    public bool Interactable
    {
        get => ReadLayer().Interactive != 0;
        set
        {
            var layer = ReadLayer();
            layer.Interactive = (byte)(value ? 1 : 0);
            WriteLayer(layer);
        }
    }

    /// <summary>While visible and interactable, a modal canvas takes all pointer, touch and keyboard input, even
    /// where it has no widget, and screen readers skip the layers below it. Layers below keep their focus and get it
    /// back when the modal canvas is hidden or disposed. Default false.</summary>
    public bool Modal
    {
        get => ReadLayer().Modal != 0;
        set
        {
            var layer = ReadLayer();
            layer.Modal = (byte)(value ? 1 : 0);
            WriteLayer(layer);
        }
    }
}

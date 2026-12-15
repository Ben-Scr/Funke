using System.Runtime.InteropServices;

namespace Funke.UI.Widgets;

internal static unsafe class Native
{
    private const string Lib = "Pkg.Funke.UI.Native";

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SceneMounts")]
    internal static extern int SceneMounts(int restore);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ListRange")]
    internal static extern int ListRange(float viewport, float offset, uint count, float height, uint overscan, out ListRange range);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_CreateV2")]
    internal static extern ulong Create(int mode, ulong entity, float width, float height, int widgetSize, int eventSize, int themeSize, int animationSize);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ReadText")]
    internal static extern int ReadText(ulong handle, ulong id, byte* dst, int capacity);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_FocusedField")]
    internal static extern int FocusedField(ulong handle, out ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_IsMultiline")]
    internal static extern int IsMultiline(ulong handle);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_HitTest")]
    internal static extern int HitTest(ulong handle, float x, float y, out ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetGeometry")]
    internal static extern int GetGeometry(ulong handle, ulong id, out WidgetRect geometry);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetGeometry")]
    internal static extern int SetGeometry(ulong handle, ulong id, WidgetRect* geometry);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Edit")]
    internal static extern int Edit(ulong handle, EditAction action, byte* text, int bytes, int extend);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Touch")]
    internal static extern int Touch(ulong handle, long finger, Contact phase, float x, float y);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Animate")]
    internal static extern int Animate(ulong handle, ulong id, WidgetAnimation* track);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_StopAnimation")]
    internal static extern int StopAnimation(ulong handle, ulong id, int finish);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Pose")]
    internal static extern int Pose(ulong handle, ulong id, out WidgetPose pose);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Destroy")]
    internal static extern void Destroy(ulong handle);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Submit")]
    internal static extern int Submit(ulong handle, Widget* widgets, int count, byte* text, int bytes);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Change")]
    internal static extern int Change(ulong handle, ValueChange* changes, int count);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Text")]
    internal static extern int Text(ulong handle, ulong id, byte* label, int bytes);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Theme")]
    internal static extern int Theme(ulong handle, Theme* theme);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Poll")]
    internal static extern int Poll(ulong handle, WidgetEvent* output, int count);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Bounds")]
    internal static extern int Bounds(ulong handle, ulong id, out WidgetRect rect);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Value")]
    internal static extern int Value(ulong handle, ulong id, out float value);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Stats")]
    internal static extern int Stats(ulong handle, out UiStats stats);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Paint")]
    internal static extern int Paint(ulong handle, WidgetDraw* records, int capacity, byte* utf8, int bytes, out int required, int stride);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_EditorSelection")]
    internal static extern int EditorSelection(out EditorSelection selection, int size);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SceneAction")]
    internal static extern int SceneAction(SceneAction action);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Snapshot")]
    internal static extern int Snapshot(ulong handle, ulong owner, ref CanvasSettings settings, int size,
        Widget* widgets, int capacity, byte* labels, int bytes, out int count, out int length, int stride);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Commit")]
    internal static extern int Commit(ref CanvasSettings settings, int size, Widget* widgets, int count,
        byte* labels, int bytes, int stride, [MarshalAs(UnmanagedType.LPUTF8Str)] string label, int remove);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetMeasure")]
    internal static extern int SetMeasure(ulong id, delegate* unmanaged[Cdecl]<ulong, byte*, int, float, int, float> measure,
        delegate* unmanaged[Cdecl]<ulong, byte*, int, int, int, int> step, ulong revision);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_PreviewV3")]
    internal static extern int Preview(ulong handle, float width, float height, float dt, float x, float y, float wheel, PreviewInput flags, WidgetInsets* safe, int stages);
}

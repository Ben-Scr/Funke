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

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Focused")]
    internal static extern int Focused(ulong handle, out ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetFocus")]
    internal static extern int SetFocus(ulong handle, ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetSelection")]
    internal static extern int GetSelection(ulong handle, out TextSelection range, int size);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetSelection")]
    internal static extern int SetSelection(ulong handle, int anchor, int caret);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Format")]
    internal static extern int Format(ulong handle, ulong field, FormatAction action, uint value);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetFormat")]
    internal static extern int GetFormat(ulong handle, ulong field, out TextFormat format, int size);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_FormatLink")]
    internal static extern int FormatLink(ulong handle, ulong field, byte* url, int bytes);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_InsertImage")]
    internal static extern int InsertImage(ulong handle, ulong field, ulong texture, float width, float height);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_InsertImageAlt")]
    internal static extern int InsertImageAlt(ulong handle, ulong field, ulong texture, float width, float height, byte* alt, int bytes);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetLink")]
    internal static extern int GetLink(ulong handle, ulong id, uint index, byte* url, int capacity);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetPointer")]
    internal static extern int GetPointer(ulong handle, out float x, out float y);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Hovered")]
    internal static extern int Hovered(ulong handle, out ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetScroll")]
    internal static extern int GetScroll(ulong handle, ulong id, out ScrollMetrics metrics, int size);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ScrollIntoView")]
    internal static extern int ScrollIntoView(ulong handle, ulong id);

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
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_EditGroup")]
    internal static extern int EditGroup(ulong handle, ulong field, int begin, int joinLast);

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

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SplitShares")]
    internal static extern int SplitShares(ulong handle, ulong id, float* shares, int capacity);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_CanEdit")]
    internal static extern int CanEdit(ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Compose")]
    internal static extern int Compose(ulong id, byte* text, int bytes, int start, int length, int commit);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ScreenReaderEnabled")]
    internal static extern int ScreenReaderEnabled(ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetScreenReaderEnabled")]
    internal static extern int SetScreenReaderEnabled(ulong id, int enabled);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetScaling")]
    internal static extern int GetScaling(ulong id, out CanvasScaling scaling, int size, out float scale);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetScaling")]
    internal static extern int SetScaling(ulong id, CanvasScaling* scaling, int size);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ScreenReaderAdapter")]
    internal static extern int ScreenReaderAdapter(ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ScreenReaderBounds")]
    internal static extern int ScreenReaderBounds(ulong handle, ulong id, out WidgetRect bounds, uint view);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ScreenReaderHitTest")]
    internal static extern int ScreenReaderHitTest(ulong handle, float x, float y, out ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ApplyKeyboardEdit")]
    internal static extern int ApplyKeyboardEdit(ulong id, byte* text, int bytes, int anchor, int caret, int start, int end);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetKeyboardState")]
    internal static extern int GetKeyboardState(ulong id, byte* dst, int capacity, out int bytes,
        out int anchor, out int caret, out int start, out int end);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_CancelComposition")]
    internal static extern int CancelComposition(ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetComposition")]
    internal static extern int GetComposition(ulong id, byte* dst, int capacity, out int start, out int length);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetDropdown")]
    internal static extern int GetDropdown(ulong id, ulong key, out DropdownState state, int size);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SetDropdownOpen")]
    internal static extern int SetDropdownOpen(ulong id, ulong key, int open);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_OpenMenu")]
    internal static extern int OpenMenu(ulong id, ulong owner, float x, float y, byte* items, int bytes, int selected);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_CloseMenu")]
    internal static extern int CloseMenu(ulong id);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_GetDrag")]
    internal static extern int GetDrag(ulong id, out DragState state, int size);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_CancelDrag")]
    internal static extern int CancelDrag(ulong id);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_SystemTheme")]
    internal static extern int SystemTheme();
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_ClaimPointer")]
    internal static extern int ClaimPointer(ulong id, ulong key);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Perform")]
    internal static extern int Perform(ulong id, ulong key, SemanticAction action);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Semantics")]
    internal static extern int Semantics(ulong id, SemanticNode* records, int capacity, byte* utf8, int bytes, out int required, int stride);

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

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_MeasureText")]
    internal static extern int MeasureText(ulong id, byte* text, int bytes, float size, ulong font, out float width);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_PreviewV3")]
    internal static extern int Preview(ulong handle, float width, float height, float dt, float x, float y, float wheel, PreviewInput flags, WidgetInsets* safe, int stages);

    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Duplicates")]
    internal static extern int Duplicates(ulong handle, int first, DuplicateKey* records, int capacity, int stride);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_WidgetInfo")]
    internal static extern int WidgetInfo(ulong handle, ulong key, Widget* spec, int stride, byte* utf8, int capacity, out int required);
    [DllImport(Lib, CallingConvention = CallingConvention.Cdecl, EntryPoint = "Funke_UI_Widgets")]
    internal static extern int Widgets(ulong handle, ulong key, int pick, float x, float y, ulong* keys, int capacity);
}

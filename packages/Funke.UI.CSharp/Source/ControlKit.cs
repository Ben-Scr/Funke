using System;

namespace Funke.UI.Widgets;

/// <summary>Vector icons on a 24-unit grid ("M0 0M24 24" frames them), for Kind.Path widgets with Fit Contain.</summary>
internal static class KitIcons
{
    public const string Star = "M0 0M24 24M12 1.8L15.1 8.3L22.2 9.2L17 14.1L18.3 21.2L12 17.8L5.7 21.2L7 14.1L1.8 9.2L8.9 8.3Z";
    public const string ChevronLeft = "M0 0M24 24M15 5L8 12L15 19";
    public const string ChevronRight = "M0 0M24 24M9 5L16 12L9 19";
    public const string Close = "M0 0M24 24M6 6L18 18M18 6L6 18";
    public const string Check = "M0 0M24 24M5 12.5L10 17.5L19 7";
    public const string Home = "M0 0M24 24M3 11L12 3.5L21 11M5.5 9V20.5H10V14.5H14V20.5H18.5V9";
    public const string Plus = "M0 0M24 24M12 5V19M5 12H19";
    public const string Minus = "M0 0M24 24M5 12H19";
    public const string Trash = "M0 0M24 24M4 7H20M9 7V4.5H15V7M6.5 7L7.5 20.5H16.5L17.5 7M10 11V17M14 11V17";
    public const string Fit = "M0 0M24 24M4 9V4H9M15 4H20V9M20 15V20H15M9 20H4V15";
    public const string Play = "M0 0M24 24M7 4.5L19.5 12L7 19.5Z";
    public const string Pause = "M0 0M24 24M6.5 4.5H10V19.5H6.5ZM14 4.5H17.5V19.5H14Z";
    public const string Magnet = "M0 0M24 24M5 4V12A7 7 0 0 0 19 12V4M5 8H9M15 8H19M9 4V12A3 3 0 0 0 15 12V4";
}

/// <summary>Keys read straight from the engine's input, for the few keys the canvas does not turn into events (Tab
/// inside a code editor, Backspace in an empty field, Delete on a selected item). Off the engine, such as in tests,
/// it reports nothing.</summary>
internal static class KitKeys
{
    private static bool s_Broken = !EngineInput();

    // The engine's input calls are function pointers it fills in at startup; without an engine (tests, previews in other
    // hosts) they are null and calling one crashes, so look first. Where reflection is trimmed away, assume the engine.
    private static unsafe bool EngineInput()
    {
        try
        {
            var type = typeof(global::Funke.Input).Assembly.GetType("Funke.Interop.NativeCallbacks");
            var bindings = type?.GetField("Bindings", System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic)?.GetValue(null);
            var field = bindings?.GetType().GetField("Input_GetKeyDown");
            if (bindings is null || field is null) return true;
            return field.GetValue(bindings) switch
            {
                IntPtr pointer => pointer != IntPtr.Zero,
                System.Reflection.Pointer boxed => System.Reflection.Pointer.Unbox(boxed) != null,
                _ => true
            };
        }
        catch (Exception) { return true; }
    }

    public static bool Down(KeyCode key)
    {
        if (s_Broken) return false;
        try { return global::Funke.Input.GetKeyDown(key); }
        catch (Exception) { s_Broken = true; return false; }
    }

    public static bool Held(KeyCode key)
    {
        if (s_Broken) return false;
        try { return global::Funke.Input.GetKey(key); }
        catch (Exception) { s_Broken = true; return false; }
    }

    public static bool Shift => Held(KeyCode.LeftShift) || Held(KeyCode.RightShift);
}

/// <summary>Tells a tap from a drag and a double tap from two taps.</summary>
internal struct TapTracker
{
    private float downX, downY, lastX, lastY;
    private double downTime, lastTap;
    public bool Moved;

    public void Down(float x, float y)
    {
        downX = x;
        downY = y;
        downTime = Ui.Now;
        Moved = false;
    }

    /// <summary>True once the pointer has gone further than a tap allows.</summary>
    public bool Move(float x, float y, float slop = 6)
    {
        if (!Moved && MathF.Abs(x - downX) + MathF.Abs(y - downY) > slop) Moved = true;
        return Moved;
    }

    /// <summary>On release: whether this tap is the second of a double tap near the first.</summary>
    public bool UpIsDoubleTap(float x, float y)
    {
        if (Moved || Ui.Now - downTime > .5) return false;
        bool twice = Ui.Now - lastTap < .4 && MathF.Abs(x - lastX) + MathF.Abs(y - lastY) < 24;
        lastTap = twice ? 0 : Ui.Now;
        lastX = x;
        lastY = y;
        return twice;
    }
}

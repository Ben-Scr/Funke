using System.Globalization;
using Funke;

namespace Fokus.Platform;

/// <summary>Managed Funke package API for the Android notification and display integration.</summary>
public static class AndroidIntegration
{
    private const string JavaClass = "app.fokus.mobile.FokusBridge";
    public static bool IsAvailable => AndroidBridge.IsAvailable;
    public static void RequestNotificationPermission()
    {
        if (IsAvailable) Application.RequestPermission("android.permission.POST_NOTIFICATIONS");
    }
    public static void KeepScreenAwake(bool enabled)
    {
        if (IsAvailable) AndroidBridge.Call(JavaClass, "screen", enabled ? "1" : "0");
    }
    public static void Schedule(long deadlineMs)
    {
        if (IsAvailable) AndroidBridge.Call(JavaClass, "schedule", deadlineMs.ToString(CultureInfo.InvariantCulture));
    }
    public static void Complete(long deadlineMs)
    {
        if (IsAvailable) AndroidBridge.Call(JavaClass, "complete", deadlineMs.ToString(CultureInfo.InvariantCulture));
    }
    public static void Cancel()
    {
        if (IsAvailable) AndroidBridge.Call(JavaClass, "cancel");
    }
}

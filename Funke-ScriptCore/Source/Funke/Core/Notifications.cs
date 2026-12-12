using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text.Json;

namespace Funke;

/// <summary>How often a scheduled notification repeats.</summary>
public enum NotificationRepeat
{
    /// <summary>Shown once.</summary>
    None = 0,
    /// <summary>Every day at the same wall-clock time (kept across daylight saving changes).</summary>
    Daily = 1,
    /// <summary>Every week on the same weekday and time.</summary>
    Weekly = 2,
}

/// <summary>
/// Local notifications (reminders) that appear at a set time even while the app is closed. Android only: needs the
/// Android build option <c>notifications</c> (declares the alarm receiver and <c>POST_NOTIFICATIONS</c>) and, from
/// Android 13, the user's consent via <see cref="RequestPermission"/>. Scheduled notifications survive app restarts,
/// reboots and updates; scheduling an id again replaces it. Times are inexact by a few minutes (doze-safe alarms
/// without the special exact-alarm permission). Everywhere else every call is a no-op that returns false.
/// <para>A tap on a notification opens the app; <see cref="TryTakeOpened"/> tells which one. Java also sends
/// <c>"fired:&lt;id&gt;"</c> and <c>"opened:&lt;id&gt;"</c> on the <see cref="AndroidBridge"/> channel
/// <c>"funke.notifications"</c> while the app runs.</para>
/// </summary>
public static class Notifications
{
    internal const string JavaClass = "dev.funke.player.FunkeNotifications";
    /// <summary>The Android runtime permission notifications need (Android 13+).</summary>
    public const string Permission = "android.permission.POST_NOTIFICATIONS";

    private static bool s_WarnedUnsupported;

    /// <summary>True where notifications can be scheduled (Android builds).</summary>
    public static bool IsSupported => AndroidBridge.IsAvailable;

    /// <summary>Name of the notification channel users see in the system settings ("Reminders" by default).</summary>
    public static string ChannelName { get; set; } = "Reminders";

    /// <summary>Asks for <see cref="Permission"/>; poll <see cref="PermissionState"/> for the answer.</summary>
    public static void RequestPermission() => Application.RequestPermission(Permission);

    /// <summary>The answer to <see cref="RequestPermission"/>. Granted off Android.</summary>
    public static PermissionState PermissionState => Application.GetPermissionState(Permission);

    /// <summary>
    /// Shows a notification at <paramref name="at"/> (local time unless the kind is <see cref="DateTimeKind.Utc"/>).
    /// A repeating one whose first time has passed starts at the next repetition; a one-shot in the past is refused.
    /// Returns false when not scheduled (unsupported platform, bad arguments or a Java error, which is logged).
    /// </summary>
    public static bool Schedule(int id, string title, string body, DateTime at, NotificationRepeat repeat = NotificationRepeat.None)
    {
        if (id < 0) throw new ArgumentOutOfRangeException(nameof(id), "Notification ids must not be negative.");
        if (string.IsNullOrWhiteSpace(title)) throw new ArgumentException("A notification needs a title.", nameof(title));
        DateTime local = at.Kind == DateTimeKind.Utc ? at.ToLocalTime() : at;
        DateTime? when = FirstTime(local, repeat, DateTime.Now);
        if (when == null)
        {
            Log.Warn($"[Notifications] Notification {id} is in the past ({local:yyyy-MM-dd HH:mm}) and does not repeat; not scheduled.");
            return false;
        }
        return Send("schedule", Encode(id, title, body ?? "", when.Value, repeat, ChannelName));
    }

    /// <summary>Removes a scheduled notification and hides it if it is showing.</summary>
    public static bool Cancel(int id) => Send("cancel", id.ToString(CultureInfo.InvariantCulture));

    /// <summary>Removes every scheduled and shown notification of the app.</summary>
    public static bool CancelAll() => Send("cancelAll", "");

    /// <summary>Ids of the notifications still scheduled (empty off Android).</summary>
    public static IReadOnlyList<int> Scheduled
    {
        get
        {
            var ids = new List<int>();
            if (!IsSupported || !AndroidBridge.TryCall(JavaClass, "scheduled", "", out string list)) return ids;
            foreach (string part in list.Split(',', StringSplitOptions.RemoveEmptyEntries))
                if (int.TryParse(part, NumberStyles.Integer, CultureInfo.InvariantCulture, out int id)) ids.Add(id);
            ids.Sort();
            return ids;
        }
    }

    /// <summary>
    /// The id of the notification whose tap opened (or brought back) the app, once per tap; false when there is none.
    /// Check it at start and when the app returns to the foreground.
    /// </summary>
    public static bool TryTakeOpened(out int id)
    {
        id = -1;
        return IsSupported && AndroidBridge.TryCall(JavaClass, "takeOpened", "", out string answer)
            && int.TryParse(answer, NumberStyles.Integer, CultureInfo.InvariantCulture, out id);
    }

    private static bool Send(string method, string argument)
    {
        if (!IsSupported)
        {
            if (!s_WarnedUnsupported)
            {
                s_WarnedUnsupported = true;
                Log.Info("[Notifications] Local notifications are Android-only; calls are ignored on this platform.");
            }
            return false;
        }
        if (!AndroidBridge.TryCall(JavaClass, method, argument, out string answer))
        {
            Log.Error($"[Notifications] {method} failed: the APK lacks {JavaClass} (Android build option 'notifications'?).");
            return false;
        }
        if (answer == "ok") return true;
        Log.Error($"[Notifications] {method}: {answer}");
        return false;
    }

    /// <summary>The first time to schedule: <paramref name="at"/>, or its next repetition after <paramref name="now"/>; null for a past one-shot.</summary>
    internal static DateTime? FirstTime(DateTime at, NotificationRepeat repeat, DateTime now)
    {
        if (at > now) return at;
        int step = repeat switch { NotificationRepeat.Daily => 1, NotificationRepeat.Weekly => 7, _ => 0 };
        if (step == 0) return null;
        // Whole steps in one go, then at most one more: years-old start times stay cheap.
        int skipped = (int)((now - at).TotalDays / step) * step;
        DateTime next = at.AddDays(skipped);
        while (next <= now) next = next.AddDays(step);
        return next;
    }

    internal static string Encode(int id, string title, string body, DateTime localAt, NotificationRepeat repeat, string channel)
    {
        var record = new Dictionary<string, object>
        {
            ["id"] = id,
            ["title"] = title,
            ["body"] = body,
            ["at"] = new DateTimeOffset(DateTime.SpecifyKind(localAt, DateTimeKind.Local)).ToUnixTimeMilliseconds(),
            ["repeat"] = repeat switch { NotificationRepeat.Daily => "daily", NotificationRepeat.Weekly => "weekly", _ => "none" },
            ["channel"] = string.IsNullOrWhiteSpace(channel) ? "Reminders" : channel,
        };
        return JsonSerializer.Serialize(record);
    }
}

using System;
using System.Text.Json;
using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

public class NotificationsTests
{
    private static readonly DateTime s_Now = new(2026, 12, 11, 22, 30, 0, DateTimeKind.Local);

    [Fact]
    public void AFutureTimeIsKeptWhateverTheRepeat()
    {
        var at = new DateTime(2026, 12, 12, 9, 0, 0, DateTimeKind.Local);
        Assert.Equal(at, Notifications.FirstTime(at, NotificationRepeat.None, s_Now));
        Assert.Equal(at, Notifications.FirstTime(at, NotificationRepeat.Daily, s_Now));
    }

    [Fact]
    public void APastOneShotIsRefused()
    {
        Assert.Null(Notifications.FirstTime(s_Now.AddMinutes(-1), NotificationRepeat.None, s_Now));
        Assert.Null(Notifications.FirstTime(s_Now, NotificationRepeat.None, s_Now));
    }

    [Fact]
    public void APastDailyTimeMovesToItsNextOccurrence()
    {
        // 21:00 today has passed at 22:30: tomorrow 21:00.
        var at = new DateTime(2026, 12, 11, 21, 0, 0, DateTimeKind.Local);
        Assert.Equal(new DateTime(2026, 12, 12, 21, 0, 0), Notifications.FirstTime(at, NotificationRepeat.Daily, s_Now));
        // Exactly now counts as passed.
        Assert.Equal(s_Now.AddDays(1), Notifications.FirstTime(s_Now, NotificationRepeat.Daily, s_Now));
    }

    [Fact]
    public void APastWeeklyTimeKeepsItsWeekday()
    {
        var sunday = new DateTime(2026, 11, 1, 18, 0, 0, DateTimeKind.Local);
        DateTime? next = Notifications.FirstTime(sunday, NotificationRepeat.Weekly, s_Now);
        Assert.Equal(new DateTime(2026, 12, 13, 18, 0, 0), next);
        Assert.Equal(DayOfWeek.Sunday, next!.Value.DayOfWeek);
    }

    [Fact]
    public void AnOldStartTimeStillLandsOnTheNextRepetition()
    {
        var at = new DateTime(2001, 1, 1, 7, 15, 0, DateTimeKind.Local);
        Assert.Equal(new DateTime(2026, 12, 12, 7, 15, 0), Notifications.FirstTime(at, NotificationRepeat.Daily, s_Now));
    }

    [Fact]
    public void EncodeWritesTheRecordJavaReads()
    {
        var at = new DateTime(2026, 12, 12, 21, 0, 0, DateTimeKind.Local);
        using JsonDocument json = JsonDocument.Parse(Notifications.Encode(7, "Abend-Check-in", "Wie war \"dein\" Tag?", at, NotificationRepeat.Weekly, ""));
        JsonElement root = json.RootElement;
        Assert.Equal(7, root.GetProperty("id").GetInt32());
        Assert.Equal("Abend-Check-in", root.GetProperty("title").GetString());
        Assert.Equal("Wie war \"dein\" Tag?", root.GetProperty("body").GetString());
        Assert.Equal(new DateTimeOffset(at).ToUnixTimeMilliseconds(), root.GetProperty("at").GetInt64());
        Assert.Equal("weekly", root.GetProperty("repeat").GetString());
        Assert.Equal("Reminders", root.GetProperty("channel").GetString());
    }

    [Fact]
    public void ScheduleRejectsBadArgumentsBeforeTouchingThePlatform()
    {
        Assert.Throws<ArgumentOutOfRangeException>(() => Notifications.Schedule(-1, "Title", "", s_Now.AddDays(1)));
        Assert.Throws<ArgumentException>(() => Notifications.Schedule(1, " ", "", s_Now.AddDays(1)));
    }
}

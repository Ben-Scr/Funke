using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Serialization;

// Engine-independent domain model, also used by the console regression tests.
public sealed class BacklogTask
{
    public string Id { get; set; } = Guid.NewGuid().ToString("N");
    public string Text { get; set; } = "";
    public bool Done { get; set; }
}
public sealed class Backlog
{
    public string Id { get; set; } = Guid.NewGuid().ToString("N");
    public string Title { get; set; } = "";
    public string Category { get; set; } = "Privat";
    public int Minutes { get; set; } = 25;
    public List<BacklogTask> Tasks { get; set; } = new();
    [JsonIgnore] public int DoneCount => Tasks.Count(t => t.Done);
    [JsonIgnore] public bool IsComplete => Tasks.Count > 0 && DoneCount == Tasks.Count;
}
public sealed class FokusSettings
{
    public bool Dark { get; set; }
    public bool Animations { get; set; } = true;
    public bool Pet { get; set; } = true;
    public bool Notifications { get; set; }
    public bool KeepAwake { get; set; }
    public int DefaultMinutes { get; set; } = 25;
}
public sealed class SessionRecord
{
    public string Title { get; set; } = "";
    public long EndedMs { get; set; }
    public int Seconds { get; set; }
    public int TasksCompleted { get; set; }
    public int Xp { get; set; }
}
public sealed class FocusSession
{
    public string BacklogId { get; set; } = "";
    public long StartedMs { get; set; }
    public long DeadlineMs { get; set; }
    public long BudgetMs { get; set; }
    public long PausedMs { get; set; }
    public bool Paused { get; set; }
    public bool ExpiryHandled { get; set; }
    public List<string> InitiallyDone { get; set; } = new();
    public long Remaining(long now) => Math.Clamp(Paused ? PausedMs : DeadlineMs - now, 0, BudgetMs);
    public int Seconds(long now) => (int)((Remaining(now) + 999) / 1000);
    public bool Expired(long now) => Remaining(now) == 0;
    public bool Running(long now) => !Paused && !Expired(now);
    public int ElapsedSeconds(long now) => (int)((BudgetMs - Remaining(now)) / 1000);
    public void Pause(long now) { if (!Running(now)) return; PausedMs = Remaining(now); Paused = true; }
    public void Resume(long now) { if (!Paused || PausedMs <= 0) return; DeadlineMs = now + PausedMs; Paused = false; }
    public bool Extend(long now)
    {
        const long increment = 300_000;
        if (BudgetMs > 8 * 3_600_000L - increment) return false;
        long remaining = Remaining(now);
        BudgetMs += increment;
        if (Paused) PausedMs = remaining + increment;
        else DeadlineMs = now + remaining + increment;
        ExpiryHandled = false;
        return true;
    }
}
public sealed class FokusData
{
    public int Schema { get; set; } = 1;
    public FokusSettings Settings { get; set; } = new();
    public List<Backlog> Backlogs { get; set; } = new();
    public List<SessionRecord> History { get; set; } = new();
    public FocusSession? Active { get; set; }
    public long LifetimeXp { get; set; }
    public long LifetimeSeconds { get; set; }
    public long LifetimeCompleted { get; set; }
    [JsonIgnore] public Backlog? ActiveBacklog => Active is { } a ? Find(a.BacklogId) : null;
    public Backlog? Find(string? id) => id == null ? null : Backlogs.Find(b => b.Id == id);
    public static readonly string[] Categories = { "Privat", "Lernen", "Arbeit", "Kreativ", "Sonstiges" };
    public static string Clean(string? value, int max)
    {
        string s = (value ?? "").Trim();
        if (s.Length <= max) return s;
        if (char.IsHighSurrogate(s[max - 1])) max--;
        return s[..max];
    }
    public static List<BacklogTask> ParseTasks(string? text, IReadOnlyList<BacklogTask>? previous = null)
    {
        var tasks = new List<BacklogTask>();
        var queues = new Dictionary<string, Queue<BacklogTask>>(StringComparer.Ordinal);
        if (previous != null) foreach (var t in previous)
        {
            if (!queues.TryGetValue(t.Text, out var q)) queues[t.Text] = q = new();
            q.Enqueue(t);
        }
        foreach (var line in (text ?? "").Replace("\r\n", "\n").Replace('\r', '\n').Split('\n'))
        {
            var trimmed = Clean(line, 180);
            if (trimmed.Length == 0) continue;
            if (queues.TryGetValue(trimmed, out var q) && q.Count > 0)
            {
                var old = q.Dequeue(); tasks.Add(new() { Id = old.Id, Text = trimmed, Done = old.Done });
            }
            else tasks.Add(new() { Text = trimmed });
        }
        return tasks;
    }
    public bool Start(Backlog b, long now)
    {
        if (Active != null || !Backlogs.Contains(b) || b.Tasks.Count == 0 || b.IsComplete) return false;
        int minutes = Math.Clamp(b.Minutes, 5, 120);
        Active = new() { BacklogId = b.Id, StartedMs = now, DeadlineMs = now + minutes * 60_000L,
            BudgetMs = minutes * 60_000L, InitiallyDone = b.Tasks.Where(t => t.Done).Select(t => t.Id).ToList() };
        return true;
    }
    public SessionRecord? Finish(long now)
    {
        if (Active is not { } a || ActiveBacklog is not { } b) { Active = null; return null; }
        int seconds = a.ElapsedSeconds(now);
        var initial = new HashSet<string>(a.InitiallyDone, StringComparer.Ordinal);
        int done = b.Tasks.Count(t => t.Done && !initial.Contains(t.Id));
        // No penalty, no broken streaks; progress is recorded even after expiry.
        int xp = done * 10 + seconds / 60;
        var record = new SessionRecord { Title = b.Title, EndedMs = now, Seconds = seconds, TasksCompleted = done, Xp = xp };
        Active = null;
        if (seconds > 0 || done > 0)
        {
            History.Insert(0, record); if (History.Count > 500) History.RemoveRange(500, History.Count - 500);
            LifetimeXp += xp; LifetimeSeconds += seconds; LifetimeCompleted += done;
        }
        return record;
    }
    public static bool IsValid(FokusData? d)
    {
        if (d == null || d.Schema != 1 || d.Settings == null || d.Backlogs == null || d.History == null) return false;
        if (d.LifetimeXp < 0 || d.LifetimeSeconds < 0 || d.LifetimeCompleted < 0 || d.Settings.DefaultMinutes is < 5 or > 120 || d.Backlogs.Count > 5000 || d.History.Count > 500) return false;
        var ids = new HashSet<string>();
        foreach (var b in d.Backlogs)
        {
            if (b == null || string.IsNullOrWhiteSpace(b.Id) || !ids.Add(b.Id) || string.IsNullOrWhiteSpace(b.Title) || b.Title.Length > 100 || !Categories.Contains(b.Category) || b.Minutes is < 5 or > 120 || b.Tasks == null || b.Tasks.Count is < 1 or > 200) return false;
            var taskIds = new HashSet<string>();
            if (b.Tasks.Any(t => t == null || string.IsNullOrWhiteSpace(t.Id) || !taskIds.Add(t.Id) || string.IsNullOrWhiteSpace(t.Text) || t.Text.Length > 180)) return false;
        }
        if (d.History.Any(h => h == null || h.Seconds < 0 || h.TasksCompleted < 0 || h.Xp < 0 || h.Title == null || h.EndedMs < 0 || h.EndedMs > 253402300799999L)) return false;
        if (d.Active is { } a && (d.Find(a.BacklogId) == null || a.InitiallyDone == null || a.BudgetMs is < 300000 or > 28800000 || a.PausedMs < 0 || a.PausedMs > a.BudgetMs || a.DeadlineMs < 0 || a.DeadlineMs > 253402300799999L)) return false;
        return true;
    }
}

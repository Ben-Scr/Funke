using System;
using System.Linq;
using System.Text.Json;

static void Assert(bool condition, string name)
{
    if (!condition) throw new Exception("FAIL: " + name);
    Console.WriteLine("PASS: " + name);
}
const long t0 = 1_800_000_000_000;
var d = new FokusData();
var b = new Backlog { Title = "SQL", Minutes = 25, Category = "Lernen", Tasks = FokusData.ParseTasks("  JOINs\r\n\nCTEs\nJOINs  ") };
d.Backlogs.Add(b);
Assert(b.Tasks.Count == 3 && b.Tasks[0].Text == "JOINs" && b.Tasks[0].Id != b.Tasks[2].Id, "parse tasks and duplicates");
Assert(d.Start(b,t0),"start");
Assert(!d.Start(b,t0),"single active session");
var a = d.Active!;
Assert(a.Seconds(t0) == 1500,"initial duration");
Assert(a.Seconds(t0+15000) == 1485,"countdown independent of frames");
a.Pause(t0+60_000);
Assert(a.Paused && a.Seconds(t0+200_000)==1440,"pause freezes countdown");
a.Resume(t0+200_000);
Assert(!a.Paused && a.Seconds(t0+210_000)==1430,"resume keeps remaining time");
var roundtrip=JsonSerializer.Deserialize<FokusData>(JsonSerializer.Serialize(d))!;
Assert(FokusData.IsValid(roundtrip)&&roundtrip.Active!.Seconds(t0+300_000)==1340,"persist and restore absolute deadline");
long expired=a.DeadlineMs+5_000;
Assert(a.Expired(expired)&&a.Seconds(expired)==0,"expiration clamps at zero");
Assert(a.Extend(expired)&&a.Seconds(expired)==300,"extend after expiry");
b.Tasks[0].Done=true; b.Tasks[2].Done=true;
var parsed=FokusData.ParseTasks("JOINs\nJOINs\nNew",b.Tasks);
Assert(parsed[0].Done&&parsed[1].Done&&parsed[0].Id==b.Tasks[0].Id&&!parsed[2].Done,"edit preserves duplicate task IDs and completion");
var rec=d.Finish(expired+60_000)!;
Assert(rec.Seconds==1560 && rec.TasksCompleted==2 && rec.Xp==46,"elapsed time excludes pause, XP and tasks");
Assert(d.Active==null && d.History.Count==1 && d.LifetimeSeconds==1560 && d.LifetimeCompleted==2,"finish persists aggregate counters");
Assert(d.Finish(expired)==null&&d.History.Count==1,"idempotent finish");
Assert(d.Start(b,expired),"unfinished checklist can be continued");
b.Tasks.ForEach(x=>x.Done=true);d.Finish(expired+1_000);
Assert(!d.Start(b,expired),"completed backlog must explicitly reset before restart");
Assert(FokusData.IsValid(d),"valid state");
d.Settings.DefaultMinutes=0;
Assert(!FokusData.IsValid(d),"reject invalid persisted settings");
Console.WriteLine("All domain tests passed.");

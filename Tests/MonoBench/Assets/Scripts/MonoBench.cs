using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using Funke;
using Funke.Jobs;

// QAL-021: identical C# workloads for the desktop JIT and the Mono targets. Every result is one log line
// "MONOBENCH {json}"; scripts/ci/mono_bench_lane.py collects them. The workload code has no platform
// conditionals; only the desktop-only instrumentation (thread cycles, process memory) is compiled out on Mono.
public class MonoBench : EntityScript
{
    private const int MoverCount = 1000;
    private const int ComputeIterations = 200_000;
    private const int InteropCalls = 2_000;
    private const int AllocObjects = 20_000;
    private const int JsonRecords = 100;
    private const int WarmupRuns = 30;
    private const double WarmupSeconds = 1.5;
    private const int Samples = 30;
    private const int MoverBlock = 5;   // alternate the two mover modes every few frames

    private static readonly string[] s_Workloads = { "compute", "interop", "alloc", "json", "savedata" };

    private int m_Phase, m_Frames, m_WarmRuns, m_PendingMode = -1, m_MoverSamples;
    private double m_PhaseStart;
    private Transform2D? m_Transform;
    private BenchSave m_Save = new();
    private readonly Dictionary<string, List<double>> m_Wall = new(), m_Cpu = new();
    private readonly Dictionary<string, double> m_First = new();
    private readonly Dictionary<string, long> m_Allocated = new();
    private readonly List<double>[] m_Mover = { new(), new() };
    private long m_ControllerStart, m_ControllerEnd;
    private int m_Discarded;
    private double m_CyclesPerSecond;
    private static long s_Sink;

    public override void OnUpdate()
    {
        try { Step(); }
        catch (Exception e)
        {
            Emit(new Dictionary<string, object?> { ["kind"] = "failed", ["error"] = e.GetType().Name + ": " + e.Message });
            m_Phase = 99;
        }
    }

    private void Step()
    {
        m_Frames++;
        m_ControllerStart = Stopwatch.GetTimestamp();
        switch (m_Phase)
        {
            case 0: Startup(); break;
            case 1: Warmup(); break;
            case 2: Measure(); break;
            case 3: Report(); break;
        }
        m_ControllerEnd = Stopwatch.GetTimestamp();
    }

    private void Startup()
    {
        double coldMs = -1;
        try { coldMs = (DateTime.Now - Process.GetCurrentProcess().StartTime).TotalMilliseconds; }
        catch (Exception) { }   // no process start time in the browser; the lane measures navigation -> this line
        Emit(new Dictionary<string, object?>
        {
            ["kind"] = "start", ["frame"] = m_Frames, ["processStartToFirstUpdateMs"] = Round(coldMs),
            ["realtimeSinceStartup"] = Round(Time.RealtimeSinceStartup),
            ["framework"] = RuntimeInformation.FrameworkDescription, ["os"] = RuntimeInformation.OSDescription,
            ["arch"] = RuntimeInformation.ProcessArchitecture.ToString(), ["mono"] = Type.GetType("Mono.RuntimeStructs") != null,
            ["dynamicCodeCompiled"] = RuntimeFeature.IsDynamicCodeCompiled, ["processors"] = Environment.ProcessorCount,
            ["stopwatchHz"] = Stopwatch.Frequency, ["highResolution"] = Stopwatch.IsHighResolution,
            ["tieredCompilation"] = AppContext.GetData("System.Runtime.TieredCompilation")?.ToString(),
            ["platform"] = Application.Platform.ToString(),
        });

        m_CyclesPerSecond = CalibrateCycles();
        Culture.Run(Emit);
        Reflection.Run(Emit);

        m_Transform = Entity.Create("InteropTarget", new Vector3(60, 60, 0)).Transform2D;   // off screen
        m_Save = BenchSave.Create(JsonRecords);
        BenchMover.s_Expected = MoverCount;
        long spawnStart = Stopwatch.GetTimestamp();
        for (int i = 0; i < MoverCount; i++)
        {
            Entity mover = Entity.Create("Mover" + i.ToString(CultureInfo.InvariantCulture),
                new Vector3(-40 + (i % 40) * 0.1f, 40 + (i / 40) * 0.1f, 0));
            mover.AddComponent<BenchMover>();
        }
        Emit(new Dictionary<string, object?> { ["kind"] = "spawn", ["entities"] = MoverCount, ["ms"] = Round(Ms(spawnStart)) });

        foreach (string name in s_Workloads)
        {
            m_Wall[name] = new List<double>();
            m_Cpu[name] = new List<double>();
            m_First[name] = RunTimed(name, out _, out _);
        }
        m_Phase = 1;
        m_PhaseStart = Time.RealtimeSinceStartup;
    }

    private void Warmup()
    {
        // Lets tiered compilation promote the hot methods to tier 1 before anything is timed.
        for (int pass = 0; pass < 2; pass++)
            foreach (string name in s_Workloads) RunTimed(name, out _, out _);
        m_WarmRuns += 2;
        BenchMover.s_Count = 0;
        if (m_WarmRuns >= WarmupRuns && Time.RealtimeSinceStartup - m_PhaseStart >= WarmupSeconds)
        {
            Emit(new Dictionary<string, object?> { ["kind"] = "warm", ["runs"] = m_WarmRuns,
                ["seconds"] = Round(Time.RealtimeSinceStartup - m_PhaseStart) });
            m_Phase = 2;
        }
    }

    private void Measure()
    {
        // The movers' last dispatch ran with the mode set by the previous controller update.
        if (m_PendingMode >= 0)
        {
            bool complete = BenchMover.s_Count == MoverCount && BenchMover.s_Last > BenchMover.s_First;
            bool interleaved = m_ControllerEnd > BenchMover.s_First && m_ControllerStart < BenchMover.s_Last;
            if (complete && !interleaved)
                m_Mover[m_PendingMode].Add(TicksToMs(BenchMover.s_Last - BenchMover.s_First) * 1000.0 / (MoverCount - 1));
            else
                m_Discarded++;
        }
        BenchMover.s_Count = 0;
        BenchMover.s_First = BenchMover.s_Last = 0;
        m_PendingMode = (m_MoverSamples++ / MoverBlock) % 2;
        BenchMover.s_Mode = m_PendingMode;

        foreach (string name in s_Workloads)
        {
            if (m_Wall[name].Count >= Samples) continue;
            m_Wall[name].Add(RunTimed(name, out double cpu, out long allocated));
            if (cpu >= 0) m_Cpu[name].Add(cpu);
            m_Allocated[name] = allocated;
        }

        bool done = s_Workloads.All(n => m_Wall[n].Count >= Samples) && m_Mover.All(m => m.Count >= Samples);
        if (done || m_MoverSamples > Samples * 8)
            m_Phase = 3;
    }

    private void Report()
    {
        foreach (string name in s_Workloads)
        {
            Emit(new Dictionary<string, object?>
            {
                ["kind"] = "workload", ["name"] = name, ["size"] = Size(name), ["firstMs"] = Round(m_First[name]),
                ["wallMs"] = m_Wall[name].Select(Round).ToArray(),
                ["cpuMs"] = m_Cpu[name].Count > 0 ? m_Cpu[name].Select(Round).ToArray() : null,
                ["allocatedBytes"] = m_Allocated.TryGetValue(name, out long bytes) ? bytes : -1,
            });
        }
        for (int mode = 0; mode < 2; mode++)
        {
            Emit(new Dictionary<string, object?>
            {
                ["kind"] = "dispatch", ["name"] = mode == 0 ? "update-empty" : "update-transform", ["entities"] = MoverCount,
                ["usPerEntity"] = m_Mover[mode].Select(v => Math.Round(v, 4)).ToArray(), ["discarded"] = m_Discarded,
            });
        }

        var memory = new Dictionary<string, object?>
        {
            ["kind"] = "memory", ["gcHeapBytes"] = GC.GetTotalMemory(false),
            ["gc0"] = GC.CollectionCount(0), ["gc1"] = GC.CollectionCount(1), ["gc2"] = GC.CollectionCount(2),
            ["gcInfoHeapBytes"] = GC.GetGCMemoryInfo().HeapSizeBytes, ["frames"] = m_Frames,
        };
        AddProcessMemory(memory);
        memory["gcHeapAfterCollectBytes"] = GC.GetTotalMemory(true);
        Emit(memory);
        Emit(new Dictionary<string, object?> { ["kind"] = "done", ["sink"] = s_Sink & 1 });
        Log.Info("MONOBENCH done");
        m_Phase = 4;
#if !FUNKE_WEB
        Application.Quit();
#endif
    }

    private double RunTimed(string name, out double cpuMs, out long allocated)
    {
        long allocStart = GC.GetAllocatedBytesForCurrentThread();
        ulong cyclesStart = ThreadCycles();
        long start = Stopwatch.GetTimestamp();
        switch (name)
        {
            case "compute": s_Sink += Workloads.Compute(ComputeIterations); break;
            case "interop": s_Sink += Workloads.Interop(m_Transform!, InteropCalls); break;
            case "alloc": s_Sink += Workloads.Alloc(AllocObjects); break;
            case "json": s_Sink += Workloads.Json(m_Save); break;
            case "savedata": s_Sink += Workloads.SaveLoad(m_Save); break;
        }
        double wall = Ms(start);
        ulong cycles = ThreadCycles() - cyclesStart;
        cpuMs = m_CyclesPerSecond > 0 ? cycles / m_CyclesPerSecond * 1000.0 : -1;
        allocated = GC.GetAllocatedBytesForCurrentThread() - allocStart;
        return wall;
    }

    private static string Size(string name) => name switch
    {
        "compute" => $"{ComputeIterations} xorshift+float steps",
        "interop" => $"{InteropCalls} Transform2D.Position get+set pairs",
        "alloc" => $"{AllocObjects} linked objects + {AllocObjects / 10} strings + {AllocObjects / 10}-entry Dictionary",
        "json" => $"System.Text.Json serialize+deserialize, {JsonRecords} records",
        "savedata" => $"SaveData.Save+TryLoad, {JsonRecords} records",
        _ => "",
    };

    private static double Ms(long start) => TicksToMs(Stopwatch.GetTimestamp() - start);
    private static double TicksToMs(long ticks) => ticks * 1000.0 / Stopwatch.Frequency;
    private static double Round(double value) => Math.Round(value, 4);

    private static void Emit(Dictionary<string, object?> data) => Log.Info("MONOBENCH " + JsonSerializer.Serialize(data));

#if FUNKE_WEB || FUNKE_ANDROID || FUNKE_IOS
    private static ulong ThreadCycles() => 0;
    private static double CalibrateCycles() => 0;
    private static void AddProcessMemory(Dictionary<string, object?> memory)
    {
#if FUNKE_ANDROID
        foreach (string line in File.ReadLines("/proc/self/status"))
            if (line.StartsWith("VmHWM:", StringComparison.Ordinal))
                memory["peakWorkingSetBytes"] = long.Parse(line.Split(' ', StringSplitOptions.RemoveEmptyEntries)[1].Trim(), CultureInfo.InvariantCulture) * 1024;
        // utime and stime are fields 14 and 15 in 100 Hz ticks; the name before ')' may hold spaces.
        string stat = File.ReadAllText("/proc/self/stat");
        string[] fields = stat[(stat.LastIndexOf(')') + 2)..].Split(' ');
        memory["processCpuMs"] = (long.Parse(fields[11], CultureInfo.InvariantCulture) + long.Parse(fields[12], CultureInfo.InvariantCulture)) * 10.0;
#endif
    }
#else
    [DllImport("kernel32.dll")] private static extern IntPtr GetCurrentThread();
    [DllImport("kernel32.dll")] [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool QueryThreadCycleTime(IntPtr thread, out ulong cycles);

    private static ulong ThreadCycles() =>
        OperatingSystem.IsWindows() && QueryThreadCycleTime(GetCurrentThread(), out ulong cycles) ? cycles : 0;

    // Thread cycles per second: the highest rate over a few busy spins, since preemption only lowers it.
    private static double CalibrateCycles()
    {
        if (!OperatingSystem.IsWindows()) return 0;
        double best = 0;
        for (int i = 0; i < 3; i++)
        {
            ulong c0 = ThreadCycles();
            long t0 = Stopwatch.GetTimestamp();
            while (Stopwatch.GetTimestamp() - t0 < Stopwatch.Frequency / 20) { }
            best = Math.Max(best, (ThreadCycles() - c0) / ((Stopwatch.GetTimestamp() - t0) / (double)Stopwatch.Frequency));
        }
        return best;
    }

    private static void AddProcessMemory(Dictionary<string, object?> memory)
    {
        using Process process = Process.GetCurrentProcess();
        memory["peakWorkingSetBytes"] = process.PeakWorkingSet64;
        memory["privateBytes"] = process.PrivateMemorySize64;
        memory["processCpuMs"] = Math.Round(process.TotalProcessorTime.TotalMilliseconds, 1);
    }
#endif
}

public sealed class BenchRecord
{
    public int Id { get; set; }
    public string Name { get; set; } = "";
    public float X { get; set; }
    public float Y { get; set; }
    public double Score { get; set; }
    public bool Alive { get; set; }
    public List<int> Tags { get; set; } = new();
}

public sealed class BenchSave
{
    public int Version { get; set; }
    public List<BenchRecord> Records { get; set; } = new();

    public static BenchSave Create(int count)
    {
        var save = new BenchSave { Version = 3 };
        for (int i = 0; i < count; i++)
            save.Records.Add(new BenchRecord
            {
                Id = i, Name = "Record " + i.ToString(CultureInfo.InvariantCulture), X = i * 0.25f, Y = -i * 0.5f,
                Score = i * 1.125, Alive = (i & 1) == 0, Tags = new List<int> { i, i * 2, i * 3 },
            });
        return save;
    }
}

internal static class Workloads
{
    private sealed class Node
    {
        public int A;
        public float B;
        public Node? Next;
    }

    public static long Compute(int iterations)
    {
        uint x = 2463534242;
        float acc = 0;
        for (int i = 0; i < iterations; i++)
        {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            acc = acc * 0.9999f + (x & 1023) * 0.001f;
        }
        return x ^ (uint)acc;
    }

    public static long Interop(Transform2D transform, int calls)
    {
        float sum = 0;
        for (int i = 0; i < calls; i++)
        {
            Vector2 position = transform.Position;
            sum += position.Y;
            position.Y = (i & 7) * 0.01f;
            transform.Position = position;
        }
        return (long)sum;
    }

    public static long Alloc(int objects)
    {
        Node? head = null;
        for (int i = 0; i < objects; i++) head = new Node { A = i, B = i * 0.5f, Next = head };
        var map = new Dictionary<int, string>();
        long length = 0;
        for (int i = 0; i < objects / 10; i++)
        {
            string text = "item " + i.ToString(CultureInfo.InvariantCulture) + ":" + (i * 0.5f).ToString(CultureInfo.InvariantCulture);
            map[i] = text;
            length += text.Length;
        }
        return length + map.Count + (head?.A ?? 0);
    }

    public static long Json(BenchSave save)
    {
        string text = JsonSerializer.Serialize(save);
        BenchSave? back = JsonSerializer.Deserialize<BenchSave>(text);
        return text.Length + (back?.Records.Count ?? -1000);
    }

    public static long SaveLoad(BenchSave save)
    {
        SaveData.Save("monobench", save);
        return SaveData.TryLoad("monobench", out BenchSave? back) ? back!.Records.Count : -1000;
    }
}

// Culture-sensitive formatting and persisted data. Invariant checks carry a fixed expected value and must match on
// every target; "observed" checks record what the platform's current culture does, which legitimately differs.
// QAL-022: what a trimmed class library could lose. Every value has a fixed result, so a type or member the trimmer
// removed shows up as a failed check instead of a later crash in a game.
internal static class Reflection
{
    private struct AddJob : IJobFor
    {
        public AtomicInt Sum;
        public void Execute(int index) => Sum.Add(index);
    }

    private sealed class Hidden
    {
        private int m_Value = 3;
        private int Twice() => m_Value * 2;
    }

    public static void Run(Action<Dictionary<string, object?>> emit)
    {
        CultureInfo inv = CultureInfo.InvariantCulture;
        const BindingFlags all = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        void Check(string key, Func<string> actual, string? expected)
        {
            string value;
            try { value = actual(); }
            catch (Exception e) { value = "throws:" + e.GetType().Name; }
            emit(new Dictionary<string, object?>
            {
                ["kind"] = "culture", ["key"] = "reflection." + key, ["value"] = value, ["expected"] = expected,
                ["ok"] = expected == null ? null : value == expected,
            });
        }
        static Type Package() => AppDomain.CurrentDomain.GetAssemblies().Select(a => a.GetType("MonoBenchExtras.PackageProbe"))
            .FirstOrDefault(t => t != null) ?? throw new TypeLoadException("PackageProbe");

        Check("package.script", () => (string)Package().GetMethod("State", all)!.Invoke(null, null)!, "started amount=7");
        Check("package.attribute", () => (string)Package().GetCustomAttributes(false).Select(a => a.GetType().GetProperty("Text")?.GetValue(a))
            .First(t => t != null)!, "kept");
        Check("script.by-name", () => Activator.CreateInstance(typeof(MonoBench).Assembly.GetType("BenchMover")!)!.GetType().BaseType!.Name, "EntityScript");
        Check("private.members", () =>
        {
            object hidden = Activator.CreateInstance(typeof(Hidden), true)!;
            typeof(Hidden).GetField("m_Value", all)!.SetValue(hidden, 21);
            return Convert.ToString(typeof(Hidden).GetMethod("Twice", all)!.Invoke(hidden, null), inv)!;
        }, "42");
        Check("generic.construction", () =>
        {
            var map = (System.Collections.IDictionary)Activator.CreateInstance(typeof(Dictionary<,>).MakeGenericType(typeof(string), typeof(BenchRecord)))!;
            map["a"] = new BenchRecord { Id = 4 };
            return JsonSerializer.Serialize(map.Keys) + map.Count.ToString(inv);
        }, "[\"a\"]1");
        Check("json.collections", () => JsonSerializer.Serialize(JsonSerializer.Deserialize<Dictionary<string, HashSet<Guid?>>>(
            "{\"a\":[\"00000000-0000-0000-0000-000000000001\",null]}")), "{\"a\":[\"00000000-0000-0000-0000-000000000001\",null]}");
        Check("typeconverter", () => (string)System.ComponentModel.TypeDescriptor.GetConverter(typeof(int)).ConvertToInvariantString(12)!, "12");
        Check("regex", () => System.Text.RegularExpressions.Regex.Replace("a1b22", "[0-9]+", "#"), "a#b#");
        Check("exception.text", () =>
        {
            try { return new Dictionary<string, int>()["x"].ToString(inv); }
            catch (KeyNotFoundException e) { return e.Message; }
        }, "The given key 'x' was not present in the dictionary.");
        // Jobs without worker threads (Web): completion, dependencies and nested loops must not wait for another thread.
        Check("jobs.dependency", () =>
        {
            string order = "";
            JobHandle first = Job.Schedule(() => order += "a");
            JobHandle second = Job.Schedule(() => order += "b", first);
            Job.Schedule(() => order += "c", Job.CombineDependencies(first, second)).Complete();
            return order;
        }, "abc");
        Check("jobs.parallel-for", () =>
        {
            var sum = new AtomicInt();
            Job.ParallelFor(10, _ => Job.ParallelFor(100, i => sum.Add(i)));
            Job.ScheduleParallelFor(new AddJob { Sum = sum }, 100).Complete();
            return sum.Value.ToString(inv);
        }, "54450");
        Check("jobs.exception", () =>
        {
            JobHandle failing = Job.Schedule(() => throw new InvalidOperationException("expected"));
            try { failing.Complete(); return "no exception"; }
            catch (Exception e) { return e.GetBaseException().Message + " " + failing.IsFaulted.ToString(inv); }
        }, "expected True");
        // The capability a game reads; false in Web builds.
        Check("jobs.is-parallel", () => JobSystem.IsParallel == (JobSystem.WorkerCount > 0) ? JobSystem.IsParallel.ToString(inv) : "inconsistent", null);
        // Not referenced by any assembly: the documented limit of trimming.
        Check("library.by-name", () => Type.GetType("System.Xml." + "XmlDocument, System.Private.Xml") != null ? "found" : "missing", null);
    }
}

internal static class Culture
{
    public sealed class Probe
    {
        public float F { get; set; } = 1.5f;
        public double D { get; set; } = 0.1;
        public decimal M { get; set; } = 1234.5m;
        public DateTime T { get; set; } = new(2026, 12, 14, 13, 5, 9, DateTimeKind.Utc);
        public string S { get; set; } = "Grüße";
        public long L { get; set; } = -9007199254740993;
    }

    private static readonly DateTime s_Date = new(2026, 12, 14, 13, 5, 9, DateTimeKind.Utc);
    private const string SavedLf = "{\n  \"F\": 1.5,\n  \"D\": 0.1,\n  \"M\": 1234.5,\n  \"T\": \"2026-12-14T13:05:09Z\",\n"
        + "  \"S\": \"Gr\\u00FC\\u00DFe\",\n  \"L\": -9007199254740993\n}";

    public static void Run(Action<Dictionary<string, object?>> emit)
    {
        CultureInfo inv = CultureInfo.InvariantCulture;
        void Check(string key, Func<string> actual, string? expected)
        {
            string value;
            try { value = actual(); }
            catch (Exception e) { value = "throws:" + e.GetType().Name; }
            emit(new Dictionary<string, object?>
            {
                ["kind"] = "culture", ["key"] = key, ["value"] = value, ["expected"] = expected,
                ["ok"] = expected == null ? null : value == expected,
            });
        }

        Check("invariant.number.N2", () => 1234567.891.ToString("N2", inv), "1,234,567.89");
        Check("invariant.float", () => 0.1f.ToString(inv), "0.1");
        Check("invariant.double.parse", () => double.Parse("1234.5", inv).ToString(inv), "1234.5");
        Check("invariant.date.custom", () => s_Date.ToString("yyyy-MM-dd HH:mm:ss", inv), "2026-12-14 13:05:09");
        Check("invariant.date.default", () => s_Date.ToString(inv), "12/14/2026 13:05:09");
        Check("invariant.date.roundtrip", () => s_Date.ToString("O", inv), "2026-12-14T13:05:09.0000000Z");
        Check("invariant.upper", () => "istanbul straße".ToUpperInvariant(), "ISTANBUL STRAßE");
        Check("ordinal.sort", () => string.Join(",", new[] { "b", "A", "a", "B" }.OrderBy(s => s, StringComparer.Ordinal)), "A,B,a,b");
        Check("json.probe", () => JsonSerializer.Serialize(new Probe()),
            "{\"F\":1.5,\"D\":0.1,\"M\":1234.5,\"T\":\"2026-12-14T13:05:09Z\",\"S\":\"Gr\\u00FC\\u00DFe\",\"L\":-9007199254740993}");
        Check("json.probe.roundtrip", () =>
        {
            Probe back = JsonSerializer.Deserialize<Probe>(JsonSerializer.Serialize(new Probe()))!;
            return back.F == 1.5f && back.D == 0.1 && back.M == 1234.5m && back.T == s_Date && back.S == "Grüße"
                && back.L == -9007199254740993 ? "equal" : "different";
        }, "equal");
        Check("savedata.file", () =>
        {
            SaveData.Save("culture-probe", new Probe());
            string path = Path.Combine(Application.PersistentDataPath, "Saves", "culture-probe.json");
            byte[] bytes = File.ReadAllBytes(path);
            bool loaded = SaveData.TryLoad("culture-probe", out Probe? back) && back!.D == 0.1 && back.T == s_Date && back.S == "Grüße";
            return (loaded ? "loaded " : "not-loaded ") + Fnv1a(bytes).ToString("x16", inv);
        }, null);
        Check("savedata.text", () =>
        {
            string path = Path.Combine(Application.PersistentDataPath, "Saves", "culture-probe.json");
            return File.ReadAllText(path).Replace("\r", "\\r").Replace("\n", "\\n");
        }, null);
        // SaveData writes indented JSON with the platform's line ending (CRLF on Windows, LF elsewhere); the content
        // must be identical apart from that, and either form must load on every target.
        Check("savedata.normalized", () =>
            File.ReadAllText(Path.Combine(Application.PersistentDataPath, "Saves", "culture-probe.json")).Replace("\r\n", "\n"),
            SavedLf);
        Check("savedata.crossload", () =>
        {
            string folder = Path.Combine(Application.PersistentDataPath, "Saves");
            var result = new List<string>();
            foreach ((string name, string text) in new[] { ("lf", SavedLf), ("crlf", SavedLf.Replace("\n", "\r\n")) })
            {
                File.WriteAllText(Path.Combine(folder, "culture-" + name + ".json"), text);
                bool ok = SaveData.TryLoad("culture-" + name, out Probe? back) && back!.F == 1.5f && back.D == 0.1
                    && back.M == 1234.5m && back.T == s_Date && back.S == "Grüße" && back.L == -9007199254740993;
                result.Add(name + "=" + (ok ? "loaded" : "failed"));
            }
            return string.Join(" ", result);
        }, "lf=loaded crlf=loaded");
        Check("playerprefs.float", () =>
        {
            PlayerPrefs.SetFloat("monobench.f", 0.1);
            PlayerPrefs.SetString("monobench.s", "Grüße 1,5");
            PlayerPrefs.Save();
            return PlayerPrefs.GetDouble("monobench.f").ToString("R", inv) + "|" + PlayerPrefs.GetString("monobench.s");
        }, "0.1|Grüße 1,5");

        // Observed: these depend on the platform's current culture (desktop: the OS user locale; Mono targets: invariant).
        Check("current.culture", () => "'" + CultureInfo.CurrentCulture.Name + "'", null);
        Check("current.number.N2", () => 1234567.891.ToString("N2"), null);
        Check("current.double", () => 1234.5.ToString(), null);
        Check("current.interpolation", () => $"{1.5f}", null);
        Check("current.date.d", () => s_Date.ToString("d"), null);
        Check("current.parse.1,5", () => double.TryParse("1,5", out double v) ? v.ToString(inv) : "fails", null);
        Check("current.sort", () => string.Join(",", new[] { "b", "A", "a", "B" }.OrderBy(s => s)), null);
        Check("current.compare.a-B", () => Math.Sign(string.Compare("a", "B", StringComparison.CurrentCulture)).ToString(inv), null);
        Check("current.ignorecase.strasse", () => string.Equals("STRASSE", "straße", StringComparison.CurrentCultureIgnoreCase).ToString(), null);
        Check("dede.number.N2", () => 1234567.891.ToString("N2", new CultureInfo("de-DE")), null);
        Check("dede.date.d", () => s_Date.ToString("d", CultureInfo.GetCultureInfo("de-DE")), null);
        Check("timezone.local", () => TimeZoneInfo.Local.Id + " offset=" + TimeZoneInfo.Local.BaseUtcOffset.TotalMinutes.ToString(inv), null);
        Check("encoding.latin1", () => Encoding.Latin1.GetBytes("ß").Length.ToString(inv), "1");
    }

    private static ulong Fnv1a(byte[] bytes)
    {
        ulong hash = 14695981039346656037;
        foreach (byte b in bytes) hash = (hash ^ b) * 1099511628211;
        return hash;
    }
}

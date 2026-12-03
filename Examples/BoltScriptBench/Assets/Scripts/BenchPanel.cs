using System;
using System.Globalization;
using BoltScriptBench;
using Funke;
using Funke.UI;

public class BenchPanel : EntityScript
{
    private enum BenchMode { PointIds, SceneObjects, NativeComponents }

    private BenchMode Mode => (BenchMode)state.Mode;
    private const int Samples = 7;
    private const int TargetNsPerEntity = 10;
    private static readonly CultureInfo German = CultureInfo.GetCultureInfo("de-DE");
    private static readonly string[] Operations = { "Create", "Move", "Read", "Destroy" };
    private static readonly string[] Controls = { "Count", "Preset 100", "Preset 1000", "Preset 10000", "Mode", "Run" };
    private readonly LifecycleTimes[] boltSamples = new LifecycleTimes[Samples];
    private readonly LifecycleTimes[] managedSamples = new LifecycleTimes[Samples];
    private BenchState state = null!;
    private InputField countInput = null!;
    private TextRenderer status = null!;
    private int round;
    private int sampleCount;
    private int batchSize;
    private int processed;
    private LifecycleTimes accumulated;
    private bool secondLanguage;
    private bool running;
    private bool waitingForBolt;
    private float requestedAt;

    private static T Control<T>(string name) where T : Component, new()
        => Entity.FindByName(name)!.GetComponent<T>()!;

    public override void OnStart()
    {
        state = GetComponent<BenchState>()!;
        countInput = Control<InputField>("Count");
        countInput.ValueChanged += UpdatePresetIndicator;
        UpdatePresetIndicator(countInput.Text);
        status = Control<TextRenderer>("Status");
        state.Mode = (int)BenchMode.PointIds;
        ShowMode();
    }

    private void ShowMode()
    {
        bool native = Mode == BenchMode.NativeComponents;
        Control<TextRenderer>("Mode Label").Text = Mode switch
        {
            BenchMode.PointIds => "Modus: Punkt-IDs",
            BenchMode.NativeComponents => "Modus: Native ECS",
            _ => "Modus: Entity + Transform"
        };
        Control<TextRenderer>("Create Detail").Text = Mode switch
        {
            BenchMode.PointIds => "ID + XY im ECS",
            BenchMode.NativeComponents => "ECB + BenchMotion",
            _ => "Entity.Create"
        };
        Control<TextRenderer>("Move Name").Text = native ? "Query-Update" : "Verschieben";
        Control<TextRenderer>("Move Detail").Text = native ? "Position += Tempo" : "Position lesen + schreiben";
        Control<TextRenderer>("Read Name").Text = native ? "Query lesen" : "Position lesen";
        Control<TextRenderer>("Destroy Detail").Text = Mode == BenchMode.PointIds ? "IDs freigeben" : "Entity.Destroy";
    }

    public void ToggleMode()
    {
        if (running) return;
        state.Mode = Mode == BenchMode.NativeComponents ? (int)BenchMode.PointIds : state.Mode + 1;
        ShowMode();
        ClearResults();
        status.Text = "Bereit";
    }

    public void Preset(int count)
    {
        if (!running) countInput.SetValue(count.ToString(CultureInfo.InvariantCulture));
    }

    private void UpdatePresetIndicator(string text)
    {
        var indicator = Control<RectTransform>("Selected preset");
        if (!int.TryParse(text, out int count) || count is not (100 or 1000 or 10000))
        {
            indicator.SizeDelta = new Vector2(0, 2);
            return;
        }
        var preset = Control<RectTransform>($"Preset {count}");
        indicator.AnchoredPosition = preset.AnchoredPosition + new Vector2(14, 6 - preset.SizeDelta.Y);
        indicator.SizeDelta = new Vector2(preset.SizeDelta.X - 28, 2);
    }

    public override void OnDestroy()
    {
        if (countInput != null) countInput.ValueChanged -= UpdatePresetIndicator;
    }

    public void Run()
    {
        if (running) return;
        if (!state.Ready) { status.Text = "Bolt ist noch nicht bereit. Bitte das Runtime-Log prüfen."; return; }
        if (!int.TryParse(countInput.Text, out int count) || count < 1 || count > 100000)
        {
            status.Text = "Bitte eine ganze Zahl zwischen 1 und 100.000 eingeben.";
            return;
        }
        sampleCount = count;
        // Each Bolt editor callback has an instruction budget. Keep both languages on equal batches.
        batchSize = Mode == BenchMode.NativeComponents && Application.IsEditor ? Math.Min(10000, count) : count;
        processed = 0;
        accumulated = default;
        state.Count = batchSize;
        round = 0;
        secondLanguage = false;
        SetRunning(true);
        ClearResults();
    }

    private void ClearResults()
    {
        Control<TextRenderer>("Warmup note").Text = "Ziel: 0,10 ms / 10.000";
        foreach (string op in Operations)
        {
            SetBarWidth(op, 0);
            SetBarWidth("Cs" + op, 0);
            foreach (string unit in new[] { "Batch", "Cost", "Rate" })
            {
                Control<TextRenderer>(op + unit).Text = "–";
                Control<TextRenderer>("Cs" + op + unit).Text = "–";
            }
        }
    }

    public override void OnUpdate()
    {
        if (!running) return;
        // Round zero warms both paths. Alternate the first language in each pair.
        bool bolt = (round % 2 == 0) != secondLanguage;
        if (!waitingForBolt)
        {
            string phase = round == 0 ? "Aufwärmrunde" : $"Messung {round} von {Samples}";
            status.Text = $"{phase}  ·  {(bolt ? "Bolt" : "C#")}";
        }

        LifecycleTimes times;
        if (bolt)
        {
            if (!waitingForBolt)
            {
                requestedAt = Time.RealtimeSinceStartup;
                waitingForBolt = true;
                state.Valid = false;
                state.Requested = true;
                return;
            }
            if (state.Requested)
            {
                if (Time.RealtimeSinceStartup - requestedAt > 15f)
                    Finish("Bolt hat keine Messung geliefert. Bitte das Runtime-Log prüfen.");
                return;
            }
            waitingForBolt = false;
            if (!state.Valid)
            {
                Finish("Bolt-Messung ungültig. Entity-Lebenszyklus oder Positionssumme fehlerhaft.");
                return;
            }
            times = new(state.CreateTicks, state.MoveTicks, state.ReadTicks, state.DestroyTicks,
                state.RecordTicks, state.PlaybackTicks);
        }
        else
        {
            try
            {
                times = Mode switch
                {
                    BenchMode.PointIds => ManagedLifecycle.MeasurePoints(state.Count),
                    BenchMode.NativeComponents => ManagedLifecycle.MeasureNative(state.Count),
                    _ => ManagedLifecycle.Measure(state.Count)
                };
            }
            catch (Exception ex)
            {
                Finish("C#-Messung fehlgeschlagen. " + ex.Message);
                Log.Error(ex.ToString());
                return;
            }
        }

        accumulated = new(accumulated.Create + times.Create, accumulated.Move + times.Move,
            accumulated.Read + times.Read, accumulated.Destroy + times.Destroy,
            accumulated.Record + times.Record, accumulated.Playback + times.Playback);
        processed += state.Count;
        if (processed < sampleCount)
        {
            state.Count = Math.Min(batchSize, sampleCount - processed);
            return;
        }
        if (round > 0) (bolt ? boltSamples : managedSamples)[round - 1] = accumulated;
        accumulated = default;
        processed = 0;
        state.Count = batchSize;
        if (secondLanguage) round++;
        secondLanguage = !secondLanguage;
        if (round <= Samples) return;

        var boltResults = ShowResults(boltSamples, "", "Bolt");
        var managedResults = ShowResults(managedSamples, "Cs", "C#");
        for (int i = 0; i < Operations.Length; i++)
        {
            long longest = Math.Max(1L, Math.Max(boltResults.Ticks[i], managedResults.Ticks[i]));
            SetBarWidth(Operations[i], (float)boltResults.Ticks[i] / longest);
            SetBarWidth("Cs" + Operations[i], (float)managedResults.Ticks[i] / longest);
        }
        Control<TextRenderer>("Warmup note").Text = $"≤ {TargetNsPerEntity} ns: Bolt {boltResults.Goals}/4 · C# {managedResults.Goals}/4";
        string batches = batchSize < sampleCount ? $"  ·  Teilbatches bis {batchSize.ToString("N0", German)}" : "";
        Finish($"Abgeschlossen  ·  {sampleCount.ToString("N0", German)} Entities  ·  je {Samples} Messungen{batches}");
    }

    private static void SetBarWidth(string cell, float fraction)
    {
        var bar = Control<RectTransform>(cell + " Bar");
        float width = Control<RectTransform>(cell + " Track").SizeDelta.X;
        bar.SizeDelta = new Vector2(width * fraction, bar.SizeDelta.Y);
    }

    private (int Goals, long[] Ticks) ShowResults(LifecycleTimes[] samples, string prefix, string language)
    {
        int goals = 0;
        var ticks = new long[Samples];
        var medians = new long[Operations.Length];
        string mode = Mode switch
        {
            BenchMode.PointIds => "point-ids",
            BenchMode.NativeComponents => "native-components",
            _ => "scene-objects"
        };
        for (int op = 0; op < Operations.Length; op++)
        {
            for (int i = 0; i < Samples; i++)
                ticks[i] = op switch
                {
                    0 => samples[i].Create, 1 => samples[i].Move, 2 => samples[i].Read, _ => samples[i].Destroy
                };
            Array.Sort(ticks);
            long median = ticks[Samples / 2];
            medians[op] = median;
            if (median * 100 <= (long)TargetNsPerEntity * sampleCount) goals++;
            string cell = prefix + Operations[op];
            Control<TextRenderer>(cell + "Batch").Text = (median / 10000.0).ToString("N4", German);
            Control<TextRenderer>(cell + "Cost").Text = (median * 100.0 / sampleCount).ToString("N1", German);
            Control<TextRenderer>(cell + "Rate").Text = median > 0
                ? (sampleCount * 10000000.0 / median).ToString("N0", German) : "–";
            string metric = Mode == BenchMode.NativeComponents
                ? op switch { 1 => "QueryUpdate", 2 => "QueryRead", _ => Operations[op] }
                : Operations[op];
            Log.Info($"[BoltScriptBench] {language} {metric} count={sampleCount} medianTicks={median} samples={Samples} mode={mode} batchSize={batchSize}");
        }
        if (Mode == BenchMode.NativeComponents)
        {
            long record = MedianPhase(samples, recording: true);
            long playback = MedianPhase(samples, recording: false);
            Log.Info($"[BoltScriptBench] {language} SpawnPhases count={sampleCount} recordTicks={record} playbackTicks={playback} samples={Samples}");
        }
        return (goals, medians);
    }

    private static long MedianPhase(LifecycleTimes[] samples, bool recording)
    {
        var ticks = Array.ConvertAll(samples, sample => recording ? sample.Record : sample.Playback);
        Array.Sort(ticks);
        return ticks[ticks.Length / 2];
    }

    private void Finish(string message)
    {
        waitingForBolt = false;
        state.Requested = false;
        SetRunning(false);
        status.Text = message;
    }

    private void SetRunning(bool value)
    {
        running = value;
        foreach (string name in Controls)
            Control<Interactable>(name).IsInteractable = !value;
        Control<TextRenderer>("Run Label").Text = value ? "Messung läuft …" : "Messung starten";
    }
}

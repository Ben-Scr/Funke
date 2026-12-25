using System.Globalization;
using System.Linq;
using Funke;

/// <summary>What can be heard right now, for tests that run without sound.</summary>
public static class SoundCommands
{
    [DevCommand("sound.tell")] public static void Tell()
    {
        CarBody? car = Player.Current?.Car; string loops = car?.Entity.GetComponent<CarSound>() is { } s ? string.Join(", ", new[] { ("motor", s.Motor), ("tyres", s.Tyres), ("gravel", s.Gravel), ("scrape", s.Scrape) }.Where(l => l.Item2 is { IsPlaying: true }).Select(l => string.Create(CultureInfo.InvariantCulture, $"{l.Item1} {l.Item2!.Volume:0.00} x{l.Item2.Pitch:0.00}"))) : "";
        Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] music {Music.Current?.Playing}, slowest start {Music.Current?.Took:0.0} ms; car {loops}; {CarBody.All.Count(c => c.Entity.IsEnabled && c.Entity.GetComponent<CarSound>()?.Motor is { IsPlaying: true })} motors"));
    }
}

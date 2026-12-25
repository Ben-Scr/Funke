using System.Collections.Generic;
using Funke;

/// <summary>Quiet loops of the coast, at the volume of the settings.</summary>
public class Ambience : EntityScript
{
    public List<AudioSource> Loops = new();
    [ToolTip("One for each loop.")] public List<float> Volumes = new();
    public override void OnStart() { GameSettings.Changed += Adopt; Adopt(); foreach (AudioSource s in Loops) { s.Bus = Mix.Town; s.Play(); } }
    public override void OnDestroy() => GameSettings.Changed -= Adopt;
    private void Adopt() { for (int i = 0; i < Loops.Count; i++) Loops[i].Volume = Volumes[i] * GameSettings.Sound; }
}

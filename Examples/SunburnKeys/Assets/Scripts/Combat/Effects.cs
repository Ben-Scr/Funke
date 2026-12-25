using System.Collections.Generic;
using Funke;

/// <summary>The effects by name. A new one is one more asset in the list.</summary>
public class Effects : EntityScript
{
    public List<EffectData> List = new();
    [ToolTip("Stays on the ground where somebody bled, when blood is switched on, and where something burned.")] public Stains? Blood, Soot;
    private readonly Dictionary<string, EffectData> m_ByName = new();
    private static Effects? s_Current;
    [ResetOnPlay] private static void Forget() => s_Current = null;

    public override void OnAwake() { s_Current = this; foreach (EffectData e in List) m_ByName[e.Title] = e; }
    public override void OnDestroy() { if (s_Current == this) s_Current = null; }

    public static void Play(string name, Vector3 at, Vector3 way, int count) { if (s_Current != null && s_Current.m_ByName.TryGetValue(name, out EffectData? d)) Puffs.Throw(d, at, way, count); }
    /// <summary>A bullet or a blade: red drops when blood is on, otherwise a pale puff.</summary>
    public static void Wound(Vector3 at, Vector3 way) { if (GameSettings.Blood) { Play("Blood", at, way, 9); if (Dice.Roll() < 0.5f) s_Current?.Blood?.Put(at + way * 0.9f, 0.35f); } else Play("Puff", at, way, 5); }
    public static void Bleed(Vector3 at) { if (GameSettings.Blood) s_Current?.Blood?.Put(at, 0.95f); }
    public static void Scorch(Vector3 at, float size) => s_Current?.Soot?.Put(at, size);
}

using System;
using System.Collections.Generic;
using Funke;

/// <summary>Chooses the music: a quiet song on foot with pauses in between, the radio in a car, and something faster while anybody is after the player.
/// The radio is still heard from outside for a while after getting out.</summary>
public class Music : EntityScript
{
    public Player? Player;
    public List<SongData> Songs = new();
    [ToolTip("One player for each place: on foot, in a car, in trouble.")] public List<AudioSource> Players = new();
    [Header("Seconds")]
    public float Fade = 1.4f;
    [ToolTip("How long one song goes on before the next.")] public float Lasts = 140f;
    [ToolTip("Quiet between two songs on foot.")] public float Rest = 45f;
    [ToolTip("The music of a fight goes on for this long.")] public float Calms = 5f;
    [Header("The radio of a car the player left")]
    public float HeardFor = 16f;
    public float MuffledCut = 600f;
    public static Music? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;

    private sealed class Deck { public AudioSource Source = null!; public SongData? Song; public float Gain, Age, Quiet; public int Next; }
    private readonly List<Deck> m_Decks = new();
    private AudioBus m_Radio;
    private float m_Trouble, m_Look, m_Cut;
    public SongPlace Now { get; private set; }
    /// <summary>The longest start of a song so far, in milliseconds.</summary>
    public float Took { get; private set; }
    public string Playing { get { string all = ""; foreach (Deck d in m_Decks) if (d.Gain > 0f) all += $"{d.Song?.Title} {d.Gain:0.00} "; return $"{Now}: {all}cut {m_Cut:0}"; } }

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; m_Radio.Destroy(); }
    public override void OnStart()
    {
        m_Radio = AudioBus.Create(Mix.Music);
        for (int i = 0; i < Players.Count; i++) { Players[i].Bus = i == (int)SongPlace.InCar ? m_Radio : Mix.Music; m_Decks.Add(new Deck { Source = Players[i], Quiet = i == (int)SongPlace.OnFoot ? 3f : 0f }); }
    }

    public override void OnUpdate()
    {
        if (Player == null || m_Decks.Count < 3) return;
        float dt = Time.UnscaledDeltaTime; if ((m_Look -= dt) <= 0f) { m_Look = 0.3f; if (After()) m_Trouble = Calms; } m_Trouble -= dt;
        bool gone = PlayerFate.Current is { Out: true }; CarBody? car = Player.Car, left = car == null ? Player.Last : null; Now = m_Trouble > 0f ? SongPlace.Trouble : car != null ? SongPlace.InCar : SongPlace.OnFoot;
        // Outside the radio is only muffled, and ends when the car is far away or done for.
        float outside = left is { Damage: not { Wrecked: true } } && m_Decks[1].Gain > 0f ? 0.55f * Mathf.Clamp01(1.2f - CarEyes.Flat(left.Position, Player.Position) / HeardFor) : 0f, cut = car != null ? 0f : MuffledCut;
        if (cut != m_Cut) { m_Cut = cut; m_Radio.Configure(Mix.Music, 1f, cut); }
        Run(m_Decks[2], SongPlace.Trouble, gone || Now != SongPlace.Trouble ? 0f : 1f, dt);
        Run(m_Decks[1], SongPlace.InCar, gone || Now == SongPlace.Trouble ? 0f : car != null ? 1f : outside, dt);
        Run(m_Decks[0], SongPlace.OnFoot, gone || Now != SongPlace.OnFoot || m_Decks[1].Gain > 0.05f ? 0f : 1f, dt);
    }
    /// <summary>Is anybody close who wants to hurt the player?</summary>
    private bool After()
    {
        if (CarChase.Now.Count > 0 || Wanted.Current is { State: Alert.Seen } or { Stars: > 0, Unseen: < 14f }) return true;
        foreach (Citizen c in TownPeople.Current?.All ?? new List<Citizen>()) if (c.Doing == Doing.Fight && CarEyes.Flat(c.Position, Player!.Position) < 30f) return true;
        return false;
    }
    private void Run(Deck d, SongPlace place, float want, float dt)
    {
        if (d.Quiet > 0f) { d.Quiet -= dt; want = 0f; }
        if (d.Age > Lasts && want > 0f) { want = 0f; if (d.Gain <= 0f) { d.Age = 0f; d.Quiet = place == SongPlace.OnFoot ? Rest : 0f; } }
        d.Gain = Mathf.MoveTowards(d.Gain, want, dt / (place == SongPlace.Trouble && want > 0f ? 0.4f : Fade)); float volume = d.Gain * GameSettings.Music * (d.Song?.Volume ?? 1f);
        if (d.Gain <= 0f || GameSettings.Music <= 0f) { if (d.Source.IsPlaying) d.Source.Stop(); return; }
        if (!d.Source.IsPlaying) { if (Pick(d, place) is not { Clip: { } clip } song) return; d.Song = song; d.Age = 0f; d.Source.Audio = clip; d.Source.Loop = true; d.Source.Volume = 0f; long from = System.Diagnostics.Stopwatch.GetTimestamp(); d.Source.Play(); Took = MathF.Max(Took, (float)System.Diagnostics.Stopwatch.GetElapsedTime(from).TotalMilliseconds); return; }
        d.Age += dt; if (MathF.Abs(d.Source.Volume - volume) > 0.004f) d.Source.Volume = volume;
    }
    private SongData? Pick(Deck d, SongPlace place) { List<SongData> all = Songs.FindAll(s => s.Place == place); return all.Count == 0 ? null : all[d.Next++ % all.Count]; }
}

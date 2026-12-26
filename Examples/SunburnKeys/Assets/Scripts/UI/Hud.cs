using System;
using System.Collections.Generic;
using Funke;

/// <summary>Everything that is drawn on the picture while playing.</summary>
public sealed class Hud : IDisposable
{
    private static readonly string[] s_Entry = { "GET IN", "BREAK IN", "STEAL" };
    private readonly Player m_Player; private readonly PromptView m_Prompt; private readonly NoticeView m_Notice; private readonly ShoutView m_Shouts; private readonly TalkView m_Talk; private readonly GoalView m_Goal; private readonly ArmsView m_Arms; private readonly WheelView m_Wheel; private readonly AimView m_Aim; private readonly FateView m_Fate; private readonly MiniMapView m_Map; private readonly MoneyView m_Money; private readonly WantedView m_Wanted; private readonly WitnessView m_Calls; private readonly KnownView m_Known; private readonly PadView m_Pad; private readonly NamesView m_Names;

    public Hud(UiArt art, Player player)
    {
        m_Player = player; m_Prompt = new PromptView(art); m_Notice = new NoticeView(art); m_Shouts = new ShoutView(art); m_Talk = new TalkView(art); m_Goal = new GoalView(art); m_Arms = new ArmsView(art, player); m_Wheel = new WheelView(art, player); m_Aim = new AimView(art); m_Fate = new FateView(art); m_Map = new MiniMapView(art); m_Money = new MoneyView(art); m_Wanted = new WantedView(art); m_Calls = new WitnessView(art); m_Known = new KnownView(art); m_Pad = new PadView(art); m_Names = new NamesView(art);
        WeaponPickup.Taken += Took; player.GotIn += Sat;
    }
    public void Dispose() { WeaponPickup.Taken -= Took; m_Player.GotIn -= Sat; m_Arms.Release(); m_Money.Release(); m_Map.Release(); foreach (PixelView v in new PixelView[] { m_Prompt, m_Notice, m_Shouts, m_Talk, m_Goal, m_Arms, m_Wheel, m_Aim, m_Fate, m_Map, m_Money, m_Wanted, m_Calls, m_Known, m_Pad, m_Names }) v.Dispose(); }
    public void Say(string line, float seconds) => m_Notice.Say(line, seconds);
    private void Took(WeaponData w, int rounds) => Say(w.Kind == WeaponKind.Gun ? $"{w.Title.ToUpperInvariant()} +{rounds}" : w.Title.ToUpperInvariant(), 2f);
    private void Sat(CarBody car) { Say(car.Data?.Title.ToUpperInvariant() ?? "", 2f); m_Hint = car.Data is { Hint: { Length: > 0 } hint } && m_Told.Add(hint) ? hint : ""; m_HintIn = 2.2f; }
    private readonly HashSet<string> m_Told = new();
    private string m_Hint = "";
    private float m_HintIn;

    /// <summary>on: the player plays. photo: only the short line at the bottom.</summary>
    public void Tick(bool on, bool photo)
    {
        Offer(on); if (on && m_Hint != "" && (m_HintIn -= Time.DeltaTime) <= 0f) { Say(m_Hint, 5f); m_Hint = ""; } m_Shouts.Tick(); m_Goal.Tick(); m_Arms.Tick(); if (!on) { m_Shouts.Show(false); m_Goal.Show(false); m_Arms.Show(false); m_Talk.Show(false); }
        m_Map.Show(on); if (on) m_Map.Tick(); m_Money.Tick(m_Player.Spot != null, !on); m_Wanted.Tick(); m_Calls.Tick(); m_Known.Tick(); if (!on) { m_Wanted.Show(false); m_Calls.Show(false); m_Known.Show(false); } m_Aim.Tick(); m_Wheel.Tick(); m_Fate.Tick(); if (on) m_Talk.Tick();
        m_Pad.Tick(); m_Names.Tick(); if (!on) { m_Pad.Show(false); m_Names.Show(false); }
        m_Notice.Lift = on ? m_Talk.Room : 0f; m_Prompt.Tick(); m_Notice.Tick();
    }
    /// <summary>What E does here, or how far something is that takes a moment.</summary>
    private void Offer(bool on)
    {
        Player p = m_Player; if (!on || !p.HasControl) { m_Prompt.Hide(); return; }
        if (Pad.On && p.Entry is not { Into: not null } && Handcuffs.Current is not { Share: > 0f } && Holdup.Current is not { Victim: not null }) { m_Prompt.Hide(); return; }        // the button says it
        if (Handcuffs.Current is { Share: > 0f } cuffs) m_Prompt.Offer("!", "RUN!", p.Position + new Vector3(0f, 2.9f, 0f), cuffs.Share);
        else if (p.Entry is { Into: { } into, How: Entry.Locked } e) m_Prompt.Offer("E", "BREAK IN", Over(into), e.Share);
        else if (Holdup.Current is { Victim: { } who } h) m_Prompt.Offer("$", "HANDS UP", who.Position + new Vector3(0f, 2.9f, 0f), h.Share);
        else if (p.Spot is { } spot) m_Prompt.Offer("E", spot.Label, spot.At + new Vector3(0f, p.Car != null ? 3.4f : 2.6f, 0f));
        else if (p.OnFoot && p.Near is { } car) m_Prompt.Offer("E", s_Entry[(int)PlayerEntry.Of(car)], Over(car)); else m_Prompt.Hide();
    }
    private static Vector3 Over(CarBody car) => car.Position + new Vector3(0f, car.Kind == VehicleKind.Bike ? 2.3f : 3.1f, 0f);
}

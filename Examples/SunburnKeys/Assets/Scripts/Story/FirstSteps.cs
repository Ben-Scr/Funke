using Funke;

/// <summary>Decides when which conversation comes: the welcome on the first day, and a call after the first theft. Each one only once.</summary>
public class FirstSteps : EntityScript
{
    public Talks? Talks;
    public PlayerEntry? Entry;
    public TalkData? Welcome, Theft;
    private bool m_Began;
    /// <summary>Has the player been through the welcome before?</summary>
    public static bool Known => PlayerPrefs.GetInt("keys.met.Welcome", 0) == 1;

    /// <summary>A new game: everything is said once more.</summary>
    public void Again() { foreach (TalkData? t in new[] { Welcome, Theft }) if (t != null) PlayerPrefs.SetInt("keys.met." + t.Id, 0); m_Began = false; }
    public override void OnStart() { if (Talks != null) Talks.Ended += Note; if (Entry != null) Entry.Robbed += Robbed; }
    public override void OnDestroy() { if (Talks != null) Talks.Ended -= Note; if (Entry != null) Entry.Robbed -= Robbed; }
    public override void OnUpdate() { if (!m_Began && Player.Current is { HasControl: true }) { m_Began = true; Once(Welcome); } }
    /// <summary>Not in the middle of another conversation: then the call comes after the next theft.</summary>
    private void Robbed() { if (Talks is { Now: null }) Once(Theft); }
    private void Once(TalkData? talk) { if (talk != null && PlayerPrefs.GetInt("keys.met." + talk.Id, 0) == 0) { PlayerPrefs.SetInt("keys.met." + talk.Id, talk == Welcome ? 0 : 1); Talks?.Play(talk); } }
    private void Note(TalkData talk) => PlayerPrefs.SetInt("keys.met." + talk.Id, 1);
}

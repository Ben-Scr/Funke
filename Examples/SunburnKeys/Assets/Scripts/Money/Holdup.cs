using Funke;

/// <summary>Whoever looks into the player's weapon for a moment hands over their money: people in the street drop their purse, shopkeepers empty the till.</summary>
public class Holdup : EntityScript
{
    public Player? Player;
    [ToolTip("Metres between the two, and how close to somebody one has to aim.")] public float Within = 6.5f, Exactly = 1.4f;
    [ToolTip("Seconds until somebody in the street gives in, and a shopkeeper.")] public float Street = 0.7f, Till = 2.2f;
    /// <summary>Who is being held up, and how far it is: 0 to 1.</summary>
    public Citizen? Victim { get; private set; }
    public float Share { get; private set; }
    private static readonly string[] s_Give = { "TAKE IT!", "HERE! JUST GO!", "DON'T SHOOT!" }, s_Wait = { "EASY! EASY!", "PLEASE, NO!" };
    private float m_Time;
    public static Holdup? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }

    public override void OnUpdate()
    {
        if (Player is not { OnFoot: true, HasControl: true, Arms.Now: { } } p || PlayerArms.Current is not { Aims: true } arms) { Victim = null; Share = 0f; return; }
        Citizen? at = null; float near = Exactly;
        foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c is { Body: not null, Broke: false } && c.Doing is Doing.Stay or Doing.Walk or Doing.Cower or Doing.Shout or Doing.Call && c.Body != null && !c.Broke && CarEyes.Flat(c.Position, p.Position) < Within && CarEyes.Flat(c.Position, arms.Target) is var d && d < near) { near = d; at = c; }
        if (at != Victim) { Victim = at; m_Time = 0f; Share = 0f; if (at != null) Begin(at); }
        if (at == null) return;
        Counter? shop = Counter.Of(at); m_Time += Time.DeltaTime; Share = m_Time / (shop != null ? Till : Street); if (Share < 1f) return;
        Victim = null; Share = 0f; if (shop != null) shop.Rob(); else Purse(at, p.Position);
    }
    private static void Begin(Citizen c) { if (Counter.Of(c) != null) { c.Picture?.Act("Shout"); Speech.Say(c.Body?.Entity, CitizenFear.One(s_Wait), 2f); } }
    private static void Purse(Citizen c, Vector3 from)
    {
        // Some would rather fight for it.
        Crimes.Happen(Crime.Mugging, c.Position, c.Health); if (c.Temper.Robbed == Reply.Fight && Dice.Chance(0.6f)) { c.Broke = true; CitizenMood.Answer(c, Reply.Fight, from); return; }
        CashDrops.Current?.From(c, from); Speech.Say(c.Body?.Entity, CitizenFear.One(s_Give), 2f); CitizenFear.Run(c, from, 7f, true); Alarm.Raise(Fright.Theft, c.Position, 9f);
    }
}

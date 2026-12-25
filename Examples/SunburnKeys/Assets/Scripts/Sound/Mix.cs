using Funke;

/// <summary>The two halves of what can be heard, the town and the music. Muffled while the game is stopped, and the town for a moment after an explosion close by.</summary>
public class Mix : EntityScript
{
    [ToolTip("Hertz above which nothing is heard while the game is stopped.")] public float PausedCut = 700f;
    [ToolTip("The same right after an explosion.")] public float DeafCut = 500f;
    public float DeafSeconds = 2.2f;
    /// <summary>Everything in the town plays into this.</summary>
    public static AudioBus Town { get; private set; }
    public static AudioBus Music { get; private set; }
    private static float s_Deaf;
    [ResetOnPlay] private static void Forget() { Town = Music = default; s_Deaf = 0f; }
    /// <summary>Something went off close by. strength: 0 to 1.</summary>
    public static void Deafen(float strength) { if (strength > 0.35f) s_Deaf = Mathf.Max(s_Deaf, strength); }

    private float m_Town = -1f, m_Music = -1f;
    public override void OnAwake() { Town = AudioBus.Create(); Music = AudioBus.Create(); }
    public override void OnDestroy() { Town.Destroy(); Music.Destroy(); Town = Music = default; }
    public override void OnUpdate()
    {
        bool stopped = Time.TimeScale == 0f; if (!stopped) s_Deaf = Mathf.MoveTowards(s_Deaf, 0f, Time.DeltaTime / DeafSeconds);
        float town = stopped ? PausedCut : s_Deaf > 0f ? DeafCut * Mathf.Pow(24f, 1f - s_Deaf) : 0f, music = stopped ? PausedCut : 0f;
        if (Mathf.Abs(town - m_Town) > 20f) { m_Town = town; Town.Configure(default, 1f, town); }
        if (music != m_Music) { m_Music = music; Music.Configure(default, stopped ? 0.6f : 1f, music); }
    }
}

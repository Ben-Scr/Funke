using Funke;

public sealed class HarborRun : EntityScript
{
    public static HarborRun? Current { get; private set; }
    public RollingBall Player = null!;
    public HarborBell Dock = null!;
    public HarborBell Bend = null!;
    public HarborBell Landing = null!;
    public RunHud Hud = null!;
    public Entity Beacon = null!;
    public Audio? Chord;
    public bool Finished { get; private set; }
    private HarborBell[] bells = [];
    private int count;
    private float finale;

    public override void OnAwake() => Current = this;

    public override void OnStart()
    {
        bells = [Dock, Bend, Landing];
        Log.Info("[Bell Run] Ready");
    }

    public void Register(HarborBell bell)
    {
        if (bell.Index < 0 || bell.Index >= bells.Length || bells[bell.Index] != bell) return;
        count++;
        Log.Info($"[Bell Run] Bell {bell.Index} | {count}/3");
        Hud.Ring(bell.Index);
        Player.SaveCheckpoint(bell.Checkpoint);
        if (count < bells.Length) return;
        Finished = true;
        Beacon.IsEnabled = true;
        finale = .65f;
        Log.Info("[Bell Run] Lighthouse lit");
    }

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.R))
        {
            Restart();
            return;
        }
        if (Finished)
        {
            if (finale > 0 && (finale -= Time.DeltaTime) <= 0)
            {
                Chord?.PlayOneShot();
                Hud.ShowFinish();
            }
            return;
        }

        // A missed bell is always recoverable, even from the far end of the pier.
        foreach (var bell in bells)
        {
            if (bell.Rung || Player.Transform3D!.Position.Z > bell.Station - 1.5f) continue;
            Hud.ShowMiss(true);
            if (Input.GetKeyDown(KeyCode.Backspace)) Player.ReturnTo(bell.Approach);
            return;
        }
        Hud.ShowMiss(false);
    }

    public void Restart() => SceneManager.LoadScene("Harbor");

    public override void OnDestroy()
    {
        if (Current == this) Current = null;
    }

    [DevCommand("bell.state")]
    static string State() => Current == null ? "Loading" : $"[Bell Run] position={Current.Player.Transform3D!.Position} " +
        $"bells={Current.count} swing={Current.Dock.Swing:F2} beacon={Current.Beacon.IsEnabled}";
}

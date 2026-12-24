using Funke;

// Logs every callback of the C# host; scripts/ci/script_host_lifecycle.py compares the log with expected/csharp.log.
public class HostProbe : EntityScript
{
    public string Label = "unset";
    private int m_Updates, m_FixedUpdates, m_Stays;

    private void Say(string text) => Log.Info($"[Probe] csharp {Label} {text}");

    public override void OnAwake() => Say("awake");
    public override void OnEnable() => Say("enable");
    public override void OnStart() => Say("start");
    public override void OnUpdate() { if (++m_Updates == 1) Say("update"); }
    public override void OnFixedUpdate() { if (++m_FixedUpdates == 1) Say("fixed"); }
    public override void OnDisable() => Say("disable");
    public override void OnDestroy() => Say($"destroy updates={m_Updates} fixed={m_FixedUpdates} stays={m_Stays}");
    public override void OnApplicationQuit() => Say("quit");

    public override void OnCollisionEnter2D(Collision2D contact) => Say($"collision2d enter other={contact.Other.Name}");
    public override void OnCollisionStay2D(Collision2D contact) => ++m_Stays;
    public override void OnCollisionExit2D(Collision2D contact) => Say("collision2d exit");
    public override void OnTriggerEnter2D(Collision2D contact) => Say($"trigger2d enter other={contact.Other.Name}");
    public override void OnTriggerExit2D(Collision2D contact) => Say("trigger2d exit");
    public override void OnCollisionEnter3D(Collision3D contact) => Say($"collision3d enter other={contact.Other.Name}");
    public override void OnCollisionStay3D(Collision3D contact) => ++m_Stays;
    public override void OnCollisionExit3D(Collision3D contact) => Say("collision3d exit");
    public override void OnTriggerEnter3D(Collision3D contact) => Say($"trigger3d enter other={contact.Other.Name}");
    public override void OnTriggerExit3D(Collision3D contact) => Say("trigger3d exit");
}

public class HostDriver : EntityScript
{
    private int m_Frame;
    private Entity? m_Added;

    public override void OnUpdate()
    {
        switch (++m_Frame)
        {
            case 3:
                m_Added = Create("Added");
                m_Added!.AddComponent<HostProbe>()!.Label = "added";
                Log.Info("[Probe] csharp driver added");
                break;
            case 6: m_Added!.IsEnabled = false; break;
            case 9: m_Added!.IsEnabled = true; break;
            case 12: m_Added!.RemoveComponent<HostProbe>(); break;
            case 15: FindEntityByName("Csharp Victim")!.Destroy(); break;
            case 18: FindEntityByName("Csharp Asleep")!.IsEnabled = true; break;
            case 21:
                Instantiate(FindEntityByName("Csharp Template")!).GetComponent<HostProbe>()!.Label = "clone";
                Log.Info("[Probe] csharp driver instantiated");
                break;
        }
    }
}

public class HostSceneSystem : SceneSystem
{
    private int m_Updates;
    public override void OnAwake() => Log.Info("[Probe] csharp system awake");
    public override void OnEnable() => Log.Info("[Probe] csharp system enable");
    public override void OnStart() => Log.Info("[Probe] csharp system start");
    public override void OnUpdate() { if (++m_Updates == 1) Log.Info("[Probe] csharp system update"); }
    public override void OnDisable() => Log.Info("[Probe] csharp system disable");
    public override void OnDestroy() => Log.Info("[Probe] csharp system destroy");
}

public class HostGlobalSystem : GlobalSystem
{
    private int m_Updates;
    public override void OnEnable() => Log.Info("[Probe] csharp global enable");
    public override void OnInitialize() => Log.Info("[Probe] csharp global initialize");
    public override void OnUpdate() { if (++m_Updates == 1) Log.Info("[Probe] csharp global update"); }
    public override void OnDisable() => Log.Info("[Probe] csharp global disable");
}

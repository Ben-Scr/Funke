using System;
using Funke;

public sealed class BusRun : EntityScript
{
    public Entity Tower = null!;
    public Entity Sign = null!;
    public TextRenderer Heading = null!;
    public TextRenderer Instruction = null!;
    public ParticleSystem3D Splash = null!;
    public ParticleSystem3D Confetti = null!;
    public Audio? Horn, Crash, Water, Win;
    public float Speed = 4.5f;
    public float GoalX = 9.6f;
    public float WaterY = -4.25f;

    private enum Phase { Ready, Running, Won, Lost }
    private Phase phase;
    private TowerDrop bridge = null!;
    private Rigidbody3D bus = null!;
    private float elapsed;
    private float resultTime;
    private bool splashed;
    private bool showSign = true;

    public override void OnStart()
    {
        bus = GetComponent<Rigidbody3D>()!;
        Log.Info("[Bus] ready");
    }

    public override void OnUpdate()
    {
        bool press = Input.GetKeyDown(KeyCode.Space) || Input.GetMouseButtonDown(MouseButton.Left);
        bool finished = phase == Phase.Won || phase == Phase.Lost;
        if (Input.GetKeyDown(KeyCode.R) || (finished && press && resultTime > .25f))
        {
            SceneManager.LoadScene("Harbor");
            return;
        }
        if (Input.GetKeyDown(KeyCode.H))
        {
            showSign = !showSign;
            Sign.IsEnabled = showSign && (finished || phase == Phase.Ready || !bridge.Released);
        }
        if (finished)
        {
            if (resultTime <= .25f && (resultTime += Time.DeltaTime) > .25f)
                Sign.IsEnabled = showSign;
            return;
        }
        if (!press) return;
        bridge ??= Tower.GetComponent<TowerDrop>()!;
        if (bridge == null) return;
        if (phase == Phase.Ready)
        {
            phase = Phase.Running;
            Heading.Text = "GET READY";
            Instruction.Text = "Space or click to drop the tower";
            Horn?.PlayOneShot(.45f);
            Log.Info("[Bus] started");
        }
        else if (!bridge.Released)
        {
            Sign.IsEnabled = false;
            bridge.Drop();
        }
    }

    public override void OnFixedUpdate()
    {
        if (phase == Phase.Ready) return;
        Vector3 p = Transform3D!.Position;
        if (!splashed && p.Y <= WaterY)
        {
            splashed = true;
            Splash.Entity.Transform3D!.Position = new Vector3(p.X, WaterY, 0);
            Splash.Emit(92);
            Water?.PlayOneShot(.8f);
        }
        if (phase != Phase.Running) return;
        elapsed += Time.FixedDeltaTime;
        if (!bridge.Released && elapsed >= .38f && elapsed - Time.FixedDeltaTime < .38f)
            Heading.Text = "DROP NOW!";
        if (!bridge.Released && elapsed >= .92f && elapsed - Time.FixedDeltaTime < .92f)
            Heading.Text = "WATCH OUT!";
        if (splashed || p.Y < -1.35f || MathF.Abs(Transform3D.Rotation.Z) > 48 ||
            (elapsed > 3 && p.X < -5.6f) || elapsed > 8)
        {
            Finish(false);
            return;
        }
        if (p.X >= GoalX)
        {
            Finish(true);
            return;
        }
        // Drive only along the lane. The wheels, tower and gravity determine height and pitch.
        Vector3 v = bus.LinearVelocity;
        if (p.Y > -.18f)
            bus.LinearVelocity = new Vector3(Math.Min(v.X + 12 * Time.FixedDeltaTime, Speed), v.Y, 0);
    }

    public override void OnCollisionEnter3D(Collision3D hit)
    {
        if (phase == Phase.Running && hit.Other == Tower && !bridge.Landed &&
            Tower.Transform3D!.Rotation.Z < 82)
            Finish(false);
    }

    private void Finish(bool won)
    {
        phase = won ? Phase.Won : Phase.Lost;
        bool early = bridge.Broken && Transform3D!.Position.X > -5.6f;
        Heading.Text = won ? "MADE IT!" : early ? "TOO EARLY!" : "TOO LATE!";
        Instruction.Text = won ? "Space or click to play again" : "Space or click to retry";
        if (won)
        {
            bus.LinearVelocity = Vector3.Zero;
            Win?.PlayOneShot(.6f);
            Confetti.Emit(90);
        }
        else
        {
            Crash?.PlayOneShot(.62f);
        }
        Log.Info($"[Bus] {phase} at {elapsed:F2}s  x={Transform3D!.Position.X:F2}");
    }
}

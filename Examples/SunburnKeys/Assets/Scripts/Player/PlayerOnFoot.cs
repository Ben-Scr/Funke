using Funke;

/// <summary>Keys and stick for walking, in the directions of the screen.</summary>
public class PlayerOnFoot : EntityScript
{
    public Player? Player;
    /// <summary>Tests walk with this instead of the keys: right, up, running.</summary>
    public (float Right, float Up, bool Run)? Script { get; set; }

    public override void OnUpdate()
    {
        if (Player?.Person is not { } person || PixelCamera.Current is not { } view) return;
        if (!Player.OnFoot) return;
        if (!Player.HasControl || Player.Health is { Dead: true }) { person.Wish = Vector3.Zero; return; }
        Vector2 stick = Input.GetLeftStick() + Pad.Stick; float right = Keys.Axis(KeyCode.D, KeyCode.Right, KeyCode.A, KeyCode.Left) + stick.X, up = Keys.Axis(KeyCode.W, KeyCode.Up, KeyCode.S, KeyCode.Down) + stick.Y;
        bool run = Input.GetKey(KeyCode.LeftShift) || Input.GetKey(KeyCode.RightShift) || Input.GetGamepadButton(GamepadButton.A) || Pad.Runs;
        if (Script is { } s) (right, up, run) = s;
        person.Wish = view.OnGround(new Vector2(right, up)); person.Running = run && Player.Arms is not { Raised: true };
    }
}
